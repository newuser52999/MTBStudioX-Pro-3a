#pragma once
// MTBStudioX Pro — three-way ReCreate/ReEdit comparison and safe rebase planner.
// Pure planning only: no filesystem writes, deletes, merges, or source execution.
#include "mtb/ai/clone_workflow.hpp"
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mtb::clone {

enum class DiffKind : std::uint8_t {
    Unchanged, SourceAdded, SourceModified, DestinationModified,
    BothModifiedConflict, SourceDeleted, DestinationOnly
};

enum class RebaseAction : std::uint8_t {
    KeepDestination, CopySourceToDestination, DeleteDestination,
    RequireManualResolution, IgnoreUnselected
};

struct RevisionEntry {
    std::string id;
    std::string relativePath;
    std::string sha256;
};

struct DiffEntry {
    std::string id;
    std::string relativePath;
    DiffKind kind{DiffKind::Unchanged};
    RebaseAction action{RebaseAction::KeepDestination};
    std::string baseHash;
    std::string sourceHash;
    std::string destinationHash;
};

struct CompareRequest {
    std::vector<RevisionEntry> base;
    std::vector<RevisionEntry> source;
    std::vector<RevisionEntry> destination;
    std::vector<std::string> selectedIds; // empty = compare all
    bool allowSourceDeletes{false};       // defaults safe: never delete destination data
};

struct CompareResult {
    bool valid{true};
    std::string error;
    std::vector<DiffEntry> entries;
    std::size_t conflicts{0};
    std::size_t sourceChanges{0};
    std::size_t destinationChanges{0};
    explicit operator bool() const noexcept { return valid; }
};

inline bool validRevisionInventory(
    const std::vector<RevisionEntry>& items, std::string& error) {
    std::unordered_set<std::string> ids;
    std::unordered_set<std::string> paths;
    for (const auto& item : items) {
        if (item.id.empty() || !safeRelativePath(item.relativePath) ||
            !validSha256(item.sha256)) {
            error = "Revision entry has an invalid ID, relative path or SHA-256.";
            return false;
        }
        if (!ids.insert(item.id).second || !paths.insert(item.relativePath).second) {
            error = "Revision inventory contains duplicate IDs or paths.";
            return false;
        }
    }
    return true;
}

inline CompareResult compareRevisions(const CompareRequest& request) {
    CompareResult result;
    std::string error;
    if (!validRevisionInventory(request.base, error) ||
        !validRevisionInventory(request.source, error) ||
        !validRevisionInventory(request.destination, error)) {
        result.valid = false;
        result.error = error;
        return result;
    }

    std::unordered_map<std::string, const RevisionEntry*> base, source, dest;
    for (const auto& e : request.base) base.emplace(e.id, &e);
    for (const auto& e : request.source) source.emplace(e.id, &e);
    for (const auto& e : request.destination) dest.emplace(e.id, &e);

    std::unordered_set<std::string> selected(request.selectedIds.begin(),
                                              request.selectedIds.end());
    for (const auto& id : selected) {
        if (!base.contains(id) && !source.contains(id) && !dest.contains(id)) {
            result.valid = false;
            result.error = "Selected item does not exist in any revision: " + id;
            return result;
        }
    }

    std::unordered_set<std::string> all;
    for (const auto& [id, _] : base) all.insert(id);
    for (const auto& [id, _] : source) all.insert(id);
    for (const auto& [id, _] : dest) all.insert(id);

    std::vector<std::string> ids(all.begin(), all.end());
    std::sort(ids.begin(), ids.end());

    for (const auto& id : ids) {
        if (!selected.empty() && !selected.contains(id)) {
            result.entries.push_back({id, {}, DiffKind::Unchanged,
                RebaseAction::IgnoreUnselected, {}, {}, {}});
            continue;
        }

        const auto b = base.contains(id) ? base.at(id)->sha256 : std::string{};
        const auto s = source.contains(id) ? source.at(id)->sha256 : std::string{};
        const auto d = dest.contains(id) ? dest.at(id)->sha256 : std::string{};
        const auto path = source.contains(id) ? source.at(id)->relativePath :
                          dest.contains(id) ? dest.at(id)->relativePath :
                          base.at(id)->relativePath;
        const bool sourceExists = source.contains(id);
        const bool destExists = dest.contains(id);
        const bool sourceChanged = (b.empty() ? sourceExists : (!sourceExists || s != b));
        const bool destChanged = (b.empty() ? destExists : (!destExists || d != b));

        DiffKind kind = DiffKind::Unchanged;
        RebaseAction action = RebaseAction::KeepDestination;

        if (b.empty()) {
            if (sourceExists && !destExists) {
                kind = DiffKind::SourceAdded;
                action = RebaseAction::CopySourceToDestination;
                ++result.sourceChanges;
            } else if (!sourceExists && destExists) {
                kind = DiffKind::DestinationOnly;
                action = RebaseAction::KeepDestination;
                ++result.destinationChanges;
            } else if (sourceExists && destExists) {
                if (s == d) {
                    kind = DiffKind::Unchanged;
                } else {
                    kind = DiffKind::BothModifiedConflict;
                    action = RebaseAction::RequireManualResolution;
                    ++result.conflicts;
                }
            }
        } else if (!sourceExists && !destExists) {
            kind = DiffKind::Unchanged;
        } else if (!sourceExists) {
            if (!destChanged) {
                kind = DiffKind::SourceDeleted;
                action = request.allowSourceDeletes
                    ? RebaseAction::DeleteDestination : RebaseAction::KeepDestination;
                ++result.sourceChanges;
            } else {
                kind = DiffKind::BothModifiedConflict;
                action = RebaseAction::RequireManualResolution;
                ++result.conflicts;
            }
        } else if (!destExists) {
            if (!sourceChanged) {
                kind = DiffKind::DestinationModified;
                action = RebaseAction::KeepDestination;
                ++result.destinationChanges;
            } else {
                kind = DiffKind::BothModifiedConflict;
                action = RebaseAction::RequireManualResolution;
                ++result.conflicts;
            }
        } else if (!sourceChanged && !destChanged) {
            kind = DiffKind::Unchanged;
        } else if (sourceChanged && !destChanged) {
            kind = DiffKind::SourceModified;
            action = RebaseAction::CopySourceToDestination;
            ++result.sourceChanges;
        } else if (!sourceChanged && destChanged) {
            kind = DiffKind::DestinationModified;
            action = RebaseAction::KeepDestination;
            ++result.destinationChanges;
        } else if (s == d) {
            kind = DiffKind::Unchanged;
        } else {
            kind = DiffKind::BothModifiedConflict;
            action = RebaseAction::RequireManualResolution;
            ++result.conflicts;
        }

        result.entries.push_back({id, path, kind, action, b, s, d});
    }
    return result;
}

} // namespace mtb::clone
