// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "../Fighting/route.hpp"
#include "../SaveReopenExport/preservation.hpp"
#include "master.hpp"
#ifdef MTB_HM_AML_V10
#include "runtime.hpp"
#include <cmath>
#include <iomanip>
#endif
#include <charconv>
#include <iostream>
using namespace mtb::master;
using ac::require;
namespace pres = mtb::save::preserve;
namespace disk = mtb::hybrid::storage;

// Import verified byte copies into an unbound, in-memory runtime only.
template <class R> void restore(R &runtime, const fs::path &file) {
  require(disk::directories(file.parent_path()) &&
              disk::plain(file, false, false) &&
              fs::file_size(file) == R::checkpoint_bytes,
          "invalid bank file");
  auto data = ac::modes::read_piece(file);
  require(runtime.import_checkpoint(data, true) &&
              runtime.export_checkpoint() == data,
          "bank rejected or changed");
}
static std::array<std::string, 8> default_prompts(bool plain_asset) {
  return {
      "",
      "",
      "low soft calm rock",
      "low soft calm rooms",
      plain_asset ? "low soft calm rock stone" : "",
      "low soft calm loop",
      "low soft calm sequence",
      "low soft calm instrumental"};
}
// Read-only native recipe validation. Reuse H3.1 grammar and maths; no project,
// checkpoint, or generator execution. The asset path uses the same family recipe.
static bool valid_plan(std::string_view name, std::string_view brief) {
  const auto it=std::find(names.begin(),names.end(),name);
  if(it==names.end()) return false;
  const auto i=static_cast<unsigned>(it-names.begin());
  if(i<2) return brief.empty();
  const auto prompts=default_prompts(true);
  if(brief.empty()) brief=prompts[i];
  return c::prompt_v1::recipe(static_cast<c::prompt_v1::Family>(i-2),
                             brief,c::Mode::Native).ok;
}
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {
  if (argc == 4 && mtb::path_utf8(fs::path(argv[1])) == "--validate-plan") {
    if (!valid_plan(mtb::path_utf8(fs::path(argv[2])),mtb::path_utf8(fs::path(argv[3])))) return 2;
    std::cout << "H3.1 plan valid\n"; return 0;
  }
  if (argc == 2 && mtb::path_utf8(fs::path(argv[1])) == "--hm-version") {
#ifdef MTB_HM_AML_V10
    std::cout << "HM Maths 2.5 + HM AML V10 (20 modules)\n"; return 0;
  }
  if(argc>=3 && mtb::path_utf8(fs::path(argv[1]))=="--aml"){
    if(argc<4 || argc>259)return 2;
    auto idstr=mtb::path_utf8(fs::path(argv[2]));
    unsigned id=0;
    auto rc=std::from_chars(idstr.data(),idstr.data()+idstr.size(),id);
    if(rc.ec!=std::errc{}||rc.ptr!=idstr.data()+idstr.size()||id<1||id>20)return 2;
    mtb::math10::Values a;
    for(int i=3;i<argc;++i){
      auto s=mtb::path_utf8(fs::path(argv[i]));
      double x=0;
      auto val=std::from_chars(s.data(),s.data()+s.size(),x);
      if(val.ec!=std::errc{}||val.ptr!=s.data()+s.size()||!std::isfinite(x)||std::fpclassify(x)==FP_SUBNORMAL)return 2;
      a.push_back(x);
    }
    auto r=mtb::math10::run(id,a);
    if(!r.ok)return 2;
    for(double x:r.values)std::cout<<std::setprecision(17)<<x<<" ";
    std::cout<<"\n";return 0;
#else
    std::cout << "HM2.3 native\n"; return 0;
#endif
  }
  if (argc == 2 && mtb::path_utf8(fs::path(argv[1])) == "--math-version") {
    std::cout << "H3.1\n"; return 0;
  }
  if (argc >= 2 && mtb::path_utf8(fs::path(argv[1])) == "--fight50") {
    auto arg = [&](int i) { return mtb::path_utf8(fs::path(argv[i])); };
    if (argc != 6 && !(argc == 7 && arg(6) == "--windows"))
      return 2;
    auto count = arg(5);
    unsigned ticks = 0;
    auto end = count.data() + count.size();
    auto parsed = std::from_chars(count.data(), end, ticks);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
      return 2;
    return mtb::fighting::v50::run_cli(arg(2), arg(3), arg(4), ticks);
  }
  require(argc >= 4,
          "mtb_generate NEW_DIR native|ai|hybrid ENGINE [prompt] [--windows] "
          "[--category NAME|--model NAME] [--surface TYPE] [--uv "
          "primary|lightmap] [--size 0..1] [--seed N] [--source "
          "FILE] [--weights DIR] [--take N]");
  auto text = [&](int i) { return mtb::path_utf8(fs::path(argv[i])); };
  auto modeName = text(2), route = text(3);
  auto m = std::find(modes.begin(), modes.end(), modeName);
  require(m != modes.end(), "invalid mode");
  auto mode = Mode(m - modes.begin());
  std::string category, model, prompt, surface, uv;
  fs::path source, weights;
  bool windows = false;
  std::uint64_t take = 1, seed = 42;
  double size = .5;
  std::set<std::string> flags;
  for (int i = 4; i < argc; ++i) {
    auto key = text(i);
    if (!key.starts_with("--") && i == 4) {
      prompt = key;
      continue;
    }
    require(flags.insert(key).second, "duplicate option");
    if (key == "--windows") {
      windows = true;
      continue;
    }
    require(++i < argc && !text(i).empty(), "missing option argument");
    if (key == "--surface")
      surface = text(i);
    else if (key == "--uv")
      uv = text(i);
    else if (key == "--category")
      category = text(i);
    else if (key == "--model")
      model = text(i);
    else if (key == "--seed" || key == "--size") {
      auto n = text(i);
      auto end = n.data() + n.size();
      auto [at, err] = key == "--seed" ? std::from_chars(n.data(), end, seed)
                                       : std::from_chars(n.data(), end, size);
      require(err == std::errc{} && at == end &&
                  (key == "--seed" ||
                   (size >= 0 && size <= 1 && route == "character")),
              "invalid seed or size");
    } else if (key == "--source")
      source = fs::absolute(argv[i]).lexically_normal();
    else if (key == "--weights")
      weights = fs::absolute(argv[i]).lexically_normal();
    else if (key == "--take") {
      auto n = text(i);
      auto end = n.data() + n.size();
      auto [at, err] = std::from_chars(n.data(), end, take);
      require(err == std::errc{} && at == end && take, "invalid take");
    } else
      throw ac::Error("unknown option");
  }
  require((surface.empty() && uv.empty()) || !model.empty(),
          "surface and UV require a model");
  bool all = route == "all";
  require(
      ((category.empty() && model.empty()) ||
       ((route == "asset" || all) && (category.empty() || model.empty()))) &&
          (!all || prompt.empty()),
      "ambiguous generator settings");
  const auto prompts = default_prompts(category.empty() && model.empty());
  std::array<Studio, 8> studios{
      Studio::Animation, Studio::Asset3D, Studio::Asset3D, Studio::Game,
      Studio::Asset3D,   Studio::Movie,   Studio::Movie,   Studio::Movie};
  std::vector<Job> jobs;
  for (unsigned i = 0; i < 8; ++i)
    if (all || route == names[i]) {
      Job j;
      j.producer = Consumer(i);
      j.studio = studios[i];
      j.mode = mode;
      j.take = take;
      j.seed = seed;
      j.proportions = {size, .5, .5};
      if (j.producer == Consumer::Asset) {
        j.category = category;
        j.model = model;
        j.surface = surface;
        j.uv = uv;
      }
      j.prompt = prompt.empty() ? prompts[i] : prompt;
      jobs.push_back(std::move(j));
    }
  require(!jobs.empty(), "unknown generator");
  auto root = fs::absolute(argv[1]).lexically_normal();
  auto manifest = windows ? "Project.mtbx" : "Project.mtb";
  require(disk::directories(root.parent_path()) &&
              disk::relative(root.filename()) &&
              fs::symlink_status(root).type() == fs::file_type::not_found,
          "new output folder required");
  const auto destProject = root;
  auto outside = [&](const fs::path &base) {
    for (auto dir = root.parent_path(); !dir.empty(); dir = dir.parent_path()) {
      require(!fs::equivalent(dir, base), "destination inside protected input");
      if (dir == dir.root_path())
        break;
    }
  };
  if (!source.empty())
    outside(source.parent_path());
  if (!weights.empty())
    outside(weights);
  c::Runtime runtime;
  if (!weights.empty()) {
    require(mode != Mode::Native, "native mode does not use weights");
    restore(runtime, weights / "creative-v2.bin");
    restore(runtime.specialist_runtime(), weights / "specialists-v2.bin");
  }
  struct Staging {
    fs::path dir;
    explicit Staging(const fs::path &parent)
        : dir(parent /
              (".master80-" + std::to_string(std::chrono::steady_clock::now()
                                                 .time_since_epoch()
                                                 .count()))) {
      require(fs::create_directory(dir), "staging conflict");
    }
    ~Staging() {
      std::error_code ec;
      fs::remove_all(dir, ec);
    }
  } stage(destProject.parent_path());
  root = stage.dir / "out";
  auto engine = std::make_unique<Engine>();
  if (!source.empty()) {
    require(engine->load_project_file(source), "source reopen failed");
    auto edits = pres::read(*engine, false);
    require(mtb::save::export_project(*engine, root) == mtb::save::Result::Ok,
            "source export failed");
    require(engine->load_project_file(root / "Project.mtb"),
            "source copy failed");
    require(fs::symlink_status(root / "Project.mtbx").type() ==
                fs::file_type::not_found,
            "reserved file");
    // Add only the source document's editor options and project notices.
    auto carry = [&](const fs::path &from, const fs::path &name) {
      if (fs::symlink_status(from).type() == fs::file_type::not_found)
        return;
      require(disk::plain(from, false, false) &&
                  fs::file_size(from) <= (4ull << 20),
              "unsafe project companion");
      auto dest = root / name;
      if (fs::symlink_status(dest).type() == fs::file_type::not_found)
        require(fs::copy_file(from, dest), "project companion conflict");
      require(disk::plain(dest, false, false) &&
                  ac::modes::read_piece(from) == ac::modes::read_piece(dest),
              "companion drift");
      pres::attach(*engine, name);
    };
    carry(source.parent_path() / "Notices.txt", "Notices.txt");
    auto sidecar = source;
    sidecar += ".editor.json";
    carry(sidecar, "Project.mtbx.editor.json");
    if (engine->project().assets().find(pres::indexId))
      pres::seal(*engine, edits);
    manifest = "Project.mtbx";
  } else {
    require(engine->create_project({"MTB MASTER"}) &&
                fs::create_directory(root),
            "new project");
    engine->set_project_asset_root(root);
  }
  if (mode != Mode::Native) {
    auto &policy = engine->project().ai();
    require(!policy.enabled() ||
                policy.provider() == mtb::sim_make::AiProvider::Local,
            "choose a local source policy");
    require(engine->project().configure_ai(mtb::sim_make::AiProvider::Local,
                                           true, false),
            "offline policy");
  }
  auto result = publish(*engine, runtime, manifest, jobs);
  engine.reset();
  auto check = std::make_unique<Engine>();
  require(check->load_project_file(root / manifest), "reopen failed");
  if (fs::path(manifest).extension() == ".mtbx")
    pres::read(*check);
  pres::publish_directory(root, destProject);
  root = destProject;
  for (const auto &r : result)
    std::cout << names[unsigned(r.producer)] << " files=" << r.files.size()
              << " accepted=" << r.learned << " fallback=" << r.fallback
              << " hm=2.3 math=H3.1 guarded=" << r.maths.guarded << " exact=" << r.maths.exact
              << " rejected=" << r.maths.rejected << "\n";
  std::cout << "Reopened " << mtb::path_utf8(root / manifest)
            << " records=" << check->project().assets().records().size()
            << "\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
