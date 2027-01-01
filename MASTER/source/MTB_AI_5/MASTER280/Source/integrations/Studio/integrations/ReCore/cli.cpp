// © 2026 MTBSTUDIOX
#include "v9.hpp"
#include <iostream>
using namespace mtb::recore;
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "help") {
      std::cout
          << "Authorised V9 projects in private, exclusive folders only.\n"
             "recore recreate DOCUMENT NEW_DIRECTORY PROJECT_KEY\n"
             "recore reedit DOCUMENT NEW_DIRECTORY PROJECT_KEY ASSET_ID "
             "REPLACEMENT [ASSET_ID REPLACEMENT ...]\n"
             "recore verify DIRECTORY RECEIPT_SHA256\n";
      return 0;
    }
    if (argc == 4 && std::string_view(argv[1]) == "verify") {
      check(verify({argv[2], argv[3]}), "revision does not match seal");
      std::cout << "Verified\n";
      return 0;
    }
    check(argc >= 5, "see recore help");
    std::string cmd = argv[1];
    check((cmd == "recreate" && argc == 5) ||
              (cmd == "reedit" && argc >= 7 && argc % 2 == 1),
          "see recore help");
    auto j = inventoryV9(argv[2], argv[3], argv[4]);
    if (cmd == "reedit") {
      j.request.scope = Scope::Selective;
      for (int i = 5; i < argc; i += 2) {
        check(std::string(argv[i]).find_first_not_of("0123456789") ==
                  std::string::npos,
              "numeric catalogue ID required");
        inspect(argv[i + 1]);
        check(fs::is_regular_file(argv[i + 1]), "replacement file required");
        j.request.selection.push_back(argv[i]);
        j.edits.push_back({argv[i], read(argv[i + 1], j.maxBuffer)});
      }
    }
    Ledger ledger;
    Host host{ledger};
    auto r = commitV9(j, host);
    std::cout << "Published " << r.root << "\nReceipt SHA-256 " << r.seal
              << '\n';
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "Stopped: " << e.what() << '\n';
    return 1;
  }
}
