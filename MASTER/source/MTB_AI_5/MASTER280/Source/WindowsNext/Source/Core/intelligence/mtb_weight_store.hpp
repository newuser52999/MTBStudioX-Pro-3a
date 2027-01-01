// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "../mtb_shared_pool.hpp"
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mtb::ai::weights {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

// Entry points opt into a user profile. Embedded/test runtimes stay in memory
// unless bound explicitly. Never default to the project or working directory.
inline fs::path &application_profile() {
  static fs::path root;
  return root;
}

enum class Kind { missing, regular, folder, unsafe };
inline Kind kind(const fs::path &path) {
  std::error_code ec;
  auto st = fs::symlink_status(path, ec);
  if (st.type() == fs::file_type::not_found)
    return Kind::missing;
  if (ec || fs::is_symlink(st))
    return Kind::unsafe;
#ifdef _WIN32
  auto attr = GetFileAttributesW(path.c_str());
  if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT))
    return Kind::unsafe;
#endif
  if (fs::is_directory(st))
    return Kind::folder;
  return fs::is_regular_file(st) ? Kind::regular : Kind::unsafe;
}
inline bool replaceable(const fs::path &p) {
  auto k = kind(p);
  return k == Kind::regular || k == Kind::missing;
}

// The lock is held only by writers and released by the OS after a crash.
// Do not unlink the lock file. Writers must lock the same inode.
class Writer {
#ifdef _WIN32
  HANDLE h = INVALID_HANDLE_VALUE;
#else
  int fd = -1;
#endif
public:
  Writer(const Writer &) = delete;
  Writer &operator=(const Writer &) = delete;
  explicit Writer(const fs::path &p) {
    if (!replaceable(p))
      return;
#ifdef _WIN32
    h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                    FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
#else
    fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB)) {
      ::close(fd);
      fd = -1;
    }
#endif
  }
  explicit operator bool() const {
#ifdef _WIN32
    return h != INVALID_HANDLE_VALUE;
#else
    return fd >= 0;
#endif
  }
  ~Writer() {
#ifdef _WIN32
    if (*this)
      CloseHandle(h);
#else
    if (*this)
      ::close(fd);
#endif
  }
};

// A read error must never authorize overwriting a possibly better checkpoint.
// Malformed data is replaceable after a subsequent approved update.
inline Bytes read(const fs::path &path, std::size_t bytes,
                  bool *fault = nullptr) {
  auto failed = [&]() {
    if (fault)
      *fault = true;
    return Bytes{};
  };
  const auto type = kind(path);
  if (type == Kind::missing)
    return {};
  if (type != Kind::regular)
    return failed();
  std::error_code ec;
  auto n = fs::file_size(path, ec);
  if (ec)
    return failed();
  if (n != bytes)
    return {};
  std::ifstream f(path, std::ios::binary);
  Bytes payload(bytes);
  if (!f.read(reinterpret_cast<char *>(payload.data()),
              static_cast<std::streamsize>(bytes)) ||
      f.peek() != std::char_traits<char>::eof() || f.bad())
    return failed();
  return payload;
}

inline bool safe_path(const fs::path &root) {
  if (!root.is_absolute() || root == root.root_path())
    return false;
  auto dir = root.root_path();
  for (const auto &component : root.relative_path()) {
    if (component == "..")
      return false;
    dir /= component;
    const auto k = kind(dir);
    if (k != Kind::folder && k != Kind::missing)
      return false;
  }
  return true;
}

