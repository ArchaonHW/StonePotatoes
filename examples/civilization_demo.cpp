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
#include "civilization/military/MilitaryLogistics.h"
#include "civilization/politics/ElectionCycle.h"
#include "civilization/population/PopulationDynamics.h"
#include "rendering/Renderer.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace Civ = StonePotatoes::Civilization;

namespace {

constexpr std::uint32_t kSeed = 0x5eed142U;
constexpr int kTermMonths = 4;
constexpr int kGameMonths = 12;

enum class Order {
    Balanced,
    Harvest,
    ExportGrain,
    Recruit,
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
    std::vector<std::string> history;
    std::vector<std::string> events;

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
        armyConfig.supplyPerTroopPerMonth = 0.1f;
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

    void Advance(Order order, const std::string& nextLeader) {
        if (finished) return;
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
                events.push_back("Election: " + politics.leadership.officeHolderId +
                                 " won a new term.");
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

std::vector<std::string> Play(const std::vector<Order>& orders) {
    CivilizationGame game;
    const std::vector<std::string> leaders = {"North Assembly", "South Assembly"};
    for (std::size_t i = 0; i < orders.size() && !game.finished; ++i) {
        game.Advance(orders[i], leaders[i % leaders.size()]);
    }
    std::vector<std::string> result = game.history;
    result.insert(result.end(), game.events.begin(), game.events.end());
    result.push_back(game.finished && game.won ? "result=victory" :
                     game.finished ? "result=defeat" : "result=incomplete");
    return result;
}

int RunSmoke(bool expectVictory) {
    std::vector<Order> orders(kGameMonths, Order::Balanced);
    if (!expectVictory) std::fill(orders.begin(), orders.end(), Order::ExportGrain);
    const auto first = Play(orders);
    const auto replay = Play(orders);
    if (first != replay) {
        std::fprintf(stderr, "civilization demo replay was not deterministic\n");
        return 1;
    }
    const std::string expected = expectVictory ? "result=victory" : "result=defeat";
    if (first.empty() || first.back() != expected) {
        std::fprintf(stderr, "civilization demo smoke expected %s, got %s\n",
                     expected.c_str(), first.empty() ? "no result" : first.back().c_str());
        for (const auto& line : first) std::fprintf(stderr, "%s\n", line.c_str());
        return 2;
    }
    std::printf("civilization_demo_smoke seed=%u entries=%zu deterministic=yes %s\n",
                kSeed, first.size(), expected.c_str());
    return 0;
}

void DrawGame(StonePotatoes::Rendering::Renderer& renderer,
              CivilizationGame& game, Order& order, int& leaderIndex) {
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
    ImGui::Text("Northland  population %.0f  grain %.0f  treasury %.0f  troops %.0f",
        game.Population(0), game.Stock(0), game.Treasury(0), game.Troops(0));
    ImGui::Text("Southbank  population %.0f  grain %.0f  treasury %.0f  troops %.0f",
        game.Population(1), game.Stock(1), game.Treasury(1), game.Troops(1));
    ImGui::Text("Culture %.2f / %.2f  |  Relation %.2f  |  Pacts %zu",
        game.Trait(0), game.Trait(1),
        game.diplomacy.Stock(Civ::Diplomacy::RelationStockName(0, 1)),
        game.treaties.ActiveTreaties().size());
    ImGui::Text("Leader: %s  |  Election history: %zu",
        game.politics.leadership.officeHolderId.c_str(), game.politics.history.size());
    ImGui::Separator();
    static const char* orders[] = {
        "Balanced supply", "Fund a harvest", "Send grain south", "Recruit militia"};
    int selectedOrder = static_cast<int>(order);
    ImGui::Combo("Next month's order", &selectedOrder, orders, IM_ARRAYSIZE(orders));
    order = static_cast<Order>(selectedOrder);
    const char* leaders[] = {"North Assembly", "South Assembly"};
    ImGui::Combo("Your election choice", &leaderIndex, leaders, IM_ARRAYSIZE(leaders));
    if (!game.finished && ImGui::Button("Advance one month")) {
        game.Advance(order, leaders[leaderIndex]);
    }
    ImGui::SameLine();
    if (!game.finished && ImGui::Button("Sign 6-month peace pact")) {
        const bool signedPact = game.treaties.Sign(
            Civ::Diplomacy::TreatyType::NonAggressionPact, 0, 1, 6);
        game.events.push_back(signedPact ? "A new peace pact was signed."
                                         : "A peace pact is already active.");
    }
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
    int leaderIndex = 0;
    while (!renderer.ShouldClose()) {
        renderer.BeginFrame();
        renderer.SetView(0.0f, 0.0f, 1.0f);
        DrawGame(renderer, game, order, leaderIndex);
        renderer.EndFrame();
    }
    renderer.Shutdown();
    StonePotatoes::Platform::Shutdown();
    return 0;
}
