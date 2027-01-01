#pragma once
// MTBStudioX Pro V29 — semantic clone-fidelity comparison.
// Pure deterministic comparison of normalized facts supplied by project adapters.
// Does not parse proprietary asset formats or execute project code.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace mtb::clone::fidelity {

enum class Domain : std::uint8_t {
    SceneHierarchy, ObjectTransform, AnimationSkeleton, AnimationKeyframe,
    BlueprintGraph, MaterialShader, TextureReference, PhysicsSettings,
    GameplayConfiguration, AudioGraph, RenderConfiguration, ProjectMetadata
};

enum class DifferenceKind : std::uint8_t {
    MissingInClone, ExtraInClone, ValueMismatch, NumericOutOfTolerance,
    DuplicateFact, InvalidFact
};

enum class Severity : std::uint8_t { Info, Warning, Major, Critical };

struct SemanticFact {
    Domain domain{Domain::ProjectMetadata};
    std::string entityId;
    std::string property;
    std::string canonicalValue;
    double numericValue{0.0};
    bool numeric{false};
};

struct DomainPolicy {
    Domain domain{Domain::ProjectMetadata};
    double weight{1.0};
    double numericTolerance{0.0};
    Severity mismatchSeverity{Severity::Major};
    bool required{true};
};

struct FidelityPolicy {
    std::vector<DomainPolicy> domains{
        {Domain::SceneHierarchy, 1.5, 0.0, Severity::Critical, true},
        {Domain::ObjectTransform, 1.3, 1e-5, Severity::Major, true},
        {Domain::AnimationSkeleton, 1.5, 0.0, Severity::Critical, true},
        {Domain::AnimationKeyframe, 1.2, 1e-4, Severity::Major, true},
        {Domain::BlueprintGraph, 1.5, 0.0, Severity::Critical, true},
        {Domain::MaterialShader, 1.0, 0.0, Severity::Major, true},
        {Domain::TextureReference, 0.9, 0.0, Severity::Warning, false},
        {Domain::PhysicsSettings, 1.4, 1e-5, Severity::Critical, true},
        {Domain::GameplayConfiguration, 1.5, 0.0, Severity::Critical, true},
        {Domain::AudioGraph, 0.9, 0.0, Severity::Major, false},
        {Domain::RenderConfiguration, 1.0, 0.0, Severity::Major, true},
        {Domain::ProjectMetadata, 0.5, 0.0, Severity::Warning, false}
    };
    double passThreshold{99.0};
    double warningThreshold{95.0};
    bool criticalMismatchBlocksPass{true};
};

struct Difference {
    DifferenceKind kind{DifferenceKind::ValueMismatch};
    Severity severity{Severity::Major};
    Domain domain{Domain::ProjectMetadata};
    std::string entityId;
    std::string property;
    std::string expected;
    std::string actual;
    double absoluteError{0.0};
};

struct DomainScore {
    Domain domain{Domain::ProjectMetadata};
    std::size_t expectedFacts{0};
    std::size_t matchedFacts{0};
    std::size_t differences{0};
    double scorePct{100.0};
};

struct FidelityReport {
    bool valid{true};
    bool passed{false};
    bool blockedByCriticalDifference{false};
    double scorePct{0.0};
    std::vector<DomainScore> domains;
    std::vector<Difference> differences;
    std::string summary;
    explicit operator bool() const noexcept { return valid && passed; }
};

using FactKey = std::tuple<Domain, std::string, std::string>;

inline const DomainPolicy* policyFor(const FidelityPolicy& policy, Domain domain) {
    const auto it = std::find_if(policy.domains.begin(), policy.domains.end(),
        [&](const DomainPolicy& p) { return p.domain == domain; });
    return it == policy.domains.end() ? nullptr : &*it;
}

inline bool validFact(const SemanticFact& fact) {
    if (fact.entityId.empty() || fact.property.empty()) return false;
    return !fact.numeric || std::isfinite(fact.numericValue);
}

