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

struct GameInput {
    float x = 0.0f;
    float y = 0.0f;
    bool restart = false;
};

struct GameProgress {
    int collected = 0;
    int total = kPickupCount;
};

class CollectScene final : public StonePotatoes::Game::Scene {
public:
    void OnEnter(World& world) override {
        world.RegisterComponent<Player>("GameSlicePlayer");
        world.RegisterComponent<Crystal>("GameSliceCrystal");
        world.RegisterComponent<Crate>("GameSliceCrate");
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
            progress->collected = 0;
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
    }

    bool exited = false;
    Entity player;
    Entity crate;

    void OnExit(World&) override { exited = true; }

private:
    static void AddWall(World& world, Transform2D transform,
                        BoxCollider2D collider) {
        const Entity wall = world.CreateEntity();
        RigidBody2D body;
        body.inverseMass = 0.0f;
        world.AddComponent(wall, transform);
        world.AddComponent(wall, body);
        world.AddComponent(wall, collider);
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
    input->x = 1.0f;
    for (int leg = 0; leg < kPickupCount; ++leg) {
        for (int frame = 0; frame < 10; ++frame) runtime.Update(0.1f);
    }
    const auto* player = runtime.GetWorld().GetComponent<Transform2D>(sceneView->player);
    const bool reachedGoal = progress->collected == kPickupCount && player &&
        std::fabs(player->position.x - 7.0f) <= 0.7f;
    input->x = 1.0f;
    for (int frame = 0; frame < 100; ++frame) runtime.Update(0.1f);
    const bool boundaryHeld = player && player->position.x <= 9.56f &&
        player->position.x >= 9.0f;
    input->x = 0.0f;

    auto* playerBody = runtime.GetWorld().GetComponent<RigidBody2D>(sceneView->player);
    auto* playerTransform = runtime.GetWorld().GetComponent<Transform2D>(sceneView->player);
    auto* crateTransform = runtime.GetWorld().GetComponent<Transform2D>(sceneView->crate);
    if (playerBody && playerTransform) {
        playerBody->velocity = {};
        playerTransform->position = {-2.0f, 3.0f};
    }
    input->x = 1.0f;
    for (int frame = 0; frame < 20; ++frame) runtime.Update(0.1f);
    const bool crateMoved = crateTransform && crateTransform->position.x > 0.5f;

    input->x = 0.0f;
    input->restart = true;
    runtime.Update(0.1f);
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
    if (!reachedGoal || !boundaryHeld || !crateMoved || !crateReset ||
        !restartWorked || !sceneView->exited) {
        std::fprintf(stderr,
            "game slice smoke failed: goal=%d boundary=%d crate=%d crate_reset=%d restart=%d exit=%d collected=%d/%d crystals=%d player_x=%.3f\n",
            reachedGoal, boundaryHeld, crateMoved, crateReset, restartWorked,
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

        const auto* progress =
            runtime.GetWorld().GetResourceManager().Get<GameProgress>();
        renderer.BeginImGui();
        ImGui::Begin("Crystal Run");
        ImGui::Text("Crystals: %d / %d", progress->collected, progress->total);
        ImGui::Text("WASD: move    R: restart");
        ImGui::TextWrapped(progress->collected == progress->total
            ? "All crystals collected! Press R to play again."
            : "Collect all three crystals to finish the level.");
        ImGui::End();
        renderer.EndImGui();
        renderer.EndFrame();
    }

    runtime.Stop();
    renderer.Shutdown();
    StonePotatoes::Platform::Shutdown();
    return 0;
}
