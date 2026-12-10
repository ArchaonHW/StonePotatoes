// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/culture/CultureSemantics.h"
#include "civilization/culture/CultureDiffusion.h"

#include <cmath>
#include <stdexcept>

using namespace StonePotatoes::Civilization::Culture;

namespace {

CultureSemanticsConfig BaseConfig() {
    CultureSemanticsConfig config;
    config.categories = {{"custom-knowledge"}};
    config.features = {{"shared-practice", "custom-knowledge"}};
    config.regionIds = {"north", "south"};
    config.initialIntensityByRegion = {{0.2f}, {0.8f}};
    config.monthlyInnovationRateByRegion = {{0.5f}, {0.0f}};
    config.monthlyDecayRateByRegion = {{0.0f}, {0.25f}};
    config.monthlyAssimilationRateFromRegionToRegion = {
        {0.0f, 0.25f},
        {0.0f, 0.0f},
    };
    return config;
}

bool Rejects(const CultureSemanticsConfig& config) {
    try {
        (void)BuildCultureSemanticsModel(config);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

int main() {
    auto model = BuildCultureSemanticsModel(BaseConfig());
    if (model.FeatureIndex("shared-practice") != 0 ||
        model.RegionIndex("south") != 1 ||
        model.TraitStockName("south", "shared-practice") !=
            CultureTraitStockName(1, 0)) {
        return 1;
    }

    model.dynamics.Step();
    if (std::fabs(model.dynamics.Stock(
                      model.TraitStockName("north", "shared-practice")) -
                  0.6f) > 1e-6f ||
        std::fabs(model.dynamics.Stock(
                      model.TraitStockName("south", "shared-practice")) -
                  0.4875f) > 1e-6f) {
        return 2;
    }
    model.dynamics.SetParam(
        model.InnovationRateParameterName("north", "shared-practice"),
        0.0f);
    model.dynamics.SetParam(
        model.DecayRateParameterName("north", "shared-practice"), 1.0f);
    model.dynamics.Step();
    const float bounded = model.dynamics.Stock(
        model.TraitStockName("north", "shared-practice"));
    if (!std::isfinite(bounded) || bounded < 0.0f || bounded > 1.0f) {
        return 3;
    }

    auto invalid = BaseConfig();
    invalid.features.front().categoryId = "unknown";
    if (!Rejects(invalid)) return 4;
    invalid = BaseConfig();
    invalid.features.push_back(invalid.features.front());
    if (!Rejects(invalid)) return 5;
    invalid = BaseConfig();
    invalid.regionIds.push_back("north");
    if (!Rejects(invalid)) return 6;
    invalid = BaseConfig();
    invalid.regionIds.push_back("east");
    invalid.initialIntensityByRegion.push_back({0.3f});
    invalid.monthlyInnovationRateByRegion.push_back({0.0f});
    invalid.monthlyDecayRateByRegion.push_back({0.0f});
    invalid.monthlyAssimilationRateFromRegionToRegion = {
        {0.0f, 0.0f, 0.6f},
        {0.0f, 0.0f, 0.6f},
        {0.0f, 0.0f, 0.0f},
    };
    if (!Rejects(invalid)) return 7;
    invalid = BaseConfig();
    invalid.initialIntensityByRegion[0][0] = 1.1f;
    if (!Rejects(invalid)) return 8;
    return 0;
}
