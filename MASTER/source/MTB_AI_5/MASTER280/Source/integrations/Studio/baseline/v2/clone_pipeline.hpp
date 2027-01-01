#pragma once
#include <array>
#include <functional>
#include <stop_token>
#include <cstddef>
namespace mtb::clone::pipeline {
enum class Stage { analyze, transform, generate, validate, export_project };
enum class Status { completed, cancelled, failed, missing_handler };
using Handler = std::function<bool(Stage, std::stop_token)>;
struct Result { Status status; std::size_t completed; Stage stage; };
inline Result run(const Handler& handler, std::stop_token stop = {}) {
 constexpr std::array stages{Stage::analyze, Stage::transform, Stage::generate, Stage::validate, Stage::export_project};
 std::size_t count = 0;
 if (!handler) return {Status::missing_handler, count, stages.front()};
 for (auto stage : stages) {
  if (stop.stop_requested()) return {Status::cancelled, count, stage};
  try {
   if (!handler(stage, stop)) return {stop.stop_requested() ? Status::cancelled : Status::failed, count, stage};
  } catch (...) { return {Status::failed, count, stage}; }
  ++count;
  if (stop.stop_requested() && stage != Stage::export_project) return {Status::cancelled, count, stage};
 }
 return {Status::completed, count, stages.back()};
}
}
