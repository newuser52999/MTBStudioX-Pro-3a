#pragma once
// MTBStudioX Pro V28 — staged reconstruction verification and commit gate.
// Pure planning/verification; filesystem staging and atomic commit remain host responsibilities.
#include "project_reconstruction.hpp"
#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mtb::clone {

enum class TransactionState : std::uint8_t {
    Rejected, ReadyToStage, Staged, Verified, CommitEligible, RollbackRequired
};

enum class VerificationIssue : std::uint8_t {
    MissingFile, UnexpectedFile, HashMismatch, DuplicatePath,
    UnsafePath, MissingComponent, MissingDependency, InvalidManifest,
    SourceMutation, DestinationIdentityMismatch
};

struct StagedFileRecord {
    std::string sourceId;
    std::string relativePath;
    std::string sha256;
};

struct TransactionRequest {
    ClonePlan clonePlan;
    ReconstructionPlan reconstructionPlan;
    std::string stagedProjectId;
    std::string expectedSourceRevision;
    std::vector<StagedFileRecord> stagedFiles;
    bool sourceRevisionStillMatches{true};
};

struct VerificationFinding {
    VerificationIssue issue{VerificationIssue::MissingFile};
    std::string itemId;
    std::string detail;
};

struct TransactionReport {
    TransactionState state{TransactionState::Rejected};
    bool mayCommit{false};
    bool sourcePreserved{false};
    std::size_t expectedFiles{0};
    std::size_t verifiedFiles{0};
    std::vector<VerificationFinding> findings;
    std::vector<std::string> verifiedComponentIds;
    std::string summary;
    explicit operator bool() const noexcept {
        return state == TransactionState::Verified ||
               state == TransactionState::CommitEligible;
    }
};

inline TransactionReport verifyStagedReconstruction(const TransactionRequest& request) {
    TransactionReport report;
    report.expectedFiles = request.clonePlan.items.size();
    report.sourcePreserved = request.clonePlan.originalPreserved;

    auto fail = [&](VerificationIssue issue, std::string id, std::string detail) {
        report.findings.push_back({issue, std::move(id), std::move(detail)});
    };

    if (!request.clonePlan || !request.reconstructionPlan ||
        request.clonePlan.items.empty() || !request.clonePlan.originalPreserved) {
        fail(VerificationIssue::InvalidManifest, {},
             "A valid source-preserving clone plan and reconstruction plan are required.");
    }
    if (request.stagedProjectId.empty() ||
        request.stagedProjectId != request.clonePlan.destinationProjectId) {
        fail(VerificationIssue::DestinationIdentityMismatch, request.stagedProjectId,
             "Staged project identity does not match the planned destination.");
    }
    if (request.expectedSourceRevision.empty() ||
        request.expectedSourceRevision != request.clonePlan.sourceRevision) {
        fail(VerificationIssue::SourceMutation, {},
             "Expected source revision does not match the immutable clone plan revision.");
    }
    if (!request.sourceRevisionStillMatches) {
        fail(VerificationIssue::SourceMutation, {},
             "Source revision changed during staging; discard staging and re-plan.");
    }

    std::unordered_map<std::string, const PlannedItem*> expectedByPath;
    std::unordered_set<std::string> expectedIds;
    for (const auto& item : request.clonePlan.items) {
        if (!safeRelativePath(item.destinationPath) ||
            !validSha256(item.sourceSha256) ||
            !expectedByPath.emplace(item.destinationPath, &item).second ||
            !expectedIds.insert(item.sourceId).second) {
            fail(VerificationIssue::InvalidManifest, item.sourceId,
                 "Clone plan contains invalid or duplicate destination entries.");
        }
    }

    std::unordered_set<std::string> seenPaths;
    std::unordered_set<std::string> seenIds;
    for (const auto& staged : request.stagedFiles) {
        if (!safeRelativePath(staged.relativePath)) {
            fail(VerificationIssue::UnsafePath, staged.sourceId,
                 "Staged path is not a safe relative path.");
            continue;
        }
        if (!seenPaths.insert(staged.relativePath).second ||
            !seenIds.insert(staged.sourceId).second) {
            fail(VerificationIssue::DuplicatePath, staged.sourceId,
                 "Staging contains duplicate paths or source IDs.");
            continue;
        }
        const auto expected = expectedByPath.find(staged.relativePath);
        if (expected == expectedByPath.end()) {
            fail(VerificationIssue::UnexpectedFile, staged.sourceId,
                 "Staging contains a file not present in the approved clone plan.");
            continue;
        }
        if (expected->second->sourceId != staged.sourceId ||
            !validSha256(staged.sha256) ||
            staged.sha256 != expected->second->sourceSha256) {
            fail(VerificationIssue::HashMismatch, staged.sourceId,
                 "Staged file identity or SHA-256 differs from the source baseline.");
            continue;
        }
        ++report.verifiedFiles;
    }

    for (const auto& item : request.clonePlan.items) {
        if (!seenPaths.contains(item.destinationPath))
            fail(VerificationIssue::MissingFile, item.sourceId,
                 "Expected staged file is missing.");
    }

    if (request.reconstructionPlan) {
        for (const auto& step : request.reconstructionPlan.orderedSteps) {
            report.verifiedComponentIds.push_back(step.componentId);
            for (const auto& sourceId : step.resolvedSourceIds) {
                if (!expectedIds.contains(sourceId))
                    fail(VerificationIssue::MissingComponent, step.componentId,
                         "Reconstructed component refers to a source item outside the clone plan.");
            }
            for (const auto& dep : step.dependencyIds) {
                const bool exists = std::any_of(
                    request.reconstructionPlan.orderedSteps.begin(),
                    request.reconstructionPlan.orderedSteps.end(),
                    [&](const ReconstructionStep& other) {
                        return other.componentId == dep;
                    });
                if (!exists)
                    fail(VerificationIssue::MissingDependency, step.componentId,
                         "Reconstructed component dependency is absent: " + dep);
            }
        }
    }

    if (!report.findings.empty()) {
        report.state = TransactionState::RollbackRequired;
        report.mayCommit = false;
        report.summary = "Verification failed. Keep the original untouched and discard or quarantine staging.";
        return report;
    }

    report.state = TransactionState::CommitEligible;
    report.mayCommit = true;
    report.summary = "All supplied file and component checks passed. Host must still perform an atomic commit and post-commit smoke tests.";
    return report;
}

inline TransactionReport rejectUnverifiedCommit(const TransactionReport& report) {
    auto rejected = report;
    if (!report.mayCommit || report.state != TransactionState::CommitEligible) {
        rejected.state = TransactionState::RollbackRequired;
        rejected.mayCommit = false;
        rejected.summary = "Commit denied: staged reconstruction has not passed every verification gate.";
    }
    return rejected;
}

} // namespace mtb::clone
