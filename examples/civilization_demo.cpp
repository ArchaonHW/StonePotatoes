// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
// A small, interactive turn-based civilization scenario built from the
// installable Civilization module slices.

#include "core/platform/Platform.h"
#include "civilization/culture/CultureDiffusion.h"
#include "civilization/diplomacy/Diplomacy.h"
#include "civilization/diplomacy/TreatyLedger.h"
#include "civilization/economic/CurrencySupply.h"
#include "civilization/economic/TradeNetwork.h"
#include "civilization/military/BattleResolution.h"
#include "civilization/military/MilitaryLogistics.h"
#include "civilization/politics/ElectionCycle.h"
#include "civilization/population/PopulationDynamics.h"
#include "rendering/Renderer.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Civ = StonePotatoes::Civilization;

namespace {

constexpr std::uint32_t kSeed = 0x5eed142U;
constexpr int kTermMonths = 4;
constexpr int kGameMonths = 12;
constexpr float kSupplyPerTroopPerMonth = 0.1f;
constexpr float kSouthbankRiverDamageReduction = 0.15f;
constexpr float kNorthlandHighlandsDamageReduction = 0.15f;
constexpr std::uint32_t kInfantryGroupId = 1;
constexpr std::uint32_t kScoutGroupId = 2;
constexpr std::uint32_t kArcherGroupId = 3;
constexpr int kSaveFormatVersion = 5;
constexpr std::size_t kMaxSaveCommands = 256;
constexpr std::size_t kMaxSaveBytes = 64 * 1024;
constexpr const char* kSavePath = "riverlands-save.txt";

enum class Order {
    Balanced,
    Harvest,
    ExportGrain,
    Recruit,
};

enum class BattleStance {
    Balanced,
    Aggressive,
    Defensive,
};

enum class BattleTerrain {
    SouthbankRiverCrossing,
    OpenPlains,
    NorthlandHighlands,
};

enum class BattleWeather {
    Clear,
    Rain,
    Snow,
};

enum class BattleFormation {
    Balanced,
    Vanguard,
    InfantryLine,
};

enum class SouthbankTactic {
    Balanced,
    ArcherScreen,
    InfantryLine,
};

enum class CommandType {
    Advance,
    SignPeacePact,
    DeclareWar,
    SelectBattleTerrain,
    SelectBattleFormation,
};

struct DemoCommand {
    CommandType type = CommandType::Advance;
    Order order = Order::Balanced;
    int leaderIndex = 0;
    BattleStance stance = BattleStance::Balanced;
    BattleTerrain terrain = BattleTerrain::SouthbankRiverCrossing;
    BattleFormation formation = BattleFormation::Balanced;
};

const char* BattleFormationName(BattleFormation formation) {
    switch (formation) {
    case BattleFormation::Balanced: return "Balanced";
    case BattleFormation::Vanguard: return "Vanguard";
    case BattleFormation::InfantryLine: return "Infantry Line";
    }
    return "Balanced";
}

const char* BattleFormationDescription(BattleFormation formation) {
    switch (formation) {
    case BattleFormation::Balanced: return "75% infantry / 25% scouts";
    case BattleFormation::Vanguard: return "55% infantry / 45% scouts";
    case BattleFormation::InfantryLine: return "90% infantry / 10% scouts";
    }
    return "75% infantry / 25% scouts";
}

const char* BattleStanceName(BattleStance stance) {
    switch (stance) {
    case BattleStance::Balanced: return "Balanced";
    case BattleStance::Aggressive: return "Aggressive";
    case BattleStance::Defensive: return "Defensive";
    }
    return "Balanced";
}

const char* BattleTerrainName(BattleTerrain terrain) {
    switch (terrain) {
    case BattleTerrain::SouthbankRiverCrossing: return "Southbank river crossing";
    case BattleTerrain::OpenPlains: return "Open plains";
    case BattleTerrain::NorthlandHighlands: return "Northland highlands";
    }
    return "Southbank river crossing";
}

float BaseTerrainDamageReduction(BattleTerrain terrain, bool attacker) {
    if (terrain == BattleTerrain::SouthbankRiverCrossing && !attacker)
        return kSouthbankRiverDamageReduction;
    if (terrain == BattleTerrain::NorthlandHighlands && attacker)
        return kNorthlandHighlandsDamageReduction;
    return 0.0f;
}

const char* BattleWeatherName(BattleWeather weather) {
    switch (weather) {
    case BattleWeather::Clear: return "Clear";
    case BattleWeather::Rain: return "Rain";
    case BattleWeather::Snow: return "Snow";
    }
    return "Clear";
}

BattleWeather WeatherForMonth(int month) {
    constexpr BattleWeather forecast[] = {
        BattleWeather::Clear, BattleWeather::Rain,
        BattleWeather::Rain, BattleWeather::Snow};
    const int forecastIndex = ((month % 4) + 4) % 4;
    return forecast[forecastIndex];
}

float TerrainDamageReduction(BattleTerrain terrain, bool attacker,
                             BattleWeather weather) {
    float reduction = BaseTerrainDamageReduction(terrain, attacker);
    if (weather == BattleWeather::Rain &&
        terrain == BattleTerrain::SouthbankRiverCrossing && !attacker) {
        reduction += 0.10f;
    }
    if (weather == BattleWeather::Snow &&
        terrain == BattleTerrain::NorthlandHighlands && attacker) {
        reduction += 0.10f;
    }
    return std::clamp(reduction, 0.0f, 1.0f);
}

float WeatherReadinessFactor(BattleWeather weather) {
    switch (weather) {
    case BattleWeather::Clear: return 1.0f;
    case BattleWeather::Rain: return 0.9f;
    case BattleWeather::Snow: return 0.8f;
    }
    return 1.0f;
}

float WeatherSupplyFactor(BattleWeather weather) {
    switch (weather) {
    case BattleWeather::Clear: return 1.0f;
    case BattleWeather::Rain: return 1.2f;
    case BattleWeather::Snow: return 1.4f;
    }
    return 1.0f;
}

struct BattleStanceDecision {
    BattleStance stance = BattleStance::Balanced;
    const char* reason = "no decisive force or readiness edge";
};

BattleStanceDecision ChooseSouthbankStance(float northForce,
                                            float southForce,
                                            float supplyReadiness,
                                            float attackerTerrainReduction,
                                            float defenderTerrainReduction) {
    if (supplyReadiness < 0.75f) {
        return {BattleStance::Defensive, "low combat readiness"};
    }
    if (southForce < northForce * 0.8f) {
        return {BattleStance::Defensive, "outnumbered"};
    }
    if (std::abs(defenderTerrainReduction - attackerTerrainReduction) >= 0.2f) {
        return {BattleStance::Defensive,
                "terrain/weather protection gap"};
    }
    if (supplyReadiness >= 1.0f && southForce > northForce * 1.15f) {
        return {BattleStance::Aggressive, "force advantage and full supplies"};
    }
    return {BattleStance::Balanced, "no decisive force or readiness edge"};
}

std::vector<Civ::Military::BattleUnitGroup> BuildNorthlandBattleGroups(
    float troops, BattleFormation formation) {
    const float infantryRatio = formation == BattleFormation::Vanguard
        ? 0.55f : formation == BattleFormation::InfantryLine ? 0.90f : 0.75f;
    return {{kInfantryGroupId, troops * infantryRatio, 0.12f, 4.0f, 1.0f},
            {kScoutGroupId, troops * (1.0f - infantryRatio), 0.09f, 2.5f, 3.0f}};
}

std::vector<Civ::Military::BattleUnitGroup> BuildSouthbankBattleGroups(
    float troops, SouthbankTactic tactic) {
    const float infantryRatio = tactic == SouthbankTactic::ArcherScreen
        ? 0.65f : tactic == SouthbankTactic::InfantryLine ? 0.90f : 0.80f;
    return {{kInfantryGroupId, troops * infantryRatio, 0.10f, 4.0f, 1.0f},
            {kArcherGroupId, troops * (1.0f - infantryRatio), 0.13f, 2.2f, 2.0f}};
}

const char* SouthbankTacticName(SouthbankTactic tactic) {
    switch (tactic) {
    case SouthbankTactic::Balanced: return "Balanced";
    case SouthbankTactic::ArcherScreen: return "Archer Screen";
    case SouthbankTactic::InfantryLine: return "Infantry Line";
    }
    return "Balanced";
}

struct SouthbankTacticDecision {
    SouthbankTactic tactic = SouthbankTactic::Balanced;
    const char* reason = "standard balanced formation";
};

SouthbankTacticDecision ChooseSouthbankTactic(BattleFormation opposingFormation) {
    if (opposingFormation == BattleFormation::Vanguard) {
        return {SouthbankTactic::ArcherScreen,
                "more archers to pressure fast scouts"};
    }
    if (opposingFormation == BattleFormation::InfantryLine) {
        return {SouthbankTactic::InfantryLine,
                "more infantry to hold the dense line"};
    }
    return {SouthbankTactic::Balanced,
            "balanced answer to a mixed force"};
}

float BattleGroupUnits(
    const std::vector<Civ::Military::BattleUnitGroup>& groups) {
    float total = 0.0f;
    for (const auto& group : groups) total += group.units;
    return total;
}

const char* BattleUnitName(std::uint32_t stableId) {
    if (stableId == kInfantryGroupId) return "Infantry";
    if (stableId == kScoutGroupId) return "Scouts";
    if (stableId == kArcherGroupId) return "Archers";
    return "Other";
}

std::string BattleGroupSummary(
    const std::vector<Civ::Military::BattleUnitGroup>& groups) {
    std::ostringstream summary;
    summary << std::fixed << std::setprecision(1);
    for (std::size_t i = 0; i < groups.size(); ++i) {
        if (i != 0) summary << ", ";
        summary << BattleUnitName(groups[i].stableId) << ' '
                << groups[i].units;
    }
    return summary.str();
}

std::string BattleGroupStateSignature(
    const std::vector<Civ::Military::BattleUnitGroup>& groups) {
    std::ostringstream signature;
    signature.precision(9);
    for (const auto& group : groups) {
        signature << group.stableId << '=' << group.units << ';';
    }
    return signature.str();
}

void ApplyBattleModifiers(
    std::vector<Civ::Military::BattleUnitGroup>& groups,
    float readiness, BattleStance stance, float terrainReduction) {
    float attackScale = readiness;
    float durabilityScale = 1.0f;
    if (stance == BattleStance::Aggressive) {
        attackScale *= 1.25f;
        durabilityScale = 0.8f;
    } else if (stance == BattleStance::Defensive) {
        attackScale *= 0.75f;
    }
    const float terrainScale = 1.0f / std::max(0.01f, 1.0f - terrainReduction);
    for (auto& group : groups) {
        group.attackPerUnit *= attackScale;
        group.defense *= durabilityScale * terrainScale;
    }
}

struct RegionMonthlyProjection {
    float population = 0.0f;
    float grain = 0.0f;
    float treasury = 0.0f;
    float troops = 0.0f;
};

struct MonthlyProjection {
    RegionMonthlyProjection regions[2];
    bool endsGame = false;
    bool wins = false;
};

struct BattleFormationForecast {
    BattleFormation formation = BattleFormation::Balanced;
    float northlandLosses = 0.0f;
    float southbankLosses = 0.0f;
    SouthbankTactic southbankTactic = SouthbankTactic::Balanced;
    std::string southbankTacticReason;
};

const char* OrderName(Order order) {
    switch (order) {
    case Order::Balanced: return "Balanced supply";
    case Order::Harvest: return "Fund a harvest";
    case Order::ExportGrain: return "Send grain south";
    case Order::Recruit: return "Recruit militia";
    }
    return "Unknown";
}

struct CivilizationGame {
    Civ::Economic::SDModel population;
    Civ::Economic::SDModel trade;
    Civ::Economic::SDModel northCurrency;
    Civ::Economic::SDModel southCurrency;
    Civ::Economic::SDModel culture;
    Civ::Economic::SDModel diplomacy;
    Civ::Economic::SDModel northArmy;
    Civ::Economic::SDModel southArmy;
    Civ::Diplomacy::TreatyLedger treaties;
    Civ::Politics::ElectionCycleState politics;
    int month = 0;
    int lowFoodMonths = 0;
    bool finished = false;
    bool won = false;
    bool atWar = false;
    bool battleResolved = false;
    bool battleOngoing = false;
    BattleTerrain battleTerrain = BattleTerrain::SouthbankRiverCrossing;
    BattleWeather battleWeather = BattleWeather::Clear;
    int battleRoundMonth = 0;
    BattleStance battleStance = BattleStance::Balanced;
    BattleFormation battleFormation = BattleFormation::Balanced;
    BattleStance southBattleStance = BattleStance::Balanced;
    std::string southBattleStanceReason = "no engagement yet";
    float northEffectiveTerrainReduction = 0.0f;
    float southEffectiveTerrainReduction = kSouthbankRiverDamageReduction;
    BattleTerrain nextBattleTerrain = BattleTerrain::SouthbankRiverCrossing;
    BattleFormation nextBattleFormation = BattleFormation::Balanced;
    SouthbankTactic southBattleTactic = SouthbankTactic::Balanced;
    std::string southBattleTacticReason = "no engagement yet";
    float northCombatReadiness = 1.0f;
    float southCombatReadiness = 1.0f;
    float northBattleSupplyUpkeep = 0.0f;
    float southBattleSupplyUpkeep = 0.0f;
    Civ::Military::BattleResult openingBattle;
    std::vector<Civ::Military::BattleUnitGroup> northBattleGroups;
    std::vector<Civ::Military::BattleUnitGroup> southBattleGroups;
    std::vector<std::string> history;
    std::vector<std::string> events;
    std::vector<DemoCommand> commands;

