// Shared helpers: threading, hardware tier detection, errors.
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>

namespace mtb {
constexpr float PI = 3.14159265358979323846f;

[[noreturn]] inline void fail(const std::string& m) { throw std::runtime_error(m); }

struct Hardware {
    int threads = 1;
    double ramGB = 0;
    bool avx2 = false, avx512 = false;
};

// Tier values scale with the machine, so a bigger PC gets more without code changes.
struct Profile {
    std::string name;      // base | high | ultra
    int tile;              // neural upscaler tile size
    int spp;               // path tracer samples per pixel
    int width, height;     // default render size
};

Hardware detectHardware();
Profile pickProfile(const Hardware& hw, const std::string& forced, bool fast);

void setThreads(int n);
int threadCount();
// Runs fn(begin, end) over [0, n) on the worker threads. Nested calls run serially.
void parallelFor(int n, const std::function<void(int, int)>& fn, int grain = 1);

struct File {
    std::FILE* f = nullptr;
    bool owned = true;
    File(const std::string& path, const char* mode); // "-" means stdin/stdout
    ~File();
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    void read(void* p, size_t n);
    void write(const void* p, size_t n);
};
} // namespace mtb
