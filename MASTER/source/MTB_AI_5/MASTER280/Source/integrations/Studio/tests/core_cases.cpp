#include "../baseline/v2/clone_provider.hpp"
#include "support.hpp"
#include <atomic>
#include <future>
#include <type_traits>
using namespace mtb::recore;
static void test(int n, const fs::path &base) {
  Ledger ledger;
  Host host{ledger};
  Job j;
  auto &q = j.request;
  auto src = base / "source";
  auto dst = base / "output";
  fs::create_directory(src);
  q.source = src;
  q.destination = dst;
  j.sourceId = "original";
  j.targetId = "copy";
  j.revision = "r9";
  auto add = [&](std::string id, std::string bytes,
                 std::vector<std::string> deps = {}) {
    auto path = id + ".dat";
    write(src / path, bytes);
    j.inventory.push_back({id, path, sha(src / path),
                           mtb::rc_plan::SourceKind::Asset,
                           mtb::rc_plan::LicenceState::Approved, true, deps});
  };
  add("mesh", "abc", {"texture"});
  add("texture", "tex");
  add("scene", "scene", {"texture"});
  auto sel = [&] {
    q.scope = Scope::Selective;
    q.selection = {"mesh"};
  };
  auto edit = [&] {
    sel();
    j.edits = {{"mesh", "edited"}};
  };
  auto go = [&]() {
    auto rev = commit(j, host);
    T(verify(rev));
    return rev;
  };
  auto blocked = [&] {
    reject([&] { commit(j, host); });
    T(!fs::exists(dst));
  };
  auto output = [&] { return read(dst / "mesh.dat", 100); };
  auto assist = [](Route, std::string_view, std::string_view a,
                   std::string_view b) {
    return std::string(a) + "+" + std::string(b);
  };
  switch (n) {
  case 1:
    T(sha(src / "mesh.dat") ==
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    break;
  case 2: {
    static_assert(!std::is_same_v<Mode, mtb::rc_plan::Mode>);
    T(mtb::clone::route({mtb::clone::Mode::Local, true, false, false, false}) ==
      mtb::clone::Provider::native);
    T(preview(j).files.mode == mtb::rc_plan::Mode::ReCreateFull);
    sel();
    T(preview(j).files.mode == mtb::rc_plan::Mode::ReEditSelective);
    break;
  }
  case 3:
    j.inventory.push_back(j.inventory.at(1));
    blocked();
    break;
  case 4: {
    fs::create_directory(src / "AI");
    write(src / "AI" / "weights.bin", "weight-sentinel");
    write(src / "AI" / "learning.db", "learn-sentinel");
    auto w = sha(src / "AI" / "weights.bin"),
         l = sha(src / "AI" / "learning.db");
    go();
    T(!fs::exists(dst / "AI") && w == sha(src / "AI" / "weights.bin") &&
      l == sha(src / "AI" / "learning.db"));
    break;
  }
  case 5:
    fs::create_directory(dst);
    write(dst / "prior", "keep");
    reject([&] { commit(j, host); });
    T(read(dst / "prior", 12) == "keep");
    break;
  case 6:
    go();
    for (auto &a : j.inventory)
      T(sha(dst / a.relativePath) == a.sha256);
    break;
  case 7:
    sel();
    go();
    T(fs::exists(dst / "texture.dat") && !fs::exists(dst / "scene.dat"));
    break;
  case 8:
    q.scope = Scope::Selective;
    blocked();
    q.selection = {"absent"};
    blocked();
    break;
  case 9:
    q.selection = {"mesh"};
    blocked();
    q.scope = Scope::Selective;
    q.selection.push_back("mesh");
    blocked();
    break;
  case 10:
    j.targetId = "Original";
    blocked();
    break;
  case 11: {
    auto p = preview(j);
    std::reverse(j.inventory.begin(), j.inventory.end());
    T(p.keys == preview(j).keys && p.keys.at("mesh") == "copy/mesh");
    break;
  }
  case 12:
    j.inventory[1].dependencies = {"mesh"};
    sel();
    q.selection.push_back("scene");
    T(preview(j).keys.size() == 3);
    go();
    T(read(dst / "MTB_RECORE_LINKS", 2048)
          .find("copy/texture\ttexture.dat\t0\tcopy/mesh") !=
      std::string::npos);
    break;
  case 13:
    j.inventory[0].dependencies.push_back("lost");
    blocked();
    break;
  case 14:
    for (auto p : {"MESH.dat", "mesh.dat/sub", "MTB_CLONE_MANIFEST.txt",
                   "MTB_RECORE_LINKS", "MTB_RECORE_SHA256/evil"}) {
      j.inventory[2].relativePath = p;
      reject([&] { preview(j); });
    }
    break;
  case 15:
    for (auto p : {"../a", "/absolute", "Aux.txt", "Com1.obj", "a:ads", "a\\b",
                   "nul .png", "a./b", "a ", "x|z", "line\nbreak", "a//b"})
      reject([&] { safe(p); });
    break;
  case 16:
    edit();
    j.keepContext = true;
    go();
    T(output() == "edited" &&
      sha(dst / "scene.dat") == sha(src / "scene.dat") &&
      sha(dst / "texture.dat") == sha(src / "texture.dat"));
    break;
  case 17:
    edit();
    j.edits[0].id = "texture";
    blocked();
    break;
  case 18:
    j.inventory[0].sha256 = std::string(64, 'a');
    blocked();
    break;
  case 19:
    sel();
    j.inventory[1].licence = mtb::rc_plan::LicenceState::ReviewRequired;
    blocked();
    break;
  case 20:
    q.destination = src / "bad";
    reject([&] { commit(j, host); });
    T(!fs::exists(src / "bad"));
#ifndef _WIN32
    q.destination = dst;
    fs::create_symlink(src / "mesh.dat", src / "alias");
    j.inventory[0].relativePath = "alias";
    blocked();
#endif
    break;
  case 21: {
    edit();
    int calls = 0;
    host.localAI = [&](auto...) {
      calls++;
      return "ignored";
    };
    go();
    T(calls == 0 && output() == "edited");
    break;
  }
  case 22:
    edit();
    q.mode = Mode::AI;
    blocked();
    host.localAI = assist;
    host.validate = [](auto, auto) { return false; };
    blocked();
    host.validate = {};
    go();
    T(output() == "abc+edited");
    break;
  case 23:
    edit();
    q.mode = Mode::Hybrid;
    host.localAI = [](auto...) -> std::string {
      throw std::runtime_error("offline");
    };
    T(go().fallbacks == 1 && output() == "edited");
    break;
  case 24: {
    edit();
    q.mode = Mode::AI;
    q.online_provider = true;
    host.paid = true;
    int calls = 0;
    host.onlineAI = [&](auto...) {
      calls++;
      return "approved";
    };
    blocked();
    q.allow_online = true;
    blocked();
    T(calls == 0);
    host.approveCost = true;
    go();
    T(calls == 1 && output() == "approved");
    break;
  }
  case 25:
    edit();
    q.mode = Mode::Hybrid;
    host.localAI = assist;
    T(go().fallbacks == 0 && output() == "abc+edited");
    break;
  case 26:
    T(ledger.setCategoryLimit(mtb::resources::Category::CloneOperations, 1024));
    blocked();
    T(ledger.setCategoryLimit(mtb::resources::Category::CloneOperations, 0));
    go();
    T(ledger.snapshot().peakReservedBytes > 0);
    break;
  case 27: {
    j.workers = 1;
    auto first = go();
    j.workers = 4;
    q.destination = base / "parallel";
    auto second = go();
    T(first.seal == second.seal);
    break;
  }
  case 28:
    edit();
    host.device = Device::Radeon;
    host.accelerated = [](auto...) { return ""; };
    T(go().fallbacks == 1 && output() == "edited");
    q.destination = base / "accelerated";
    host.device = Device::NPU;
    host.accelerated = assist;
    T(go().fallbacks == 0 &&
      read(q.destination / "mesh.dat", 32) == "abc+edited");
    break;
  case 29: {
    std::stop_source stop;
    edit();
    q.mode = Mode::Hybrid;
    j.stop = stop.get_token();
    host.localAI = [&](auto...) {
      stop.request_stop();
      return "stop";
    };
    blocked();
    T(j.stop.stop_requested());
    break;
  }
  case 30: {
    std::atomic<int> success{};
    auto race = [&] {
      try {
        auto r = commit(j, host);
        if (verify(r))
          ++success;
      } catch (const std::exception &) {
      }
    };
    std::vector<std::future<void>> writers;
    for (int i = 0; i < 6; i++)
      writers.push_back(std::async(std::launch::async, race));
    for (auto &t : writers)
      t.get();
    T(success == 1 && output() == "abc");
    break;
  }
  case 34: {
    auto r = go();
    write(dst / "extra", "x");
    T(!verify(r));
    fs::remove(dst / "extra");
    T(verify(r));
    write(dst / "scene.dat", "damaged");
    T(!verify(r));
    break;
  }
  case 35: {
    History h;
    h.accept(go());
    q.destination = base / "rev2";
    edit();
    h.accept(go());
    T(h.move(-1).root == dst);
    T(h.move(1).root == q.destination);
    write(dst / "mesh.dat", "bad");
    reject([&] { h.move(-1); });
    T(h.current().root == q.destination);
    break;
  }
  case 36: {
    edit();
    q.mode = Mode::Hybrid;
    std::set<unsigned> seen;
    host.localAI = [&](Route r, auto, auto, auto) {
      unsigned key = unsigned(r.studio) * 48 + unsigned(r.profile) * 8 +
                     unsigned(r.engine);
      seen.insert(key);
      return std::to_string(key);
    };
    for (int i = 0; i < 240; i++) {
      j.route = {Studio(i / 48), Profile((i / 8) % 6), Engine(i % 8)};
      q.destination = base / std::to_string(i);
      go();
      T(read(q.destination / "mesh.dat", 32) == std::to_string(i));
    }
    T(seen.size() == 240);
    break;
  }
  case 37:
    j.route.engine = Engine(8);
    blocked();
    j.route.engine = Engine::Asset;
    j.route.studio = Studio(5);
    blocked();
    j.route.studio = Studio::Movie;
    j.route.profile = Profile(6);
    blocked();
    break;
  case 38: {
    j.inventory.clear();
    q.scope = Scope::Selective;
    q.selection = {"0"};
    auto hash = sha(src / "mesh.dat");
    for (int i = 0; i < 10000; i++) {
      auto id = std::to_string(i);
      j.inventory.push_back({id,
                             id + ".dat",
                             hash,
                             mtb::rc_plan::SourceKind::Asset,
                             mtb::rc_plan::LicenceState::Approved,
                             true,
                             {std::to_string((i + 1) % 10000)}});
    }
    auto p = preview(j);
    T(p.keys.size() == 10000 && p.files.items.size() == 10000);
    break;
  }
  case 39: {
    edit();
    q.mode = Mode::AI;
    host.localAI = [&](auto...) {
      write(src / "texture.dat", "external change");
      return "new";
    };
    blocked();
    T(read(src / "texture.dat", 99) == "external change");
    write(src / "texture.dat", "tex");
    host.localAI = [&](auto...) {
      fs::create_directory(dst);
      return "new";
    };
    reject([&] { commit(j, host); });
    T(fs::is_empty(dst));
    break;
  }
  default:
    throw std::runtime_error("unknown gate");
  }
  T(ledger.snapshot().activeReservations == 0 &&
    ledger.snapshot().reservedBytes == 0);
  T(read(src / "mesh.dat", 256) == "abc" &&
    read(src / "texture.dat", 256) == "tex" &&
    read(src / "scene.dat", 256) == "scene");
}
int main(int argc, char **argv) { return run(argc, argv, test); }
