// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/technology/TechnologyResearch.h"

#include <limits>
#include <stdexcept>
#include <vector>

using namespace StonePotatoes::Civilization::Technology;

namespace {

bool ThrowsInvalid(const std::vector<TechnologyDefinition>& definitions) {
    try {
        (void)BuildTechnologyTree(definitions);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

int main() {
    const auto tree = BuildTechnologyTree({
        {"agriculture", 4.0, {}, {"crop-yield"}},
        {"irrigation", 3.0, {"agriculture"}, {"irrigation-building"}},
    });
    auto state = BeginTechnologyResearch(tree);

    auto update = AdvanceTechnologyResearch(
        tree, state, {{"agriculture", 2.0}});
    if (update.state.progressByTechnology.at("agriculture") != 2.0 ||
        !update.newlyUnlockedTechnologyIds.empty() ||
        !update.state.unlockedTechnologyIds.empty()) {
        return 1;
    }

    bool blockedPrerequisite = false;
    try {
        (void)AdvanceTechnologyResearch(tree, update.state,
                                        {{"irrigation", 3.0}});
    } catch (const std::invalid_argument&) {
        blockedPrerequisite = true;
    }
    if (!blockedPrerequisite ||
        update.state.progressByTechnology.at("irrigation") != 0.0) {
        return 2;
    }

    state = AdvanceTechnologyResearch(tree, update.state,
                                      {{"agriculture", 2.0}}).state;
    if (!state.unlockedTechnologyIds.count("agriculture")) return 3;
    update = AdvanceTechnologyResearch(tree, state, {{"irrigation", 2.0}});
    if (update.state.progressByTechnology.at("irrigation") != 2.0 ||
        update.state.unlockedTechnologyIds.count("irrigation")) {
        return 4;
    }
    update = AdvanceTechnologyResearch(tree, update.state,
                                       {{"irrigation", 1.0}});
    if (!update.state.unlockedTechnologyIds.count("irrigation") ||
        update.newlyUnlockedTechnologyIds !=
            std::vector<std::string>{"irrigation"}) {
        return 5;
    }

    if (!ThrowsInvalid({{"", 1.0, {}, {}}}) ||
        !ThrowsInvalid({{"duplicate", 1.0, {}, {}},
                        {"duplicate", 1.0, {}, {}}}) ||
        !ThrowsInvalid({{"negative-cost", -1.0, {}, {}}}) ||
        !ThrowsInvalid({{"infinite-cost", std::numeric_limits<double>::infinity(), {}, {}}}) ||
        !ThrowsInvalid({{"missing-edge", 1.0, {"unknown"}, {}}}) ||
        !ThrowsInvalid({{"cycle-a", 1.0, {"cycle-b"}, {}},
                        {"cycle-b", 1.0, {"cycle-a"}, {}}})) {
        return 6;
    }
    return 0;
}
