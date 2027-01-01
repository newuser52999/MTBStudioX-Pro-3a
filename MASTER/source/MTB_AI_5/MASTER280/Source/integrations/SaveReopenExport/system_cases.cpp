// © 2026 MTBSTUDIOX
#include "generators.hpp"
#include "history.hpp"
#include <iostream>
#include <random>
#ifdef __linux__
#include <sys/wait.h>
#endif
using namespace mtb;
using namespace mtb::save;
using R = mtb::save::Result;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace sm = mtb::sim_make;
namespace ac = mtb::asset_core;
#define REQUIRE(condition)                                                     \
  do {                                                                         \
    if (!(condition))                                                          \
      throw std::runtime_error("line " + std::to_string(__LINE__) +            \
                               " " #condition);                                \
  } while (0)
static std::string get(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in);
  return {std::istreambuf_iterator<char>(in), {}};
}
static void put(const fs::path &path, const std::string &data) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << data;
  out.close();
  REQUIRE(out);
}
static void change(const fs::path &p) {
  auto s = get(p);
  REQUIRE(!s.empty());
  s[s.size() / 2] ^= 1;
  put(p, s);
}
static void run(int n, const fs::path &base) {
  auto root = base / "source", primary = root / "game.mtb", out = base / "new",
       file = out / "game.mtb", media = root / "Assets/a.obj";
  auto autosave = root / "game.mtb.autosave.mtbx";
  auto engine = std::make_unique<Engine>(), other = std::make_unique<Engine>();
  auto &live = *engine;
  auto &reader = *other;
  sm::ProjectSetup setup;
  setup.project_name = "System";
  REQUIRE(live.create_project(setup));
  live.set_project_asset_root(root);
  const std::string original(History::block + 13, 'a');
  put(media, original);
  auto asset = [&](unsigned id, std::string path, std::string hash = "") {
    return live.project().add_asset({id, setup.engine, sm::AssetKind::Building,
                                     "Object" + std::to_string(id), path, hash,
                                     sm::AssetState::Imported});
  };
  REQUIRE(asset(1, "Assets/a.obj") && live.save_project_file(primary));
  auto before = get(primary);
  auto edit = [&](std::string label) {
    REQUIRE(live.rename_project_asset(1, label));
  };
  auto label = [&]() {
    auto a = reader.project().assets().find(1);
    REQUIRE(a);
    return a->logical_name;
  };
  History history(base / "history");
  Control c;
  Stats stats;
  auto record = [&](std::string name) {
    Control q;
    return history.checkpoint(live, name, q, stats);
  };
  auto restore = [&](std::string name) {
    Control q;
    return history.restore(name, out, q);
  };
  auto good = [&]() { REQUIRE(record("good") == R::Ok); };
  auto index = base / "history/v-good.idx";
  auto restored = out / "Project.mtb";
  auto requireCopy = [&] {
    REQUIRE(reader.load_project_file(restored) &&
            get(out / "Assets/a.obj") == original);
  };
  Schedule schedule;
  auto t = Schedule::Time{};
  REQUIRE(schedule.configure(1s));
  schedule.changed(t);
  switch (n) {
  case 1:
    REQUIRE(before.find("MTBHYBRID 9\n") == 0 &&
            reader.load_project_file(primary));
    break;
  case 2:
    REQUIRE(manual(reader, file, c) == R::Invalid && !fs::exists(file));
    break;
  case 3:
    REQUIRE(manual(live, file, c, 21) == R::Invalid && !fs::exists(file));
    break;
  case 4:
    REQUIRE(manual(live, primary, c) == R::Ok && c.reused == original.size() &&
            c.bytes == 0 && get(primary) == before);
    break;
  case 5:
    REQUIRE(!asset(1, "Assets/a.obj") &&
            live.project().assets().records().size() == 1);
    break;
  case 6:
    edit("New");
    REQUIRE(manual(live, primary, c) == R::Ok && c.published &&
            reader.load_project_file(primary) && label() == "New" &&
            get(root / "game.mtb.bak1") == before);
    break;
  case 7:
    c.exclusive = true;
    REQUIRE(manual(live, file, c) == R::Ok && c.phase == Phase::Complete &&
            c.total == original.size() && c.bytes == c.total.load() &&
            reader.load_project_file(file));
    break;
  case 8:
    c.exclusive = true;
    put(file, "untouched");
    REQUIRE(manual(live, file, c) == R::Exists && get(file) == "untouched" &&
            !fs::exists(out / "Assets/a.obj"));
    break;
  case 9:
    put(out / "Assets/a.obj", "else");
    REQUIRE(manual(live, file, c) == R::Exists &&
            get(out / "Assets/a.obj") == "else" && !fs::exists(file));
    break;
  case 10:
    put(out / "Assets/a.obj", original);
    REQUIRE(manual(live, file, c) == R::Ok && c.reused == original.size() &&
            c.bytes == 0);
    break;
  case 11:
    c.reserve = std::uintmax_t(-1);
    REQUIRE(manual(live, file, c) == R::NoSpace && !fs::exists(file) &&
            get(primary) == before);
    break;
  case 12: {
    sm::project_file_detail::ProjectWriteGuard guard(primary);
    REQUIRE(guard.acquired() && manual(live, primary, c) == R::Busy &&
            get(primary) == before);
    break;
  }
  case 13:
    REQUIRE(c.cancel() && manual(live, file, c) == R::Cancelled &&
            !fs::exists(file));
    break;
  case 14:
    c.observer = [](Control &x) noexcept {
      if (x.bytes >= 65536)
        x.cancel();
    };
    REQUIRE(manual(live, file, c) == R::Cancelled && c.bytes == 65536 &&
            !fs::exists(out / "Assets/a.obj") && !fs::exists(file));
    break;
  case 15:
    c.observer = [](Control &x) noexcept {
      if (x.phase == Phase::Committing)
        x.cancel();
    };
    REQUIRE(manual(live, file, c) == R::Ok && c.published &&
            reader.load_project_file(file) && !c.cancel());
    break;
  case 16:
    REQUIRE(!schedule.configure(-1ms) && !schedule.configure(25h) &&
            !schedule.configure(1s, 21) && schedule.configure(0ms) &&
            schedule.tick(live, primary, t + 48h) == R::NotDue);
    break;
  case 17:
    REQUIRE(schedule.tick(live, primary, t + 999ms) == R::NotDue &&
            schedule.tick(live, primary, t + 1s) == R::Ok &&
            schedule.finish(true) == R::Ok && !schedule.dirty() &&
            fs::exists(autosave));
    break;
  case 18:
    REQUIRE(schedule.tick(live, primary, t + 1s) == R::Ok &&
            schedule.tick(live, primary, t + 2s) == R::Busy &&
            !schedule.configure(3s) && schedule.finish(true) == R::Ok);
    break;
  case 19:
    REQUIRE(schedule.tick(live, primary, t + 1s) == R::Ok);
    edit("second");
    schedule.changed(t + 1500ms);
    REQUIRE(schedule.finish(true) == R::Ok && schedule.dirty() &&
            reader.load_project_file(autosave) && label() == "Object1" &&
            schedule.tick(live, primary, t + 2s) == R::Ok &&
            schedule.finish(true) == R::Ok &&
            reader.load_project_file(autosave) && label() == "second");
    break;
  case 20:
    REQUIRE(schedule.configure(1s, 3, std::uintmax_t(-1)) &&
            schedule.tick(live, primary, t + 1s) == R::Ok &&
            schedule.finish(true) == R::NoSpace && schedule.dirty() &&
            !fs::exists(autosave));
    break;
  case 21:
    good();
    REQUIRE(record("good") == R::Unchanged && stats.stored == 0 &&
            stats.reused == stats.blocks);
    break;
  case 22:
    good();
    edit("updated");
    REQUIRE(record("revision") == R::Ok && stats.reused == 2 &&
            stats.blocks == 3 && restore("revision") == R::Ok);
    requireCopy();
    REQUIRE(label() == "updated");
    break;
  case 23:
    good();
    {
      auto modified = original;
      modified.back() = 'b';
      put(media, modified);
      REQUIRE(record("change") == R::Ok && stats.reused == 2 &&
              stats.blocks == 3 && restore("change") == R::Ok &&
              get(out / "Assets/a.obj") == modified);
    }
    break;
  case 24:
    good();
    REQUIRE(stats.stored < stats.logical / 4 && stats.compressed > 0 &&
            restore("good") == R::Ok);
    requireCopy();
    break;
  case 25: {
    std::mt19937 rng(19);
    std::string noise(History::block, 0);
    for (char &ch : noise)
      ch = char(rng());
    put(media, noise);
    good();
    REQUIRE(stats.compressed < stats.blocks && restore("good") == R::Ok &&
            get(out / "Assets/a.obj") == noise);
    break;
  }
  case 26:
    good();
    edit("later");
    REQUIRE(record("later") == R::Ok &&
            history.list() == std::vector<std::string>({"good", "later"}) &&
            restore("good") == R::Ok);
    requireCopy();
    REQUIRE(label() == "Object1");
    break;
  case 27:
    good();
    edit("changed");
    REQUIRE(record("good") == R::Exists && restore("good") == R::Ok);
    requireCopy();
    REQUIRE(label() == "Object1");
    break;
  case 28:
    for (auto name : {"", "../evil", "space label", "BAD", "a.b"})
      REQUIRE(record(name) == R::Invalid);
    REQUIRE(record(std::string(65, 'x')) == R::Invalid &&
            !fs::exists(history.directory));
    break;
  case 29:
    for (int i = 0; i < 24; ++i) {
      edit("v" + std::to_string(i));
      REQUIRE(live.save_project_file(primary, 20));
    }
    REQUIRE(reader.load_project_file(root / "game.mtb.bak20") &&
            label() == "v3" && !fs::exists(root / "game.mtb.bak21"));
    break;
  case 30:
    good();
    fs::rename(root, base / "gone");
    REQUIRE(restore("good") == R::Ok);
    requireCopy();
    break;
  case 31:
    good();
    put(primary, "damaged");
    put(media, "lost");
    REQUIRE(restore("good") == R::Ok && get(primary) == "damaged" &&
            get(media) == "lost");
    requireCopy();
    break;
  case 32:
    good();
    edit("recent");
    REQUIRE(record("recent") == R::Ok);
    change(history.directory / "v-recent.idx");
    {
      std::string chosen;
      REQUIRE(history.recover({"recent", "good"}, out, chosen) == R::Ok &&
              chosen == "good");
      requireCopy();
    }
    break;
  case 33:
  case 34: {
#ifdef __linux__
    auto pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
      if (n == 33)
        c.observer = [](Control &x) noexcept {
          if (x.phase == Phase::Copying)
            _exit(73);
        };
      else
        c.observer = [](Control &x) noexcept {
          if (x.phase == Phase::Committing)
            _exit(73);
        };
      history.checkpoint(live, "good", c, stats);
      _exit(74);
    }
    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
            WEXITSTATUS(status) == 73);
    REQUIRE(!fs::exists(index) && history.list().empty() &&
            get(primary) == before);
    good();
    REQUIRE(stats.reused > 0 && restore("good") == R::Ok);
    requireCopy();
#elif defined(_WIN32)
    // Create the child with a private working directory. It only opens the
    // prepared test fixture there, and leaves through ExitProcess in the
    // checkpoint observer before normal C++ destructor cleanup.
    std::wstring exe(32768, L'\0');
    DWORD len=GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
    REQUIRE(len&&len<exe.size());
    exe.resize(len);
    std::wstring command=L"\""+exe+L"\" --crash-test "+std::to_wstring(n);
    STARTUPINFOW start{};
    start.cb=sizeof(start);
    PROCESS_INFORMATION child{};
    REQUIRE(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,
                           0,nullptr,base.c_str(),&start,&child));
    CloseHandle(child.hThread);
    DWORD status=0;
    const auto wait=WaitForSingleObject(child.hProcess,120000);
    if(wait==WAIT_TIMEOUT)TerminateProcess(child.hProcess,75);
    const bool observed=GetExitCodeProcess(child.hProcess,&status)!=0;
    CloseHandle(child.hProcess);
    REQUIRE(wait==WAIT_OBJECT_0&&observed&&status==73);
    REQUIRE(!fs::exists(index)&&history.list().empty()&&get(primary)==before);
    good();
    REQUIRE(stats.reused>0&&restore("good")==R::Ok);
    requireCopy();
