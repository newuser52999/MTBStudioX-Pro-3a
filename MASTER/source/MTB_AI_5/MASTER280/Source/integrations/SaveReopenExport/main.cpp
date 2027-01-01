// © 2026 MTBSTUDIOX
#include "preservation.hpp"
#include <iostream>
namespace fs = std::filesystem;
namespace {
using namespace mtb::save;
namespace files = mtb::hybrid::storage;

// Only the selected project's editor state and distribution notices travel.
// Keep the V9 catalogue and any sealed index byte-for-byte independent of these
// optional sidecars. Never enumerate the project or the adjacent AI profile.
class Companions {
  struct Entry {
    fs::path from, to;
    bool owned = false;
  };
  std::vector<Entry> entries;
public:
  Companions() = default;
  Companions(const Companions &) = delete;
  Companions &operator=(const Companions &) = delete;
  ~Companions() {
    for (const auto &item : entries) {
      if (!item.owned) continue;
      std::error_code ec;
      if (files::plain(item.to, false, false) &&
          detail::identical_files(item.from, item.to))
        fs::remove(item.to, ec);
    }
  }
  bool copy(const fs::path &src, const fs::path &dst) {
    if (!files::directories(src.parent_path()) ||
        !files::directories(dst.parent_path()))
      return false;
    auto plan = [&](fs::path from, fs::path to, std::uintmax_t limit,
                    bool settings = false) {
      if (fs::symlink_status(from).type() == fs::file_type::not_found)
        return !settings || fs::symlink_status(to).type() == fs::file_type::not_found;
      if (to == dst || !files::plain(from, false, false) ||
          fs::file_size(from) > limit || !files::plain(to, false, true))
        return false;
      if (fs::exists(to))
        return detail::identical_files(from, to);
      entries.push_back({from, to});
      return true;
    };
    if (!plan(detail::suffixed_path(src, ".editor.json"),
              detail::suffixed_path(dst, ".editor.json"), 1ull << 20, true))
      return false;
    for (auto name : {"Notices.txt", "License.txt"})
      if (!plan(src.parent_path() / name, dst.parent_path() / name, 128ull << 20))
        return false;
    for (auto &item : entries) {
      item.owned = fs::copy_file(item.from, item.to, fs::copy_options::none);
      if (!item.owned || !detail::identical_files(item.from, item.to))
        return false;
    }
    return true;
  }
  void commit() { entries.clear(); }
};

Result portable_copy(Engine &engine, const fs::path &source,
                     const fs::path &destination, bool exporting) {
  if (destination.empty() || !files::relative(destination.filename()))
    return Result::Invalid;
  auto target = fs::absolute(destination).lexically_normal();
  if (!files::directories(target.parent_path()) ||
      fs::symlink_status(target).type() != fs::file_type::not_found)
    return Result::Exists;
  fs::create_directories(target.parent_path());
  // Save As operations in one directory may share the same notice files.
  detail::ProjectWriteGuard sidecars(target.parent_path() / ".mtb-companions");
  if (!sidecars.acquired()) return Result::Busy;
  Companions companions;
  if (!exporting) {
    if (!companions.copy(source, target)) return Result::Invalid;
    Control ctrl;
    ctrl.exclusive = true;
    auto result = manual(engine, target, ctrl);
    if (result == Result::Ok || result == Result::DurabilityUncertain ||
        ctrl.published)
      companions.commit();
    return result;
  }

  // Keep the export private until all sidecars pass byte comparison.
  detail::ProjectWriteGuard guard(target);
  if (!guard.acquired()) return Result::Busy;
  auto work = detail::suffixed_path(target, ".partial");
  auto result = export_project(engine, work);
  if (result != Result::Ok) return result;
  if (!companions.copy(source, work / "Project.mtb")) return Result::Invalid;
  companions.commit();
  preserve::publish_directory(work, target);
  return Result::Ok;
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {
  using namespace mtb::save;
  auto help = []() {
    std::cerr
        << feature_name
        << "\n"
           "mtb_project verify FILE\nmtb_project export FILE NEW_DIRECTORY\n"
           "mtb_project save-as FILE NEW_FILE\nmtb_project checkpoint FILE "
           "STORE LABEL\n"
           "mtb_project list STORE\nmtb_project restore STORE LABEL "
           "NEW_DIRECTORY\n"
           "mtb_project recover STORE NEW_DIRECTORY LABEL [OLDER_LABEL ...]\n";
    return 2;
  };
  if (argc < 3)
    return help();
  auto op = fs::path(argv[1]);
  auto str = [&](int i) { return mtb::path_utf8(fs::path(argv[i])); };
  auto status = [](Result value) {
    if (value == Result::Ok || value == Result::Unchanged) {
      std::cout << (value == Result::Ok ? "Completed" : "Unchanged") << '\n';
      return 0;
    }
    if (value == Result::DurabilityUncertain)
      std::cerr << "Publication may have succeeded. Verify the destination "
                   "before retrying.\n";
    else
      std::cerr << "Operation refused or incomplete. Status " << int(value)
                << "\n";
    return 4;
  };
  Control ctrl;
  if (op == "list" && argc == 3) {
    for (auto &name : History(argv[2]).list())
      std::cout << name << '\n';
    return 0;
  }
  if (op == "restore" && argc == 5)
    return status(History(argv[2]).restore(str(3), argv[4], ctrl));
  if (op == "recover" && argc >= 5) {
    std::vector<std::string> order;
    for (int i = 4; i < argc; ++i)
      order.push_back(str(i));
    std::string chosen;
    auto result = History(argv[2]).recover(order, argv[3], chosen);
    if (result == Result::Ok)
      std::cout << "Recovered " << chosen << '\n';
    return status(result);
  }
  if (!((argc == 3 && op == "verify") ||
        (argc == 4 && (op == "save-as" || op == "export")) ||
        (argc == 5 && op == "checkpoint")))
    return help();
  auto engine = std::make_unique<Engine>();
  if (!engine->load_project_file(fs::absolute(argv[2]))) {
    std::cerr << "Cannot reopen with required media.\n";
    return 3;
  }
  std::cout << "Reopened " << engine->project().setup().project_name << " with "
            << engine->project().assets().records().size()
            << " asset records.\n";
  if (op == "save-as" || op == "export")
    return status(portable_copy(*engine, fs::absolute(argv[2]).lexically_normal(),
                                argv[3], op == "export"));
  if (op == "checkpoint") {
    Stats stats;
    auto r = History(argv[3]).checkpoint(*engine, str(4), ctrl, stats);
    std::cout << "Files " << stats.files << " logical bytes " << stats.logical
              << " new object bytes " << stats.stored << " reused blocks "
              << stats.reused << " compressed blocks " << stats.compressed
              << '\n';
    return status(r);
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 5;
}
