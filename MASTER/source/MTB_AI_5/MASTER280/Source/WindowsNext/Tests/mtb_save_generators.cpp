// © 2026 MTBSTUDIOX
#include "../../integrations/AssetCore/mode_project.hpp"
#include "../../integrations/SaveReopenExport/generators.hpp"
#include "../Source/Core/mtb_save_reopen_export.hpp"
#include <iostream>
using namespace mtb;
namespace fs = std::filesystem;
namespace ac = asset_core;
namespace sm = sim_make;
namespace c = ai::creative;
namespace out = c::export_detail;
using ac::require;
int main(int argc, char **argv) try {
  require(argc <= 2, "optional fresh directory");
  auto root =
      argc == 2
          ? fs::absolute(argv[1])
          : fs::temp_directory_path() /
                ("mtb-eight-" + std::to_string(std::chrono::steady_clock::now()
                                                   .time_since_epoch()
                                                   .count()));
  require(fs::create_directory(root), "fresh directory");
  struct Cleanup {
    fs::path dir;
    ~Cleanup() {
      std::error_code e;
      if (!dir.empty())
        fs::remove_all(dir, e);
    }
  } cleanup{argc == 2 ? fs::path{} : root};
  auto src = root / "input";
  fs::create_directory(src);
  c::Runtime bank;
  const auto w1 = bank.export_checkpoint(),
             w2 = bank.specialist_runtime().export_checkpoint();
  std::array<std::string, 6> prompts = {
      "low soft calm rock",       "low soft calm rooms",
      "low soft calm rock stone", "low soft calm loop",
      "low soft calm sequence",   "low soft calm instrumental"};
  auto engine = std::make_unique<hybrid::HybridEngine>();
  sm::ProjectSetup setup;
  setup.project_name = "Mtb Save, Reopen and Export";
  require(engine->create_project(setup), "create");
  engine->set_project_asset_root(src);
  auto &session = engine->project();
  require(session.configure_ai(sm::AiProvider::Local, true, false), "local");
  for (unsigned i = 0; i < 8; ++i) {
    auto d = src / ("output-" + std::to_string(i));
    require(fs::create_directory(d), "mkdir");
    auto mode = i % 2 ? c::Mode::Native : c::Mode::VerifiedStudent;
    bool ok = false;
    if (!i)
      ok = out::surface_files(
          d, bank.character_surface_preview({.5, .5, .5}, 40, mode));
    else if (i == 1)
      ok = out::mesh_files(
          d, "rock",
          bank.mesh_preview(c::ShapeKind::Rock, 32, 64, .82, 74, mode));
    else
      ok = out::render_prompt(bank.prompt_preview(c::prompt_v1::Family(i - 2),
                                                  prompts[i - 2], 42, mode),
                              d);
    require(ok, "generator failed");
    save::Delivery batch{ac::Studio(i % 5),
                         ac::Consumer(i),
                         i % 2 ? ac::Mode::Native : ac::Mode::AI,
                         {}};
    for (auto &file : fs::directory_iterator(d))
      batch.files.push_back(file.path().lexically_relative(src));
    auto count = session.assets().records().size();
    require(save::register_output(session, src, batch) &&
                save::register_output(session, src, batch) &&
                session.assets().records().size() == count + batch.files.size(),
            "register twice");
    std::cout << "PASS generator " << i << " studio " << i % 5 << " files "
              << batch.files.size() << std::endl;
  }
  ac::Host host;
  host.pool = std::make_shared<ac::Budget>(64 << 20);
  auto prop = ac::generate({}, ac::Mode::Hybrid, host, session.ai());
  require(ac::accept(session, src, *prop, "Prop", setup.engine) ==
              ac::Result::Added,
          "prop");
  ac::modes::Services svc;
  svc.budget = host.pool;
  std::set<ac::Id> ids;
  for (auto m : {ac::Mode::Native, ac::Mode::AI, ac::Mode::Hybrid}) {
    auto product = ac::modes::run(bank, session.ai(), svc,
                                  {"medium neutral steady lathe metal", 42, m});
    auto published = ac::modes::publish(session, src, product, setup.engine,
                                        sm::AssetKind::Building,
                                        "Tank" + std::to_string(unsigned(m)));
    ids.insert(published.id);
  }
  require(ids.size() == 3, "three modes");
  auto file = root / "portable" / "Project.mtb";
  require(engine->save_project_file(src / "film.mtb") &&
              save::export_project(*engine, file.parent_path()) ==
                  save::Result::Ok,
          "export");
  fs::rename(src, root / "offline");
  engine.reset();
  auto copy = std::make_unique<hybrid::HybridEngine>();
  require(copy->load_project_file(file), "reopen");
  for (auto id : ids)
    ac::modes::verify_saved(copy->project().assets(), file.parent_path(), id);
  require(
      ac::reopen(copy->project().assets(), file.parent_path(), prop->id, host)
              ->glb == prop->glb,
      "glb recipe");
  for (auto &f : fs::recursive_directory_iterator(root / "offline")) {
    if (!f.is_regular_file() || f.path().filename() == "film.mtb")
      continue;
    require(sm::project_file_detail::identical_files(
                f.path(), file.parent_path() /
                              f.path().lexically_relative(root / "offline")),
            "missing output");
  }
  require(copy->rename_project_asset(prop->id, "Edited") &&
              copy->save_project_file(file) && copy->load_project_file(file) &&
              copy->project().assets().find(prop->id)->logical_name == "Edited",
          "edit");
  std::ofstream(file.parent_path() / ac::modes::directory(*ids.begin()) /
                    "asset-normal.ppm",
                std::ios::app)
      .put('x');
  require(!copy->load_project_file(file) &&
              !copy->save_project_file(root / "bad" / "film.mtb"),
          "detect damaged map");
  require(w1 == bank.export_checkpoint() &&
              w2 == bank.specialist_runtime().export_checkpoint(),
          "checkpoint changed");
  std::cout << "PASS offline reopen, GLB + recipe, 3 ten-file groups, edit, "
               "resave, corruption refusal and both checkpoints unchanged\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << std::endl;
  return 1;
}
