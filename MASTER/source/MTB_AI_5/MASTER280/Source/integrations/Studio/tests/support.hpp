#pragma once
#include "core.hpp"
#include <chrono>
#include <iostream>
#include <random>
using namespace mtb::recore;
#define T(expr)                                                                \
  check(bool(expr),                                                            \
        std::string("failed at ") + std::to_string(__LINE__) + " " + #expr)
template <class Fn> void reject(Fn f) {
  bool threw = false;
  try {
    f();
  } catch (const std::exception &) {
    threw = true;
  }
  T(threw);
}
struct Temp {
  fs::path root =
      fs::temp_directory_path() /
      ("mtb_rc40_" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       "_" + std::to_string(std::random_device{}()));
  Temp() { T(fs::create_directory(root)); }
  ~Temp() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};
template <class Fn> int run(int argc, char **argv, Fn f) {
  try {
    T(argc == 2);
    Temp t;
    f(std::stoi(argv[1]), t.root);
    for (auto &entry : fs::directory_iterator(t.root))
      T(!entry.path().filename().string().starts_with(".mtb-recore-"));
    std::cout << "PASS V" << argv[1] << '\n';
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
