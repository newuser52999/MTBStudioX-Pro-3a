// © 2026 MTBSTUDIOX
#pragma once
#include "hybrid_engine.hpp"
#include <chrono>
#include <future>
#include <sstream>

namespace mtb::save {
namespace fs = std::filesystem;
namespace detail = sim_make::project_file_detail;
using Engine = hybrid::HybridEngine;
inline constexpr const char *feature_name = "Mtb Save, Reopen and Export";
enum class Result {
  Ok,
  Unchanged,
  Busy,
  Invalid,
  TooLarge,
  Exists,
  WriteFailed,
  ReopenFailed,
  Cancelled,
  NotDue,
  NoSpace,
  DurabilityUncertain
};
struct Snapshot {
  std::string document;
  fs::path source;
  Result capture(const Engine &live) {
    document.clear();
    source.clear();
    if (!live.project().open())
      return Result::Invalid;
    std::ostringstream stream;
    if (!live.save_project(stream))
      return Result::Invalid;
    if (stream.tellp() > std::streamoff(detail::project_limit))
      return Result::TooLarge;
    auto root = live.project_asset_root();
    if (root.empty())
      root = live.project().media_timeline().audio_root();
    if (!root.empty())
      source = fs::absolute(root).lexically_normal();
    document = stream.str();
    return Result::Ok;
  }
  bool restore(Engine &engine) const {
    if (document.empty() || document.size() > detail::project_limit)
      return false;
    std::istringstream input(document);
    if (!engine.load_project(input))
      return false;
    if (!source.empty())
      engine.set_project_asset_root(source);
    return true;
  }
};

inline Result outcome(const Control &state) {
  switch (state.fault.load()) {
  case Fault::Space:
    return Result::NoSpace;
  case Fault::Busy:
    return Result::Busy;
  case Fault::Cancelled:
    return Result::Cancelled;
  case Fault::Conflict:
    return Result::Exists;
  case Fault::Sync:
    if (state.published)
      return Result::DurabilityUncertain;
    break;
  default:
    break;
  }
  return Result::WriteFailed;
}
inline Result manual(const Engine &live, const fs::path &file,
                     Control &progress, unsigned depth = 3) {
  if (!live.project().open() || depth > 20 || file.empty())
    return Result::Invalid;
  if (progress.phase == Phase::Cancelled)
    return Result::Cancelled;
  Snapshot state;
  auto result = state.capture(live);
  if (result != Result::Ok)
    return result;
  progress.manifestBytes = state.document.size();
  return live.save_controlled(file, depth, progress) ? Result::Ok
                                                     : outcome(progress);
}

// The UI calls submit only on the project thread. One worker owns the
// snapshot. No editor objects, playback handles or AI weights cross threads.
class Autosave {
  std::future<Result> task;
  std::shared_ptr<Control> current;

public:
  bool busy() const { return task.valid(); }
  bool cancel() { return busy() && current && current->cancel(); }
  std::shared_ptr<const Control> progress() const { return current; }
  Result submit(const Engine &engine, const fs::path &primary,
                unsigned depth = 3, std::uintmax_t reserve = 0) {
    if (busy())
      return Result::Busy;
    if (primary.empty() || depth > 20)
      return Result::Invalid;
    Snapshot state;
    auto result = state.capture(engine);
    if (result != Result::Ok)
      return result;
    auto file = detail::suffixed_path(fs::absolute(primary).lexically_normal(),
                                      ".autosave.mtbx");
    current = std::make_shared<Control>();
    current->reserve = reserve;
    current->manifestBytes = state.document.size();
    try {
      task = std::async(std::launch::async, [state = std::move(state), file,
                                             depth, ctrl = current] {
        auto worker = std::make_unique<Engine>();
        if (!state.restore(*worker))
          return Result::Invalid;
        std::error_code ec;
        // Reopen matching autosaves to check their media before skipping a
        // write.
        if ((state.source.empty() || state.source == file.parent_path()) &&
            hybrid::storage::plain(file, false, false) &&
            fs::file_size(file, ec) == state.document.size() && !ec) {
          std::ifstream in(file, std::ios::binary);
          detail::SnapshotComparison compare(in);
          std::ostream out(&compare);
          out.write(state.document.data(),
                    static_cast<std::streamsize>(state.document.size()));
          if (in && out && compare.complete() &&
              worker->load_project_file(file)) {
            if (!ctrl->step(Phase::Complete))
              return outcome(*ctrl);
            return Result::Unchanged;
          }
        }
        return worker->save_controlled(file, depth, *ctrl) ? Result::Ok
                                                           : outcome(*ctrl);
      });
    } catch (const std::system_error &) {
      return Result::WriteFailed;
    }
    return Result::Ok;
  }
  Result finish(bool wait = false) {
    if (!busy())
      return Result::Invalid;
    if (!wait &&
        task.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
      return Result::Busy;
    try {
      return task.get();
    } catch (...) {
      return Result::WriteFailed;
    }
  }
};

// One schedule per open document. Mark committed editor changes on the
// owning thread. Pending edits during a write stay dirty for the next tick.
class Schedule {
public:
  using Clock = std::chrono::steady_clock;
  using Time = Clock::time_point;

private:
  Autosave worker;
  std::chrono::milliseconds interval{120000};
  Time due{};
  std::uint64_t revision = 0, flushed = 0, submitted = 0;
  unsigned depth = 3;
  std::uintmax_t reserve = 0;
  bool enabled = true;

public:
  bool configure(std::chrono::milliseconds every, unsigned backups = 3,
                 std::uintmax_t bytes = 0) {
    if (every.count() < 0 || every > std::chrono::hours(24) || backups > 20 ||
        worker.busy())
      return false;
    enabled = every.count() != 0;
    interval = every;
    depth = backups;
    reserve = bytes;
    return true;
  }
  bool dirty() const { return revision != flushed; }
  void changed(Time now = Clock::now()) {
    if (!dirty())
      due = now + interval;
    ++revision;
  }
  Result tick(const Engine &e, const fs::path &primary,
              Time now = Clock::now()) {
    if (worker.busy())
      return Result::Busy;
    if (!enabled || !dirty() || now < due)
      return Result::NotDue;
    auto r = worker.submit(e, primary, depth, reserve);
    if (r == Result::Ok) {
      submitted = revision;
      due = now + interval;
    }
    return r;
  }
  bool cancel() { return worker.cancel(); }
  std::shared_ptr<const Control> progress() const { return worker.progress(); }
  Result finish(bool wait = false) {
    auto r = worker.finish(wait);
    if (r == Result::Ok || r == Result::Unchanged)
      flushed = submitted;
    return r;
  }
};

// Refuse a damaged candidate without disturbing the open session. Recovery
// from autosaves is an explicit preference, never a silent startup override.
inline Result reopen(Engine &engine, const fs::path &primary,
                     fs::path &restored, bool prefer_autosave = false,
                     unsigned depth = 20) {
  auto candidates = sim_make::collect_project_recovery_candidates(
      primary, depth, prefer_autosave);
  restored.clear();
  if (engine.asset_imports().busy())
    return Result::Busy;
  for (auto &p : candidates) {
    if (!hybrid::storage::plain(p, false, false) ||
        !hybrid::storage::directories(p.parent_path()))
      continue;
    if (engine.load_project_file(p)) {
      restored = p;
      return Result::Ok;
    }
  }
  return Result::ReopenFailed;
}

inline bool portable_inputs(const sim_make::HybridProjectSession &project,
                            const fs::path &root,
                            hybrid::storage::Paths &files) {
  for (auto &asset : project.assets().records())
    if (asset.state != sim_make::AssetState::Imported)
      return false;
  // Refuse a misplaced profile even if it was accidentally catalogued.
  // Fail before creating the package rather than export a dangling reference.

  if (!hybrid::storage::dependencies(project, files, root))
    return false;
  for (const auto &file : files) {
    for (const auto &part : file) {
      auto key = path_utf8(part);
      for (auto &ch : key)
        if (ch >= 'A' && ch <= 'Z')
          ch = char(ch - 'A' + 'a');
      if (key == "verifiedweights" || key == "creative-v2.bin" ||
          key == "specialists-v2.bin" ||
          (key.size() >= 6 && key.compare(key.size() - 6, 6, ".jsonl") == 0))
        return false;
    }
  }
  return true;
}

// Editable portable copy. Publish only after reopening in a new Engine.
// Retain a failed staging folder for inspection. Never replace an export.
inline Result export_project(const Engine &live, const fs::path &destination) {
  if (destination.empty() || !destination.has_filename())
    return Result::Invalid;
  try {
    auto final = fs::absolute(destination).lexically_normal();
    if (!hybrid::storage::relative(final.filename()) ||
        !hybrid::storage::directories(final.parent_path()))
      return Result::Invalid;
    auto partial = detail::suffixed_path(final, ".partial");
    if (fs::symlink_status(final).type() != fs::file_type::not_found)
      return Result::Exists;
    Snapshot state;
    auto result = state.capture(live);
    if (result != Result::Ok)
      return result;
    auto copy = std::make_unique<Engine>();
    if (!state.restore(*copy))
      return Result::Invalid;
    hybrid::storage::Paths files;
    if (!portable_inputs(copy->project(), state.source, files))
      return Result::Invalid;
    fs::create_directories(final.parent_path());
    detail::ProjectWriteGuard guard(final);
    if (!guard.acquired())
      return Result::Busy;
    if (!fs::create_directory(partial))
      return Result::Exists;
    auto file = partial / "Project.mtb";
    if (!copy->save_project_file(file, 0))
      return Result::WriteFailed;
    copy.reset();
    auto verifier = std::make_unique<Engine>();
    if (!verifier->load_project_file(file))
      return Result::ReopenFailed;
    verifier.reset();
    if (fs::symlink_status(final).type() != fs::file_type::not_found)
      return Result::Exists;
    fs::rename(partial, final);
    return Result::Ok;
  } catch (const fs::filesystem_error &) {
    return Result::WriteFailed;
  }
}
} // namespace mtb::save