    CivilizationGame() {
        Civ::Population::RegionalPopulationConfig populationConfig;
        populationConfig.initialPopulationByRegion = {1200.0f, 900.0f};
        populationConfig.carryingCapacityByRegion = {2500.0f, 2000.0f};
        populationConfig.intrinsicGrowthRatePerMonthByRegion = {0.01f, 0.008f};
        populationConfig.monthlyMigrationFromRegionToRegion = {
            {0.0f, 8.0f}, {5.0f, 0.0f}};
        population = Civ::Population::BuildRegionalPopulationModel(populationConfig);

        Civ::Economic::TradeNetworkConfig tradeConfig;
        tradeConfig.initialStockByRegion = {400.0f, 250.0f};
        tradeConfig.storageCapacityByRegion = {1000.0f, 800.0f};
        tradeConfig.monthlyProductionByRegion = {20.0f, 8.0f};
        tradeConfig.monthlyConsumptionByRegion = {7.0f, 12.0f};
        tradeConfig.monthlyTradeFromRegionToRegion = {
            {0.0f, 8.0f}, {0.0f, 0.0f}};
        tradeConfig.initialFundsByRegion = {500.0f, 450.0f};
        tradeConfig.monthlyFundsIncomeByRegion = {15.0f, 12.0f};
        tradeConfig.monthlyTransactionPricePerUnitFromRegionToRegion = {
            {0.0f, 2.0f}, {0.0f, 0.0f}};
        trade = Civ::Economic::BuildTradeNetworkModel(tradeConfig);

        Civ::Economic::CurrencySupplyConfig currencyConfig;
        currencyConfig.initialSupply = 1000.0f;
        currencyConfig.monthlyIssuance = 8.0f;
        currencyConfig.monthlyBurn = 3.0f;
        currencyConfig.maximumSupply = 1500.0f;
        northCurrency = Civ::Economic::BuildCurrencySupplyModel(currencyConfig);
        southCurrency = Civ::Economic::BuildCurrencySupplyModel(currencyConfig);
        northCurrency.SetSeed(kSeed);
        southCurrency.SetSeed(kSeed ^ 0x9e3779b9U);
        northCurrency.AddRandomEvent(6, Civ::Economic::CurrencySupplyStockName(),
                                     -30.0f, 0.5f);
        southCurrency.AddRandomEvent(6, Civ::Economic::CurrencySupplyStockName(),
                                     -20.0f, 0.5f);

        Civ::Culture::CultureDiffusionConfig cultureConfig;
        cultureConfig.initialTraitsByRegion = {{0.8f, 0.2f}, {0.25f, 0.75f}};
        cultureConfig.monthlyAssimilationRateFromRegionToRegion = {
            {0.0f, 0.08f}, {0.08f, 0.0f}};
        culture = Civ::Culture::BuildCultureDiffusionModel(cultureConfig);

        Civ::Diplomacy::DiplomacyConfig diplomacyConfig;
        diplomacyConfig.initialRelationByFaction = {{0.0f, 0.3f}, {0.1f, 0.0f}};
        diplomacyConfig.monthlyRelationChangeByFaction = {
            {0.0f, 0.01f}, {0.01f, 0.0f}};
        diplomacy = Civ::Diplomacy::BuildDiplomacyModel(diplomacyConfig);

        Civ::Military::MilitaryLogisticsConfig armyConfig;
        armyConfig.initialTroops = 180.0f;
        armyConfig.initialSupplies = 800.0f;
        armyConfig.monthlyRecruitment = 4.0f;
        armyConfig.monthlySupplyProduction = 30.0f;
        armyConfig.supplyPerTroopPerMonth = kSupplyPerTroopPerMonth;
        armyConfig.baseAttritionRatePerMonth = 0.002f;
        northArmy = Civ::Military::BuildMilitaryLogisticsModel(armyConfig);
        armyConfig.initialTroops = 140.0f;
        armyConfig.initialSupplies = 650.0f;
        southArmy = Civ::Military::BuildMilitaryLogisticsModel(armyConfig);

        politics.leadership = {"North Assembly", 1};
        politics.term = Civ::Politics::BeginElectionTerm({kTermMonths});
        treaties.Sign(Civ::Diplomacy::TreatyType::NonAggressionPact, 0, 1, 6);
        events.push_back("A six-month non-aggression pact was signed.");
    }

    float Stock(std::size_t region) const {
        return trade.Stock(Civ::Economic::TradeStockName(region));
    }
    float Population(std::size_t region) const {
        return population.Stock(Civ::Population::RegionPopulationStockName(region));
    }
    float Currency(std::size_t region) const {
        return (region == 0 ? northCurrency : southCurrency).Stock(
            Civ::Economic::CurrencySupplyStockName());
    }
    float Treasury(std::size_t region) const {
        return trade.Stock(Civ::Economic::TradeFundsStockName(region));
    }
    float Troops(std::size_t region) const {
        return (region == 0 ? northArmy : southArmy).Stock(
            Civ::Military::MilitaryTroopStockName());
    }
    float Trait(std::size_t region) const {
        return culture.Stock(Civ::Culture::CultureTraitStockName(region, 0));
    }

