// MTBBUILD CYP PROTECT  -  MTBStudio build maths and build tamper check
// SPDX-License-Identifier: Apache-2.0
//
// PART 1  Number maths taken from your ext_imomath_imobench.hpp, renamed
//         (mod_norm, mod_pow, jacobi_symbol, discrete_log_bsgs) and changed to
//         compile without __int128. These are maths tools. They protect nothing
//         by themselves.
// PART 2  NEW, not in your files: SHA-256, HMAC-SHA256 and a tool that detects
//         changed, missing or added files in a build folder.
// PART 3  NEW (v2): high-precision maths. Double-double numbers (~32 digits,
//         error about 1e-31 per operation), exact error-free transforms,
//         compensated sums, sqrt, exp, log, pow. Target 1e-25 is met with margin.
//         No maths with real numbers is "error free": sqrt(2), pi, exp, log
//         always round. This part gives a known, tested error bound instead.
//
// BUILD (this .txt file is C++20 source)
//   MinGW : g++ -std=c++20 -O2 -static -x c++ -DMTBBUILD_CYP_PROTECT_TOOL mtbbuild_cyp_protect.txt -o mtbcyp.exe -lbcrypt
//   MSVC  : cl /std:c++20 /O2 /EHsc /fp:precise /arch:AVX2 /DMTBBUILD_CYP_PROTECT_TOOL /Tp mtbbuild_cyp_protect.txt /Fe:mtbcyp.exe
//
// USE
//   mtbcyp selftest
//   mtbcyp key    C:\mtbkeys\build.key
//   mtbcyp make   C:\path\to\build C:\mtbkeys\build.key build.manifest
//   mtbcyp verify C:\path\to\build C:\mtbkeys\build.key build.manifest
//
// LIMITS
//   * It DETECTS tampering. It does not encrypt, hide code or stop copying.
//   * Anyone who has the key can make a new valid manifest. Keep the key
//     outside the build folder and never commit or share it.
//   * For builds you give to other people, use a code-signing certificate.
//   * Never build with -ffast-math, /fp:fast or 32-bit x87: they break PART 3,
//     so the file refuses to compile with them.

#include "mtbx/hi/precise_math.hpp"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <span>
#include <stdexcept>
#include <iterator>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error "mtbbuild_cyp_protect: do not build with -ffast-math or /fp:fast; it breaks the precise maths."
#endif
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
#error "mtbbuild_cyp_protect: needs plain 64-bit double maths (x64 / SSE2), not x87."
#endif

