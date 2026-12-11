// A small playable vertical slice that runs through the public Runtime API.

#include "api/cpp/StonePotatoes.h"
#include "core/platform/Platform.h"
#include "game/Scene.h"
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

constexpr float kMoveSpeed = 5.0f;
constexpr float kPickupRadiusSquared = 0.7f * 0.7f;
constexpr int kPickupCount = 3;

struct Player {
    float x = -8.0f;
    float y = 0.0f;
};

struct Crystal {
    float x = 0.0f;
    float y = 0.0f;
    bool collected = false;
};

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
        world.GetResourceManager().Insert<GameInput>();
        world.GetResourceManager().Insert<GameProgress>();

        player = world.CreateEntity();
        world.AddComponent(player, Player{});
        constexpr float crystalPositions[kPickupCount][2] = {
            {-5.0f, 0.0f}, {0.0f, 0.0f}, {5.0f, 0.0f}};
        for (const auto& position : crystalPositions) {
            const Entity crystal = world.CreateEntity();
            world.AddComponent(crystal,
                Crystal{position[0], position[1], false});
        }
    }

    void Update(World& world, float deltaTime) override {
        auto* input = world.GetResourceManager().Get<GameInput>();
        auto* progress = world.GetResourceManager().Get<GameProgress>();
        auto* playerState = world.GetComponent<Player>(player);
        if (!input || !progress || !playerState) return;

        const bool restartRequested = input->restart;
        input->restart = false;
        if (restartRequested) {
            playerState->x = -8.0f;
            playerState->y = 0.0f;
            progress->collected = 0;
            world.ForEach<Crystal>([](Entity, Crystal& crystal) {
                crystal.collected = false;
            });
        }

        if (progress->collected >= progress->total) return;
        float moveX = input->x;
        float moveY = input->y;
        const float magnitude = std::sqrt(moveX * moveX + moveY * moveY);
        if (magnitude > 1.0f) {
            moveX /= magnitude;
            moveY /= magnitude;
        }
        playerState->x = std::clamp(
            playerState->x + moveX * kMoveSpeed * deltaTime, -10.0f, 10.0f);
        playerState->y = std::clamp(
            playerState->y + moveY * kMoveSpeed * deltaTime, -8.0f, 8.0f);

        world.ForEach<Crystal>([&](Entity, Crystal& crystal) {
            const float dx = playerState->x - crystal.x;
            const float dy = playerState->y - crystal.y;
            if (!crystal.collected && dx * dx + dy * dy <= kPickupRadiusSquared) {
                crystal.collected = true;
                ++progress->collected;
            }
        });
    }

    bool exited = false;
    Entity player;

    void OnExit(World&) override { exited = true; }
};

bool RunSmoke() {
    StonePotatoes::API::Runtime runtime;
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
    const auto* player = runtime.GetWorld().GetComponent<Player>(sceneView->player);
    const bool reachedGoal = progress->collected == kPickupCount && player &&
        std::fabs(player->x - 5.0f) < 0.001f;
    input->x = 0.0f;
    input->restart = true;
    runtime.Update(0.1f);
    int availableCrystals = 0;
    runtime.GetWorld().ForEach<Crystal>([&](Entity, Crystal& crystal) {
        if (!crystal.collected) ++availableCrystals;
    });
    const bool restartWorked = progress->collected == 0 &&
        availableCrystals == kPickupCount && player &&
        std::fabs(player->x + 8.0f) < 0.001f;
    runtime.Stop();
    if (!reachedGoal || !restartWorked || !sceneView->exited) {
        std::fprintf(stderr,
            "game slice smoke failed: goal=%d restart=%d exit=%d collected=%d/%d crystals=%d player_x=%.3f\n",
            reachedGoal, restartWorked, sceneView->exited, progress->collected,
            progress->total, availableCrystals, player ? player->x : 0.0f);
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

        runtime.GetWorld().ForEach<Player>([&](Entity, Player& player) {
            renderer.DrawPoint(player.x, player.y, 2.4f,
                               {0.25f, 0.7f, 1.0f});
        });
        runtime.GetWorld().ForEach<Crystal>([&](Entity, Crystal& crystal) {
            if (!crystal.collected)
                renderer.DrawPoint(crystal.x, crystal.y, 1.8f,
                                   {1.0f, 0.75f, 0.15f});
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