    void ResolveBattleRound(int battleMonth) {
        if (!battleOngoing) return;
        battleRoundMonth = battleMonth;
        battleWeather = WeatherForMonth(battleRoundMonth);
        Civ::Military::EngagementConfig engagement;
        engagement.attackerUnits = BattleGroupUnits(northBattleGroups);
        engagement.defenderUnits = BattleGroupUnits(southBattleGroups);
        engagement.attackerTerrainDamageReduction = TerrainDamageReduction(
            battleTerrain, true, battleWeather);
        engagement.defenderTerrainDamageReduction = TerrainDamageReduction(
            battleTerrain, false, battleWeather);
        const float weatherSupplyFactor = WeatherSupplyFactor(battleWeather);
        const float attackerSupplyDemand = engagement.attackerUnits *
            kSupplyPerTroopPerMonth * weatherSupplyFactor;
        const float defenderSupplyDemand = engagement.defenderUnits *
            kSupplyPerTroopPerMonth * weatherSupplyFactor;
        const float attackerReserve = northArmy.Stock(
            Civ::Military::MilitarySupplyStockName());
        const float defenderReserve = southArmy.Stock(
            Civ::Military::MilitarySupplyStockName());
        northCombatReadiness = (attackerSupplyDemand > 0.0f
            ? std::clamp(attackerReserve / attackerSupplyDemand, 0.5f, 1.0f)
            : 1.0f) * WeatherReadinessFactor(battleWeather);
        southCombatReadiness = (defenderSupplyDemand > 0.0f
            ? std::clamp(defenderReserve / defenderSupplyDemand, 0.5f, 1.0f)
            : 1.0f) * WeatherReadinessFactor(battleWeather);
        northBattleSupplyUpkeep = attackerSupplyDemand;
        southBattleSupplyUpkeep = defenderSupplyDemand;
        const auto southDecision = ChooseSouthbankStance(
            engagement.attackerUnits, engagement.defenderUnits,
            southCombatReadiness,
            engagement.attackerTerrainDamageReduction,
            engagement.defenderTerrainDamageReduction);
        southBattleStance = southDecision.stance;
        southBattleStanceReason = southDecision.reason;
        engagement.attackerMoraleFactor = northCombatReadiness;
        engagement.defenderMoraleFactor = southCombatReadiness;
        switch (battleStance) {
        case BattleStance::Balanced:
            break;
        case BattleStance::Aggressive:
            break;
        case BattleStance::Defensive:
            engagement.attackerTerrainDamageReduction = std::min(
                1.0f, engagement.attackerTerrainDamageReduction + 0.25f);
            break;
        }
        switch (southBattleStance) {
        case BattleStance::Balanced:
            break;
        case BattleStance::Aggressive:
            break;
        case BattleStance::Defensive:
            engagement.defenderTerrainDamageReduction = std::min(
                1.0f, engagement.defenderTerrainDamageReduction + 0.25f);
            break;
        }
        northEffectiveTerrainReduction =
            engagement.attackerTerrainDamageReduction;
        southEffectiveTerrainReduction =
            engagement.defenderTerrainDamageReduction;
        const auto northGroupsBefore = northBattleGroups;
        const auto southGroupsBefore = southBattleGroups;
        auto adjustedAttackers = northBattleGroups;
        auto adjustedDefenders = southBattleGroups;
        ApplyBattleModifiers(adjustedAttackers, northCombatReadiness,
            battleStance, engagement.attackerTerrainDamageReduction);
        ApplyBattleModifiers(adjustedDefenders, southCombatReadiness,
            southBattleStance, engagement.defenderTerrainDamageReduction);
        Civ::Military::InitiativeBattleConfig initiativeConfig;
        initiativeConfig.attackers = std::move(adjustedAttackers);
        initiativeConfig.defenders = std::move(adjustedDefenders);
        const auto initiativeResult = Civ::Military::ResolveInitiativeBattle(
            initiativeConfig, 1);
        for (std::size_t i = 0; i < northBattleGroups.size(); ++i) {
            northBattleGroups[i].units =
                initiativeResult.survivingAttackers[i].units;
        }
        for (std::size_t i = 0; i < southBattleGroups.size(); ++i) {
            southBattleGroups[i].units =
                initiativeResult.survivingDefenders[i].units;
        }
        Civ::Military::EngagementResult volley;
        volley.survivingAttackers = BattleGroupUnits(northBattleGroups);
        volley.survivingDefenders = BattleGroupUnits(southBattleGroups);
        volley.attackerLosses = engagement.attackerUnits -
                                volley.survivingAttackers;
        volley.defenderLosses = engagement.defenderUnits -
                                volley.survivingDefenders;
        openingBattle.attackerLosses += volley.attackerLosses;
        openingBattle.defenderLosses += volley.defenderLosses;
        openingBattle.survivingAttackers = volley.survivingAttackers;
        openingBattle.survivingDefenders = volley.survivingDefenders;
        ++openingBattle.roundsCompleted;
        northArmy.AddEvent(northArmy.Month(),
            Civ::Military::MilitaryTroopStockName(), -volley.attackerLosses);
        southArmy.AddEvent(southArmy.Month(),
            Civ::Military::MilitaryTroopStockName(), -volley.defenderLosses);
        northArmy.AddEvent(northArmy.Month(),
            Civ::Military::MilitarySupplyStockName(), -northBattleSupplyUpkeep);
        southArmy.AddEvent(southArmy.Month(),
            Civ::Military::MilitarySupplyStockName(), -southBattleSupplyUpkeep);

        std::ostringstream event;
        event << "Battle round " << openingBattle.roundsCompleted
              << ": Northland lost " << std::fixed << std::setprecision(1)
              << volley.attackerLosses << " troops; Southbank lost "
              << volley.defenderLosses
              << ". Month " << battleRoundMonth << " weather "
              << BattleWeatherName(battleWeather) << "; stance "
              << BattleStanceName(battleStance)
              << "; Southbank AI " << BattleStanceName(southBattleStance)
              << " (" << southBattleStanceReason << "); formation "
              << SouthbankTacticName(southBattleTactic) << " ("
              << southBattleTacticReason << "); readiness "
              << northCombatReadiness << '/'
              << southCombatReadiness << "; battle rations "
              << northBattleSupplyUpkeep << '/' << southBattleSupplyUpkeep
              << " queued for the next monthly Advance (weather factor x"
              << weatherSupplyFactor << "). Terrain "
              << BattleTerrainName(battleTerrain)
              << "; Northland protection "
              << BaseTerrainDamageReduction(battleTerrain, true) * 100.0f
              << "% base / "
              << engagement.attackerTerrainDamageReduction * 100.0f
              << "% effective; Southbank "
              << BaseTerrainDamageReduction(battleTerrain, false) * 100.0f
              << "% base / "
              << engagement.defenderTerrainDamageReduction * 100.0f
              << "% effective; unit losses Northland ["
              << BattleUnitName(northGroupsBefore[0].stableId) << ' '
              << northGroupsBefore[0].units - northBattleGroups[0].units
              << ", " << BattleUnitName(northGroupsBefore[1].stableId) << ' '
              << northGroupsBefore[1].units - northBattleGroups[1].units
              << "]; Southbank ["
              << BattleUnitName(southGroupsBefore[0].stableId) << ' '
              << southGroupsBefore[0].units - southBattleGroups[0].units
              << ", " << BattleUnitName(southGroupsBefore[1].stableId) << ' '
              << southGroupsBefore[1].units - southBattleGroups[1].units
              << "].";
        events.push_back(event.str());
        if (openingBattle.survivingAttackers <= 0.0f ||
            openingBattle.survivingDefenders <= 0.0f) {
            battleOngoing = false;
            atWar = false;
            events.push_back(openingBattle.survivingAttackers > 0.0f
                ? "Northland won the engagement; the war has ended."
                : "Southbank won the engagement; the war has ended.");
        }
    }

    void StartBattle() {
        openingBattle = {};
        northBattleGroups = BuildNorthlandBattleGroups(
            Troops(0), battleFormation);
        const auto tacticDecision = ChooseSouthbankTactic(battleFormation);
        southBattleTactic = tacticDecision.tactic;
        southBattleTacticReason = tacticDecision.reason;
        southBattleGroups = BuildSouthbankBattleGroups(
            Troops(1), southBattleTactic);
        openingBattle.survivingAttackers = BattleGroupUnits(northBattleGroups);
        openingBattle.survivingDefenders = BattleGroupUnits(southBattleGroups);
        battleResolved = true;
        battleOngoing = openingBattle.survivingAttackers > 0.0f &&
                        openingBattle.survivingDefenders > 0.0f;
        if (battleOngoing) ResolveBattleRound(month);
        else {
            atWar = false;
            events.push_back("No engagement: one side has no troops available.");
        }
    }

