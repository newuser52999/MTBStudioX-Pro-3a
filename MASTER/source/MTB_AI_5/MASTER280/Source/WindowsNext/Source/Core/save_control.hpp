// © 2026 MTBSTUDIOX
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace mtb::save {
namespace fs = std::filesystem;
enum class Phase {
  Ready,
  Planning,
  Copying,
  Checking,
  Committing,
  Complete,
  Failed,
  Cancelled
};
enum class Fault { None, Busy, Space, Conflict, Invalid, IO, Sync, Cancelled };
struct Control {
  // Set options before submission. Each operation owns one control object.
  std::uintmax_t reserve = 0;
  std::uintmax_t manifestBytes = 0;
  std::uintmax_t maxCopy = std::numeric_limits<std::uintmax_t>::max();
  bool exclusive = false;
  std::atomic<Phase> phase{Phase::Ready};
  std::atomic<Fault> fault{Fault::None};
  std::atomic<std::uintmax_t> bytes{0}, total{0}, reused{0};
  std::atomic<bool> published{false};
  using Observer = void (*)(Control &) noexcept;
  Observer observer = nullptr;
  bool cancel() noexcept {
    auto p = phase.load();
    while (p == Phase::Ready || p == Phase::Planning || p == Phase::Copying ||
           p == Phase::Checking) {
      if (phase.compare_exchange_weak(p, Phase::Cancelled)) {
        fault = Fault::Cancelled;
        return true;
      }
    }
    return false;
  }
  bool step(Phase next) noexcept {
    auto p = phase.load();
    while (p != Phase::Cancelled && p != Phase::Failed &&
           p != Phase::Complete) {
      if (phase.compare_exchange_weak(p, next)) {
        if (observer)
          observer(*this);
        return phase != Phase::Cancelled;
      }
    }
    return false;
  }
  bool fail(Fault why) noexcept {
    auto prev = phase.load();
    while (prev != Phase::Cancelled && prev != Phase::Failed) {
      if (phase.compare_exchange_weak(prev, Phase::Failed)) {
        fault = why;
        break;
      }
    }
    return false;
  }
  bool room(const fs::path &root, std::uintmax_t extra = 0) {
    std::error_code ec;
    const auto available = fs::space(root, ec).available;
    auto needed = total.load();
    if (ec || available == std::uintmax_t(-1))
      return fail(Fault::IO);
    if (needed > maxCopy || reserve > available ||
        extra > available - reserve || needed > available - reserve - extra)
      return fail(Fault::Space);
    return true;
  }
};
namespace io {
inline bool flush(const fs::path &p, bool directory = false) {
#ifdef _WIN32
  if (directory)
    return true; // MoveFileExW uses WRITE_THROUGH on Windows.
  HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return false;
  bool ok = FlushFileBuffers(h) != 0;
  return CloseHandle(h) && ok;
#elif defined(__linux__)
  const int fd =
      ::open(p.empty() ? "." : p.c_str(),
             O_RDONLY | O_CLOEXEC | O_NOFOLLOW | (directory ? O_DIRECTORY : 0));
  if (fd < 0)
    return false;
  bool ok = ::fsync(fd) == 0;
  return ::close(fd) == 0 && ok;
#else
  (void)p;
  (void)directory;
  return false;
#endif
}
// Exclusive creation keeps competing writers from truncating a prior file.
class NewFile {
  fs::path path;
#ifdef _WIN32
  HANDLE handle = INVALID_HANDLE_VALUE;
#else
  int handle = -1;
#endif
  bool owned = false, done = false;

public:
  explicit NewFile(const fs::path &p) : path(p) {
#ifdef _WIN32
    handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    owned = handle != INVALID_HANDLE_VALUE;
#elif defined(__linux__)
    handle = ::open(path.c_str(),
                    O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0666);
    owned = handle >= 0;
#endif
  }
  NewFile(const NewFile &) = delete;
  NewFile &operator=(const NewFile &) = delete;
  bool valid() const { return owned && !done; }
  bool write(const char *data, std::size_t size) {
    if (!valid())
      return false;
    while (size) {
#ifdef _WIN32
      DWORD n = 0;
      if (!WriteFile(handle, data,
                     static_cast<DWORD>((std::min)(size, std::size_t(1048576))),
                     &n, nullptr) ||
          !n)
        return false;
#elif defined(__linux__)
      auto n = ::write(handle, data, size);
      if (n <= 0)
        return false;
#else
      std::size_t n = 0;
      return false;
#endif
      size -= n;
      data += n;
    }
    return true;
  }
  bool close(bool keep) {
    if (!valid())
      return false;
    done = true;
#ifdef _WIN32
    bool ok = keep && FlushFileBuffers(handle);
    ok = CloseHandle(handle) && ok;
#elif defined(__linux__)
    bool ok = keep && ::fsync(handle) == 0;
    ok = ::close(handle) == 0 && ok;
#else
    bool ok = false;
#endif
    ok = ok && flush(path.parent_path(), true);
    if (!ok) {
      std::error_code ec;
      fs::remove(path, ec);
    }
    return ok;
  }
  ~NewFile() {
    if (valid())
      close(false);
  }
};
} // namespace io
} // namespace mtb::save
