#include "mtb/ai/resource_budget_ledger.hpp"
#include <cassert>
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>
using namespace mtb::resources;

int main() {
    constexpr std::uint64_t MiB = 1024ULL * 1024ULL;
    Config cfg;
    cfg.physicalBudgetBytes = 1024 * MiB;
    cfg.usableBudgetBytes = 800 * MiB;
    cfg.warningBytes = 500 * MiB;
    cfg.highBytes = 650 * MiB;
    cfg.criticalBytes = 750 * MiB;
    ResourceBudgetLedger ledger(cfg);
    assert(ledger.validConfiguration());

    assert(ledger.setCategoryLimit(Category::Rendering, 300 * MiB));
    auto render = ledger.reserve(Category::Rendering, 200 * MiB, "viewport-main");
    assert(render);
    assert(!ledger.reserve(Category::Rendering, 101 * MiB, "viewport-extra"));
    assert(!ledger.reserve(Category::Physics, 0, "zero"));
    assert(!ledger.reserve(Category::Physics, 1 * MiB, ""));
    assert(ledger.reserve(Category::AIModels, 300 * MiB, "model-primary"));
    assert(ledger.reserve(Category::Assets, 10 * MiB, "asset-import"));

    auto s = ledger.snapshot();
    assert(s.reservedBytes == 510 * MiB);
    assert(s.availableBytes == 290 * MiB);
    assert(s.pressure == Pressure::Elevated);
    assert(s.activeReservations == 3);
    assert(s.peakReservedBytes == 510 * MiB);

    assert(!ledger.reserve(Category::Other, 291 * MiB, "over-budget"));
    assert(!ledger.reserve(Category::Other, 1 * MiB, "viewport-main"));
    auto found = ledger.find(render.reservationId);
    assert(found && found->owner == "viewport-main");
    assert(found->bytes == 200 * MiB);

    assert(ledger.release(render.reservationId));
    assert(!ledger.release(render.reservationId));
    assert(ledger.releaseOwner("model-primary"));
    assert(!ledger.releaseOwner("missing"));
    s = ledger.snapshot();
    assert(s.reservedBytes == 10 * MiB);
    assert(s.pressure == Pressure::Normal);

    Config invalid = cfg;
    invalid.usableBudgetBytes = invalid.physicalBudgetBytes + 1;
    ResourceBudgetLedger bad(invalid);
    assert(!bad.validConfiguration());
    assert(bad.reserve(Category::Other, 1, "bad").error ==
           ReserveError::InvalidConfiguration);

    // Concurrent reservations must not oversubscribe the shared UMA budget.
    Config small;
    small.physicalBudgetBytes = 1000;
    small.usableBudgetBytes = 1000;
    small.warningBytes = 700;
    small.highBytes = 800;
    small.criticalBytes = 900;
    ResourceBudgetLedger concurrent(small);
    std::vector<std::thread> threads;
    std::atomic<int> accepted{0};
    for (int i = 0; i < 20; ++i) {
        threads.emplace_back([&, i] {
            auto r = concurrent.reserve(Category::Rendering, 100,
                                        "gpu-job-" + std::to_string(i));
            if (r) ++accepted;
        });
    }
    for (auto& t : threads) t.join();
    assert(accepted.load() == 10);
    assert(concurrent.snapshot().reservedBytes == 1000);
    assert(concurrent.snapshot().availableBytes == 0);
    assert(concurrent.snapshot().pressure == Pressure::Critical);

    std::cout << "MTB resource budget ledger tests passed\n";
}
