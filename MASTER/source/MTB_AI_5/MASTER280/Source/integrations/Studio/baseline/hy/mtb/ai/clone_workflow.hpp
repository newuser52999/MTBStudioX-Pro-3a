#pragma once
// MTBStudioX Pro — Studio ReCreate / Studio ReEdit clone planning core.
// Plans are deterministic and auditable. This module never copies files or executes source.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mtb::clone {

enum class Mode : std::uint8_t { ReCreateFull = 0, ReEditSelective = 1 };
enum class SourceKind : std::uint8_t { NativeProject, ImportedProject, Asset, Plugin, Data, Documentation };
enum class LicenceState : std::uint8_t { Approved, ReviewRequired, Prohibited, Unknown };
enum class PlanCode : std::uint8_t {
    Ok, MissingProjectIdentity, EmptyInventory, InvalidSourceId, DuplicateSourceId,
    InvalidPath, DuplicatePath, MissingDependency, DependencyCycle,
    MissingSelection, UnknownSelection, ExcludedRequiredDependency,
    LicenceNotApproved, MissingSourceHash, InvalidDestination, DuplicateDestination
};

struct SourceItem {
    std::string id;
    std::string relativePath;
    std::string sha256;
    SourceKind kind{SourceKind::NativeProject};
    LicenceState licence{LicenceState::Unknown};
    bool required{false};
    std::vector<std::string> dependencies;
};

struct CloneRequest {
    std::string projectId;
    std::string sourceRevision;
    std::string destinationProjectId;
    Mode mode{Mode::ReCreateFull};
    std::vector<SourceItem> inventory;
    std::vector<std::string> selectedIds;
    std::vector<std::string> excludedIds;
    bool includeOptionalAssets{true};
    bool preserveOriginal{true};
    bool requireApprovedLicences{true};
};

struct PlannedItem {
    std::string sourceId;
    std::string sourcePath;
    std::string destinationPath;
    std::string sourceSha256;
    SourceKind kind{SourceKind::NativeProject};
};

struct ClonePlan {
    PlanCode code{PlanCode::Ok};
    std::string message;
    Mode mode{Mode::ReCreateFull};
    std::string sourceProjectId;
    std::string sourceRevision;
    std::string destinationProjectId;
    bool originalPreserved{true};
    std::vector<PlannedItem> items;
    std::vector<std::string> omittedIds;
    std::vector<std::string> requiredReviewIds;
    std::string provenanceSummary;
    explicit operator bool() const noexcept { return code == PlanCode::Ok; }
};

