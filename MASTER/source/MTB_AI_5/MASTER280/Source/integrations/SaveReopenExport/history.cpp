// © 2026 MTBSTUDIOX
#include "history.hpp"
#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <openssl/evp.h>
#include <set>
#include <stdexcept>
#include <string_view>
#include <zlib.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

namespace mtb::save {
namespace {
namespace storage = hybrid::storage;
constexpr std::size_t limit = 64u << 20;
using View = std::string_view;
struct Failure {
  Result result;
};
void check(bool ok, Result r = Result::Invalid) {
  if (!ok)
    throw Failure{r};
}
std::string digest(View bytes) {
  unsigned char data[EVP_MAX_MD_SIZE];
  unsigned int n = 0;
  check(EVP_Digest(bytes.data(), bytes.size(), data, &n, EVP_sha256(),
                   nullptr) == 1 &&
        n == 32);
  constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(64);
  for (unsigned i = 0; i < n; i++) {
    out += hex[data[i] >> 4];
    out += hex[data[i] & 15];
  }
  return out;
}
bool missing(const fs::path &f) {
  return fs::symlink_status(f).type() == fs::file_type::not_found;
}
std::string read(const fs::path &file, std::size_t max) {
  check(storage::plain(file, false, false));
  auto size = fs::file_size(file);
  check(size && size <= max);
  std::string data(static_cast<std::size_t>(size), 0);
  std::ifstream in(file, std::ios::binary);
  check(bool(in.read(data.data(), static_cast<std::streamsize>(size))) &&
        in.peek() == EOF && !in.bad());
  return data;
}
void publish(const fs::path &from, const fs::path &to) {
  check(missing(to), Result::Exists);
#ifdef _WIN32
  check(MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != 0,
        Result::WriteFailed);
#elif defined(__linux__)
  check(::syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(),
                  1u) == 0,
        Result::WriteFailed);
#else
  throw Failure{Result::WriteFailed};
#endif
  check(io::flush(to.parent_path(), true), Result::DurabilityUncertain);
}
// The store guard serializes cooperating writers. An interrupted .part is
// never reused, interpreted as a checkpoint, or removed by a later attempt.
fs::path next_temp(const fs::path &dir) {
  for (unsigned i = 0; i < 256; ++i) {
    auto p = dir / (".pending-" + std::to_string(i));
    if (missing(p))
      return p;
  }
  throw Failure{Result::Busy};
}
void put(const fs::path &dest, View data, std::uintmax_t reserve) {
  auto free = fs::space(dest.parent_path()).available;
  check(free != std::uintmax_t(-1) && reserve <= free &&
            data.size() <= free - reserve,
        Result::NoSpace);
  auto temp = next_temp(dest.parent_path());
  io::NewFile out(temp);
  check(out.valid() && out.write(data.data(), data.size()) && out.close(true),
        Result::WriteFailed);
  check(read(temp, data.size()) == data, Result::WriteFailed);
  publish(temp, dest);
}
std::string unpack(const fs::path &path, const std::string &id,
                   std::size_t expected) {
  check(expected && expected <= History::block && id.size() == 64);
  auto data = read(path, History::block + 1);
  std::string plain;
  if (data.front() == 'R') {
    check(data.size() == expected + 1);
    plain = data.substr(1);
  } else {
    check(data.front() == 'Z');
    plain.resize(expected);
    uLongf n = static_cast<uLongf>(expected);
    uLong src = static_cast<uLong>(data.size() - 1);
    check(uncompress2(reinterpret_cast<Bytef *>(plain.data()), &n,
                      reinterpret_cast<const Bytef *>(data.data() + 1),
                      &src) == Z_OK &&
          n == expected && src == data.size() - 1);
  }
  check(digest(plain) == id);
  return plain;
}
void store_block(const fs::path &dir, View raw, std::string &index,
                 Stats &stats, Control &ctrl) {
  check(index.size() <= limit - 130, Result::TooLarge);
  auto id = digest(raw);
  auto dest = dir / id;
  if (!missing(dest)) {
    check(unpack(dest, id, raw.size()) == raw);
    ++stats.reused;
    ctrl.reused += raw.size();
  } else {
    uLongf n = compressBound(static_cast<uLong>(raw.size()));
    std::string encoded(n + 1, 'Z');
    check(compress2(reinterpret_cast<Bytef *>(encoded.data() + 1), &n,
                    reinterpret_cast<const Bytef *>(raw.data()),
                    static_cast<uLong>(raw.size()), Z_BEST_SPEED) == Z_OK);
    if (n + 16 < raw.size()) {
      encoded.resize(n + 1);
      ++stats.compressed;
    } else {
      encoded.assign(1, 'R');
      encoded.append(raw);
    }
    put(dest, encoded, ctrl.reserve);
    check(unpack(dest, id, raw.size()) == raw);
    stats.stored += encoded.size();
  }
  index += id;
  ++stats.blocks;
  ctrl.bytes += raw.size();
  check(ctrl.step(Phase::Copying), Result::Cancelled);
}
void header(std::string &text, const std::string &key, std::uint64_t n) {
  check(!key.empty() && key.size() <= 4096);
  text += std::to_string(key.size()) + " " + std::to_string(n) + "\n" + key;
  check(text.size() < limit - 65, Result::TooLarge);
}
void account(Stats &stats, std::uintmax_t n) {
  check(n <= History::maxLogical - stats.logical, Result::TooLarge);
  stats.logical += n;
  ++stats.files;
}
bool valid_root(const fs::path &root) {
  return root.has_filename() && storage::relative(root.filename()) &&
         storage::directories(root);
}
Result finish(Control &c, Result r) {
  if (r == Result::Ok || r == Result::Unchanged) {
    if (!c.step(Phase::Complete))
      return Result::Cancelled;
  } else if (r == Result::Cancelled)
    c.cancel();
  else
    c.fail(r == Result::NoSpace               ? Fault::Space
           : r == Result::Busy                ? Fault::Busy
           : r == Result::Exists              ? Fault::Conflict
           : r == Result::DurabilityUncertain ? Fault::Sync
                                              : Fault::IO);
  return r;
}
template <class F> Result attempt(Control &c, F f) {
  if (!c.step(Phase::Planning))
    return Result::Cancelled;
  try {
    return finish(c, f());
  } catch (const Failure &e) {
    return finish(c, e.result);
  } catch (const std::bad_alloc &) {
    return finish(c, Result::TooLarge);
  } catch (const std::exception &) {
    return finish(c, Result::WriteFailed);
  }
}
std::uint64_t number(View &text, char sep) {
  auto end = text.find(sep);
  check(end > 0 && end <= 20);
  std::uint64_t n = 0;
  auto p = std::from_chars(text.data(), text.data() + end, n);
  check(p.ec == std::errc{} && p.ptr == text.data() + end);
  text.remove_prefix(end + 1);
  return n;
}
View take(View &text, std::size_t length) {
  check(length <= text.size());
  auto out = text.substr(0, length);
  text.remove_prefix(length);
  return out;
}
struct File {
  fs::path relative;
  std::uint64_t size;
  View ids;
};
std::vector<File> decode(const std::string &raw, const std::string &name,
                         Control &c) {
  check(raw.size() > 64);
  View text(raw.data(), raw.size() - 64);
  check(digest(text) == View(raw).substr(text.size()));
  std::string prefix = "MTBHISTORY 1\n" + name + "\n";
  check(take(text, prefix.size()) == prefix);
  std::vector<File> files;
  storage::Paths paths;
  std::uint64_t total = 0;
  while (!text.empty()) {
    check(files.size() < 250001);
    auto pathlen = number(text, ' '), size = number(text, '\n');
    check(pathlen && pathlen <= 4096 && size <= History::maxLogical - total);
    auto path = utf8_path(take(text, static_cast<std::size_t>(pathlen)));
    check(storage::relative(path) && paths.insert(path).second);
    if (files.empty())
      check(path == "Project.mtb" && size && size <= detail::project_limit);
    total += size;
    auto n = (size + History::block - 1) / History::block;
    auto ids = take(text, std::size_t(n) * 64);
    check(ids.find_first_not_of("0123456789abcdef") == View::npos);
    files.push_back({path, size, ids});
  }
  check(!files.empty());
  c.total = total;
  return files;
}
} // namespace