// Called with the per-bank writer lock. Readers only open the final filenames.
// Flush a same-directory temporary file, read the bytes back, then rename.
inline bool publish(const fs::path &target, const Bytes &bytes) {
  auto tmp = target;
  tmp += ".tmp";
  if (!replaceable(target) || !replaceable(tmp))
    return false;
  std::error_code ec;
  fs::remove(tmp, ec);
  if (ec)
    return false;
#ifdef _WIN32
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE)
    return false;
  DWORD n = 0;
  bool ok = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &n,
                      nullptr) &&
            n == bytes.size() && FlushFileBuffers(f);
  ok = CloseHandle(f) && ok;
  if (ok && read(tmp, bytes.size()) == bytes &&
      MoveFileExW(tmp.c_str(), target.c_str(),
                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    return true;
#else
  int f = ::open(tmp.c_str(),
                 O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
  if (f < 0)
    return false;
  bool ok = ::write(f, bytes.data(), bytes.size()) ==
                static_cast<ssize_t>(bytes.size()) &&
            ::fsync(f) == 0;
  ok = ::close(f) == 0 && ok;
  if (ok && read(tmp, bytes.size()) == bytes &&
      ::rename(tmp.c_str(), target.c_str()) == 0) {
    int d = ::open(target.parent_path().c_str(),
                   O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (d >= 0) {
      ::fsync(d);
      ::close(d);
    }
    return true;
  }
#endif
  fs::remove(tmp, ec);
  return false;
}

class Store {
  mutable std::mutex writer_;
  std::atomic<bool> bound_{false};
  fs::path root_, file_, backup_;
  const char *status_ = "memory only";
  bool safe_directory() const {
    return safe_path(root_) && kind(root_) == Kind::folder &&
           kind(file_.parent_path()) == Kind::folder;
  }
  template <class R> static Bytes validated(const fs::path &p, bool &fault) {
    auto bytes = read(p, R::checkpoint_bytes, &fault);
    if (bytes.empty() || !R{}.import_memory(bytes, true))
      return {};
    return bytes;
  }

  // A checkpoint dominates another only if all native validation gates
  // admit it against that checkpoint. Never splice independent heads here.
  template <class R> static bool dominates(const Bytes &prior, const Bytes &next) {
    R trial;
    return trial.import_memory(prior, true) && trial.import_memory(next, true);
  }
  enum class Choice { primary, backup, conflict };
  template <class R> static Choice choose(const Bytes &primary, const Bytes &backup) {
    if (backup.empty() || primary == backup)
      return Choice::primary;
    if (primary.empty())
      return Choice::backup;
    if (dominates<R>(backup, primary))
      return Choice::primary;
    if (dominates<R>(primary, backup))
      return Choice::backup;
    return Choice::conflict;
  }

public:
  std::string status() const {
    std::lock_guard<std::mutex> guard(writer_);
    return std::string(" Local weights: ") + status_ + ".";
  }

  template <class R>
  bool bind(R &live, const fs::path &root, const char *filename) {
    // Once published, root_ is immutable. Existing previews need not wait for
    // the teacher or persistence work on this bank or on any unrelated bank.
    if (bound_.load(std::memory_order_acquire))
      return root_ == root;
    std::lock_guard<std::mutex> guard(writer_);
    if (bound_.load(std::memory_order_relaxed))
      return root_ == root;
    if (root.empty())
      return true;
    if (!root.is_absolute())
      return false;
    root_ = root;
    file_ = root / "VerifiedWeights" / filename;
    backup_ = file_;
    backup_ += ".bak";
    // The public checkpoint API uses std::vector for compatibility. Charge
    // its two simultaneous read buffers only for the duration of this load.
    auto io=memory::shared_pool().reserve(memory::UmaDomain::CpuHost,
        memory::EvictionPriority::CriticalPinned,2*R::checkpoint_bytes,"checkpoint read");
    if(!io){root_.clear();status_="weight load deferred by memory pressure";return false;}
    try {load(live);} catch(const std::bad_alloc&){
      root_.clear();status_="weight load deferred by memory pressure";return false;
    }
    bound_.store(true, std::memory_order_release);
    return true;
  }

private:
  template <class R> void load(R &live) {
    if (!safe_path(root_)) {
      status_ = "profile unavailable, retained current weights";
      return;
    }
    status_ = "embedded, no saved weights";
    if (kind(root_) == Kind::missing ||
        (kind(root_) == Kind::folder &&
         kind(file_.parent_path()) == Kind::missing))
      return;
    if (!safe_directory()) {
      status_ = "profile unavailable, retained current weights";
      return;
    }
    bool fault = false;
    const auto primary = validated<R>(file_, fault);
    const auto backup = validated<R>(backup_, fault);
    const auto choice = choose<R>(primary, backup);
    // Incomparable valid banks are preserved on disk; use the primary for
    // read-only generation. Approved training/imports will still refuse to
    // overwrite either checkpoint until the conflict is resolved explicitly.
    if (choice == Choice::conflict) {
      live.import_memory(primary, true);
      status_ = "conflicting valid checkpoints, updates blocked";
      return;
    }
    const auto &selected = choice == Choice::backup ? backup : primary;
    if (!selected.empty() && live.import_memory(selected, true))
      status_ = choice == Choice::backup ? "recovered from backup" : "loaded";
    else if (kind(file_) != Kind::missing || kind(backup_) != Kind::missing)
      status_ = "invalid checkpoint, retained current weights";
    if (fault)
      status_ = "checkpoint read fault, updates blocked until readable";
    return;
  }

public:
  // The live bank remains readable throughout the fit and disk I/O. Its
  // short bank mutex is distinct from the writer lock used here.
  template <class R, class Operation> bool update(R &live, Operation change) {
    std::lock_guard<std::mutex> guard(writer_);
    if (root_.empty())
      return change(live);
    // Primary, backup, current, next and one read-back during publish.
    // Actual trial models and training scratch have separate pool owners.
    static_assert(R::checkpoint_bytes<=SIZE_MAX/5);
    auto io=memory::shared_pool().reserve(memory::UmaDomain::CpuHost,
        memory::EvictionPriority::CriticalPinned,5*R::checkpoint_bytes,"checkpoint update");
    if(!io){status_="save deferred by memory pressure";return false;}
    status_ = "save failed, retained current weights";
    if (!safe_path(root_))
      return false;
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    if (ec || !safe_directory() || !replaceable(file_) || !replaceable(backup_))
      return false;
    auto name = file_;
    name += ".lock";
    Writer lock(name);
    if (!lock) {
      status_ = "writer busy or unavailable, retry";
      return false;
    }
    bool fault = false;
    auto primary = validated<R>(file_, fault);
    auto fallback = validated<R>(backup_, fault);
    if (fault) {
      status_ = "read failed, no weights replaced";
      return false;
    }
    const auto choice = choose<R>(primary, fallback);
    if (choice == Choice::conflict) {
      status_ = "conflicting saved weights, reload required";
      return false;
    }
    const auto &disk = choice == Choice::backup ? fallback : primary;
    R trial;
    const auto current = live.export_checkpoint();
    if (!trial.import_memory(current, true))
      return false;
    // Rebase stale instances before fitting, without accepting a downgrade.
    if (!disk.empty() && disk != current && !trial.import_memory(disk, true)) {
      R from_disk;
      if (!from_disk.import_memory(disk, true) ||
          !from_disk.import_memory(current, true)) {
        status_ = "conflicting saved weights, reload required";
        return false;
      }
    }
    if (!change(trial)) {
      status_ = "update rejected, retained current weights";
      return false;
    }
    const auto next = trial.export_checkpoint();
    if (!R{}.import_memory(next, true))
      return false;
    if (primary != next) {
      // Do not let an interrupted first save make a rejected candidate visible.
      // Keep the strongest prior verified checkpoint as recovery data,
      // even if a restored primary was older than the backup.
      if (!disk.empty() && fallback != disk && !publish(backup_, disk))
        return false;
      if (!publish(file_, next))
        return false;
    }
    bool mirrored = !fallback.empty() ||
                    (!primary.empty() && primary != next) ||
                    publish(backup_, next);
    if (!live.import_memory(next, true)) {
      status_ = "saved, reload required";
      return false;
    }
    status_ = mirrored ? (primary == next ? "already saved" : "saved")
                       : "saved, backup unavailable";
    return true;
  }
};
} // namespace mtb::ai::weights
