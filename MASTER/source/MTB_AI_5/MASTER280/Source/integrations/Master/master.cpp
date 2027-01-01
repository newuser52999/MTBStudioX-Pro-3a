// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "master.hpp"
#include "../AssetCore/materials.hpp"
#include "../SaveReopenExport/preservation.hpp"
#include <atomic>
namespace mtb::master {
namespace {
namespace disk = hybrid::storage;
namespace out = c::export_detail;
using ac::require;
struct Stage {
  fs::path dir;
  explicit Stage(const fs::path &root) {
    static std::atomic<unsigned long long> ticket{};
    dir = root /
          (".mtb-stage-" +
           std::to_string(
               std::chrono::steady_clock::now().time_since_epoch().count()) +
           "-" + std::to_string(++ticket));
    require(fs::create_directory(dir), "exclusive staging required");
  }
  Stage(const Stage &) = delete;
  ~Stage() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};
Receipt render(const c::Runtime &bank, const sim_make::AiPolicy &policy,
               const fs::path &folder, const Job &j, std::stop_token stop) {
  require(unsigned(j.producer) < names.size() &&
              unsigned(j.mode) < modes.size() && unsigned(j.studio) < 5 &&
              j.take,
          "invalid route");
  require(j.producer == Consumer::Asset || !j.geometry.index(),
          "input belongs to Asset");
  require(j.producer == Consumer::Shape || (j.mask.empty() && !j.side),
          "mask belongs to Shape");
  require((j.category.empty() && j.model.empty()) ||
              (j.producer == Consumer::Asset &&
               (j.category.empty() || j.model.empty())),
          "category requires asset engine");
  require((j.surface.empty() && j.uv.empty()) || !j.model.empty(),
          "model options require geometry");
  const bool available =
      policy.enabled() && policy.provider() == sim_make::AiProvider::Local;
  require(j.mode != Mode::AI || available, "local AI unavailable");
  const bool assist = available && j.mode != Mode::Native;
  auto mode = assist ? c::Mode::VerifiedStudent : c::Mode::Native;
  Receipt result{j.producer, j.mode, 0, false, {}};
  c::h30::Scope math_scope(result.maths);
  if (j.producer == Consumer::Character) {
    require(j.prompt.empty(), "use character proportions");
    auto rig = bank.character_preview(j.proportions, 24, 32, mode);
    require(rig.ok && out::surface_files(
                          folder, c::character_v1::build_surface(rig, 40)),
            "character surface");
    result.learned = rig.evidence.student_samples;
  } else if (j.producer == Consumer::Shape) {
    require(j.prompt.empty(), "use shape mask");
    if (j.side) {
      auto product = bank.mesh_preview(j.mask, j.side, 24, 32, mode);
      require(product.fit.ok && out::mesh_files(folder, "shape", product.mesh),
              "silhouette");
      result.learned = product.fit.student_used;
    } else {
      require(j.mask.empty(), "mask requires width");
      auto mesh =
          bank.mesh_preview(c::ShapeKind::Rock, 32, 64, .82, j.seed, mode);
      require(out::mesh_files(folder, "shape", mesh), "shape mesh");
      result.learned = mesh.evidence.student_samples;
    }
  } else if (j.producer == Consumer::Asset) {
    ac::modes::Services services;
    services.budget =
        std::make_shared<ac::Budget>((j.model.empty() ? 128ull : 640ull) << 20);
    ac::inputs::Job input{
        {j.prompt, j.seed, assist ? j.mode : Mode::Native}, j.geometry, j.edit};
    ac::modes::Output product;
    if (!j.model.empty()) {
      namespace mod = ac::models;
      mod::Job spec;
      spec.form = mod::parse(j.model);
      spec.input = input;
      if (!j.uv.empty()) {
        require(j.uv == "primary" || j.uv == "lightmap", "invalid UV channel");
        spec.atlas.emplace().secondary = j.uv == "lightmap";
      }
      ac::materials::Handle surface;
      if (!j.surface.empty()) {
        ac::materials::Job material;
        material.request = input.request;
        material.request.prompt.clear();
        material.type = ac::materials::parse(j.surface);
        material.size = 256;
        surface = ac::materials::generate(assist ? &bank : nullptr, policy,
                                          services, material, stop);
        spec.replacement = ac::materials::maps(surface);
      }
      auto item =
          mod::generate(assist ? &bank : nullptr, policy, services, spec, stop);
      ac::write_new(folder / "model.glb", item->glb);
      product = item->preview;
    } else if (j.category.empty()) {
      product = ac::inputs::generate(assist ? &bank : nullptr, policy, services,
                                     input, stop)
                    .output;
    } else {
      namespace cat = ac::categories;
      auto item =
          cat::generate(cat::parse(j.category), assist ? &bank : nullptr,
                        policy, services, input, stop);
      cat::companions(item, folder);
      product = item.output;
    }
    require(product && (!j.model.empty() ||
                        out::render_prompt(product->result, folder)),
            "asset files");
    result.learned = product->report.prompt.student_samples;
  } else {
    const auto family = c::prompt_v1::Family(unsigned(j.producer) - 2);
    auto product = bank.prompt_preview(family, j.prompt, j.seed, mode);
    require(product.ok && product.plan.family == family &&
                out::render_prompt(product, folder),
            "invalid prompt or render failure");
    result.learned = product.plan.control.evidence.student_samples;
  }
  require(j.mode != Mode::AI || result.learned, "no accepted learned samples");
  require(j.mode != Mode::Native || !result.learned,
          "native dispatch invariant");
  require(result.maths.rejected == 0, "H3.0 maths rejected");
  result.fallback = j.mode == Mode::Hybrid && !result.learned;
  return result;
}
} // namespace
std::vector<Receipt> publish(Engine &engine, const c::Runtime &bank,
                             const fs::path &manifest,
                             std::span<const Job> jobs, std::stop_token stop) {
  auto &session = engine.project();
  require(session.open() && !engine.asset_imports().busy() &&
              !engine.project_asset_root().empty(),
          "project not ready");
  require(!jobs.empty() && jobs.size() <= 24, "batch must have 1 to 24 jobs");
  auto root = fs::absolute(engine.project_asset_root()).lexically_normal();
  require(disk::directories(root) && disk::plain(root, true, false),
          "project directory");
  require(
      disk::relative(manifest) && !manifest.has_parent_path() &&
          (manifest.extension() == ".mtb" || manifest.extension() == ".mtbx"),
      "new .mtb or .mtbx filename required");
  auto target = root / manifest;
  require(fs::symlink_status(target).type() == fs::file_type::not_found,
          "existing manifest");
  namespace pres = save::preserve;
  const bool seal =
      manifest.extension() == ".mtbx" || session.assets().find(pres::indexId);
  auto edits = seal ? pres::read(engine, false) : pres::Document{};
  auto checkpoint = bank.export_checkpoint(),
       special = bank.specialist_runtime().export_checkpoint();
  Stage stage(root);
  disk::Paths all;
  std::vector<Receipt> batch;
  std::uintmax_t total = 0;
  for (const auto &j : jobs) {
    ac::active(stop);
    require(unsigned(j.producer) < names.size() &&
                unsigned(j.mode) < modes.size(),
            "unknown engine or mode");
    auto dir = fs::path("Generated") /
               (std::to_string(unsigned(j.studio)) + "-" +
                names[unsigned(j.producer)] + "-" + modes[unsigned(j.mode)] +
                "-" + std::to_string(j.take));
    auto folder = stage.dir / dir;
    require(fs::create_directories(folder), "duplicate take");
    auto r = render(bank, session.ai(), folder, j, stop);
    for (const auto &file : fs::directory_iterator(folder)) {
      require(disk::plain(file.path(), false, false), "non-file output");
      auto bytes = file.file_size();
      require(bytes && bytes <= 128ull << 20 && bytes <= (512ull << 20) - total,
              "output limit");
      total += bytes;
      auto path = dir / file.path().filename();
      require(disk::relative(path) && all.insert(path).second,
              "duplicate path");
      r.files.push_back(path);
    }
    require(!r.files.empty(), "empty render");
    std::sort(r.files.begin(), r.files.end());
    batch.push_back(std::move(r));
  }
  ac::active(stop);
  require(bank.export_checkpoint() == checkpoint &&
              bank.specialist_runtime().export_checkpoint() == special,
          "runtime changed");
  disk::Transfer transfer;
  save::Control copy, write;
  copy.maxCopy = 512ull << 20;
  write.exclusive = true;
  std::stop_callback onCancel(stop, [&]() noexcept {
    copy.cancel();
    write.cancel();
  });
  require(transfer.plan(all, stage.dir, target) &&
              transfer.prepare(copy, root, 65536) && transfer.copy(copy),
          "file conflict or transfer failure");
  auto previous = session.assets();
  try {
    for (std::size_t i = 0; i < batch.size(); ++i) {
      ac::active(stop);
      auto &r = batch[i];
      require(save::register_output(
                  session, root,
                  {jobs[i].studio, r.producer, r.requested, r.files}),
              "catalogue conflict");
    }
    ac::active(stop);
    if (seal)
      pres::seal(engine, edits);
    ac::active(stop);
    require(fs::symlink_status(target).type() == fs::file_type::not_found &&
                engine.save_controlled(target, 0, write),
            write.published.load() ? "V9 published, check disk sync"
                                   : "V9 publication failed");
    transfer.commit();
  } catch (...) {
    // Keep the resources if a directory flush fails after the manifest rename.
    if (write.published.load())
      transfer.commit();
    else
      session.assets() = std::move(previous);
    throw;
  }
  return batch;
}
} // namespace mtb::master
