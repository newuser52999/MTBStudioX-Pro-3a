// © 2026 MTBSTUDIOX
#include "preservation_examples.hpp"
#include "reopen.hpp"
#include "solver.hpp"
#include <fstream>
#include <iostream>
#include <random>
#include <thread>
namespace r = mtb::resume;
namespace p = mtb::save::preserve;
namespace fs = std::filesystem;
namespace phys = mtb::physics45;
using namespace mtb::save;
using K = p::Kind;
using Id = p::Id;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string("line ") +                          \
                               std::to_string(__LINE__) + " " #x);             \
  } while (false)
namespace {
void write(const fs::path &f, const std::string &s) {
  fs::create_directories(f.parent_path());
  std::ofstream out(f, std::ios::binary);
  out << s;
  out.close();
  CHECK(out);
}
std::string read(const fs::path &f) {
  std::ifstream in(f, std::ios::binary);
  CHECK(in);
  return {std::istreambuf_iterator<char>(in), {}};
}
template <class F> void refused(F f) {
  bool bad = false;
  try {
    f();
  } catch (const p::Error &) {
    bad = true;
  }
  CHECK(bad);
}
const char *names[] = {"owner thread install",
                       "prior project retained",
                       "catalogue ID reuse",
                       "bounded source selection",
                       "editor sidecar",
                       "unindexed V9",
                       "strict index required",
                       "future format refusal",
                       "legacy read V9 rewrite",
                       "trailing data",
                       "dependency snapshot",
                       "byte budget",
                       "changed while staged",
                       "sliced asset reads",
                       "malformed catalogue",
                       "missing moved asset",
                       "corrupted asset relink",
                       "wrong hash refused",
                       "cancel repair",
                       "private search exclusions",
                       "dimension and hierarchy",
                       "world origin and layers",
                       "terrain and sculpt",
                       "weather and water",
                       "vegetation seeds",
                       "anatomy and rig",
                       "face and morph channels",
                       "hair and groom",
                       "skin and clothing",
                       "accessory anchor",
                       "skeleton and pose",
                       "stored animation and attacks",
                       "root motion and IK",
                       "MTBX V1 continuation",
                       "MTBX Pro and Evolution continuation",
                       "light and effects",
                       "camera and clip planes",
                       "render mode and resolution",
                       "HDR colour state",
                       "camera stage view",
                       "audio format and buses",
                       "meter and spatial sound",
                       "dialogue and subtitles",
                       "video frame rate and movie",
                       "edit clock and transition",
                       "logic states",
                       "input slots and movement",
                       "behaviour links",
                       "checkpoint state",
                       "human player limits",
                       "local AI policy",
                       "offline model state",
                       "hybrid settings",
                       "knowledge reference reuse",
                       "generator seeds and provenance",
                       "five studios",
                       "eight generator bindings",
                       "reconstruction receipt",
                       "selective edit receipt",
                       "clone flag isolation",
                       "manual fallback",
                       "autosave preference",
                       "interrupted save",
                       "history restoration",
                       "background cancellation",
                       "six profile activation",
                       "stale worker result",
                       "host binding rollback",
                       "large ownership chain",
                       "offline end to end",
                       "asset replaced with matching time and size",
                       "preferences created while staged",
                       "receipt created during host binding",
                       "stale resource stream after replacement"};
constexpr int count = int(std::size(names));
r::Session openSession(const fs::path &file, r::Options o = {}) {
  auto a = r::stage(file, o);
  r::Session live;
  if (!r::install(live, a)) {
    for (auto &i : a.issues)
      std::cerr << i.problem << "\n";
    throw std::runtime_error("reopen failed");
  }
  CHECK(a.progress->control.published &&
        a.progress->control.phase == Phase::Complete);
  CHECK(!r::install(live, a));
  return live;
}
struct Test {
  fs::path root, dir, file, mesh, search, dest;
  std::unique_ptr<Engine> e = std::make_unique<Engine>();
  p::Document doc;
  Id id;
  r::Cursor view;
  std::map<Id, std::unique_ptr<phys::Runtime>> physics;
  std::string geometry = "v 0 1 2\nv 1 2 3\n";
  Test(int n, fs::path tmp)
      : root(tmp), dir(tmp / "source"), file(dir / "Level.mtb"),
        mesh(dir / "Assets/mesh.obj"), search(tmp / "known"),
        dest(tmp / "restored") {
    sm::ProjectSetup setup;
    setup.project_name = "Scene — persistent";
    CHECK(e->create_project(setup));
    e->set_project_asset_root(dir);
    auto &s = e->project();
    write(mesh, geometry);
    id = p::attach(*e, "Assets/mesh.obj");
    fs::create_directories(search);
    auto &ai = s.ai();
    CHECK(s.configure_ai(sm::AiProvider::Local, true, false));
    CHECK(ai.set_research_enabled(true) &&
          ai.record_source({"local://verified", "1", "Research"}));
    CHECK(s.dialogue().add({12, 1000, 2300, "Gate open.", "en", 0}));
    CHECK(s.add_media_clip(
        {111, 12, 0, sm::MediaClipKind::Subtitle, 100, 0, 2000, "Caption"}));
    mtb::stage::StageConfig stage;
    stage.camera_x = 14.75;
    stage.camera_y = -3;
    stage.zoom = 1.5;
    stage.layers[63].visible = false;
    CHECK(s.restore_stage_config(stage));
    std::vector<mtb::characters::Bone> bones{
        {"root", -1, {0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}},
        {"spine", 0, {0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}};
    CHECK(s.restore_character_skeleton(501, bones));
    mtb::sprites::AnimationController ctrl;
    ctrl.begin_attack();
    mtb::sprites::Playback playback;
    playback.set_speed(1.25);
    playback.seek(37.5, 100);
    CHECK(s.restore_stored_character_animation(501, ctrl.snapshot(),
                                               playback.state()));
    for (auto &c : examples::cases) {
      Id key = unsigned(c.type);
      auto &node = doc.nodes[key];
      node.kind = c.type;
      node.name = c.label;
      node.values = c.valid;
      node.tick = key + 10000;
      node.seed = UINT64_MAX - key;
      node.assets = {id};
      node.parent = key == 11 ? 0 : 11;
      if (key == 68 || key == 70)
        node.name = std::string(64, 'b');
      else
        node.opaque = std::string("extension\0", 10) + std::to_string(key);
    }
    doc.nodes[22].parent = 12;
    doc.nodes[29].parent = 22;
    doc.nodes[51].links = {53};
    doc.nodes[53].links = {51};
    doc.nodes[66].values = {2, 1};
    view = {1450, 262144, 22, id, ac::Studio(n % 5)};
    r::remember(doc, view);
    if (n == 34 || n == 35) {
      for (int k = n == 34 ? 0 : 1; k <= (n == 34 ? 0 : 2); k++) {
        auto solver = std::make_unique<phys::Runtime>();
        phys::Config config;
        config.gravity = {};
        config.solver.backend = phys::Mode(k);
        phys::Body a{}, b{};
        a.sphere = {1, {{0, 0, 0}, {1, 0, 0}, 1}, .5, {}};
        b.sphere = {2, {{1.1, 0, 0}, {0, 0, 0}, 1}, .5, {}};
        CHECK(solver->open(config, {a, b}) && solver->configure_solver({}));
        for (int i = 1; i <= 60; i++)
          CHECK(solver->advance(i, 8333334));
        auto resource = "Assets/world" + std::to_string(k) + ".mtbxstate";
        write(dir / resource, solver->checkpoint());
        auto asset = p::attach(*e, resource);
        auto node = doc.nodes.at(46);
        node.assets = {asset};
        node.values = {double(k + 1), 120};
        doc.nodes[200 + k] = node;
        physics.emplace(asset, std::move(solver));
      }
    }
    if (n == 54)
      doc.nodes[80] = doc.nodes.at(68);
    if (n == 57) {
      for (unsigned i = 0; i < 8; i++) {
        auto path = "item" + std::to_string(i) + ".obj";
        write(dir / path, geometry);
        Delivery batch{
            ac::Studio(i % 5), ac::Consumer(i), ac::Mode(i % 3), {path}};
        CHECK(register_output(s, dir, batch) && register_output(s, dir, batch));
      }
    }
    if (n == 69) {
      for (Id i = 100; i < 20100; i++) {
        auto &x = doc.nodes[i];
        x.kind = K::Scene;
        x.name = "Tree";
        x.values = {30};
        x.parent = i == 20099 ? 11 : i + 1;
      }
    }
    if (n != 6 && n != 7)
      p::seal(*e, doc);
    CHECK(e->save_project_file(file, 0));
  }
  void receipt(bool edited) {
    write(dir / "MTB_CLONE_MANIFEST.txt", edited ? "ReEdit" : "ReCreateFull");
    write(dir / "MTB_RECORE_LINKS", "ReCore 1\n");
    std::string list;
    for (auto &item : fs::recursive_directory_iterator(dir))
      if (item.is_regular_file())
        list += p::resource_digest(item.path()) + "  " +
                mtb::path_generic_utf8(item.path().lexically_relative(dir)) +
                "\n";
    write(dir / "MTB_RECORE_SHA256", list);
  }
  void run(int n) {
    auto base = read(file);
    auto open = [&] { return openSession(file); };
    auto checkDoc = [&](const r::Session &w) {
      CHECK(w->project.edits == doc && w->runtime.cursor == view);
      CHECK(w->project.engine->project().media_playback().position_ms() ==
            1450);
      CHECK(!w->project.engine->project().media_playback().playing());
    };
    auto w = open();
    auto prior = w.get();
    if (n != 6 && n != 7)
      checkDoc(w);
    auto &rt = w->runtime;
    auto &s = w->project.engine->project();
    auto nodes = [&](std::initializer_list<int> ids) {
      for (int key : ids) {
        auto &original = doc.nodes.at(key);
        auto &restored = w->node(key);
        CHECK(rt.kinds.at(original.kind).front() == Id(key) &&
              original == restored);
        CHECK(restored.values == examples::cases[key - 11].valid);
      }
    };
    r::Options o;
    switch (n) {
    case 1: {
      auto a = r::stage(file);
      CHECK(r::install(w, a) && w.get() != prior);
      checkDoc(w);
      break;
    }
    case 2: {
      write(file, "broken");
      auto a = r::stage(file);
      CHECK(!r::install(w, a) && w.get() == prior && !a.issues.empty());
      checkDoc(w);
      break;
    }
    case 3:
      CHECK(p::attach(*w->project.engine, "Assets/mesh.obj") == id &&
            s.assets().records().size() == 2);
      break;
    case 4:
      o.backups = 21;
      CHECK(!r::stage(file, o).next);
      o.backups = 1;
      o.manifestLimit = base.size() - 1;
      CHECK(!r::stage(file, o).next);
      break;
    case 5:
      write(dir / "Level.mtb.editor.json", "{\"format\":1}");
      CHECK(open()->editorSettings == "{\"format\":1}");
      break;
    case 6:
      CHECK(w->version == 9 && !w->project.sealed &&
            w->project.edits.nodes.empty());
      break;
    case 7:
      o.requireIndex = true;
      CHECK(!r::stage(file, o).next);
      break;
    case 8:
      write(file, "MTBHYBRID 10\n" + base.substr(12));
      CHECK(!r::stage(file).next);
      break;
    case 9: {
      write(file, "MTBHYBRID 1\n\"Legacy\" 1 0 0 1 0 1\n0\n0 0 0 0 0\n");
      auto old = open();
      CHECK(old->version == 1);
      CHECK(old->project.engine->save_project_file(dest / "copy.mtb"));
      CHECK(read(dest / "copy.mtb").starts_with("MTBHYBRID 9\n"));
      break;
    }
    case 10:
      write(file, base + "!");
      CHECK(!r::stage(file).next);
      break;
    case 11:
      CHECK(w->snapshot.size() == 3 && w->unchanged() &&
            rt.uses.at(id).size() == 66);
      break;
    case 12:
      o.resourceLimit = 7;
      CHECK(!r::stage(file, o).next);
      o.resourceLimit = 100000;
      o.nodeLimit = 5;
      CHECK(!r::stage(file, o).next);
      break;
    case 13: {
      auto a = r::stage(file);
      write(mesh, "changed");
      CHECK(!r::install(w, a) && w.get() == prior);
      refused([&] { w->range(id, 0, 2); });
      break;
    }
    case 14: {
      auto bytes = w->range(id, 2, 4);
      CHECK(std::string(bytes.begin(), bytes.end()) == geometry.substr(2, 4));
      refused([&] { w->range(id, UINT64_MAX, 1); });
      refused([&] { w->range(id, 0, 4194305); });
      break;
    }
    case 15: {
      auto pos = base.find("Assets/mesh.obj");
      CHECK(pos != base.npos);
      base.replace(pos, 15, "../outside.obj");
      write(file, base);
      CHECK(!r::stage(file).next);
      break;
    }
    case 16:
    case 17:
    case 18:
    case 19:
    case 20: {
      if (n == 17)
        write(mesh, "wrong bytes");
      else
        fs::remove(mesh);
      CHECK(!r::stage(file).next);
      write(search / "mesh.obj", "different");
      if (n != 18)
        write(search / (n == 20 ? "VerifiedWeights" : "new") / "renamed.obj",
              geometry);
      Control c;
      if (n == 19)
        c.observer = [](Control &state) noexcept {
          if (state.phase == Phase::Copying)
            state.cancel();
        };
      if (n >= 18) {
        refused([&] { r::repair(file, search, dest, c); });
        CHECK(!fs::exists(dest) && !fs::exists(root / "restored.relinking"));
        if (n == 19)
          CHECK(c.phase == Phase::Cancelled);
      } else {
        auto report = r::repair(file, search, dest, c);
        CHECK(report.relinked == 1 && report.kept == 1 &&
              read(dest / "Assets/mesh.obj") == geometry);
        checkDoc(openSession(dest / "Project.mtb"));
        CHECK(!r::stage(file).next);
      }
      CHECK(read(file) == base);
      break;
    }
    case 21:
      nodes({11, 12});
      CHECK(rt.order.front() == 11 && rt.world.at(12)[7] == 1);
      break;
    case 22:
      nodes({13, 14, 15});
      CHECK(w->node(13).values[0] == 1e13);
      break;
    case 23:
      nodes({16, 17});
      CHECK(w->node(17).values.back() < 0);
      break;
    case 24:
      nodes({18, 19});
      CHECK(w->node(18).values.back() == .9);
      break;
    case 25:
      nodes({20});
      CHECK(w->node(20).seed == UINT64_MAX - 20);
      break;
    case 26:
      nodes({21, 23});
      CHECK(rt.world.at(22)[7] == 3);
      break;
    case 27:
      nodes({24, 25});
      CHECK(w->node(24).values.front() < 0);
      break;
    case 28:
      nodes({26, 30});
      CHECK(w->node(26).values.front() == 60000);
      break;
    case 29:
      nodes({27, 28, 31, 32, 33, 34, 35});
      CHECK(w->node(27).values.at(2) == .375);
      break;
    case 30:
      nodes({29});
      CHECK(rt.world.at(29)[7] == 2);
      break;
    case 31:
      nodes({22});
      CHECK(s.character_skeleton(501) &&
            s.character_skeleton(501)->bones().at(1).name == "spine");
      break;
    case 32:
      nodes({36, 40});
      CHECK(s.stored_character_animations().at(501).controller.attack_active &&
            s.stored_character_animations().at(501).playback.time_ms == 37.5);
      CHECK(rt.active(doc, K::Animation, 5).size() == 1 &&
            rt.active(doc, K::Animation, 307).empty());
      break;
    case 33:
      nodes({37, 38, 39});
      CHECK(w->node(37).values.size() == 6);
      break;
    case 34:
    case 35: {
      nodes({46, 47, 48, 49, 50});
      CHECK(physics.size() == rt.physics.size());
      for (auto &[asset, reference] : physics) {
        auto &loaded = *rt.physics.at(asset);
        CHECK(loaded.stats().ticks == 60);
        for (int i = 61; i <= 120; ++i)
          CHECK(reference->advance(i, 8333334) && loaded.advance(i, 8333334) &&
                loaded.checkpoint() == reference->checkpoint());
      }
      break;
    }
    case 36:
      nodes({41, 45});
      CHECK(w->node(45).seed == UINT64_MAX - 45);
      break;
    case 37:
      nodes({42});
      CHECK(w->node(42).values[2] > w->node(42).values[1]);
      break;
    case 38:
      nodes({43});
      CHECK(w->node(43).values[1] == 7680);
      break;
    case 39:
      nodes({44});
      CHECK(w->node(44).values.back() == 1000);
      break;
    case 40:
      CHECK(s.stage_config().camera_x == 14.75 &&
            s.stage_config().zoom == 1.5 &&
            !s.stage_config().layers[63].visible);
      break;
    case 41:
      nodes({56, 60});
      CHECK(w->node(56).values.front() == 48000);
      break;
    case 42:
      nodes({57, 59});
      CHECK(w->node(57).values.front() == 127.5);
      break;
    case 43:
      nodes({58});
      CHECK(s.dialogue().cues().at(0).text == "Gate open." &&
            s.media_playback().active_clips().at(0)->text == "Caption" &&
            rt.active(doc, K::Dialogue, 1450).at(0) == 58);
      break;
    case 44:
      nodes({61, 62});
      CHECK(w->node(61).values.back() == 1001);
      break;
    case 45:
      nodes({63, 64, 65});
      CHECK(rt.active(doc, K::Transition, 36).empty() &&
            rt.active(doc, K::Timeline, 1450).size() == 1);
      CHECK(s.media_playback().play());
      s.media_playback().advance(10);
      CHECK(s.media_playback().position_ms() == 1460);
      break;
    case 46:
      nodes({51});
      CHECK(w->node(51).links[0] == 53);
      break;
    case 47:
      nodes({52, 39});
      CHECK(w->node(52).values.at(0) == 8);
      break;
    case 48:
      nodes({53});
      CHECK(w->node(w->node(53).links.front()).links[0] == 53);
      break;
    case 49:
      nodes({54});
      CHECK(rt.kinds.at(K::Checkpoint).size() == 1);
      CHECK(rt.cursor.simulation_tick == 262144 &&
            rt.cursor.selected_node == 22);
      break;
    case 50:
      nodes({55});
      CHECK(w->node(55).values[2] == 2);
      break;
    case 51:
      CHECK(s.ai().provider() == sm::AiProvider::Local && s.ai().enabled() &&
            !s.ai().online_enabled());
      break;
    case 52:
      nodes({67});
      CHECK(s.ai().sources().size() == 1 &&
            s.ai().sources()[0].uri == "local://verified");
      break;
    case 53:
      nodes({66});
      CHECK(w->node(66).values[0] == unsigned(ac::Mode::Hybrid));
      break;
    case 54:
      nodes({68});
      CHECK(rt.knowledge.size() == 1 && rt.kinds.at(K::Knowledge).size() == 2);
      break;
    case 55:
      nodes({69, 70});
      CHECK(w->node(69).seed == UINT64_MAX - 69);
      break;
    case 56:
      for (int i = 0; i < 5; i++) {
        view.studio = ac::Studio(i);
        r::remember(doc, view);
        p::seal(*e, doc);
        CHECK(e->save_project_file(file));
        checkDoc(open());
      }
      break;
    case 57:
      nodes({72});
      for (auto &batch : rt.outputs)
        CHECK(batch.size() == 1);
      break;
    case 58:
    case 59:
      receipt(n == 59);
      o.receipt = p::resource_digest(dir / "MTB_RECORE_SHA256");
      CHECK(openSession(file, o)->revisionDigest == o.receipt);
      if (n == 58)
        o.receipt[0] ^= 1;
      else
        write(dir / "MTB_RECORE_LINKS", "changed");
      CHECK(!r::stage(file, o).next);
      break;
    case 60:
      nodes({73, 74, 75});
      CHECK(read(file) == base && w->node(75).values.front() == 0);
      break;
    case 61:
      write(dir / "Level.mtb.bak2", base);
      write(file, "broken");
      o.sources = r::Options::Sources::ManualFirst;
      CHECK(openSession(file, o)->recovered && read(file) == "broken");
      break;
    case 62: {
      Autosave autosave;
      CHECK(autosave.submit(*e, file) == Result::Ok &&
            autosave.finish(true) == Result::Ok);
      o.sources = r::Options::Sources::AutosaveFirst;
      CHECK(openSession(file, o)->source.filename() ==
            "Level.mtb.autosave.mtbx");
      CHECK(!open()->recovered);
      break;
    }
    case 63:
      fs::rename(file, dir / "Level.mtb.tmp.interrupted.7.mtbx");
      o.sources = r::Options::Sources::ManualFirst;
      CHECK(openSession(file, o)->recovered);
      break;
    case 64: {
      History hist(root / "history");
      Control c;
      Stats stats;
      CHECK(hist.checkpoint(*e, "work", c, stats) == Result::Ok);
      fs::rename(dir, root / "offline");
      auto attempt = r::revision(hist, "work", dest);
      CHECK(r::install(w, attempt));
      checkDoc(w);
      break;
    }
    case 65: {
      r::Worker worker;
      CHECK(worker.start(file, 3) && !worker.start(file, 3) && worker.cancel());
      CHECK(worker.finish(w, 3, true) == Result::Cancelled && w.get() == prior);
      break;
    }
    case 66:
      for (auto profile : sm::engines) {
        auto engine = std::make_unique<Engine>();
        sm::ProjectSetup setup;
        setup.project_name = profile.display_name;
        setup.engine = profile.id;
        setup.local_players = profile.max_local_players;
        CHECK(engine->create_project(setup) && engine->save_project_file(file));
        auto live = open();
        CHECK(live->project.engine->project().setup().engine == profile.id);
      }
      break;
    case 67: {
      r::Worker worker;
      CHECK(worker.start(file, 4));
      CHECK(worker.finish(w, 5, true) == Result::Cancelled && w.get() == prior);
      break;
    }
    case 68: {
      auto a = r::stage(file);
      CHECK(!r::install(w, a,
                        [](auto &next) {
                          next.host = std::make_shared<int>(1);
                          return false;
                        }) &&
            w.get() == prior && !w->host);
      auto b = r::stage(file);
      CHECK(!r::install(w, b, [](auto &) -> bool {
        throw std::runtime_error("host refused");
      }) && w.get() == prior);
      break;
    }
    case 69:
      CHECK(rt.order.size() == 20066 && rt.order.back() == 100);
      break;
    case 71:
    case 74: {
      auto a = r::stage(file);
      CHECK(a.next);
      auto original = fs::last_write_time(mesh);
      fs::rename(mesh, root / "prior.obj");
      auto replacement = geometry;
      replacement[2] = '9';
      write(mesh, replacement);
      fs::last_write_time(mesh, original);
      CHECK(fs::last_write_time(mesh) == original);
      if (n == 71)
        CHECK(!r::install(w, a) && w.get() == prior);
      else
        refused([&] { w->range(id, 2, 4); });
      break;
    }
    case 72: {
      auto a = r::stage(file);
      CHECK(a.next);
      write(dir / "Level.mtb.editor.json", "{\"format\":1}");
      CHECK(!r::install(w, a) && w.get() == prior);
      CHECK(open()->editorSettings == "{\"format\":1}");
      break;
    }
    case 73: {
      auto a = r::stage(file);
      CHECK(a.next);
      bool bound = false;
      CHECK(!r::install(w, a, [&](auto &) {
        bound = true;
        write(dir / "MTB_RECORE_SHA256", "partial");
        return true;
      }));
      CHECK(bound && w.get() == prior && !r::stage(file).next);
      break;
    }
    case 70: {
      view.playhead_ms = 1901;
      view.selected_node = 31;
      r::remember(w->project.edits, view);
      p::publish(*w->project.engine, w->project.edits, dest);
      fs::rename(dir, root / "offline");
      r::Worker worker;
      CHECK(worker.start(dest / "Project.mtb", 8));
      auto owner = std::this_thread::get_id();
      CHECK(worker.finish(w, 8, true, [&](auto &next) {
        next.host = std::make_shared<int>(8);
        return owner == std::this_thread::get_id();
      }) == Result::Ok);
      CHECK(w->host && w->runtime.cursor == view &&
            w->project.engine->project().media_playback().position_ms() ==
                1901);
      CHECK(read(dest / "Project.mtb").starts_with("MTBHYBRID 9\n"));
      CHECK(worker.progress()->bound == 66 && worker.progress()->files == 2);
      break;
    }
    }
  }
};
} // namespace
int main(int argc, char **argv) try {
  if (argc != 2)
    return 2;
  int n = std::stoi(argv[1]);
  if (n < 0 || n > count)
    return 2;
  for (int i = n ? n : 1; i <= (n ? n : count); ++i) {
    auto tmp =
        fs::temp_directory_path() / ("mtb-reopen-" + std::to_string(i) + "-" +
                                     std::to_string(std::random_device{}()));
    CHECK(fs::create_directory(tmp));
    Test(i, tmp).run(i);
    fs::remove_all(tmp);
    std::cout << "PASS V" << i << " " << names[i - 1] << std::endl;
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
