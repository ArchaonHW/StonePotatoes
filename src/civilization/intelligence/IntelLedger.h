// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Intelligence {

/** Caller-defined information record; IDs and type have no engine semantics. */
struct IntelRecord {
    std::string id;
    std::string sourceId;
    std::string targetId;
    std::uint64_t observedTurn = 0;
    double confidence = 1.0;
    std::string informationType;
};

struct IntelLedgerState {
    std::uint64_t currentTurn = 0;
    std::map<std::string, IntelRecord> recordsById;
};

struct IntelDecayPolicy {
    /** Confidence multiplier applied once per elapsed turn, in [0, 1]. */
    double confidenceMultiplierPerTurn = 1.0;
};

/** Explicit allowlists; an empty list grants no visibility for that field. */
struct IntelVisibilityPolicy {
    std::vector<std::string> allowedSourceIds;
    std::vector<std::string> allowedTargetIds;
    std::vector<std::string> allowedInformationTypes;
    double minimumConfidence = 0.0;
    std::optional<std::uint64_t> maximumAgeTurns;
    bool includeStale = false;
};

struct VisibleIntelRecord {
    IntelRecord record;
    std::uint64_t ageTurns = 0;
    bool stale = false;
};

IntelLedgerState BeginIntelLedger(std::uint64_t initialTurn = 0);

/** Add a unique, validated record without changing the caller's state. */
IntelLedgerState RecordIntel(const IntelLedgerState& state,
                             const IntelRecord& record);

/** Advance time monotonically and decay all confidence values. */
IntelLedgerState AdvanceIntelLedger(const IntelLedgerState& state,
                                    std::uint64_t targetTurn,
                                    const IntelDecayPolicy& policy);

/** Return deterministic, allowlisted results and mark records past their age. */
std::vector<VisibleIntelRecord> QueryVisibleIntel(
    const IntelLedgerState& state, const IntelVisibilityPolicy& policy);

} // namespace Intelligence
} // namespace Civilization
} // namespace StonePotatoes