    void Advance(Order order, const std::string& nextLeader,
                 BattleStance stance = BattleStance::Balanced) {
        if (finished) return;
        battleStance = stance;
        const auto productionNorth = Civ::Economic::TradeProductionParameterName(0);
        const auto productionSouth = Civ::Economic::TradeProductionParameterName(1);
        const auto routeNorthSouth = Civ::Economic::TradeRouteParameterName(0, 1);
        const auto routePriceNorthSouth =
            Civ::Economic::TradeRouteTransactionPriceParameterName(0, 1);
        const auto fundsIncomeNorth = Civ::Economic::TradeFundsIncomeParameterName(0);
        const auto recruitmentNorth = Civ::Military::MonthlyRecruitmentParameterName();

        trade.SetParam(productionNorth, order == Order::Harvest ? 38.0f : 20.0f);
        trade.SetParam(productionSouth, order == Order::Harvest ? 17.0f : 8.0f);
        trade.SetParam(routeNorthSouth, order == Order::ExportGrain ? 150.0f : 8.0f);
        trade.SetParam(routePriceNorthSouth,
                       order == Order::ExportGrain ? 0.0f : 2.0f);
        trade.SetParam(fundsIncomeNorth,
                       order == Order::Harvest || order == Order::Recruit
                           ? -15.0f : 15.0f);
        northArmy.SetParam(recruitmentNorth, order == Order::Recruit ? 24.0f : 4.0f);

        population.Step();
        trade.Step();
        northCurrency.Step();
        southCurrency.Step();
        culture.Step();
        diplomacy.Step();
        northArmy.Step();
        southArmy.Step();
        ResolveBattleRound(month + 1);

        politics.term = Civ::Politics::AdvanceElectionTerm(politics.term, 1);
        if (politics.term.electionDue) {
            Civ::Politics::ElectionCycleRequest request;
            request.config.government = {
                Civ::Politics::GovernmentForm::Electoral, kTermMonths};
            request.candidateIds = {"North Assembly", "South Assembly"};
            request.eligibleVoterIds = {"voter-1", "voter-2", "voter-3"};
            const std::string winner = nextLeader == "South Assembly"
                ? "South Assembly" : "North Assembly";
            request.firstRoundBallots = {{"voter-1", winner},
                                         {"voter-2", winner},
                                         {"voter-3", winner}};
            const auto result = Civ::Politics::CompleteElectionCycle(politics, request);
            if (result.status == Civ::Politics::ElectionCycleStatus::Completed) {
                politics = result.state;
                const auto& tally = politics.history.back().finalResult;
                std::ostringstream electionEvent;
                electionEvent << "Election result: "
                              << politics.leadership.officeHolderId << " won with "
                              << tally.winningVotes << '/' << tally.totalVotes
                              << " votes; a new term began.";
                events.push_back(electionEvent.str());
            }
        }

        ++month;
        treaties.AdvanceMonth();
        if (order != Order::Balanced) {
            events.push_back("Month " + std::to_string(month) + ": " + OrderName(order));
        }
        if (Stock(0) < 35.0f || Stock(1) < 35.0f) ++lowFoodMonths;
        else lowFoodMonths = 0;

        std::ostringstream row;
        row << "Month " << month << " | population " << Population(0) << "/"
            << Population(1) << " | grain " << Stock(0) << "/" << Stock(1)
            << " | leader " << politics.leadership.officeHolderId;
        history.push_back(row.str());

        const bool populationCollapsed = Population(0) < 700.0f || Population(1) < 600.0f;
        if (lowFoodMonths >= 3 || populationCollapsed) {
            finished = true;
            won = false;
            events.push_back("Defeat: the people could not be sustained.");
        } else if (month >= kGameMonths) {
            finished = true;
            won = Population(0) + Population(1) >= 2050.0f &&
                  Stock(0) + Stock(1) >= 300.0f &&
                  Treasury(0) + Treasury(1) >= 500.0f &&
                  Troops(0) + Troops(1) >= 300.0f;
            events.push_back(won
                ? "Victory: the Riverlands endured the year."
                : "Defeat: the Riverlands failed its year-end goals.");
        }
    }
};

std::string BattleReportSummary(const CivilizationGame& game) {
    if (!game.battleResolved) return "No battle has been resolved.";
    std::ostringstream summary;
    summary << std::fixed << std::setprecision(1)
            << "First battle: Northland lost " << game.openingBattle.attackerLosses
            << " troops; Southbank lost " << game.openingBattle.defenderLosses
            << "; " << game.openingBattle.roundsCompleted << " rounds, survivors "
            << game.openingBattle.survivingAttackers << '/'
            << game.openingBattle.survivingDefenders << ". Northland formation "
            << BattleFormationName(game.battleFormation)
            << "; Southbank response "
            << SouthbankTacticName(game.southBattleTactic) << ". Unit groups — Northland ["
            << BattleGroupSummary(game.northBattleGroups)
            << "], Southbank ["
            << BattleGroupSummary(game.southBattleGroups) << "].";
    return summary.str();
}

void ResolveOpeningBattle(CivilizationGame& game) {
    game.StartBattle();
    game.events.push_back(BattleReportSummary(game) +
                          " One volley resolved; losses apply on the next monthly Advance.");
}

BattleFormationForecast PreviewBattleFormation(
    const CivilizationGame& game, BattleFormation formation,
    BattleStance stance) {
    CivilizationGame preview = game;
    preview.atWar = true;
    preview.battleStance = stance;
    preview.battleTerrain = preview.nextBattleTerrain;
    preview.battleFormation = formation;
    preview.StartBattle();
    return {formation, preview.openingBattle.attackerLosses,
            preview.openingBattle.defenderLosses,
            preview.southBattleTactic, preview.southBattleTacticReason};
}

struct BattleFormationForecastComparison {
    std::array<BattleFormationForecast, 3> forecasts;
    std::array<float, 3> northlandLossDelta{};
    std::array<float, 3> southbankLossDelta{};
    std::array<float, 3> exchangePercentagePoints{};
    std::size_t bestExchangeIndex = 0;
};

BattleFormationForecastComparison CompareBattleFormationForecasts(
    const CivilizationGame& game, BattleStance stance) {
    constexpr std::array formations = {
        BattleFormation::Balanced, BattleFormation::Vanguard,
        BattleFormation::InfantryLine};
    BattleFormationForecastComparison comparison;
    for (std::size_t i = 0; i < formations.size(); ++i) {
        comparison.forecasts[i] =
            PreviewBattleFormation(game, formations[i], stance);
    }

    const float northTroops = game.Troops(0);
    const float southTroops = game.Troops(1);
    if (northTroops <= 0.0f || southTroops <= 0.0f) return comparison;

    float bestExchange = -std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < formations.size(); ++i) {
        const auto& forecast = comparison.forecasts[i];
        comparison.northlandLossDelta[i] =
            forecast.northlandLosses -
            comparison.forecasts[0].northlandLosses;
        comparison.southbankLossDelta[i] =
            forecast.southbankLosses -
            comparison.forecasts[0].southbankLosses;
        comparison.exchangePercentagePoints[i] =
            (forecast.southbankLosses / southTroops -
             forecast.northlandLosses / northTroops) * 100.0f;
        if (comparison.exchangePercentagePoints[i] > bestExchange) {
            bestExchange = comparison.exchangePercentagePoints[i];
            comparison.bestExchangeIndex = i;
        }
    }
    return comparison;
}

bool ApplyCommand(CivilizationGame& game, const DemoCommand& command,
                  bool record) {
    if (game.finished) return false;
    if (static_cast<int>(command.stance) <
            static_cast<int>(BattleStance::Balanced) ||
        static_cast<int>(command.stance) >
            static_cast<int>(BattleStance::Defensive) ||
        static_cast<int>(command.terrain) <
            static_cast<int>(BattleTerrain::SouthbankRiverCrossing) ||
        static_cast<int>(command.terrain) >
            static_cast<int>(BattleTerrain::NorthlandHighlands) ||
        static_cast<int>(command.formation) <
            static_cast<int>(BattleFormation::Balanced) ||
        static_cast<int>(command.formation) >
            static_cast<int>(BattleFormation::InfantryLine)) return false;
    if (command.type == CommandType::SignPeacePact) {
        if (game.atWar) return false;
        const bool signedPact = game.treaties.Sign(
            Civ::Diplomacy::TreatyType::NonAggressionPact, 0, 1, 6);
        game.events.push_back(signedPact ? "A new peace pact was signed."
                                         : "A peace pact is already active.");
    } else if (command.type == CommandType::DeclareWar) {
        if (game.atWar || !game.treaties.CanDeclareWar(0, 1)) return false;
        game.atWar = true;
        game.battleStance = command.stance;
        game.battleTerrain = command.terrain;
        game.battleFormation = game.nextBattleFormation;
        game.nextBattleTerrain = command.terrain;
        game.events.push_back(std::string("War declared against Southbank with ") +
            BattleFormationName(game.battleFormation) + " formation.");
        ResolveOpeningBattle(game);
    } else if (command.type == CommandType::SelectBattleTerrain) {
        game.nextBattleTerrain = command.terrain;
        game.events.push_back(std::string("Next battlefield set to ") +
                              BattleTerrainName(command.terrain) + ".");
    } else if (command.type == CommandType::SelectBattleFormation) {
        if (game.atWar || game.finished) return false;
        game.nextBattleFormation = command.formation;
        game.events.push_back(std::string("Next Northland formation set to ") +
                              BattleFormationName(command.formation) + ".");
    } else if (command.type == CommandType::Advance) {
        const int order = static_cast<int>(command.order);
        if (order < static_cast<int>(Order::Balanced) ||
            order > static_cast<int>(Order::Recruit) ||
            command.leaderIndex < 0 || command.leaderIndex > 1) {
            return false;
        }
        const char* leaders[] = {"North Assembly", "South Assembly"};
        game.Advance(command.order, leaders[command.leaderIndex],
                     command.stance);
    } else {
        return false;
    }
    if (record) game.commands.push_back(command);
    return true;
}

std::uint64_t MonthsUntilElection(const Civ::Politics::ElectionTermState& term) {
    return term.electionDue ? 0 : term.termLengthMonths - term.monthsServed;
}

std::string DescribeElectionResult(
    const Civ::Politics::PluralityElectionResult& result) {
    std::ostringstream summary;
    if (result.winnerCandidateId.has_value()) {
        summary << *result.winnerCandidateId << " won with "
                << result.winningVotes << '/' << result.totalVotes << " votes";
    } else if (!result.tiedCandidates.empty()) {
        summary << "Tie between ";
        for (std::size_t i = 0; i < result.tiedCandidates.size(); ++i) {
            if (i != 0) summary << ", ";
            summary << result.tiedCandidates[i];
        }
        summary << " (" << result.winningVotes << '/' << result.totalVotes
                << " votes each)";
    } else {
        summary << "No election result";
    }
    return summary.str();
}

std::string LatestElectionSummary(const CivilizationGame& game) {
    if (game.politics.history.empty()) return "No election has been held yet.";
    return std::string("Latest election: ") + DescribeElectionResult(
        game.politics.history.back().finalResult);
}

std::uint32_t PeacePactMonthsRemaining(const CivilizationGame& game) {
    for (const auto& treaty : game.treaties.ActiveTreaties()) {
        if (treaty.type == Civ::Diplomacy::TreatyType::NonAggressionPact &&
            treaty.factionA == 0 && treaty.factionB == 1) {
            return treaty.monthsRemaining;
        }
    }
    return 0;
}

std::string PeacePactSummary(const CivilizationGame& game) {
    if (game.atWar) {
        return "War is active; a new non-aggression pact cannot be signed in this demo.";
    }
    const auto monthsRemaining = PeacePactMonthsRemaining(game);
    if (monthsRemaining > 0) {
        return std::string("Peace pact active: ") +
            std::to_string(monthsRemaining) +
            " month(s) remain. Renewal is available after expiration.";
    }
    return "No active peace pact. A new six-month pact can be signed.";
}

MonthlyProjection PreviewNextMonth(const CivilizationGame& game, Order order,
                                   int leaderIndex,
                                   BattleStance stance = BattleStance::Balanced) {
    MonthlyProjection projection;
    CivilizationGame projected = game;
    if (projected.finished) {
        projection.endsGame = true;
        projection.wins = projected.won;
        return projection;
    }
    const char* leaders[] = {"North Assembly", "South Assembly"};
    const int safeLeaderIndex = leaderIndex == 1 ? 1 : 0;
    const float populationBefore[] = {game.Population(0), game.Population(1)};
    const float grainBefore[] = {game.Stock(0), game.Stock(1)};
    const float treasuryBefore[] = {game.Treasury(0), game.Treasury(1)};
    const float troopsBefore[] = {game.Troops(0), game.Troops(1)};
    projected.Advance(order, leaders[safeLeaderIndex], stance);
    for (std::size_t region = 0; region < 2; ++region) {
        projection.regions[region] = {
            projected.Population(region) - populationBefore[region],
            projected.Stock(region) - grainBefore[region],
            projected.Treasury(region) - treasuryBefore[region],
            projected.Troops(region) - troopsBefore[region]};
    }
    projection.endsGame = projected.finished;
    projection.wins = projected.won;
    return projection;
}

