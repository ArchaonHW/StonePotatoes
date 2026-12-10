# Data-driven technology research

`StonePotatoes::Civilization::Technology` provides a small, deterministic
research progression model. A game supplies technology IDs, positive research
costs, prerequisite IDs, unlock effect IDs, and per-turn research allocations.
The engine validates the graph and tracks progress; the game remains
responsible for generating research points, presenting the tree, saving the
returned state, and applying unlocked effects.

## Define and validate a tree

```cpp
#include <civilization/technology/TechnologyResearch.h>

using namespace StonePotatoes::Civilization::Technology;

const auto tree = BuildTechnologyTree({
    {"agriculture", 4.0, {}, {"crop-yield"}},
    {"irrigation", 3.0, {"agriculture"}, {"irrigation-building"}},
});
auto state = BeginTechnologyResearch(tree);
```

Tree creation rejects empty or duplicate technology IDs, empty or duplicate
prerequisite/effect IDs, non-positive or non-finite costs, missing
prerequisites, and dependency cycles. Reusing an effect ID on different
technologies is permitted; the game decides how effects compose.

## Advance one turn

```cpp
auto update = AdvanceTechnologyResearch(tree, state,
                                        {{"agriculture", 2.0}});
state = update.state;
// Pass update.newlyUnlockedTechnologyIds to the game's effect handler.
```

Allocations must target known, locked technologies whose prerequisites were
already unlocked at the beginning of the call. A prerequisite completed in
this update becomes available next turn. Insufficient research points only
increase progress; completion caps progress at its cost and reports the
technology once in `newlyUnlockedTechnologyIds`. Duplicate allocations,
locked prerequisites, negative or non-finite points, and malformed state are
rejected with `std::invalid_argument`; floating-point addition overflow throws
`std::overflow_error`. Inputs and results use ordered maps/sets, and new unlock
IDs are sorted so equivalent graphs and allocations produce identical state.

`TechnologyResearchState` is a value type intended to be stored with the
civilization save. The model does not include science production, era rules,
innovation, technology diffusion, user interface, or game-specific effect
execution.
