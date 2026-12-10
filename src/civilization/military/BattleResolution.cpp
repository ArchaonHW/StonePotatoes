// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/military/BattleResolution.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace StonePotatoes {
namespace Civilization {
namespace Military {
namespace {

void ValidateEngagement(const EngagementConfig& config) {
    if (!std::isfinite(config.attackerUnits) || config.attackerUnits < 0.0f ||
        !std::isfinite(config.defenderUnits) || config.defenderUnits < 0.0f ||
        !std::isfinite(config.attackerDamagePerUnit) ||
        config.attackerDamagePerUnit < 0.0f ||
        !std::isfinite(config.defenderDamagePerUnit) ||
        config.defenderDamagePerUnit < 0.0f ||
        !std::isfinite(config.attackerDurability) ||
        config.attackerDurability <= 0.0f ||
        !std::isfinite(config.defenderDurability) ||
        config.defenderDurability <= 0.0f ||
        !std::isfinite(config.attackerMoraleFactor) ||
        config.attackerMoraleFactor < 0.0f ||
        config.attackerMoraleFactor > 1.0f ||
        !std::isfinite(config.defenderMoraleFactor) ||
        config.defenderMoraleFactor < 0.0f ||
        config.defenderMoraleFactor > 1.0f ||
        !std::isfinite(config.attackerTerrainDamageReduction) ||
        config.attackerTerrainDamageReduction < 0.0f ||
        config.attackerTerrainDamageReduction > 1.0f ||
        !std::isfinite(config.defenderTerrainDamageReduction) ||
        config.defenderTerrainDamageReduction < 0.0f ||
        config.defenderTerrainDamageReduction > 1.0f) {
        throw std::invalid_argument("invalid engagement configuration");
    }
}

EngagementResult ResolveEngagementUnchecked(const EngagementConfig& config) {
    const double attackerLosses = std::min(
        static_cast<double>(config.attackerUnits),
        static_cast<double>(config.defenderUnits) *
            config.defenderDamagePerUnit * config.defenderMoraleFactor *
            (1.0 - config.attackerTerrainDamageReduction) /
            config.attackerDurability);
    const double defenderLosses = std::min(
        static_cast<double>(config.defenderUnits),
        static_cast<double>(config.attackerUnits) *
            config.attackerDamagePerUnit * config.attackerMoraleFactor *
            (1.0 - config.defenderTerrainDamageReduction) /
            config.defenderDurability);

    return {
        static_cast<float>(attackerLosses),
        static_cast<float>(defenderLosses),
        static_cast<float>(config.attackerUnits - attackerLosses),
        static_cast<float>(config.defenderUnits - defenderLosses),
    };
}

} // namespace

EngagementResult ResolveEngagement(const EngagementConfig& config) {
    ValidateEngagement(config);
    return ResolveEngagementUnchecked(config);
}

InitiativeBattleResult ResolveInitiativeBattle(
    const InitiativeBattleConfig& config, std::uint32_t maxRounds) {
    if (maxRounds > MaxBattleRounds) {
        throw std::invalid_argument("battle round limit exceeds supported maximum");
    }

    InitiativeBattleResult result;
    result.survivingAttackers = config.attackers;
    result.survivingDefenders = config.defenders;
    double initialAttackers = 0.0;
    double initialDefenders = 0.0;
    auto validateSide = [&](const std::vector<BattleUnitGroup>& groups,
                            double& total) {
        std::unordered_set<std::uint32_t> sideIds;
        for (const BattleUnitGroup& group : groups) {
            if (!std::isfinite(group.units) || group.units < 0.0f ||
                !std::isfinite(group.attackPerUnit) ||
                group.attackPerUnit < 0.0f || !std::isfinite(group.defense) ||
                group.defense <= 0.0f || !std::isfinite(group.initiative)) {
                throw std::invalid_argument("invalid battle unit group");
            }
            total += group.units;
            if (!std::isfinite(total) ||
                total > std::numeric_limits<float>::max()) {
                throw std::invalid_argument("battle force exceeds supported size");
            }
            if (!sideIds.insert(group.stableId).second) {
                throw std::invalid_argument(
                    "battle unit stable IDs must be unique within each force");
            }
        }
    };
    validateSide(config.attackers, initialAttackers);
    validateSide(config.defenders, initialDefenders);

    struct Action {
        bool attacker;
        std::size_t index;
        float initiative;
        std::uint32_t stableId;
    };
    std::vector<Action> actions;
    actions.reserve(config.attackers.size() + config.defenders.size());
    for (std::size_t i = 0; i < config.attackers.size(); ++i) {
        const auto& group = config.attackers[i];
        actions.push_back({true, i, group.initiative, group.stableId});
    }
    for (std::size_t i = 0; i < config.defenders.size(); ++i) {
        const auto& group = config.defenders[i];
        actions.push_back({false, i, group.initiative, group.stableId});
    }
    std::sort(actions.begin(), actions.end(), [](const Action& lhs,
                                                 const Action& rhs) {
        if (lhs.initiative != rhs.initiative)
            return lhs.initiative > rhs.initiative;
        if (lhs.stableId != rhs.stableId)
            return lhs.stableId < rhs.stableId;
        return lhs.attacker && !rhs.attacker;
    });

    double attackerLosses = 0.0;
    double defenderLosses = 0.0;
    for (; result.roundsCompleted < maxRounds; ++result.roundsCompleted) {
        const double lossesBeforeRound = attackerLosses + defenderLosses;
        const bool attackersAlive = std::any_of(
            result.survivingAttackers.begin(), result.survivingAttackers.end(),
            [](const auto& group) { return group.units > 0.0f; });
        const bool defendersAlive = std::any_of(
            result.survivingDefenders.begin(), result.survivingDefenders.end(),
            [](const auto& group) { return group.units > 0.0f; });
        if (!attackersAlive || !defendersAlive) break;

        for (const Action& action : actions) {
            auto& actors = action.attacker ? result.survivingAttackers
                                           : result.survivingDefenders;
            auto& targets = action.attacker ? result.survivingDefenders
                                            : result.survivingAttackers;
            BattleUnitGroup& actor = actors[action.index];
            if (actor.units <= 0.0f) continue;
            auto target = targets.end();
            for (auto it = targets.begin(); it != targets.end(); ++it) {
                if (it->units <= 0.0f) continue;
                if (target == targets.end() || it->defense < target->defense ||
                    (it->defense == target->defense &&
                     it->stableId < target->stableId)) {
                    target = it;
                }
            }
            if (target == targets.end()) continue;
            const double losses = std::min(
                static_cast<double>(target->units),
                static_cast<double>(actor.units) * actor.attackPerUnit /
                    target->defense);
            target->units = static_cast<float>(target->units - losses);
            (action.attacker ? defenderLosses : attackerLosses) += losses;
        }
        const bool noLosses = attackerLosses + defenderLosses == lossesBeforeRound;
        // Damage-free forces need not consume the remaining caller round limit.
        if (noLosses) {
            ++result.roundsCompleted;
            break;
        }
    }

    result.attackerLosses = static_cast<float>(attackerLosses);
    result.defenderLosses = static_cast<float>(defenderLosses);
    return result;
}

BattleResult ResolveBattle(const EngagementConfig& config,
                           std::uint32_t maxRounds) {
    ValidateEngagement(config);
    if (maxRounds > MaxBattleRounds) {
        throw std::invalid_argument("battle round limit exceeds supported maximum");
    }

    float remainingAttackers = config.attackerUnits;
    float remainingDefenders = config.defenderUnits;
    std::uint32_t roundsCompleted = 0;
    while (roundsCompleted < maxRounds && remainingAttackers > 0.0f &&
           remainingDefenders > 0.0f) {
        EngagementConfig volleyConfig = config;
        volleyConfig.attackerUnits = remainingAttackers;
        volleyConfig.defenderUnits = remainingDefenders;
        const EngagementResult volley =
            ResolveEngagementUnchecked(volleyConfig);
        remainingAttackers = volley.survivingAttackers;
        remainingDefenders = volley.survivingDefenders;
        ++roundsCompleted;
        if (volley.attackerLosses == 0.0f && volley.defenderLosses == 0.0f) {
            break;
        }
    }

    return {config.attackerUnits - remainingAttackers,
            config.defenderUnits - remainingDefenders,
            remainingAttackers,
            remainingDefenders,
            roundsCompleted};
}

} // namespace Military
} // namespace Civilization
} // namespace StonePotatoes
