#pragma once
// MTBStudioX Pro V26 — project inventory intelligence for ReCreate / ReEdit.
// Analyses a caller-supplied inventory; it does not scan arbitrary formats itself.
#include "clone_workflow.hpp"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mtb::clone {

enum class ComponentDomain : std::uint8_t {
    Unknown, ProjectConfig, SourceCode, BuildSystem, Blueprint,
    Scene, Asset, Material, Shader, Animation, Physics,
    Audio, Video, Documentation, Plugin, Data
};

struct ComponentInsight {
    std::string sourceId;
    ComponentDomain domain{ComponentDomain::Unknown};
    std::vector<std::string> inferredTags;
    std::vector<std::string> dependencyIds;
    bool requiredByOtherComponents{false};
    bool hasUnresolvedDependency{false};
    bool licenceNeedsReview{false};
};

struct ProjectIntelligenceReport {
    bool valid{true};
    std::string error;
    std::size_t componentCount{0};
    std::size_t dependencyCount{0};
    std::size_t unresolvedDependencyCount{0};
    std::size_t licenceReviewCount{0};
    std::size_t unknownDomainCount{0};
    std::vector<ComponentInsight> components;
    std::vector<std::string> reconstructionOrder;
    std::vector<std::string> reEditDependencyClosure;
    std::vector<std::string> warnings;
    explicit operator bool() const noexcept { return valid; }
};

