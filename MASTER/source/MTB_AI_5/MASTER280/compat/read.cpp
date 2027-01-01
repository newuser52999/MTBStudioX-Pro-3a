// © 2026 MTBSTUDIOX. Build this against the target reader independently.
#include "hybrid_engine.hpp"
#include <filesystem>
#include <iostream>
#include <memory>
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {
  if (argc != 2)
    return 2;
  auto e = std::make_unique<mtb::hybrid::HybridEngine>();
  auto p = std::filesystem::absolute(argv[1]);
  if (!e->load_project_file(p) || !e->project().open())
    return 3;
  auto records = e->project().assets().records().size();
  if (!records)
    return 4;
  std::cout << "External reader reopened " << records << " asset records\n";
  return 0;
} catch (...) {
  return 5;
}
