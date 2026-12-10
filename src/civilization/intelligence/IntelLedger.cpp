// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "IntelLedger.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace StonePotatoes {
namespace Civilization {
namespace Intelligence {
namespace {

bool Contains(const std::vector<std::string>& values,
              const std::string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

void ValidateRecord(const IntelRecord& record) {
    if (record.id.empty() || record.sourceId.empty() || record.targetId.empty() ||
        record.informationType.empty() || !std::isfinite(record.confidence) ||
        record.confidence < 0.0 || record.confidence > 1.0) {
        throw std::invalid_argument(
            "intel IDs and type must be nonempty and confidence finite in [0,1]");
    }
}

void ValidateState(const IntelLedgerState& state) {
    for (const auto& [id, record] : state.recordsById) {
        ValidateRecord(record);
        if (id != record.id || record.observedTurn > state.currentTurn) {
            throw std::invalid_argument("intel ledger state is inconsistent");
        }
    }
}

double DecayMultiplier(double perTurn, std::uint64_t elapsedTurns) {
    double multiplier = 1.0;
    double factor = perTurn;
    while (elapsedTurns > 0) {
        if ((elapsedTurns & 1U) != 0) multiplier *= factor;
        elapsedTurns >>= 1U;
        if (elapsedTurns > 0) factor *= factor;
    }
    return multiplier;
}

} // namespace

IntelLedgerState BeginIntelLedger(std::uint64_t initialTurn) {
    IntelLedgerState state;
    state.currentTurn = initialTurn;
    return state;
}

IntelLedgerState RecordIntel(const IntelLedgerState& state,
                             const IntelRecord& record) {
    ValidateState(state);
    ValidateRecord(record);
    if (record.observedTurn > state.currentTurn) {
        throw std::invalid_argument("intel observation cannot be from the future");
    }
    IntelLedgerState next = state;
    if (!next.recordsById.emplace(record.id, record).second) {
        throw std::invalid_argument("intel record IDs must be unique");
    }
    return next;
}

IntelLedgerState AdvanceIntelLedger(const IntelLedgerState& state,
                                    std::uint64_t targetTurn,
                                    const IntelDecayPolicy& policy) {
    ValidateState(state);
    if (targetTurn < state.currentTurn) {
        throw std::invalid_argument("intel ledger time cannot move backward");
    }
    if (!std::isfinite(policy.confidenceMultiplierPerTurn) ||
        policy.confidenceMultiplierPerTurn < 0.0 ||
        policy.confidenceMultiplierPerTurn > 1.0) {
        throw std::invalid_argument(
            "intel confidence decay multiplier must be finite in [0,1]");
    }

    IntelLedgerState next = state;
    const auto elapsed = targetTurn - state.currentTurn;
    const double multiplier =
        DecayMultiplier(policy.confidenceMultiplierPerTurn, elapsed);
    for (auto& [id, record] : next.recordsById) {
        (void)id;
        record.confidence = std::clamp(record.confidence * multiplier, 0.0, 1.0);
    }
    next.currentTurn = targetTurn;
    return next;
}

std::vector<VisibleIntelRecord> QueryVisibleIntel(
    const IntelLedgerState& state, const IntelVisibilityPolicy& policy) {
    ValidateState(state);
    if (!std::isfinite(policy.minimumConfidence) ||
        policy.minimumConfidence < 0.0 || policy.minimumConfidence > 1.0) {
        throw std::invalid_argument(
            "intel query minimum confidence must be finite in [0,1]");
    }

    std::vector<VisibleIntelRecord> visible;
    for (const auto& [id, record] : state.recordsById) {
        (void)id;
        if (!Contains(policy.allowedSourceIds, record.sourceId) ||
            !Contains(policy.allowedTargetIds, record.targetId) ||
            !Contains(policy.allowedInformationTypes, record.informationType) ||
            record.confidence < policy.minimumConfidence) {
            continue;
        }
        const auto age = state.currentTurn - record.observedTurn;
        const bool stale = policy.maximumAgeTurns.has_value() &&
                           age > *policy.maximumAgeTurns;
        if (stale && !policy.includeStale) continue;
        visible.push_back({record, age, stale});
    }
    return visible;
}

} // namespace Intelligence
} // namespace Civilization
} // namespace StonePotatoes
