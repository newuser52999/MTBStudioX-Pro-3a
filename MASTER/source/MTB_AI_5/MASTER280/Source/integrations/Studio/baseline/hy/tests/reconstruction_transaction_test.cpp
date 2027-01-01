#include "mtb/ai/reconstruction_transaction.hpp"
#include <cassert>
#include <iostream>
using namespace mtb::clone;

static const std::string hashA =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static const std::string hashB =
    "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789";

static TransactionRequest makeRequest() {
    CloneRequest request;
    request.projectId = "original";
    request.sourceRevision = "rev-001";
    request.destinationProjectId = "clone-v28";
    request.mode = Mode::ReCreateFull;
    request.preserveOriginal = true;
    request.inventory = {
        {"settings", "project.json", hashA, SourceKind::NativeProject,
         LicenceState::Approved, true, {}},
        {"scene", "scenes/main.scene", hashB, SourceKind::NativeProject,
         LicenceState::Approved, true, {"settings"}}
    };
    auto clone = makePlan(request);
    assert(clone);

    ReconstructionManifest manifest;
    manifest.projectId = "original";
    manifest.projectFormatVersion = 9;
    manifest.components = {
        {"settings-component", ComponentKind::ProjectSettings, StudioKind::Shared,
         "", 1, true, {"settings"}, {}},
        {"scene-component", ComponentKind::Scene, StudioKind::Game,
         "aaa-racing", 1, true, {"scene"},
         {{"settings-component", true}}}
    };
    auto reconstruction = makeReconstructionPlan(clone, manifest);
    assert(reconstruction);

    TransactionRequest tx;
    tx.clonePlan = clone;
    tx.reconstructionPlan = reconstruction;
    tx.stagedProjectId = "clone-v28";
    tx.expectedSourceRevision = "rev-001";
    tx.stagedFiles = {
        {"settings", "project.json", hashA},
        {"scene", "scenes/main.scene", hashB}
    };
    return tx;
}

int main() {
    auto good = makeRequest();
    auto verified = verifyStagedReconstruction(good);
    assert(verified);
    assert(verified.mayCommit);
    assert(verified.verifiedFiles == 2);
    assert(verified.state == TransactionState::CommitEligible);

    auto changed = good;
    changed.stagedFiles[0].sha256 = hashB;
    auto hashFailure = verifyStagedReconstruction(changed);
    assert(!hashFailure && !hashFailure.mayCommit);
    assert(hashFailure.state == TransactionState::RollbackRequired);

    auto missing = good;
    missing.stagedFiles.pop_back();
    auto missingFailure = verifyStagedReconstruction(missing);
    assert(!missingFailure && !missingFailure.mayCommit);

    auto extra = good;
    extra.stagedFiles.push_back({"unexpected", "extra.bin", hashA});
    auto extraFailure = verifyStagedReconstruction(extra);
    assert(!extraFailure && !extraFailure.mayCommit);

    auto unsafe = good;
    unsafe.stagedFiles[0].relativePath = "../escape";
    auto unsafeFailure = verifyStagedReconstruction(unsafe);
    assert(!unsafeFailure && !unsafeFailure.mayCommit);

    auto sourceChanged = good;
    sourceChanged.sourceRevisionStillMatches = false;
    auto sourceFailure = verifyStagedReconstruction(sourceChanged);
    assert(!sourceFailure && !sourceFailure.mayCommit);

    auto wrongDestination = good;
    wrongDestination.stagedProjectId = "original";
    auto identityFailure = verifyStagedReconstruction(wrongDestination);
    assert(!identityFailure && !identityFailure.mayCommit);

    TransactionReport pending;
    pending.state = TransactionState::Staged;
    auto denied = rejectUnverifiedCommit(pending);
    assert(!denied.mayCommit);
    assert(denied.state == TransactionState::RollbackRequired);

    std::cout << "MTB reconstruction transaction tests passed\n";
}
