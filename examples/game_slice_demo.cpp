// A small playable vertical slice that runs through the public Runtime API.

#include "api/cpp/StonePotatoes.h"
#include "core/platform/Platform.h"
#include "game/Scene.h"
#include "physics/Physics2D.h"
#include "rendering/Renderer.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>

namespace {

using StonePotatoes::ECS::Entity;
using StonePotatoes::ECS::World;
using StonePotatoes::Physics::BoxCollider2D;
using StonePotatoes::Physics::Physics2DSystem;
using StonePotatoes::Physics::RigidBody2D;
using StonePotatoes::Physics::Transform2D;

constexpr float kMoveSpeed = 5.0f;
constexpr float kPickupRadiusSquared = 0.7f * 0.7f;
constexpr int kPickupCount = 3;

struct Player {
    // Marker component; position and velocity live in Physics2D components.
};

struct Crystal {
    float x = 0.0f;
    float y = 0.0f;
    bool collected = false;
};

struct Crate {};
struct PressureSwitch {};
struct Gate {};
struct ExitPortal {};

struct GameInput {
    float x = 0.0f;
    float y = 0.0f;
    bool restart = false;
};

struct GameProgress {
    int collected = 0;
    int total = kPickupCount;
    bool won = false;
};

class CollectScene final : public StonePotatoes::Game::Scene {
public:
    void OnEnter(World& world) override {
        world.RegisterComponent<Player>("GameSlicePlayer");
        world.RegisterComponent<Crystal>("GameSliceCrystal");
        world.RegisterComponent<Crate>("GameSliceCrate");
        world.RegisterComponent<PressureSwitch>("GameSlicePressureSwitch");
        world.RegisterComponent<Gate>("GameSliceGate");
        world.RegisterComponent<ExitPortal>("GameSliceExitPortal");
        world.GetResourceManager().Insert<GameInput>();
        world.GetResourceManager().Insert<GameProgress>();

        player = world.CreateEntity();
        world.AddComponent(player, Player{});
        world.AddComponent(player, Transform2D{{-8.0f, 0.0f}});
        world.AddComponent(player, RigidBody2D{});
        world.AddComponent(player, BoxCollider2D{{0.45f, 0.45f}});
        AddWall(world, {{-10.0f, 0.0f}}, {{0.5f, 9.0f}});
        AddWall(world, {{10.0f, 0.0f}}, {{0.5f, 9.0f}});
        AddWall(world, {{0.0f, -8.5f}}, {{10.0f, 0.5f}});
        AddWall(world, {{0.0f, 8.5f}}, {{10.0f, 0.5f}});
        crate = world.CreateEntity();
        world.AddComponent(crate, Crate{});
        world.AddComponent(crate, Transform2D{{0.0f, 3.0f}});
        world.AddComponent(crate, RigidBody2D{});
        world.AddComponent(crate, BoxCollider2D{{0.55f, 0.55f}});
        pressureSwitch = world.CreateEntity();
        world.AddComponent(pressureSwitch, PressureSwitch{});
        AddWall(world, pressureSwitch, {{3.0f, 3.0f}}, {{0.6f, 0.6f}});
        gate = world.CreateEntity();
        world.AddComponent(gate, Gate{});
        AddWall(world, gate, {{6.0f, 0.0f}}, {{0.25f, 8.0f}});
        const Entity exit = world.CreateEntity();
        world.AddComponent(exit, ExitPortal{});
        world.AddComponent(exit, Transform2D{{8.0f, 3.0f}});
        mContactHandler = world.GetEventBus().Subscribe<
            StonePotatoes::Physics::PhysicsContactEvent>(
                [this, &world](const StonePotatoes::Physics::PhysicsContactEvent& event) {
                    const bool crateHitSwitch =
                        (event.first == crate && event.second == pressureSwitch) ||
                        (event.second == crate && event.first == pressureSwitch);
                    if (!mSwitchActivated && crateHitSwitch) {
                        mSwitchActivated = true;
                        if (auto* transform = world.GetComponent<Transform2D>(gate))
                            transform->position.y = 11.0f;
                        if (auto* transform = world.GetComponent<Transform2D>(pressureSwitch))
                            transform->position.y = 11.0f;
                    }
                });
        constexpr float crystalPositions[kPickupCount][2] = {
            {-5.0f, 0.0f}, {0.0f, 0.0f}, {5.0f, 0.0f}};
        for (const auto& position : crystalPositions) {
            const Entity crystal = world.CreateEntity();
            world.AddComponent(crystal,
                Crystal{position[0], position[1], false});
        }
    }

