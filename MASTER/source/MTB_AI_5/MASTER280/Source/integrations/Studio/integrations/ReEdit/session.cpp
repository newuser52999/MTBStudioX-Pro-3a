// © 2026 MTBSTUDIOX. Apply explicit changes to an isolated V9 session.
#include "v9.hpp"
#include <AssetCore/core.hpp>
#include <hybrid_project_persistence.hpp>
#include <iomanip>
#include <iostream>
#include <sstream>
using namespace mtb::recore;
namespace sm = mtb::sim_make;
int main(int argc, char **argv) {
  try {
    check(argc == 4, "document, change list and new file required");
    fs::path doc = argv[1], changes = argv[2], out = argv[3];
    inspect(doc);
    inspect(changes);
    auto contents = read(doc, 64 << 20);
    check(contents.starts_with("MTBHYBRID 9\n") ||
              contents.starts_with("MTBHYBRID 9\r\n"),
          "V9 required");
    sm::HybridProjectSession session;
    std::istringstream input(contents), commands(read(changes, 1 << 20));
    check(sm::load_project(input, session), "V9 load");
    std::string line;
    while (std::getline(commands, line)) {
      std::istringstream in(line);
      std::string op;
      uint64_t id = 0, a = 0, b = 0;
      check(bool(in >> op >> id), "invalid operation");
      bool ok = false;
      if (op == "asset") {
        auto record = session.assets().find(id);
        check(record != nullptr, "asset");
        auto path = record->relative_source;
        std::replace(path.begin(), path.end(), '\\', '/');
        safe(path);
        check(path != "MTBProp-" + std::to_string(id) + "/model.glb",
              "managed prop requires a new recipe ID");
        auto file = doc.parent_path() / path;
        inspect(file);
        ok = session.assets().set_import_result(id, record->state,
                                                "sha256:" + sha(file));
      } else if (op == "clip_move") {
        in >> a;
        ok = session.move_media_clip(id, a);
      } else if (op == "clip_trim") {
        in >> a >> b;
        const auto &clips = session.media_timeline().clips();
        auto clip = std::find_if(clips.begin(),clips.end(),[id](auto &v){return v.id==id;});
        check(clip!=clips.end(),"clip missing");
        ok = session.trim_media_clip(id,clip->start_ms,a,b);
      } else if (op == "scene_move") {
        in >> a;
        ok = session.video_scenes().move(id, a);
      } else if (op == "scene_trim") {
        in >> a >> b;
        ok = session.video_scenes().trim_source(id, a, b);
      } else if (op == "dialogue" || op == "scene_name") {
        std::string value;
        in >> std::quoted(value);
        if (op == "scene_name")
          ok = session.video_scenes().rename(id, value);
        else {
          auto cue = session.dialogue().find(id);
          check(cue != nullptr, "dialogue");
          auto edited = *cue;
          edited.text = value;
          ok = session.dialogue().update(edited);
        }
      } else if (op == "bone") {
        auto sk = session.character_skeleton(id);
        check(sk != nullptr, "skeleton");
        auto bones = sk->bones();
        in >> a;
        auto &t = bones.at(a).translation;
        in >> t.x >> t.y >> t.z;
        ok = session.restore_character_skeleton(id, bones);
      } else if (op == "layer" || op == "camera") {
        auto stage = session.stage_config();
        if (op == "camera") {
          check(!id, "camera ID");
          in >> stage.camera_x >> stage.camera_y >> stage.zoom;
        } else {
          auto &l = stage.layers.at(id);
          in >> l.x >> l.y >> l.depth;
        }
        ok = session.restore_stage_config(stage);
      }
      check(ok && !in.fail(), "edit rejected: " + op);
      in >> std::ws;
      check(in.eof(), "extra arguments");
    }
    std::ostringstream data;
    check(sm::save_project(data, session), "V9 write");
    sm::HybridProjectSession again;
    std::istringstream verifyIn(data.str());
    check(sm::load_project(verifyIn, again), "V9 reopen");
    check(again.assets().records().size() ==
                  session.assets().records().size() &&
              again.ai().sources().size() == session.ai().sources().size(),
          "changed inventory");
    check(fs::symlink_status(out).type() == fs::file_type::not_found,
          "output occupied");
    mtb::asset_core::write_new(out, data.str());
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