inline FidelityReport compareSemanticSnapshots(
    const std::vector<SemanticFact>& original,
    const std::vector<SemanticFact>& reconstructed,
    const FidelityPolicy& policy = {}) {

    FidelityReport report;
    std::map<FactKey, const SemanticFact*> expected;
    std::map<FactKey, const SemanticFact*> actual;

    auto invalid = [&](const SemanticFact& fact, const char* side) {
        report.valid = false;
        report.differences.push_back({DifferenceKind::InvalidFact, Severity::Critical,
            fact.domain, fact.entityId, fact.property, side, {}, 0.0});
    };
    auto insertFacts = [&](const std::vector<SemanticFact>& facts,
                           std::map<FactKey, const SemanticFact*>& index,
                           const char* side) {
        for (const auto& fact : facts) {
            if (!validFact(fact)) {
                invalid(fact, side);
                continue;
            }
            const FactKey key{fact.domain, fact.entityId, fact.property};
            if (!index.emplace(key, &fact).second) {
                report.valid = false;
                report.differences.push_back({DifferenceKind::DuplicateFact,
                    Severity::Critical, fact.domain, fact.entityId, fact.property,
                    "unique fact", side, 0.0});
            }
        }
    };
    insertFacts(original, expected, "original");
    insertFacts(reconstructed, actual, "clone");
    if (!report.valid) {
        report.summary = "Invalid comparison input: fix invalid or duplicate semantic facts before scoring.";
        return report;
    }

    std::set<Domain> domains;
    for (const auto& [key, _] : expected) domains.insert(std::get<0>(key));
    for (const auto& [key, _] : actual) domains.insert(std::get<0>(key));

    double weightedMatched = 0.0;
    double weightedExpected = 0.0;
    for (const auto domain : domains) {
        const auto* dp = policyFor(policy, domain);
        if (!dp) {
            report.valid = false;
            report.summary = "No comparison policy exists for a domain present in the snapshots.";
            return report;
        }
        DomainScore ds;
        ds.domain = domain;
        double domainMatchedWeight = 0.0;
        double domainExpectedWeight = 0.0;

        for (const auto& [key, originalFact] : expected) {
            if (std::get<0>(key) != domain) continue;
            ++ds.expectedFacts;
            domainExpectedWeight += 1.0;
            const auto found = actual.find(key);
            if (found == actual.end()) {
                ++ds.differences;
                report.differences.push_back({DifferenceKind::MissingInClone,
                    dp->mismatchSeverity, domain, originalFact->entityId,
                    originalFact->property, originalFact->canonicalValue, {}, 0.0});
                continue;
            }
            const auto& cloneFact = *found->second;
            bool matches = false;
            double error = 0.0;
            DifferenceKind kind = DifferenceKind::ValueMismatch;
            if (originalFact->numeric && cloneFact.numeric) {
                error = std::abs(originalFact->numericValue - cloneFact.numericValue);
                matches = error <= dp->numericTolerance;
                kind = DifferenceKind::NumericOutOfTolerance;
            } else if (!originalFact->numeric && !cloneFact.numeric) {
                matches = originalFact->canonicalValue == cloneFact.canonicalValue;
            }
            if (matches) {
                ++ds.matchedFacts;
                domainMatchedWeight += 1.0;
            } else {
                ++ds.differences;
                report.differences.push_back({kind, dp->mismatchSeverity, domain,
                    originalFact->entityId, originalFact->property,
                    originalFact->numeric ? std::to_string(originalFact->numericValue)
                                          : originalFact->canonicalValue,
                    cloneFact.numeric ? std::to_string(cloneFact.numericValue)
                                       : cloneFact.canonicalValue,
                    error});
            }
        }
        for (const auto& [key, cloneFact] : actual) {
            if (std::get<0>(key) != domain || expected.contains(key)) continue;
            ++ds.differences;
            report.differences.push_back({DifferenceKind::ExtraInClone,
                dp->mismatchSeverity, domain, cloneFact->entityId,
                cloneFact->property, {}, cloneFact->canonicalValue, 0.0});
        }

        ds.scorePct = ds.expectedFacts == 0 ? 100.0
            : 100.0 * domainMatchedWeight / domainExpectedWeight;
        // Extra clone facts count as a fidelity defect too.
        if (ds.expectedFacts == 0 && ds.differences > 0) ds.scorePct = 0.0;
        else if (ds.expectedFacts > 0 && ds.differences > ds.expectedFacts - ds.matchedFacts)
            ds.scorePct = 100.0 * ds.matchedFacts /
                          static_cast<double>(ds.expectedFacts + ds.differences -
                                              (ds.expectedFacts - ds.matchedFacts));
        report.domains.push_back(ds);

        const double domainWeight = dp->weight * (dp->required ? 1.0 : 0.5);
        weightedMatched += domainWeight * ds.scorePct;
        weightedExpected += domainWeight * 100.0;
    }

    // A required domain missing entirely is a critical reconstruction omission.
    for (const auto& dp : policy.domains) {
        if (dp.required && !domains.contains(dp.domain)) {
            report.differences.push_back({DifferenceKind::MissingInClone,
                Severity::Critical, dp.domain, {}, "domain", "required domain", {}, 0.0});
            report.blockedByCriticalDifference = true;
        }
    }

    for (const auto& difference : report.differences)
        if (difference.severity == Severity::Critical)
            report.blockedByCriticalDifference = true;

    report.scorePct = weightedExpected > 0.0
        ? weightedMatched / (weightedExpected / 100.0) : 100.0;
    report.passed = report.valid &&
        report.scorePct >= policy.passThreshold &&
        !(policy.criticalMismatchBlocksPass && report.blockedByCriticalDifference);

    report.summary = report.passed
        ? "Semantic clone fidelity passed the configured threshold."
        : report.scorePct >= policy.warningThreshold
            ? "Clone is close, but fidelity differences require review before acceptance."
            : "Clone fidelity is below the configured acceptance threshold; repair and re-verify.";
    return report;
}

} // namespace mtb::clone::fidelity
