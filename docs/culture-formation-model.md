# Civilization Culture Trait Formation

`StonePotatoes::Civilization` provides `civilization/culture/CultureFormation.h`
for deterministic, monthly formation and fading of caller-defined normalized
cultural traits. It does not assign meaning to a trait index; games can map
indices to their own concepts and supply their own per-region rates.

For trait value `x` in `[0, 1]`, innovation rate `i` and decay rate `d`, a step
applies:

```text
x(next) = x + i * (1 - x) - d * x
```

Rates are fractions per model step. Initial rates must be finite, nonnegative,
and sum to at most one, making the update a convex combination that stays
bounded. Innovation adds a fraction of remaining headroom; decay removes a
fraction of the current value. A zero rate freezes that process. Parameters
can be changed between steps using `CultureInnovationRateParameterName` and
`CultureDecayRateParameterName`; runtime values are clamped and normalized if
their sum exceeds one. Nonfinite runtime values are treated as zero.

```cpp
using namespace StonePotatoes::Civilization::Culture;

CultureFormationConfig config;
config.initialTraitsByRegion = {{0.2f, 0.8f}};
config.monthlyInnovationRateByRegion = {{0.5f, 0.0f}};
config.monthlyDecayRateByRegion = {{0.0f, 0.25f}};
auto culture = BuildCultureFormationModel(config);
culture.Step();
const float adopted = culture.Stock(CultureTraitStockName(0, 0));
```

This model represents local adoption and fading only. Use
`BuildCultureDiffusionModel` separately when regions exchange cultural traits;
the two models can be composed by transferring stocks at explicit simulation
boundaries.

## Semantic culture features

`CultureSemantics.h` adds caller-defined category and feature IDs, plus stable
region IDs. Categories are data supplied by the game, so terms such as
`religion`, `language`, `values`, `art`, and custom categories are examples,
not a fixed engine taxonomy. A feature must reference a category in the same
configuration; duplicate or empty category, feature, or region IDs are
rejected.

All intensity, innovation, and decay matrices use rows in `regionIds` order
and columns in `features` order. The assimilation matrix uses source rows and
destination columns. `BuildCultureSemanticsModel` validates those shapes and
the same normalized `[0,1]` intensity/rate bounds as the underlying
diffusion/formation slices, then builds one `Economic::SDModel` with all three
processes on the same culture-feature stocks. Each step first computes
synchronous regional diffusion, then applies local innovation and fading;
intensity stays bounded. ID lookup helpers return the corresponding existing
stock/parameter names, so a game can use feature IDs without hardcoding matrix
indices.

```cpp
#include <civilization/culture/CultureSemantics.h>

using namespace StonePotatoes::Civilization::Culture;

CultureSemanticsConfig config;
config.categories = {{"language"}, {"custom-values"}};
config.features = {{"local-dialect", "language"},
                   {"hospitality", "custom-values"}};
config.regionIds = {"coast", "highlands"};
config.initialIntensityByRegion = {{0.7f, 0.3f}, {0.2f, 0.8f}};
config.monthlyInnovationRateByRegion = {{0.1f, 0.0f}, {0.0f, 0.05f}};
config.monthlyDecayRateByRegion = {{0.0f, 0.02f}, {0.01f, 0.0f}};
config.monthlyAssimilationRateFromRegionToRegion = {
    {0.0f, 0.15f}, {0.05f, 0.0f}};

auto culture = BuildCultureSemanticsModel(config);
culture.dynamics.Step();
const float dialect = culture.dynamics.Stock(
    culture.TraitStockName("coast", "local-dialect"));
```

The semantic wrapper uses the existing index-based
`CultureTraitStockName`, `CultureInnovationRateParameterName`,
`CultureDecayRateParameterName`, and `CultureAssimilationParameterName`
conventions. Callers can still adjust runtime rates with the model's
`SetParam`; as in the existing models, non-finite rates are treated as zero
and rates outside their range are clamped/normalized. This feature layer does
not prescribe cultural values or interpret unlock effects.
