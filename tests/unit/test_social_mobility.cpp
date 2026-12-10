// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/population/SocialMobility.h"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace StonePotatoes::Civilization::Population;

namespace {

bool RejectsState(const std::vector<SocialGroupDefinition>& groups) {
    try {
        (void)BuildSocialPopulationState(groups);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

bool RejectsRates(const SocialPopulationState& state,
                  const std::vector<SocialMobilityRate>& rates) {
    try {
        (void)AdvanceSocialPopulation(state, rates);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

int main() {
    const auto state = BuildSocialPopulationState(
        {{"artisan", 100.0}, {"farmer", 50.0}, {"scholar", 0.0}});
    const auto update = AdvanceSocialPopulation(
        state, {{"artisan", "farmer", 0.2},
                {"farmer", "artisan", 0.1},
                {"artisan", "scholar", 0.1}});
    if (std::fabs(update.totalPopulationAtStart - 150.0) > 1e-9 ||
        std::fabs(update.totalPopulationAtEnd - 150.0) > 1e-9 ||
        std::fabs(update.state.populationByGroup.at("artisan") - 75.0) > 1e-9 ||
        std::fabs(update.state.populationByGroup.at("farmer") - 65.0) > 1e-9 ||
        std::fabs(update.state.populationByGroup.at("scholar") - 10.0) > 1e-9) {
        return 1;
    }
    if (update.groups[0].groupId != "artisan" ||
        update.groups[0].inflow != 5.0 || update.groups[0].outflow != 30.0 ||
        update.groups[1].inflow != 20.0 || update.groups[1].outflow != 5.0) {
        return 2;
    }

    const auto boundary = AdvanceSocialPopulation(
        state, {{"artisan", "scholar", 1.0}});
    if (boundary.state.populationByGroup.at("artisan") != 0.0 ||
        boundary.state.populationByGroup.at("scholar") != 100.0) {
        return 3;
    }

    if (!RejectsState({{"", 1.0}}) ||
        !RejectsState({{"same", 1.0}, {"same", 2.0}}) ||
        !RejectsState({{"negative", -1.0}}) ||
        !RejectsState({{"nan", std::numeric_limits<double>::quiet_NaN()}}) ||
        !RejectsRates(state, {{"missing", "artisan", 0.1}}) ||
        !RejectsRates(state, {{"artisan", "farmer", 0.8},
                              {"artisan", "scholar", 0.3}}) ||
        !RejectsRates(state, {{"artisan", "farmer", 1.1}}) ||
        !RejectsRates(state, {{"artisan", "artisan", 0.1}}) ||
        !RejectsRates(state, {{"artisan", "farmer", 0.1},
                              {"artisan", "farmer", 0.1}})) {
        return 4;
    }
    return 0;
}
