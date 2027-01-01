// © 2026 MTBSTUDIOX
#include "../Source/Core/mtb_save_reopen_export.hpp"
#include <iostream>
#include <stdexcept>
using namespace mtb;
namespace fs = std::filesystem;
namespace sm = sim_make;
using save::Result;
using Engine = save::Engine;
using namespace std::string_literals;
static void need(bool b) {
  if (!b)
    throw std::runtime_error("condition failed");
}
static void put(const fs::path &p, const std::string &s) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  out << s;
  out.close();
  need(bool(out));
}
static std::string get(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  need(bool(in));
  return {std::istreambuf_iterator<char>(in), {}};
}
static std::string fingerprint(const fs::path &p) {
  std::uint64_t h;
  need(hybrid::storage::file_hash(p, h));
  std::ostringstream o;
  o << "fnv1a64:" << std::hex << std::setfill('0') << std::setw(16) << h;
  return o.str();
}
static bool insert(Engine &e, unsigned id, const std::string &name) {
  return e.project().add_asset(
      {id, e.project().setup().engine, sm::AssetKind::Building,
       "item" + std::to_string(id), name,
       fingerprint(e.project_asset_root() / name), sm::AssetState::Imported});
}
static auto fresh(const fs::path &root) {
  auto p = std::make_unique<Engine>();
  sm::ProjectSetup setup;
  setup.project_name = "Editable";
  need(p->create_project(setup));
  p->set_project_asset_root(root);
  return p;
}
static void run(int v, const fs::path &base) {
  auto root = base / "input", src = root / "p.mtb", out = base / "copy",
       file = out / "p.mtb";
  fs::create_directories(root);
  auto host = fresh(root);
  auto &h = *host;
  auto item = root / "Assets/a.obj", dest = out / "Assets/a.obj";
  put(item, "abc");
  need(insert(h, 1, "Assets/a.obj"));
  need(h.save_project_file(src));
  auto bytes = get(src);
  auto read = std::make_unique<Engine>();
  auto &r = *read;
  auto name = [&] { return r.project().assets().find(1)->logical_name; };
  auto autoFile = root / "p.mtb.autosave.mtbx";
  save::Autosave job;
  fs::path selected;
  auto snapshot = [&] {
    need(job.submit(h, src) == Result::Ok);
    need(job.finish(true) == Result::Ok);
  };
  auto backup = [&] {
    need(h.rename_project_asset(1, "revision") && h.save_project_file(src));
  };
  switch (v) {
  case 1:
    need(std::string(save::feature_name) == "Mtb Save, Reopen and Export" &&
         bytes.rfind("MTBHYBRID 9\n", 0) == 0);
    break;
  case 2:
    need(!r.save_project_file(file) && !fs::exists(file));
    break;
  case 3:
    need(!insert(h, 1, "Assets/a.obj") &&
         h.project().assets().records().size() == 1);
    break;
  case 4: {
    sm::ProjectSetup setup;
    setup.project_name = "New";
    need(h.create_project(setup) && h.project_asset_root().empty() &&
         h.project().assets().records().empty());
    break;
  }
  case 5:
    for (auto profile : sm::engines) {
      sm::ProjectSetup setup;
      setup.engine = profile.id;
      setup.project_name = profile.display_name;
      if (!profile.supports_physics_provider)
        setup.physics = stage::PhysicsProvider::None;
      need(h.create_project(setup) && h.save_project_file(file) &&
           r.load_project_file(file) &&
           r.project().setup().engine == profile.id);
    }
    break;
  case 6: {
    std::istringstream legacy(
        "MTBHYBRID 1\n\"Legacy\" 1 0 0 1 0 1\n0\n0 0 0 0 0\n");
    need(r.load_project(legacy) && r.save_project_file(file) &&
         get(file).rfind("MTBHYBRID 9\n", 0) == 0);
    break;
  }
  case 7:
    put(file, "MTBHYBRID 10\n" + bytes.substr(12));
    need(!h.load_project_file(file) && h.project().assets().find(1));
    break;
  case 8:
    need(h.save_project_file(src) && get(src) == bytes &&
         r.load_project_file(src) && name() == "item1");
    break;
  case 9:
    for (size_t n = 0; n < bytes.size(); n += 17) {
      std::istringstream broken(bytes.substr(0, n));
      need(!h.load_project(broken) && h.project().assets().find(1));
    }
    break;
  case 10:
    put(file, bytes + "garbage");
    need(!h.load_project_file(file) && get(src) == bytes);
    break;
  case 11:
    need(!r.load_project_file(src, bytes.size() - 1) &&
         r.load_project_file(src, bytes.size()));
    break;
  case 12:
    put(item, "abd");
    need(!h.save_project_file(src) && !h.save_project_file(file) &&
         !fs::exists(dest) && get(src) == bytes);
    break;
  case 13:
    put(dest, "xyz");
    need(!h.save_project_file(file) && !fs::exists(file) && get(dest) == "xyz");
    break;
  case 14:
    put(root / "Assets/z.obj", "z");
    need(insert(h, 2, "Assets/z.obj"));
    put(out / "Assets/z.obj", "other");
    need(!h.save_project_file(file) && !fs::exists(dest) &&
         get(out / "Assets/z.obj") == "other");
    break;
  case 15:
    put(dest, "abc");
    {
      auto t = fs::last_write_time(dest);
      need(h.save_project_file(file) && fs::last_write_time(dest) == t &&
           r.load_project_file(file));
    }
    break;
  case 16: {
    fs::create_directory(out);
    sm::project_file_detail::ProjectWriteGuard lock(file);
    need(lock.acquired() && !h.save_project_file(file) && !fs::exists(dest));
    break;
  }
  case 17: {
    // Single-LOD V50 and three-LOD V40 share the same on-disk manifest rules.
    std::string manifest;
    auto dir = root / "lod";
    for (auto filename : hybrid::storage::pieces) {
      if (filename == hybrid::storage::pieces[1] ||
          filename == hybrid::storage::pieces[2])
        continue;
      auto path = dir / filename;
      put(path, "abc");
      manifest += std::string(filename) + " 3 16654208175385433931\n";
    }
    put(root / "manifest", manifest);
    std::uint64_t id;
    need(hybrid::storage::file_hash(root / "manifest", id));
    auto folder = "MTBAsset-" + std::to_string(id);
    fs::rename(dir, root / folder);
    need(h.project().add_asset(
        {id, h.project().setup().engine, sm::AssetKind::Building, "Asset",
         folder + "/original-asset-lod0.obj", "fnv1a64-" + std::to_string(id),
         sm::AssetState::Imported}));
    need(h.save_project_file(file) && r.load_project_file(file) &&
         get(out / folder / "asset-normal.ppm") == "abc");
    put(root / folder / "original-asset-lod1.obj", "partial");
    need(!h.save_project_file(file));
    fs::remove(root / folder / "original-asset-lod1.obj");
    stage::StageConfig stage;
    stage.layers[0].path = L"Layers/city.png";
    put(root / "Layers/city.png", "layer");
    need(h.project().restore_stage_config(stage) && h.save_project_file(file) &&
         get(out / "Layers/city.png") == "layer");
    break;
  }
  case 18: {
    stage::StageConfig stage;
    stage.layers[0].path = L"../outside";
    need(h.project().restore_stage_config(stage) &&
         !h.save_project_file(file) && !fs::exists(dest));
    break;
  }
  case 19:
    need(h.project().dialogue().add({1, 0, 100, "hello", "en", 99}) &&
         !h.save_project_file(file) && !fs::exists(dest));
    break;
  case 20:
    put(root / "p.mtb.tmp", "user data");
    need(insert(h, 2, "p.mtb.tmp") && !h.save_project_file(src) &&
         get(root / "p.mtb.tmp") == "user data");
    break;
  case 21:
    need(job.submit(h, src) == Result::Ok &&
         job.submit(h, src) == Result::Busy &&
         h.rename_project_asset(1, "later") && job.finish(true) == Result::Ok &&
         r.load_project_file(autoFile) && name() == "item1");
    break;
  case 22:
    snapshot();
    need(job.submit(h, src) == Result::Ok &&
         job.finish(true) == Result::Unchanged &&
         !fs::exists(root / "p.mtb.autosave.mtbx.bak1"));
    break;
  case 23:
    for (unsigned i = 1; i <= 24; ++i)
      need(h.rename_project_asset(1, "n" + std::to_string(i)) &&
           h.save_project_file(src, 20));
    need(r.load_project_file(root / "p.mtb.bak20") && name() == "n4" &&
         !fs::exists(root / "p.mtb.bak21") && !h.save_project_file(src, 21));
    break;
  case 24:
    backup();
    put(src, "truncated");
    need(save::reopen(r, src, selected) == Result::Ok &&
         selected == root / "p.mtb.bak1" && name() == "item1" &&
         get(src) == "truncated");
    break;
  case 25:
    need(h.rename_project_asset(1, "new") && h.save_project_file(file));
    fs::rename(root, base / "offline");
    need(r.load_project_file(file) && name() == "new" &&
         r.rename_project_asset(1, "edit") && r.save_project_file(file) &&
         r.load_project_file(file) && name() == "edit");
    break;
  case 26:
    need(h.rename_project_asset(1, "unsaved"));
    snapshot();
    need(save::reopen(r, src, selected) == Result::Ok && name() == "item1" &&
         save::reopen(r, src, selected, true) == Result::Ok &&
         name() == "unsaved");
    break;
  case 27:
    put(root / "p.mtb.tmp.interrupted.20.mtbx", bytes);
    fs::remove(src);
    need(save::reopen(r, src, selected) == Result::Ok && name() == "item1");
    break;
  case 28:
    put(item, "wrong");
    need(save::reopen(h, src, selected) == Result::ReopenFailed &&
         h.project().assets().find(1));
    break;
  case 29: {
    stage::StageConfig s;
    s.zoom = 1.75;
    s.camera_x = 42;
    need(h.project().restore_stage_config(s) && h.save_project_file(file) &&
         r.load_project_file(file) && r.project().stage_config().zoom == 1.75);
    break;
  }
  case 30:
    need(h.project().restore_character_skeleton(
             10, {{"root", -1, {1, 2, 3}, {0, 0, 0, 1}, {1, 1, 1}}}) &&
         h.save_project_file(file) && r.load_project_file(file) &&
         r.project().has_character_skeleton(10));
    break;
  case 31:
    need(h.project().dialogue().add({7, 12, 240, "Hello", "en", 0}) &&
         h.save_project_file(file) && r.load_project_file(file) &&
         r.project().dialogue().cues().at(0).text == "Hello");
    break;
  case 32: {
    media::EditableVideoScene s;
    s.id = 10;
    s.source_video_asset_id = 2;
    s.source_end_ms = 500;
    s.name = "Edit";
    s.thumbnail_relative_path = "Thumbnails/VideoScenes/scene_10.png";
    put(root / s.thumbnail_relative_path, "thumbnail");
    put(root / "clip.avi", "fixture");
    need(h.project().add_asset({2, h.project().setup().engine,
                                sm::AssetKind::Video, "video", "clip.avi", "",
                                sm::AssetState::Imported}) &&
         h.project().video_scenes().add(s) && h.save_project_file(file) &&
         get(out / s.thumbnail_relative_path) == "thumbnail" &&
         r.load_project_file(file));
    break;
  }
  case 33:
    need(!h.project().configure_ai(sm::AiProvider::Remote, true, true) &&
         h.save_project_file(file) && r.load_project_file(file) &&
         !r.project().ai().enabled());
    break;
  case 34:
    need(h.project().configure_ai(sm::AiProvider::Local, true, false) &&
         h.save_project_file(file) && r.load_project_file(file) &&
         r.project().ai().enabled() && !r.project().ai().online_enabled());
    break;
  case 35: {
    auto &ai = h.project().ai();
    sm::ResearchSource record{"local/lesson", "1", "lesson"};
    need(h.project().configure_ai(sm::AiProvider::Local, true, false) &&
         ai.set_research_enabled(true) && ai.record_source(record) &&
         !ai.record_source(record) && h.save_project_file(file) &&
         r.load_project_file(file) && r.project().ai().sources().size() == 1);
    break;
  }
  case 36:
    put(root / "VerifiedWeights/creative-v2.bin", "private");
    put(root / "notes.jsonl", "private");
    need(save::export_project(h, out) == Result::Ok &&
         !fs::exists(out / "VerifiedWeights") &&
         !fs::exists(out / "notes.jsonl") &&
         get(root / "notes.jsonl") == "private" &&
         r.load_project_file(out / "Project.mtb"));
    need(insert(h, 91, "VerifiedWeights/creative-v2.bin") &&
         save::export_project(h, base / "unsafe") == Result::Invalid &&
         !fs::exists(base / "unsafe.partial"));
    break;
  case 37:
    put(out / "existing", "keep");
    need(save::export_project(h, out) == Result::Exists &&
         get(out / "existing") == "keep");
    break;
  case 38:
    put(root / "large", std::string((8 << 20) + 37, 'm'));
    need(insert(h, 3, "large") && h.save_project_file(file) &&
         sm::project_file_detail::identical_files(root / "large",
                                                  out / "large") &&
         r.load_project_file(file));
    break;
  case 39:
    for (int i = 0; i < 100; ++i) {
      auto label = "edit" + std::to_string(i);
      need(h.rename_project_asset(1, label) && h.save_project_file(src) &&
           r.load_project_file(src) && name() == label);
    }
    break;
  case 40:
    need(r.load_project_file(src) && r.rename_project_asset(1, "ready") &&
         r.save_project_file(src) &&
         save::export_project(r, out) == Result::Ok);
    fs::rename(root, base / "offline");
    need(h.load_project_file(out / "Project.mtb") &&
         h.project().assets().find(1)->logical_name == "ready" &&
         h.save_project_file(out / "next.mtb") &&
         r.load_project_file(out / "next.mtb") && name() == "ready");
    break;
  default:
    need(false);
  }
}
int main(int argc, char **argv) {
  int failures = 0;
  for (int v = 1; v <= 40; ++v) {
    if (argc == 2 && std::stoi(argv[1]) != v)
      continue;
    auto folder =
        fs::temp_directory_path() /
        ("mtb-sre-" + std::to_string(v) + "-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(folder))
      return 2;
    try {
      run(v, folder);
      std::cout << "V" << v << " PASS" << std::endl;
    } catch (const std::exception &e) {
      std::cerr << "V" << v << " FAIL " << e.what() << std::endl;
      ++failures;
    }
    fs::remove_all(folder);
  }
  return failures;
}
