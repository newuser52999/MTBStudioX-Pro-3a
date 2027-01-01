// © 2026 MTBSTUDIOX
#include <filesystem>
#include <fstream>
#include <memory>
#include <openssl/evp.h>
#include <string_view>
namespace mtb::hybrid::storage {
bool matches_sha256(const std::filesystem::path &file,
                    std::string_view digest) {
  if (digest.size() != 64)
    return false;
  std::ifstream in(file, std::ios::binary);
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(),
                                                              EVP_MD_CTX_free);
  if (!in || !ctx || EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1)
    return false;
  char chunk[32768];
  while (in.read(chunk, sizeof chunk) || in.gcount()) {
    if (EVP_DigestUpdate(ctx.get(), chunk, static_cast<size_t>(in.gcount())) !=
        1)
      return false;
  }
  unsigned char h[EVP_MAX_MD_SIZE];
  unsigned n = 0;
  if (in.bad() || !in.eof() || EVP_DigestFinal_ex(ctx.get(), h, &n) != 1 ||
      n != 32)
    return false;
  auto digit = [](char ch) -> int {
    if (ch >= '0' && ch <= '9')
      return ch - '0';
    if (ch >= 'a' && ch <= 'f')
      return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
      return ch - 'A' + 10;
    return -1;
  };
  for (unsigned i = 0; i < n; ++i)
    if (digit(digest[2 * i]) != h[i] / 16 ||
        digit(digest[2 * i + 1]) != h[i] % 16)
      return false;
  return true;
}
} // namespace mtb::hybrid::storage
