// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include <civilization/culture/CultureDiffusion.h>
#include <civilization/diplomacy/Diplomacy.h>
#include <civilization/diplomacy/TreatyLedger.h>
#include <civilization/economic/CurrencySupply.h>
#include <civilization/economic/TradeNetwork.h>
#include <civilization/military/MilitaryLogistics.h>
#include <civilization/politics/ElectionCycle.h>
#include <civilization/population/PopulationDynamics.h>

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace Civ = StonePotatoes::Civilization;

struct ScenarioReplay {
    std::vector<std::string> history;
    std::vector<std::string> events;
};

ScenarioReplay RunCivilizationScenario(std::uint32_t seed) {
    using namespace Civ;

    Population::RegionalPopulationConfig populationConfig;
    populationConfig.initialPopulationByRegion = {1200.0f, 900.0f};
    populationConfig.carryingCapacityByRegion = {2500.0f, 2000.0f};
    populationConfig.intrinsicGrowthRatePerMonthByRegion = {0.01f, 0.008f};
    populationConfig.monthlyMigrationFromRegionToRegion = {
        {0.0f, 12.0f}, {5.0f, 0.0f}};
    auto population = Population::BuildRegionalPopulationModel(populationConfig);

    Economic::TradeNetworkConfig tradeConfig;
    tradeConfig.initialStockByRegion = {400.0f, 250.0f};
    tradeConfig.storageCapacityByRegion = {1000.0f, 800.0f};
    tradeConfig.monthlyProductionByRegion = {20.0f, 8.0f};
    tradeConfig.monthlyConsumptionByRegion = {7.0f, 12.0f};
    tradeConfig.monthlyTradeFromRegionToRegion = {
        {0.0f, 16.0f}, {4.0f, 0.0f}};
    tradeConfig.initialFundsByRegion = {500.0f, 450.0f};
    tradeConfig.monthlyFundsIncomeByRegion = {15.0f, 12.0f};
    tradeConfig.monthlyTransactionPricePerUnitFromRegionToRegion = {
        {0.0f, 2.0f}, {1.5f, 0.0f}};
    auto trade = Economic::BuildTradeNetworkModel(tradeConfig);

    Culture::CultureDiffusionConfig cultureConfig;
    cultureConfig.initialTraitsByRegion = {{0.8f, 0.25f}, {0.2f, 0.75f}};
    cultureConfig.monthlyAssimilationRateFromRegionToRegion = {
        {0.0f, 0.1f}, {0.08f, 0.0f}};
    auto culture = Culture::BuildCultureDiffusionModel(cultureConfig);

    Diplomacy::DiplomacyConfig diplomacyConfig;
    diplomacyConfig.initialRelationByFaction = {{0.0f, 0.35f}, {-0.2f, 0.0f}};
    diplomacyConfig.monthlyRelationChangeByFaction = {
        {0.0f, 0.01f}, {0.015f, 0.0f}};
    auto diplomacy = Diplomacy::BuildDiplomacyModel(diplomacyConfig);

    Economic::CurrencySupplyConfig currencyConfig;
    currencyConfig.initialSupply = 1000.0f;
    currencyConfig.monthlyIssuance = 8.0f;
    currencyConfig.monthlyBurn = 3.0f;
    currencyConfig.maximumSupply = 1500.0f;
    auto currencyA = Economic::BuildCurrencySupplyModel(currencyConfig);
    auto currencyB = Economic::BuildCurrencySupplyModel(currencyConfig);
    currencyA.SetSeed(seed);
    currencyB.SetSeed(seed ^ 0x9e3779b9U);
    currencyA.AddRandomEvent(2, Economic::CurrencySupplyStockName(), -7.0f, 0.5f);
    currencyB.AddRandomEvent(2, Economic::CurrencySupplyStockName(), -5.0f, 0.5f);

    Military::MilitaryLogisticsConfig forceAConfig;
    forceAConfig.initialTroops = 220.0f;
    forceAConfig.initialSupplies = 900.0f;
    forceAConfig.monthlyRecruitment = 4.0f;
    forceAConfig.monthlySupplyProduction = 35.0f;
    forceAConfig.supplyPerTroopPerMonth = 0.1f;
    forceAConfig.baseAttritionRatePerMonth = 0.001f;
    auto forceA = Military::BuildMilitaryLogisticsModel(forceAConfig);
    auto forceBConfig = forceAConfig;
    forceBConfig.initialTroops = 180.0f;
    forceBConfig.initialSupplies = 750.0f;
    forceBConfig.monthlyRecruitment = 3.0f;
    auto forceB = Military::BuildMilitaryLogisticsModel(forceBConfig);

    Diplomacy::TreatyLedger treaties;
    Politics::ElectionCycleState politics;
    politics.leadership = {"civ-north", 1};
    politics.term = Politics::BeginElectionTerm({4});
    Politics::ElectionCycleRequest electionRequest;
    electionRequest.config.government = {Politics::GovernmentForm::Electoral, 4};
    electionRequest.candidateIds = {"civ-north", "civ-south"};
    electionRequest.eligibleVoterIds = {"voter-a", "voter-b", "voter-c"};

    ScenarioReplay replay;
    replay.history.reserve(12);
    for (int month = 0; month < 12; ++month) {
        if (month == 0) {
            if (!treaties.Sign(Diplomacy::TreatyType::NonAggressionPact,
                               0, 1, 12)) {
                throw std::runtime_error("scenario failed to sign treaty");
            }
            replay.events.push_back("month=0 treaty:signed");
        }

        politics.term = Politics::AdvanceElectionTerm(politics.term, 1);
        if (politics.term.electionDue) {
            const bool southWins = ((seed + static_cast<std::uint32_t>(month)) & 1U) != 0;
            electionRequest.firstRoundBallots = southWins
                ? std::vector<Politics::ElectionBallot>{{"voter-a", "civ-south"},
                    {"voter-b", "civ-south"}, {"voter-c", "civ-north"}}
                : std::vector<Politics::ElectionBallot>{{"voter-a", "civ-north"},
                    {"voter-b", "civ-north"}, {"voter-c", "civ-south"}};
            const auto election = Politics::CompleteElectionCycle(
                politics, electionRequest);
            if (election.status != Politics::ElectionCycleStatus::Completed ||
                election.state.history.size() != politics.history.size() + 1) {
                throw std::runtime_error("scenario election did not complete");
            }
            politics = election.state;
            replay.events.push_back("month=" + std::to_string(month) +
                " election:" + politics.leadership.officeHolderId);
        }

        population.Step();
        trade.Step();
        currencyA.Step();
        currencyB.Step();
        culture.Step();
        diplomacy.Step();
        forceA.Step();
        forceB.Step();

        const float populationA = population.Stock(
            Population::RegionPopulationStockName(0));
        const float populationB = population.Stock(
            Population::RegionPopulationStockName(1));
        const float stockA = trade.Stock(Economic::TradeStockName(0));
        const float stockB = trade.Stock(Economic::TradeStockName(1));
        const float moneyA = currencyA.Stock(Economic::CurrencySupplyStockName());
        const float moneyB = currencyB.Stock(Economic::CurrencySupplyStockName());
        const float troopsA = forceA.Stock(Military::MilitaryTroopStockName());
        const float troopsB = forceB.Stock(Military::MilitaryTroopStockName());
        const float traitA = culture.Stock(Culture::CultureTraitStockName(0, 0));
        const float traitB = culture.Stock(Culture::CultureTraitStockName(1, 0));
        const float relation = diplomacy.Stock(Diplomacy::RelationStockName(0, 1));
        if (populationA < 0.0f || populationA > populationConfig.carryingCapacityByRegion[0] ||
            populationB < 0.0f || populationB > populationConfig.carryingCapacityByRegion[1] ||
            stockA < 0.0f || stockA > tradeConfig.storageCapacityByRegion[0] ||
            stockB < 0.0f || stockB > tradeConfig.storageCapacityByRegion[1] ||
            moneyA < 0.0f || moneyA > currencyConfig.maximumSupply ||
            moneyB < 0.0f || moneyB > currencyConfig.maximumSupply ||
            troopsA < 0.0f || troopsB < 0.0f || traitA < 0.0f || traitA > 1.0f ||
            traitB < 0.0f || traitB > 1.0f || relation < -1.0f || relation > 1.0f ||
            !treaties.HasTreaty(Diplomacy::TreatyType::NonAggressionPact, 0, 1) ||
            treaties.CanDeclareWar(0, 1) || politics.leadership.officeHolderId.empty()) {
            throw std::runtime_error("civilization scenario invariant failed");
        }

        std::ostringstream turn;
        turn << std::setprecision(9) << "month=" << month
             << " population=" << populationA << ',' << populationB
             << " inventory=" << stockA << ',' << stockB
             << " currency=" << moneyA << ',' << moneyB
             << " troops=" << troopsA << ',' << troopsB
             << " culture=" << traitA << ',' << traitB
             << " relation=" << relation
             << " treaties=" << treaties.ActiveTreaties().size()
             << " leader=" << politics.leadership.officeHolderId
             << " elections=" << politics.history.size();
        replay.history.push_back(turn.str());
        treaties.AdvanceMonth();
    }
    if (politics.history.size() != 3 || !treaties.ActiveTreaties().empty()) {
        throw std::runtime_error("scenario final-state invariant failed");
    }
    return replay;
}

int main() {
    try {
        const auto first = RunCivilizationScenario(0x5eed1234U);
        const auto replayed = RunCivilizationScenario(0x5eed1234U);
        if (first.history.size() != 12 || first.history != replayed.history ||
            first.events != replayed.events) {
            return 1;
        }
        std::cout << "civilization_scenario seed=1592594996 months="
                  << first.history.size() << " deterministic=yes"
                  << " final_record={" << first.history.back() << "}\n";
        for (const auto& record : first.history) {
            std::cout << "history " << record << '\n';
        }
        for (const auto& event : first.events) std::cout << "event " << event << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
