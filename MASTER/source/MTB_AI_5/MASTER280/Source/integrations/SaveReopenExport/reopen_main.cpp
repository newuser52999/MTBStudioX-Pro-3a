// © 2026 MTBSTUDIOX
#include "reopen.hpp"
#include <charconv>
#include <iostream>
namespace r = mtb::resume;
namespace fs = std::filesystem;
r::Id number(const fs::path &path) {
  auto s = mtb::path_utf8(path);
  r::Id n = 0;
  auto [end, err] = std::from_chars(s.data(), s.data() + s.size(), n);
  if (err != std::errc() || end != s.data() + s.size())
    throw std::runtime_error("invalid numeric argument");
  return n;
}
void summary(const r::Workspace &w) {
  auto &s = w.project.engine->project();
  auto &c = w.runtime.cursor;
  std::cout << "Opened " << mtb::path_generic_utf8(w.source) << " V"
            << w.version << " profile=" << unsigned(s.setup().engine)
            << " recovered=" << w.recovered << " indexed=" << w.project.sealed
            << " assets=" << s.assets().records().size()
            << " nodes=" << w.runtime.order.size() << " routes="
            << std::count_if(w.runtime.outputs.begin(), w.runtime.outputs.end(),
                             [](auto &ids) { return !ids.empty(); })
            << " physics=" << w.runtime.physics.size()
            << " editor_bytes=" << w.editorSettings.size()
            << " studio=" << unsigned(c.studio)
            << " playhead_ms=" << c.playhead_ms << " tick=" << c.simulation_tick
            << " node=" << c.selected_node << " asset=" << c.selected_asset
            << "\n";
  if (!w.revisionDigest.empty())
    std::cout << "ReCore " << w.revisionDigest << "\n";
}
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {
  auto help = []() {
    std::cerr << "mtb_reopen open|strict|recover|autosave FILE\nmtb_reopen "
                 "revision FILE RECEIPT\nmtb_reopen repair FILE "
                 "RESOURCE_FOLDER NEW_DIRECTORY\nmtb_reopen history STORE "
                 "LABEL NEW_DIRECTORY\nmtb_reopen bookmark FILE NEW_DIRECTORY "
                 "PLAYHEAD_MS TICK NODE ASSET STUDIO\n";
    return 2;
  };
  if (argc < 3)
    return help();
  auto cmd = fs::path(argv[1]), source = fs::path(argv[2]);
  r::Options o;
  r::Attempt result;
  if (cmd == "history" && argc == 5) {
    result = r::revision(mtb::save::History(source),
                         mtb::path_utf8(fs::path(argv[3])), argv[4]);
  } else if (cmd == "repair" && argc == 5) {
    mtb::save::Control control;
    auto report = r::repair(source, argv[3], argv[4], control);
    std::cout << "Kept " << report.kept << " relinked " << report.relinked
              << " examined " << report.examined << "\n";
    result = r::stage(fs::path(argv[4]) / "Project.mtb");
  } else {
    if (cmd == "revision" && argc == 4) {
      o.receipt = mtb::path_utf8(fs::path(argv[3]));
      if (o.receipt.size() != 64)
        return help();
    } else if (cmd == "bookmark" && argc == 9) {
    } else if (argc != 3)
      return help();
    else if (cmd == "strict")
      o.requireIndex = true;
    else if (cmd == "recover")
      o.sources = r::Options::Sources::ManualFirst;
    else if (cmd == "autosave")
      o.sources = r::Options::Sources::AutosaveFirst;
    else if (cmd != "open")
      return help();
    result = r::stage(source, o);
  }
  r::Session live;
  bool ok = r::install(live, result);
  for (auto &issue : result.issues)
    std::cerr << "Skipped " << mtb::path_utf8(issue.file.filename()) << " "
              << issue.problem << "\n";
  if (!ok)
    return 1;
  summary(*live);
  if (cmd == "bookmark") {
    auto studio = number(argv[8]);
    if (studio >= 5)
      return help();
    r::Cursor c{number(argv[4]), number(argv[5]), number(argv[6]),
                number(argv[7]), mtb::asset_core::Studio(studio)};
    auto &proj = live->project;
    auto &e = *proj.engine;
    if (!e.project().media_playback().seek(c.playhead_ms))
      throw std::runtime_error("cursor beyond timeline");
    if (!live->revisionDigest.empty())
      throw std::runtime_error("use ReEdit for a sealed reconstruction");
    r::remember(proj.edits, c);
    if (!live->editorSettings.empty() &&
        fs::exists(
            mtb::save::detail::suffixed_path(live->source, ".editor.json")))
      r::p::attach(e, mtb::save::detail::suffixed_path(live->source.filename(),
                                                       ".editor.json"));
    for (auto name : {"Notices.txt", "License.txt"})
      if (fs::exists(live->source.parent_path() / name))
        r::p::attach(e, name);
    r::p::publish(e, proj.edits, argv[3]);
    o.requireIndex = true;
    auto copy = r::stage(fs::path(argv[3]) / "Project.mtb", o);
    if (!r::install(live, copy) || live->runtime.cursor != c)
      throw std::runtime_error("bookmark readback failed");
    summary(*live);
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
