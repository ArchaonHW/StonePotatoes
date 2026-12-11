#include <ecs/World.h>
#include <civilization/economic/SystemDynamics.h>
#include <civilization/economic/MarketPrice.h>
#include <civilization/economic/FiscalBudget.h>
#include <civilization/politics/PoliticalLegitimacy.h>
#include <civilization/politics/PluralityElection.h>
#include <civilization/politics/LeadershipSuccession.h>
#include <civilization/politics/ElectionTerm.h>
#include <civilization/politics/ElectionCycle.h>
#include <civilization/politics/GovernmentForm.h>
#include <civilization/politics/VoterEligibility.h>
#include <civilization/politics/CandidateEligibility.h>
#include <civilization/technology/TechnologyResearch.h>
#include <civilization/intelligence/IntelLedger.h>
#include <civilization/economic/TradeNetwork.h>
#include <civilization/economic/MarketSettlement.h>
#include <civilization/economic/CurrencySupply.h>
#include <civilization/culture/CultureDiffusion.h>
#include <civilization/culture/CultureFormation.h>
#include <civilization/culture/CultureSemantics.h>
#include <civilization/military/MilitaryLogistics.h>
#include <civilization/military/BattleResolution.h>
#include <civilization/diplomacy/Diplomacy.h>
#include <civilization/diplomacy/Negotiation.h>
#include <civilization/diplomacy/TreatyLedger.h>
#include <civilization/population/PopulationDynamics.h>
#include <civilization/population/SocialMobility.h>
#include <civilization/population/PopulationCalibration.h>
#include <networking/core/LockstepSync.h>
#include <data/AssetCache.h>
#include <core/plugin/Plugin.h>
#include <game/Game.h>
#include <game/GameConfig.h>
#include <physics/Physics2D.h>
#include <api/cpp/StonePotatoes.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct Position {
    float x = 0.0f;
};

struct Velocity {
    float x = 0.0f;
};

class MovementSystem final : public StonePotatoes::ECS::System {
public:
    void Update(StonePotatoes::ECS::World* world, float deltaTime) override {
        world->ForEach<Position, Velocity>(
            [deltaTime](StonePotatoes::ECS::Entity, Position& position,
                        Velocity& velocity) {
                position.x += velocity.x * deltaTime;
            });
    }
};

class ConsumerScene final : public StonePotatoes::Game::Scene {
public:
    void Update(StonePotatoes::ECS::World&, float deltaTime) override {
        observedDelta = deltaTime;
        ++updateCount;
    }
    float observedDelta = 0.0f;
    int updateCount = 0;
};

struct ConsumerPlayer {
};

struct ConsumerCrystal {
    float x = 0.0f;
    bool collected = false;
};

struct ConsumerCrate {};
struct ConsumerPressureSwitch {};
struct ConsumerGate {};
struct ConsumerExit {};

struct ConsumerGameInput {
    float x = 0.0f;
};

struct ConsumerGameProgress {
    int collected = 0;
    bool won = false;
};

class CollectibleConsumerScene final : public StonePotatoes::Game::Scene {
public:
    using World = StonePotatoes::ECS::World;
    using Entity = StonePotatoes::ECS::Entity;

    void OnEnter(World& world) override {
        world.RegisterComponent<ConsumerPlayer>("ConsumerPlayer");
        world.RegisterComponent<ConsumerCrystal>("ConsumerCrystal");
        world.RegisterComponent<ConsumerCrate>("ConsumerCrate");
        world.RegisterComponent<ConsumerPressureSwitch>("ConsumerPressureSwitch");
        world.RegisterComponent<ConsumerGate>("ConsumerGate");
        world.RegisterComponent<ConsumerExit>("ConsumerExit");
        world.GetResourceManager().Insert<ConsumerGameInput>();
        world.GetResourceManager().Insert<ConsumerGameProgress>();
        player = world.CreateEntity();
        world.AddComponent(player, ConsumerPlayer{});
        world.AddComponent(player, StonePotatoes::Physics::Transform2D{{-8.0f, 0.0f}});
        world.AddComponent(player, StonePotatoes::Physics::RigidBody2D{});
        world.AddComponent(player, StonePotatoes::Physics::BoxCollider2D{{0.45f, 0.45f}});
        AddWall(world, {{-10.0f, 0.0f}}, {{0.5f, 9.0f}});
        AddWall(world, {{10.0f, 0.0f}}, {{0.5f, 9.0f}});
        crate = world.CreateEntity();
        world.AddComponent(crate, ConsumerCrate{});
        world.AddComponent(crate,
            StonePotatoes::Physics::Transform2D{{0.0f, 3.0f}});
        world.AddComponent(crate, StonePotatoes::Physics::RigidBody2D{});
        world.AddComponent(crate,
            StonePotatoes::Physics::BoxCollider2D{{0.55f, 0.55f}});
        pressureSwitch = world.CreateEntity();
        world.AddComponent(pressureSwitch, ConsumerPressureSwitch{});
        AddStaticCollider(world, pressureSwitch, {{3.0f, 3.0f}}, {{0.6f, 0.6f}});
        gate = world.CreateEntity();
        world.AddComponent(gate, ConsumerGate{});
        AddStaticCollider(world, gate, {{6.0f, 0.0f}}, {{0.25f, 8.0f}});
        exit = world.CreateEntity();
        world.AddComponent(exit, ConsumerExit{});
        world.AddComponent(exit, StonePotatoes::Physics::Transform2D{{8.0f, 3.0f}});
        constexpr float crystalPositions[] = {-5.0f, 0.0f, 5.0f};
        for (const float x : crystalPositions) {
            const Entity crystal = world.CreateEntity();
            world.AddComponent(crystal, ConsumerCrystal{x, false});
        }
        contactHandler = world.GetEventBus().Subscribe<
            StonePotatoes::Physics::PhysicsContactEvent>(
                [this, &world](const StonePotatoes::Physics::PhysicsContactEvent& event) {
                    const bool crateHitSwitch =
                        (event.first == crate && event.second == pressureSwitch) ||
                        (event.second == crate && event.first == pressureSwitch);
                    if (crateHitSwitch && !switchActivated) {
                        switchActivated = true;
                        if (auto* transform = world.GetComponent<
                                StonePotatoes::Physics::Transform2D>(gate))
                            transform->position.y = 11.0f;
                        if (auto* transform = world.GetComponent<
                                StonePotatoes::Physics::Transform2D>(pressureSwitch))
                            transform->position.y = 11.0f;
                    }
                });
        entered = true;
    }

    void Update(World& world, float /*deltaTime*/) override {
        const auto* input = world.GetResourceManager().Get<ConsumerGameInput>();
        auto* progress = world.GetResourceManager().Get<ConsumerGameProgress>();
        auto* playerState = world.GetComponent<ConsumerPlayer>(player);
        if (!input || !progress || !playerState) return;
        auto* transform = world.GetComponent<
            StonePotatoes::Physics::Transform2D>(player);
        auto* body = world.GetComponent<
            StonePotatoes::Physics::RigidBody2D>(player);
        if (!transform || !body) return;
        body->velocity.x = input->x * 5.0f;
        body->velocity.y = 0.0f;
        world.ForEach<ConsumerCrystal>([&](Entity, ConsumerCrystal& crystal) {
            if (!crystal.collected &&
                std::fabs(transform->position.x - crystal.x) <= 0.7f) {
                crystal.collected = true;
                ++progress->collected;
            }
        });
        if (progress->collected == 3 && switchActivated) {
            const auto* portal = world.GetComponent<
                StonePotatoes::Physics::Transform2D>(exit);
            if (portal) {
                const float dx = transform->position.x - portal->position.x;
                const float dy = transform->position.y - portal->position.y;
                progress->won = dx * dx + dy * dy <= 0.49f;
            }
        }
        if (progress->won) body->velocity = {};
    }

    void OnExit(World& world) override {
        world.GetEventBus().Unsubscribe(
            StonePotatoes::ECS::EventType<
                StonePotatoes::Physics::PhysicsContactEvent>(), contactHandler);
        exited = true;
    }

    Entity player;
    Entity crate;
    Entity pressureSwitch;
    Entity gate;
    Entity exit;
    StonePotatoes::ECS::EventBus::HandlerID contactHandler = 0;
    bool switchActivated = false;
    bool entered = false;
    bool exited = false;

private:
    static void AddWall(World& world,
                        StonePotatoes::Physics::Transform2D transform,
                        StonePotatoes::Physics::BoxCollider2D collider) {
        const Entity wall = world.CreateEntity();
        StonePotatoes::Physics::RigidBody2D body;
        body.inverseMass = 0.0f;
        world.AddComponent(wall, transform);
        world.AddComponent(wall, body);
        world.AddComponent(wall, collider);
    }

    static void AddStaticCollider(
        World& world, Entity entity,
        StonePotatoes::Physics::Transform2D transform,
        StonePotatoes::Physics::BoxCollider2D collider) {
        StonePotatoes::Physics::RigidBody2D body;
        body.inverseMass = 0.0f;
        world.AddComponent(entity, transform);
        world.AddComponent(entity, body);
        world.AddComponent(entity, collider);
    }
};

class TransitionScene final : public StonePotatoes::Game::Scene {
public:
    TransitionScene(int sceneId, std::vector<std::string>& events)
        : id(sceneId), lifecycleEvents(events) {}

    void OnEnter(StonePotatoes::ECS::World&) override {
        lifecycleEvents.push_back("enter" + std::to_string(id));
    }
    void Update(StonePotatoes::ECS::World&, float) override {
        lifecycleEvents.push_back("update" + std::to_string(id));
    }
    void OnExit(StonePotatoes::ECS::World&) override {
        lifecycleEvents.push_back("exit" + std::to_string(id));
    }

private:
    int id;
    std::vector<std::string>& lifecycleEvents;
};

