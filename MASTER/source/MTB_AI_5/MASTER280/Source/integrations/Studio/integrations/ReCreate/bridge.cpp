// © 2026 MTBSTUDIOX. Private V9 reconstruction adapter.
#include "v9.hpp"
#include <AssetCore/core.hpp>
#include <fstream>
#include <hybrid_project_persistence.hpp>
#include <iostream>
#include <sstream>
using namespace mtb::recore;
namespace sm = mtb::sim_make;
namespace ac = mtb::asset_core;
int main(int argc, char **argv) {
  try {
    check(argc >= 3, "command and path required");
    std::string cmd = argv[1];
    fs::path doc = argv[2];
    if (cmd == "verify" && argc == 4) {
      check(verify({doc, argv[3]}), "revision damaged");
      return 0;
    }
    inspect(doc);
    check(fs::is_regular_file(doc), "regular document required");
    if (cmd == "generate" && argc == 4) {
      ac::Host host;
      host.pool = std::make_shared<ac::Budget>(256ULL << 20);
      auto p = ac::generate(ac::decode(read(doc, 16384)), ac::Mode::Native,
                            host, {});
      check(!fs::exists(fs::symlink_status(argv[3])),
            "new model path required");
      ac::write_new(argv[3], p->glb);
      std::cout << p->id << " " << ac::hash(*p) << '\n';
      return 0;
    }
    if (cmd == "list") {
      auto text = read(doc, 64ULL << 20);
      check(text.starts_with("MTBHYBRID 9\n") ||
                text.starts_with("MTBHYBRID 9\r\n"),
            "expected V9");
      std::istringstream in(text);
      sm::HybridProjectSession s;
      check(sm::load_project(in, s), "invalid V9");
      auto emit = [](std::string path, std::string id, std::string hash) {
        std::replace(path.begin(), path.end(), '\\', '/');
        safe(path);
        check(hash.find_first_of("\t\r\n") == std::string::npos,
              "invalid fingerprint");
        std::cout << id << '\t' << path << '\t' << hash << '\n';
      };
      for (auto &a : s.assets().records())
        emit(a.relative_source, std::to_string(a.id), a.content_hash);
      for (auto &l : s.stage_config().layers)
        if (!l.path.empty())
          emit(mtb::path_utf8(fs::path(l.path)), "layer", "");
      for (auto &v : s.video_scenes().scenes())
        if (!v.thumbnail_relative_path.empty())
          emit(v.thumbnail_relative_path, "thumb", "");
      for (auto &c : s.media_timeline().clips()) {
        if (c.kind == sm::MediaClipKind::Subtitle)
          continue;
        auto a = s.assets().find(c.asset_id);
        check(a && ((c.kind == sm::MediaClipKind::Audio &&
                     a->kind == sm::AssetKind::Audio) ||
                    (c.kind == sm::MediaClipKind::Video &&
                     a->kind == sm::AssetKind::Video) ||
                    (c.kind == sm::MediaClipKind::Image &&
                     (a->kind == sm::AssetKind::Image ||
                      a->kind == sm::AssetKind::Background))),
              "timeline type mismatch");
      }
      return 0;
    }
    check(cmd == "commit" && argc == 6,
          "expected commit document destination key inventory");
    auto job = inventoryV9(doc, argv[3], argv[4]);
    std::map<std::string, size_t> index;
    for (size_t i = 0; i < job.inventory.size(); ++i)
      index.emplace(job.inventory[i].relativePath, i);
    auto list = read(argv[5], 64ULL << 20);
    std::istringstream stream(list);
    std::set<std::string> supplied;
    std::string line;
    while (std::getline(stream, line)) {
      auto pos = line.find('\t');
      check(pos == 64, "invalid inventory");
      auto digest = line.substr(0, pos), path = line.substr(pos + 1);
      safe(path);
      check(supplied.insert(path).second && supplied.size() <= 100000,
            "duplicate resource");
      if (index.contains(path)) {
        check(job.inventory[index.at(path)].sha256 == digest, "source drift");
        continue;
      }
      inspect(job.request.source / path);
      check(sha(job.request.source / path) == digest, "sidecar drift");
      auto id = "ext-" + std::to_string(job.inventory.size());
      job.inventory[index.at(doc.filename().string())].dependencies.push_back(
          id);
      index[path] = job.inventory.size();
      job.inventory.push_back({id,
                               path,
                               digest,
                               mtb::rc_plan::SourceKind::Data,
                               mtb::rc_plan::LicenceState::Approved,
                               true,
                               {}});
    }
    check(index.size() == supplied.size(), "incomplete inventory");
    Ledger ledger;
    Host host{ledger};
    auto r = commitV9(job, host);
    std::cout << r.seal << '\n';
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