bool NearlyEqual(float lhs, float rhs) {
    return std::fabs(lhs - rhs) < 0.0001f;
}

bool ReplayCommands(const std::vector<DemoCommand>& commands,
                    CivilizationGame& restored) {
    if (commands.size() > kMaxSaveCommands) return false;
    CivilizationGame candidate;
    for (const auto& command : commands) {
        if (!ApplyCommand(candidate, command, false)) return false;
    }
    candidate.commands = commands;
    restored = std::move(candidate);
    return true;
}

bool ParseInteger(const std::string& text, int& value) {
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::vector<std::string> DescribeGame(const CivilizationGame& game);

bool ValidateBattleFormationForecastComparison() {
    CivilizationGame game;
    const float northTroops = game.Troops(0);
    const float southTroops = game.Troops(1);
    if (northTroops <= 0.0f || southTroops <= 0.0f) {
        std::fprintf(stderr, "formation forecast smoke requires troops on both sides\n");
        return false;
    }

    const auto stateBefore = DescribeGame(game);
    const auto comparison = CompareBattleFormationForecasts(
        game, BattleStance::Balanced);
    if (DescribeGame(game) != stateBefore) {
        std::fprintf(stderr, "formation forecast changed the active game\n");
        return false;
    }

    constexpr std::array expectedFormations = {
        BattleFormation::Balanced, BattleFormation::Vanguard,
        BattleFormation::InfantryLine};
    std::size_t expectedBestIndex = 0;
    float bestExchange = -std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < expectedFormations.size(); ++i) {
        const auto& forecast = comparison.forecasts[i];
        const float expectedNorthDelta = forecast.northlandLosses -
            comparison.forecasts[0].northlandLosses;
        const float expectedSouthDelta = forecast.southbankLosses -
            comparison.forecasts[0].southbankLosses;
        const float expectedExchange =
            (forecast.southbankLosses / southTroops -
             forecast.northlandLosses / northTroops) * 100.0f;
        if (forecast.formation != expectedFormations[i] ||
            !NearlyEqual(comparison.northlandLossDelta[i], expectedNorthDelta) ||
            !NearlyEqual(comparison.southbankLossDelta[i], expectedSouthDelta) ||
            !NearlyEqual(comparison.exchangePercentagePoints[i], expectedExchange) ||
            (i == 0 && (!NearlyEqual(expectedNorthDelta, 0.0f) ||
                        !NearlyEqual(expectedSouthDelta, 0.0f)))) {
            std::fprintf(stderr, "formation forecast comparison mismatch at index %zu\n", i);
            return false;
        }
        if (expectedExchange > bestExchange) {
            bestExchange = expectedExchange;
            expectedBestIndex = i;
        }
    }
    if (comparison.bestExchangeIndex != expectedBestIndex) {
        std::fprintf(stderr, "formation forecast best exchange marker mismatch\n");
        return false;
    }
    std::printf("civilization_demo_formation_forecast_smoke formations=3 balanced_delta=zero exchange=percentage_points best=%s state=unchanged\n",
        BattleFormationName(comparison.forecasts[comparison.bestExchangeIndex].formation));
    return true;
}

std::string SerializeCommands(const std::vector<DemoCommand>& commands) {
    std::ostringstream output;
    output << "STONEPOTATOES_RIVERLANDS\n" << kSaveFormatVersion << '\n' << kSeed << '\n'
           << commands.size() << '\n';
    for (const auto& command : commands) {
        if (command.type == CommandType::Advance) {
            output << "A " << static_cast<int>(command.order) << ' '
                   << command.leaderIndex << ' '
                   << static_cast<int>(command.stance) << '\n';
        } else if (command.type == CommandType::SignPeacePact) {
            output << "P\n";
        } else if (command.type == CommandType::DeclareWar) {
            output << "W " << static_cast<int>(command.stance) << ' '
                   << static_cast<int>(command.terrain) << '\n';
        } else if (command.type == CommandType::SelectBattleFormation) {
            output << "F " << static_cast<int>(command.formation) << '\n';
        } else {
            output << "T " << static_cast<int>(command.terrain) << '\n';
        }
    }
    return output.str();
}

bool DeserializeCommands(const std::string& text,
                         std::vector<DemoCommand>& commands) {
    if (text.size() > kMaxSaveBytes) return false;
    std::istringstream input(text);
    std::string magic;
    int version = 0;
    std::uint32_t seed = 0;
    std::size_t count = 0;
    if (!(input >> magic >> version >> seed >> count) ||
        magic != "STONEPOTATOES_RIVERLANDS" ||
        (version < 1 || version > kSaveFormatVersion) ||
        seed != kSeed || count > kMaxSaveCommands) {
        return false;
    }
    std::vector<DemoCommand> parsed;
    parsed.reserve(count);
    std::string line;
    std::getline(input, line);
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::getline(input, line)) return false;
        std::istringstream commandLine(line);
        std::vector<std::string> fields;
        std::string field;
        while (commandLine >> field) fields.push_back(field);
        if (fields.empty()) return false;
        if (fields[0] == "A") {
            int order = -1;
            int leader = -1;
            int stance = static_cast<int>(BattleStance::Balanced);
            const bool validFieldCount = version >= 3
                ? fields.size() == 4
                : version == 2 ? fields.size() == 3
                               : fields.size() == 3 || fields.size() == 4;
            if (!validFieldCount ||
                !ParseInteger(fields[1], order) ||
                !ParseInteger(fields[2], leader) ||
                (fields.size() == 4 && !ParseInteger(fields[3], stance)) ||
                order < 0 ||
                order > static_cast<int>(Order::Recruit) ||
                leader < 0 || leader > 1 ||
                stance < static_cast<int>(BattleStance::Balanced) ||
                stance > static_cast<int>(BattleStance::Defensive)) {
                return false;
            }
            parsed.push_back({CommandType::Advance,
                              static_cast<Order>(order), leader,
                              static_cast<BattleStance>(stance)});
        } else if (fields[0] == "P" && fields.size() == 1) {
            parsed.push_back({CommandType::SignPeacePact,
                              Order::Balanced, 0});
        } else if (fields[0] == "W" &&
                   ((version >= 4 && fields.size() == 3) ||
                    (version == 3 &&
                     (fields.size() == 1 || fields.size() == 2)) ||
                    (version == 2 && fields.size() == 1))) {
            int stance = static_cast<int>(BattleStance::Balanced);
            int terrain = static_cast<int>(
                BattleTerrain::SouthbankRiverCrossing);
            if (fields.size() == 2 &&
                (!ParseInteger(fields[1], stance) ||
                 stance < static_cast<int>(BattleStance::Balanced) ||
                 stance > static_cast<int>(BattleStance::Defensive))) {
                return false;
            }
            if (version >= 4 &&
                (!ParseInteger(fields[1], stance) ||
                 stance < static_cast<int>(BattleStance::Balanced) ||
                 stance > static_cast<int>(BattleStance::Defensive) ||
                 !ParseInteger(fields[2], terrain) ||
                 terrain < static_cast<int>(
                     BattleTerrain::SouthbankRiverCrossing) ||
                 terrain > static_cast<int>(BattleTerrain::NorthlandHighlands))) {
                return false;
            }
            parsed.push_back({CommandType::DeclareWar,
                              Order::Balanced, 0,
                              static_cast<BattleStance>(stance),
                              static_cast<BattleTerrain>(terrain)});
        } else if (fields[0] == "T" && version >= 4 &&
                   fields.size() == 2) {
            int terrain = -1;
            if (!ParseInteger(fields[1], terrain) ||
                terrain < static_cast<int>(
                    BattleTerrain::SouthbankRiverCrossing) ||
                terrain > static_cast<int>(BattleTerrain::NorthlandHighlands)) {
                return false;
            }
            parsed.push_back({CommandType::SelectBattleTerrain,
                Order::Balanced, 0, BattleStance::Balanced,
                static_cast<BattleTerrain>(terrain)});
        } else if (fields[0] == "F" && version >= 5 &&
                   fields.size() == 2) {
            int formation = -1;
            if (!ParseInteger(fields[1], formation) ||
                formation < static_cast<int>(BattleFormation::Balanced) ||
                formation > static_cast<int>(BattleFormation::InfantryLine)) {
                return false;
            }
            parsed.push_back({CommandType::SelectBattleFormation,
                Order::Balanced, 0, BattleStance::Balanced,
                BattleTerrain::SouthbankRiverCrossing,
                static_cast<BattleFormation>(formation)});
        } else {
            return false;
        }
    }
    std::string extra;
    if (input >> extra) return false;
    commands = std::move(parsed);
    return true;
}

bool RestoreFromText(const std::string& text, CivilizationGame& game) {
    std::vector<DemoCommand> commands;
    CivilizationGame candidate;
    if (!DeserializeCommands(text, commands) ||
        !ReplayCommands(commands, candidate)) {
        return false;
    }
    game = std::move(candidate);
    return true;
}

bool SaveGame(const CivilizationGame& game, std::string& status,
              const char* path = kSavePath) {
    if (game.commands.size() > kMaxSaveCommands) {
        status = "Save failed: too many recorded actions.";
        return false;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        status = std::string("Save failed: cannot write ") + path;
        return false;
    }
    file << SerializeCommands(game.commands);
    file.flush();
    if (!file) {
        status = "Save failed while writing the action log.";
        return false;
    }
    status = std::string("Saved to ") + path;
    return true;
}

bool LoadGame(CivilizationGame& game, std::string& status,
              const char* path = kSavePath) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        status = std::string("Load failed: cannot read ") + path;
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff fileSize = file.tellg();
    if (fileSize < 0 || static_cast<std::uint64_t>(fileSize) > kMaxSaveBytes) {
        status = "Load failed: invalid, unsupported, or incomplete save.";
        return false;
    }
    std::string text(static_cast<std::size_t>(fileSize), '\0');
    file.seekg(0, std::ios::beg);
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (file.gcount() != static_cast<std::streamsize>(text.size()) ||
        !RestoreFromText(text, game)) {
        status = "Load failed: invalid, unsupported, or incomplete save.";
        return false;
    }
    status = std::string("Loaded and replayed ") +
             std::to_string(game.commands.size()) + " commands from " + path;
    return true;
}