    void Update(World& world, float /*deltaTime*/) override {
        auto* input = world.GetResourceManager().Get<GameInput>();
        auto* progress = world.GetResourceManager().Get<GameProgress>();
        if (!input || !progress) return;

        const bool restartRequested = input->restart;
        input->restart = false;
        auto* transform = world.GetComponent<Transform2D>(player);
        auto* body = world.GetComponent<RigidBody2D>(player);
        if (!transform || !body) return;
        if (restartRequested) {
            transform->position = {-8.0f, 0.0f};
            body->velocity = {};
            if (auto* crateTransform = world.GetComponent<Transform2D>(crate))
                crateTransform->position = {0.0f, 3.0f};
            if (auto* crateBody = world.GetComponent<RigidBody2D>(crate))
                crateBody->velocity = {};
            if (auto* switchTransform = world.GetComponent<Transform2D>(pressureSwitch))
                switchTransform->position = {3.0f, 3.0f};
            if (auto* gateTransform = world.GetComponent<Transform2D>(gate))
                gateTransform->position = {6.0f, 0.0f};
            mSwitchActivated = false;
            progress->collected = 0;
            progress->won = false;
            world.ForEach<Crystal>([](Entity, Crystal& crystal) {
                crystal.collected = false;
            });
        }

        float moveX = input->x;
        float moveY = input->y;
        const float magnitude = std::sqrt(moveX * moveX + moveY * moveY);
        if (magnitude > 1.0f) {
            moveX /= magnitude;
            moveY /= magnitude;
        }
        body->velocity = {moveX * kMoveSpeed, moveY * kMoveSpeed};

        world.ForEach<Crystal>([&](Entity, Crystal& crystal) {
            const float dx = transform->position.x - crystal.x;
            const float dy = transform->position.y - crystal.y;
            if (!crystal.collected && dx * dx + dy * dy <= kPickupRadiusSquared) {
                crystal.collected = true;
                ++progress->collected;
            }
        });
        if (progress->collected == progress->total && mSwitchActivated) {
            world.ForEach<ExitPortal>([&](Entity entity, ExitPortal&) {
                const auto* portal = world.GetComponent<Transform2D>(entity);
                if (!portal) return;
                const float dx = transform->position.x - portal->position.x;
                const float dy = transform->position.y - portal->position.y;
                if (dx * dx + dy * dy <= kPickupRadiusSquared)
                    progress->won = true;
            });
        }
        if (progress->won) body->velocity = {};
    }

    bool exited = false;
    Entity player;
    Entity crate;
    Entity pressureSwitch;
    Entity gate;
    bool IsSwitchActivated() const { return mSwitchActivated; }

    void OnExit(World& world) override {
        world.GetEventBus().Unsubscribe(
            StonePotatoes::ECS::EventType<
                StonePotatoes::Physics::PhysicsContactEvent>(), mContactHandler);
        exited = true;
    }

private:
    StonePotatoes::ECS::EventBus::HandlerID mContactHandler = 0;
    bool mSwitchActivated = false;

    static void AddWall(World& world, Entity entity, Transform2D transform,
                        BoxCollider2D collider) {
        RigidBody2D body;
        body.inverseMass = 0.0f;
        world.AddComponent(entity, transform);
        world.AddComponent(entity, body);
        world.AddComponent(entity, collider);
    }

