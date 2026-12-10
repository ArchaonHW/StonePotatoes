// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/intelligence/IntelLedger.h"

#include <cmath>
#include <limits>
#include <stdexcept>

using namespace StonePotatoes::Civilization::Intelligence;

namespace {

bool RejectsRecord(const IntelLedgerState& state, const IntelRecord& record) {
    try {
        (void)RecordIntel(state, record);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

int main() {
    auto ledger = BeginIntelLedger();
    ledger = RecordIntel(
        ledger, {"report-1", "scout-a", "region-west", 0, 0.8, "population"});
    ledger = RecordIntel(
        ledger, {"report-2", "scout-b", "region-west", 0, 0.4, "supply"});

    const auto updated = AdvanceIntelLedger(ledger, 2, {0.5});
    if (updated.currentTurn != 2 ||
        std::fabs(updated.recordsById.at("report-1").confidence - 0.2) > 1e-12 ||
        std::fabs(updated.recordsById.at("report-2").confidence - 0.1) > 1e-12) {
        return 1;
    }

    IntelVisibilityPolicy policy;
    policy.allowedSourceIds = {"scout-a"};
    policy.allowedTargetIds = {"region-west"};
    policy.allowedInformationTypes = {"population"};
    policy.minimumConfidence = 0.15;
    policy.maximumAgeTurns = 1;
    policy.includeStale = true;
    const auto stale = QueryVisibleIntel(updated, policy);
    if (stale.size() != 1 || stale.front().record.id != "report-1" ||
        stale.front().ageTurns != 2 || !stale.front().stale) {
        return 2;
    }
    policy.includeStale = false;
    if (!QueryVisibleIntel(updated, policy).empty()) return 3;
    policy.includeStale = true;
    policy.allowedSourceIds.clear();
    if (!QueryVisibleIntel(updated, policy).empty()) return 4;

    bool duplicateRejected = false;
    try {
        (void)RecordIntel(ledger,
                         {"report-1", "scout-a", "region-west", 0, 0.5, "population"});
    } catch (const std::invalid_argument&) {
        duplicateRejected = true;
    }
    bool timeRejected = false;
    try {
        (void)AdvanceIntelLedger(updated, 1, {0.5});
    } catch (const std::invalid_argument&) {
        timeRejected = true;
    }
    bool futureObservationRejected = false;
    try {
        (void)RecordIntel(ledger,
                         {"future", "scout-a", "region-west", 1, 0.5, "population"});
    } catch (const std::invalid_argument&) {
        futureObservationRejected = true;
    }
    bool badPolicyRejected = false;
    try {
        (void)AdvanceIntelLedger(ledger, 1, {1.1});
    } catch (const std::invalid_argument&) {
        badPolicyRejected = true;
    }
    if (!duplicateRejected || !timeRejected || !futureObservationRejected ||
        !badPolicyRejected) {
        return 5;
    }

    if (!RejectsRecord(ledger, {"", "scout-a", "region-west", 0, 0.5,
                                "population"}) ||
        !RejectsRecord(ledger, {"empty-source", "", "region-west", 0, 0.5,
                                "population"}) ||
        !RejectsRecord(ledger, {"empty-target", "scout-a", "", 0, 0.5,
                                "population"}) ||
        !RejectsRecord(ledger, {"empty-type", "scout-a", "region-west", 0,
                                0.5, ""}) ||
        !RejectsRecord(ledger, {"bad-confidence", "scout-a", "region-west",
                                0, std::numeric_limits<double>::infinity(),
                                "population"})) {
        return 6;
    }
    policy.allowedSourceIds = {"scout-a"};
    policy.allowedTargetIds = {"region-west"};
    policy.allowedInformationTypes = {"population"};
    policy.minimumConfidence = 1.1;
    bool badQueryRejected = false;
    try {
        (void)QueryVisibleIntel(updated, policy);
    } catch (const std::invalid_argument&) {
        badQueryRejected = true;
    }
    if (!badQueryRejected) return 7;
    return 0;
}