inline std::string lowerPath(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

inline ComponentDomain inferComponentDomain(const SourceItem& item) {
    const auto p = lowerPath(item.relativePath);
    const auto dot = p.find_last_of('.');
    const auto ext = dot == std::string::npos ? std::string{} : p.substr(dot);
    const auto contains = [&](std::string_view s) { return p.find(s) != std::string::npos; };

    if (item.kind == SourceKind::Plugin) return ComponentDomain::Plugin;
    if (item.kind == SourceKind::Documentation) return ComponentDomain::Documentation;
    if (contains("blueprint") || ext == ".graph" || ext == ".nodes")
        return ComponentDomain::Blueprint;
    if (contains("scene") || ext == ".scene" || ext == ".level")
        return ComponentDomain::Scene;
    if (contains("material") || ext == ".mat") return ComponentDomain::Material;
    if (contains("shader") || ext == ".hlsl" || ext == ".glsl" || ext == ".slang")
        return ComponentDomain::Shader;
    if (contains("anim") || ext == ".anim" || ext == ".fbx")
        return ComponentDomain::Animation;
    if (contains("physics") || contains("mtbx")) return ComponentDomain::Physics;
    if (contains("audio") || ext == ".wav" || ext == ".flac" || ext == ".ogg")
        return ComponentDomain::Audio;
    if (contains("video") || ext == ".mp4" || ext == ".mov")
        return ComponentDomain::Video;
    if (contains("asset") || ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
        ext == ".glb" || ext == ".gltf" || ext == ".obj" || ext == ".vrm")
        return ComponentDomain::Asset;
    if (contains("cmake") || ext == ".cmake" || p == "cmakelists.txt" ||
        ext == ".vcxproj" || ext == ".sln")
        return ComponentDomain::BuildSystem;
    if (ext == ".cpp" || ext == ".c" || ext == ".h" || ext == ".hpp" ||
        ext == ".cc" || ext == ".rs" || ext == ".py")
        return ComponentDomain::SourceCode;
    if (contains("config") || ext == ".json" || ext == ".toml" || ext == ".ini")
        return ComponentDomain::ProjectConfig;
    if (item.kind == SourceKind::Data) return ComponentDomain::Data;
    return ComponentDomain::Unknown;
}

inline ProjectIntelligenceReport inspectProjectInventory(
    const std::vector<SourceItem>& inventory,
    const std::vector<std::string>& reEditSelection = {}) {

    ProjectIntelligenceReport report;
    report.componentCount = inventory.size();
    std::unordered_map<std::string, const SourceItem*> byId;
    std::unordered_map<std::string, std::size_t> insightIndex;
    std::unordered_set<std::string> paths;

    for (const auto& item : inventory) {
        if (item.id.empty() || !safeRelativePath(item.relativePath) ||
            !validSha256(item.sha256)) {
            report.valid = false;
            report.error = "Inventory has an empty ID, unsafe path or invalid SHA-256.";
            return report;
        }
        if (!byId.emplace(item.id, &item).second ||
            !paths.insert(item.relativePath).second) {
            report.valid = false;
            report.error = "Inventory has duplicate IDs or paths.";
            return report;
        }
    }

    report.components.reserve(inventory.size());
    for (const auto& item : inventory) {
        ComponentInsight insight;
        insight.sourceId = item.id;
        insight.domain = inferComponentDomain(item);
        insight.dependencyIds = item.dependencies;
        insight.licenceNeedsReview = item.licence != LicenceState::Approved;
        if (insight.licenceNeedsReview) ++report.licenceReviewCount;
        if (insight.domain == ComponentDomain::Unknown) {
            ++report.unknownDomainCount;
            insight.inferredTags.emplace_back("domain:unknown");
        } else {
            insight.inferredTags.emplace_back("domain:" +
                std::to_string(static_cast<unsigned>(insight.domain)));
        }
        if (item.required) insight.inferredTags.emplace_back("required");
        if (insight.licenceNeedsReview) insight.inferredTags.emplace_back("licence-review");
        insightIndex.emplace(item.id, report.components.size());
        report.components.push_back(std::move(insight));
    }

    std::unordered_map<std::string, std::size_t> indegree;
    std::unordered_map<std::string, std::vector<std::string>> dependents;
    for (const auto& item : inventory) indegree[item.id] = 0;

    for (const auto& item : inventory) {
        std::unordered_set<std::string> uniqueDeps;
        for (const auto& dep : item.dependencies) {
            if (!uniqueDeps.insert(dep).second) continue;
            ++report.dependencyCount;
            const auto found = byId.find(dep);
            if (found == byId.end()) {
                ++report.unresolvedDependencyCount;
                report.components[insightIndex.at(item.id)].hasUnresolvedDependency = true;
                continue;
            }
            ++indegree[item.id];
            dependents[dep].push_back(item.id);
            report.components[insightIndex.at(dep)].requiredByOtherComponents = true;
        }
    }

    // Stable Kahn ordering: lexical tie-break ensures repeatable reconstruction plans.
    std::vector<std::string> ready;
    for (const auto& [id, degree] : indegree)
        if (degree == 0) ready.push_back(id);
    std::sort(ready.begin(), ready.end());
    while (!ready.empty()) {
        const auto id = ready.front();
        ready.erase(ready.begin());
        report.reconstructionOrder.push_back(id);
        auto& children = dependents[id];
        std::sort(children.begin(), children.end());
        for (const auto& child : children) {
            auto& degree = indegree[child];
            if (--degree == 0) {
                ready.push_back(child);
                std::sort(ready.begin(), ready.end());
            }
        }
    }

    if (report.reconstructionOrder.size() != inventory.size()) {
        report.valid = false;
        report.error = "Dependency cycle detected; reconstruction order is unsafe.";
        return report;
    }
    if (report.unresolvedDependencyCount != 0)
        report.warnings.emplace_back("Some dependencies are absent from the supplied inventory.");
    if (report.licenceReviewCount != 0)
        report.warnings.emplace_back("Some components have unapproved or unknown licence states.");
    if (report.unknownDomainCount != 0)
        report.warnings.emplace_back("Some components need manual type classification.");

    // ReEdit closure contains only selected items and their transitive dependencies.
    if (!reEditSelection.empty()) {
        std::unordered_set<std::string> closure;
        std::vector<std::string> stack = reEditSelection;
        while (!stack.empty()) {
            auto id = std::move(stack.back());
            stack.pop_back();
            if (!byId.contains(id)) {
                report.valid = false;
                report.error = "ReEdit selection references an unknown component: " + id;
                return report;
            }
            if (!closure.insert(id).second) continue;
            for (const auto& dep : byId.at(id)->dependencies) {
                if (!byId.contains(dep)) {
                    report.valid = false;
                    report.error = "ReEdit selection has an unresolved dependency: " + dep;
                    return report;
                }
                stack.push_back(dep);
            }
        }
        for (const auto& id : report.reconstructionOrder)
            if (closure.contains(id)) report.reEditDependencyClosure.push_back(id);
    }
    return report;
}

inline bool validateReEditPlanAgainstIntelligence(
    const ProjectIntelligenceReport& report, const ClonePlan& plan,
    std::string& error) {
    if (!report.valid || !plan) {
        error = "Project intelligence report or clone plan is invalid.";
        return false;
    }
    if (plan.mode == Mode::ReEditSelective) {
        std::unordered_set<std::string> allowed(
            report.reEditDependencyClosure.begin(), report.reEditDependencyClosure.end());
        for (const auto& item : plan.items) {
            if (!allowed.contains(item.sourceId)) {
                error = "ReEdit plan includes a component outside the selected dependency closure: " +
                        item.sourceId;
                return false;
            }
        }
    }
    if (!plan.originalPreserved) {
        error = "Source project preservation is mandatory.";
        return false;
    }
    error.clear();
    return true;
}

} // namespace mtb::clone
