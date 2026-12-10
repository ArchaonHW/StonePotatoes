// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Technology {

struct TechnologyDefinition {
    std::string id;
    double researchCost = 1.0;
    std::vector<std::string> prerequisiteTechnologyIds;
    std::vector<std::string> unlockEffectIds;
};

struct ResearchAllocation {
    std::string technologyId;
    double researchPoints = 0.0;
};

class TechnologyTree;

/** Validate unique IDs, costs, prerequisites, and acyclic dependencies. */
TechnologyTree BuildTechnologyTree(
    const std::vector<TechnologyDefinition>& definitions);

class TechnologyTree {
public:
    const std::map<std::string, TechnologyDefinition>& Technologies() const {
        return technologies_;
    }

private:
    TechnologyTree() = default;
    std::map<std::string, TechnologyDefinition> technologies_;
    friend TechnologyTree BuildTechnologyTree(
        const std::vector<TechnologyDefinition>& definitions);
};

struct TechnologyResearchState {
    std::map<std::string, double> progressByTechnology;
    std::set<std::string> unlockedTechnologyIds;
};

struct TechnologyResearchUpdate {
    TechnologyResearchState state;
    std::vector<std::string> newlyUnlockedTechnologyIds;
};

/** Create a zero-progress state for every technology in the validated tree. */
TechnologyResearchState BeginTechnologyResearch(const TechnologyTree& tree);

/**
 * Apply one turn of game-supplied research allocations. Prerequisites are
 * evaluated from the state at the start of this call, so an unlock completed
 * this turn can be researched starting next turn. Invalid, duplicate, locked,
 * or non-finite allocations are rejected without mutating the input state.
 */
TechnologyResearchUpdate AdvanceTechnologyResearch(
    const TechnologyTree& tree, const TechnologyResearchState& state,
    const std::vector<ResearchAllocation>& allocations);

} // namespace Technology
} // namespace Civilization
} // namespace StonePotatoes