class ConsumerPlugin final : public StonePotatoes::Plugin::Plugin {
public:
    ConsumerPlugin(std::string name, std::vector<std::string> dependencies,
                   std::vector<std::string>& events)
        : Plugin(std::move(name), "1.0.0", std::move(dependencies)),
          lifecycleEvents(events) {}

protected:
    bool OnLoad() override {
        lifecycleEvents.push_back(std::string("load:") + GetName());
        return true;
    }
    void OnUnload() override {
        lifecycleEvents.push_back(std::string("unload:") + GetName());
    }

private:
    std::vector<std::string>& lifecycleEvents;
};

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    const StonePotatoes::Game::GameConfig defaults;
    if (defaults.windowWidth != 1280 || defaults.windowHeight != 720) return 9;

    // Exercise only the installed public C++ facade: registration, scene
    // lifecycle and frame updates through StonePotatoes::Runtime.
    {
        StonePotatoes::API::Runtime runtime;
        runtime.GetWorld().RegisterComponent<Position>("RuntimePosition");
        auto scene = std::make_unique<ConsumerScene>();
        auto* sceneView = scene.get();
        if (!runtime.SetScene(std::move(scene)) || !runtime.Start() ||
            !runtime.IsRunning()) {
            return 41;
        }
        runtime.Update(0.25f);
        if (sceneView->updateCount != 1 ||
            std::fabs(sceneView->observedDelta - 0.25f) > 0.0001f) {
            return 42;
        }
        runtime.Stop();
        if (runtime.IsRunning()) return 43;
    }

    // Installed-package gameplay acceptance: scripted input drives an actual
    // scene through the public fixed-step Runtime until all pickups are found.
    {
        StonePotatoes::API::Runtime runtime;
        runtime.GetWorld().GetSystemScheduler().RegisterSystem(
            std::make_unique<StonePotatoes::Physics::Physics2DSystem>(
                StonePotatoes::Math::Vec2{}));
        auto scene = std::make_unique<CollectibleConsumerScene>();
        auto* sceneView = scene.get();
        if (!runtime.SetFixedStep(0.1f, 4) ||
            !runtime.SetScene(std::move(scene)) || !runtime.Start() ||
            !sceneView->entered) {
            return 51;
        }
        auto* input = runtime.GetWorld().GetResourceManager()
            .Get<ConsumerGameInput>();
        auto* progress = runtime.GetWorld().GetResourceManager()
            .Get<ConsumerGameProgress>();
        if (!input || !progress) return 52;
        auto* playerBody = runtime.GetWorld().GetComponent<
            StonePotatoes::Physics::RigidBody2D>(sceneView->player);
        auto* playerTransform = runtime.GetWorld().GetComponent<
            StonePotatoes::Physics::Transform2D>(sceneView->player);
        if (!playerBody || !playerTransform) return 56;
        playerTransform->position = {8.0f, 3.0f};
        runtime.Update(0.1f);
        if (progress->won) return 59;
        playerBody->velocity = {};
        playerTransform->position = {-8.0f, 0.0f};
        input->x = 1.0f;
        for (int pickup = 0; pickup < 3; ++pickup) {
            for (int frame = 0; frame < 10; ++frame) runtime.Update(0.1f);
        }
        const auto* player = runtime.GetWorld().GetComponent<
            StonePotatoes::Physics::Transform2D>(sceneView->player);
        if (!player || progress->collected != 3 || progress->won ||
            player->position.x < 5.2f || player->position.x > 5.5f) {
            return 53;
        }
        const auto* crateBefore = runtime.GetWorld().GetComponent<
            StonePotatoes::Physics::Transform2D>(sceneView->crate);
        if (!crateBefore) return 56;
        playerBody->velocity = {};
        playerTransform->position = {8.0f, 3.0f};
        input->x = 0.0f;
        runtime.Update(0.1f);
        if (progress->won) return 59;
        playerBody->velocity = {};
        playerTransform->position = {-2.0f, 3.0f};
        input->x = 1.0f;
        for (int frame = 0; frame < 40; ++frame) runtime.Update(0.1f);
        const auto* crateAfter = runtime.GetWorld().GetComponent<
            StonePotatoes::Physics::Transform2D>(sceneView->crate);
        const auto* gateAfter = runtime.GetWorld().GetComponent<
            StonePotatoes::Physics::Transform2D>(sceneView->gate);
        if (!crateAfter || crateAfter->position.x <= 0.5f ||
            !sceneView->switchActivated || !gateAfter ||
            gateAfter->position.y <= 10.0f) return 57;
        playerBody->velocity = {};
        playerTransform->position = {8.0f, 3.0f};
        input->x = 0.0f;
        runtime.Update(0.1f);
        if (!progress->won) return 58;
        playerBody->velocity = {};
        progress->won = false;
        playerTransform->position = {-8.0f, 0.0f};
        input->x = 1.0f;
        for (int frame = 0; frame < 100; ++frame) runtime.Update(0.1f);
        if (player->position.x > 9.56f || player->position.x < 9.0f)
            return 55;
        runtime.Stop();
        if (!sceneView->exited) return 54;
    }

    // Exercise the installed Core target's public PluginManager API.
    {
        std::vector<std::string> events;
        StonePotatoes::Plugin::PluginManager plugins;
        if (!plugins.RegisterPlugin(std::unique_ptr<StonePotatoes::Plugin::Plugin>(
                new ConsumerPlugin("renderer", {"foundation"}, events))) ||
            !plugins.RegisterPlugin(std::unique_ptr<StonePotatoes::Plugin::Plugin>(
                new ConsumerPlugin("foundation", {}, events)))) {
            return 36;
        }
        if (!plugins.RegisterPlugin(std::unique_ptr<StonePotatoes::Plugin::Plugin>(
                new ConsumerPlugin("audio", {}, events)))) {
            return 37;
        }
        const std::vector<std::string> expectedOrder{
            "foundation", "renderer", "audio"};
        if (plugins.ResolveLoadOrder() != expectedOrder ||
            !plugins.LoadAllPlugins()) {
            return 38;
        }
        const std::vector<std::string> expectedLoads{
            "load:foundation", "load:renderer", "load:audio"};
        if (events != expectedLoads || !plugins.GetPlugin("renderer") ||
            !plugins.GetPlugin("renderer")->IsLoaded()) {
            return 39;
        }
        plugins.UnloadAllPlugins();
        const std::vector<std::string> expectedLifecycle{
            "load:foundation", "load:renderer", "load:audio",
            "unload:audio", "unload:renderer", "unload:foundation"};
        if (events != expectedLifecycle ||
            plugins.GetPlugin("foundation")->IsLoaded()) {
            return 40;
        }
    }

    StonePotatoes::ECS::Entity savedEntity;
    {
        StonePotatoes::ECS::World world;
        world.RegisterComponent<Position>("Position");
        world.RegisterComponent<Velocity>("Velocity");
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<MovementSystem>());
        world.Initialize();

        savedEntity = world.CreateEntity();
        world.AddComponent(savedEntity, Position{1.0f});
        world.AddComponent(savedEntity, Velocity{2.0f});
        StonePotatoes::Game::Game game;
        auto scene = std::make_unique<ConsumerScene>();
        auto* sceneView = scene.get();
        if (!game.SetScene(std::move(scene)) || !game.Start(world)) return 7;
        game.Update(0.5f);
        if (std::fabs(sceneView->observedDelta - 0.5f) > 0.0001f) return 8;
        game.Stop();

        const auto* position = world.GetComponent<Position>(savedEntity);
        if (!position || std::fabs(position->x - 2.0f) > 0.0001f) return 2;
        if (!world.SaveToFile(argv[1])) return 3;
    }

    // Validate fixed-step Game APIs and their ECS behavior from the installed
    // package, independently of the repository's in-tree unit target.
    {
        StonePotatoes::ECS::World world;
        world.RegisterComponent<Position>("Position");
        world.RegisterComponent<Velocity>("Velocity");
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<MovementSystem>());
        world.Initialize();
        const auto entity = world.CreateEntity();
        world.AddComponent(entity, Position{});
        world.AddComponent(entity, Velocity{2.0f});

        StonePotatoes::Game::Game game;
        auto scene = std::make_unique<ConsumerScene>();
        auto* sceneView = scene.get();
        if (!game.SetScene(std::move(scene)) ||
            !game.SetFixedStep(0.1f, 2) || !game.Start(world)) {
            return 11;
        }
        game.Update(0.05f);
        if (sceneView->updateCount != 0) return 12;
        game.Update(0.05f);
        if (sceneView->updateCount != 1 ||
            std::fabs(sceneView->observedDelta - 0.1f) > 0.0001f) {
            return 13;
        }
        const auto* fixedPosition = world.GetComponent<Position>(entity);
        if (!fixedPosition || std::fabs(fixedPosition->x - 0.2f) > 0.0001f) {
            return 14;
        }
        game.Stop();
        if (!game.DisableFixedStep()) return 15;
        world.Shutdown();
    }

    // Verify that the installed Physics target supplies its public headers,
    // transitive Math/ECS dependencies, and fixed-tick runtime integration.
    {
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<StonePotatoes::Physics::Physics2DSystem>(
                StonePotatoes::Math::Vec2{0.0f, -8.0f}));
        world.Initialize();

        const auto entity = world.CreateEntity();
        world.AddComponent(entity,
                           StonePotatoes::Physics::Transform2D{{0.0f, 2.0f}});
        StonePotatoes::Physics::RigidBody2D body;
        body.inverseMass = 0.5f;
        if (!body.ApplyForce({4.0f, 0.0f})) return 44;
        world.AddComponent(entity, body);

        StonePotatoes::Game::Game game;
        if (!game.SetScene(std::make_unique<ConsumerScene>()) ||
            !game.SetFixedStep(0.125f) || !game.Start(world)) {
            return 45;
        }
        game.Update(0.0625f);
        const auto* beforeTick =
            world.GetComponent<StonePotatoes::Physics::Transform2D>(entity);
        if (!beforeTick || beforeTick->position.x != 0.0f ||
            beforeTick->position.y != 2.0f) {
            return 46;
        }

        game.Update(0.0625f);
        const auto* afterTick =
            world.GetComponent<StonePotatoes::Physics::Transform2D>(entity);
        const auto* afterTickBody =
            world.GetComponent<StonePotatoes::Physics::RigidBody2D>(entity);
        if (!afterTick || !afterTickBody ||
            std::fabs(afterTick->position.x - 0.03125f) > 0.0001f ||
            std::fabs(afterTick->position.y - 1.875f) > 0.0001f ||
            std::fabs(afterTickBody->velocity.x - 0.25f) > 0.0001f ||
            std::fabs(afterTickBody->velocity.y + 1.0f) > 0.0001f ||
            afterTickBody->accumulatedForce.x != 0.0f ||
            afterTickBody->accumulatedForce.y != 0.0f) {
            return 47;
        }

        game.Stop();
        world.Shutdown();
    }

    // Installed contact events are queued until end-of-tick dispatch, carry
    // ordered participants and geometry, and are deduplicated per pair/tick.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto first = world.CreateEntity();
        world.AddComponent(first, Transform2D{{0.0f, 0.0f}});
        world.AddComponent(first, RigidBody2D{});
        world.AddComponent(first, BoxCollider2D{{0.5f, 0.5f}});
        const auto second = world.CreateEntity();
        world.AddComponent(second, Transform2D{{0.5f, 0.0f}});
        world.AddComponent(second, RigidBody2D{});
        world.AddComponent(second, BoxCollider2D{{0.5f, 0.5f}});

        std::vector<PhysicsContactEvent> events;
        bool callbackSawResolvedPositions = false;
        world.GetEventBus().Subscribe<PhysicsContactEvent>(
            [&](const PhysicsContactEvent& event) {
                events.push_back(event);
                const auto* firstTransform = world.GetComponent<Transform2D>(first);
                const auto* secondTransform = world.GetComponent<Transform2D>(second);
                callbackSawResolvedPositions = firstTransform && secondTransform &&
                    secondTransform->position.x - firstTransform->position.x >= 0.999f;
            });

        world.Update(0.01f);
        if (events.size() != 1 || events[0].first != first ||
            events[0].second != second || events[0].swept ||
            events[0].normal.x < 0.99f ||
            !std::isfinite(events[0].point.x) ||
            !std::isfinite(events[0].point.y) || !callbackSawResolvedPositions) {
            return 65;
        }
        world.Shutdown();
    }

    // Swept impacts preserve their event kind through the same installed API.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();
        const auto wall = world.CreateEntity();
        world.AddComponent(wall, Transform2D{{5.0f, 0.0f}});
        RigidBody2D wallBody;
        wallBody.inverseMass = 0.0f;
        world.AddComponent(wall, wallBody);
        world.AddComponent(wall, BoxCollider2D{{0.5f, 2.0f}});
        const auto moving = world.CreateEntity();
        world.AddComponent(moving, Transform2D{{0.0f, 0.0f}});
        RigidBody2D movingBody;
        movingBody.velocity = {100.0f, 0.0f};
        world.AddComponent(moving, movingBody);
        world.AddComponent(moving, BoxCollider2D{{0.5f, 0.5f}});
        std::vector<PhysicsContactEvent> events;
        world.GetEventBus().Subscribe<PhysicsContactEvent>(
            [&](const PhysicsContactEvent& event) { events.push_back(event); });
        world.Update(0.1f);
        if (events.size() != 1 || events[0].first != wall ||
            events[0].second != moving || !events[0].swept ||
            events[0].normal.x > -0.99f) {
            return 66;
        }
        world.Shutdown();
    }

    // Verify installed Physics collision behavior through its public headers:
    // swept AABB prevents a fast body from tunneling through a wall, and
    // Coulomb friction removes a low-speed tangential component at rest.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto wall = world.CreateEntity();
        world.AddComponent(wall, Transform2D{{10.0f, 0.0f}});
        RigidBody2D wallBody;
        wallBody.inverseMass = 0.0f;
        world.AddComponent(wall, wallBody);
        world.AddComponent(wall, BoxCollider2D{{0.5f, 2.0f}});

        const auto fastBody = world.CreateEntity();
        world.AddComponent(fastBody, Transform2D{{0.0f, 0.0f}});
        RigidBody2D fastRigidBody;
        fastRigidBody.velocity = {120.0f, 0.0f};
        world.AddComponent(fastBody, fastRigidBody);
        world.AddComponent(fastBody, BoxCollider2D{{0.5f, 0.5f}});

        const auto floor = world.CreateEntity();
        world.AddComponent(floor, Transform2D{{30.0f, 0.0f}});
        RigidBody2D floorBody;
        floorBody.inverseMass = 0.0f;
        world.AddComponent(floor, floorBody);
        world.AddComponent(
            floor, BoxCollider2D{{2.0f, 0.5f}, 1.0f, 0.5f});

        const auto slider = world.CreateEntity();
        world.AddComponent(slider, Transform2D{{30.0f, 0.9f}});
        RigidBody2D sliderBody;
        sliderBody.velocity = {0.5f, -2.0f};
        world.AddComponent(slider, sliderBody);
        world.AddComponent(
            slider, BoxCollider2D{{0.5f, 0.5f}, 1.0f, 0.5f});

        world.Update(0.1f);

        const auto* stoppedTransform = world.GetComponent<Transform2D>(fastBody);
        const auto* stoppedBody = world.GetComponent<RigidBody2D>(fastBody);
        if (!stoppedTransform || !stoppedBody ||
            std::fabs(stoppedTransform->position.x - 9.0f) > 0.001f ||
            std::fabs(stoppedBody->velocity.x) > 0.0001f) {
            return 54;
        }

        const auto* restingTransform = world.GetComponent<Transform2D>(slider);
        const auto* restingBody = world.GetComponent<RigidBody2D>(slider);
        if (!restingTransform || !restingBody ||
            std::fabs(restingTransform->position.y - 1.0f) > 0.001f ||
            std::fabs(restingBody->velocity.x) > 0.0001f ||
            std::fabs(restingBody->velocity.y) > 0.0001f) {
            return 55;
        }

        world.Shutdown();
    }

    // Verify that the installed Physics target resolves a fast dynamic pair
    // before the boxes cross, using only the public API.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto left = world.CreateEntity();
        world.AddComponent(left, Transform2D{{-5.0f, 0.0f}});
        RigidBody2D leftBody;
        leftBody.velocity = {100.0f, 0.0f};
        world.AddComponent(left, leftBody);
        world.AddComponent(left, BoxCollider2D{{0.5f, 0.5f}});

        const auto right = world.CreateEntity();
        world.AddComponent(right, Transform2D{{5.0f, 0.0f}});
        RigidBody2D rightBody;
        rightBody.velocity = {-100.0f, 0.0f};
        world.AddComponent(right, rightBody);
        world.AddComponent(right, BoxCollider2D{{0.5f, 0.5f}});

        world.Update(0.1f);
        const auto* leftTransform = world.GetComponent<Transform2D>(left);
        const auto* rightTransform = world.GetComponent<Transform2D>(right);
        const auto* stoppedLeft = world.GetComponent<RigidBody2D>(left);
        const auto* stoppedRight = world.GetComponent<RigidBody2D>(right);
        if (!leftTransform || !rightTransform || !stoppedLeft ||
            !stoppedRight ||
            std::fabs(leftTransform->position.x + 0.5f) > 0.001f ||
            std::fabs(rightTransform->position.x - 0.5f) > 0.001f ||
            std::fabs(stoppedLeft->velocity.x) > 0.0001f ||
            std::fabs(stoppedRight->velocity.x) > 0.0001f) {
            return 57;
        }
        world.Shutdown();
    }

    // Verify deterministic recovery when two installed-package bodies start
    // at the exact same position, where the contact has no geometric normal.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        auto physics = std::make_unique<Physics2DSystem>(
            StonePotatoes::Math::Vec2{});
        Physics2DSystem* physicsView = physics.get();
        world.GetSystemScheduler().RegisterSystem(std::move(physics));
        world.Initialize();

        const auto first = world.CreateEntity();
        world.AddComponent(first, Transform2D{{0.0f, 0.0f}});
        world.AddComponent(first, RigidBody2D{});
        world.AddComponent(first, BoxCollider2D{{0.5f, 0.5f}});

        const auto second = world.CreateEntity();
        world.AddComponent(second, Transform2D{{0.0f, 0.0f}});
        world.AddComponent(second, RigidBody2D{});
        world.AddComponent(second, BoxCollider2D{{0.5f, 0.5f}});

        world.Update(1.0f / 60.0f);
        const auto* firstTransform = world.GetComponent<Transform2D>(first);
        const auto* secondTransform = world.GetComponent<Transform2D>(second);
        if (!firstTransform || !secondTransform ||
            !(firstTransform->position.x < secondTransform->position.x) ||
            secondTransform->position.x - firstTransform->position.x <
                0.999f ||
            firstTransform->position.y != 0.0f ||
            secondTransform->position.y != 0.0f ||
            !physicsView->DidLastContactSolveConverge() ||
            physicsView->GetLastContactIterationCount() > 16) {
            return 58;
        }
        world.Shutdown();
    }

    // Verify the installed Physics target supports rotated box contacts.
    {
        using namespace StonePotatoes::Physics;
        constexpr float diagonal = 0.70710678118f;
        constexpr float rotation = 0.78539816339f;
        StonePotatoes::ECS::World world;
        auto physics = std::make_unique<Physics2DSystem>(
            StonePotatoes::Math::Vec2{});
        Physics2DSystem* physicsView = physics.get();
        world.GetSystemScheduler().RegisterSystem(std::move(physics));
        world.Initialize();

        const auto first = world.CreateEntity();
        world.AddComponent(first, Transform2D{{0.0f, 0.0f}});
        world.AddComponent(first, Rotation2D{rotation});
        world.AddComponent(first, RigidBody2D{});
        world.AddComponent(first, BoxCollider2D{{2.0f, 0.1f}});

        const auto second = world.CreateEntity();
        world.AddComponent(second,
                           Transform2D{{-0.15f * diagonal,
                                        0.15f * diagonal}});
        world.AddComponent(second, Rotation2D{rotation});
        world.AddComponent(second, RigidBody2D{});
        world.AddComponent(second, BoxCollider2D{{2.0f, 0.1f}});

        world.Update(1.0f / 60.0f);
        const auto* firstTransform = world.GetComponent<Transform2D>(first);
        const auto* secondTransform = world.GetComponent<Transform2D>(second);
        if (!firstTransform || !secondTransform ||
            (secondTransform->position - firstTransform->position)
                    .Dot({-diagonal, diagonal}) < 0.199f ||
            !physicsView->DidLastContactSolveConverge()) {
            return 59;
        }
        world.Shutdown();
    }

    // Verify swept SAT stops a fast rotated box at its first OBB contact.
    {
        using namespace StonePotatoes::Physics;
        constexpr float diagonal = 0.70710678118f;
        constexpr float rotation = 0.78539816339f;
        const StonePotatoes::Math::Vec2 normal{-diagonal, diagonal};
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto wall = world.CreateEntity();
        world.AddComponent(wall, Transform2D{{0.0f, 0.0f}});
        world.AddComponent(wall, Rotation2D{rotation});
        RigidBody2D wallBody;
        wallBody.inverseMass = 0.0f;
        world.AddComponent(wall, wallBody);
        world.AddComponent(wall, BoxCollider2D{{2.0f, 0.1f}});

        const auto moving = world.CreateEntity();
        world.AddComponent(moving, Transform2D{normal * 5.0f});
        world.AddComponent(moving, Rotation2D{rotation});
        RigidBody2D movingBody;
        movingBody.velocity = normal * -100.0f;
        world.AddComponent(moving, movingBody);
        world.AddComponent(moving, BoxCollider2D{{2.0f, 0.1f}});

        world.Update(0.1f);
        const auto* transform = world.GetComponent<Transform2D>(moving);
        const auto* body = world.GetComponent<RigidBody2D>(moving);
        if (!transform || !body ||
            std::fabs(transform->position.Dot(normal) - 0.2f) > 0.001f ||
            std::fabs(body->velocity.Dot(normal)) > 0.0001f) {
            return 60;
        }
        world.Shutdown();
    }

    // The installed Physics target exposes torque-driven orientation updates.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto entity = world.CreateEntity();
        world.AddComponent(entity, Transform2D{});
        world.AddComponent(entity, Rotation2D{0.25f});
        RigidBody2D body;
        body.angularVelocity = 0.5f;
        body.inverseInertia = 0.25f;
        if (!body.ApplyTorque(4.0f)) return 61;
        world.AddComponent(entity, body);
        world.Update(0.5f);

        const auto* rotation = world.GetComponent<Rotation2D>(entity);
        const auto* result = world.GetComponent<RigidBody2D>(entity);
        if (!rotation || !result ||
            std::fabs(rotation->radians - 0.75f) > 0.00001f ||
            std::fabs(result->angularVelocity - 1.0f) > 0.00001f ||
            result->accumulatedTorque != 0.0f) {
            return 62;
        }
        world.Shutdown();
    }

    // An off-center swept impact through the installed API generates spin.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto wall = world.CreateEntity();
        world.AddComponent(wall, Transform2D{});
        RigidBody2D wallBody;
        wallBody.inverseMass = 0.0f;
        world.AddComponent(wall, wallBody);
        world.AddComponent(wall, BoxCollider2D{{0.5f, 0.5f}});

        const auto moving = world.CreateEntity();
        world.AddComponent(moving, Transform2D{{-1.2f, 0.4f}});
        world.AddComponent(moving, Rotation2D{});
        RigidBody2D body;
        body.velocity = {2.0f, 0.0f};
        body.inverseInertia = 1.0f;
        world.AddComponent(moving, body);
        world.AddComponent(moving, BoxCollider2D{{0.5f, 0.5f}});

        world.Update(0.2f);
        const auto* result = world.GetComponent<RigidBody2D>(moving);
        if (!result || std::fabs(result->angularVelocity) <= 0.05f)
            return 63;
        world.Shutdown();
    }

    // Swept rotational SAT catches a fast rotating bar crossing an obstacle.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto rotating = world.CreateEntity();
        world.AddComponent(rotating, Transform2D{});
        world.AddComponent(rotating, Rotation2D{-1.57079632679f});
        RigidBody2D rotatingBody;
        rotatingBody.inverseMass = 0.0f;
        rotatingBody.inverseInertia = 1.0f;
        rotatingBody.angularVelocity = 16.0f * 3.14159265359f;
        world.AddComponent(rotating, rotatingBody);
        world.AddComponent(rotating, BoxCollider2D{{2.0f, 0.1f}});

        const auto obstacle = world.CreateEntity();
        world.AddComponent(obstacle, Transform2D{{1.5f, 0.0f}});
        RigidBody2D obstacleBody;
        obstacleBody.inverseMass = 0.0f;
        world.AddComponent(obstacle, obstacleBody);
        world.AddComponent(obstacle, BoxCollider2D{{0.1f, 0.1f}});

        world.Update(1.0f);
        const auto* rotation = world.GetComponent<Rotation2D>(rotating);
        const auto* result = world.GetComponent<RigidBody2D>(rotating);
        if (!rotation || !result || !std::isfinite(rotation->radians) ||
            !std::isfinite(result->angularVelocity) ||
            std::fabs(result->angularVelocity) >=
                std::fabs(rotatingBody.angularVelocity) ||
            std::fabs(rotation->radians -
                      (-1.57079632679f + rotatingBody.angularVelocity)) <=
                1.0f) {
            return 64;
        }
        world.Shutdown();
    }

    // The installed Physics target exposes optional restitution independently
    // of BoxCollider2D's persisted layout.
    {
        using namespace StonePotatoes::Physics;
        StonePotatoes::ECS::World world;
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
        world.Initialize();

        const auto wall = world.CreateEntity();
        world.AddComponent(wall, Transform2D{{0.0f, 0.0f}});
        RigidBody2D wallBody;
        wallBody.inverseMass = 0.0f;
        world.AddComponent(wall, wallBody);
        world.AddComponent(wall, BoxCollider2D{{0.5f, 2.0f}});

        const auto bouncingBody = world.CreateEntity();
        world.AddComponent(bouncingBody, Transform2D{{-1.05f, 0.0f}});
        RigidBody2D body;
        body.velocity = {1.0f, 0.0f};
        world.AddComponent(bouncingBody, body);
        world.AddComponent(bouncingBody, BoxCollider2D{{0.5f, 0.5f}});
        world.AddComponent(bouncingBody, Restitution2D{0.5f});

        world.Update(0.1f);
        const auto* result = world.GetComponent<RigidBody2D>(bouncingBody);
        if (!result || std::fabs(result->velocity.x + 0.5f) > 0.0001f) {
            return 56;
        }
        world.Shutdown();
    }

    // Exercise the installed civilization stock-flow model using only its
    // public target. Transfers observe the same pre-step state, while an event
    // and KPI probe record the completed monthly step.
    {
        using StonePotatoes::Civilization::Economic::SDModel;
        using StonePotatoes::Civilization::Economic::SDState;

        SDModel economy;
        economy.AddStock("grain", 100.0f, 0.0f);
        economy.AddStock("food", 0.0f, 0.0f);
        economy.AddStock("treasury", 10.0f, 0.0f);
        economy.SetParam("grain_reserve", 20.0f);
        economy.SetDt(0.5f);
        economy.AddAux("available_grain", [](const SDState& state) {
            return state.S("grain") - state.P("grain_reserve");
        });
        economy.AddFlow("grain", [](const SDState& state) {
            return state.A("available_grain") >= 2.0f ? -2.0f : 0.0f;
        });
        economy.AddFlow("food", [](const SDState& state) {
            return state.A("available_grain") >= 2.0f ? 2.0f : 0.0f;
        });
        economy.AddEvent(0, "treasury", -3.0f);
        economy.AddProbe("stored_food", [](const SDState& state) {
            return state.S("grain") + state.S("food");
        });
        economy.Step();

        if (economy.Month() != 1 ||
            std::fabs(economy.Stock("grain") - 99.0f) > 0.0001f ||
            std::fabs(economy.Stock("food") - 1.0f) > 0.0001f ||
            std::fabs(economy.Stock("treasury") - 7.0f) > 0.0001f ||
            economy.History("grain").size() != 2 ||
            economy.ProbeHistory("stored_food").size() != 1 ||
            std::fabs(economy.ProbeHistory("stored_food").front() - 100.0f) >
                0.0001f) {
            return 48;
        }
    }

    // Exercise the installed first-pass demographic model.
    {
        const StonePotatoes::Civilization::Population::PopulationConfig config{
            100.0f, 1000.0f, 0.2f, 5.0f};
        auto population =
            StonePotatoes::Civilization::Population::BuildPopulationModel(
                config);
        population.Step();
        if (std::fabs(population.Stock("population") - 123.0f) > 0.001f ||
            population.History("population").size() != 2) {
            return 70;
        }
        population.SetParam("net_migration_per_month", -10.0f);
        population.Step();
        if (std::fabs(population.Stock("population") - 134.5742f) > 0.01f) {
            return 71;
        }
    }

    // Verify installed trade transfers conserve commodity and respect storage.
    {
        using namespace StonePotatoes::Civilization::Economic;
        TradeNetworkConfig config;
        config.initialStockByRegion = {100.0f, 20.0f};
        config.storageCapacityByRegion = {500.0f, 500.0f};
        config.monthlyProductionByRegion = {10.0f, 0.0f};
        config.monthlyConsumptionByRegion = {5.0f, 0.0f};
        config.monthlyTradeFromRegionToRegion = {
            {0.0f, 30.0f}, {0.0f, 0.0f}};
        auto trade = BuildTradeNetworkModel(config);
        trade.Step();
        const float sourceStock = trade.Stock(TradeStockName(0));
        const float destinationStock = trade.Stock(TradeStockName(1));
        if (std::fabs(sourceStock - 75.0f) > 0.001f ||
            std::fabs(destinationStock - 50.0f) > 0.001f ||
            std::fabs(sourceStock + destinationStock - 125.0f) > 0.001f) {
            return 80;
        }

        trade.SetParam(TradeRouteParameterName(0, 1), 0.0f);
        trade.SetParam(TradeRouteParameterName(1, 0), 10.0f);
        trade.SetParam(TradeProductionParameterName(1), 5.0f);
        trade.Step();
        if (std::fabs(trade.Stock(TradeStockName(0)) - 90.0f) > 0.001f ||
            std::fabs(trade.Stock(TradeStockName(1)) - 45.0f) > 0.001f) {
            return 82;
        }

        config.initialStockByRegion = {100.0f, 45.0f};
        config.storageCapacityByRegion = {1000.0f, 50.0f};
        config.monthlyProductionByRegion = {0.0f, 0.0f};
        config.monthlyConsumptionByRegion = {0.0f, 0.0f};
        config.monthlyTradeFromRegionToRegion = {
            {0.0f, 25.0f}, {0.0f, 0.0f}};
        trade = BuildTradeNetworkModel(config);
        trade.Step();
        if (std::fabs(trade.Stock(TradeStockName(0)) - 95.0f) >
                0.001f ||
            trade.Stock(TradeStockName(1)) != 50.0f) {
            return 81;
        }

        config.initialStockByRegion = {100.0f, 0.0f};
        config.storageCapacityByRegion = {500.0f, 500.0f};
        config.monthlyTradeFromRegionToRegion = {
            {0.0f, 20.0f}, {0.0f, 0.0f}};
        config.initialFundsByRegion = {3.0f, 0.0f};
        config.monthlyFundsIncomeByRegion = {0.0f, 0.0f};
        config.monthlyTransportCostPerUnitFromRegionToRegion = {
            {0.0f, 0.5f}, {0.0f, 0.0f}};
        trade = BuildTradeNetworkModel(config);
        trade.Step();
        if (std::fabs(trade.Stock(TradeStockName(0)) - 94.0f) > 0.001f ||
            std::fabs(trade.Stock(TradeStockName(1)) - 6.0f) > 0.001f ||
            trade.Stock(TradeFundsStockName(0)) != 0.0f) {
            return 85;
        }

        trade.SetParam(TradeFundsIncomeParameterName(0), 1.0f);
        trade.Step();
        if (std::fabs(trade.Stock(TradeStockName(0)) - 92.0f) > 0.001f ||
            std::fabs(trade.Stock(TradeStockName(1)) - 8.0f) > 0.001f ||
            trade.Stock(TradeFundsStockName(0)) != 0.0f) {
            return 86;
        }

        config.initialStockByRegion = {0.0f, 10.0f};
        config.monthlyTradeFromRegionToRegion = {
            {0.0f, 0.0f}, {10.0f, 0.0f}};
        config.initialFundsByRegion = {20.0f, 0.0f};
        config.monthlyFundsIncomeByRegion = {0.0f, 0.0f};
        config.monthlyTransportCostPerUnitFromRegionToRegion.clear();
        config.monthlyTransactionPricePerUnitFromRegionToRegion = {
            {0.0f, 0.0f}, {3.0f, 0.0f}};
        trade = BuildTradeNetworkModel(config);
        trade.Step();
        if (std::fabs(trade.Stock(TradeStockName(0)) - (20.0f / 3.0f)) >
                0.001f ||
            std::fabs(trade.Stock(TradeStockName(1)) - (10.0f / 3.0f)) >
                0.001f ||
            trade.Stock(TradeFundsStockName(0)) != 0.0f ||
            std::fabs(trade.Stock(TradeFundsStockName(1)) - 20.0f) >
                0.001f) {
            return 87;
        }
    }

    // Verify installed settlement atomically exchanges several commodities.
    {
        using namespace StonePotatoes::Civilization::Economic;
        std::vector<MarketAccount> accounts(3);
        accounts[0].inventory = {{"grain", 10.0f}, {"wood", 4.0f}};
        accounts[1].funds = 12.0f;
        accounts[2].inventory = {{"wood", 10.0f}};
        const auto settled = SettleCommodityTrades(accounts, {
            {0, 1, "grain", 10.0f, 1.0f},
            {0, 1, "wood", 4.0f, 2.0f},
            {2, 1, "wood", 4.0f, 1.0f},
        });
        if (settled.trades.size() != 3 ||
            std::fabs(settled.accounts[1].funds) > 0.001f ||
            std::fabs(settled.accounts[0].funds +
                      settled.accounts[1].funds +
                      settled.accounts[2].funds - 12.0f) > 0.001f ||
            std::fabs(settled.accounts[0].inventory.at("grain") +
                      settled.accounts[1].inventory.at("grain") - 10.0f) >
                0.001f ||
            std::fabs(settled.accounts[0].inventory.at("wood") +
                      settled.accounts[1].inventory.at("wood") +
                      settled.accounts[2].inventory.at("wood") - 14.0f) >
                0.001f) {
            return 101;
        }
    }

    // Verify installed currency issuance is capped and burn respects supply.
    {
        using namespace StonePotatoes::Civilization::Economic;
        CurrencySupplyConfig config;
        config.initialSupply = 80.0f;
        config.monthlyIssuance = 30.0f;
        config.monthlyBurn = 10.0f;
        config.maximumSupply = 100.0f;
        auto currency = BuildCurrencySupplyModel(config);
        currency.Step();
        if (currency.Stock(CurrencySupplyStockName()) != 90.0f) return 102;
        currency.SetParam(CurrencyIssuanceParameterName(), 0.0f);
        currency.SetParam(CurrencyBurnParameterName(), 1000.0f);
        currency.Step();
        if (currency.Stock(CurrencySupplyStockName()) != 0.0f) return 102;
    }

    // Verify installed culture traits diffuse independently across regions.
    {
        using namespace StonePotatoes::Civilization::Culture;
        CultureDiffusionConfig config;
        config.initialTraitsByRegion = {{0.0f, 1.0f}, {1.0f, 0.0f}};
        config.monthlyAssimilationRateFromRegionToRegion = {
            {0.0f, 0.25f}, {0.25f, 0.0f}};
        auto culture = BuildCultureDiffusionModel(config);
        culture.Step();
        if (std::fabs(culture.Stock(CultureTraitStockName(0, 0)) - 0.25f) >
                0.001f ||
            std::fabs(culture.Stock(CultureTraitStockName(1, 1)) - 0.25f) >
                0.001f) {
            return 88;
        }
        const auto groups = ClusterCultureRegionsBySimilarity(
            {{0.0f, 0.0f}, {0.1f, 0.0f}, {0.2f, 0.0f}, {0.8f, 0.0f}},
            0.11f);
        if (groups != std::vector<std::size_t>{0, 0, 0, 1}) return 89;
        CultureIdentityTracker identityTracker;
        const auto initialIdentities = identityTracker.Update(
            {{0.0f}, {0.1f}, {0.9f}}, 0.2f);
        const auto mergedIdentities = identityTracker.Update(
            {{0.0f}, {0.05f}, {0.1f}}, 0.2f);
        if (initialIdentities != std::vector<std::size_t>{0, 0, 1} ||
            mergedIdentities != std::vector<std::size_t>{0, 0, 0}) {
            return 104;
        }
    }

    // Verify installed culture formation adopts novelty and fades traits.
    {
        using namespace StonePotatoes::Civilization::Culture;
        CultureFormationConfig config;
        config.initialTraitsByRegion = {{0.2f, 0.8f}};
        config.monthlyInnovationRateByRegion = {{0.5f, 0.0f}};
        config.monthlyDecayRateByRegion = {{0.0f, 0.25f}};
        auto culture = BuildCultureFormationModel(config);
        culture.Step();
        if (std::fabs(culture.Stock(CultureTraitStockName(0, 0)) - 0.6f) >
                0.001f ||
            std::fabs(culture.Stock(CultureTraitStockName(0, 1)) - 0.6f) >
                0.001f) {
            return 104;
        }
    }

    // Verify the installed diplomacy model exposes directed relation stocks.
    {
        using namespace StonePotatoes::Civilization::Diplomacy;
        DiplomacyConfig config;
        config.initialRelationByFaction = {{0.0f, 0.4f}, {-0.2f, 0.0f}};
        config.monthlyRelationChangeByFaction = {{0.0f, 0.1f}, {0.0f, 0.0f}};
        auto diplomacy = BuildDiplomacyModel(config);
        diplomacy.Step();
        if (std::fabs(diplomacy.Stock(RelationStockName(0, 1)) - 0.5f) >
                0.001f ||
            std::fabs(diplomacy.Stock(RelationStockName(1, 0)) + 0.2f) >
                0.001f) {
            return 92;
        }
    }

    // Verify installed treaties expire and unblock war declarations.
    {
        using namespace StonePotatoes::Civilization::Diplomacy;
        TreatyLedger treaties;
        if (!treaties.Sign(TreatyType::NonAggressionPact, 0, 1, 1) ||
            treaties.CanDeclareWar(0, 1)) {
            return 99;
        }
        treaties.AdvanceMonth();
        if (!treaties.CanDeclareWar(1, 0) ||
            !treaties.ActiveTreaties().empty()) {
            return 99;
        }
    }

    // Verify installed treaty contract payments and breach penalties.
    {
        using namespace StonePotatoes::Civilization::Diplomacy;
        TreatyLedger treaties;
        TreatyTerms terms;
        terms.monthlyPaymentFromAToB = 4.0f;
        terms.breachPenaltyWhenAIsBreacher = 20.0f;
        if (!treaties.Sign(TreatyType::TradePact, 7, 2, 3, terms)) {
            return 105;
        }
        const auto obligations = treaties.MonthlyObligations();
        if (obligations.size() != 1 || obligations[0].payerFaction != 7 ||
            obligations[0].receiverFaction != 2 ||
            obligations[0].amount != 4.0f) {
            return 105;
        }
        const auto breach = treaties.Breach(TreatyType::TradePact, 7, 2);
        if (!breach || breach->penaltyDue != 20.0f ||
            !treaties.MonthlyObligations().empty()) {
            return 105;
        }
    }

    // Verify installed negotiation decisions and safe handoff to TreatyLedger.
    {
        using namespace StonePotatoes::Civilization::Diplomacy;
        NegotiationOffer offer;
        offer.type = TreatyType::TradePact;
        offer.proposerFaction = 2;
        offer.responderFaction = 7;
        offer.durationMonths = 6;
        offer.terms = {5.0f, 1.0f, 10.0f, 5.0f};
        offer.relationshipOfResponderToProposer = 0.8;
        offer.policyValueToResponder = 0.5;

        NegotiationPolicy policy;
        const auto accepted = EvaluateTreatyOffer(offer, {100.0, 100.0}, policy);
        TreatyLedger acceptedTreaties;
        if (accepted.decision != NegotiationDecision::Accept ||
            !acceptedTreaties.Sign(offer.type, offer.proposerFaction,
                                   offer.responderFaction,
                                   offer.durationMonths, offer.terms)) {
            return 151;
        }

        offer.terms = {8.0f, 10.0f, 12.0f, 6.0f};
        offer.relationshipOfResponderToProposer = 0.2;
        offer.policyValueToResponder = 0.0;
        policy.weights = {1.0, 1.0, 1.0, 0.0};
        policy.acceptThreshold = 0.7;
        policy.counterOfferThreshold = 0.2;
        const auto counter = EvaluateTreatyOffer(offer, {4.0, 2.0}, policy);
        TreatyLedger counterTreaties;
        if (counter.decision != NegotiationDecision::CounterOffer ||
            !counter.counterTerms ||
            !counterTreaties.Sign(offer.type, offer.proposerFaction,
                                  offer.responderFaction, offer.durationMonths,
                                  *counter.counterTerms)) {
            return 152;
        }
    }

    // Verify the installed price model responds to inventory scarcity.
    {
        using namespace StonePotatoes::Civilization::Economic;
        MarketPriceConfig config;
        config.initialPrice = 10.0f;
        config.targetStock = 100.0f;
        config.responsePerMonth = 0.2f;
        config.minimumPrice = 1.0f;
        config.maximumPrice = 100.0f;
        auto price = BuildMarketPriceModel(config);
        price.SetParam(MarketStockParameterName(), 50.0f);
        price.Step();
        if (std::fabs(price.Stock(MarketPriceStockName()) - 11.0f) >
            0.001f) {
            return 83;
        }

        price.SetParam(MarketStockParameterName(), 200.0f);
        price.Step();
        if (std::fabs(price.Stock(MarketPriceStockName()) - 8.8f) >
            0.001f) {
            return 84;
        }
    }

    // Verify the installed fiscal model collects revenue and caps spending.
    {
        using namespace StonePotatoes::Civilization::Economic;
        FiscalBudgetConfig config;
        config.initialTreasury = 5.0f;
        config.monthlyTaxBase = 100.0f;
        config.taxRate = 0.1f;
        config.monthlyPublicSpending = 12.0f;
        auto budget = BuildFiscalBudgetModel(config);
        budget.Step();
        if (std::fabs(budget.Stock(FiscalTreasuryStockName()) - 3.0f) >
            0.001f) {
            return 90;
        }

        budget.SetParam(FiscalTaxBaseParameterName(), 0.0f);
        budget.SetParam(FiscalPublicSpendingParameterName(), 100.0f);
        budget.Step();
        if (budget.Stock(FiscalTreasuryStockName()) != 0.0f) return 91;
    }

    // Verify the installed political model responds to changing governing inputs.
    {
        using namespace StonePotatoes::Civilization::Politics;
        PoliticalLegitimacyConfig config;
        config.initialLegitimacy = 0.25f;
        config.publicServiceSatisfaction = 1.0f;
        config.taxBurden = 0.0f;
        config.institutionalCohesion = 1.0f;
        config.adjustmentRatePerMonth = 0.5f;
        auto government = BuildPoliticalLegitimacyModel(config);
        government.Step();
        if (std::fabs(government.Stock(GovernmentLegitimacyStockName()) -
                      0.625f) > 0.001f) {
            return 130;
        }
        government.SetParam(PublicServiceSatisfactionParameterName(), 0.0f);
        government.SetParam(TaxBurdenParameterName(), 1.0f);
        government.SetParam(InstitutionalCohesionParameterName(), 0.0f);
        government.Step();
        if (government.Stock(GovernmentLegitimacyStockName()) >= 0.625f ||
            government.Stock(GovernmentLegitimacyStockName()) < 0.0f) {
            return 131;
        }
    }

    // Verify the installed plurality tally returns a sole winner and totals.
    {
        using namespace StonePotatoes::Civilization::Politics;
        const auto election = TallyPluralityElection(
            {{"north", 61}, {"south", 39}});
        if (!election.winnerCandidateId.has_value() ||
            *election.winnerCandidateId != "north" ||
            election.winningVotes != 61 || election.totalVotes != 100 ||
            !election.tiedCandidates.empty()) {
            return 132;
        }
        const auto ballotElection = TallyPluralityBallots(
            {"north", "south"}, {"voter-1", "voter-2", "voter-3"},
            {{"voter-1", "north"}, {"voter-2", "south"},
             {"voter-3", "north"}});
        if (!ballotElection.winnerCandidateId.has_value() ||
            *ballotElection.winnerCandidateId != "north" ||
            ballotElection.totalVotes != 3) {
            return 135;
        }
        LeadershipSuccessionRequest request;
        request.method = SuccessionMethod::Election;
        request.electionResult = election;
        const auto successor =
            ResolveLeadershipSuccession({"incumbent", 2}, request);
        if (!successor.resolved || successor.state.officeHolderId != "north" ||
            successor.state.termNumber != 3) {
            return 133;
        }
        auto term = BeginElectionTerm({12});
        term = AdvanceElectionTerm(term, 12);
        if (!term.electionDue || term.monthsServed != 12 ||
            term.monthsPastDue != 0) {
            return 134;
        }
        const auto electoralRules = BuildGovernmentRules(
            {GovernmentForm::Electoral, 12});
        const auto monarchyRules = BuildGovernmentRules(
            {GovernmentForm::Hereditary, 0});
        const auto councilRules = BuildGovernmentRules(
            {GovernmentForm::Appointed, 6});
        if (electoralRules.successionMethod != SuccessionMethod::Election ||
            electoralRules.leadershipTermMonths != 12 ||
            monarchyRules.successionMethod != SuccessionMethod::Hereditary ||
            monarchyRules.leadershipTermMonths.has_value() ||
            councilRules.successionMethod != SuccessionMethod::Appointment ||
            councilRules.leadershipTermMonths != 6) {
            return 136;
        }
        const auto eligibleVoters = DetermineEligibleVoters(
            {18, true},
            {{"voter-young", 17, true}, {"voter-adult", 20, true},
             {"visitor", 30, false}});
        if (eligibleVoters.size() != 1 ||
            eligibleVoters.front() != "voter-adult") {
            return 137;
        }
        const auto eligibleCandidates = DetermineEligibleCandidates(
            {21, true}, {{"minor", 20, true}, {"qualified", 30, true},
                         {"non-citizen", 40, false}});
        if (eligibleCandidates.size() != 1 ||
            eligibleCandidates.front() != "qualified") {
            return 138;
        }
        const auto qualifiedElection = TallyPluralityBallots(
            eligibleCandidates, eligibleVoters,
            {{"voter-adult", "qualified"}});
        if (!qualifiedElection.winnerCandidateId.has_value() ||
            *qualifiedElection.winnerCandidateId != "qualified") {
            return 139;
        }
    }

    // Verify an installed consumer can complete a normal election and a
    // configured tied-first-round runoff across consecutive terms.
    {
        using namespace StonePotatoes::Civilization::Politics;
        const auto rules = BuildGovernmentRules(
            {GovernmentForm::Electoral, 12});
        ElectionCycleState state;
        state.leadership = {"incumbent", 1};
        state.term = BeginElectionTerm({*rules.leadershipTermMonths});
        state.term = AdvanceElectionTerm(state.term, 12);

        ElectionCycleRequest ordinary;
        ordinary.config.government = {GovernmentForm::Electoral, 12};
        ordinary.candidateIds = {"north", "south"};
        ordinary.eligibleVoterIds = {"voter-1", "voter-2", "voter-3"};
        ordinary.firstRoundBallots = {{"voter-1", "north"},
                                      {"voter-2", "north"},
                                      {"voter-3", "south"}};
        auto election = CompleteElectionCycle(state, ordinary);
        if (election.status != ElectionCycleStatus::Completed ||
            election.state.leadership.officeHolderId != "north" ||
            election.state.leadership.termNumber != 2 ||
            election.state.term.electionDue ||
            election.state.history.size() != 1) {
            return 140;
        }

        state = election.state;
        state.term = AdvanceElectionTerm(state.term, 12);
        ElectionCycleRequest tied;
        tied.config.government = {GovernmentForm::Electoral, 12};
        tied.config.tieBehavior = ElectionTieBehavior::Runoff;
        tied.candidateIds = {"east", "west"};
        tied.eligibleVoterIds = {"voter-a", "voter-b", "voter-c", "voter-d"};
        tied.firstRoundBallots = {{"voter-a", "east"},
                                  {"voter-b", "east"},
                                  {"voter-c", "west"},
                                  {"voter-d", "west"}};
        auto pending = CompleteElectionCycle(state, tied);
        if (pending.status != ElectionCycleStatus::RunoffRequired ||
            pending.state.leadership.officeHolderId != "north" ||
            pending.state.history.size() != 1 ||
            pending.runoffCandidateIds != std::vector<std::string>({"east", "west"})) {
            return 141;
        }
        tied.runoffBallots = std::vector<ElectionBallot>{
            {"voter-a", "west"}, {"voter-b", "west"},
            {"voter-c", "west"}, {"voter-d", "east"}};
        election = CompleteElectionCycle(state, tied);
        if (election.status != ElectionCycleStatus::Completed ||
            !election.runoff.has_value() ||
            election.state.leadership.officeHolderId != "west" ||
            election.state.leadership.termNumber != 3 ||
            election.state.term.electionDue ||
            election.state.history.size() != 2 ||
            !election.state.history.back().finalResult.winnerCandidateId.has_value() ||
            *election.state.history.back().finalResult.winnerCandidateId != "west" ||
            !election.state.history.back().runoff.has_value()) {
            return 142;
        }
    }

    // Verify the installed technology API enforces costs and prerequisites.
    {
        using namespace StonePotatoes::Civilization::Technology;
        const auto tree = BuildTechnologyTree({
            {"agriculture", 4.0, {}, {"crop-yield"}},
            {"irrigation", 3.0, {"agriculture"}, {"irrigation-building"}},
        });
        auto state = BeginTechnologyResearch(tree);
        auto update = AdvanceTechnologyResearch(
            tree, state, {{"agriculture", 2.0}});
        if (update.state.progressByTechnology.at("agriculture") != 2.0 ||
            !update.state.unlockedTechnologyIds.empty() ||
            !update.newlyUnlockedTechnologyIds.empty()) {
            return 143;
        }
        update = AdvanceTechnologyResearch(
            tree, update.state, {{"agriculture", 2.0}});
        if (!update.state.unlockedTechnologyIds.count("agriculture") ||
            update.newlyUnlockedTechnologyIds !=
                std::vector<std::string>{"agriculture"}) {
            return 144;
        }
        update = AdvanceTechnologyResearch(
            tree, update.state, {{"irrigation", 3.0}});
        if (!update.state.unlockedTechnologyIds.count("irrigation") ||
            update.newlyUnlockedTechnologyIds !=
                std::vector<std::string>{"irrigation"}) {
            return 145;
        }

        bool rejectedCycle = false;
        try {
            (void)BuildTechnologyTree({
                {"cycle-a", 1.0, {"cycle-b"}, {}},
                {"cycle-b", 1.0, {"cycle-a"}, {}},
            });
        } catch (const std::invalid_argument&) {
            rejectedCycle = true;
        }
        if (!rejectedCycle) return 146;
    }

    // Verify the installed culture semantics API resolves IDs and combines
    // diffusion with innovation and fading.
    {
        using namespace StonePotatoes::Civilization::Culture;
        CultureSemanticsConfig config;
        config.categories = {{"custom-tradition"}};
        config.features = {{"shared-custom", "custom-tradition"}};
        config.regionIds = {"north", "south"};
        config.initialIntensityByRegion = {{0.2f}, {0.8f}};
        config.monthlyInnovationRateByRegion = {{0.5f}, {0.0f}};
        config.monthlyDecayRateByRegion = {{0.0f}, {0.25f}};
        config.monthlyAssimilationRateFromRegionToRegion = {
            {0.0f, 0.25f}, {0.0f, 0.0f}};
        auto culture = BuildCultureSemanticsModel(config);
        culture.dynamics.Step();
        if (culture.FeatureIndex("shared-custom") != 0 ||
            std::fabs(culture.dynamics.Stock(
                culture.TraitStockName("north", "shared-custom")) - 0.6f) >
                1e-6f ||
            std::fabs(culture.dynamics.Stock(
                culture.TraitStockName("south", "shared-custom")) - 0.4875f) >
                1e-6f) {
            return 148;
        }
    }

    // Verify the installed social mobility model conserves population.
    {
        using namespace StonePotatoes::Civilization::Population;
        const auto state = BuildSocialPopulationState(
            {{"group-a", 100.0}, {"group-b", 50.0}});
        const auto update = AdvanceSocialPopulation(
            state, {{"group-a", "group-b", 0.2},
                    {"group-b", "group-a", 0.1}});
        if (update.state.populationByGroup.at("group-a") != 85.0 ||
            update.state.populationByGroup.at("group-b") != 65.0 ||
            update.totalPopulationAtStart != update.totalPopulationAtEnd ||
            update.groups[0].inflow != 5.0 ||
            update.groups[0].outflow != 20.0) {
            return 147;
        }
    }

    // Verify installed intelligence records decay, enforce caller allowlists,
    // and flag stale observations.
    {
        using namespace StonePotatoes::Civilization::Intelligence;
        auto ledger = BeginIntelLedger();
        ledger = RecordIntel(
            ledger, {"report", "scout", "region", 0, 0.8, "population"});
        ledger = AdvanceIntelLedger(ledger, 1, {0.5});
        IntelVisibilityPolicy policy;
        policy.allowedSourceIds = {"scout"};
        policy.allowedTargetIds = {"region"};
        policy.allowedInformationTypes = {"population"};
        policy.minimumConfidence = 0.3;
        policy.maximumAgeTurns = 0;
        policy.includeStale = true;
        const auto visible = QueryVisibleIntel(ledger, policy);
        if (visible.size() != 1 ||
            std::fabs(visible.front().record.confidence - 0.4) > 1e-12 ||
            !visible.front().stale) {
            return 149;
        }
        policy.allowedTargetIds.clear();
        if (!QueryVisibleIntel(ledger, policy).empty()) return 150;
    }

    // Verify the installed military model applies shortages to troop stocks.
    {
        using namespace StonePotatoes::Civilization::Military;
        MilitaryLogisticsConfig config;
        config.initialTroops = 100.0f;
        config.shortageAttritionRatePerMonth = 0.1f;
        auto military = BuildMilitaryLogisticsModel(config);
        military.Step();
        if (std::fabs(military.Stock(MilitaryTroopStockName()) - 90.0f) >
            0.001f) {
            return 94;
        }
    }

    // Verify the installed one-volley resolver returns bounded casualties.
    {
        using namespace StonePotatoes::Civilization::Military;
        EngagementConfig config;
        config.attackerUnits = 5.0f;
        config.defenderUnits = 20.0f;
        config.attackerDamagePerUnit = 100.0f;
        config.defenderDamagePerUnit = 100.0f;
        const EngagementResult battle = ResolveEngagement(config);
        if (battle.attackerLosses != 5.0f || battle.defenderLosses != 20.0f ||
            battle.survivingAttackers != 0.0f ||
            battle.survivingDefenders != 0.0f) {
            return 95;
        }
    }

    // Verify morale lowers outgoing damage and terrain reduces incoming damage.
    {
        using namespace StonePotatoes::Civilization::Military;
        EngagementConfig config;
        config.attackerUnits = 10.0f;
        config.defenderUnits = 10.0f;
        config.attackerDamagePerUnit = 0.2f;
        config.defenderDamagePerUnit = 0.2f;
        config.attackerMoraleFactor = 0.5f;
        config.attackerTerrainDamageReduction = 0.5f;
        config.defenderTerrainDamageReduction = 0.25f;
        const auto result = ResolveEngagement(config);
        if (std::fabs(result.attackerLosses - 1.0f) > 0.001f ||
            std::fabs(result.defenderLosses - 0.75f) > 0.001f) {
            return 106;
        }
    }

    // Verify the installed battle resolver advances bounded volleys.
    {
        using namespace StonePotatoes::Civilization::Military;
        EngagementConfig config;
        config.attackerUnits = 10.0f;
        config.defenderUnits = 10.0f;
        config.attackerDamagePerUnit = 0.2f;
        config.defenderDamagePerUnit = 0.2f;
        const BattleResult battle = ResolveBattle(config, 3);
        if (battle.roundsCompleted != 3 ||
            std::fabs(battle.survivingAttackers - 5.12f) > 0.001f ||
            std::fabs(battle.survivingDefenders - 5.12f) > 0.001f) {
            return 98;
        }
    }

    // Verify installed unit-type initiative ordering through the public API.
    {
        using namespace StonePotatoes::Civilization::Military;
        InitiativeBattleConfig config;
        config.attackers = {{20, 1.0f, 10.0f, 1.0f, 5.0f}};
        config.defenders = {{10, 1.0f, 10.0f, 1.0f, 1.0f}};
        const auto result = ResolveInitiativeBattle(config, 3);
        if (result.roundsCompleted != 1 || result.attackerLosses != 0.0f ||
            result.defenderLosses != 1.0f ||
            result.survivingAttackers[0].units != 1.0f ||
            result.survivingDefenders[0].units != 0.0f) {
            return 153;
        }
    }

    // Verify the installed population calibration utility recovers a curve.
    {
        using namespace StonePotatoes::Civilization::Population;
        const float populationAtTen = static_cast<float>(
            1000.0 / (1.0 + 9.0 * std::exp(-0.2)));
        const auto fit = CalibrateLogisticGrowth(
            {{0.0f, 100.0f}, {10.0f, populationAtTen}}, 1000.0f);
        if (std::fabs(fit.intrinsicGrowthRatePerMonth - 0.02f) > 1e-5f ||
            std::fabs(fit.estimatedInitialPopulation - 100.0f) > 1e-3f) {
            return 97;
        }
    }

    // Verify installed annual census calibration restores cohort rates.
    {
        namespace Population = StonePotatoes::Civilization::Population;
        Population::AgeStructuredPopulationConfig source;
        source.initialPopulationByAgeGroup = {120.0f, 90.0f, 45.0f};
        source.annualSurvivalRateByAgeGroup = {0.91f, 0.82f, 0.73f};
        source.annualBirthsPerPersonByAgeGroup = {0.0f, 0.12f, 0.0f};
        source.carryingCapacity = 10000.0f;
        auto modeled = Population::BuildAgeStructuredPopulationModel(source);
        std::vector<Population::AgeStructuredCensusObservation> census;
        for (int year = 0; year <= 5; ++year) {
            std::vector<float> byAge;
            for (std::size_t group = 0;
                 group < source.initialPopulationByAgeGroup.size(); ++group) {
                byAge.push_back(modeled.Stock(
                    Population::AgeGroupStockName(group)));
            }
            census.push_back({2020 + year, std::move(byAge)});
            modeled.Step();
        }
        const auto fit = Population::CalibrateAgeStructuredPopulation(
            census, {0.0f, 1.0f, 0.0f}, source.carryingCapacity);
        if (std::fabs(fit.annualSurvivalRateByAgeGroup[2] - 0.73f) >
                0.0001f ||
            std::fabs(fit.annualBirthsPerPersonByAgeGroup[1] - 0.12f) >
                0.0001f) {
            return 103;
        }
    }

    // Verify regional cohort census fitting accounts for known net migration.
    {
        namespace Population = StonePotatoes::Civilization::Population;
        Population::RegionalAgeStructuredPopulationConfig source;
        source.initialPopulationByRegionAndAgeGroup = {
            {120.0f, 90.0f, 45.0f}, {85.0f, 60.0f, 55.0f}};
        source.carryingCapacityByRegion = {10000.0f, 10000.0f};
        source.annualSurvivalRateByAgeGroup = {0.91f, 0.82f, 0.73f};
        source.annualBirthsPerPersonByAgeGroup = {0.12f, 0.0f, 0.0f};
        source.annualMigrationFromRegionToRegionByAgeGroup = {
            {{0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f}},
            {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}};
        auto modeled = Population::BuildRegionalAgeStructuredPopulationModel(source);
        std::vector<Population::RegionalAgeStructuredCensusObservation> census;
        std::vector<Population::RegionalAgeStructuredMigrationObservation> migration;
        for (int year = 0; year <= 5; ++year) {
            std::vector<std::vector<float>> byRegion;
            for (std::size_t region = 0; region < 2; ++region) {
                std::vector<float> byAge;
                for (std::size_t group = 0; group < 3; ++group) {
                    byAge.push_back(modeled.Stock(
                        Population::RegionAgeGroupStockName(region, group)));
                }
                byRegion.push_back(std::move(byAge));
            }
            census.push_back({2020 + year, std::move(byRegion)});
            if (year < 5) {
                auto noMigration = source;
                noMigration.initialPopulationByRegionAndAgeGroup =
                    census.back().populationByRegionAndAgeGroup;
                noMigration.annualMigrationFromRegionToRegionByAgeGroup =
                    std::vector<std::vector<std::vector<float>>>(
                        2, std::vector<std::vector<float>>(2,
                            std::vector<float>(3, 0.0f)));
                auto baseline =
                    Population::BuildRegionalAgeStructuredPopulationModel(
                        noMigration);
                baseline.Step();
                modeled.Step();
                std::vector<std::vector<float>> netByRegionAndAge(2);
                for (std::size_t region = 0; region < 2; ++region) {
                    for (std::size_t group = 0; group < 3; ++group) {
                        const auto stock =
                            Population::RegionAgeGroupStockName(region, group);
                        netByRegionAndAge[region].push_back(
                            modeled.Stock(stock) - baseline.Stock(stock));
                    }
                }
                migration.push_back(
                    {2020 + year, std::move(netByRegionAndAge)});
            }
        }
        const Population::RegionalAgeStructuredPopulationRates knownRates{
            source.annualSurvivalRateByAgeGroup,
            source.annualBirthsPerPersonByAgeGroup};
        const auto inferredMigration =
            Population::InferRegionalAgeStructuredNetMigration(census,
                                                                knownRates);
        const auto fit =
            Population::CalibrateRegionalAgeStructuredPopulationRates(
                census, inferredMigration, {1.0f, 0.0f, 0.0f});
        const auto diagnosticFit =
            Population::CalibrateRegionalAgeStructuredPopulationRatesWithDiagnostics(
                census, inferredMigration, {1.0f, 0.0f, 0.0f});
        const auto migrationFit =
            Population::InferRegionalAgeStructuredNetMigrationWithDiagnostics(
                census, knownRates);
        if (std::fabs(fit.annualSurvivalRateByAgeGroup[2] - 0.73f) >
                0.0001f ||
            std::fabs(fit.annualBirthsPerPersonByAgeGroup[0] - 0.12f) >
                0.0001f || !diagnosticFit.identifiable ||
            !diagnosticFit.converged ||
            diagnosticFit.status !=
                Population::RegionalPopulationCalibrationStatus::Converged ||
            diagnosticFit.rmsResidualResidents > 1e-3 ||
            !migrationFit.identifiable || !migrationFit.converged ||
            migrationFit.status !=
                Population::RegionalPopulationCalibrationStatus::Converged ||
            migrationFit.rmsResidualResidents > 1e-3) {
            return 107;
        }
    }

    // Verify installed explicit demographic rates and scenario adjustment.
    {
        namespace Population = StonePotatoes::Civilization::Population;
        const Population::DemographicPopulationConfig config{
            100.0f, 1000.0f, 0.02f, 0.005f, 3.0f};
        auto population = Population::BuildDemographicPopulationModel(config);
        population.Step();
        if (std::fabs(population.Stock("population") - 104.3f) > 0.001f) {
            return 72;
        }
        population.SetParam("birth_rate_per_month", 0.0f);
        population.SetParam("death_rate_per_month", 0.01f);
        population.SetParam("net_migration_per_month", 0.0f);
        population.Step();
        if (std::fabs(population.Stock("population") - 103.257f) > 0.01f) {
            return 73;
        }
    }

    // Verify installed regional migration conserves transfers and respects capacity.
    {
        namespace Population = StonePotatoes::Civilization::Population;
        Population::RegionalPopulationConfig config;
        config.initialPopulationByRegion = {100.0f, 50.0f};
        config.carryingCapacityByRegion = {1000.0f, 1000.0f};
        config.intrinsicGrowthRatePerMonthByRegion = {0.0f, 0.0f};
        config.monthlyMigrationFromRegionToRegion = {
            {0.0f, 20.0f}, {5.0f, 0.0f}};
        auto population = Population::BuildRegionalPopulationModel(config);
        population.Step();
        const float region0 = population.Stock(
            Population::RegionPopulationStockName(0));
        const float region1 = population.Stock(
            Population::RegionPopulationStockName(1));
        if (std::fabs(region0 - 85.0f) > 0.001f ||
            std::fabs(region1 - 65.0f) > 0.001f ||
            std::fabs(region0 + region1 - 150.0f) > 0.001f) {
            return 78;
        }

        config.initialPopulationByRegion = {100.0f, 90.0f};
        config.carryingCapacityByRegion = {1000.0f, 100.0f};
        config.monthlyMigrationFromRegionToRegion = {
            {0.0f, 30.0f}, {0.0f, 0.0f}};
        population = Population::BuildRegionalPopulationModel(config);
        population.Step();
        if (std::fabs(population.Stock(
                Population::RegionPopulationStockName(0)) - 90.0f) >
                0.001f ||
            population.Stock(Population::RegionPopulationStockName(1)) !=
                100.0f) {
            return 79;
        }
    }

    // Verify installed age-cohort transitions and global capacity-limited births.
    {
        namespace Population = StonePotatoes::Civilization::Population;
        Population::AgeStructuredPopulationConfig config;
        config.initialPopulationByAgeGroup = {100.0f, 50.0f, 10.0f};
        config.annualSurvivalRateByAgeGroup = {0.9f, 0.8f, 0.5f};
        config.annualBirthsPerPersonByAgeGroup = {0.0f, 0.2f, 0.1f};
        config.carryingCapacity = 1000.0f;
        auto population = Population::BuildAgeStructuredPopulationModel(config);
        population.Step();
        if (std::fabs(population.Stock(Population::AgeGroupStockName(0)) - 11.0f) >
                0.001f ||
            std::fabs(population.Stock(Population::AgeGroupStockName(1)) - 90.0f) >
                0.001f ||
            std::fabs(population.Stock(Population::AgeGroupStockName(2)) - 45.0f) >
                0.001f) {
            return 74;
        }
        config.initialPopulationByAgeGroup = {100.0f, 0.0f};
        config.annualSurvivalRateByAgeGroup = {1.0f, 1.0f};
        config.annualBirthsPerPersonByAgeGroup = {2.0f, 0.0f};
        config.carryingCapacity = 150.0f;
        population = Population::BuildAgeStructuredPopulationModel(config);
        population.Step();
        if (population.Stock(Population::AgeGroupStockName(0)) != 50.0f ||
            population.Stock(Population::AgeGroupStockName(1)) != 100.0f) {
            return 75;
        }

        config.initialPopulationByAgeGroup = {100.0f, 50.0f};
        config.annualSurvivalRateByAgeGroup = {1.0f, 1.0f};
        config.annualBirthsPerPersonByAgeGroup = {0.0f, 0.0f};
        config.annualNetMigrationByAgeGroup = {10.0f, -1000.0f};
        config.carryingCapacity = 1000.0f;
        population = Population::BuildAgeStructuredPopulationModel(config);
        population.Step();
        if (std::fabs(population.Stock(
                Population::AgeGroupStockName(0)) - 10.0f) > 0.001f ||
            std::fabs(population.Stock(
                Population::AgeGroupStockName(1))) > 0.001f) {
            return 76;
        }

        config.annualNetMigrationByAgeGroup = {1000.0f, 1000.0f};
        config.carryingCapacity = 160.0f;
        population = Population::BuildAgeStructuredPopulationModel(config);
        population.Step();
        if (std::fabs(population.Stock(
                Population::AgeGroupStockName(0)) - 5.0f) > 0.001f ||
            std::fabs(population.Stock(
                Population::AgeGroupStockName(1)) - 155.0f) > 0.001f) {
            return 77;
        }
    }

    // Verify installed regional age cohorts, age-specific migration, and
    // destination capacity scaling preserve the world population.
    {
        namespace Population = StonePotatoes::Civilization::Population;
        Population::RegionalAgeStructuredPopulationConfig config;
        config.initialPopulationByRegionAndAgeGroup = {
            {100.0f, 50.0f}, {20.0f, 20.0f}};
        config.carryingCapacityByRegion = {500.0f, 40.0f};
        config.annualSurvivalRateByAgeGroup = {0.9f, 0.5f};
        config.annualBirthsPerPersonByAgeGroup = {0.0f, 0.1f};
        config.annualMigrationFromRegionToRegionByAgeGroup = {
            {{0.0f, 0.0f}, {5.0f, 20.0f}},
            {{0.0f, 3.0f}, {0.0f, 0.0f}}};
        auto population =
            Population::BuildRegionalAgeStructuredPopulationModel(config);
        population.Step();
        const float r0a0 = population.Stock(
            Population::RegionAgeGroupStockName(0, 0));
        const float r0a1 = population.Stock(
            Population::RegionAgeGroupStockName(0, 1));
        const float r1a0 = population.Stock(
            Population::RegionAgeGroupStockName(1, 0));
        const float r1a1 = population.Stock(
            Population::RegionAgeGroupStockName(1, 1));
        if (std::fabs(r0a0 - 3.0f) > 0.001f ||
            std::fabs(r0a1 - 110.0f) > 0.001f ||
            std::fabs(r1a0 - 4.0f) > 0.001f ||
            std::fabs(r1a1 - 33.0f) > 0.001f ||
            std::fabs(r0a0 + r0a1 + r1a0 + r1a1 - 150.0f) > 0.001f) {
            return 85;
        }
        population.SetParam(
            Population::RegionalAgeMigrationParameterName(0, 1, 0), 10.0f);
    }

    // Exercise installed deterministic lockstep command and checksum packets.
    {
        using StonePotatoes::Networking::LockstepSync;

        LockstepSync::Config config;
        config.numPeers = 2;
        config.localPeerId = 0;
        config.inputDelayTicks = 2;
        LockstepSync sync(config);

        sync.QueueLocalInput(std::string("move"));
        const auto localPackets = sync.SealLocalPackets();
        if (localPackets.size() != 1 || localPackets.front().size() < 8) {
            return 49;
        }

        LockstepSync::TickCommands commands;
        for (int expectedTick = 0; expectedTick < 2; ++expectedTick) {
            if (!sync.ReadyToAdvance() || !sync.TryAdvance(commands) ||
                commands.tick != expectedTick || !commands.inputs.empty()) {
                return 50;
            }
        }
        if (sync.ReadyToAdvance()) {
            return 51;
        }

        const std::vector<uint8_t> remoteCommand{0x10, 0x20};
        const auto remotePacket = LockstepSync::EncodeCommandPacket(
            1, 2, {remoteCommand});
        if (!sync.OnPeerPacket(remotePacket)) {
            return 52;
        }

        constexpr uint32_t localChecksum = 0xAABBCCDD;
        sync.RecordLocalChecksum(2, localChecksum);
        const auto checksumPacket = LockstepSync::EncodeChecksumPacket(
            1, 2, 0x11223344);
        if (!sync.OnPeerPacket(checksumPacket) || !sync.ReadyToAdvance() ||
            !sync.TryAdvance(commands) || commands.tick != 2 ||
            commands.inputs.size() != 2 ||
            commands.inputs[0].first != 0 ||
            commands.inputs[0].second != std::vector<uint8_t>({'m', 'o', 'v', 'e'}) ||
            commands.inputs[1].first != 1 ||
            commands.inputs[1].second != remoteCommand ||
            sync.ChecksumMismatches(2) != std::vector<int>{1}) {
            return 53;
        }
    }

    // Verify that an installed consumer sees scene transitions at the update
    // boundary with the old scene exited before the new scene enters/updates.
    {
        StonePotatoes::ECS::World world;
        world.RegisterComponent<Position>("Position");
        world.RegisterComponent<Velocity>("Velocity");
        world.GetSystemScheduler().RegisterSystem(
            std::make_unique<MovementSystem>());
        world.Initialize();
        const auto entity = world.CreateEntity();
        world.AddComponent(entity, Position{});
        world.AddComponent(entity, Velocity{2.0f});

        std::vector<std::string> events;
        StonePotatoes::Game::Game game;
        if (!game.SetScene(std::make_unique<TransitionScene>(1, events)) ||
            !game.Start(world)) {
            return 16;
        }
        if (events.size() != 1 || events[0] != "enter1") return 17;
        if (!game.ChangeScene(std::make_unique<TransitionScene>(2, events))) {
            return 18;
        }
        if (events.size() != 1) return 19;

        game.Update(0.25f);
        const std::vector<std::string> expected{
            "enter1", "exit1", "enter2", "update2"};
        if (events != expected) return 20;
        const auto* transitionedPosition = world.GetComponent<Position>(entity);
        if (!transitionedPosition ||
            std::fabs(transitionedPosition->x - 0.5f) > 0.0001f) {
            return 21;
        }

        game.Stop();
        if (events.size() != 5 || events.back() != "exit2") return 22;
        world.Shutdown();
    }

    StonePotatoes::ECS::World restored;
    restored.RegisterComponent<Position>("Position");
    restored.RegisterComponent<Velocity>("Velocity");
    if (!restored.LoadFromFile(argv[1])) return 4;

    const auto* position = restored.GetComponent<Position>(savedEntity);
    const auto* velocity = restored.GetComponent<Velocity>(savedEntity);
    if (!position || !velocity) return 5;
    if (std::fabs(position->x - 2.0f) > 0.0001f ||
        std::fabs(velocity->x - 2.0f) > 0.0001f) {
        return 6;
    }

    const std::filesystem::path savePath(argv[1]);
    StonePotatoes::Data::AssetCache assets(savePath.parent_path().string());
    const auto saveBytes = assets.LoadBinary(savePath.filename().string());
    const auto sameSaveBytes = assets.LoadBinary(savePath.filename().string());
    if (!saveBytes || saveBytes->size() < 12 || saveBytes != sameSaveBytes) {
        return 10;
    }
    if (assets.CachedAssetCount() != 1) return 23;

    const auto textPath = savePath.parent_path() / "consumer_text.txt";
    {
        std::ofstream textFile(textPath, std::ios::binary);
        textFile << "first text";
        if (!textFile) return 24;
    }
    const auto text = assets.LoadText("consumer_text.txt");
    const auto sameText = assets.LoadText("consumer_text.txt");
    if (!text || *text != "first text" || sameText != text ||
        assets.CachedAssetCount() != 2) {
        return 25;
    }
    {
        std::ofstream textFile(textPath, std::ios::binary | std::ios::trunc);
        textFile << "updated text";
        if (!textFile) return 26;
    }
    const auto cachedText = assets.LoadText("consumer_text.txt");
    if (cachedText != text || !cachedText || *cachedText != "first text") {
        return 27;
    }
    if (!assets.Invalidate("consumer_text.txt") ||
        assets.CachedAssetCount() != 1) {
        return 28;
    }
    const auto updatedText = assets.LoadText("consumer_text.txt");
    if (!updatedText || *updatedText != "updated text" ||
        *text != "first text" || updatedText == text) {
        return 29;
    }

    if (assets.LoadText("../CMakeCache.txt") ||
        assets.LoadBinary(textPath.string())) {
        return 30;
    }
    assets.Clear();
    if (assets.CachedAssetCount() != 0) return 31;

    // Malformed saves are validated before LoadFromFile mutates the world.
    auto writeBytes = [](const std::filesystem::path& path,
                         const std::vector<std::uint8_t>& bytes) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(file);
    };
    const auto invalidSavePath = savePath.parent_path() / "invalid_save.bin";
    const std::vector<std::uint8_t> unsupportedVersion{
        0x44, 0x57, 0x50, 0x53, // SPWD, little endian
        0x63, 0x00, 0x00, 0x00, // unsupported format version 99
        0x00, 0x00, 0x00, 0x00  // entity count
    };
    if (!writeBytes(invalidSavePath, unsupportedVersion) ||
        restored.LoadFromFile(invalidSavePath.string().c_str())) {
        return 32;
    }
    auto truncatedSave = *saveBytes;
    truncatedSave.resize(8);
    if (!writeBytes(invalidSavePath, truncatedSave) ||
        restored.LoadFromFile(invalidSavePath.string().c_str())) {
        return 33;
    }
    auto trailingSave = *saveBytes;
    trailingSave.push_back(0xFF);
    if (!writeBytes(invalidSavePath, trailingSave) ||
        restored.LoadFromFile(invalidSavePath.string().c_str())) {
        return 34;
    }
    const auto* preservedPosition = restored.GetComponent<Position>(savedEntity);
    const auto* preservedVelocity = restored.GetComponent<Velocity>(savedEntity);
    if (restored.GetEntityManager().GetEntityCount() != 1 ||
        !restored.IsEntityValid(savedEntity) || !preservedPosition ||
        !preservedVelocity || std::fabs(preservedPosition->x - 2.0f) > 0.0001f ||
        std::fabs(preservedVelocity->x - 2.0f) > 0.0001f) {
        return 35;
    }
    return 0;
}