struct ScopedSaveFile {
    std::string path;
    ~ScopedSaveFile() { std::remove(path.c_str()); }
};

std::vector<std::string> DescribeGame(const CivilizationGame& game) {
    std::vector<std::string> result = game.history;
    result.insert(result.end(), game.events.begin(), game.events.end());
    std::ostringstream final;
    final.precision(9);
    final << "state=" << game.month << ':' << game.Population(0) << ':'
          << game.Population(1) << ':' << game.Stock(0) << ':' << game.Stock(1)
          << ':' << game.Treasury(0) << ':' << game.Treasury(1) << ':'
          << game.Currency(0) << ':' << game.Currency(1) << ':'
          << game.Troops(0) << ':' << game.Troops(1) << ':'
          << game.northArmy.Stock(Civ::Military::MilitarySupplyStockName()) << ':'
          << game.southArmy.Stock(Civ::Military::MilitarySupplyStockName()) << ':'
          << game.northCombatReadiness << ':' << game.southCombatReadiness << ':'
          << game.northBattleSupplyUpkeep << ':'
          << game.southBattleSupplyUpkeep << ':'
          << game.Trait(0) << ':' << game.Trait(1) << ':'
          << game.culture.Stock(Civ::Culture::CultureTraitStockName(0, 1)) << ':'
          << game.culture.Stock(Civ::Culture::CultureTraitStockName(1, 1)) << ':'
          << game.diplomacy.Stock(Civ::Diplomacy::RelationStockName(0, 1)) << ':'
          << game.politics.leadership.officeHolderId << ':'
          << game.politics.history.size() << ':'
          << game.politics.term.monthsServed << ':'
          << game.politics.term.monthsPastDue << ':'
          << game.politics.term.electionDue << ':'
          << game.treaties.ActiveTreaties().size() << ':' << game.atWar << ':'
          << game.battleResolved << ':' << game.battleOngoing << ':'
          << static_cast<int>(game.battleTerrain) << ':'
          << static_cast<int>(game.nextBattleTerrain) << ':'
          << static_cast<int>(game.battleFormation) << ':'
          << static_cast<int>(game.nextBattleFormation) << ':'
          << static_cast<int>(game.battleWeather) << ':'
          << game.battleRoundMonth << ':'
          << static_cast<int>(game.battleStance) << ':'
          << static_cast<int>(game.southBattleStance) << ':'
          << game.southBattleStanceReason << ':'
          << static_cast<int>(game.southBattleTactic) << ':'
          << game.southBattleTacticReason << ':'
          << game.northEffectiveTerrainReduction << ':'
          << game.southEffectiveTerrainReduction << ':'
          << BattleGroupStateSignature(game.northBattleGroups) << ':'
          << BattleGroupStateSignature(game.southBattleGroups);
    if (game.battleResolved) {
        final << ':' << game.openingBattle.attackerLosses << ':'
              << game.openingBattle.defenderLosses << ':'
              << game.openingBattle.survivingAttackers << ':'
              << game.openingBattle.survivingDefenders << ':'
              << game.openingBattle.roundsCompleted;
    }
    for (const auto& treaty : game.treaties.ActiveTreaties()) {
        final << ':' << treaty.factionA << ':' << treaty.factionB << ':'
              << static_cast<int>(treaty.type) << ':' << treaty.monthsRemaining;
    }
    for (const auto& election : game.politics.history) {
        final << ":election=" << DescribeElectionResult(election.finalResult)
              << ':' << static_cast<int>(election.status);
    }
    result.push_back(final.str());
    result.push_back(game.finished && game.won ? "result=victory" :
                     game.finished ? "result=defeat" : "result=incomplete");
    return result;
}

int RunSmoke(bool expectVictory) {
    if (!ValidateBattleFormationForecastComparison()) return 1;

    CivilizationGame treatyGame;
    if (PeacePactMonthsRemaining(treatyGame) != 6) {
        std::fprintf(stderr, "initial peace pact duration was not reported\n");
        return 1;
    }
    for (int month = 0; month < 5; ++month) {
        treatyGame.Advance(Order::Balanced, "North Assembly");
    }
    if (PeacePactMonthsRemaining(treatyGame) != 1) {
        std::fprintf(stderr, "peace pact countdown did not reach its final month\n");
        return 1;
    }
    treatyGame.Advance(Order::Balanced, "North Assembly");
    if (PeacePactMonthsRemaining(treatyGame) != 0 ||
        PeacePactSummary(treatyGame) !=
            "No active peace pact. A new six-month pact can be signed." ||
        !ApplyCommand(treatyGame,
            {CommandType::SignPeacePact, Order::Balanced, 0}, false) ||
        PeacePactMonthsRemaining(treatyGame) != 6) {
        std::fprintf(stderr, "expired peace pact could not be renewed\n");
        return 1;
    }

    CivilizationGame warGame;
    const auto protectedState = DescribeGame(warGame);
    if (ApplyCommand(warGame,
            {CommandType::DeclareWar, Order::Balanced, 0}, true) ||
        DescribeGame(warGame) != protectedState || !warGame.commands.empty()) {
        std::fprintf(stderr, "active peace pact did not block war without side effects\n");
        return 1;
    }
    for (int month = 0; month < 6; ++month) {
        if (!ApplyCommand(warGame,
                {CommandType::Advance, Order::Balanced, 0}, true)) return 1;
    }
    if (PeacePactMonthsRemaining(warGame) != 0 ||
        !ApplyCommand(warGame,
            {CommandType::DeclareWar, Order::Balanced, 0}, true) ||
        !warGame.atWar ||
        warGame.events.back().find("First battle: Northland lost ") != 0) {
        std::fprintf(stderr, "war declaration did not unlock after pact expiration\n");
        return 1;
    }
    if (ApplyCommand(warGame,
            {CommandType::SignPeacePact, Order::Balanced, 0}, true)) {
        std::fprintf(stderr, "peace pact was signed while war was active\n");
        return 1;
    }
    CivilizationGame restoredWar;
    if (!RestoreFromText(SerializeCommands(warGame.commands), restoredWar) ||
        DescribeGame(restoredWar) != DescribeGame(warGame)) {
        std::fprintf(stderr, "saved war declaration did not replay correctly\n");
        return 1;
    }

    CivilizationGame projectionSource;
    const auto sourceBefore = DescribeGame(projectionSource);
    const auto projection = PreviewNextMonth(projectionSource, Order::Harvest, 0);
    if (DescribeGame(projectionSource) != sourceBefore) {
        std::fprintf(stderr, "monthly preview changed the active civilization game\n");
        return 1;
    }
    CivilizationGame projectedActual = projectionSource;
    projectedActual.Advance(Order::Harvest, "North Assembly");
    for (std::size_t region = 0; region < 2; ++region) {
        const auto& delta = projection.regions[region];
        if (!NearlyEqual(projectedActual.Population(region) - projectionSource.Population(region), delta.population) ||
            !NearlyEqual(projectedActual.Stock(region) - projectionSource.Stock(region), delta.grain) ||
            !NearlyEqual(projectedActual.Treasury(region) - projectionSource.Treasury(region), delta.treasury) ||
            !NearlyEqual(projectedActual.Troops(region) - projectionSource.Troops(region), delta.troops)) {
            std::fprintf(stderr, "monthly preview did not match the next policy result\n");
            return 1;
        }
    }

    auto electionTerm = Civ::Politics::BeginElectionTerm({kTermMonths});
    if (MonthsUntilElection(electionTerm) != kTermMonths) return 1;
    for (int month = 0; month < kTermMonths - 1; ++month) {
        electionTerm = Civ::Politics::AdvanceElectionTerm(electionTerm, 1);
    }
    if (MonthsUntilElection(electionTerm) != 1) {
        std::fprintf(stderr, "election countdown did not reach the final month\n");
        return 1;
    }
    electionTerm = Civ::Politics::AdvanceElectionTerm(electionTerm, 1);
    if (!electionTerm.electionDue || MonthsUntilElection(electionTerm) != 0) {
        std::fprintf(stderr, "election countdown did not report a due election\n");
        return 1;
    }

    CivilizationGame chosenSouth;
    for (int month = 0; month < kTermMonths - 1; ++month) {
        if (!ApplyCommand(chosenSouth,
                {CommandType::Advance, Order::Balanced, 0}, false)) return 1;
        if (chosenSouth.politics.leadership.officeHolderId != "North Assembly") {
            std::fprintf(stderr, "candidate choice changed leadership before the election\n");
            return 1;
        }
    }
    if (!ApplyCommand(chosenSouth,
            {CommandType::Advance, Order::Balanced, 1}, false) ||
        chosenSouth.politics.leadership.officeHolderId != "South Assembly" ||
        chosenSouth.politics.history.size() != 1 ||
        chosenSouth.politics.history.back().finalResult.winningVotes != 3 ||
        chosenSouth.politics.history.back().finalResult.totalVotes != 3 ||
        !chosenSouth.politics.history.back().finalResult.winnerCandidateId.has_value() ||
        *chosenSouth.politics.history.back().finalResult.winnerCandidateId !=
            "South Assembly" ||
        chosenSouth.events.back() !=
            "Election result: South Assembly won with 3/3 votes; a new term began.") {
        std::fprintf(stderr, "election did not apply the selected candidate at term end\n");
        return 1;
    }

    ScopedSaveFile smokeSave{
        expectVictory ? "civilization-demo-win-smoke-save.txt"
                      : "civilization-demo-loss-smoke-save.txt"};
    CivilizationGame original;
    for (int month = 0; month < kGameMonths && !original.finished; ++month) {
        const Order order = expectVictory ? Order::Balanced : Order::ExportGrain;
        if (!ApplyCommand(original,
                {CommandType::Advance, order, month % 2}, true)) {
            return 1;
        }
        if (expectVictory && month == 5 && !original.finished &&
            !ApplyCommand(original,
                {CommandType::SignPeacePact, Order::Balanced, 0}, true)) {
            return 1;
        }
    }
    const bool expectedVictory = expectVictory;
    if (!original.finished || original.won != expectedVictory) {
        std::fprintf(stderr, "civilization demo smoke ended in the wrong state\n");
        return 2;
    }

    const std::string save = SerializeCommands(original.commands);
    CivilizationGame restored;
    std::string saveStatus;
    if (!SaveGame(original, saveStatus, smokeSave.path.c_str()) ||
        !LoadGame(restored, saveStatus, smokeSave.path.c_str()) ||
        DescribeGame(original) != DescribeGame(restored)) {
        std::fprintf(stderr, "civilization demo disk save/replay did not restore the same state\n");
        return 3;
    }
    std::string legacySave = save;
    const auto legacyVersionStart = legacySave.find('\n') + 1;
    const auto legacyVersionEnd = legacySave.find('\n', legacyVersionStart);
    legacySave.replace(legacyVersionStart,
                       legacyVersionEnd - legacyVersionStart, "1");
    CivilizationGame restoredLegacy;
    if (!RestoreFromText(legacySave, restoredLegacy) ||
        DescribeGame(original) != DescribeGame(restoredLegacy)) {
        std::fprintf(stderr, "version 1 save compatibility was lost\n");
        return 3;
    }

    const auto diskRestoredState = DescribeGame(restored);
    {
        std::ofstream corrupt(smokeSave.path, std::ios::binary | std::ios::trunc);
        corrupt << "not a valid civilization save\n";
        if (!corrupt) {
            std::fprintf(stderr, "civilization demo smoke could not corrupt its temporary save\n");
            return 4;
        }
    }
    if (LoadGame(restored, saveStatus, smokeSave.path.c_str()) ||
        DescribeGame(restored) != diskRestoredState) {
        std::fprintf(stderr, "invalid disk save changed the active civilization game\n");
        return 4;
    }

    std::vector<std::string> invalidSaves;
    std::string badVersion = save;
    const auto versionLine = badVersion.find('\n') + 1;
    const auto versionEnd = badVersion.find('\n', versionLine);
    badVersion.replace(versionLine, versionEnd - versionLine, "99");
    invalidSaves.push_back(std::move(badVersion));
    invalidSaves.push_back(save.substr(0, save.size() > 3 ? save.size() - 3 : 0));
    invalidSaves.push_back(save + "unexpected-data\n");
    invalidSaves.push_back(std::string(kMaxSaveBytes + 1, 'x'));
    const auto countLine = badVersion.find('\n', versionEnd + 1);
    const auto countEnd = badVersion.find('\n', countLine + 1);
    std::string oversizedCount = save;
    const auto countStart = oversizedCount.find('\n',
        oversizedCount.find('\n', oversizedCount.find('\n') + 1) + 1) + 1;
    const auto savedCountEnd = oversizedCount.find('\n', countStart);
    if (countEnd != std::string::npos && savedCountEnd != std::string::npos) {
        oversizedCount.replace(countStart, savedCountEnd - countStart, "999");
        invalidSaves.push_back(std::move(oversizedCount));
    }
    const auto firstAction = save.find("A ");
    if (firstAction != std::string::npos) {
        std::string invalidOrder = save;
        const auto firstOrder = firstAction + 2;
        const auto orderEnd = invalidOrder.find(' ', firstOrder);
        invalidOrder.replace(firstOrder, orderEnd - firstOrder, "99");
        invalidSaves.push_back(std::move(invalidOrder));
    }
    const auto savedState = DescribeGame(restored);
    for (const auto& invalid : invalidSaves) {
        if (RestoreFromText(invalid, restored) ||
            DescribeGame(restored) != savedState) {
            std::fprintf(stderr, "invalid save was accepted or changed the active game\n");
            return 5;
        }
    }

    // A partial restore must accept further commands and match a direct run.
    std::vector<DemoCommand> partial(original.commands.begin(),
        original.commands.begin() + std::min<std::size_t>(2, original.commands.size()));
    CivilizationGame continued;
    CivilizationGame direct;
    const DemoCommand continuation{CommandType::Advance, Order::Harvest, 1};
    partial.push_back(continuation);
    if (!ReplayCommands(partial, direct) ||
        !RestoreFromText(SerializeCommands(
            std::vector<DemoCommand>(partial.begin(), partial.end() - 1)), continued) ||
        !ApplyCommand(continued, continuation, true) ||
        DescribeGame(direct) != DescribeGame(continued)) {
        std::fprintf(stderr, "loaded civilization demo could not continue deterministically\n");
        return 6;
    }

    std::printf("civilization_demo_save_smoke seed=%u commands=%zu disk_round_trip=identical invalid_saves=rejected result=%s\n",
                kSeed, original.commands.size(), expectedVictory ? "victory" : "defeat");
    return 0;
}