namespace mtb::build::cyp {

using i64 = std::int64_t;
using u64 = std::uint64_t;
using u32 = std::uint32_t;

// ===================== PART 1: maths from your files =====================

[[nodiscard]] constexpr i64 mtbbuild_cyp_protect_mod_norm(i64 a, i64 p) noexcept {
    const i64 r = a % p;
    return r < 0 ? r + p : r;
}

// (a * b) mod m for 0 <= a, b < m, without overflow and without __int128.
[[nodiscard]] constexpr i64 mtbbuild_cyp_protect_mod_mul(i64 a, i64 b, i64 m) noexcept {
    u64 r = 0, x = static_cast<u64>(a), y = static_cast<u64>(b);
    const u64 mod = static_cast<u64>(m);
    while (y) {
        if (y & 1U) r = (r + x) % mod;
        x = (x + x) % mod;
        y >>= 1;
    }
    return static_cast<i64>(r);
}

// base^exp mod m. Not constant time: do not use with secret keys.
[[nodiscard]] constexpr i64 mtbbuild_cyp_protect_mod_pow(i64 base, u64 exp, i64 mod) noexcept {
    if (mod <= 0) return 0;
    i64 res = 1 % mod;
    base = mtbbuild_cyp_protect_mod_norm(base, mod);
    while (exp > 0) {
        if (exp & 1ULL) res = mtbbuild_cyp_protect_mod_mul(res, base, mod);
        base = mtbbuild_cyp_protect_mod_mul(base, base, mod);
        exp >>= 1;
    }
    return res;
}

[[nodiscard]] constexpr int mtbbuild_cyp_protect_jacobi(i64 a, i64 n) noexcept {
    if (n <= 0 || (n % 2) == 0) return 0;
    a = mtbbuild_cyp_protect_mod_norm(a, n);
    int res = 1;
    while (a != 0) {
        while ((a % 2) == 0) {
            a /= 2;
            const i64 r = n % 8;
            if (r == 3 || r == 5) res = -res;
        }
        const i64 t = a; a = n; n = t;
        if ((a % 4) == 3 && (n % 4) == 3) res = -res;
        a %= n;
    }
    return n == 1 ? res : 0;
}

// This one is an ATTACK (finds the secret exponent). Kept as a strength check:
// if it solves your numbers, they are far too small to protect anything.
// Returns -1 if there is no answer or m is above 10^12.
[[nodiscard]] inline i64 mtbbuild_cyp_protect_weak_log(i64 g, i64 h, i64 m) {
    if (m <= 0 || m > 1000000000000LL) return -1;
    g = mtbbuild_cyp_protect_mod_norm(g, m);
    h = mtbbuild_cyp_protect_mod_norm(h, m);
    if (m == 1 || h == 1) return 0;
    i64 t = 0, nt = 1, r = m, nr = g;
    while (nr != 0) {
        const i64 q = r / nr;
        t = std::exchange(nt, t - q * nt);
        r = std::exchange(nr, r - q * nr);
    }
    if (r != 1) return -1;
    const i64 n = static_cast<i64>(std::sqrt(static_cast<double>(m))) + 1;
    std::unordered_map<i64, i64> baby;
    baby.reserve(static_cast<std::size_t>(n));
    i64 cur = 1;
    for (i64 j = 0; j < n; ++j) {
        baby.emplace(cur, j);
        cur = mtbbuild_cyp_protect_mod_mul(cur, g, m);
    }
    const i64 inv_g = mtbbuild_cyp_protect_mod_norm(t, m);
    const i64 step = mtbbuild_cyp_protect_mod_pow(inv_g, static_cast<u64>(n), m);
    i64 gamma = h;
    for (i64 i = 0; i <= n; ++i) {
        if (const auto it = baby.find(gamma); it != baby.end()) return i * n + it->second;
        gamma = mtbbuild_cyp_protect_mod_mul(gamma, step, m);
    }
    return -1;
}

// ===================== PART 2: build protection (new) ====================

using Digest = std::array<std::uint8_t, 32>;

class Sha256 {  // FIPS 180-4
public:
    void update(const void* data, std::size_t len) {
        const auto* p = static_cast<const std::uint8_t*>(data);
        bytes_ += len;
        while (len--) {
            buf_[used_++] = *p++;
            if (used_ == 64) { block(); used_ = 0; }
        }
    }
    Digest finish() {
        const u64 bits = bytes_ * 8;
        const std::uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while (used_ != 56) update(&zero, 1);
        std::uint8_t tail[8];
        for (int i = 0; i < 8; ++i) tail[i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
        update(tail, 8);
        Digest out{};
        for (int i = 0; i < 32; ++i) out[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>(h_[i / 4] >> (24 - 8 * (i % 4)));
        return out;
    }
private:
    static u32 rot(u32 x, int n) { return (x >> n) | (x << (32 - n)); }
    void block() {
        static constexpr u32 K[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
            0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
            0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
            0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        u32 w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (u32(buf_[4*i]) << 24) | (u32(buf_[4*i+1]) << 16) | (u32(buf_[4*i+2]) << 8) | u32(buf_[4*i+3]);
        for (int i = 16; i < 64; ++i) {
            const u32 s0 = rot(w[i-15], 7) ^ rot(w[i-15], 18) ^ (w[i-15] >> 3);
            const u32 s1 = rot(w[i-2], 17) ^ rot(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        u32 v[8];
        for (int i = 0; i < 8; ++i) v[i] = h_[i];
        for (int i = 0; i < 64; ++i) {
            const u32 t1 = v[7] + (rot(v[4],6) ^ rot(v[4],11) ^ rot(v[4],25))
                         + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            const u32 t2 = (rot(v[0],2) ^ rot(v[0],13) ^ rot(v[0],22))
                         + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7]=v[6]; v[6]=v[5]; v[5]=v[4]; v[4]=v[3]+t1; v[3]=v[2]; v[2]=v[1]; v[1]=v[0]; v[0]=t1+t2;
        }
        for (int i = 0; i < 8; ++i) h_[i] += v[i];
    }
    u32 h_[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::uint8_t buf_[64] = {};
    std::size_t used_ = 0;
    u64 bytes_ = 0;
};

[[nodiscard]] inline Digest mtbbuild_cyp_protect_sha256(const std::string& s) {
    Sha256 h; h.update(s.data(), s.size()); return h.finish();
}

[[nodiscard]] inline Digest mtbbuild_cyp_protect_hmac(std::string key, const std::string& msg) {  // RFC 2104
    if (key.size() > 64) {
        const Digest d = mtbbuild_cyp_protect_sha256(key);
        key.assign(d.begin(), d.end());
    }
    key.resize(64, '\0');
    std::string ik = key, ok = key;
    for (auto& c : ik) c = static_cast<char>(c ^ 0x36);
    for (auto& c : ok) c = static_cast<char>(c ^ 0x5c);
    const Digest inner = mtbbuild_cyp_protect_sha256(ik + msg);
    return mtbbuild_cyp_protect_sha256(ok + std::string(inner.begin(), inner.end()));
}

[[nodiscard]] inline std::string mtbbuild_cyp_protect_hex(const Digest& d) {
    static constexpr char x[] = "0123456789abcdef";
    std::string s;
    for (const std::uint8_t b : d) { s += x[b >> 4]; s += x[b & 15]; }
    return s;
}

// Comparison whose time does not depend on where the strings differ.
[[nodiscard]] inline bool mtbbuild_cyp_protect_equal(const std::string& a, const std::string& b) noexcept {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}


// ===================== PART 3: high-precision maths (new, v2) ============
// Double-double: value = hi + lo, |lo| <= ulp(hi)/2. About 106 bits (~32 digits).
// Algorithms: Dekker/Knuth error-free transforms, Bailey QD library (BSD).

using mtbx::hi::precise::DD;
using mtbx::hi::precise::two_sum;
template<class... A> inline decltype(auto) mtb_two_sum(A&&... a) { return two_sum(std::forward<A>(a)...); }
using mtbx::hi::precise::quick_two_sum;
template<class... A> inline decltype(auto) mtb_quick_two_sum(A&&... a) { return quick_two_sum(std::forward<A>(a)...); }
using mtbx::hi::precise::two_prod;
template<class... A> inline decltype(auto) mtb_two_prod(A&&... a) { return two_prod(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_abs;
template<class... A> inline decltype(auto) mtb_dd_abs(A&&... a) { return dd_abs(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_ldexp;
template<class... A> inline decltype(auto) mtb_dd_ldexp(A&&... a) { return dd_ldexp(std::forward<A>(a)...); }
using mtbx::hi::precise::kPi;
inline constexpr auto kMtbPi = kPi;
using mtbx::hi::precise::kE;
inline constexpr auto kMtbE = kE;
using mtbx::hi::precise::kLn2;
inline constexpr auto kMtbLn2 = kLn2;
using mtbx::hi::precise::kSqrt2;
inline constexpr auto kMtbSqrt2 = kSqrt2;
using mtbx::hi::precise::kDDEps;
inline constexpr auto kMtbDDEps = kDDEps;
using mtbx::hi::precise::dd_sqrt;
template<class... A> inline decltype(auto) mtb_dd_sqrt(A&&... a) { return dd_sqrt(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_exp;
template<class... A> inline decltype(auto) mtb_dd_exp(A&&... a) { return dd_exp(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_log;
template<class... A> inline decltype(auto) mtb_dd_log(A&&... a) { return dd_log(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_pow;
template<class... A> inline decltype(auto) mtb_dd_pow(A&&... a) { return dd_pow(std::forward<A>(a)...); }
using mtbx::hi::precise::sum_neumaier;
template<class... A> inline decltype(auto) mtb_sum_neumaier(A&&... a) { return sum_neumaier(std::forward<A>(a)...); }
using mtbx::hi::precise::sum_dd;
template<class... A> inline decltype(auto) mtb_sum_dd(A&&... a) { return sum_dd(std::forward<A>(a)...); }
using mtbx::hi::precise::dot_dd;
template<class... A> inline decltype(auto) mtb_dot_dd(A&&... a) { return dot_dd(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_to_string;
template<class... A> inline decltype(auto) mtb_dd_to_string(A&&... a) { return dd_to_string(std::forward<A>(a)...); }
using mtbx::hi::precise::dd_rel_err;
template<class... A> inline decltype(auto) mtb_dd_rel_err(A&&... a) { return dd_rel_err(std::forward<A>(a)...); }
}  // namespace mtb::build::cyp

#ifdef MTBBUILD_CYP_PROTECT_TOOL
#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <bcrypt.h>
#  if defined(_MSC_VER)
#    pragma comment(lib, "bcrypt.lib")
#  endif
#elif defined(__linux__)
#  include <sys/random.h>
#endif
namespace {
namespace fs = std::filesystem;
using namespace mtb::build::cyp;

// Key bytes from the operating system's secure generator. Older MinGW builds
// made std::random_device give the SAME numbers every run, so it is not used on Windows.
void secure_random(std::uint8_t* out, std::size_t n) {
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, out, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw std::runtime_error("Windows secure random failed");
#elif defined(__linux__)
    std::size_t got = 0;
    while (got < n) {
        const ssize_t r = getrandom(out + got, n - got, 0);
        if (r < 0) throw std::runtime_error("getrandom failed");
        got += static_cast<std::size_t>(r);
    }
#else
    std::random_device rd;
    for (std::size_t i = 0; i < n; ++i) out[i] = static_cast<std::uint8_t>(rd() & 0xFF);
#endif
}

std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + p.string());
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::string file_hash(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + p.string());
    Sha256 h;
    std::vector<char> buf(1 << 20);
    while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        h.update(buf.data(), static_cast<std::size_t>(f.gcount()));
    }
    if (f.bad()) throw std::runtime_error("read error in " + p.string());
    return mtbbuild_cyp_protect_hex(h.finish());
}

bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return fs::equivalent(a, b, ec);
}

// relative path (UTF-8, forward slashes) -> SHA-256
std::map<std::string, std::string> scan(const fs::path& root, const fs::path& manifest) {
    std::map<std::string, std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file() || same_file(e.path(), manifest)) continue;
        const auto u = e.path().lexically_relative(root).generic_u8string();
        std::string rel(u.begin(), u.end());
        if (rel.find_first_of("\r\n") != std::string::npos)
            throw std::runtime_error("a file name contains a line break; rename it: " + rel);
        out[std::move(rel)] = file_hash(e.path());
    }
    return out;
}

std::string load_key(const fs::path& key_path, const fs::path& root) {
    const fs::path rel = fs::weakly_canonical(key_path).lexically_relative(fs::weakly_canonical(root));
    if (!rel.empty() && *rel.begin() != "..")
        throw std::runtime_error("the key is inside the build folder; move it out");
    std::string key = slurp(key_path);
    if (key.size() < 32) throw std::runtime_error("key is too short; make one with: mtbcyp key <file>");
    return key;
}

int selftest() {
    bool ok =
        mtbbuild_cyp_protect_hex(mtbbuild_cyp_protect_sha256("abc")) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" &&
        mtbbuild_cyp_protect_hex(mtbbuild_cyp_protect_hmac("Jefe", "what do ya want for nothing?")) ==
            "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843" &&
        mtbbuild_cyp_protect_jacobi(1001, 9907) == -1 &&
        mtbbuild_cyp_protect_mod_pow(2, static_cast<u64>(mtbbuild_cyp_protect_weak_log(2, 5, 1000003)), 1000003) == 5;
    const double big[] = {1e16, 1.0, -1e16, 1e-20};
    const bool ok3 =
        dd_rel_err(dd_sqrt(DD(2.0)), kSqrt2) < 1e-30 &&
        dd_rel_err(dd_exp(DD(1.0)), kE) < 1e-30 &&
        dd_rel_err(dd_log(DD(2.0)), kLn2) < 1e-30 &&
        dd_rel_err(DD(1.0) / DD(3.0) * DD(3.0), DD(1.0)) < 1e-31 &&
        dd_rel_err(dd_pow(kSqrt2, 2LL), DD(2.0)) < 1e-31 &&
        dd_rel_err(sum_dd(big), DD(1.0, 1e-20)) < 1e-31 &&
        sum_neumaier(big) == 1.0 &&
        dd_to_string(kSqrt2, 32) == "1.4142135623730950488016887242097e+00";
    std::cout << "maths(part1,2): " << (ok ? "pass" : "FAIL") << "  precise(part3): " << (ok3 ? "pass" : "FAIL") << "\n";
    std::cout << "sqrt(2) = " << dd_to_string(dd_sqrt(DD(2.0))) << "\n";
    std::cout << "e       = " << dd_to_string(dd_exp(DD(1.0))) << "\n";
    ok = ok && ok3;
    std::cout << (ok ? "SELFTEST PASS\n" : "SELFTEST FAIL\n");
    return ok ? 0 : 1;
}

int run(int argc, char** argv) {
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "selftest" && argc == 2) return selftest();
    if (cmd == "key" && argc == 3) {
        if (fs::exists(argv[2])) throw std::runtime_error("that key file already exists; not overwriting");
        std::uint8_t k[32];
        secure_random(k, sizeof k);
        std::ofstream f(argv[2], std::ios::binary);
        f.write(reinterpret_cast<const char*>(k), sizeof k);
        f.close();
        if (!f) throw std::runtime_error("could not write the key (does the folder exist?)");
        std::cout << "key written\n";
        return 0;
    }
    if ((cmd != "make" && cmd != "verify") || argc != 5) {
        std::cout << "mtbcyp selftest | key <file> | make <folder> <key> <manifest> | verify <folder> <key> <manifest>\n";
        return 2;
    }
    const fs::path root = argv[2], manifest = argv[4];
    if (!fs::is_directory(root)) throw std::runtime_error("no such folder");
    const std::string key = load_key(argv[3], root);

    if (cmd == "make") {
        const auto files = scan(root, manifest);
        if (files.empty()) throw std::runtime_error("the folder has no files");
        std::string body;
        for (const auto& [path, hash] : files) body += hash + "  " + path + "\n";
        std::ofstream f(manifest, std::ios::binary);
        f << body << "HMAC " << mtbbuild_cyp_protect_hex(mtbbuild_cyp_protect_hmac(key, body)) << "\n";
        f.close();
        if (!f) throw std::runtime_error("could not write the manifest");
        std::cout << "PROTECTED " << files.size() << " files\n";
        return 0;
    }

    const std::string text = slurp(manifest);
    const std::size_t at = text.rfind("HMAC ");
    if (at == std::string::npos || text.size() != at + 5 + 64 + 1 || text.back() != '\n' ||
        !mtbbuild_cyp_protect_equal(text.substr(at + 5, 64),
            mtbbuild_cyp_protect_hex(mtbbuild_cyp_protect_hmac(key, text.substr(0, at))))) {
        std::cout << "FAIL: manifest was changed, or wrong key\n";
        return 1;
    }
    std::map<std::string, std::string> want;
    for (std::size_t p = 0; p < at;) {
        const std::size_t end = text.find('\n', p);
        const bool ok_line = end != std::string::npos && end < at && end - p > 66 &&
            text.compare(p + 64, 2, "  ") == 0 &&
            text.find_first_not_of("0123456789abcdef", p) >= p + 64;
        if (!ok_line) { std::cout << "FAIL: manifest line is damaged\n"; return 1; }
        want[text.substr(p + 66, end - p - 66)] = text.substr(p, 64);
        p = end + 1;
    }
    const auto have = scan(root, manifest);
    int bad = 0;
    for (const auto& [path, hash] : want) {
        const auto it = have.find(path);
        if (it == have.end()) { std::cout << "MISSING " << path << "\n"; ++bad; }
        else if (it->second != hash) { std::cout << "CHANGED " << path << "\n"; ++bad; }
    }
    for (const auto& entry : have)
        if (!want.count(entry.first)) { std::cout << "ADDED   " << entry.first << "\n"; ++bad; }
    if (bad) { std::cout << "FAIL: " << bad << " problem(s)\n"; return 1; }
    std::cout << "PASS: " << want.size() << " files unchanged\n";
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cout << "ERROR: " << e.what() << "\n";
        return 2;
    }
}
#endif
