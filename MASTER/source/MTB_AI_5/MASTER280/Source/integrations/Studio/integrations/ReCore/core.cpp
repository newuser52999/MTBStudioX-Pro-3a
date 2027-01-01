// © 2026 MTBSTUDIOX
#include "core.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <future>
#include <iomanip>
#include <mtb/ai/clone_executor.hpp>
#include <rc_input/clone_dependencies.hpp>
#include <sstream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
namespace mtb::recore {
constexpr auto receipt = "MTB_RECORE_SHA256";
constexpr auto links = "MTB_RECORE_LINKS";
constexpr auto manifest = "MTB_CLONE_MANIFEST.txt";
std::string read(const fs::path &p, size_t limit) {
  auto n = fs::file_size(p);
  check(n <= limit && n <= 2147483647, "buffer limit");
  std::string data(size_t(n), '\0');
  std::ifstream in(p, std::ios::binary);
  check(bool(in.read(data.data(), std::streamsize(n))) && in.peek() == EOF &&
            !in.bad(),
        "short or changing file");
  return data;
}
void write(const fs::path &p, std::string_view s) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(s.data(), std::streamsize(s.size()));
  out.close();
  check(bool(out), "write failed");
}
static std::string fold(std::string s) {
  for (auto &c : s)
    if (c >= 'A' && c <= 'Z')
      c = char(c + 32);
  return s;
}
static void identifier(const std::string &s) {
  check(!s.empty() && s.size() <= 160 && s != "." && s != ".." &&
            s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrst"
                                "uvwxyz0123456789._-") == std::string::npos,
        "invalid identity");
}
void safe(const std::string &s) {
  check(s.size() <= 512 && rc_plan::safeRelativePath(s), "unsafe path");
  for (unsigned char c : s)
    check(c >= 32 && c < 127 &&
              std::string_view("<>\"|?*").find(char(c)) ==
                  std::string_view::npos,
          "unsupported path character");
  for (auto &part : fs::path(s)) {
    auto name = fold(part.string());
    check(!name.empty() && name.size() <= 255 && name.back() != ' ' &&
              name.back() != '.',
          "Windows alias");
    auto stem = name.substr(0, name.find('.'));
    while (!stem.empty() && stem.back() == ' ')
      stem.pop_back();
    check(stem != "nul" && stem != "aux" && stem != "con" && stem != "prn" &&
              stem != "conin$" && stem != "conout$" &&
              !(stem.size() == 4 &&
                (stem.starts_with("com") || stem.starts_with("lpt")) &&
                stem[3] >= '0' && stem[3] <= '9'),
          "device name");
  }
}
void inspect(const fs::path &p) {
  fs::path current = fs::absolute(p).root_path();
  auto rest = fs::absolute(p).relative_path();
  for (auto &part : rest) {
    check(part != "..", "parent alias");
    current /= part;
    auto st = fs::symlink_status(current);
    check(fs::exists(st) && !fs::is_symlink(st), "missing path or link");
#ifdef _WIN32
    auto flags = GetFileAttributesW(current.c_str());
    check(flags != INVALID_FILE_ATTRIBUTES &&
              !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
          "reparse point");
#endif
  }
}
static void validateRoute(const Route &r) {
  check(unsigned(r.studio) <= 4 && unsigned(r.profile) <= 5 &&
            unsigned(r.engine) <= 7,
        "unknown route");
}
Plan preview(const Job &j) {
  auto &q = j.request;
  check(rc_input::validate(q) == rc_input::Error::None,
        "invalid request or missing consent");
  validateRoute(j.route);
  check(j.workers > 0 && j.workers <= 8 && j.maxBuffer > 0 &&
            j.maxBuffer <= 256ULL * 1024 * 1024,
        "resource settings");
  identifier(j.sourceId);
  identifier(j.targetId);
  identifier(j.revision);
  check(fold(j.sourceId) != fold(j.targetId), "same project");
  check(!j.inventory.empty() && j.inventory.size() <= 100000 &&
            q.selection.size() <= j.inventory.size() &&
            j.edits.size() <= j.inventory.size(),
        "inventory size");
  const bool full = q.scope == Scope::Full;
  check(!full || q.selection.empty(), "ambiguous full selection");
  Plan p;
  std::set<std::string> ids, paths{fold(receipt), fold(links), fold(manifest)},
      dirs;
  rc_input::DependencyGraph graph;
  std::vector<fs::path> roots;
  for (auto &item : j.inventory) {
    identifier(item.id);
    safe(item.relativePath);
    check(ids.insert(item.id).second && rc_plan::validSha256(item.sha256),
          "duplicate ID or invalid hash");
    auto path = fold(item.relativePath);
    check(paths.insert(path).second && !dirs.contains(path),
          "duplicate or conflicting path");
    for (auto parent = fs::path(path).parent_path(); !parent.empty();
         parent = parent.parent_path()) {
      auto s = parent.generic_string();
      check(!paths.contains(s), "directory collision");
      dirs.insert(s);
    }
    check(graph.add_asset({item.id, rc_input::classify(item.relativePath), 0}),
          "graph node");
    if (full || j.keepContext)
      roots.emplace_back(item.id);
  }
  size_t edges = 0;
  for (auto &item : j.inventory)
    for (auto &dep : item.dependencies) {
      check(++edges <= 500000 && ids.contains(dep) &&
                graph.add_dependency(item.id, dep),
            "missing or duplicate dependency");
    }
  for (const auto &id : q.selection) {
    check(ids.contains(id) && p.selected.insert(id).second, "selection");
    if (!j.keepContext)
      roots.emplace_back(id);
  }
  if (full)
    p.selected = ids;
  std::set<std::string> editing;
  for (auto &e : j.edits)
    check(p.selected.contains(e.id) && editing.insert(e.id).second &&
              e.replacement.size() <= j.maxBuffer,
          "edit outside selection, duplicate or oversized");
  check(q.mode == Mode::Local || !j.edits.empty(), "AI requires an edit");
  // Resolve cycles iteratively once. Feed only the closed set to the original
  // acyclic planner.
  auto closure = graph.resolve(roots);
  check(closure.complete(), "incomplete selection");
  rc_plan::CloneRequest r;
  r.projectId = j.sourceId;
  r.sourceRevision = j.revision;
  r.destinationProjectId = j.targetId;
  r.mode = full ? rc_plan::Mode::ReCreateFull : rc_plan::Mode::ReEditSelective;
  for (auto item : j.inventory)
    if (closure.assets.contains(item.id)) {
      check(item.licence == rc_plan::LicenceState::Approved,
            "unapproved asset");
      p.keys.emplace(item.id, j.targetId + "/" + item.id);
      if (!full)
        r.selectedIds.push_back(item.id);
      item.dependencies.clear();
      item.sha256 = fold(item.sha256);
      r.inventory.push_back(std::move(item));
    }
  p.files = rc_plan::makePlan(r);
  check(p.files && p.files.requiredReviewIds.empty() &&
            p.files.items.size() == closure.assets.size(),
        p.files.message);
  return p;
}
namespace {
struct Lease {
  Ledger &ledger;
  uint64_t id;
  Lease(Ledger &pool, uint64_t bytes) : ledger(pool) {
    static std::atomic<uint64_t> serial{};
    auto result = pool.reserve(resources::Category::CloneOperations, bytes,
                               "ReCore/" + std::to_string(++serial));
    check(bool(result), "shared memory admission");
    id = result.reservationId;
  }
  ~Lease() { ledger.release(id); }
};
struct Stage {
  fs::path path;
  explicit Stage(fs::path p) : path(std::move(p)) {
    check(fs::create_directory(path), "staging collision");
  }
  ~Stage() {
    std::error_code ec;
#ifdef _WIN32
    try {
      for (auto &entry : fs::recursive_directory_iterator(path))
        if (entry.is_regular_file() && !entry.is_symlink())
          fs::permissions(entry.path(), fs::perms::owner_write,
                          fs::perm_options::add, ec);
    } catch (...) {
    }
#endif
    fs::remove_all(path, ec);
  }
};
void publish(const fs::path &from, const fs::path &to) {
#ifdef _WIN32
  check(MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != 0,
        "publish conflict");
#elif defined(__linux__)
  check(syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(),
                RENAME_NOREPLACE) == 0,
        "publish conflict");
#else
  (void)from;
  (void)to;
  throw std::runtime_error("exclusive directory publish unavailable");
#endif
}
Hashes hashFiles(const fs::path &root, const Plan &plan, const Job &j,
                 bool source) {
  auto &items = plan.files.items;
  std::atomic<size_t> next{};
  std::vector<std::string> results(items.size());
  auto worker = [&] {
    for (size_t i = next++; i < items.size(); i = next++) {
      check(!j.stop.stop_requested(), "cancelled");
      auto &item = items[i];
      auto path = root / item.sourcePath;
      inspect(path);
      check(fs::is_regular_file(path), "not a file");
      results[i] = sha(path);
      if (source)
        check(results[i] == item.sourceSha256, "source drift");
    }
  };
  std::vector<std::future<void>> tasks;
  for (size_t i = 1; i < std::min<size_t>(j.workers, items.size()); ++i)
    tasks.push_back(std::async(std::launch::async, worker));
  worker();
  for (auto &t : tasks)
    t.get();
  Hashes out;
  for (size_t i = 0; i < items.size(); ++i)
    out.emplace(items[i].sourcePath, results[i]);
  return out;
}
std::string transform(const Host &h, const Job &j, const Edit &e,
                      std::string_view original, unsigned &fallbacks) {
  auto &q = j.request;
  auto valid = [&](std::string_view x) {
    return !x.empty() && x.size() <= j.maxBuffer &&
           (!h.validate || h.validate(e.id, x));
  };
  auto attempt = [&](const Transform &fn) -> std::string {
    if (fn)
      try {
        auto x = fn(j.route, e.id, original, e.replacement);
        if (valid(x))
          return x;
      } catch (const std::exception &) {
      }
    return {};
  };
  if (q.mode != Mode::Local) {
    bool allow = !h.paid || h.approveCost;
    auto selected = rc_input::route(
        {Mode::AI, false, allow && !q.online_provider && bool(h.localAI),
         allow && q.online_provider && bool(h.onlineAI), q.allow_online});
    std::string x;
    if (selected == rc_input::Provider::local_ai)
      x = attempt(h.localAI);
    if (selected == rc_input::Provider::online_ai)
      x = attempt(h.onlineAI);
    if (!x.empty())
      return x;
    check(q.mode == Mode::Hybrid, "AI unavailable, unapproved or invalid");
    ++fallbacks;
  }
  if (h.device != Device::CPU) {
    auto x = attempt(h.accelerated);
    if (!x.empty())
      return x;
    ++fallbacks;
  }
  check(valid(e.replacement), "native replacement invalid");
  return e.replacement;
}
std::string listing(const Hashes &hashes) {
  std::ostringstream out;
  for (auto &[path, digest] : hashes)
    out << digest << "  " << path << '\n';
  return out.str();
}
} // namespace
bool verify(const Revision &r) {
  try {
    inspect(r.root);
    auto index = r.root / receipt;
    inspect(index);
    if (!fs::is_regular_file(index) || sha(index) != r.seal)
      return false;
    Hashes found;
    for (auto &entry : fs::recursive_directory_iterator(r.root)) {
      inspect(entry.path());
      if (entry.is_directory())
        continue;
      if (!entry.is_regular_file())
        return false;
      if (entry.path() != index)
        found.emplace(entry.path().lexically_relative(r.root).generic_string(),
                      sha(entry.path()));
    }
    return found.contains(links) && found.contains(manifest) &&
           listing(found) == read(index, 64000000);
  } catch (...) {
    return false;
  }
}
Revision commit(const Job &j, const Host &h) {
  auto &q = j.request;
  check(!j.stop.stop_requested() && unsigned(h.device) <= 2,
        "cancelled or invalid device");
  check(j.inventory.size() <= 100000 && j.maxBuffer <= 256ULL * 1024 * 1024 &&
            j.workers <= 8,
        "job limits");
  uint64_t estimate = 1048576 + uint64_t(j.workers) * 131072 +
                      uint64_t(j.inventory.size()) * 4096;
  for (auto &a : j.inventory) {
    check(a.dependencies.size() <= 500000, "dependency count");
    estimate += a.dependencies.size() * 384ULL;
  }
  if (!j.edits.empty())
    estimate += 3 * j.maxBuffer;
  if (h.updateProject)
    estimate += 128ULL << 20;
  Lease lease(h.ledger, estimate);
  auto plan = preview(j);
  inspect(q.source);
  auto requested = fs::absolute(q.destination);
  safe(requested.filename().string());
  inspect(requested.parent_path());
  auto root = fs::canonical(q.source),
       parent = fs::canonical(requested.parent_path());
  auto dest = parent / requested.filename();
  check(fs::is_directory(root) && fs::is_directory(parent), "invalid roots");
  for (auto p = parent;; p = p.parent_path()) {
    check(!fs::equivalent(root, p), "destination inside source");
    if (p == p.root_path())
      break;
  }
  check(fs::symlink_status(dest).type() == fs::file_type::not_found,
        "destination occupied");
  auto before = hashFiles(root, plan, j, true);
  static std::atomic<unsigned long long> serial{};
  Stage work(parent /
             (".mtb-recore-" +
              std::to_string(
                  std::chrono::steady_clock::now().time_since_epoch().count()) +
              "-" + std::to_string(++serial)));
  auto stage = work.path / "revision";
  auto result = rc_plan::executeClonePlan(
      plan.files, root, stage,
      [&](const fs::path &p, std::string &out, std::string &) {
        if (j.stop.stop_requested())
          return false;
        out = sha(p);
        return true;
      });
  check(bool(result), result.message);
  auto expected = before;
  unsigned fallback = 0;
  std::map<std::string, const Item *> byID;
  for (auto &item : j.inventory)
    byID[item.id] = &item;
  auto metadata = stage / manifest;
  expected[manifest] = sha(metadata);
  for (auto &e : j.edits) {
    check(!j.stop.stop_requested(), "cancelled");
    auto &path = byID.at(e.id)->relativePath;
    check(path != h.projectFile, "cannot replace project metadata directly");
    auto file = stage / path;
    auto output = transform(h, j, e, read(file, j.maxBuffer), fallback);
    fs::permissions(file, fs::perms::owner_write, fs::perm_options::add);
    write(file, output);
    check(read(file, j.maxBuffer) == output, "replacement mismatch");
    expected[path] = sha(file);
  }
  if (h.updateProject) {
    check(expected.contains(h.projectFile) && before.contains(h.projectFile),
          "missing project file");
    auto file = stage / h.projectFile;
    fs::permissions(file, fs::perms::owner_write, fs::perm_options::add);
    h.updateProject(stage, before, expected);
    expected[h.projectFile] = sha(file);
  }
  std::ostringstream graph;
  graph << "ReCore 1\n"
        << unsigned(j.route.studio) << ' ' << unsigned(j.route.profile) << ' '
        << unsigned(j.route.engine) << ' ' << unsigned(q.mode) << ' '
        << fallback << '\n';
  for (auto &[id, key] : plan.keys) {
    auto &a = *byID.at(id);
    graph << key << '\t' << a.relativePath << '\t'
          << plan.selected.contains(id);
    auto edges = a.dependencies;
    std::sort(edges.begin(), edges.end());
    for (auto &dep : edges)
      graph << '\t' << plan.keys.at(dep);
    graph << '\n';
  }
  write(stage / links, graph.str());
  expected[links] = sha(stage / links);
  write(stage / receipt, listing(expected));
  Revision r{stage, sha(stage / receipt), fallback};
  check(verify(r), "staged verification failed");
  check(hashFiles(root, plan, j, true) == before, "source drift");
  check(!j.stop.stop_requested(), "cancelled before publish");
  r.root = dest;
  publish(stage, dest);
  return r;
}
void History::accept(Revision r) {
  check(verify(r), "invalid checkpoint");
  auto next = versions;
  if (!next.empty())
    next.resize(at + 1);
  next.push_back(std::move(r));
  versions.swap(next);
  at = versions.size() - 1;
}
const Revision &History::current() const { return versions.at(at); }
const Revision &History::move(int d) {
  check((d == -1 && at > 0) || (d == 1 && at + 1 < versions.size()),
        "history boundary");
  const size_t target = d < 0 ? at - 1 : at + 1;
  check(verify(versions[target]), "damaged checkpoint");
  at = target;
  return current();
}
} // namespace mtb::recore
