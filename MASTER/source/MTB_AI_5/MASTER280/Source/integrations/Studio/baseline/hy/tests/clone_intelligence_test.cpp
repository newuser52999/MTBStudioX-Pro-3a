#include "mtb/ai/clone_intelligence.hpp"
#include <cassert>
#include <iostream>
using namespace mtb::clone;

static SourceItem item(std::string id, std::string path, std::vector<std::string> deps = {}) {
    return SourceItem{std::move(id), std::move(path),
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
        SourceKind::ImportedProject, LicenceState::Approved, false, std::move(deps)};
}
int main() {
    std::vector<SourceItem> inventory{
        item("cfg", "project/config.json"),
        item("physics", "engine/mtbx_physics.hpp", {"cfg"}),
        item("scene", "scenes/main.scene", {"physics", "cfg"}),
        item("shader", "render/basic.hlsl", {"cfg"}),
        item("asset", "assets/hero.glb", {"cfg"}),
    };
    auto report = inspectProjectInventory(inventory, {"scene"});
    assert(report && report.componentCount == 5);
    assert(report.unresolvedDependencyCount == 0);
    assert(report.reEditDependencyClosure.size() == 3);
    assert(report.reEditDependencyClosure[0] == "cfg");
    assert(report.reEditDependencyClosure[1] == "physics");
    assert(report.reEditDependencyClosure[2] == "scene");
    assert(report.reconstructionOrder.size() == 5);
    assert(inferComponentDomain(inventory[1]) == ComponentDomain::Physics);
    assert(inferComponentDomain(inventory[2]) == ComponentDomain::Scene);
    assert(inferComponentDomain(inventory[3]) == ComponentDomain::Shader);
    assert(inferComponentDomain(inventory[4]) == ComponentDomain::Asset);

    auto missing = inventory;
    missing[1].dependencies = {"not-in-inventory"};
    auto missingReport = inspectProjectInventory(missing);
    assert(missingReport && missingReport.unresolvedDependencyCount == 1);

    auto cycle = inventory;
    cycle[0].dependencies = {"scene"};
    auto cycleReport = inspectProjectInventory(cycle);
    assert(!cycleReport && cycleReport.error.find("cycle") != std::string::npos);

    auto unknownSelection = inspectProjectInventory(inventory, {"not-there"});
    assert(!unknownSelection);

    std::cout << "MTB ReCreate/ReEdit project intelligence tests passed\n";
}
