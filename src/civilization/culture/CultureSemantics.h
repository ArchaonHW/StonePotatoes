// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include "civilization/economic/SystemDynamics.h"

#include <cstddef>
#include <string>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Culture {

/** Caller-defined, extensible category; examples include language or art. */
struct CultureFeatureCategory {
    std::string id;
};

/** Stable feature ID and its caller-defined category ID. */
struct CultureFeatureDefinition {
    std::string id;
    std::string categoryId;
};

/** Region and feature matrices use the order of the corresponding ID vectors. */
struct CultureSemanticsConfig {
    std::vector<CultureFeatureCategory> categories;
    std::vector<CultureFeatureDefinition> features;
    std::vector<std::string> regionIds;
    std::vector<std::vector<float>> initialIntensityByRegion;
    std::vector<std::vector<float>> monthlyInnovationRateByRegion;
    std::vector<std::vector<float>> monthlyDecayRateByRegion;
    std::vector<std::vector<float>>
        monthlyAssimilationRateFromRegionToRegion;
};

/**
 * Integrated diffusion + innovation + fading slice using one deterministic
 * SDModel. Treat validated metadata as immutable after construction.
 */
struct CultureSemanticsModel {
    std::vector<CultureFeatureCategory> categories;
    std::vector<CultureFeatureDefinition> features;
    std::vector<std::string> regionIds;
    Economic::SDModel dynamics;

    std::size_t FeatureIndex(const std::string& featureId) const;
    std::size_t RegionIndex(const std::string& regionId) const;
    std::string TraitStockName(const std::string& regionId,
                               const std::string& featureId) const;
    std::string InnovationRateParameterName(
        const std::string& regionId, const std::string& featureId) const;
    std::string DecayRateParameterName(
        const std::string& regionId, const std::string& featureId) const;
    std::string AssimilationParameterName(const std::string& fromRegionId,
                                          const std::string& toRegionId) const;
};

/** Validate caller-defined categories, features, regions, and rate matrices. */
CultureSemanticsModel BuildCultureSemanticsModel(
    const CultureSemanticsConfig& config);

} // namespace Culture
} // namespace Civilization
} // namespace StonePotatoes
