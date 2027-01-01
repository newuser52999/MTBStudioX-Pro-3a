// © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#include "mtbx45.hpp"
#include "stage_play.hpp"
#include "stage_state.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace fs = std::filesystem;
using namespace mtb::stage;
void check(bool ok, const char *why) {
  if (!ok)
    throw std::runtime_error(why);
}
fs::path location() {
#ifdef _WIN32
  wchar_t p[32768];
  auto n = GetModuleFileNameW(nullptr, p, 32768);
  check(n && n < 32768, "path");
  return fs::path(p).parent_path();
#else
  return fs::read_symlink("/proc/self/exe").parent_path();
#endif
}
// Use the SDL2 runtime ABI so the same player works with system SDL on Linux.
#ifdef _WIN32
auto lib = LoadLibraryExW((location() / L"SDL2.dll").c_str(), nullptr,
                          LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                              LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
auto lib = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
#endif
template <class T> T sym(const char *name) {
#ifdef _WIN32
  auto p = GetProcAddress(lib, name);
#else
  auto p = dlsym(lib, name);
#endif
  check(p != nullptr, name);
  return reinterpret_cast<T>(p);
}
constexpr int W = 640, H = 360;
using RGB = std::uint32_t;
using V = void *;
struct Screen {
  std::vector<RGB> px = std::vector<RGB>(W * H);
  void rect(double x, double y, double w, double h, RGB color) {
    auto bound = [](double v, int limit) {
      return int(std::clamp(v, 0., double(limit)));
    };
    int left = bound(x, W), right = bound(x + w, W);
    if (right <= left)
      return;
    for (int j = bound(y, H); j < bound(y + h, H); ++j)
      std::fill(px.begin() + j * W + left, px.begin() + j * W + right, color);
  }
  void draw(const StagePlay &g) {
    auto p = g.player();
    double cam = std::clamp(p.x - 230., 0., g.world_w() - W);
    double cy = p.y - 218.;
    for (int j = 0; j < H; ++j)
      rect(0, j, W, 1, 0xff112641u + 0x010101u * (j / 5));
    for (int j = -26; j <= 26; ++j) {
      auto r = std::sqrt(676 - j * j);
      rect(486 - r, 78 + j, 2 * r, 1, 0xffffcb87);
    }
    for (int k = 1; k <= 3; ++k)
      for (int i = 0; i < W; ++i) {
        double x = i + cam * .11 * k;
        double y = 123 + 34 * k + 22 * std::sin(x * .017 + k * 5) +
                   13 * std::cos(x * .036 + k);
        rect(i, y, 1, H, 0xff385278u - 0x0c1015u * k);
      }
    constexpr RGB colors[] = {0xff60d3b0, 0xfff8e078, 0xffcf9463,
                              0xff80c9fc, 0xffb68ae3, 0xffff5765};
    for (auto &o : g.stage().objects())
      if (o.enabled && o.visual.visible) {
        auto b = o.visual.bounds;
        double x = b.x - cam, y = b.y - cy;
        rect(x, y, b.width, b.height, 0xff162436);
        rect(x, y, b.width, std::min(b.height, 6.), colors[unsigned(o.kind)]);
        if (o.kind == ObjectKind::Static)
          rect(x + 2, y + 7, b.width - 4, b.height - 7, 0xff213449);
      }
    rect(g.goal_x() - cam, 100, 3, 170, 0xfffaf6ed);
    rect(g.goal_x() - cam, 100, 30, 16, g.won() ? 0xff64edad : 0xfff49b6d);
    int x = int(p.x - cam);
    rect(x + 2, 235, 20, 22, 0xffef865a);
    rect(x + 4, 218, 17, 17, 0xfffff3d2);
    rect(x + 10, 223, 12, 6, 0xff19293c);
    rect(x + 1, 257, 8, 9, 0xff10182e);
    rect(x + 15, 257, 8, 9, 0xff10182e);
    rect(20, 18, 600, 4, 0xff172137);
    rect(20, 18, 600 * std::clamp(p.x / std::max(1., g.goal_x()), 0., 1.), 4,
         0xff71ead7);
  }
};
int main(int argc, char **argv) try {
  bool test = argc == 2 && std::string_view(argv[1]) == "--test";
  auto root = location() / "Data";
  std::ifstream in(root / "level.stage", std::ios::binary);
  InteractiveStage objects;
  StageCheckpointSystem points;
  StagePlay game;
  check(load_stage_state(in, objects, points) && game.load(objects, points),
        "invalid saved level");
  std::vector<std::unique_ptr<mtb::physics45::Runtime>> worlds;
  if (fs::exists(root / "Physics"))
    for (auto const &f : fs::directory_iterator(root / "Physics")) {
      check(!f.is_symlink() && f.path().extension() == ".mtbxstate" &&
                f.file_size() <= (128ull << 20) && worlds.size() < 16,
            "physics data");
      std::ifstream s(f.path(), std::ios::binary);
      std::string data(std::istreambuf_iterator<char>(s), {});
      auto w = std::make_unique<mtb::physics45::Runtime>();
      check(w->recover(data), "checkpoint");
      worlds.push_back(std::move(w));
    }
  check(lib != nullptr, "SDL2 runtime missing");
  sym<void (*)()>("SDL_SetMainReady")();
  check(!sym<int (*)(unsigned)>("SDL_Init")(32), "video initialization");
  V win = sym<V (*)(const char *, int, int, int, int, unsigned)>(
      "SDL_CreateWindow")("MTBSTUDIOX   |   Arrows / Space / X / S / H / R",
                          0x2fff0000, 0x2fff0000, 1280, 720, 36);
  check(win, "window");
  V render = sym<V (*)(V, int, unsigned)>("SDL_CreateRenderer")(win, -1, 0);
  check(render, "renderer");
  V tex = sym<V (*)(V, unsigned, int, int, int)>("SDL_CreateTexture")(
      render, 0x16362004, 1, W, H);
  check(tex, "texture");
  auto poll = sym<int (*)(V)>("SDL_PollEvent");
  auto keys = sym<const unsigned char *(*)(int *)>("SDL_GetKeyboardState");
  auto upload =
      sym<int (*)(V, const void *, const void *, int)>("SDL_UpdateTexture");
  auto copy = sym<int (*)(V, V, const void *, const void *)>("SDL_RenderCopy");
  auto present = sym<void (*)(V)>("SDL_RenderPresent");
  Screen screen;
  bool run = true;
  unsigned frame = 0;
  double start = game.player().x;
  using Clock = std::chrono::steady_clock;
  auto next = Clock::now();
  while (run) {
    alignas(16) unsigned event[32] = {};
    while (poll(event))
      if (event[0] == 256)
        run = false;
    int n = 0;
    auto k = keys(&n);
    check(k && n > 80, "keyboard");
    if (k[41])
      break;
    if (k[21])
      check(game.restart(), "restart");
    PlayInput input{double(k[79]) - k[80], bool(k[44]), bool(k[27]),
                    bool(k[22]), bool(k[11])};
    if (test)
      input = {1., frame == 18};
    check(game.update(1. / 60, input), "stage tick");
    for (auto &w : worlds)
      check(w->advance(w->stats().frame + 1, 16666667), "physics tick");
    screen.draw(game);
    check(!upload(tex, nullptr, screen.px.data(), W * 4) &&
              !copy(render, tex, nullptr, nullptr),
          "draw");
    present(render);
    ++frame;
    if (test) {
      if (frame == 60)
        break;
    } else {
      next += std::chrono::nanoseconds(16666667);
      std::this_thread::sleep_until(next);
      if (Clock::now() - next > std::chrono::milliseconds(100))
        next = Clock::now();
    }
  }
  sym<void (*)(V)>("SDL_DestroyTexture")(tex);
  sym<void (*)(V)>("SDL_DestroyRenderer")(render);
  sym<void (*)(V)>("SDL_DestroyWindow")(win);
  sym<void (*)()>("SDL_Quit")();
  if (test) {
    check(frame == 60, "incomplete test");
    std::cout << "frames=" << frame << " objects=" << objects.size()
              << " worlds=" << worlds.size()
              << " dx=" << game.player().x - start << "\n";
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 2;
}
