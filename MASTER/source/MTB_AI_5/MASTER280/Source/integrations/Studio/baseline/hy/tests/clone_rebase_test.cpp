#include "mtb/ai/clone_rebase.hpp"
#include <cassert>
#include <iostream>

using namespace mtb::clone;
static const std::string H0 =
 "0000000000000000000000000000000000000000000000000000000000000000";
static const std::string H1 =
 "1111111111111111111111111111111111111111111111111111111111111111";
static const std::string H2 =
 "2222222222222222222222222222222222222222222222222222222222222222";

static RevisionEntry e(std::string id, std::string hash) {
    const auto path = "src/" + id + ".cpp";
    return {std::move(id), path, std::move(hash)};
}
static CompareRequest baseRequest() {
    return {
        {e("same", H0), e("source-change", H0), e("local-change", H0),
         e("conflict", H0), e("deleted-upstream", H0)},
        {e("same", H0), e("source-change", H1), e("local-change", H0),
         e("conflict", H1), e("source-added", H2)},
        {e("same", H0), e("source-change", H0), e("local-change", H2),
         e("conflict", H2), e("deleted-upstream", H0), e("destination-only", H2)},
        {}, false
    };
}
int main() {
    auto r = compareRevisions(baseRequest());
    assert(r && r.conflicts == 1);
    assert(r.sourceChanges == 3);
    assert(r.destinationChanges == 2);

    auto find = [&](const char* id) -> const DiffEntry& {
        for (const auto& x : r.entries) if (x.id == id) return x;
        assert(false); return r.entries.front();
    };
    assert(find("same").kind == DiffKind::Unchanged);
    assert(find("source-change").action == RebaseAction::CopySourceToDestination);
    assert(find("local-change").action == RebaseAction::KeepDestination);
    assert(find("conflict").action == RebaseAction::RequireManualResolution);
    assert(find("source-added").kind == DiffKind::SourceAdded);
    assert(find("destination-only").kind == DiffKind::DestinationOnly);
    assert(find("deleted-upstream").action == RebaseAction::KeepDestination);

    auto selected = baseRequest();
    selected.selectedIds = {"source-change"};
    r = compareRevisions(selected);
    assert(r && r.entries.size() == 7);
    for (const auto& x : r.entries)
        if (x.id != "source-change") assert(x.action == RebaseAction::IgnoreUnselected);

    auto deletes = baseRequest();
    deletes.allowSourceDeletes = true;
    r = compareRevisions(deletes);
    assert(r);
    for (const auto& x : r.entries)
        if (x.id == "deleted-upstream") assert(x.action == RebaseAction::DeleteDestination);

    auto bad = baseRequest();
    bad.source.push_back(e("same", H2));
    r = compareRevisions(bad);
    assert(!r && !r.error.empty());

    auto badPath = baseRequest();
    badPath.destination[0].relativePath = "../escape";
    r = compareRevisions(badPath);
    assert(!r);

    auto badHash = baseRequest();
    badHash.base[0].sha256 = "not-a-sha";
    r = compareRevisions(badHash);
    assert(!r);

    auto unknown = baseRequest();
    unknown.selectedIds = {"missing"};
    r = compareRevisions(unknown);
    assert(!r);

    std::cout << "MTB clone three-way comparison/rebase tests passed\n";
}
