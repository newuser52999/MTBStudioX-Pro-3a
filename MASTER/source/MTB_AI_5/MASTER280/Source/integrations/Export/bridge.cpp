// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "preservation_examples.hpp"
#include "reopen.hpp"
#include "stage_generation_session.hpp"
#include <iomanip>
#include <iostream>
namespace fs = std::filesystem;
namespace p = mtb::save::preserve;
namespace r = mtb::resume;
namespace st = mtb::stage;
using namespace mtb::save;
void require(bool x, const char *msg) {
  if (!x)
    throw std::runtime_error(msg);
}
std::string q(std::string_view s) {
  std::ostringstream o;
  o << '"';
  for (unsigned char c : s)
    if (c < 32)
      o << "\\u00" << std::hex << std::setw(2) << std::setfill('0')
        << unsigned(c);
    else {
      if (c == '"' || c == '\\')
        o << '\\';
      o << char(c);
    }
  return o.str() + '"';
}
template <class T> std::string list(const T &items, bool strings = false) {
  std::ostringstream o;
  o << std::setprecision(17) << '[';
  bool comma = false;
  for (auto v : items) {
    if (comma)
      o << ',';
    comma = true;
    if (strings)
      o << '"';
    o << v;
    if (strings)
      o << '"';
  }
  return o.str() + ']';
}
// Regression-only fixture. Publish a new sealed V9 project with all V80
// schemas. Source is opened read-only. Terrain creation is never implicit
// during export.
void fixture(Engine &e, fs::path dest) {
  auto &s = e.project();
  require(st::generate_project_stage(
              s, {st::GenerationPreset::Hills, 19, 28, 64, 309}),
          "terrain");
  require(s.dialogue().add({7, 500, 1950, "Gate open.", "en", 0}), "cue");
  p::Document d;
  for (auto &c : examples::cases) {
    auto i = unsigned(c.type);
    auto &n = d.nodes[i];
    n.kind = c.type;
    n.values = c.valid;
    n.name = (i == 68 || i == 70) ? std::string(64, 'b') : c.label;
    n.tick = i + 10000;
    n.seed = UINT64_MAX - i;
    n.parent = i == 11 ? 0 : 11;
    if (!s.assets().records().empty())
      n.assets = {s.assets().records().front().id};
  }
  d.nodes[22].parent = 12;
  d.nodes[29].parent = 22;
  d.nodes[51].links = {53};
  d.nodes[53].links = {51};
  d.nodes[66].values = {2, 1};
  p::publish(e, d, dest);
}
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {
  require(argc == 3 || argc == 4, "inspect FILE | fixture FILE NEW_DIR");
  fs::path op = argv[1];
  auto file = fs::absolute(argv[2]).lexically_normal();
  auto a = r::stage(file);
  r::Session w;
  if (!r::install(w, a)) {
    for (auto &i : a.issues)
      std::cerr << i.problem << '\n';
    return 3;
  }
  require(w->version == 9, "only V9 projects supported");
  auto &e = *w->project.engine;
  auto &s = e.project();
  if (op == "fixture" && argc == 4) {
    fixture(e, argv[3]);
    return 0;
  }
  require(op == "inspect" && argc == 3, "invalid operation");
  std::ostringstream stage;
  require(st::save_stage_state(stage, s.stage_objects(), s.stage_checkpoints()),
          "stage encoding");
  st::StagePlay play;
  bool playable = st::load_project_stage_play(s, play);
  std::ostringstream o;
  o << R"({"format":9,"stage":)" << q(stage.str()) << R"(,"playable":)"
    << std::boolalpha << playable << R"(,"profile":)"
    << unsigned(s.setup().engine) << R"(,"players":)" << s.setup().local_players
    << R"(,"sealed":)" << w->project.sealed << R"(,"physics":)"
    << w->runtime.physics.size() << R"(,"files":{)";
  bool b = false;
  for (auto &[f, stamp] : w->snapshot) {
    if (b)
      o << ',';
    b = true;
    auto path = mtb::path_utf8(f.lexically_relative(file.parent_path()));
    std::replace(path.begin(), path.end(), char(92), char(47));
    o << q(path) << ':' << q(p::resource_digest(f));
  }
  o << R"(},"assets":[)";
  b = false;
  for (auto &x : s.assets().records()) {
    if (x.id == p::indexId)
      continue;
    if (b)
      o << ',';
    b = true;
    auto rel = x.relative_source;
    std::replace(rel.begin(), rel.end(), char(92), char(47));
    o << '[' << q(std::to_string(x.id)) << ',' << q(rel) << ','
      << q(x.logical_name) << ']';
  }
  o << R"(],"dialogue":[)";
  b = false;
  for (auto &c : s.dialogue().cues()) {
    if (b)
      o << ',';
    b = true;
    o << '[' << c.start_ms << ',' << c.end_ms << ',' << q(c.locale) << ','
      << q(c.text) << ',' << q(std::to_string(c.voice_asset_id)) << ']';
  }
  o << R"(],"nodes":[)";
  b = false;
  for (auto id : w->runtime.order) {
    auto &n = w->node(id);
    if (id == r::cursor_id || n.kind == p::Kind::Knowledge ||
        n.kind == p::Kind::Origin)
      continue;
    if (b)
      o << ',';
    b = true;
    o << R"({"id":)" << q(std::to_string(id)) << R"(,"kind":)"
      << unsigned(n.kind) << R"(,"parent":)" << q(std::to_string(n.parent))
      << R"(,"tick":)" << q(std::to_string(n.tick)) << R"(,"values":)"
      << list(n.values) << R"(,"assets":)" << list(n.assets, true)
      << R"(,"links":)" << list(n.links, true) << '}';
  }
  require(w->unchanged(), "project changed during inspection");
  std::cout << o.str() << "]}\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 2;
}
