// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Military {

/** Inputs for a deterministic, simultaneous single-volley engagement. */
struct EngagementConfig {
    float attackerUnits = 0.0f;
    float defenderUnits = 0.0f;
    float attackerDamagePerUnit = 0.0f;
    float defenderDamagePerUnit = 0.0f;
    // Damage points required to remove one unit on the respective side.
    float attackerDurability = 1.0f;
    float defenderDurability = 1.0f;
    // [0, 1] outgoing damage factors; 0 disables attacks from that side.
    float attackerMoraleFactor = 1.0f;
    float defenderMoraleFactor = 1.0f;
    // [0, 1] fraction of incoming damage prevented by local terrain.
    float attackerTerrainDamageReduction = 0.0f;
    float defenderTerrainDamageReduction = 0.0f;
};

/** Aggregate losses and survivors after both sides exchange one volley. */
struct EngagementResult {
    float attackerLosses = 0.0f;
    float defenderLosses = 0.0f;
    float survivingAttackers = 0.0f;
    float survivingDefenders = 0.0f;
};

/** Aggregate losses and survivors after a bounded multi-round battle. */
struct BattleResult {
    float attackerLosses = 0.0f;
    float defenderLosses = 0.0f;
    float survivingAttackers = 0.0f;
    float survivingDefenders = 0.0f;
    std::uint32_t roundsCompleted = 0;
};

/** A homogeneous unit type/stack participating in an initiative battle. */
struct BattleUnitGroup {
    // Stable type identifier; ties use the lower ID, attackers before
    // defenders only when both sides use the same ID.
    std::uint32_t stableId = 0;
    float units = 0.0f;
    float attackPerUnit = 0.0f;
    // Damage points required to remove one unit in this group.
    float defense = 1.0f;
    float initiative = 0.0f;
};

struct InitiativeBattleConfig {
    std::vector<BattleUnitGroup> attackers;
    std::vector<BattleUnitGroup> defenders;
};

struct InitiativeBattleResult {
    std::vector<BattleUnitGroup> survivingAttackers;
    std::vector<BattleUnitGroup> survivingDefenders;
    float attackerLosses = 0.0f;
    float defenderLosses = 0.0f;
    std::uint32_t roundsCompleted = 0;
};

inline constexpr std::uint32_t MaxBattleRounds = 10000;

/** Resolve one simultaneous volley; losses are bounded by each side's units. */
EngagementResult ResolveEngagement(const EngagementConfig& config);

/**
 * Repeat simultaneous volleys until a side is eliminated or maxRounds is met.
 * Throws if maxRounds exceeds MaxBattleRounds.
 */
BattleResult ResolveBattle(const EngagementConfig& config,
                           std::uint32_t maxRounds);

/**
 * Resolve deterministic, sequential unit-group actions. Each living group
 * acts once per round in descending initiative, then ascending stable ID;
 * equal IDs across sides break in favor of attackers. Each action targets the
 * living opposing group with the lowest defense, then lowest stable ID.
 */
InitiativeBattleResult ResolveInitiativeBattle(
    const InitiativeBattleConfig& config, std::uint32_t maxRounds);

} // namespace Military
} // namespace Civilization
} // namespace StonePotatoes
