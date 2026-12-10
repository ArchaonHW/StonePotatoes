// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/military/BattleResolution.h"

#include <cmath>
#include <limits>
#include <stdexcept>

using namespace StonePotatoes::Civilization::Military;

int main() {
    InitiativeBattleConfig config;
    config.attackers = {{20, 1.0f, 10.0f, 1.0f, 5.0f}};
    config.defenders = {{10, 1.0f, 10.0f, 1.0f, 1.0f}};
    auto result = ResolveInitiativeBattle(config, 3);
    if (result.roundsCompleted != 1 || result.attackerLosses != 0.0f ||
        result.defenderLosses != 1.0f ||
        result.survivingAttackers[0].units != 1.0f ||
        result.survivingDefenders[0].units != 0.0f) return 1;

    // Equal initiative uses the lower stable ID first.
    config.attackers = {{20, 1.0f, 2.0f, 1.0f, 3.0f}};
    config.defenders = {{10, 1.0f, 2.0f, 1.0f, 3.0f}};
    result = ResolveInitiativeBattle(config, 2);
    if (result.attackerLosses != 1.0f || result.defenderLosses != 0.0f) return 2;

    // When the stable IDs are shared across sides, attackers act first.
    config.attackers = {{7, 1.0f, 2.0f, 1.0f, 3.0f}};
    config.defenders = {{7, 1.0f, 2.0f, 1.0f, 3.0f}};
    result = ResolveInitiativeBattle(config, 2);
    if (result.attackerLosses != 0.0f || result.defenderLosses != 1.0f) return 3;

    // Different defenses change target choice and casualties are capped.
    config.attackers = {{4, 2.0f, 10.0f, 5.0f, 10.0f}};
    config.defenders = {{1, 3.0f, 0.0f, 2.0f, 1.0f},
                        {2, 4.0f, 0.0f, 4.0f, 0.0f}};
    result = ResolveInitiativeBattle(config, 1);
    if (std::fabs(result.defenderLosses - 3.0f) > 1e-5f ||
        result.attackerLosses != 0.0f ||
        result.survivingDefenders[0].units != 0.0f ||
        result.survivingDefenders[1].units != 4.0f ||
        result.defenderLosses > 7.0f || result.attackerLosses > 2.0f) return 4;

    bool rejectedDuplicateId = false;
    config.attackers = {{1, 1.0f, 1.0f, 1.0f, 0.0f},
                        {1, 1.0f, 1.0f, 1.0f, 0.0f}};
    config.defenders.clear();
    try { (void)ResolveInitiativeBattle(config, 1); }
    catch (const std::invalid_argument&) { rejectedDuplicateId = true; }
    if (!rejectedDuplicateId) return 5;

    bool rejectedNonFinite = false;
    config.attackers = {{1, 1.0f, 1.0f, 1.0f,
                         std::numeric_limits<float>::infinity()}};
    try { (void)ResolveInitiativeBattle(config, 1); }
    catch (const std::invalid_argument&) { rejectedNonFinite = true; }
    if (!rejectedNonFinite) return 6;

    bool rejectedRoundLimit = false;
    try { (void)ResolveInitiativeBattle({}, MaxBattleRounds + 1); }
    catch (const std::invalid_argument&) { rejectedRoundLimit = true; }
    if (!rejectedRoundLimit) return 7;
    return 0;
}
