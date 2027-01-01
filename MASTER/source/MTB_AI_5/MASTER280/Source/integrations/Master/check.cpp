// © 2026 MTBSTUDIOX
#include "master.hpp"
#include "mtbx45.hpp"
#include <iostream>
using namespace mtb::master;
namespace sm = mtb::sim_make;
namespace p = mtb::physics45;
namespace save = mtb::save;
#define CHECK(x) ac::require(bool(x), #x)
template <class F> void refuses(F fn) {
  try {
    fn();
  } catch (const ac::Error &) {
    return;
  }
  throw ac::Error("unexpected success");
}
std::string bytes(fs::path f) {
  std::ifstream in(f, std::ios::binary);
  CHECK(in);
  return {std::istreambuf_iterator<char>(in), {}};
}
struct Temp {
  fs::path root;
  Temp(int v) {
    root = fs::temp_directory_path() /
           ("mtb" + std::to_string(v) + "-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(root));
  }
  ~Temp() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};
Job job(unsigned i, Mode mode) {
  const char *briefs[] = {"",
                          "",
                          "low soft calm rock",
                          "low soft calm rooms",
                          "low soft calm rock stone",
                          "low soft calm loop",
                          "low soft calm sequence",
                          "low soft calm instrumental"};
  Job j;
  j.producer = Consumer(i);
  j.mode = mode;
  j.studio = Studio(i % 5);
  j.prompt = briefs[i];
  return j;
}
void inspect(const Receipt &r, const fs::path &root) {
  CHECK(!r.files.empty());
  auto dir = root / r.files.front().parent_path();
  auto file = [&](const char *path) { return bytes(dir / path); };
  for (auto &f : r.files)
    CHECK(fs::file_size(root / f) > 0);
  switch (r.producer) {
  case Consumer::Character:
    CHECK(file("character-surface.obj").find("f ") != std::string::npos &&
          file("skin-weights.csv").starts_with("vertex,") &&
          file("rest-skeleton.csv").starts_with("joint,"));
    break;
  case Consumer::Shape:
    CHECK(file("shape-lod2.obj").find("f ") != std::string::npos);
    break;
  case Consumer::Text3D:
    CHECK(file("original-mesh-lod1.obj").find("v ") != std::string::npos);
    break;
  case Consumer::Stage:
    CHECK(file("six-room-stage.ppm").starts_with("P6") &&
          file("navigation.obj").find("f ") != std::string::npos);
    break;
  case Consumer::Asset:
    CHECK(file("asset.mtl").find("asset-base.ppm") != std::string::npos &&
          file("asset-normal.ppm").starts_with("P6"));
    break;
  case Consumer::Video:
    CHECK(file("cinematic.avi").substr(8, 4) == "AVI " &&
          file("cinematic-depth.pgm").starts_with("P5"));
    break;
  case Consumer::Movie:
    CHECK(file("movie.avi").substr(8, 4) == "AVI " &&
          file("shot-timeline.csv").starts_with("shot,"));
    break;
  case Consumer::Music:
    CHECK(file("original-music.wav").substr(8, 4) == "WAVE" &&
          file("composition.csv").starts_with("bpm,"));
    break;
  }
}
int main(int argc, char **argv) try {
  CHECK(argc == 2);
  int v = std::stoi(argv[1]);
  CHECK(v >= 3 && v <= 40);
  Temp temp(v);
  auto root = temp.root / "source";
  CHECK(fs::create_directory(root));
  auto engine = std::make_unique<Engine>();
  sm::ProjectSetup setup{"MTB Master"};
  setup.engine = sm::EngineId(v % 6);
  CHECK(engine->create_project(setup));
  // Exercise transient views across every native, AI and hybrid project case.
  CHECK(engine->live_view(0).begin({1e9,-1e9,0}));
  CHECK(engine->live_view(0).begin({1e9+.125,-1e9,0}));
  CHECK(engine->live_view(0).frame().local({1e9+.25,-1e9,0}).x==.125);
  CHECK(engine->live_view(1).frame().current().x==0);
  engine->set_project_asset_root(root);
  auto &session = engine->project();
  auto &db = session.assets();
  if (v != 27 && v != 28) {
    CHECK(session.configure_ai(sm::AiProvider::Local, true, false));
    CHECK(session.ai().set_research_enabled(true) &&
          session.ai().record_source({"fixture", "1", "preserve me"}));
  }
  c::Runtime bank;
  auto a = bank.export_checkpoint(),
       b = bank.specialist_runtime().export_checkpoint();
  auto run = [&](std::vector<Job> list, const fs::path &filename = "A.mtb") {
    return publish(*engine, bank, filename, list);
  };
  auto stage = job(3, Mode::Native);
  if (v <= 26) {
    unsigned index = (v - 3) % 8;
    auto mode = Mode((v - 3) / 8);
    auto receipts = run({job(index, mode)});
    auto &r = receipts.at(0);
    std::cout << names[index] << " " << modes[unsigned(mode)]
              << " learned=" << r.learned << " files=" << r.files.size()
              << std::endl;
    CHECK(r.producer == Consumer(index) && r.requested == mode && !r.fallback &&
          (r.learned != 0) == (mode != Mode::Native));
    CHECK(db.records().size() == r.files.size());
    inspect(r, root);
    CHECK(save::export_project(*engine, temp.root / "out") == save::Result::Ok);
    fs::rename(root, temp.root / "gone");
    auto copy = std::make_unique<Engine>();
    CHECK(copy->load_project_file(temp.root / "out" / "Project.mtb"));
    CHECK(copy->project().setup().engine == setup.engine &&
          copy->project().ai().sources().size() == 1);
    for (auto &f : r.files)
      CHECK(sm::project_file_detail::identical_files(temp.root / "gone" / f,
                                                     temp.root / "out" / f));
  } else
    switch (v) {
    case 27:
      for (unsigned i = 0; i < 8; ++i)
        refuses([&] { run({job(i, Mode::AI)}); });
      CHECK(db.records().empty() && !fs::exists(root / "Generated"));
      break;
    case 28: {
      auto r = run({job(3, Mode::Hybrid)});
      CHECK(r.front().fallback && !r.front().learned &&
            !session.ai().enabled());
      break;
    }
    case 29: {
      auto r = run({stage});
      auto first = bytes(root / "A.mtb");
      run({stage}, "B.mtb");
      CHECK(first == bytes(root / "B.mtb") &&
            db.records().size() == r.front().files.size());
      break;
    }
    case 30: {
      auto r = run({stage});
      auto f = root / r.front().files.front();
      auto first = bytes(f);
      auto doc = bytes(root / "A.mtb");
      stage.prompt = "high dramatic energetic rooms";
      refuses([&] { run({stage}, "B.mtb"); });
      CHECK(bytes(f) == first && bytes(root / "A.mtb") == doc &&
            !fs::exists(root / "B.mtb"));
      break;
    }
    case 31: {
      auto fail = job(2, Mode::AI);
      fail.prompt = "bad prompt";
      refuses([&] { run({stage, fail}); });
      CHECK(fs::is_empty(root) && db.records().empty());
      break;
    }
    case 32: {
      std::stop_source stop;
      stop.request_stop();
      refuses([&] {
        publish(*engine, bank, "A.mtb", std::span(&stage, 1), stop.get_token());
      });
      CHECK(fs::is_empty(root));
      break;
    }
    case 33: {
      refuses([&] { run({stage}, "../away.mtb"); });
      refuses([&] { run({stage, stage}); });
      stage.producer = Consumer(14);
      refuses([&] { run({stage}); });
      CHECK(fs::is_empty(root));
      break;
    }
    case 34: {
      sm::project_file_detail::ProjectWriteGuard guard(root / "A.mtb");
      CHECK(guard.acquired());
      refuses([&] { run({stage}); });
      CHECK(db.records().empty());
      for (auto &f : fs::recursive_directory_iterator(root))
        CHECK(!f.is_regular_file() || f.path().filename().string().find(
                                          ".saving") != std::string::npos);
      break;
    }
    case 35: {
      auto r = run({stage});
      auto f = root / r.front().files.front();
      std::ofstream(f, std::ios::app) << "X";
      CHECK(!engine->save_project_file(temp.root / "copy" / "Copy.mtb") &&
            !fs::exists(temp.root / "copy" / "Copy.mtb"));
      CHECK(!engine->load_project_file(root / "A.mtb") &&
            db.records().size() == r.front().files.size());
      break;
    }
    case 36: {
      auto j = job(4, Mode::Hybrid);
      j.prompt = "wood";
      j.geometry = ac::inputs::Obj{"v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"};
      auto r = run({j});
      CHECK(r.front().files.size() == 8);
      inspect(r.front(), root);
      CHECK(engine->load_project_file(root / "A.mtb"));
      CHECK(engine->live_view(0).frame().current().x==0);
      break;
    }
    case 37: {
      auto j = job(1, Mode::Hybrid);
      j.side = 64;
      j.mask.resize(4096);
      for (int y = 0; y < 64; ++y) {
        double t = 1. - 2 * (y + .5) / 64.;
        double radius = c::shape_v3::product(c::shape_v3::basis(t),
                                             {.54, .035, -.025, .01}) +
                        ((y / 4) % 2 ? .016 : -.016);
        for (int x = 0; x < 64; ++x)
          j.mask[64 * y + x] = std::uint8_t(
              255 * std::clamp(32 * radius + .5 - std::abs(x - 31.5), 0., 1.));
      }
      auto r = run({j});
      inspect(r.front(), root);
      CHECK(r.front().learned == 1);
      break;
    }
    case 38: {
      run({stage});
      save::Autosave worker;
      CHECK(worker.submit(*engine, root / "A.mtb") == save::Result::Ok);
      CHECK(worker.finish(true) == save::Result::Ok);
      CHECK(worker.submit(*engine, root / "A.mtb") == save::Result::Ok);
      CHECK(worker.finish(true) == save::Result::Unchanged);
      fs::path restored;
      CHECK(save::reopen(*engine, root / "A.mtb", restored, true) ==
                save::Result::Ok &&
            restored.filename() == "A.mtb.autosave.mtbx");
      break;
    }
    case 39: {
      run({stage});
      auto doc = bytes(root / "A.mtb");
      CHECK(doc.starts_with("MTBHYBRID 9"));
      for (unsigned i = 0; i < 3; ++i) {
        p::Runtime sim;
        p::Config cfg;
        cfg.assistance = p::Assistance::Hybrid;
        cfg.solver.backend = p::Mode(i);
        CHECK(sim.open_v9(doc, cfg, {}));
        CHECK(sim.advance(1, 16666667) && sim.stats().ticks == 2 &&
              sim.project_v9() == doc);
      }
      break;
    }
    case 40: {
      std::vector<Job> all;
      for (unsigned m = 0; m < 3; ++m)
        for (unsigned i = 0; i < 8; ++i)
          all.push_back(job(i, Mode(m)));
      auto runs = run(all);
      CHECK(runs.size() == 24);
      size_t files = 0;
      for (auto &r : runs) {
        inspect(r, root);
        files += r.files.size();
      }
      CHECK(files == db.records().size());
      std::ofstream(root / "learning.jsonl") << "unrelated";
      CHECK(save::export_project(*engine, temp.root / "bundle") ==
            save::Result::Ok);
      CHECK(!fs::exists(temp.root / "bundle" / "learning.jsonl"));
      fs::rename(root, temp.root / "offline");
      auto doc = temp.root / "bundle" / "Project.mtb";
      CHECK(engine->load_project_file(doc) &&
            engine->project().assets().records().size() == files);
      for (auto &r : runs)
        for (auto &f : r.files)
          CHECK(sm::project_file_detail::identical_files(
              temp.root / "offline" / f, doc.parent_path() / f));
      auto id = engine->project().assets().records().front().id;
      CHECK(engine->rename_project_asset(id, "Edited") &&
            engine->save_project_file(doc) && engine->load_project_file(doc));
      CHECK(engine->project().assets().find(id)->logical_name == "Edited" &&
            engine->project().ai().sources().size() == 1);
      std::cout << "24 outputs " << files << " files verified\n";
      break;
    }
    }
  CHECK(bank.export_checkpoint() == a &&
        bank.specialist_runtime().export_checkpoint() == b);
  std::cout << "PASS V" << v << std::endl;
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << std::endl;
  return 1;
}
