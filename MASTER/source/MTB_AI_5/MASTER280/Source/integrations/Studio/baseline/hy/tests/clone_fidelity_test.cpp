#include "mtb/ai/clone_fidelity.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace mtb::clone::fidelity;

static FidelityPolicy policy() {
    FidelityPolicy p;
    p.domains = {
        {Domain::SceneHierarchy, 1.0, 0.0, Severity::Critical, true},
        {Domain::ObjectTransform, 1.0, 0.001, Severity::Major, true},
        {Domain::BlueprintGraph, 1.0, 0.0, Severity::Critical, true}
    };
    p.passThreshold = 99.0;
    p.warningThreshold = 95.0;
    return p;
}

static std::vector<SemanticFact> originalFacts() {
    return {
        {Domain::SceneHierarchy, "root", "parent", "none", 0.0, false},
        {Domain::ObjectTransform, "player", "position.x", {}, 10.0, true},
        {Domain::BlueprintGraph, "graph-1", "edge-count", "4", 0.0, false}
    };
}

int main() {
    const auto original = originalFacts();
    auto exact = compareSemanticSnapshots(original, original, policy());
    assert(exact.valid && exact.passed);
    assert(std::abs(exact.scorePct - 100.0) < 1e-9);

    auto withinTolerance = original;
    withinTolerance[1].numericValue = 10.0005;
    auto tolerated = compareSemanticSnapshots(original, withinTolerance, policy());
    assert(tolerated.passed);

    auto transformMismatch = original;
    transformMismatch[1].numericValue = 10.01;
    auto transformReport = compareSemanticSnapshots(original, transformMismatch, policy());
    assert(transformReport.valid && !transformReport.passed);
    assert(!transformReport.differences.empty());
    assert(transformReport.differences[0].kind == DifferenceKind::NumericOutOfTolerance);

    auto missingCritical = original;
    missingCritical.erase(missingCritical.begin() + 2);
    auto missingReport = compareSemanticSnapshots(original, missingCritical, policy());
    assert(!missingReport.passed);
    assert(missingReport.blockedByCriticalDifference);

    auto extra = original;
    extra.push_back({Domain::SceneHierarchy, "unexpected-node", "parent", "root", 0.0, false});
    auto extraReport = compareSemanticSnapshots(original, extra, policy());
    assert(!extraReport.passed);

    auto duplicate = original;
    duplicate.push_back(original.front());
    auto duplicateReport = compareSemanticSnapshots(duplicate, original, policy());
    assert(!duplicateReport.valid);

    auto invalidNumber = original;
    invalidNumber[1].numericValue = std::nan("");
    auto invalidReport = compareSemanticSnapshots(invalidNumber, original, policy());
    assert(!invalidReport.valid);

    auto missingDomainPolicy = policy();
    missingDomainPolicy.domains.pop_back();
    auto noPolicy = compareSemanticSnapshots(original, original, missingDomainPolicy);
    assert(!noPolicy.valid);

    std::cout << "MTB clone fidelity tests passed\n";
}
