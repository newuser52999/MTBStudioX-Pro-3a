#include "support.hpp"
#include "v9.hpp"
#include <AssetCore/core.hpp>
#include <hybrid_project_persistence.hpp>
#include <sstream>
namespace ac = mtb::asset_core;
namespace sm = mtb::sim_make;
static void test(int n, const fs::path &base) {
  Ledger ledger;
  Host host{ledger};
  // Indexed by the persistent V9 engine IDs, not the ReCore enum order.
  constexpr Profile expected[] = {Profile::Fighting, Profile::Platformer,
                                 Profile::Horror, Profile::Simulation,
                                 Profile::Racing, Profile::FPS};
  static_assert(std::size(expected) == sm::engines.size());
  for (auto &engine : sm::engines) {
    auto root = base / std::to_string(unsigned(engine.id));
    auto src = root / "src";
    fs::create_directories(src);
    sm::HybridProjectSession session;
    sm::ProjectSetup setup;
    setup.project_name = "RC40";
    setup.engine = engine.id;
    if (!engine.supports_physics_provider)
      setup.physics = mtb::stage::PhysicsProvider::None;
    T(session.create(setup));
    T(session.configure_ai(sm::AiProvider::Local, true, false));
    write(src / "a.obj", "v 0 0 0\n");
    write(src / "b.obj", "v 1 2 3\n");
    write(src / "layer.dat", "unchanged");
    auto config = session.stage_config();
    config.layers[0].path = L"layer.dat";
    T(session.restore_stage_config(config));
    for (unsigned i = 1; i <= 2; i++) {
      std::string path = i == 1 ? "a.obj" : "b.obj";
      T(session.add_asset({i, engine.id, sm::AssetKind::Character, path, path,
                           "sha256:" + sha(src / path),
                           sm::AssetState::Imported}));
    }
    T(session.dialogue().add({1, 0, 500, "stored", "en", 0}));
    T(session.ai().set_research_enabled(true));
    T(session.ai().record_source({"local-resource", "1", "preserve"}));
    ac::Host generator;
    generator.pool = std::make_shared<ac::Budget>(64ULL << 20);
    auto prop = ac::generate({}, ac::Mode::Native, generator, session.ai());
    T(ac::accept(session, src, *prop, "Bollard", engine.id) ==
      ac::Result::Added);
    auto doc = src / "scene.mtb";
    std::ostringstream data;
    T(sm::save_project(data, session));
    write(doc, data.str());
    auto before = sha(doc);
    auto job = inventoryV9(doc, root / "full", "full");
    T(unsigned(engine.id) < std::size(expected));
    T(job.route.profile == expected[unsigned(engine.id)]);
    if (n == 33) {
      auto invalid = job;
      invalid.request.scope = Scope::Selective;
      auto id = std::to_string(prop->id);
      invalid.request.selection = {id};
      invalid.edits = {{id, "bad"}};
      reject([&] { commitV9(invalid, host); });
      T(!fs::exists(invalid.request.destination));
      write(doc, "MTBHYBRID 8\n");
      reject([&] { inventoryV9(doc, root / "old", "old"); });
      write(doc, "MTBHYBRID 9\n");
      reject([&] { inventoryV9(doc, root / "bad", "bad"); });
      write(doc, data.str());
      write(src / "a.obj", "changed");
      reject([&] { inventoryV9(doc, root / "drift", "drift"); });
      write(src / "a.obj", "v 0 0 0\n");
      fs::remove(src / "layer.dat");
      reject([&] { inventoryV9(doc, root / "missing", "missing"); });
      continue;
    }
    History history;
    if (n == 31 || n == 40) {
      auto full = commitV9(job, host);
      T(verify(full));
      history.accept(full);
      T(sha(full.root / "scene.mtb") == before);
      T(sha(full.root / "a.obj") == sha(src / "a.obj"));
      job = inventoryV9(full.root / "scene.mtb", root / "edited", "edit");
    }
    if (n == 32 || n == 40) {
      job.request.scope = Scope::Selective;
      job.request.selection = {"1"};
      job.edits = {{"1", "v 4 5 6\n"}};
      auto edit = commitV9(job, host);
      history.accept(edit);
      T(read(edit.root / "a.obj", 99) == "v 4 5 6\n");
      T(sha(edit.root / "b.obj") == sha(src / "b.obj"));
      T(sha(edit.root / "layer.dat") == sha(src / "layer.dat"));
      T(inventoryV9(edit.root / "scene.mtb", root / "next", "next")
            .inventory.size() == 6);
    }
    T(n == 31 || n == 32 || n == 40);
    sm::HybridProjectSession loaded;
    std::istringstream in(read(history.current().root / "scene.mtb", 65536));
    T(sm::load_project(in, loaded));
    T(loaded.ai().enabled() && loaded.ai().provider() == sm::AiProvider::Local);
    T(loaded.setup().engine == engine.id &&
      loaded.assets().records().size() == 3);
    T(loaded.ai().research_enabled() &&
      loaded.ai().sources().at(0).title == "preserve");
    T(ac::reopen(loaded.assets(), history.current().root, prop->id, generator)
          ->glb == prop->glb);
    T(loaded.dialogue().cues().at(0).text == "stored");
    if (n == 40) {
      T(history.move(-1).root == root / "full");
      T(history.move(1).root == root / "edited");
      job.request.destination = root / "failed";
      job.edits[0].id = "2";
      reject([&] { commitV9(job, host); });
      T(!fs::exists(root / "failed") && verify(history.current()));
    }
    T(sha(doc) == before && read(src / "a.obj", 99) == "v 0 0 0\n" &&
      ledger.snapshot().reservedBytes == 0);
    std::cout << "V9 OK " << engine.display_name << '\n';
  }
}
int main(int argc, char **argv) { return run(argc, argv, test); }
