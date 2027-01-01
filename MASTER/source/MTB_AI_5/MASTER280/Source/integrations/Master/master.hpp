// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include "../../WindowsNext/Source/Core/mtb_save_reopen_export.hpp"
#include "../AssetCore/inputs.hpp"
#include "../SaveReopenExport/generators.hpp"
#include <span>
#include <stop_token>
namespace mtb::master {
namespace fs = std::filesystem;
namespace ac = asset_core;
namespace c = ai::creative;
using ac::Consumer;
using ac::Mode;
using ac::Studio;
using Engine = hybrid::HybridEngine;
inline constexpr std::array<const char *, 8> names{
    "character", "shape", "text3d", "stage",
    "asset",     "video", "movie",  "music"};
inline constexpr std::array<const char *, 3> modes{"native", "ai", "hybrid"};
struct Job {
  Consumer producer = Consumer::Character;
  Mode mode = Mode::Native;
  Studio studio = Studio::Game;
  std::uint64_t take = 1, seed = 42;
  std::string prompt;
  c::Input proportions{.5, .5, .5};
  std::vector<std::uint8_t> mask;
  unsigned side = 0;
  ac::inputs::Source geometry;
  ac::inputs::Edit edit;
  std::string category, model, surface, uv;
};
struct Receipt {
  Consumer producer;
  Mode requested;
  std::size_t learned = 0;
  bool fallback = false;
  std::vector<fs::path> files;
  c::h30::Counters maths{};
};
// Synchronous, exclusive project-thread operation. The caller retains its
// runtime. A new V9 manifest is published only after the entire batch passes.
std::vector<Receipt> publish(Engine &, const c::Runtime &,
                             const fs::path &newManifest, std::span<const Job>,
                             std::stop_token cancel = {});
} // namespace mtb::master