#else
    throw std::runtime_error("Unsupported process test host");
#endif
    break;
  }
  case 35:
    good();
    put(out / "keep", "untouched");
    REQUIRE(restore("good") == R::Exists && get(out / "keep") == "untouched");
    break;
  case 36:
    good();
    change(index);
    REQUIRE(restore("good") == R::Invalid && !fs::exists(out));
    break;
  case 37: {
    good();
    // A bit in the middle of a DEFLATE stream can change the encoding
    // without changing its decoded bytes. Corrupt the zlib trailer or
    // the raw payload instead, for every object regardless of file order.
    bool raw = false, compressed = false;
    for (const auto &entry : fs::directory_iterator(history.directory / "objects")) {
      const auto obj = entry.path();
      auto bytes = get(obj);
      REQUIRE(bytes.size() > 1);
      raw |= bytes.front() == 'R';
      compressed |= bytes.front() == 'Z';
      REQUIRE(bytes.front() == 'R' || bytes.front() == 'Z');
      auto damaged = bytes;
      damaged.back() ^= 1;
      put(obj, damaged);
      REQUIRE(restore("good") == R::Invalid && !fs::exists(out));
      REQUIRE(record("new") == R::Invalid);
      put(obj, bytes);
    }
    REQUIRE(raw && compressed);
    REQUIRE(restore("good") == R::Ok);
    requireCopy();
    break;
  }
  case 38:
    good();
    {
      auto obj = fs::directory_iterator(history.directory / "objects")->path();
      fs::remove(obj);
      REQUIRE(restore("good") == R::Invalid && record("repair") == R::Ok &&
              restore("good") == R::Ok);
      requireCopy();
    }
    break;
  case 39:
    good();
    {
      auto obj = fs::directory_iterator(history.directory / "objects")->path();
      put(obj, std::string(History::block + 2, '?'));
      REQUIRE(restore("good") == R::Invalid && !fs::exists(out) &&
              !fs::exists(base / "new.restore-partial"));
    }
    break;
  case 40:
    good();
    c.observer = [](Control &x) noexcept {
      if (x.bytes)
        x.cancel();
    };
    REQUIRE(history.restore("good", out, c) == R::Cancelled &&
            !fs::exists(out) && !fs::exists(base / "new.restore-partial"));
    break;
  case 41:
  case 42:
  case 43:
  case 44: {
    REQUIRE(live.project().configure_ai(sm::AiProvider::Local, true, false));
    unsigned count = 0;
    for (unsigned studio = 0; studio < 5; ++studio)
      for (unsigned gen = (n - 41) * 2; gen < (n - 40) * 2; ++gen)
        for (unsigned mode = 0; mode < 3; ++mode) {
          auto path = "delivery/" + std::to_string(++count) + ".obj";
          put(root / path, "o Asset\nv 0 0 0\n");
          Delivery batch{
              ac::Studio(studio), ac::Consumer(gen), ac::Mode(mode), {path}};
          REQUIRE(register_output(live.project(), root, batch) &&
                  register_output(live.project(), root, batch));
        }
    good();
    REQUIRE(restore("good") == R::Ok);
    requireCopy();
    REQUIRE(reader.project().assets().records().size() == 31 &&
            stats.reused >= 29);
    break;
  }
  case 45:
    put(root / "VerifiedWeights/creative-v2.bin", "unchanged");
    put(root / "learn.jsonl", "saved");
    good();
    REQUIRE(restore("good") == R::Ok && !fs::exists(out / "VerifiedWeights") &&
            !fs::exists(out / "learn.jsonl") &&
            get(root / "VerifiedWeights/creative-v2.bin") == "unchanged");
    break;
  case 46:
    put(root / "VerifiedWeights/specialists-v2.bin", "private");
    REQUIRE(asset(9, "VerifiedWeights/specialists-v2.bin") &&
            record("leak") == R::Invalid && !fs::exists(history.directory));
    break;
  case 47: {
    auto bytes = 64u * 1024 * 1024 + 39;
    fs::resize_file(media, bytes);
    good();
    REQUIRE(
        stats.logical >= bytes && stats.stored < 100000 &&
        restore("good") == R::Ok &&
        sm::project_file_detail::identical_files(media, out / "Assets/a.obj"));
    std::cout << "logical=" << stats.logical << " stored=" << stats.stored
              << " reused=" << stats.reused << '\n';
    break;
  }
  case 48:
    c.maxCopy = original.size() - 1;
    REQUIRE(manual(live, file, c) == R::NoSpace && !fs::exists(file) &&
            !fs::exists(out / "Assets/a.obj"));
    break;
  case 49:
    for (int i = 0; i < 50; ++i) {
      edit("edit" + std::to_string(i));
      REQUIRE(record("rev_" + std::to_string(i)) == R::Ok);
      if (i)
        REQUIRE(stats.reused == 2);
    }
    REQUIRE(history.list().size() == 50 && restore("rev_49") == R::Ok);
    requireCopy();
    REQUIRE(label() == "edit49");
    break;
  case 50:
    edit("latest");
    REQUIRE(manual(live, primary, c) == R::Ok &&
            reader.load_project_file(primary));
    good();
    fs::rename(root, base / "offline");
    REQUIRE(restore("good") == R::Ok);
    requireCopy();
    REQUIRE(label() == "latest" && reader.rename_project_asset(1, "edited") &&
            reader.save_project_file(restored) &&
            export_project(reader, base / "portable") == R::Ok &&
            live.load_project_file(base / "portable/Project.mtb") &&
            live.project().assets().find(1)->logical_name == "edited");
    break;
  default:
    throw std::invalid_argument("checkpoint");
  }
}
int main(int argc, char **argv) {
#ifdef _WIN32
  if(argc==3&&std::string(argv[1])=="--crash-test"){
    auto base=fs::current_path();
    if(base.filename().wstring().rfind(L"mtb-sys",0)!=0)return 74;
    auto engine=std::make_unique<Engine>();
    if(!engine->load_project_file(base/"source/game.mtb"))return 74;
    Control c;Stats stats;
    if(std::string(argv[2])=="33")c.observer=[](Control& x)noexcept{
       if(x.phase==Phase::Copying)ExitProcess(73);
    };
    else if(std::string(argv[2])=="34")c.observer=[](Control& x)noexcept{
       if(x.phase==Phase::Committing)ExitProcess(73);
    };
    else return 74;
    History(base/"history").checkpoint(*engine,"good",c,stats);
    return 74;
  }
#endif
  int first = argc == 2 ? std::stoi(argv[1]) : 1, last = argc == 2 ? first : 50,
      failures = 0;
  for (int n = first; n <= last; n++) {
    auto dir =
        fs::temp_directory_path() /
        ("mtb-sys" + std::to_string(n) + "-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(fs::create_directory(dir));
    try {
      run(n, dir);
      std::cout << "V" << n << " PASS" << std::endl;
    } catch (const std::exception &e) {
      ++failures;
      std::cerr << "V" << n << " FAIL " << e.what() << std::endl;
    }
    fs::remove_all(dir);
  }
  return failures ? 1 : 0;
}
