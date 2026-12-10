# Civilization Battle Resolution Model

The installed `StonePotatoes::Civilization` target provides
`civilization/military/BattleResolution.h` for resolving simultaneous volleys
between two aggregated forces.

For each side, incoming damage is the opposing unit count multiplied by that
side's damage per unit. Casualties equal incoming damage divided by the target
side's durability, capped at the number of units present. Both volleys use the
initial force sizes, so either or both sides can be eliminated in the same
exchange. Counts and losses are floats, allowing expected-value simulation
without random sampling.

`ResolveBattle(config, maxRounds)` repeats this volley with surviving force
counts, stopping when a force is eliminated, neither side takes losses, or the
caller-supplied round limit is reached. The maximum supported limit is
`MaxBattleRounds` (10,000). Each round reuses the same damage, durability,
morale, and terrain values; this models attrition over repeated volleys, not
changing tactical conditions.

```cpp
using namespace StonePotatoes::Civilization::Military;

EngagementConfig config;
config.attackerUnits = 100.0f;
config.defenderUnits = 80.0f;
config.attackerDamagePerUnit = 2.0f;
config.defenderDamagePerUnit = 1.0f;
config.attackerDurability = 2.0f;
config.defenderDurability = 4.0f;
config.attackerMoraleFactor = 0.8f;
config.defenderTerrainDamageReduction = 0.25f;

const EngagementResult result = ResolveEngagement(config);
// 40 attacker losses and 30 defender losses; both sides fire simultaneously.
const BattleResult battle = ResolveBattle(config, 4); // up to four volleys
```

Unit counts and damage values must be finite and nonnegative; durability must
be finite and strictly positive. Morale factors and terrain damage reductions
must be finite and in `[0, 1]`.
Morale multiplies damage dealt by that side. Terrain reduction decreases damage
received by that side. Defaults of morale `1` and terrain reduction `0` preserve
the original calculations. These legacy APIs do not include initiative or unit
types; they remain available for simultaneous-volley simulations.

## Unit types and initiative

`ResolveInitiativeBattle()` adds a sequential-combat slice. Each
`BattleUnitGroup` carries a stable ID, unit count, per-unit attack, defense,
and initiative. Every living group acts once per round, in descending
initiative and then ascending stable ID. IDs must be unique within each force;
when both sides use the same ID at the same initiative, the attacker acts
first. Each action targets the living enemy group with the lowest defense, then
the lowest stable ID. Damage is `living attackers × attackPerUnit / target
defense`; fractional losses support expected-value simulation and are capped by
the target's remaining count. Counts and attack must be finite and
nonnegative, defense finite and positive, and initiative finite. Force totals
may not exceed the float range.

Unlike `ResolveEngagement()` and `ResolveBattle()`, which use simultaneous
aggregate volleys and allow eliminated units to return fire in the exchange,
initiative combat is sequential: a group eliminated before its action does not
attack. Both APIs are deterministic and bounded by `MaxBattleRounds`; neither
includes randomness, morale modifiers, or changing tactical terrain. Callers
can fold game-specific modifiers into attack/defense values or continue using
the legacy volley APIs when they need their morale and terrain parameters.
