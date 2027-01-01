#include "mtb/ai/project_reconstruction.hpp"
#include <cassert>
#include <iostream>
using namespace mtb::clone;

static ClonePlan clonePlan() {
    ClonePlan p;
    p.code = PlanCode::Ok;
    p.sourceProjectId = "source";
    p.sourceRevision = "rev9";
    p.destinationProjectId = "clone";
    p.originalPreserved = true;
    p.mode = Mode::ReCreateFull;
    p.items = {
        {"scene-file", "scene.json", "scene.json", std::string(64, 'a'), SourceKind::Data},
        {"bp-file", "logic.json", "logic.json", std::string(64, 'b'), SourceKind::Data},
        {"anim-file", "anim.json", "anim.json", std::string(64, 'c'), SourceKind::Data}
    };
    return p;
}
static ReconstructionManifest manifest() {
    ReconstructionManifest m;
    m.projectId = "source";
    m.projectFormatVersion = 9;
    m.components = {
        {"scene", ComponentKind::Scene, StudioKind::Game, "aaa-racing", 1, true,
            {"scene-file"}, {}},
        {"blueprint", ComponentKind::BlueprintGraph, StudioKind::Game, "aaa-racing", 1, true,
            {"bp-file"}, {{"scene", true}}},
        {"animation", ComponentKind::AnimationTimeline, StudioKind::Animation, "", 1, false,
            {"anim-file"}, {{"scene", true}}}
    };
    return m;
}
int main() {
    auto cp = clonePlan();
    auto m = manifest();
    auto r = makeReconstructionPlan(cp, m);
    assert(r && r.orderedSteps.size() == 3);
    assert(r.orderedSteps[0].componentId == "scene");
    assert(r.orderedSteps[1].componentId == "animation" || r.orderedSteps[1].componentId == "blueprint");
    assert(r.orderedSteps.back().componentId == "blueprint");

    // Selective ReEdit chooses a component and automatically includes required dependencies.
    cp.mode = Mode::ReEditSelective;
    r = makeReconstructionPlan(cp, m, {"blueprint"});
    assert(r && r.orderedSteps.size() == 2);
    assert(r.orderedSteps[0].componentId == "scene");
    assert(r.orderedSteps[1].componentId == "blueprint");

    auto bad = m;
    bad.components[1].sourceIds = {"missing-file"};
    r = makeReconstructionPlan(cp, bad, {"blueprint"});
    assert(r.code == ReconstructionCode::MissingSourceFile);

    bad = m;
    bad.components[0].dependencies = {{"blueprint", true}};
    r = makeReconstructionPlan(cp, bad, {"blueprint"});
    assert(r.code == ReconstructionCode::DependencyCycle);

    bad = m;
    bad.projectFormatVersion = 8;
    r = makeReconstructionPlan(cp, bad);
    assert(r.code == ReconstructionCode::UnsupportedSchema);

    bad = m;
    bad.components[1].dependencies = {{"missing-component", true}};
    r = makeReconstructionPlan(cp, bad, {"blueprint"});
    assert(r.code == ReconstructionCode::MissingComponentDependency);

    bad = m;
    bad.components.push_back(bad.components.front());
    r = makeReconstructionPlan(cp, bad);
    assert(r.code == ReconstructionCode::DuplicateComponent);

    cp.originalPreserved = false;
    r = makeReconstructionPlan(cp, m);
    assert(r.code == ReconstructionCode::InvalidClonePlan);
    std::cout << "MTB typed project reconstruction tests passed\n";
}