void DrawGame(StonePotatoes::Rendering::Renderer& renderer,
              CivilizationGame& game, Order& order, int& leaderIndex,
              BattleStance& stance) {
    static std::string saveStatus = std::string("Save path: ") + kSavePath;
    const float northRadius = 10.0f + std::sqrt(std::max(game.Population(0), 0.0f)) * 0.25f;
    const float southRadius = 10.0f + std::sqrt(std::max(game.Population(1), 0.0f)) * 0.25f;
    const float northTrait = std::clamp(game.Trait(0), 0.0f, 1.0f);
    const float southTrait = std::clamp(game.Trait(1), 0.0f, 1.0f);
    renderer.DrawCircle(-24.0f, 0.0f, northRadius,
                        {0.25f, 0.35f + northTrait * 0.45f, 0.8f});
    renderer.DrawCircle(24.0f, 0.0f, southRadius,
                        {0.8f, 0.3f + southTrait * 0.45f, 0.2f});

    renderer.BeginImGui();
    ImGui::SetNextWindowSize(ImVec2(520.0f, 620.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Riverlands | Civilization Demo");
    ImGui::Text("Year 1  |  Month %d / %d  |  Seed %u", game.month, kGameMonths, kSeed);
    ImGui::TextWrapped("Keep both regions alive and finish with enough grain, treasury, and troops.");
    ImGui::Text("Currency supply %.0f / %.0f",
        game.Currency(0), game.Currency(1));
    ImGui::Separator();
    ImGui::Text("Northland  population %.0f  grain %.0f  treasury %.0f  troops %.0f  supplies %.0f",
        game.Population(0), game.Stock(0), game.Treasury(0), game.Troops(0),
        game.northArmy.Stock(Civ::Military::MilitarySupplyStockName()));
    ImGui::Text("Southbank  population %.0f  grain %.0f  treasury %.0f  troops %.0f  supplies %.0f",
        game.Population(1), game.Stock(1), game.Treasury(1), game.Troops(1),
        game.southArmy.Stock(Civ::Military::MilitarySupplyStockName()));
    ImGui::Text("Culture %.2f / %.2f  |  Relation %.2f  |  Pacts %zu",
        game.Trait(0), game.Trait(1),
        game.diplomacy.Stock(Civ::Diplomacy::RelationStockName(0, 1)),
        game.treaties.ActiveTreaties().size());
    const auto peacePactStatus = PeacePactSummary(game);
    ImGui::TextWrapped("%s", peacePactStatus.c_str());
    ImGui::Text("Next Advance weather forecast: %s",
        BattleWeatherName(WeatherForMonth(game.month + 1)));
    if (game.battleResolved) {
        ImGui::TextWrapped("Current battlefield: %s, month %d, %s; Northland protection %.0f%% base / %.0f%% effective, Southbank %.0f%% base / %.0f%% effective.",
            BattleTerrainName(game.battleTerrain),
            game.battleRoundMonth, BattleWeatherName(game.battleWeather),
            BaseTerrainDamageReduction(game.battleTerrain, true) * 100.0f,
            game.northEffectiveTerrainReduction * 100.0f,
            BaseTerrainDamageReduction(game.battleTerrain, false) * 100.0f,
            game.southEffectiveTerrainReduction * 100.0f);
        ImGui::Text("Last volley battle rations queued: %.1f / %.1f (weather x%.1f)",
            game.northBattleSupplyUpkeep, game.southBattleSupplyUpkeep,
            WeatherSupplyFactor(game.battleWeather));
        ImGui::TextWrapped("Unit groups — Northland: %s; Southbank: %s",
            BattleGroupSummary(game.northBattleGroups).c_str(),
            BattleGroupSummary(game.southBattleGroups).c_str());
        ImGui::TextWrapped("Southbank composition: %s (%s)",
            SouthbankTacticName(game.southBattleTactic),
            game.southBattleTacticReason.c_str());
        if (game.atWar) {
            ImGui::TextColored(ImVec4(0.95f, 0.25f, 0.2f, 1.0f),
                               "War declared against Southbank.");
        }
        const auto battleReport = BattleReportSummary(game);
        ImGui::TextWrapped("%s %s; casualties apply on the next Advance.",
            battleReport.c_str(), game.battleOngoing ? "Engagement ongoing"
                                                     : "Engagement concluded");
        ImGui::TextWrapped("Southbank AI: %s (%s)",
            BattleStanceName(game.southBattleStance),
            game.southBattleStanceReason.c_str());
    }
    ImGui::Text("Leader: %s  |  Election history: %zu",
        game.politics.leadership.officeHolderId.c_str(), game.politics.history.size());
    ImGui::Text("Current term: %llu / %llu months",
        static_cast<unsigned long long>(game.politics.term.monthsServed),
        static_cast<unsigned long long>(game.politics.term.termLengthMonths));
    const auto monthsUntilElection = MonthsUntilElection(game.politics.term);
    if (monthsUntilElection == 1) {
        ImGui::TextWrapped("Election resolves on the next Advance; the selected candidate takes office immediately.");
    } else {
        ImGui::TextWrapped("Next election in %llu month(s). The selection below applies only at term end.",
            static_cast<unsigned long long>(monthsUntilElection));
    }
    const auto latestElection = LatestElectionSummary(game);
    ImGui::TextWrapped("%s", latestElection.c_str());
    ImGui::Separator();
    static const char* orders[] = {
        "Balanced supply", "Fund a harvest", "Send grain south", "Recruit militia"};
    int selectedOrder = static_cast<int>(order);
    ImGui::Combo("Next month's order", &selectedOrder, orders, IM_ARRAYSIZE(orders));
    order = static_cast<Order>(selectedOrder);
    static const char* stances[] = {"Balanced", "Aggressive", "Defensive"};
    int selectedStance = static_cast<int>(stance);
    ImGui::Combo("Battle stance", &selectedStance, stances,
                 IM_ARRAYSIZE(stances));
    stance = static_cast<BattleStance>(selectedStance);
    ImGui::TextWrapped("Aggressive: +25%% damage, +25%% incoming losses. Defensive: -25%% damage, -25%% incoming losses.");
    static const char* terrainNames[] = {
        "Southbank river crossing", "Open plains", "Northland highlands"};
    int selectedTerrain = static_cast<int>(game.nextBattleTerrain);
    if (ImGui::Combo("Next battlefield", &selectedTerrain, terrainNames,
                     IM_ARRAYSIZE(terrainNames))) {
        ApplyCommand(game, {CommandType::SelectBattleTerrain, Order::Balanced,
            0, BattleStance::Balanced,
            static_cast<BattleTerrain>(selectedTerrain)}, true);
    }
    ImGui::TextWrapped("River crossing favors Southbank (+15%% defense); highlands favor Northland (+15%%); plains are neutral.");
    ImGui::TextWrapped("Rain increases river protection by 10 percentage points and reduces readiness by 10%%; snow boosts highland protection by 10 points and reduces readiness by 20%%.");
    static const char* formationNames[] = {
        "Balanced", "Vanguard", "Infantry Line"};
    int selectedFormation = static_cast<int>(game.nextBattleFormation);
    if (!game.atWar && !game.finished) {
        if (ImGui::Combo("Northland formation", &selectedFormation,
                         formationNames, IM_ARRAYSIZE(formationNames))) {
            ApplyCommand(game, {CommandType::SelectBattleFormation,
                Order::Balanced, 0, BattleStance::Balanced,
                BattleTerrain::SouthbankRiverCrossing,
                static_cast<BattleFormation>(selectedFormation)}, true);
        }
    } else {
        ImGui::TextDisabled("Northland formation: %s",
            BattleFormationName(game.battleFormation));
    }
    ImGui::TextWrapped("%s", BattleFormationDescription(
        game.nextBattleFormation));
    if (!game.atWar && !game.finished &&
        game.treaties.CanDeclareWar(0, 1)) {
        static BattleFormationForecastComparison comparison;
        static bool forecastCacheValid = false;
        static int cachedMonth = -1;
        static BattleTerrain cachedTerrain = BattleTerrain::SouthbankRiverCrossing;
        static BattleStance cachedStance = BattleStance::Balanced;
        static float cachedNorthTroops = -1.0f;
        static float cachedSouthTroops = -1.0f;
        static float cachedNorthSupplies = -1.0f;
        static float cachedSouthSupplies = -1.0f;
        const float northTroops = game.Troops(0);
        const float southTroops = game.Troops(1);
        const float northSupplies = game.northArmy.Stock(
            Civ::Military::MilitarySupplyStockName());
        const float southSupplies = game.southArmy.Stock(
            Civ::Military::MilitarySupplyStockName());
        const bool hasForces = northTroops > 0.0f && southTroops > 0.0f;
        if (hasForces && (!forecastCacheValid || cachedMonth != game.month ||
            cachedTerrain != game.nextBattleTerrain || cachedStance != stance ||
            cachedNorthTroops != northTroops || cachedSouthTroops != southTroops ||
            cachedNorthSupplies != northSupplies ||
            cachedSouthSupplies != southSupplies)) {
            comparison = CompareBattleFormationForecasts(game, stance);
            cachedMonth = game.month;
            cachedTerrain = game.nextBattleTerrain;
            cachedStance = stance;
            cachedNorthTroops = northTroops;
            cachedSouthTroops = southTroops;
            cachedNorthSupplies = northSupplies;
            cachedSouthSupplies = southSupplies;
            forecastCacheValid = true;
        }
        if (!hasForces) {
            ImGui::TextDisabled("No battle forecast: both sides need troops.");
        } else {
            ImGui::TextWrapped("Opening volley estimate for this battlefield, weather, supplies, and stance:");
            ImGui::TextWrapped("Casualties; parentheses show change versus Balanced (positive means more losses).");
            ImGui::TextWrapped("Exchange = Southbank loss share minus Northland loss share; positive favors Northland.");
            for (std::size_t i = 0; i < 3; ++i) {
                const auto& forecast = comparison.forecasts[i];
                ImGui::BulletText(
                    "%s: Northland %.1f (%+.1f), Southbank %.1f (%+.1f); exchange %+.1f pp; AI %s (%s)%s%s",
                    BattleFormationName(forecast.formation),
                    forecast.northlandLosses,
                    comparison.northlandLossDelta[i],
                    forecast.southbankLosses,
                    comparison.southbankLossDelta[i],
                    comparison.exchangePercentagePoints[i],
                    SouthbankTacticName(forecast.southbankTactic),
                    forecast.southbankTacticReason.c_str(),
                    i == comparison.bestExchangeIndex
                        ? " [best relative exchange]" : "",
                    forecast.formation == game.nextBattleFormation
                        ? " (selected)" : "");
            }
        }
    }
    const char* leaders[] = {"North Assembly", "South Assembly"};
    ImGui::Combo("Candidate at term end", &leaderIndex, leaders, IM_ARRAYSIZE(leaders));
    if (!game.finished) {
        const auto projection = PreviewNextMonth(game, order, leaderIndex,
                                                 stance);
        ImGui::TextWrapped("Next Advance projection (model estimate; does not change the game):");
        ImGui::Text("Northland Δ population %+.1f, grain %+.1f, treasury %+.1f, troops %+.1f",
            projection.regions[0].population, projection.regions[0].grain,
            projection.regions[0].treasury, projection.regions[0].troops);
        ImGui::Text("Southbank Δ population %+.1f, grain %+.1f, treasury %+.1f, troops %+.1f",
            projection.regions[1].population, projection.regions[1].grain,
            projection.regions[1].treasury, projection.regions[1].troops);
        if (projection.endsGame) {
            ImGui::TextWrapped("This advance ends the game: %s.",
                projection.wins ? "victory" : "defeat");
        }
    }
    if (!game.finished && ImGui::Button("Advance one month")) {
        ApplyCommand(game, {CommandType::Advance, order, leaderIndex, stance}, true);
    }
    ImGui::SameLine();
    if (!game.finished && !game.atWar &&
        PeacePactMonthsRemaining(game) == 0) {
        if (ImGui::Button("Sign 6-month peace pact")) {
            ApplyCommand(game,
                {CommandType::SignPeacePact, Order::Balanced, 0}, true);
        }
    } else if (PeacePactMonthsRemaining(game) > 0) {
        ImGui::TextDisabled("Pact renewal becomes available after expiration.");
    }
    if (!game.finished && !game.atWar &&
        game.treaties.CanDeclareWar(0, 1)) {
        if (ImGui::Button("Declare war on Southbank")) {
            ApplyCommand(game,
                {CommandType::DeclareWar, Order::Balanced, 0, stance,
                 game.nextBattleTerrain}, true);
        }
    } else if (!game.atWar && !game.treaties.CanDeclareWar(0, 1)) {
        ImGui::TextDisabled("The active non-aggression pact blocks war.");
    } else if (game.atWar) {
        ImGui::TextDisabled("The engagement continues one volley per monthly Advance.");
    } else if (game.finished) {
        ImGui::TextDisabled("The scenario is complete; no further war actions are available.");
    }
    if (ImGui::Button("Save")) SaveGame(game, saveStatus);
    ImGui::SameLine();
    if (ImGui::Button("Load and replay")) LoadGame(game, saveStatus);
    ImGui::TextWrapped("%s", saveStatus.c_str());
    if (game.finished) {
        ImGui::Separator();
        ImGui::TextColored(game.won ? ImVec4(0.3f, 0.9f, 0.4f, 1.0f)
                                    : ImVec4(0.95f, 0.25f, 0.2f, 1.0f),
                           "%s", game.won ? "VICTORY — the Riverlands endured!"
                                          : "DEFEAT — the Riverlands fell.");
        if (ImGui::Button("Restart")) game = CivilizationGame{};
    }
    ImGui::Separator();
    if (ImGui::BeginChild("History", ImVec2(0.0f, 170.0f), true)) {
        for (auto it = game.events.rbegin(); it != game.events.rend(); ++it) ImGui::TextWrapped("%s", it->c_str());
        for (auto it = game.history.rbegin(); it != game.history.rend(); ++it) ImGui::TextWrapped("%s", it->c_str());
    }
    ImGui::EndChild();
    ImGui::End();
    renderer.EndImGui();
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--smoke") return RunSmoke(true);
    if (argc == 2 && std::string(argv[1]) == "--smoke-loss") return RunSmoke(false);
    if (argc > 1) {
        std::fprintf(stderr, "usage: StonePotatoesCivilizationDemo [--smoke|--smoke-loss]\n");
        return 2;
    }

    if (!StonePotatoes::Platform::Initialize()) {
        std::fprintf(stderr, "failed to initialize platform\n");
        return 1;
    }
    StonePotatoes::Rendering::Renderer renderer;
    if (!renderer.Initialize({1280, 800, "StonePotatoes Civilization: Riverlands"})) {
        StonePotatoes::Platform::Shutdown();
        return 1;
    }
    CivilizationGame game;
    Order order = Order::Balanced;
    BattleStance stance = BattleStance::Balanced;
    int leaderIndex = 0;
    while (!renderer.ShouldClose()) {
        renderer.BeginFrame();
        renderer.SetView(0.0f, 0.0f, 1.0f);
        DrawGame(renderer, game, order, leaderIndex, stance);
        renderer.EndFrame();
    }
    renderer.Shutdown();
    StonePotatoes::Platform::Shutdown();
    return 0;
}
