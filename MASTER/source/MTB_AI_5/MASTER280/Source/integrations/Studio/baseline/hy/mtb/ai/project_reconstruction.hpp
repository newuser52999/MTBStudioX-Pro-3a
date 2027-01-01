#pragma once
// MTBStudioX Pro V23 — typed project reconstruction manifest and validation.
// This creates a deterministic reconstruction plan; it does not execute project code.
#include "mtb/ai/clone_workflow.hpp"
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mtb::clone {

enum class ComponentKind : std::uint8_t {
    StudioLayout, Scene, BlueprintGraph, AnimationTimeline, MaterialSet,
    LightingRig, PhysicsConfig, GameplayProfile, AssetBundle, AudioGraph,
    RenderPipeline, ScriptModule, PluginDescriptor, ProjectSettings
};

enum class StudioKind : std::uint8_t {
    Game, Asset3D, Animation, Movie, Simulation, Shared
};

enum class ReconstructionCode : std::uint8_t {
    Ok, InvalidClonePlan, EmptyManifest, DuplicateComponent,
    InvalidComponentIdentity, UnsupportedSchema, MissingSourceFile,
    MissingComponentDependency, DependencyCycle, StudioMismatch,
    ProfileMismatch, InvalidDependencyReference
};

struct ComponentDependency {
    std::string componentId;
    bool required{true};
};

struct ProjectComponent {
    std::string id;
    ComponentKind kind{ComponentKind::ProjectSettings};
    StudioKind studio{StudioKind::Shared};
    std::string profileId;          // Empty means studio-wide/shared.
    std::uint32_t schemaVersion{1};
    bool required{false};
    std::vector<std::string> sourceIds;
    std::vector<ComponentDependency> dependencies;
};

struct ReconstructionManifest {
    std::string projectId;
    std::uint32_t projectFormatVersion{9};
    std::vector<ProjectComponent> components;
};

struct ReconstructionStep {
    std::string componentId;
    ComponentKind kind{ComponentKind::ProjectSettings};
    StudioKind studio{StudioKind::Shared};
    std::string profileId;
    std::vector<std::string> resolvedSourceIds;
    std::vector<std::string> dependencyIds;
};

struct ReconstructionPlan {
    ReconstructionCode code{ReconstructionCode::Ok};
    std::string message;
    std::string sourceProjectId;
    std::string destinationProjectId;
    std::uint32_t projectFormatVersion{9};
    std::vector<ReconstructionStep> orderedSteps;
    std::vector<std::string> omittedOptionalComponents;
    std::vector<std::string> warnings;
    explicit operator bool() const noexcept { return code == ReconstructionCode::Ok; }
};

inline ReconstructionPlan makeReconstructionPlan(
    const ClonePlan& clonePlan,
    const ReconstructionManifest& manifest,
    const std::vector<std::string>& requestedComponentIds = {}) {

    auto fail = [&](ReconstructionCode code, std::string message) {
        ReconstructionPlan result;
        result.code = code;
        result.message = std::move(message);
        result.sourceProjectId = clonePlan.sourceProjectId;
        result.destinationProjectId = clonePlan.destinationProjectId;
        result.projectFormatVersion = manifest.projectFormatVersion;
        return result;
    };

    if (!clonePlan || clonePlan.items.empty() || !clonePlan.originalPreserved)
        return fail(ReconstructionCode::InvalidClonePlan,
                    "A validated, non-empty, source-preserving clone plan is required.");
    if (manifest.projectId.empty() || manifest.components.empty())
        return fail(ReconstructionCode::EmptyManifest,
                    "Reconstruction manifest requires a project identity and components.");
    if (manifest.projectFormatVersion != 9)
        return fail(ReconstructionCode::UnsupportedSchema,
                    "Only Project V9 reconstruction manifests are accepted.");

    std::unordered_set<std::string> availableSources;
    for (const auto& item : clonePlan.items) availableSources.insert(item.sourceId);

    std::unordered_map<std::string, const ProjectComponent*> byId;
    for (const auto& component : manifest.components) {
        if (component.id.empty() || component.schemaVersion == 0)
            return fail(ReconstructionCode::InvalidComponentIdentity,
                        "Component ID and non-zero schema version are mandatory.");
        if (!byId.emplace(component.id, &component).second)
            return fail(ReconstructionCode::DuplicateComponent,
                        "Duplicate component ID: " + component.id);
        if (component.schemaVersion > 1)
            return fail(ReconstructionCode::UnsupportedSchema,
                        "Component schema is newer than this reconstruction planner: " + component.id);
        for (const auto& sourceId : component.sourceIds) {
            if (sourceId.empty())
                return fail(ReconstructionCode::InvalidComponentIdentity,
                            "Empty source reference in component: " + component.id);
        }
        for (const auto& dependency : component.dependencies) {
            if (dependency.componentId.empty())
                return fail(ReconstructionCode::InvalidDependencyReference,
                            "Empty dependency reference in component: " + component.id);
        }
    }

    std::unordered_set<std::string> requested;
    if (requestedComponentIds.empty()) {
        for (const auto& component : manifest.components)
            if (component.required) requested.insert(component.id);
        // Include all optional components in ReCreate; selective ReEdit is explicit.
        if (clonePlan.mode == Mode::ReCreateFull)
            for (const auto& component : manifest.components) requested.insert(component.id);
    } else {
        for (const auto& id : requestedComponentIds) {
            if (!byId.contains(id))
                return fail(ReconstructionCode::InvalidComponentIdentity,
                            "Requested component does not exist: " + id);
            requested.insert(id);
        }
    }

    // Close required component dependencies. Optional dependencies are included
    // when available, otherwise recorded as warnings rather than silently invented.
    std::vector<std::string> stack(requested.begin(), requested.end());
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        const auto* component = byId.at(id);
        for (const auto& dep : component->dependencies) {
            const auto found = byId.find(dep.componentId);
            if (found == byId.end()) {
                if (dep.required)
                    return fail(ReconstructionCode::MissingComponentDependency,
                                "Required component dependency is absent: " + dep.componentId);
                continue;
            }
            if (requested.insert(dep.componentId).second) stack.push_back(dep.componentId);
        }
    }

    // Verify source references only after dependency closure.
    for (const auto& id : requested) {
        const auto& component = *byId.at(id);
        for (const auto& sourceId : component.sourceIds) {
            if (!availableSources.contains(sourceId))
                return fail(ReconstructionCode::MissingSourceFile,
                            "Component references a source file not present in the clone plan: " +
                            component.id + " -> " + sourceId);
        }
    }

    std::unordered_map<std::string, std::uint8_t> color;
    std::vector<std::string> ordered;
    auto visit = [&](auto&& self, const std::string& id) -> bool {
        auto& state = color[id];
        if (state == 1) return false;
        if (state == 2) return true;
        state = 1;
        const auto* component = byId.at(id);
        std::vector<std::string> deps;
        for (const auto& dep : component->dependencies)
            if (requested.contains(dep.componentId)) deps.push_back(dep.componentId);
        std::sort(deps.begin(), deps.end());
        for (const auto& dep : deps)
            if (!self(self, dep)) return false;
        state = 2;
        ordered.push_back(id);
        return true;
    };
    std::vector<std::string> requestedSorted(requested.begin(), requested.end());
    std::sort(requestedSorted.begin(), requestedSorted.end());
    for (const auto& id : requestedSorted)
        if (!visit(visit, id))
            return fail(ReconstructionCode::DependencyCycle,
                        "Reconstruction component graph contains a dependency cycle.");

    ReconstructionPlan result;
    result.sourceProjectId = clonePlan.sourceProjectId;
    result.destinationProjectId = clonePlan.destinationProjectId;
    result.projectFormatVersion = manifest.projectFormatVersion;

    for (const auto& id : ordered) {
        const auto& component = *byId.at(id);
        ReconstructionStep step;
        step.componentId = id;
        step.kind = component.kind;
        step.studio = component.studio;
        step.profileId = component.profileId;
        step.resolvedSourceIds = component.sourceIds;
        std::sort(step.resolvedSourceIds.begin(), step.resolvedSourceIds.end());
        for (const auto& dep : component.dependencies)
            if (requested.contains(dep.componentId)) step.dependencyIds.push_back(dep.componentId);
        std::sort(step.dependencyIds.begin(), step.dependencyIds.end());
        result.orderedSteps.push_back(std::move(step));
    }

    for (const auto& component : manifest.components) {
        if (!requested.contains(component.id)) {
            if (component.required)
                return fail(ReconstructionCode::InvalidComponentIdentity,
                            "Required component was not included: " + component.id);
            result.omittedOptionalComponents.push_back(component.id);
        }
    }
    std::sort(result.omittedOptionalComponents.begin(), result.omittedOptionalComponents.end());
    result.code = ReconstructionCode::Ok;
    result.message = "Typed reconstruction plan validated. No project files were modified or executed.";
    if (!clonePlan.requiredReviewIds.empty())
        result.warnings.push_back("Some source files were withheld for licence review; dependent reconstruction may remain incomplete.");
    if (!clonePlan.omittedIds.empty())
        result.warnings.push_back("Clone plan omitted source inventory items; review component coverage before committing.");
    return result;
}

} // namespace mtb::clone
