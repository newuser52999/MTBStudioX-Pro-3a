#include "mtb/ai/clone_workflow.hpp"
#include <cassert>
#include <iostream>

using namespace mtb::clone;

static SourceItem item(std::string id, std::string path, bool required,
                       std::vector<std::string> deps = {},
                       LicenceState licence = LicenceState::Approved) {
    return {std::move(id), std::move(path),
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
        SourceKind::NativeProject, licence, required, std::move(deps)};
}

static CloneRequest base() {
    CloneRequest r;
    r.projectId = "project-source";
    r.sourceRevision = "commit-a1b2c3";
    r.destinationProjectId = "project-clone";
    r.inventory = {
        item("core", "src/core.cpp", true),
        item("physics", "src/physics.cpp", false, {"core"}),
        item("movie", "src/movie.cpp", false),
        item("assets", "assets/hero.glb", false, {}, LicenceState::ReviewRequired)
    };
    return r;
}

int main() {
    auto full = base();
    full.mode = Mode::ReCreateFull;
    auto plan = makePlan(full);
    assert(plan);
    assert(plan.originalPreserved);
    assert(plan.items.size() == 3);
    assert(plan.requiredReviewIds.size() == 1);
    assert(plan.provenanceSummary.find("ReCreateFull") != std::string::npos);

    auto selective = base();
    selective.mode = Mode::ReEditSelective;
    selective.selectedIds = {"physics"};
    plan = makePlan(selective);
    assert(plan);
    assert(plan.items.size() == 2); // selected physics plus required core dependency
    assert(plan.omittedIds.size() == 2);

    auto missing = base();
    missing.mode = Mode::ReEditSelective;
    plan = makePlan(missing);
    assert(plan.code == PlanCode::MissingSelection);

    auto unknown = base();
    unknown.mode = Mode::ReEditSelective;
    unknown.selectedIds = {"not-found"};
    plan = makePlan(unknown);
    assert(plan.code == PlanCode::UnknownSelection);

    auto excludedDependency = base();
    excludedDependency.mode = Mode::ReEditSelective;
    excludedDependency.selectedIds = {"physics"};
    excludedDependency.excludedIds = {"core"};
    plan = makePlan(excludedDependency);
    assert(plan.code == PlanCode::ExcludedRequiredDependency);

    auto unsafe = base();
    unsafe.inventory[0].relativePath = "../outside.cpp";
    plan = makePlan(unsafe);
    assert(plan.code == PlanCode::InvalidPath);

    auto missingDep = base();
    missingDep.inventory[1].dependencies = {"absent"};
    plan = makePlan(missingDep);
    assert(plan.code == PlanCode::MissingDependency);

    auto cycle = base();
    cycle.inventory[0].dependencies = {"physics"};
    plan = makePlan(cycle);
    assert(plan.code == PlanCode::DependencyCycle);

    auto prohibited = base();
    prohibited.inventory[2].licence = LicenceState::Prohibited;
    prohibited.mode = Mode::ReEditSelective;
    prohibited.selectedIds = {"movie"};
    plan = makePlan(prohibited);
    assert(plan.code == PlanCode::LicenceNotApproved);

    auto destructive = base();
    destructive.preserveOriginal = false;
    plan = makePlan(destructive);
    assert(plan.code == PlanCode::InvalidDestination);

    auto sameDestination = base();
    sameDestination.destinationProjectId = sameDestination.projectId;
    plan = makePlan(sameDestination);
    assert(plan.code == PlanCode::InvalidDestination);

    std::cout << "MTB ReCreate/ReEdit clone workflow tests passed\n";
}
