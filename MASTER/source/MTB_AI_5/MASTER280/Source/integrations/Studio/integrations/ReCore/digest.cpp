// © 2026 MTBSTUDIOX
#include "core.hpp"
#include <array>
#include <fstream>
#ifdef _WIN32
#include <bcrypt.h>
#include <windows.h>
#else
#include <memory>
#include <openssl/evp.h>
#endif
namespace mtb::recore {
std::string sha(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  check(bool(in), "cannot read asset");
  std::array<unsigned char, 65536> block;
  std::array<unsigned char, 32> digest{};
#ifdef _WIN32
  struct State {
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    ~State() {
      if (hash)
        BCryptDestroyHash(hash);
      if (alg)
        BCryptCloseAlgorithmProvider(alg, 0);
    }
  } ctx;
  check(BCryptOpenAlgorithmProvider(&ctx.alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                    0) >= 0 &&
            BCryptCreateHash(ctx.alg, &ctx.hash, nullptr, 0, nullptr, 0, 0) >=
                0,
        "SHA init");
#else
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(),
                                                              EVP_MD_CTX_free);
  check(ctx && EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) == 1,
        "SHA init");
#endif
  while (in.read(reinterpret_cast<char *>(block.data()), block.size()) ||
         in.gcount()) {
#ifdef _WIN32
    check(BCryptHashData(ctx.hash, block.data(),
                         static_cast<ULONG>(in.gcount()), 0) >= 0,
          "SHA update");
#else
    check(EVP_DigestUpdate(ctx.get(), block.data(), in.gcount()) == 1,
          "SHA update");
#endif
  }
  check(in.eof() && !in.bad(), "read failure");
#ifdef _WIN32
  check(BCryptFinishHash(ctx.hash, digest.data(), 32, 0) >= 0, "SHA final");
#else
  unsigned n = 0;
  check(EVP_DigestFinal_ex(ctx.get(), digest.data(), &n) == 1 && n == 32,
        "SHA final");
#endif
  std::string out;
  for (unsigned b : digest) {
    constexpr char hex[] = "0123456789abcdef";
    out += hex[b >> 4];
    out += hex[b & 15];
  }
  return out;
}
} // namespace mtb::recore
