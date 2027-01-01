// © 2026 MTBSTUDIOX
#include "v9.hpp"
#include <AssetCore/core.hpp>
#include <fstream>
#include <hybrid_project_persistence.hpp>
#include <sstream>
namespace mtb::recore {
namespace sm = mtb::sim_make;
namespace {
std::string pathOf(std::string p) {
  std::replace(p.begin(), p.end(), '\\', '/');
  safe(p);
  return p;
}
void load9(const fs::path &file, sm::HybridProjectSession &s) {
  auto text = read(file, 64ULL << 20);
  check(text.starts_with("MTBHYBRID 9\n") ||
            text.starts_with("MTBHYBRID 9\r\n"),
        "V9 only");
  std::istringstream in(text);
  check(sm::load_project(in, s), "invalid V9");
  auto reference = [&](uint64_t id, sm::AssetKind kind) {
    auto a = s.assets().find(id);
    check(a && a->kind == kind && a->state == sm::AssetState::Imported,
          "dangling V9 reference");
  };
  for (auto &scene : s.video_scenes().scenes())
    reference(scene.source_video_asset_id, sm::AssetKind::Video);
  for (auto &line : s.dialogue().cues())
    if (line.voice_asset_id)
      reference(line.voice_asset_id, sm::AssetKind::Audio);
  for (auto &binding : s.audio_bindings().records())
    reference(binding.asset_id, sm::AssetKind::Audio);
}
void fingerprint(const fs::path &file, std::string expected,
                 const std::string &actual) {
  for (char &c : expected)
    if (c >= 'A' && c <= 'Z')
      c = char(c + 32);
  if (expected.empty())
    return;
  if (expected.starts_with("sha256:"))
    expected.erase(0, 7);
  if (expected.starts_with("fnv1a64:") || expected.starts_with("fnv1a64-")) {
    std::ifstream in(file, std::ios::binary);
    char data[65536];
    uint64_t value = 14695981039346656037ULL;
    while (in.read(data, sizeof(data)) || in.gcount())
      for (std::streamsize i = 0; i < in.gcount(); ++i)
        value =
            (value ^ static_cast<unsigned char>(data[i])) * 1099511628211ULL;
    std::ostringstream hex;
    hex << std::hex << std::setfill('0') << std::setw(16) << value;
    check(in.eof() && !in.bad() &&
              (expected.substr(8) == hex.str() ||
               expected.substr(8) == std::to_string(value)),
          "FNV fingerprint mismatch");
  } else
    check(expected == actual, "unknown or mismatched asset fingerprint");
}
} // namespace
Job inventoryV9(const fs::path &document, const fs::path &destination,
                const std::string &target) {
  inspect(document);
  check(fs::is_regular_file(document), "V9 document required");
  Job j;
  auto root = fs::canonical(document).parent_path();
  j.request.source = root;
  j.request.destination = destination;
  j.revision = sha(document);
  j.sourceId = "v9-" + j.revision;
  j.targetId = target;
  j.keepContext = true;
  sm::HybridProjectSession s;
  load9(document, s);
  switch (s.setup().engine) {
  case sm::EngineId::Fighting:
    j.route.profile = Profile::Fighting;
    break;
  case sm::EngineId::SurvivalHorror:
    j.route.profile = Profile::Horror;
    break;
  case sm::EngineId::TransportTycoon:
    j.route.profile = Profile::Simulation;
    break;
  case sm::EngineId::Racing:
    j.route.profile = Profile::Racing;
    break;
  case sm::EngineId::FPS:
    j.route.profile = Profile::FPS;
    break;
  case sm::EngineId::Platformer:
    j.route.profile = Profile::Platformer;
    break;
  default:
    throw std::runtime_error("host profile needs mapping");
  }
  j.route.studio = Studio::Game;
  Item project{"project",
               pathOf(document.filename().string()),
               j.revision,
               rc_plan::SourceKind::NativeProject,
               rc_plan::LicenceState::Approved,
               true,
               {}};
  std::set<std::string> seen{project.relativePath};
  auto add = [&](std::string id, std::string path, std::string recorded,
                 bool extra) {
    path = pathOf(path);
    if (extra && seen.contains(path) && path != project.relativePath)
      return;
    check(seen.insert(path).second, "ambiguous V9 alias");
    auto file = root / path;
    inspect(file);
    check(fs::is_regular_file(file), "missing asset");
    auto digest = sha(file);
    fingerprint(file, recorded, digest);
    project.dependencies.push_back(id);
    j.inventory.push_back({id,
                           path,
                           digest,
                           rc_plan::SourceKind::Asset,
                           rc_plan::LicenceState::Approved,
                           true,
                           {}});
  };
  for (auto &a : s.assets().records()) {
    auto id = std::to_string(a.id);
    add(id, a.relative_source, a.content_hash, false);
    if (a.relative_source == "MTBProp-" + id + "/model.glb") {
      auto recipe = "MTBProp-" + id + "/recipe.mtb";
      inspect(root / recipe);
      auto encoded = read(root / recipe, 16384);
      auto model = asset_core::decode(encoded);
      check(asset_core::fingerprint(encoded) == a.id && model.kind == a.kind,
            "recipe identity");
      auto &deps = j.inventory.back().dependencies;
      for (auto parent : model.dependencies) {
        const auto *record = s.assets().find(parent);
        check(parent != a.id && record &&
                  record->state == sm::AssetState::Imported,
              "recipe input");
        deps.push_back(std::to_string(parent));
      }
      deps.push_back("recipe-" + id);
      add("recipe-" + id, recipe, "", false);
    }
  }
  unsigned i = 0;
  for (auto &layer : s.stage_config().layers)
    if (!layer.path.empty())
      add("layer" + std::to_string(++i), mtb::path_utf8(fs::path(layer.path)),
          "", true);
  for (auto &scene : s.video_scenes().scenes())
    if (!scene.thumbnail_relative_path.empty())
      add("thumb" + std::to_string(scene.id), scene.thumbnail_relative_path, "",
          true);
  check(j.revision == sha(document), "document changed");
  j.inventory.push_back(std::move(project));
  return j;
}
Revision commitV9(const Job &j, Host host) {
  check(j.keepContext, "editable project needs full context");
  auto it = std::find_if(j.inventory.begin(), j.inventory.end(),
                         [](auto &a) { return a.id == "project"; });
  check(it != j.inventory.end() && it->sha256 == j.revision,
        "project baseline");
  safe(it->relativePath);
  host.projectFile = it->relativePath;
  host.updateProject = [doc = host.projectFile](const fs::path &stage,
                                                const Hashes &before,
                                                const Hashes &after) {
    auto file = stage / doc;
    sm::HybridProjectSession session;
    load9(file, session);
    bool changed = false;
    for (auto &a : session.assets().records()) {
      auto path = pathOf(a.relative_source);
      auto &digest = after.at(path);
      if (path == "MTBProp-" + std::to_string(a.id) + "/model.glb") {
        auto recipe = "MTBProp-" + std::to_string(a.id) + "/recipe.mtb";
        check(after.at(recipe) == before.at(recipe) &&
                  digest == before.at(path),
              "use AssetCore to generate a new recipe ID");
      }
      if (digest != before.at(path)) {
        if (fs::path(path).extension() == ".glb") {
          auto bytes = read(stage / path, 128ULL << 20);
          check(
              mtb::geometry::glb_container_valid({bytes.begin(), bytes.end()}),
              "invalid GLB");
        }
        check(session.assets().set_import_result(a.id, a.state,
                                                 "sha256:" + digest),
              "V9 asset update");
        changed = true;
      }
    }
    for (auto &layer : session.stage_config().layers)
      if (!layer.path.empty())
        check(after.contains(pathOf(mtb::path_utf8(fs::path(layer.path)))),
              "missing layer");
    for (auto &scene : session.video_scenes().scenes())
      if (!scene.thumbnail_relative_path.empty())
        check(after.contains(pathOf(scene.thumbnail_relative_path)),
              "missing thumbnail");
    if (changed) {
      std::ostringstream out;
      check(sm::save_project(out, session), "V9 write");
      write(file, out.str());
      sm::HybridProjectSession reopened;
      load9(file, reopened);
      check(reopened.assets().records().size() ==
                session.assets().records().size(),
            "V9 catalogue loss");
      for (auto &a : session.assets().records()) {
        auto other = reopened.assets().find(a.id);
        check(other && other->content_hash == a.content_hash &&
                  other->relative_source == a.relative_source,
              "V9 remap");
      }
    }
  };
  return commit(j, host);
}
} // namespace mtb::recore
