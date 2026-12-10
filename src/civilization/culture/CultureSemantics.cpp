// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "CultureSemantics.h"

#include "CultureDiffusion.h"
#include "CultureFormation.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>
#include <stdexcept>

namespace StonePotatoes {
namespace Civilization {
namespace Culture {
namespace {

std::size_t FindId(const std::vector<std::string>& ids,
                   const std::string& id, const char* kind) {
    const auto found = std::find(ids.begin(), ids.end(), id);
    if (found == ids.end()) {
        throw std::invalid_argument(std::string("unknown culture ") + kind + " ID");
    }
    return static_cast<std::size_t>(std::distance(ids.begin(), found));
}

} // namespace

std::size_t CultureSemanticsModel::FeatureIndex(
    const std::string& featureId) const {
    const auto found = std::find_if(
        features.begin(), features.end(), [&](const auto& feature) {
            return feature.id == featureId;
        });
    if (found == features.end()) {
        throw std::invalid_argument("unknown culture feature ID");
    }
    return static_cast<std::size_t>(std::distance(features.begin(), found));
}

std::size_t CultureSemanticsModel::RegionIndex(
    const std::string& regionId) const {
    return FindId(regionIds, regionId, "region");
}

std::string CultureSemanticsModel::TraitStockName(
    const std::string& regionId, const std::string& featureId) const {
    return ::StonePotatoes::Civilization::Culture::CultureTraitStockName(
        RegionIndex(regionId), FeatureIndex(featureId));
}

std::string CultureSemanticsModel::InnovationRateParameterName(
    const std::string& regionId, const std::string& featureId) const {
    return ::StonePotatoes::Civilization::Culture::
        CultureInnovationRateParameterName(RegionIndex(regionId),
                                           FeatureIndex(featureId));
}

std::string CultureSemanticsModel::DecayRateParameterName(
    const std::string& regionId, const std::string& featureId) const {
    return ::StonePotatoes::Civilization::Culture::CultureDecayRateParameterName(
        RegionIndex(regionId), FeatureIndex(featureId));
}

std::string CultureSemanticsModel::AssimilationParameterName(
    const std::string& fromRegionId, const std::string& toRegionId) const {
    return ::StonePotatoes::Civilization::Culture::
        CultureAssimilationParameterName(RegionIndex(fromRegionId),
                                         RegionIndex(toRegionId));
}

CultureSemanticsModel BuildCultureSemanticsModel(
    const CultureSemanticsConfig& config) {
    const std::size_t regionCount = config.regionIds.size();
    const std::size_t featureCount = config.features.size();
    if (config.categories.empty() || featureCount == 0 || regionCount == 0 ||
        config.initialIntensityByRegion.size() != regionCount ||
        config.monthlyInnovationRateByRegion.size() != regionCount ||
        config.monthlyDecayRateByRegion.size() != regionCount ||
        config.monthlyAssimilationRateFromRegionToRegion.size() != regionCount) {
        throw std::invalid_argument(
            "culture semantics requires categories, features, regions, and matching matrices");
    }

    std::set<std::string> categoryIds;
    for (const auto& category : config.categories) {
        if (category.id.empty() || !categoryIds.insert(category.id).second) {
            throw std::invalid_argument(
                "culture category IDs must be nonempty and unique");
        }
    }
    std::set<std::string> featureIds;
    for (const auto& feature : config.features) {
        if (feature.id.empty() || !featureIds.insert(feature.id).second) {
            throw std::invalid_argument(
                "culture feature IDs must be nonempty and unique");
        }
        if (categoryIds.count(feature.categoryId) == 0) {
            throw std::invalid_argument("culture feature references an unknown category");
        }
    }
    std::set<std::string> regionIds;
    for (const auto& id : config.regionIds) {
        if (id.empty() || !regionIds.insert(id).second) {
            throw std::invalid_argument("culture region IDs must be nonempty and unique");
        }
    }

    std::vector<double> incomingRates(regionCount, 0.0);
    for (std::size_t region = 0; region < regionCount; ++region) {
        const auto rectangular = [featureCount, region](const auto& matrix) {
            return matrix[region].size() == featureCount;
        };
        if (!rectangular(config.initialIntensityByRegion) ||
            !rectangular(config.monthlyInnovationRateByRegion) ||
            !rectangular(config.monthlyDecayRateByRegion) ||
            config.monthlyAssimilationRateFromRegionToRegion[region].size() !=
                regionCount) {
            throw std::invalid_argument(
                "culture semantic feature matrices must be rectangular and contact matrix square");
        }
        for (std::size_t feature = 0; feature < featureCount; ++feature) {
            const float intensity = config.initialIntensityByRegion[region][feature];
            const float innovation =
                config.monthlyInnovationRateByRegion[region][feature];
            const float decay = config.monthlyDecayRateByRegion[region][feature];
            if (!std::isfinite(intensity) || intensity < 0.0f || intensity > 1.0f ||
                !std::isfinite(innovation) || innovation < 0.0f ||
                !std::isfinite(decay) || decay < 0.0f ||
                innovation + decay > 1.0f) {
                throw std::invalid_argument(
                    "culture intensity must be in [0,1] and finite formation rates nonnegative with sum at most 1");
            }
        }
        for (std::size_t destination = 0; destination < regionCount;
             ++destination) {
            const float rate =
                config.monthlyAssimilationRateFromRegionToRegion[region]
                    [destination];
            if (!std::isfinite(rate) || rate < 0.0f || rate > 1.0f ||
                (region == destination && rate != 0.0f)) {
                throw std::invalid_argument(
                    "culture assimilation rates must be finite in [0,1] and exclude self-links");
            }
            incomingRates[destination] += rate;
        }
    }
    for (double rate : incomingRates) {
        if (rate > 1.0) {
            throw std::invalid_argument(
                "incoming culture assimilation rates must sum to at most 1");
        }
    }

    CultureSemanticsModel result;
    result.categories = config.categories;
    result.features = config.features;
    result.regionIds = config.regionIds;
    std::vector<std::vector<std::string>> stockNames(
        regionCount, std::vector<std::string>(featureCount));
    std::vector<std::vector<std::string>> assimilationNames(
        regionCount, std::vector<std::string>(regionCount));

    for (std::size_t region = 0; region < regionCount; ++region) {
        for (std::size_t feature = 0; feature < featureCount; ++feature) {
            const std::string stock = CultureTraitStockName(region, feature);
            stockNames[region][feature] = stock;
            result.dynamics.AddStock(
                stock, config.initialIntensityByRegion[region][feature], 0.0f,
                1.0f);
            const auto innovationName =
                CultureInnovationRateParameterName(region, feature);
            const auto decayName = CultureDecayRateParameterName(region, feature);
            result.dynamics.SetParam(
                innovationName,
                config.monthlyInnovationRateByRegion[region][feature]);
            result.dynamics.SetParam(
                decayName, config.monthlyDecayRateByRegion[region][feature]);
        }
        for (std::size_t destination = 0; destination < regionCount;
             ++destination) {
            const auto parameter =
                CultureAssimilationParameterName(region, destination);
            assimilationNames[region][destination] = parameter;
            result.dynamics.SetParam(
                parameter,
                config.monthlyAssimilationRateFromRegionToRegion[region]
                    [destination]);
        }
    }

    for (std::size_t destination = 0; destination < regionCount;
         ++destination) {
        for (std::size_t feature = 0; feature < featureCount; ++feature) {
            const auto target = stockNames[destination][feature];
            const auto innovationName =
                CultureInnovationRateParameterName(destination, feature);
            const auto decayName = CultureDecayRateParameterName(destination, feature);
            result.dynamics.AddFlow(
                target, [destination, feature, regionCount, stockNames,
                         assimilationNames, innovationName, decayName](
                            const Economic::SDState& state) {
                    const float value =
                        std::clamp(state.S(stockNames[destination][feature]),
                                   0.0f, 1.0f);
                    float diffusionDelta = 0.0f;
                    float incomingRate = 0.0f;
                    for (std::size_t source = 0; source < regionCount; ++source) {
                        if (source == destination) continue;
                        const float rawRate = state.P(
                            assimilationNames[source][destination]);
                        const float rate = std::isfinite(rawRate)
                            ? std::clamp(rawRate, 0.0f, 1.0f) : 0.0f;
                        incomingRate += rate;
                        diffusionDelta += rate *
                            (state.S(stockNames[source][feature]) - value);
                    }
                    if (incomingRate > 1.0f) diffusionDelta /= incomingRate;
                    const float diffused =
                        std::clamp(value + diffusionDelta, 0.0f, 1.0f);
                    const float rawInnovation = state.P(innovationName);
                    const float rawDecay = state.P(decayName);
                    const float innovation = std::isfinite(rawInnovation)
                        ? std::clamp(rawInnovation, 0.0f, 1.0f) : 0.0f;
                    const float decay = std::isfinite(rawDecay)
                        ? std::clamp(rawDecay, 0.0f, 1.0f) : 0.0f;
                    const float totalFormationRate = innovation + decay;
                    const float scale = totalFormationRate > 1.0f
                        ? 1.0f / totalFormationRate : 1.0f;
                    const float formed = diffused + scale *
                        (innovation * (1.0f - diffused) - decay * diffused);
                    return formed - value;
                });
        }
    }
    return result;
}

} // namespace Culture
} // namespace Civilization
} // namespace StonePotatoes