    static void AddWall(World& world, Transform2D transform,
                        BoxCollider2D collider) {
        const Entity wall = world.CreateEntity();
        AddWall(world, wall, transform, collider);
    }
};

bool RunSmoke() {
    StonePotatoes::API::Runtime runtime;
    runtime.GetWorld().GetSystemScheduler().RegisterSystem(
        std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
    if (!runtime.SetFixedStep(0.1f, 4)) return false;
    auto scene = std::make_unique<CollectScene>();
    auto* sceneView = scene.get();
    if (!runtime.SetScene(std::move(scene)) || !runtime.Start()) return false;

    auto* input = runtime.GetWorld().GetResourceManager().Get<GameInput>();
    auto* progress = runtime.GetWorld().GetResourceManager().Get<GameProgress>();
    if (!input || !progress) return false;
    auto* playerBody = runtime.GetWorld().GetComponent<RigidBody2D>(sceneView->player);
    auto* playerTransform = runtime.GetWorld().GetComponent<Transform2D>(sceneView->player);
    if (playerBody && playerTransform) {
        playerTransform->position = {8.0f, 3.0f};
        runtime.Update(0.1f);
    }
    const bool missingCrystalsRejected = !progress->won;
    if (playerBody && playerTransform) {
        playerTransform->position = {-8.0f, 0.0f};
        playerBody->velocity = {};
    }
    input->x = 1.0f;
    for (int leg = 0; leg < kPickupCount; ++leg) {
        for (int frame = 0; frame < 10; ++frame) runtime.Update(0.1f);
    }
    const auto* player = runtime.GetWorld().GetComponent<Transform2D>(sceneView->player);
    const bool gateBlocksExit = progress->collected == kPickupCount && player &&
        player->position.x >= 5.2f && player->position.x <= 5.5f && !progress->won;
    if (playerBody && playerTransform) {
        playerBody->velocity = {};
        playerTransform->position = {8.0f, 3.0f};
    }
    input->x = 0.0f;
    runtime.Update(0.1f);
    const bool closedGateRejected = !progress->won;
    auto* crateTransform = runtime.GetWorld().GetComponent<Transform2D>(sceneView->crate);
    if (playerBody && playerTransform) {
        playerBody->velocity = {};
        playerTransform->position = {-2.0f, 3.0f};
    }
    input->x = 1.0f;
    for (int frame = 0; frame < 40; ++frame) runtime.Update(0.1f);
    const bool crateMoved = crateTransform && crateTransform->position.x > 0.5f;
    const auto* gateTransform = runtime.GetWorld().GetComponent<Transform2D>(sceneView->gate);
    const bool switchOpenedGate = sceneView->IsSwitchActivated() &&
        gateTransform && gateTransform->position.y > 10.0f;
    if (playerBody && playerTransform) {
        playerBody->velocity = {};
        playerTransform->position = {-8.0f, 0.0f};
    }
    input->x = 1.0f;
    for (int frame = 0; frame < 100; ++frame) runtime.Update(0.1f);
    const bool boundaryHeld = player && player->position.x <= 9.56f &&
        player->position.x >= 9.0f;
    if (playerBody && playerTransform) {
        playerBody->velocity = {};
        playerTransform->position = {8.0f, 3.0f};
    }
    input->x = 0.0f;
    runtime.Update(0.1f);
    const bool exitWins = progress->won;
    input->restart = true;
    runtime.Update(0.1f);
    const bool restartClearsWin = !progress->won && progress->collected == 0;
    input->x = 0.0f;
    int availableCrystals = 0;
    runtime.GetWorld().ForEach<Crystal>([&](Entity, Crystal& crystal) {
        if (!crystal.collected) ++availableCrystals;
    });
    const bool restartWorked = progress->collected == 0 &&
        availableCrystals == kPickupCount && player &&
        std::fabs(player->position.x + 8.0f) < 0.001f;
    runtime.Stop();
    const bool crateReset = crateTransform &&
        std::fabs(crateTransform->position.x) < 0.001f &&
        std::fabs(crateTransform->position.y - 3.0f) < 0.001f;
    const bool mechanismReset = !sceneView->IsSwitchActivated() &&
        gateTransform && std::fabs(gateTransform->position.y) < 0.001f;
    if (!missingCrystalsRejected || !gateBlocksExit || !closedGateRejected ||
        !boundaryHeld || !crateMoved || !switchOpenedGate ||
        !exitWins || !restartClearsWin ||
        !crateReset || !mechanismReset ||
        !restartWorked || !sceneView->exited) {
        std::fprintf(stderr,
            "game slice smoke failed: missing_crystals_rejected=%d gate_blocks=%d closed_gate_rejected=%d boundary=%d crate=%d switch_gate=%d exit_wins=%d restart_clears_win=%d crate_reset=%d mechanism_reset=%d restart=%d exit=%d collected=%d/%d crystals=%d player_x=%.3f\n",
            missingCrystalsRejected, gateBlocksExit, closedGateRejected,
            boundaryHeld, crateMoved, switchOpenedGate,
            exitWins, restartClearsWin,
            crateReset, mechanismReset, restartWorked,
            sceneView->exited, progress->collected,
            progress->total, availableCrystals,
            player ? player->position.x : 0.0f);
        return false;
    }
    std::printf("game_slice_smoke collected=%d/%d restart=ok scene_exit=ok\n",
        kPickupCount, progress->total);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--smoke")
        return RunSmoke() ? 0 : 1;
    if (argc > 1) {
        std::fprintf(stderr, "usage: StonePotatoesGameSliceDemo [--smoke]\n");
        return 2;
    }

    if (!StonePotatoes::Platform::Initialize()) return 1;
    StonePotatoes::Rendering::Renderer renderer;
    if (!renderer.Initialize({1280, 720, "StonePotatoes | Crystal Run"})) {
        StonePotatoes::Platform::Shutdown();
        return 1;
    }

    StonePotatoes::API::Runtime runtime;
    runtime.GetWorld().GetSystemScheduler().RegisterSystem(
        std::make_unique<Physics2DSystem>(StonePotatoes::Math::Vec2{}));
    auto scene = std::make_unique<CollectScene>();
    auto* sceneView = scene.get();
    if (!runtime.SetFixedStep(1.0f / 60.0f, 8) ||
        !runtime.SetScene(std::move(scene)) || !runtime.Start()) {
        renderer.Shutdown();
        StonePotatoes::Platform::Shutdown();
        return 1;
    }
    renderer.SetView(0.0f, 0.0f, 0.1f);
    auto previousFrame = std::chrono::steady_clock::now();
    while (!renderer.ShouldClose()) {
        renderer.BeginFrame();
        const auto now = std::chrono::steady_clock::now();
        const float deltaTime = std::clamp(
            std::chrono::duration<float>(now - previousFrame).count(),
            0.0f, 0.1f);
        previousFrame = now;

        auto* input = runtime.GetWorld().GetResourceManager().Get<GameInput>();
        input->x = (ImGui::IsKeyDown(ImGuiKey_D) ? 1.0f : 0.0f) -
                   (ImGui::IsKeyDown(ImGuiKey_A) ? 1.0f : 0.0f);
        input->y = (ImGui::IsKeyDown(ImGuiKey_W) ? 1.0f : 0.0f) -
                   (ImGui::IsKeyDown(ImGuiKey_S) ? 1.0f : 0.0f);
        input->restart = input->restart || ImGui::IsKeyPressed(ImGuiKey_R);
        runtime.Update(deltaTime);

        runtime.GetWorld().ForEach<Player>([&](Entity entity, Player&) {
            const auto* transform = runtime.GetWorld().GetComponent<Transform2D>(entity);
            if (transform)
                renderer.DrawPoint(transform->position.x, transform->position.y,
                                   2.4f, {0.25f, 0.7f, 1.0f});
        });
        runtime.GetWorld().ForEach<Crystal>([&](Entity, Crystal& crystal) {
            if (!crystal.collected)
                renderer.DrawPoint(crystal.x, crystal.y, 1.8f,
                                   {1.0f, 0.75f, 0.15f});
        });
        runtime.GetWorld().ForEach<Crate>([&](Entity entity, Crate&) {
            const auto* transform = runtime.GetWorld().GetComponent<Transform2D>(entity);
            if (transform)
                renderer.DrawPoint(transform->position.x, transform->position.y,
                                   2.6f, {0.85f, 0.35f, 0.95f});
        });
        runtime.GetWorld().ForEach<PressureSwitch>([&](Entity, PressureSwitch&) {
            renderer.DrawPoint(3.0f, 3.0f, 1.7f,
                sceneView->IsSwitchActivated()
                    ? glm::vec3{0.2f, 1.0f, 0.35f}
                    : glm::vec3{1.0f, 0.25f, 0.2f});
        });
        const auto* progress =
            runtime.GetWorld().GetResourceManager().Get<GameProgress>();
        if (!sceneView->IsSwitchActivated()) {
            for (float y = -6.0f; y <= 6.0f; y += 1.5f)
                renderer.DrawPoint(6.0f, y, 1.8f, {0.65f, 0.7f, 0.8f});
        }
        runtime.GetWorld().ForEach<ExitPortal>([&](Entity entity, ExitPortal&) {
            const auto* portal = runtime.GetWorld().GetComponent<Transform2D>(entity);
            if (portal) renderer.DrawPoint(portal->position.x, portal->position.y,
                2.2f, progress && progress->won
                    ? glm::vec3{0.2f, 1.0f, 0.35f}
                    : glm::vec3{0.25f, 0.75f, 1.0f});
        });

        renderer.BeginImGui();
        ImGui::Begin("Crystal Run");
        ImGui::Text("Crystals: %d / %d", progress->collected, progress->total);
        ImGui::Text("WASD: move    R: restart");
        ImGui::Text("Collect crystals, open the gate, then reach the portal.");
        ImGui::Text("Gate: %s", sceneView->IsSwitchActivated() ? "open" : "closed");
        ImGui::TextWrapped(progress->won
            ? "Level complete! Press R to play again."
            : progress->collected < progress->total
                ? "Objective 1/3: collect all three crystals."
                : !sceneView->IsSwitchActivated()
                    ? "Objective 2/3: push the crate onto the red switch."
                    : "Objective 3/3: reach the blue portal beyond the gate.");
        ImGui::End();
        renderer.EndImGui();
        renderer.EndFrame();
    }

    runtime.Stop();
    renderer.Shutdown();
    StonePotatoes::Platform::Shutdown();
    return 0;
}
