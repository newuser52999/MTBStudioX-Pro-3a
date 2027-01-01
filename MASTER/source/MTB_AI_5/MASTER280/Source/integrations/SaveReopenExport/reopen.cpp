// © 2026 MTBSTUDIOX
#include "reopen.hpp"
#include <charconv>
#include <cmath>
#include <deque>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <sys/stat.h>
#include <sys/syscall.h>
#endif
namespace mtb::resume {
namespace {
using namespace std::chrono_literals;
constexpr char cursor_name[] = "MTB/Resume/1";
constexpr Matrix identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
void ensure(bool ok, const std::string &msg) {
  if (!ok)
    throw p::Error(msg);
}
void running(const Control &c) {
  ensure(c.phase != Phase::Cancelled, "cancelled");
}
Stamp stamp(const fs::path &f) {
  ensure(data::directories(f.parent_path()) && data::plain(f, false, false),
         "missing or unsafe file: " + path_generic_utf8(f.filename()));
  Stamp result{fs::last_write_time(f), fs::file_size(f)};
#ifdef _WIN32
  HANDLE handle = CreateFileW(f.c_str(), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  ensure(handle != INVALID_HANDLE_VALUE, "cannot inspect staged file");
  BY_HANDLE_FILE_INFORMATION id{};
  FILE_BASIC_INFO basic{};
  const bool ok = GetFileInformationByHandle(handle, &id) &&
                  GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof basic);
  CloseHandle(handle);
  ensure(ok && !(basic.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT |
                                         FILE_ATTRIBUTE_DIRECTORY)),
         "unstable staged file");
  result.volume = id.dwVolumeSerialNumber;
  result.object = (std::uint64_t(id.nFileIndexHigh) << 32) | id.nFileIndexLow;
  result.changed = std::uint64_t(basic.ChangeTime.QuadPart);
#elif defined(__linux__)
  struct stat info{};
  ensure(::lstat(f.c_str(), &info) == 0 && S_ISREG(info.st_mode),
         "cannot inspect staged file");
  result.volume = info.st_dev;
  result.object = info.st_ino;
  result.changed = std::uint64_t(info.st_ctim.tv_sec);
  result.fraction = std::uint64_t(info.st_ctim.tv_nsec);
#else
  // Other hosts retain the original timestamp and length checks.
#endif
  return result;
}
Matrix multiply(const Matrix &a, const Matrix &b) {
  Matrix c{};
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
      double sum = 0;
      for (int k = 0; k < 4; k++)
        sum += a[4 * i + k] * b[4 * k + j];
      ensure(std::isfinite(sum), "composed transform overflow");
      c[4 * i + j] = sum;
    }
  return c;
}
Matrix transform(const std::vector<double> &v) {
  double x = v[3], y = v[4], z = v[5], w = v[6];
  Matrix a{1 - 2 * (y * y + z * z),
           2 * (x * y - z * w),
           2 * (x * z + y * w),
           v[0],
           2 * (x * y + z * w),
           1 - 2 * (x * x + z * z),
           2 * (y * z - x * w),
           v[1],
           2 * (x * z - y * w),
           2 * (y * z + x * w),
           1 - 2 * (x * x + y * y),
           v[2],
           0,
           0,
           0,
           1};
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 3; c++)
      a[4 * r + c] *= v[7 + c];
  return a;
}
bool spatial(Kind k) {
  return k == Kind::Transform || k == Kind::Skeleton || k == Kind::Accessory;
}
Runtime bind(p::Project &project, Progress &progress) {
  Runtime out;
  auto &s = project.engine->project();
  auto &d = project.edits;
  auto &nodes = d.nodes;
  for (auto &a : s.assets().records()) {
    running(progress.control);
    auto resource = utf8_path(a.relative_source);
    if (ac::path_key(path_utf8(resource.extension())) == ".mtbxstate") {
      auto path = project.engine->project_asset_root() / resource;
      auto length = stamp(path).size;
      ensure(length && length <= 128ull << 20 && out.physics.size() < 16,
             "MTBX checkpoint budget");
      std::string bytes(size_t(length), '\0');
      std::ifstream in(path, std::ios::binary);
      auto runtime = std::make_unique<physics45::Runtime>();
      ensure(in.read(bytes.data(), bytes.size()) && in.peek() == EOF &&
                 runtime->recover(bytes) && runtime->checkpoint() == bytes,
             "invalid MTBX checkpoint");
      out.physics.emplace(a.id, std::move(runtime));
    }
    const auto &name = a.logical_name;
    // MTB/<studio>/<producer>/<mode>/<resource>
    if (name.size() > 10 && name.starts_with("MTB/") && name[5] == '/' &&
        name[7] == '/' && name[9] == '/' && name[4] >= '0' && name[4] <= '4' &&
        name[6] >= '0' && name[6] <= '7' && name[8] >= '0' && name[8] <= '2')
      out.outputs[name[6] - '0'].push_back(a.id);
  }
  std::map<Id, std::vector<Id>> children;
  std::deque<Id> queue;
  for (auto &[id, n] : nodes) {
    if (!n.parent)
      queue.push_back(id);
    else
      children[n.parent].push_back(id);
    if (id == cursor_id) {
      ensure(n.kind == Kind::Checkpoint && n.name == cursor_name &&
                 n.parent == 0 && n.links.size() <= 1 && n.assets.size() <= 1 &&
                 n.opaque.empty() && n.values.at(0) <= 4,
             "invalid resume marker");
      out.cursor = {n.tick, n.seed, n.links.empty() ? 0 : n.links[0],
                    n.assets.empty() ? 0 : n.assets[0],
                    ac::Studio(unsigned(n.values[0]))};
      ensure(out.cursor.selected_node != cursor_id,
             "recursive resume selection");
    }
  }
  // Iterative ownership traversal. Non-owner links can be cyclic.
  std::map<Id, Id> nearest;
  while (!queue.empty()) {
    running(progress.control);
    auto id = queue.front();
    queue.pop_front();
    auto &n = nodes.at(id);
    Id owner = n.parent ? nearest.at(n.parent) : 0;
    if (spatial(n.kind)) {
      auto &parent = owner ? out.world.at(owner) : identity;
      out.world.emplace(id, multiply(parent, transform(n.values)));
      owner = id;
    }
    nearest.emplace(id, owner);
    out.order.push_back(id);
    // The reserved editor cursor shares the V80 wire kind with gameplay
    // checkpoints. Keep it out of the game checkpoint lookup.
    if (id != cursor_id)
      out.kinds[n.kind].push_back(id);
    if (n.kind == Kind::Knowledge)
      out.knowledge.insert(n.name);
    for (auto asset : n.assets)
      out.uses[asset].push_back(id);
    if (auto i = children.find(id); i != children.end())
      queue.insert(queue.end(), i->second.begin(), i->second.end());
    ++progress.bound;
  }
  ensure(out.order.size() == nodes.size(), "disconnected hierarchy");
  for (auto &[id, n] : nodes)
    if (n.kind == Kind::Physics) {
      for (auto asset : n.assets)
        if (auto it = out.physics.find(asset); it != out.physics.end())
          ensure(unsigned(it->second->config().solver.backend) + 1 ==
                     n.values.at(0),
                 "solver profile mismatch");
    }
  auto &clock = s.media_playback();
  ensure(clock.timeline() == &s.media_timeline(), "unbound timeline");
  if (nodes.contains(cursor_id))
    ensure(clock.seek(out.cursor.playhead_ms),
           "saved playhead beyond timeline");
  clock.pause();
  return out;
}
void limits(const Options &o) {
  ensure(o.backups <= 20 && o.manifestLimit &&
             o.manifestLimit <= detail::project_limit && o.nodeLimit <= 100000,
         "invalid reopen limits");
}
struct Manifest {
  std::unique_ptr<Engine> head;
  unsigned version = 0;
  Stamp initial;
  data::Paths files;
};
Manifest inspect(const fs::path &f, const Options &o) {
  limits(o);
  Manifest m;
  m.initial = stamp(f);
  ensure(m.initial.size > 0 && m.initial.size <= o.manifestLimit,
         "manifest byte budget");
  std::ifstream input(f, std::ios::binary);
  std::string header;
  std::getline(input, header);
  std::istringstream first(header);
  std::string magic, rest;
  ensure((first >> magic >> m.version) && magic == "MTBHYBRID" &&
             m.version >= 1 && m.version <= 9 && !(first >> rest),
         "unsupported project header");
  input.clear();
  input.seekg(0);
  m.head = std::make_unique<Engine>();
  ensure(m.head->load_project(input), "invalid project records");
  m.head->set_project_asset_root(f.parent_path());
  auto &s = m.head->project();
  ensure(!o.requireIndex || s.assets().find(p::indexId),
         "required preservation index absent");
  ensure(portable_inputs(s, f.parent_path(), m.files),
         "incomplete or unsafe dependencies");
  for (auto &rel : m.files)
    p::check_resource(rel);
  return m;
}
// ReCore sidecars are read-only. Check only the declared files, never
// recursively enumerate the surrounding project or local AI profile.
void companions(Workspace &w, const Options &o, Progress &pr) {
  auto root = w.source.parent_path();
  auto add = [&](const fs::path &path) {
    auto [it, inserted] = w.snapshot.emplace(path, stamp(path));
    if (inserted) {
      ensure(it->second.size <= o.resourceLimit - pr.control.total.load(),
             "companion budget");
      pr.control.total += it->second.size;
    }
    return it->second.size;
  };
  auto prefs = detail::suffixed_path(w.source, ".editor.json");
  // A bookmark may have a different V9 filename after relocation. Recover
  // its one explicitly registered companion without scanning the directory.
  if (fs::symlink_status(prefs).type() == fs::file_type::not_found) {
    w.absentCompanions.push_back(prefs);
    bool found = false;
    for (auto &[f, _] : w.snapshot)
      if (f.parent_path() == root &&
          ac::path_key(path_utf8(f.filename())).ends_with(".editor.json")) {
        ensure(!found, "ambiguous editor settings");
        found = true;
        prefs = f;
      }
  }
  if (fs::symlink_status(prefs).type() != fs::file_type::not_found) {
    auto size = add(prefs);
    ensure(size <= 1u << 20, "editor settings budget");
    w.editorSettings.resize(size);
    std::ifstream in(prefs, std::ios::binary);
    ensure(in.read(w.editorSettings.data(), size) && in.peek() == EOF,
           "editor settings changed");
  }
  auto receipt = root / "MTB_RECORE_SHA256";
  if (fs::symlink_status(receipt).type() == fs::file_type::not_found) {
    ensure(o.receipt.empty() &&
               fs::symlink_status(root / "MTB_RECORE_LINKS").type() ==
                   fs::file_type::not_found,
           "expected ReCore receipt missing");
    w.absentCompanions.push_back(receipt);
    w.absentCompanions.push_back(root / "MTB_RECORE_LINKS");
    return;
  }
  ensure(add(receipt) <= 64000000, "ReCore receipt budget");
  w.revisionDigest = p::resource_digest(receipt);
  ensure(o.receipt.empty() || o.receipt == w.revisionDigest,
         "ReCore revision mismatch");
  std::ifstream in(receipt, std::ios::binary);
  std::string row;
  data::Paths declared;
  while (std::getline(in, row)) {
    running(pr.control);
    ensure(row.size() > 66 && row.size() <= 4162 && row.substr(64, 2) == "  " &&
               declared.size() < 100000,
           "bad ReCore entry");
    auto rel = utf8_path(row.substr(66));
    p::check_resource(rel);
    ensure(declared.insert(rel).second, "duplicate ReCore path");
    add(root / rel);
    ensure(p::resource_digest(root / rel) == row.substr(0, 64),
           "ReCore dependency changed");
  }
  ensure(in.eof() && !in.bad() && declared.contains("MTB_RECORE_LINKS") &&
             declared.contains("MTB_CLONE_MANIFEST.txt"),
         "incomplete ReCore receipt");
  for (auto &[path, info] : w.snapshot)
    if (path != receipt)
      ensure(declared.contains(path.lexically_relative(root)),
             "unlisted ReCore dependency");
}
Session load(const fs::path &file, const Options &o, Progress &pr) {
  auto m = inspect(file, o);
  auto result = std::make_unique<Workspace>();
  auto &w = *result;
  w.source = file;
  w.version = m.version;
  w.snapshot.emplace(file, m.initial);
  auto &c = pr.control;
  c.manifestBytes = m.initial.size;
  c.total = 0;
  c.bytes = 0;
  pr.files = 0;
  pr.bound = 0;
  for (auto &rel : m.files) {
    running(c);
    auto path = file.parent_path() / rel;
    auto info = stamp(path);
    ensure(info.size <= o.resourceLimit - c.total.load(),
           "resource byte budget");
    ensure(w.snapshot.emplace(path, info).second, "manifest used as resource");
    c.total += info.size;
  }
  companions(w, o, pr);
  m.head.reset(); // release the preflight catalogue before decoding media
  running(c);
  ensure(c.step(Phase::Checking), "cancelled");
  auto e = std::make_unique<Engine>();
  ensure(e->load_project_file(file, o.manifestLimit),
         "V9 media or binding validation failed");
  running(c);
  bool sealed = e->project().assets().find(p::indexId) != nullptr;
  auto d = p::read(*e, o.requireIndex);
  ensure(d.nodes.size() <= o.nodeLimit, "record budget");
  for (auto &[path, info] : w.snapshot)
    if (path != file) {
      ensure(stamp(path) == info, "resource changed during reopen");
      c.bytes += info.size;
      ++pr.files;
      if (pr.files % 16 == 0)
        ensure(c.step(Phase::Checking), "cancelled");
    }
  w.project = {std::move(e), std::move(d), sealed};
  w.runtime = bind(w.project, pr);
  ensure(stamp(file) == m.initial, "manifest changed during reopen");
  running(c);
  return result;
}
} // namespace
void remember(Document &d, const Cursor &cursor) {
  ensure(
      unsigned(cursor.studio) < 5 && cursor.selected_node != cursor_id &&
          (!cursor.selected_node || d.nodes.contains(cursor.selected_node)) &&
          cursor.selected_asset != p::indexId,
      "invalid selection");
  auto prior = d.nodes.find(cursor_id);
  ensure(prior == d.nodes.end() || (prior->second.kind == Kind::Checkpoint &&
                                    prior->second.name == cursor_name),
         "reserved resume ID occupied");
  Node n;
  n.kind = Kind::Checkpoint;
  n.name = cursor_name;
  n.tick = cursor.playhead_ms;
  n.seed = cursor.simulation_tick;
  n.values = {double(unsigned(cursor.studio))};
  if (cursor.selected_node)
    n.links.push_back(cursor.selected_node);
  if (cursor.selected_asset)
    n.assets.push_back(cursor.selected_asset);
  d.nodes.insert_or_assign(cursor_id, std::move(n));
}
std::vector<Id> Runtime::active(const Document &d, Kind kind,
                                double time) const {
  ensure(std::isfinite(time) &&
             (kind == Kind::Animation || kind == Kind::Dialogue ||
              kind == Kind::Timeline || kind == Kind::Transition),
         "invalid time query");
  std::vector<Id> hits;
  auto i = kinds.find(kind);
  if (i != kinds.end())
    for (auto id : i->second) {
      auto &v = d.nodes.at(id).values;
      if (v.at(0) <= time && time < v.at(1))
        hits.push_back(id);
    }
  return hits;
}
bool Workspace::unchanged() const {
  try {
    for (const auto &f : absentCompanions)
      if (fs::symlink_status(f).type() != fs::file_type::not_found)
        return false;
    for (auto &[f, info] : snapshot)
      if (stamp(f) != info)
        return false;
    return true;
  } catch (...) {
    return false;
  }
}
std::vector<char> Workspace::range(Id id, std::uintmax_t offset,
                                   size_t bytes) const {
  auto a = project.engine->project().assets().find(id);
  ensure(a && id != p::indexId && bytes && bytes <= 4u << 20,
         "invalid streaming request");
  auto file = source.parent_path() / utf8_path(a->relative_source);
  auto info = snapshot.at(file);
  ensure(stamp(file) == info && offset <= info.size &&
             bytes <= info.size - offset,
         "stale or invalid resource range");
  std::ifstream in(file, std::ios::binary);
  std::vector<char> out(bytes);
  ensure(in.seekg(std::streamoff(offset)) &&
             in.read(out.data(), std::streamsize(bytes)) && stamp(file) == info,
         "resource stream failed");
  return out;
}
Attempt stage(const fs::path &source, Options o,
              std::shared_ptr<Progress> progress) {
  Attempt a;
  a.progress = progress ? progress : std::make_shared<Progress>();
  auto &pr = *a.progress;
  auto &c = pr.control;
  try {
    limits(o);
    ensure(!source.empty() && source.has_filename(), "empty project path");
    auto main = fs::absolute(source).lexically_normal();
    ensure(data::directories(main.parent_path()) &&
               data::relative(main.filename()),
           "unsafe project location");
    std::vector<fs::path> candidates{main};
    if (o.sources != Options::Sources::OnlyPrimary) {
      candidates =
          sm::collect_project_recovery_candidates(main, o.backups, true);
      if (o.sources == Options::Sources::ManualFirst) {
        auto pos = std::find(candidates.begin(), candidates.end(), main);
        std::rotate(candidates.begin(), pos, candidates.end());
      }
    }
    for (auto &f : candidates) {
      if (f != main && fs::symlink_status(f).type() == fs::file_type::not_found)
        continue;
      if (!c.step(Phase::Planning))
        break;
      ++pr.attempts;
      try {
        a.next = load(f, o, pr);
        a.next->recovered = f != main;
        return a;
      } catch (const std::exception &e) {
        a.issues.push_back({f, e.what()});
      }
      if (c.phase == Phase::Cancelled)
        break;
    }
  } catch (const std::exception &e) {
    a.issues.push_back({source, e.what()});
  }
  c.fail(Fault::Invalid);
  return a;
}
bool install(Session &active, Attempt &a, const Binder &bindHost) {
  if (!a.next || !a.progress)
    return false;
  auto &c = a.progress->control;
  try {
    running(c);
    ensure(!active || !active->project.engine->asset_imports().busy(),
           "live import busy");
    ensure(!bindHost || bindHost(*a.next), "host declined staged state");
    ensure(a.next->unchanged(), "files changed before install");
    ensure(c.step(Phase::Committing), "cancelled");
    active.swap(a.next);
    a.next.reset();
    c.published = true;
    c.step(Phase::Complete);
    return true;
  } catch (const std::exception &e) {
    a.issues.push_back({a.next->source, e.what()});
  } catch (...) {
    a.issues.push_back({a.next->source, "host binding exception"});
  }
  a.next.reset();
  return c.fail(Fault::Invalid);
}
bool Worker::start(fs::path f, std::uint64_t revision, Options o) {
  if (busy())
    return false;
  issues.clear();
  requested = revision;
  status = std::make_shared<Progress>();
  task =
      std::async(std::launch::async, [f = std::move(f), o, progress = status] {
        return stage(f, o, progress);
      });
  return true;
}
bool Worker::cancel() { return busy() && status->control.cancel(); }
Result Worker::finish(Session &live, std::uint64_t current, bool wait,
                      const Binder &host) {
  if (!busy())
    return Result::Invalid;
  if (!wait && task.wait_for(0ms) != std::future_status::ready)
    return Result::Busy;
  auto a = task.get();
  if (requested != current) {
    a.issues.push_back({{}, "superseded request"});
    status->control.cancel();
  }
  bool ok = install(live, a, host);
  issues = std::move(a.issues);
  if (ok)
    return Result::Ok;
  return status->control.phase == Phase::Cancelled ? Result::Cancelled
                                                   : Result::ReopenFailed;
}
Attempt revision(const History &history, const std::string &label,
                 const fs::path &fresh, Options o) {
  Control c;
  if (history.restore(label, fresh, c) != Result::Ok) {
    Attempt a;
    a.issues.push_back({fresh, "history restore failed"});
    return a;
  }
  return stage(fresh / "Project.mtb", o);
}
namespace {
std::string fnv(const fs::path &f) {
  std::uint64_t h;
  ensure(data::file_hash(f, h), "could not read candidate");
  char b[32]{};
  std::snprintf(b, sizeof b, "fnv1a64:%016llx",
                static_cast<unsigned long long>(h));
  return b;
}
std::string keyFor(const fs::path &f, bool sha) {
  return sha ? "sha256:" + p::resource_digest(f) : fnv(f);
}
struct Temporary {
  fs::path root;
  bool published = false;
  explicit Temporary(const fs::path &destination) {
    auto folder = detail::suffixed_path(destination, ".relinking");
    ensure(fs::create_directory(folder), "relink staging folder occupied");
    root = folder;
  }
  ~Temporary() {
    if (!published) {
      std::error_code ec;
      fs::remove_all(root, ec);
    }
  }
  void finish(const fs::path &dest) {
#ifdef _WIN32
    ensure(MoveFileExW(root.c_str(), dest.c_str(), MOVEFILE_WRITE_THROUGH) != 0,
           "repair destination occupied");
#elif defined(__linux__)
    ensure(::syscall(SYS_renameat2, AT_FDCWD, root.c_str(), AT_FDCWD,
                     dest.c_str(), 1u) == 0,
           "repair destination occupied");
#else
    throw p::Error("unsupported platform");
#endif
    published = true;
  }
};
} // namespace
Repair repair(const fs::path &source, const fs::path &search,
              const fs::path &fresh, Control &c, Options o) {
  struct End {
    Control &c;
    ~End() {
      if (c.phase != Phase::Complete && c.phase != Phase::Failed)
        c.fail(Fault::Invalid);
    }
  } end{c};
  ensure(c.step(Phase::Planning), "cancelled");
  ensure(!source.empty() && !search.empty() && !fresh.empty() &&
             data::relative(fresh.filename()),
         "explicit paths required");
  auto file = fs::absolute(source).lexically_normal(),
       origin = file.parent_path();
  auto root = fs::absolute(search).lexically_normal(),
       dest = fs::absolute(fresh).lexically_normal();
  ensure(root != root.root_path() && data::directories(root) &&
             data::plain(root, true, false),
         "unsafe search root");
  p::check_resource(root.relative_path());
  ensure(data::directories(dest.parent_path()) &&
             data::plain(dest.parent_path(), true, false) &&
             fs::symlink_status(dest).type() == fs::file_type::not_found,
         "choose fresh destination");
  auto m = inspect(file, o);
  ensure(o.receipt.empty() &&
             fs::symlink_status(origin / "MTB_RECORE_LINKS").type() ==
                 fs::file_type::not_found &&
             fs::symlink_status(origin / "MTB_RECORE_SHA256").type() ==
                 fs::file_type::not_found,
         "recover sealed reconstruction with ReCore");
  auto prefs = detail::suffixed_path(file, ".editor.json");
  bool copySettings =
      fs::symlink_status(prefs).type() != fs::file_type::not_found;
  if (copySettings)
    ensure(stamp(prefs).size <= 1u << 20, "editor settings budget");
  // Keep known project notices even when a legacy producer left them
  // outside the asset catalogue. Never enumerate unrelated neighbours.
  for (auto name : {"Notices.txt", "License.txt"}) {
    if (fs::symlink_status(origin / name).type() != fs::file_type::not_found) {
      ensure(stamp(origin / name).size <= 128ull << 20, "notice file budget");
      ensure(*m.files.insert(name).first == name, "notice path alias");
    }
  }
  if (m.files.count(prefs.filename()))
    copySettings = false;
  auto &session = m.head->project();
  auto pins = p::stored_pins(*m.head);
  std::map<fs::path, std::string> expected;
  for (auto &a : session.assets().records()) {
    auto rel = utf8_path(a.relative_source);
    if (a.content_hash.starts_with("sha256:") ||
        a.content_hash.starts_with("fnv1a64:"))
      expected[rel] = a.content_hash;
  }
  // A sealed resource may be a companion of a generator group, with no
  // separate V9 asset record. Recover the entire pinned group.
  for (auto &[name, hash] : pins)
    if (!name.starts_with(":")) {
      auto path = utf8_path(name);
      p::check_resource(path);
      ensure(*m.files.insert(path).first == path, "ambiguous path");
      expected[path] = "sha256:" + hash;
    }
  std::map<fs::path, fs::path> selected;
  std::map<std::string, std::vector<fs::path>> missing;
  std::set<std::string> extensions;
  Repair report;
  for (auto &rel : m.files) {
    running(c);
    auto path = origin / rel;
    ensure(ac::path_key(path_generic_utf8(rel)) != "project.mtb",
           "manifest path collision");
    ensure(data::directories(path.parent_path()) &&
               data::plain(path, false, true),
           "unsafe original resource");
    auto it = expected.find(rel);
    if (data::plain(path, false, false) &&
        (it == expected.end() ||
         keyFor(path, it->second.starts_with("sha256:")) == it->second)) {
      selected[rel] = path;
      ++report.kept;
      continue;
    }
    ensure(it != expected.end() && rel.has_extension(),
           "cannot relink without a recorded digest");
    missing[it->second].push_back(rel);
    extensions.insert(ac::path_key(path_utf8(rel.extension())));
  }
  if (!missing.empty()) {
    std::uintmax_t scan = 0;
    bool needFNV = false, needSHA = false;
    for (auto &[key, _] : missing)
      if (key.starts_with("sha256:"))
        needSHA = true;
      else
        needFNV = true;
    for (fs::recursive_directory_iterator i(root), end;
         i != end && !missing.empty(); ++i) {
      running(c);
      ensure(++report.examined <= 50000, "search entry budget");
      auto path = i->path();
      bool dir = data::plain(path, true, false);
      if (i.depth() >= 16 || !dir)
        i.disable_recursion_pending();
      try {
        p::check_resource(path.lexically_relative(root));
      } catch (const p::Error &) {
        i.disable_recursion_pending();
        continue;
      }
      if (dir || !data::plain(path, false, false) ||
          !extensions.contains(ac::path_key(path_utf8(path.extension()))))
        continue;
      auto size = fs::file_size(path);
      ensure(size <= o.resourceLimit - scan, "search byte budget");
      scan += size;
      for (bool sha : {true, false}) {
        if (sha ? !needSHA : !needFNV)
          continue;
        auto match = missing.find(keyFor(path, sha));
        if (match == missing.end())
          continue;
        for (auto &rel : match->second) {
          selected[rel] = path;
          ++report.relinked;
        }
        missing.erase(match);
      }
    }
  }
  ensure(missing.empty(), "no exact match for one or more dependencies");
  c.total = 0;
  c.bytes = 0;
  for (auto &[rel, path] : selected) {
    auto size = stamp(path).size;
    ensure(size <= o.resourceLimit - c.total, "repair byte budget");
    c.total += size;
  }
  ensure(c.room(dest.parent_path(), m.initial.size),
         "insufficient repair space");
  detail::ProjectWriteGuard guard(dest);
  ensure(guard.acquired(), "repair destination busy");
  Temporary work(dest);
  for (auto &[rel, path] : selected) {
    auto to = work.root / rel;
    ensure(data::directories(to.parent_path()), "unsafe staging path");
    fs::create_directories(to.parent_path());
    io::NewFile out(to);
    std::ifstream input(path, std::ios::binary);
    ensure(out.valid() && input, "repair open failed");
    std::array<char, 65536> block;
    while (input) {
      ensure(c.step(Phase::Copying), "cancelled");
      input.read(block.data(), block.size());
      auto n = input.gcount();
      ensure(out.write(block.data(), size_t(n)), "repair write failed");
      c.bytes += n;
    }
    ensure(input.eof() && !input.bad() && out.close(true) &&
               detail::identical_files(path, to),
           "copy mismatch");
  }
  ensure(c.step(Phase::Checking), "cancelled");
  m.head->set_project_asset_root(work.root);
  auto target = work.root / "Project.mtb";
  if (copySettings) {
    auto destSettings = detail::suffixed_path(target, ".editor.json");
    ensure(fs::copy_file(prefs, destSettings, fs::copy_options::none) &&
               detail::identical_files(prefs, destSettings),
           "could not preserve editor settings");
  }
  ensure(m.head->save_project_file(target, 0),
         "repair manifest validation failed");
  o.sources = Options::Sources::OnlyPrimary;
  auto a = stage(target, o);
  ensure(a.next && a.next->version == 9 && a.next->unchanged() &&
             stamp(file) == m.initial,
         "repaired readback failed");
  a.next.reset();
  m.head.reset();
  ensure(c.step(Phase::Committing), "cancelled");
  work.finish(dest);
  c.published = true;
  ensure(io::flush(dest.parent_path(), true),
         "repair published with uncertain directory sync");
  c.step(Phase::Complete);
  return report;
}
} // namespace mtb::resume
