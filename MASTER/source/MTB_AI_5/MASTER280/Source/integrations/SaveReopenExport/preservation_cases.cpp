// © 2026 MTBSTUDIOX
#include "preservation.hpp"
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
using namespace mtb::save;
namespace p = mtb::save::preserve;
namespace fs = std::filesystem;
#define EXPECT(x)                                                              \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error("Failed at " + std::to_string(__LINE__) + " " + \
                               #x);                                            \
  } while (false)
void put(fs::path f, const std::string &bytes) {
  fs::create_directories(f.parent_path());
  std::ofstream out(f, std::ios::binary);
  out << bytes;
  out.close();
  EXPECT(out);
}
std::string get(fs::path f) {
  std::ifstream in(f, std::ios::binary);
  EXPECT(in);
  return {std::istreambuf_iterator<char>(in), {}};
}
template <class F> void rejects(F fn) {
  bool caught = false;
  try {
    fn();
  } catch (const p::Error &) {
    caught = true;
  }
  EXPECT(caught);
}
struct Case {
  p::Kind type;
  const char *label;
  std::vector<double> valid, bad;
};
using enum p::Kind;
const Case cases[] = {
    {Scene, "dimension", {29}, {41}},
    {Transform,
     "local space",
     {-0., 1, 2, 0, 0, 0, 1, 1, 1, 1},
     {0, 1, 2, 0, 0, 0, 0, 1, 1, 1}},
    {World, "floating origin", {1e13, -2e13, 3, 0.01}, {1, 2, 3, 0}},
    {Layer, "parallax", {63, .5}, {64, .1}},
    {Stage, "stage extents", {-1, -2, -3, 1, 2, 3}, {1, 2, 3, 0, 0, 0}},
    {Terrain, "heightfield", {4096, 4096, .025}, {-1, 2, 1}},
    {Deformation, "sculpt brush", {1, 2, 3, .4, -.6}, {1, 2, 3, 0, 1}},
    {Weather, "gust", {10, -2, .012, .9}, {0, 0, 0, 2}},
    {Water, "waves", {4, .3, 12}, {0, 1, -1}},
    {Vegetation, "scatter", {30, .7, 1.2}, {30, 2, 1}},
    {Anatomy, "joint lengths", {1.79, .42, .22}, {.2, -.3}},
    {Skeleton,
     "bone space",
     {1, 2, 3, 0, 0, 1, 0, 1, 1, 1},
     {0, 1, 2, 0, 0, 0, 2, 1, 1, 1}},
    {Rig, "influences", {.3, .3, .4}, {.9, .9}},
    {Face, "expression", {-.2, .5, .3}, {17}},
    {Morph, "delta", {-1, .001, 2}, {-17}},
    {Hair, "fibres", {60000, .00004, .66}, {2.5, .1, .1}},
    {Skin, "skinning", {.125, .5, .375}, {-.5, 1.5}},
    {Cloth, "fabric", {.003, .1, .9}, {0, 1, 1}},
    {Accessory, "socket", {0, 1, -2, 0, 1, 0, 0, 1, -1, 1}, {1, 2}},
    {Groom, "guides", {0, 0, 0, 1, 2, 3}, {1, 2, 3, 4}},
    {Geometry, "positions", {0, 0, 0, 1, 0, 0, 0, 1, 0}, {1, 2}},
    {Topology, "triangles", {3, 0, 1, 2}, {3, 0, 1, 3}},
    {UV, "UV islands", {-.1, 1.1, 3.7, .4}, {1, 0, 1}},
    {Material, "PBR", {1, .5, .2, 1, .8, .05}, {1, 1, 1, 1, -1, 1}},
    {LOD, "screen coverage", {1, .45, .2, .05}, {1, .4, .6}},
    {Animation, "key range", {5, 307}, {4, 3}},
    {Motion, "root samples", {0, 0, 0, 1, -.25, 0}, {1, 2, 3, 4, 5}},
    {IK, "effector", {.25, .7, -.5, .8}, {0, 0, 0, -1}},
    {Movement, "velocity", {-2, 0, 3, 1.2, 0, .1}, {1, 2, 3}},
    {Blend, "motion blend", {.7, .2, .1}, {100}},
    {Light, "radiance", {20, .4, .2, 3200}, {1, 2, 3, -1}},
    {Camera, "lens", {67, .01, 10000}, {67, 1, .1}},
    {Render, "path tracing", {3, 7680, 4320}, {4, 1, 2}},
    {Colour, "HDR10", {1, 1000}, {1, 0}},
    {Effects, "particles", {100000, .82}, {-10, 1}},
    {Physics, "MTBX", {3, 120}, {3, 60}},
    {Body,
     "body velocities",
     {1, -2, -3, 4, .01, .02, .3},
     {-1, 0, 0, 0, 0, 0, 0}},
    {Constraint, "XPBD", {.5, 1e-13, .7}, {1, -1, .4}},
    {Contact, "warm start", {0, 1, 0, .11}, {1, 0, 0, -.2}},
    {Replay, "rollback", {256}, {2.5}},
    {Logic, "state machine", {12}, {-1}},
    {Input, "slot", {8, -.875}, {9, 0}},
    {Behaviour, "decision node", {8}, {.6}},
    {Checkpoint, "progress", {4294967295.}, {4294967296.}},
    {Players, "survival horror", {1, 1, 2}, {1, 2, 3}},
    {Audio, "PCM", {48000, 2, 1.25}, {0, 2, 1}},
    {Music, "tempo and meter", {127.5, 7, 8}, {120, 0, 8}},
    {Dialogue, "subtitle", {1200, 1900}, {50, 50}},
    {Spatial, "position and falloff", {1, 2, 3, .5, 50}, {1, 2, 3, 2, 1}},
    {Bus, "level and pan", {1.2, -.45}, {1, -2}},
    {Video, "frame rate", {3840, 2160, 30000, 1001}, {1920, 1080, 24, 0}},
    {Movie, "timebase", {1, 90000}, {1, 0}},
    {Timeline, "cut", {1, 1000000}, {30, 10}},
    {Sync, "sample offset", {-1024, 48000}, {.5, 10}},
    {Transition, "crossfade", {24, 36}, {-1, 2}},
    {Generation, "Hybrid", {2, 1}, {3, 1}},
    {AI, "local inference", {1, 1}, {1, 2}},
    {Knowledge, "learning digest", {}, {1}},
    {Recipe, "procedural inputs", {.6, -.7, 48}, {}},
    {Origin, "provenance digest", {}, {1}},
    {Studio, "simulation", {4}, {5}},
    {Generator, "movie output", {6, 2}, {8, 2}},
    {ReCreate, "full reconstruction", {1}, {-1}},
    {ReEdit, "selected edits", {1}, {2}},
    {Clone, "clone settings", {0}, {.5}}};
