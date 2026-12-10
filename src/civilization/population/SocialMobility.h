// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include <map>
#include <string>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Population {

/** A game-defined group label and its initial population. */
struct SocialGroupDefinition {
    std::string id;
    double initialPopulation = 0.0;
};

/** Fraction of a source group's start-of-turn population moving per turn. */
struct SocialMobilityRate {
    std::string fromGroupId;
    std::string toGroupId;
    double ratePerTurn = 0.0;
};

struct SocialPopulationState {
    std::map<std::string, double> populationByGroup;
};

struct SocialGroupTurnStats {
    std::string groupId;
    double populationAtStart = 0.0;
    double inflow = 0.0;
    double outflow = 0.0;
    double populationAtEnd = 0.0;
};

struct SocialPopulationUpdate {
    SocialPopulationState state;
    std::vector<SocialGroupTurnStats> groups;
    double totalPopulationAtStart = 0.0;
    double totalPopulationAtEnd = 0.0;
};

/** Validate group IDs and finite, nonnegative starting populations. */
SocialPopulationState BuildSocialPopulationState(
    const std::vector<SocialGroupDefinition>& groups);

/**
 * Apply a directed, caller-supplied mobility matrix for one turn. Rates are
 * fractions of each source group's start-of-turn population and their sum
 * cannot exceed one for a source. Groups are generic IDs only; the game owns
 * their meaning, rates, and any non-mobility population changes.
 */
SocialPopulationUpdate AdvanceSocialPopulation(
    const SocialPopulationState& state,
    const std::vector<SocialMobilityRate>& mobilityRates);

} // namespace Population
} // namespace Civilization
} // namespace StonePotatoes