bool History::valid_name(const std::string &name) {
  if (name.empty() || name.size() > 64)
    return false;
  for (unsigned char c : name)
    if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-' &&
        c != '_')
      return false;
  return true;
}
std::vector<std::string> History::list() const {
  std::vector<std::string> names;
  if (directory.empty() || !storage::directories(directory) ||
      !storage::plain(directory, true, false))
    return names;
  for (auto &ent : fs::directory_iterator(directory)) {
    if (ent.path().extension() != ".idx" ||
        !storage::plain(ent.path(), false, false))
      continue;
    auto stem = path_utf8(ent.path().stem());
    if (stem.rfind("v-", 0) == 0 && valid_name(stem.substr(2)))
      names.push_back(stem.substr(2));
  }
  std::sort(names.begin(), names.end());
  return names;
}
Result History::checkpoint(const Engine &engine, const std::string &name,
                           Control &c, Stats &stats) const {
  stats = {};
  return attempt(c, [&] {
    check(valid_name(name) && !directory.empty());
    auto root = fs::absolute(directory).lexically_normal();
    check(valid_root(root));
    Snapshot state;
    auto result = state.capture(engine);
    check(result == Result::Ok, result);
    auto copy = std::make_unique<Engine>();
    check(state.restore(*copy));
    storage::Paths paths;
    check(portable_inputs(copy->project(), state.source, paths) &&
          paths.size() <= 250000);
    check(paths.empty() || !state.source.empty());
    hybrid::ProjectIntegrityReport report;
    if (!paths.empty())
      check(copy->validate_project_integrity(report));
    account(stats, state.document.size());
    for (auto &rel : paths) {
      auto src = state.source / rel;
      check(rel != "Project.mtb" && storage::directories(src.parent_path()) &&
            storage::plain(src, false, false));
      account(stats, fs::file_size(src));
    }
    check(stats.logical <= c.maxCopy, Result::TooLarge);
    c.total = stats.logical;
    fs::create_directories(root);
    check(storage::plain(root, true, false));
    detail::ProjectWriteGuard lock(root / "writer");
    check(lock.acquired(), Result::Busy);
    auto objects = root / "objects", dest = root / ("v-" + name + ".idx");
    check(storage::plain(objects, true, true));
    fs::create_directories(objects);
    check(io::flush(root, true) && io::flush(root.parent_path(), true),
          Result::WriteFailed);
    std::string index = "MTBHISTORY 1\n" + name + "\n";
    header(index, "Project.mtb", state.document.size());
    View doc = state.document;
    while (!doc.empty()) {
      auto part = take(doc, (std::min)(doc.size(), block));
      store_block(objects, part, index, stats, c);
    }
    std::vector<char> buffer(block);
    for (auto &rel : paths) {
      auto src = state.source / rel;
      auto size = fs::file_size(src);
      check(size <= maxLogical);
      header(index, path_generic_utf8(rel), size);
      std::ifstream in(src, std::ios::binary);
      check(bool(in));
      for (auto left = size; left;) {
        auto n = std::size_t((std::min<std::uintmax_t>)(left, block));
        check(bool(in.read(buffer.data(), n)));
        store_block(objects, View(buffer.data(), n), index, stats, c);
        left -= n;
      }
      check(in.peek() == EOF && !in.bad() && fs::file_size(src) == size);
    }
    check(c.bytes == stats.logical);
    check(c.step(Phase::Checking),Result::Cancelled);
    if (!paths.empty())
      check(copy->validate_project_integrity(report));
    index += digest(index);
    if (!missing(dest)) {
      check(read(dest, limit) == index, Result::Exists);
      return Result::Unchanged;
    }
    check(c.step(Phase::Committing), Result::Cancelled);
    put(dest, index, c.reserve);
    c.published = true;
    return Result::Ok;
  });
}
Result History::restore(const std::string &name, const fs::path &fresh,
                        Control &c) const {
  return attempt(c, [&] {
    check(valid_name(name) && !directory.empty() && !fresh.empty());
    auto root = fs::absolute(directory).lexically_normal(),
         final = fs::absolute(fresh).lexically_normal();
    check(valid_root(root) && valid_root(final) &&
          storage::plain(root / "objects", true, false));
    check(missing(final), Result::Exists);
    auto index = read(root / ("v-" + name + ".idx"), limit);
    auto files = decode(index, name, c);
    fs::create_directories(final.parent_path());
    check(c.room(final.parent_path()), Result::NoSpace);
    detail::ProjectWriteGuard lock(final);
    check(lock.acquired(), Result::Busy);
    auto temp = detail::suffixed_path(final, ".restore-partial");
    check(missing(temp) && fs::create_directory(temp), Result::Exists);
    struct Cleanup {
      fs::path dir;
      bool keep = false;
      ~Cleanup() {
        if (!keep) {
          std::error_code ec;
          fs::remove_all(dir, ec);
        }
      }
    } cleanup{temp};
    for (auto &f : files) {
      auto dest = temp / f.relative;
      fs::create_directories(dest.parent_path());
      check(storage::directories(dest.parent_path()));
      io::NewFile out(dest);
      check(out.valid(), Result::WriteFailed);
      for (auto left = f.size; left;) {
        auto id = std::string(take(f.ids, 64));
        auto part = unpack(root / "objects" / id, id,
                           std::size_t((std::min<std::uint64_t>)(left, block)));
        check(out.write(part.data(), part.size()), Result::WriteFailed);
        left -= part.size();
        c.bytes += part.size();
        check(c.step(Phase::Copying), Result::Cancelled);
      }
      check(out.close(true), Result::WriteFailed);
    }
    check(c.step(Phase::Checking), Result::Cancelled);
    auto verifier = std::make_unique<Engine>();
    check(verifier->load_project_file(temp / "Project.mtb"),
          Result::ReopenFailed);
    storage::Paths expected;
    check(portable_inputs(verifier->project(), temp, expected) &&
          expected.size() + 1 == files.size());
    for (std::size_t i = 1; i < files.size(); ++i)
      check(expected.count(files[i].relative));
    verifier.reset();
    check(io::flush(temp, true), Result::WriteFailed);
    check(c.step(Phase::Committing), Result::Cancelled);
    publish(temp, final);
    cleanup.keep = true;
    c.published = true;
    return Result::Ok;
  });
}
Result History::recover(const std::vector<std::string> &ordered,
                        const fs::path &fresh, std::string &chosen) const {
  chosen.clear();
  for (auto &name : ordered) {
    Control c;
    auto r = restore(name, fresh, c);
    if (r == Result::Ok) {
      chosen = name;
      return r;
    }
    if (r != Result::Invalid && r != Result::ReopenFailed)
      return r;
  }
  return Result::ReopenFailed;
}
} // namespace mtb::save