static_assert(std::size(cases) == 65);
void run(int n, const fs::path &tmp) {
  auto dir = tmp / "source", file = dir / "scene.mtb", out = tmp / "portable";
  auto ptr = std::make_unique<Engine>();
  auto &e = *ptr;
  sm::ProjectSetup setup;
  setup.project_name = "Preserve edits";
  EXPECT(e.create_project(setup));
  fs::create_directories(dir);
  e.set_project_asset_root(dir);
  auto &session = e.project();
  mtb::stage::StageConfig stage;
  stage.camera_x = 1.25;
  stage.layers[63].depth = .5;
  stage.layers[63].visible = false;
  EXPECT(session.restore_stage_config(stage));
  std::vector<mtb::characters::Bone> bones{
      {"root", -1, {1, 2, 3}, {0, 0, 0, 1}, {1, 1, 1}},
      {"spine", 0, {0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}};
  EXPECT(session.restore_character_skeleton(9001, bones));
  EXPECT(session.dialogue().add({7, 1000, 2500, "Gate open.", "en", 0}));
  put(dir / "Resources/mesh.obj", "v 1 2 3\n");
  auto a = p::attach(e, "Resources/mesh.obj");
  EXPECT(e.save_project_file(file));
  auto baseline = get(file);
  EXPECT(baseline.starts_with("MTBHYBRID 9"));
  p::Document d;
  auto &root = d.nodes[1];
  root.kind = Scene;
  root.values = {30};
  root.name = "Level 1";
  root.assets = {a};
  for (int i = 11; i <= std::min(n, 75); i++) {
    auto &c = cases[i - 11];
    EXPECT(unsigned(c.type) == unsigned(i));
    auto &node = d.nodes[i];
    node.kind = c.type;
    node.name = c.label;
    node.values = c.valid;
    node.tick = (1ull << 57) + i;
    node.seed = UINT64_MAX - i;
    node.parent = i == 11 ? 1 : i - 1;
    node.assets = {a};
    node.links = {1};
    if (i == 68 || i == 70)
      node.name = std::string(64, 'b');
    else
      node.opaque = std::string("unknown\0field", 13);
    if (i == n) {
      node.values = c.bad;
      rejects([&] { p::seal(e, d); });
      EXPECT(session.assets().records().size() == 1);
      node.values = c.valid;
      if (i == 46)
        for (int v = 1; v <= 3; v++) {
          node.values[0] = v;
          EXPECT(p::codec::decode(p::codec::encode(d, {}), {}) == d);
        }
      if (i == 55) {
        node.values = {2, 5, 5};
        rejects([&] { p::seal(e, d); });
        node.values = c.valid;
      }
      if (i == 72)
        for (int s = 0; s < 5; s++)
          for (int g = 0; g < 8; g++)
            for (int m = 0; m < 3; m++) {
              d.nodes[71].values = {double(s)};
              node.values = {double(g), double(m)};
              EXPECT(p::codec::decode(p::codec::encode(d, {}), {}) == d);
            }
    }
  }
  auto packed = [&] { return p::codec::encode(d, {}); };
  switch (n) {
  case 1:
    EXPECT(!p::open(file, false).sealed);
    rejects([&] { p::open(file); });
    break;
  case 2:
    EXPECT(p::attach(e, "Resources/mesh.obj") == a);
    EXPECT(session.assets().records().size() == 1);
    break;
  case 3:
    put(dir / "Resources/MESH.obj", "alias");
    rejects([&] { p::attach(e, "Resources/MESH.obj"); });
    put(dir / "Resources/mesh.obj", "v 1 2 3\n");
    break;
  case 4:
    for (auto s : {"VerifiedWeights/w.glb", "learning/data.json", "local.jsonl",
                   "model.gguf", "model.safetensors", "creative-v2.bin",
                   "AI/index.png"}) {
      put(dir / s, "local");
      rejects([&] { p::attach(e, s); });
    }
    break;
  case 5:
    rejects([&] { p::attach(e, "../outside.obj"); });
    rejects([&] { p::attach(e, "missing.obj"); });
    break;
  case 6: {
    auto bytes = packed();
    for (size_t i = 0; i < bytes.size(); ++i)
      rejects([&] { p::codec::decode(bytes.substr(0, i), {}); });
    rejects([&] { p::codec::decode(bytes + "x", {}); });
    break;
  }
  case 7:
    root.parent = 1;
    rejects([&] { packed(); });
    root.parent = 0;
    root.links = {999};
    rejects([&] { packed(); });
    root.links.clear();
    break;
  case 8:
    root.assets = {999};
    rejects([&] { p::seal(e, d); });
    root.assets = {a, a};
    rejects([&] { p::seal(e, d); });
    root.assets = {a};
    break;
  case 9:
    root.values = {std::numeric_limits<double>::infinity()};
    rejects([&] { packed(); });
    root.values = {std::numeric_limits<double>::quiet_NaN()};
    rejects([&] { packed(); });
    root.values = {29};
    break;
  case 10: {
    auto bytes = packed();
    bytes[5] = 2;
    rejects([&] { p::codec::decode(bytes, {}); });
    bytes = packed();
    bytes[16] = char(255);
    rejects([&] { p::codec::decode(bytes, {}); });
    break;
  }
  case 76:
    for (int i = 80; i <= 50079; i++) {
      auto &x = d.nodes[i];
      x.name = "instance";
      x.values = {25};
      x.parent = i == 50079 ? 1 : i + 1;
      x.seed = i;
    }
    break;
  case 77: {
    auto &x = d.nodes[31];
    x.values.resize(600000);
    for (size_t i = 0; i < x.values.size(); i++)
      x.values[i] = double(i) * .01;
    break;
  }
  case 78: {
    auto bytes = packed();
    std::mt19937 rng(80);
    for (int i = 0; i < 500; i++) {
      auto altered = bytes;
      altered[rng() % bytes.size()] ^= char(1u << (rng() % 8));
      try {
        auto other = p::codec::decode(altered, {});
        EXPECT(p::codec::encode(other, {}) == altered);
      } catch (const p::Error &) {
      }
    }
    break;
  }
  }
  p::seal(e, d);
  auto original = session.assets().find(p::indexId)->relative_source;
  p::seal(e, d);
  EXPECT(session.assets().records().size() == 2);
  EXPECT(session.assets().find(p::indexId)->relative_source == original);
  EXPECT(get(file) == baseline);
  Control ctrl;
  EXPECT(manual(e, file, ctrl) == Result::Ok);
  auto loaded = p::open(file);
  EXPECT(loaded.edits == d && p::codec::encode(loaded.edits, {}) == packed());
  auto &saved = loaded.engine->project();
  EXPECT(saved.character_skeleton(9001) &&
         saved.character_skeleton(9001)->bones()[1].name == "spine");
  EXPECT(saved.dialogue().size() == 1 &&
         saved.dialogue().cues()[0].text == "Gate open.");
  EXPECT(saved.stage_config().camera_x == 1.25 &&
         !saved.stage_config().layers[63].visible);
  if (n == 79) {
    auto path = dir / original;
    auto good = get(path);
    auto bad = good;
    bad.back() ^= 1;
    put(path, bad);
    rejects([&] { loaded = p::open(file); });
    EXPECT(loaded.edits == d);
    put(path, good);
    auto mesh = dir / "Resources/mesh.obj";
    put(mesh, "v 3 2 1\n");
    rejects([&] { p::seal(e, d); });
    rejects([&] { p::open(file); });
    put(mesh, "v 1 2 3\n");
  }
  History h(tmp / "history");
  if (n == 80) {
    Stats stats;
    Control c;
    EXPECT(h.checkpoint(e, "first", c, stats) == Result::Ok);
    Autosave saver;
    EXPECT(saver.submit(e, file) == Result::Ok);
    EXPECT(saver.finish(true) == Result::Ok);
    EXPECT(p::open(dir / "scene.mtb.autosave.mtbx").edits == d);
  }
  auto edited = d;
  if (n >= 11 && n <= 75) {
    auto &record = edited.nodes.at(n);
    record.tick += 120;
    record.seed ^= 37;
    if (n == 68 || n == 70)
      record.name = std::string(64, 'a');
    else
      record.opaque += "revision";
  }
  edited.nodes.at(1).name = "Edited — 展示";
  p::seal(*loaded.engine, edited);
  EXPECT(p::open(file).edits == d);
  p::publish(*loaded.engine, edited, out);
  EXPECT(!fs::exists(out / original));
  EXPECT(get(out / "Project.mtb").starts_with("MTBHYBRID 9"));
  if (n == 80) {
    rejects([&] { p::publish(*loaded.engine, edited, out); });
    Stats stats;
    Control c;
    EXPECT(h.checkpoint(*loaded.engine, "second", c, stats) == Result::Ok &&
           stats.reused);
  }
  fs::rename(dir, tmp / "detached");
  auto portable = p::open(out / "Project.mtb");
  EXPECT(portable.edits == edited);
  EXPECT(p::codec::encode(portable.edits, {}) == p::codec::encode(edited, {}));
  EXPECT(get(out / "Resources/mesh.obj") == "v 1 2 3\n");
  EXPECT(!fs::exists(out / "VerifiedWeights"));
  if (n == 80) {
    for (auto name : {"first", "second"}) {
      Control ctl;
      EXPECT(h.restore(name, tmp / name, ctl) == Result::Ok);
      EXPECT(p::open(tmp / name / "Project.mtb").edits ==
             (std::string(name) == "first" ? d : edited));
    }
  }
  std::cout << "PASS V" << n << " "
            << (n >= 11 && n <= 75 ? cases[n - 11].label : "integrity")
            << " nodes " << d.nodes.size() << " bytes " << packed().size()
            << "\n";
}
int main(int argc, char **argv) try {
  if (argc != 2)
    return 2;
  int n = std::stoi(argv[1]);
  if (n < 0 || n > 80)
    return 2;
  for (int i = n ? n : 1; i <= (n ? n : 80); i++) {
    auto tmp =
        fs::temp_directory_path() / ("mtb-data-" + std::to_string(i) + "-" +
                                     std::to_string(std::random_device{}()));
    EXPECT(fs::create_directory(tmp));
    run(i, tmp);
    fs::remove_all(tmp);
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