inline bool safeRelativePath(std::string_view path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\' ||
        path.find('\\') != std::string_view::npos || path.find(':') != std::string_view::npos)
        return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const auto part = path.substr(start,
            (end == std::string_view::npos ? path.size() : end) - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

inline bool validSha256(std::string_view hash) {
    if (hash.size() != 64) return false;
    return std::all_of(hash.begin(), hash.end(),
        [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                   (c >= 'A' && c <= 'F');
        });
}

inline ClonePlan makePlan(const CloneRequest& request) {
    auto fail = [&](PlanCode code, std::string message) {
        ClonePlan p;
        p.code = code;
        p.message = std::move(message);
        p.mode = request.mode;
        p.sourceProjectId = request.projectId;
        p.sourceRevision = request.sourceRevision;
        p.destinationProjectId = request.destinationProjectId;
        p.originalPreserved = request.preserveOriginal;
        return p;
    };

    if (request.projectId.empty() || request.sourceRevision.empty() ||
        request.destinationProjectId.empty())
        return fail(PlanCode::MissingProjectIdentity,
                    "Source project, immutable source revision and destination project are required.");
    if (!request.preserveOriginal)
        return fail(PlanCode::InvalidDestination,
                    "ReCreate/ReEdit must preserve the source project; destructive in-place cloning is blocked.");
    if (request.projectId == request.destinationProjectId)
        return fail(PlanCode::InvalidDestination,
                    "Destination must be a separate project identity.");
    if (request.inventory.empty())
        return fail(PlanCode::EmptyInventory, "No source inventory was supplied.");

    std::unordered_map<std::string, const SourceItem*> byId;
    std::unordered_set<std::string> paths;
    for (const auto& item : request.inventory) {
        if (item.id.empty()) return fail(PlanCode::InvalidSourceId, "Inventory item has an empty ID.");
        if (!byId.emplace(item.id, &item).second)
            return fail(PlanCode::DuplicateSourceId, "Inventory contains duplicate source IDs.");
        if (!safeRelativePath(item.relativePath))
            return fail(PlanCode::InvalidPath, "Inventory contains an unsafe relative path.");
        if (!paths.insert(item.relativePath).second)
            return fail(PlanCode::DuplicatePath, "Inventory contains duplicate source paths.");
        if (!validSha256(item.sha256))
            return fail(PlanCode::MissingSourceHash, "Every source item requires a SHA-256 baseline.");
    }

    for (const auto& item : request.inventory) {
        for (const auto& dependency : item.dependencies)
            if (!byId.contains(dependency))
                return fail(PlanCode::MissingDependency,
                            "A dependency is absent from the source inventory: " + dependency);
    }

    std::unordered_set<std::string> selected;
    if (request.mode == Mode::ReCreateFull) {
        for (const auto& item : request.inventory) {
            if (item.required || request.includeOptionalAssets) selected.insert(item.id);
        }
    } else {
        if (request.selectedIds.empty())
            return fail(PlanCode::MissingSelection, "ReEdit requires at least one selected source item.");
        for (const auto& id : request.selectedIds) {
            if (!byId.contains(id))
                return fail(PlanCode::UnknownSelection, "Selected source item does not exist: " + id);
            selected.insert(id);
        }
    }

    std::unordered_set<std::string> excluded(request.excludedIds.begin(), request.excludedIds.end());
    for (const auto& id : excluded) {
        if (!byId.contains(id))
            return fail(PlanCode::UnknownSelection, "Excluded source item does not exist: " + id);
        if (byId.at(id)->required && selected.contains(id))
            return fail(PlanCode::ExcludedRequiredDependency,
                        "A required item cannot be excluded: " + id);
    }

    // Dependency closure is mandatory in both modes. ReEdit copies only the chosen
    // components plus their dependencies; it does not silently copy unrelated modules.
    std::vector<std::string> stack(selected.begin(), selected.end());
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        const auto* item = byId.at(id);
        for (const auto& dep : item->dependencies) {
            if (excluded.contains(dep))
                return fail(PlanCode::ExcludedRequiredDependency,
                            "A selected item depends on an explicitly excluded item: " + dep);
            if (selected.insert(dep).second) stack.push_back(dep);
        }
    }

    // Detect cycles across the selected dependency graph.
    std::unordered_map<std::string, std::uint8_t> color;
    auto visit = [&](auto&& self, const std::string& id) -> bool {
        auto& state = color[id];
        if (state == 1) return false;
        if (state == 2) return true;
        state = 1;
        for (const auto& dep : byId.at(id)->dependencies)
            if (selected.contains(dep) && !self(self, dep)) return false;
        state = 2;
        return true;
    };
    for (const auto& id : selected)
        if (!visit(visit, id))
            return fail(PlanCode::DependencyCycle, "Selected dependency graph contains a cycle.");

    ClonePlan plan;
    plan.mode = request.mode;
    plan.sourceProjectId = request.projectId;
    plan.sourceRevision = request.sourceRevision;
    plan.destinationProjectId = request.destinationProjectId;
    plan.originalPreserved = true;

    std::vector<std::string> ordered(selected.begin(), selected.end());
    std::sort(ordered.begin(), ordered.end());
    std::unordered_set<std::string> destinationPaths;
    for (const auto& id : ordered) {
        const auto& item = *byId.at(id);
        if (request.requireApprovedLicences && item.licence != LicenceState::Approved) {
            if (item.licence == LicenceState::Prohibited)
                return fail(PlanCode::LicenceNotApproved,
                            "A prohibited source item cannot be cloned: " + id);
            plan.requiredReviewIds.push_back(id);
            continue;
        }
        const auto destination = item.relativePath;
        if (!destinationPaths.insert(destination).second)
            return fail(PlanCode::DuplicateDestination, "Destination path collision detected.");
        plan.items.push_back({id, item.relativePath, destination, item.sha256, item.kind});
    }

    for (const auto& item : request.inventory)
        if (!selected.contains(item.id)) plan.omittedIds.push_back(item.id);
    std::sort(plan.omittedIds.begin(), plan.omittedIds.end());
    plan.code = PlanCode::Ok;
    plan.message = plan.requiredReviewIds.empty()
        ? "Clone plan validated. No files were copied or modified."
        : "Clone plan created with licence-review items withheld. No files were copied or modified.";
    plan.provenanceSummary =
        "Source=" + request.projectId + "@" + request.sourceRevision +
        "; destination=" + request.destinationProjectId +
        "; mode=" + (request.mode == Mode::ReCreateFull ? "ReCreateFull" : "ReEditSelective") +
        "; source preserved=true";
    return plan;
}

} // namespace mtb::clone
