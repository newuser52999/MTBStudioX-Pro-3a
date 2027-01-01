// © 2026 MTBSTUDIOX
#pragma once
#include "../../WindowsNext/Source/Core/project_dependencies.hpp"
#include "../AssetCore/core.hpp"
#include <algorithm>
#include <cstdio>

namespace mtb::save {
namespace fs = std::filesystem;
namespace ac = asset_core;
namespace sm = sim_make;
namespace data = hybrid::storage;

// Files must already be rendered into project-relative storage by the owning
// generator. Register an explicit list, never the surrounding AI directory.
struct Delivery {
  ac::Studio studio;
  ac::Consumer producer;
  ac::Mode mode;
  std::vector<fs::path> files;
};
inline bool register_output(sm::HybridProjectSession &project,
                            const fs::path &root, Delivery batch) {
  if (!project.open() || unsigned(batch.studio) >= 5 ||
      unsigned(batch.producer) >= 8 || unsigned(batch.mode) > 2 ||
      batch.files.empty() || batch.files.size() > 4096 ||
      (batch.mode == ac::Mode::AI && !project.ai().enabled()))
    return false;
  auto db = project.assets();
  std::sort(batch.files.begin(), batch.files.end());
  auto prefix = "MTB/" + std::to_string(unsigned(batch.studio)) + "/" +
                std::to_string(unsigned(batch.producer)) + "/" +
                std::to_string(unsigned(batch.mode)) + "/";
  for (auto &path : batch.files) {
    if (!data::relative(path) ||
        !data::directories((root / path).parent_path()) ||
        !data::plain(root / path, false, false))
      return false;
    auto name = path_generic_utf8(path);
    auto key = ac::path_key(name);
    auto ext = ac::path_key(path_utf8(path.extension()));
    static const std::set<std::string> allowed = {
        ".obj", ".csv", ".mtl", ".glb", ".avi",  ".wav", ".ppm",
        ".pgm", ".png", ".bmp", ".txt", ".json", ".svg", ".pfm"};
    const bool descriptor=batch.producer==ac::Consumer::Asset && path.filename()=="category.mtb";
    if ((!allowed.count(ext) && !descriptor) ||
        key.find("verifiedweights/") != std::string::npos)
      return false;
    std::error_code ec;
    auto size = fs::file_size(root / path, ec);
    std::uint64_t h;
    if (ec || !size || size > 128ull * 1024 * 1024 ||
        !data::file_hash(root / path, h))
      return false;
    char digest[32]{};
    std::snprintf(digest, sizeof digest, "fnv1a64:%016llx",
                  static_cast<unsigned long long>(h));
    auto id = ac::fingerprint(key);
    auto kind = sm::AssetKind::Effect;
    if (ext == ".wav")
      kind = sm::AssetKind::Audio;
    else if (ext == ".avi")
      kind = sm::AssetKind::Video;
    else if (ext == ".obj" || ext == ".glb")
      kind = batch.producer == ac::Consumer::Character
                 ? sm::AssetKind::Character
                 : sm::AssetKind::Building;
    else if (ext == ".bmp" || ext == ".png" || ext == ".pgm" || ext == ".ppm")
      kind = sm::AssetKind::Image;
    else if (batch.producer == ac::Consumer::Stage)
      kind = sm::AssetKind::Stage;
    auto label = prefix + path_utf8(path.filename());
    if (auto r = db.find(id)) {
      if (r->relative_source != name || r->content_hash != digest ||
          r->state != sm::AssetState::Imported || r->logical_name != label ||
          r->kind != kind || r->engine != project.setup().engine)
        return false;
      continue;
    }
    for (auto &prior : db.records())
      if (ac::path_key(prior.relative_source) == key)
        return false;
    if (!db.add({id, project.setup().engine, kind, label, name, digest,
                 sm::AssetState::Imported}))
      return false;
  }
  project.assets() = std::move(db);
  return true;
}
} // namespace mtb::save
