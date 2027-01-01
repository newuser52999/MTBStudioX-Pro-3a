// © 2026 MTBSTUDIOX
#pragma once
#include "hybrid_project_files.hpp"
#include <array>
#include <cstdint>

namespace mtb::hybrid::storage {
namespace fs = std::filesystem;
namespace disk = sim_make::project_file_detail;

// Include every directory component. A regular leaf alone does not establish
// that a relocation or recovery stays inside the selected workspace.
inline bool plain(const fs::path &path, bool directory, bool allow_missing) {
  std::error_code ec;
  auto st = fs::symlink_status(path, ec);
  if (st.type() == fs::file_type::not_found)
    return allow_missing;
  if (ec || fs::is_symlink(st))
    return false;
#ifdef _WIN32
  auto attrs = GetFileAttributesW(path.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES ||
      (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
    return false;
#endif
  return directory ? fs::is_directory(st) : fs::is_regular_file(st);
}
inline bool directories(fs::path path) {
  while (!path.empty()) {
    if (!plain(path, true, true))
      return false;
    auto parent = path.parent_path();
    if (parent == path)
      break;
    path = std::move(parent);
  }
  return true;
}
inline bool relative(const fs::path &path) {
  if (path.empty() || path.has_root_path() || !path.has_filename())
    return false;
  for (auto &component : path) {
    auto s = path_utf8(component);
    if (s.empty() || s == ".." || s == "." ||
        s.find_first_of(":\\") != std::string::npos ||
        s.find('\0') != std::string::npos || s.back() == ' ' || s.back() == '.')
      return false;
  }
  return true;
}
inline bool file_hash(const fs::path &file, std::uint64_t &value) {
  std::ifstream input(file, std::ios::binary);
  if (!input)
    return false;
  value = 14695981039346656037ull;
  char buffer[65536];
  while (input) {
    input.read(buffer, sizeof buffer);
    for (std::streamsize i = 0; i < input.gcount(); ++i)
      value =
          (value ^ static_cast<unsigned char>(buffer[i])) * 1099511628211ull;
  }
  return input.eof() && !input.bad();
}
// Asset Generator V40 registers the first LOD with the fingerprint of
// its ten-file manifest. Treat the group as one project dependency.
inline constexpr std::array<const char *, 10> pieces{"original-asset-lod0.obj",
                                                     "original-asset-lod1.obj",
                                                     "original-asset-lod2.obj",
                                                     "asset.mtl",
                                                     "asset-base.ppm",
                                                     "asset-normal.ppm",
                                                     "asset-metallic.pgm",
                                                     "asset-roughness.pgm",
                                                     "asset-ao.pgm",
                                                     "asset-height.pgm"};
inline bool prop(const sim_make::AssetRecord &item) {
  return item.relative_source ==
         "MTBProp-" + std::to_string(item.id) + "/model.glb";
}
inline bool valid_prop(const fs::path &dir, const sim_make::AssetRecord &item) {
  auto recipe = dir / "recipe.mtb";
  std::uint64_t h;
  std::error_code ec;
  return plain(recipe, false, false) && fs::file_size(recipe, ec) <= 16384 &&
         !ec && file_hash(recipe, h) && (h ? h : 1) == item.id &&
         file_hash(dir / "model.glb", h) &&
         item.content_hash == "fnv1a64-" + std::to_string(h ? h : 1);
}
inline bool group(const sim_make::AssetRecord &item) {
  return item.content_hash.compare(0, 8, "fnv1a64-") == 0 &&
         item.relative_source.rfind("MTBAsset-", 0) == 0;
}
// V50 can omit both higher LOD files. The manifest ID still has to match.
inline bool single_lod(const fs::path &dir) {
  std::error_code ec;
  return fs::symlink_status(dir / pieces[1], ec).type() ==
             fs::file_type::not_found &&
         fs::symlink_status(dir / pieces[2], ec).type() ==
             fs::file_type::not_found;
}
inline bool valid_group(const fs::path &root,
                        const sim_make::AssetRecord &item) {
  const auto dir = "MTBAsset-" + std::to_string(item.id);
  if (item.relative_source != dir + "/" + pieces.front() ||
      item.content_hash != "fnv1a64-" + std::to_string(item.id) ||
      !directories(root / dir))
    return false;
  std::uint64_t id = 14695981039346656037ull;
  bool single = single_lod(root / dir);
  for (auto name : pieces) {
    if (single && (name == pieces[1] || name == pieces[2]))
      continue;
    auto path = root / dir / name;
    std::error_code ec;
    if (!plain(path, false, false))
      return false;
    auto size = fs::file_size(path, ec);
    std::uint64_t digest;
    if (ec || !size || size > (16u << 20) || !file_hash(path, digest))
      return false;
    auto line = std::string(name) + " " + std::to_string(size) + " " +
                std::to_string(digest ? digest : 1) + "\n";
    for (unsigned char c : line)
      id = (id ^ c) * 1099511628211ull;
  }
  return (id ? id : 1) == item.id;
}

using Paths = std::set<fs::path, disk::StorageNameLess>;
inline bool dependencies(const sim_make::HybridProjectSession &session,
                         Paths &files, const fs::path &root) {
  auto add = [&](const fs::path &path) {
    if (!storage::relative(path))
      return false;
    auto inserted = files.insert(path);
    return *inserted.first == path;
  };
  auto bound = [&](std::uint64_t id, sim_make::AssetKind kind) {
    auto r = session.assets().find(id);
    return r && r->state == sim_make::AssetState::Imported && r->kind == kind;
  };
  for (const auto &item : session.assets().records()) {
    if (item.state != sim_make::AssetState::Imported)
      continue;
    auto path = utf8_path(item.relative_source);
    if (!add(path))
      return false;
    if (prop(item) && !add(path.parent_path() / "recipe.mtb"))
      return false;
    if (group(item)) {
      auto single = single_lod(root / path.parent_path());
      for (auto part : pieces) {
        if (single && (part == pieces[1] || part == pieces[2]))
          continue;
        if (!add(path.parent_path() / part))
          return false;
      }
    }
  }
  for (auto &layer : session.stage_config().layers)
    if (!layer.path.empty() && !add(fs::path(layer.path)))
      return false;
  for (auto &scene : session.video_scenes().scenes()) {
    if (!bound(scene.source_video_asset_id, sim_make::AssetKind::Video))
      return false;
    if (!scene.thumbnail_relative_path.empty() &&
        !add(utf8_path(scene.thumbnail_relative_path)))
      return false;
  }
  for (auto &cue : session.dialogue().cues())
    if (cue.voice_asset_id &&
        !bound(cue.voice_asset_id, sim_make::AssetKind::Audio))
      return false;
  for (auto &event : session.audio_bindings().records())
    if (!bound(event.asset_id, sim_make::AssetKind::Audio))
      return false;
  return true;
}

// Plan every file before writing the first. Only exclusively created,
// byte-verified copies belong to this operation. Never delete a reused file.
class Transfer {
  struct Item {
    fs::path from, to;
    bool owned = false;
  };
  std::vector<Item> items;
  bool committed = false;
  std::uintmax_t reusedBytes = 0;

public:
  Transfer() = default;
  Transfer(const Transfer &) = delete;
  Transfer &operator=(const Transfer &) = delete;
  ~Transfer() {
    if (committed)
      return;
    std::error_code ec;
    for (auto &f : items)
      if (f.owned && disk::identical_files(f.from, f.to))
        fs::remove(f.to, ec);
  }
  bool plan(const Paths &files, const fs::path &source,
            const fs::path &project) {
    auto root = project.parent_path();
    if (!directories(root) || !plain(project, false, true))
      return false;
    Paths reserved{project};
    for (auto suffix : {".tmp", ".bak.tmp", ".bak.evicting", ".bak.journal",
                        ".bak.journal.tmp", ".saving", ".saving.linux"})
      reserved.insert(disk::suffixed_path(project, suffix));
    for (unsigned i = 1; i <= 20; ++i) {
      reserved.insert(disk::suffixed_path(project, ".bak" + std::to_string(i)));
      reserved.insert(
          disk::suffixed_path(project, ".damaged." + std::to_string(i)));
      reserved.insert(
          disk::interrupted_path(disk::suffixed_path(project, ".tmp"), i));
    }
    for (auto &rel : files) {
      auto a = (source / rel).lexically_normal(),
           b = (root / rel).lexically_normal();
      for (auto p = b.parent_path(); p != root && p.has_relative_path();
           p = p.parent_path())
        if (reserved.count(p))
          return false;
      if (reserved.count(a) || reserved.count(b) ||
          !directories(a.parent_path()) || !plain(a, false, false) ||
          !directories(b.parent_path()) || !plain(b, false, true))
        return false;
      std::error_code ec;
      bool exists = fs::exists(b, ec);
      if (ec)
        return false;
      if (exists && (!fs::equivalent(a, b, ec) || ec) &&
          !disk::identical_files(a, b))
        return false;
      if (!exists)
        items.push_back({a, b, false});
      else {
        auto size = fs::file_size(a, ec);
        if (ec || size > std::uintmax_t(-1) - reusedBytes)
          return false;
        reusedBytes += size;
      }
    }
    return true;
  }
  bool prepare(save::Control &control, const fs::path &root,
               std::uintmax_t overhead) const {
    std::uintmax_t bytes = 0;
    for (auto &item : items) {
      auto size = fs::file_size(item.from);
      if (size > control.maxCopy - bytes)
        return control.fail(save::Fault::Space);
      bytes += size;
    }
    control.reused = reusedBytes;
    control.total = bytes;
    return control.room(root, overhead);
  }
  bool copy(save::Control &control) {
    std::error_code ec;
    for (auto &f : items) {
      fs::create_directories(f.to.parent_path(), ec);
      if (ec || !directories(f.to.parent_path()))
        return false;
      std::ifstream input(f.from, std::ios::binary);
      save::io::NewFile output(f.to);
      if (!input || !output.valid())
        return false;
      char buffer[65536];
      while (input) {
        input.read(buffer, sizeof buffer);
        const auto n = input.gcount();
        if (n && !output.write(buffer, static_cast<std::size_t>(n)))
          return false;
        control.bytes += static_cast<std::uintmax_t>(n);
        if (!control.step(save::Phase::Copying))
          return false;
      }
      if (!input.eof() || input.bad() || !output.close(true))
        return false;
      f.owned = true;
      if (!disk::identical_files(f.from, f.to))
        return false;
    }
    return true;
  }
  void commit() { committed = true; }
};
} // namespace mtb::hybrid::storage
