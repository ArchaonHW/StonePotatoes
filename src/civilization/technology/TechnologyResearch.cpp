// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "TechnologyResearch.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace StonePotatoes {
namespace Civilization {
namespace Technology {

TechnologyTree BuildTechnologyTree(
    const std::vector<TechnologyDefinition>& definitions) {
    TechnologyTree tree;
    for (const auto& definition : definitions) {
        if (definition.id.empty() ||
            !std::isfinite(definition.researchCost) ||
            definition.researchCost <= 0.0) {
            throw std::invalid_argument(
                "technology IDs must be nonempty and research costs positive and finite");
        }
        if (!tree.technologies_.emplace(definition.id, definition).second) {
            throw std::invalid_argument("technology IDs must be unique");
        }

        std::set<std::string> prerequisites;
        for (const auto& id : definition.prerequisiteTechnologyIds) {
            if (id.empty() || !prerequisites.insert(id).second) {
                throw std::invalid_argument(
                    "technology prerequisite IDs must be nonempty and unique");
            }
        }
        std::set<std::string> effects;
        for (const auto& id : definition.unlockEffectIds) {
            if (id.empty() || !effects.insert(id).second) {
                throw std::invalid_argument(
                    "technology effect IDs must be nonempty and unique per technology");
            }
        }
    }
    if (tree.technologies_.empty()) {
        throw std::invalid_argument("technology tree must contain a technology");
    }

    // 0 = unseen, 1 = visiting, 2 = validated. std::map iteration keeps
    // traversal and diagnostics deterministic for the same technology graph.
    std::map<std::string, int> visitState;
    std::function<void(const std::string&)> visit = [&](const std::string& id) {
        const int status = visitState[id];
        if (status == 1) {
            throw std::invalid_argument("technology prerequisites contain a cycle");
        }
        if (status == 2) return;
        visitState[id] = 1;
        const auto& technology = tree.technologies_.at(id);
        for (const auto& prerequisite : technology.prerequisiteTechnologyIds) {
            if (!tree.technologies_.count(prerequisite)) {
                throw std::invalid_argument("technology prerequisite does not exist");
            }
            visit(prerequisite);
        }
        visitState[id] = 2;
    };
    for (const auto& [id, definition] : tree.technologies_) {
        (void)definition;
        visit(id);
    }
    return tree;
}

TechnologyResearchState BeginTechnologyResearch(const TechnologyTree& tree) {
    TechnologyResearchState state;
    for (const auto& [id, definition] : tree.Technologies()) {
        (void)definition;
        state.progressByTechnology.emplace(id, 0.0);
    }
    return state;
}

TechnologyResearchUpdate AdvanceTechnologyResearch(
    const TechnologyTree& tree, const TechnologyResearchState& state,
    const std::vector<ResearchAllocation>& allocations) {
    for (const auto& [id, progress] : state.progressByTechnology) {
        const auto technology = tree.Technologies().find(id);
        if (technology == tree.Technologies().end() || !std::isfinite(progress) ||
            progress < 0.0 || progress > technology->second.researchCost) {
            throw std::invalid_argument("research state contains invalid progress");
        }
        const bool completed = progress == technology->second.researchCost;
        if (completed != (state.unlockedTechnologyIds.count(id) != 0)) {
            throw std::invalid_argument(
                "research state progress and unlocked set disagree");
        }
    }
    if (state.progressByTechnology.size() != tree.Technologies().size()) {
        throw std::invalid_argument("research state does not match the technology tree");
    }
    for (const auto& id : state.unlockedTechnologyIds) {
        const auto technology = tree.Technologies().find(id);
        if (technology == tree.Technologies().end()) {
            throw std::invalid_argument("research state has an unknown unlocked technology");
        }
        for (const auto& prerequisite :
             technology->second.prerequisiteTechnologyIds) {
            if (!state.unlockedTechnologyIds.count(prerequisite)) {
                throw std::invalid_argument(
                    "research state unlocks a technology before its prerequisites");
            }
        }
    }

    std::set<std::string> allocated;
    for (const auto& allocation : allocations) {
        const auto technology = tree.Technologies().find(allocation.technologyId);
        if (technology == tree.Technologies().end() ||
            !allocated.insert(allocation.technologyId).second ||
            !std::isfinite(allocation.researchPoints) ||
            allocation.researchPoints < 0.0) {
            throw std::invalid_argument("research allocation is invalid or duplicated");
        }
        if (state.unlockedTechnologyIds.count(allocation.technologyId)) {
            throw std::invalid_argument("technology is already unlocked");
        }
        for (const auto& prerequisite :
             technology->second.prerequisiteTechnologyIds) {
            if (!state.unlockedTechnologyIds.count(prerequisite)) {
                throw std::invalid_argument(
                    "technology prerequisites are not yet unlocked");
            }
        }
    }

    TechnologyResearchUpdate update;
    update.state = state;
    for (const auto& allocation : allocations) {
        const auto& technology = tree.Technologies().at(allocation.technologyId);
        double& progress =
            update.state.progressByTechnology.at(allocation.technologyId);
        const double nextProgress = progress + allocation.researchPoints;
        if (!std::isfinite(nextProgress)) {
            throw std::overflow_error("technology research progress overflowed");
        }
        if (nextProgress >= technology.researchCost) {
            progress = technology.researchCost;
            update.state.unlockedTechnologyIds.insert(allocation.technologyId);
            update.newlyUnlockedTechnologyIds.push_back(allocation.technologyId);
        } else {
            progress = nextProgress;
        }
    }
    std::sort(update.newlyUnlockedTechnologyIds.begin(),
              update.newlyUnlockedTechnologyIds.end());
    return update;
}

} // namespace Technology
} // namespace Civilization
} // namespace StonePotatoes
