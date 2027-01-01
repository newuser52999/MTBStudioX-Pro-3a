#pragma once
#include <filesystem>
#include <fstream>
#include <array>
#include <system_error>
namespace mtb::clone::exporting {
namespace fs = std::filesystem;
enum class Status { verified, invalid_path, destination_exists, io_failure, mismatch };
// Intended for trusted, private staging directories, not hostile concurrent writers.
inline bool equal_files(const fs::path& a, const fs::path& b) {
 std::ifstream x(a,std::ios::binary), y(b,std::ios::binary);
 if (!x || !y) return false;
 std::array<char,8192> p{},q{};
 do {
  p.fill(0); q.fill(0);
  x.read(p.data(),static_cast<std::streamsize>(p.size()));
  y.read(q.data(),static_cast<std::streamsize>(q.size()));
  if(x.gcount()!=y.gcount() || p!=q) return false;
 } while(x && y);
 return x.eof() && y.eof() && !x.bad() && !y.bad();
}
// Publish one already-generated MTB file; never delete source or overwrite output.
inline Status publish(const fs::path& staged, const fs::path& destination) {
 try {
  if(staged.empty() || destination.empty() || destination.extension() != ".mtb" ||
     !fs::is_regular_file(fs::symlink_status(staged))) return Status::invalid_path;
  if(fs::exists(fs::symlink_status(destination))) return Status::destination_exists;
  std::error_code ec;
  if(!fs::copy_file(staged,destination,fs::copy_options::none,ec))
   return ec==std::errc::file_exists ? Status::destination_exists : Status::io_failure;
  return equal_files(staged,destination) ? Status::verified : Status::mismatch;
 } catch(const fs::filesystem_error&) { return Status::io_failure; }
}
}
