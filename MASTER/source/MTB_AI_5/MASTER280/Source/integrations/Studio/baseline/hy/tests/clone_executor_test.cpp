#include "mtb/ai/clone_executor.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace mtb::clone;
namespace fs = std::filesystem;

static std::string hashText(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)), {});
    // Deterministic test digest shim; production injects a real SHA-256 provider.
    std::string h(64, '0');
    unsigned value = 2166136261u;
    for (unsigned char c : data) value = (value ^ c) * 16777619u;
    for (int i = 0; i < 8; ++i) h[63-i] = "0123456789abcdef"[(value >> (i*4)) & 15u];
    return h;
}
static void write(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary); out << s;
}
int main() {
    const auto root = fs::temp_directory_path() / "mtb-v22-clone-executor-tests";
    std::error_code ec; fs::remove_all(root, ec);
    const auto src = root / "source";
    const auto dst = root / "clone";
    write(src / "src/main.cpp", "int main() { return 0; }\n");
    write(src / "assets/hero.txt", "hero asset\n");

    auto digest = [](const fs::path& p, std::string& out, std::string& error) {
        out = hashText(p); error.clear(); return true;
    };
    ClonePlan plan;
    plan.code = PlanCode::Ok;
    plan.mode = Mode::ReCreateFull;
    plan.sourceProjectId = "source-project";
    plan.sourceRevision = "rev-001";
    plan.destinationProjectId = "clone-project";
    plan.originalPreserved = true;
    plan.items = {
        {"main", "src/main.cpp", "src/main.cpp", hashText(src / "src/main.cpp"), SourceKind::NativeProject},
        {"hero", "assets/hero.txt", "assets/hero.txt", hashText(src / "assets/hero.txt"), SourceKind::Asset}
    };

    auto result = executeClonePlan(plan, src, dst, digest);
    assert(result && result.filesCopied == 2);
    assert(fs::exists(dst / "src/main.cpp"));
    assert(fs::exists(dst / "assets/hero.txt"));
    assert(fs::exists(dst / "MTB_CLONE_MANIFEST.txt"));
    assert(fs::exists(src / "src/main.cpp"));

    // No overwrite on repeat execution.
    result = executeClonePlan(plan, src, dst, digest);
    assert(result.code == ExecuteCode::DestinationExists);

    // Changed source fails preflight before a new destination is created.
    write(src / "src/main.cpp", "changed after plan\n");
    result = executeClonePlan(plan, src, root / "clone-changed", digest);
    assert(result.code == ExecuteCode::SourceHashMismatch);
    assert(!fs::exists(root / "clone-changed"));

    // Unsafe path is rejected.
    auto unsafe = plan;
    unsafe.items[0].sourcePath = "../outside";
    result = executeClonePlan(unsafe, src, root / "clone-unsafe", digest);
    assert(result.code == ExecuteCode::InvalidPlan);
    assert(!fs::exists(root / "clone-unsafe"));

    // Hash provider failure blocks execution.
    auto noHash = [](const fs::path&, std::string&, std::string& e) {
        e = "provider unavailable"; return false;
    };
    result = executeClonePlan(plan, src, root / "clone-nohash", noHash);
    assert(result.code == ExecuteCode::SourceMissing);
    assert(!fs::exists(root / "clone-nohash"));

    fs::remove_all(root, ec);
    std::cout << "MTB guarded clone executor tests passed (test digest shim only)\n";
}
