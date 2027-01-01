#include "core.hpp"
#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <intrin.h>
#else
#include <unistd.h>
#endif

namespace mtb {
static int gThreads = 0;
static thread_local bool tInside = false;

Hardware detectHardware() {
    Hardware h;
    h.threads = std::max(1u, std::thread::hardware_concurrency());
#ifdef _WIN32
    MEMORYSTATUSEX m; m.dwLength = sizeof(m);
    if (GlobalMemoryStatusEx(&m)) h.ramGB = double(m.ullTotalPhys) / 1073741824.0;
#else
    long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGE_SIZE);
    if (pages > 0 && size > 0) h.ramGB = double(pages) * size / 1073741824.0;
#endif
#if defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
    h.avx2 = __builtin_cpu_supports("avx2");
    h.avx512 = __builtin_cpu_supports("avx512f");
#elif defined(_MSC_VER)
    int r[4]; __cpuidex(r, 7, 0);
    h.avx2 = (r[1] >> 5) & 1; h.avx512 = (r[1] >> 16) & 1;
#endif
    return h;
}

Profile pickProfile(const Hardware& hw, const std::string& forced, bool fast) {
    std::string n = forced;
    // A 32 GB UMA laptop reports a bit under 32 GB, so it lands in "base".
    if (n.empty()) n = hw.ramGB >= 96 ? "ultra" : hw.ramGB >= 48 ? "high" : "base";
    Profile p;
    if (n == "base") p = {"base", 256, 128, 1280, 720};
    else if (n == "high") p = {"high", 384, 256, 1920, 1080};
    else if (n == "ultra") p = {"ultra", 512, 1024, 3840, 2160};
    else fail("unknown profile '" + n + "' (use base, high or ultra)");
    if (fast) { p.spp = 16; p.width = 960; p.height = 540; }
    return p;
}

void setThreads(int n) { gThreads = n; }
int threadCount() {
    return gThreads > 0 ? gThreads : int(std::max(1u, std::thread::hardware_concurrency()));
}

void parallelFor(int n, const std::function<void(int, int)>& fn, int grain) {
    if (n <= 0) return;
    int t = std::min(threadCount(), (n + grain - 1) / grain);
    if (t <= 1 || tInside) { fn(0, n); return; }
    std::atomic<int> next{0};
    std::exception_ptr error;
    std::mutex lock;
    int chunk = std::max(grain, n / (t * 8));
    auto work = [&] {
        tInside = true;
        try {
            for (;;) {
                int b = next.fetch_add(chunk);
                if (b >= n) break;
                fn(b, std::min(n, b + chunk));
            }
        } catch (...) {
            std::lock_guard<std::mutex> g(lock);
            error = std::current_exception();
        }
        tInside = false;
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < t; ++i) pool.emplace_back(work);
    work();
    for (auto& th : pool) th.join();
    if (error) std::rethrow_exception(error);
}

File::File(const std::string& path, const char* mode) {
    if (path == "-") {
        owned = false;
        f = mode[0] == 'r' ? stdin : stdout;
#ifdef _WIN32
        _setmode(_fileno(f), _O_BINARY);
#endif
    } else {
        f = std::fopen(path.c_str(), mode);
        if (!f) fail("cannot open " + path);
    }
}
File::~File() {
    if (!f) return;
    if (owned) std::fclose(f); else std::fflush(f);
}
void File::read(void* p, size_t n) {
    if (std::fread(p, 1, n, f) != n) fail("unexpected end of file");
}
void File::write(const void* p, size_t n) {
    if (std::fwrite(p, 1, n, f) != n) fail("write failed (disk full?)");
}
} // namespace mtb
