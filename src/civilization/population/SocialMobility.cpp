// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "SocialMobility.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace StonePotatoes {
namespace Civilization {
namespace Population {

SocialPopulationState BuildSocialPopulationState(
    const std::vector<SocialGroupDefinition>& groups) {
    if (groups.empty()) {
        throw std::invalid_argument("social population requires at least one group");
    }
    SocialPopulationState state;
    for (const auto& group : groups) {
        if (group.id.empty() || !std::isfinite(group.initialPopulation) ||
            group.initialPopulation < 0.0 ||
            !state.populationByGroup
                 .emplace(group.id, group.initialPopulation)
                 .second) {
            throw std::invalid_argument(
                "social group IDs must be nonempty and unique with finite nonnegative population");
        }
    }
    return state;
}

SocialPopulationUpdate AdvanceSocialPopulation(
    const SocialPopulationState& state,
    const std::vector<SocialMobilityRate>& mobilityRates) {
    if (state.populationByGroup.empty()) {
        throw std::invalid_argument("social population state must contain groups");
    }
    for (const auto& [id, population] : state.populationByGroup) {
        if (id.empty() || !std::isfinite(population) || population < 0.0) {
            throw std::invalid_argument("social population state is invalid");
        }
    }

    auto sortedRates = mobilityRates;
    std::sort(sortedRates.begin(), sortedRates.end(),
              [](const auto& left, const auto& right) {
                  return std::tie(left.fromGroupId, left.toGroupId) <
                         std::tie(right.fromGroupId, right.toGroupId);
              });

    std::map<std::string, double> outgoingRateByGroup;
    std::map<std::string, double> inflowByGroup;
    std::map<std::string, double> outflowByGroup;
    std::set<std::pair<std::string, std::string>> edges;
    for (const auto& rate : sortedRates) {
        if (state.populationByGroup.count(rate.fromGroupId) == 0 ||
            state.populationByGroup.count(rate.toGroupId) == 0 ||
            rate.fromGroupId == rate.toGroupId ||
            !std::isfinite(rate.ratePerTurn) || rate.ratePerTurn < 0.0 ||
            rate.ratePerTurn > 1.0 ||
            !edges.emplace(rate.fromGroupId, rate.toGroupId).second) {
            throw std::invalid_argument("social mobility matrix contains an invalid edge");
        }
        double& totalRate = outgoingRateByGroup[rate.fromGroupId];
        totalRate += rate.ratePerTurn;
        if (!std::isfinite(totalRate) || totalRate > 1.0) {
            throw std::invalid_argument(
                "outgoing mobility rates cannot exceed one per source group");
        }
        const double sourcePopulation =
            state.populationByGroup.at(rate.fromGroupId);
        const double people = sourcePopulation * rate.ratePerTurn;
        if (!std::isfinite(people)) {
            throw std::overflow_error("social mobility flow overflowed");
        }
        outflowByGroup[rate.fromGroupId] += people;
        inflowByGroup[rate.toGroupId] += people;
    }

    SocialPopulationUpdate update;
    update.state.populationByGroup.clear();
    for (const auto& [id, population] : state.populationByGroup) {
        update.totalPopulationAtStart += population;
        const double remainingShare = 1.0 - outgoingRateByGroup[id];
        const double endingPopulation =
            population * remainingShare + inflowByGroup[id];
        if (!std::isfinite(endingPopulation) || endingPopulation < 0.0) {
            throw std::overflow_error("social group population overflowed");
        }
        update.state.populationByGroup.emplace(id, endingPopulation);
        update.groups.push_back({id, population, inflowByGroup[id],
                                 outflowByGroup[id], endingPopulation});
        update.totalPopulationAtEnd += endingPopulation;
    }
    if (!std::isfinite(update.totalPopulationAtStart) ||
        !std::isfinite(update.totalPopulationAtEnd)) {
        throw std::overflow_error("total social population overflowed");
    }
    return update;
}

} // namespace Population
} // namespace Civilization
} // namespace StonePotatoes
