#include "rendering/SpriteAnimation2D.h"
#include "rendering/Renderer2D.h"

#include <imgui.h>

#include <array>
#include <cstdint>
#include <cstdio>

using StonePotatoes::Rendering::SpriteAnimation2D;
using StonePotatoes::Rendering::SpriteAnimationFrame2D;
using StonePotatoes::Rendering::Detail::Renderer2D;

namespace {
int failures = 0;

void Check(bool condition, const char* name) {
    if (!condition) {
        std::fprintf(stderr, "[FAIL] %s\n", name);
        ++failures;
    }
}

} // namespace

int main() {
    {
        ImGui::CreateContext();
        Renderer2D renderer;
        constexpr std::array<std::uint8_t, 16> pixels{};
        const auto texture = renderer.CreateTexture(2, 2, pixels.data(),
                                                     pixels.size());
        Check(texture != 0, "create texture for viewport culling");
        Check(renderer.QueueSprite(texture, {0.0f, 0.0f}, {0.5f, 0.5f},
                                   {0, 0, 1, 1}, 0.0f, {1, 1, 1, 1}, 2),
              "queue visible sprite");
        Check(renderer.QueueSprite(texture, {4.0f, 0.0f}, {0.5f, 0.5f},
                                   {0, 0, 1, 1}, 0.0f, {1, 1, 1, 1}, 0),
              "queue right-offscreen sprite");
        Check(renderer.QueueSprite(texture, {-1.8f, 0.0f}, {0.5f, 0.5f},
                                   {0, 0, 1, 1}, 0.0f, {1, 1, 1, 1}, 1),
              "queue partially visible left-edge sprite");
        Check(renderer.QueueSprite(texture, {2.0f, 0.0f}, {0.5f, 0.5f},
                                   {0, 0, 1, 1}, 0.7853982f,
                                   {1, 1, 1, 1}, 3),
              "queue rotated partially visible edge sprite");
        Check(renderer.QueueSprite(texture, {0.0f, 3.0f}, {0.5f, 0.5f},
                                   {0, 0, 1, 1}, 0.0f, {1, 1, 1, 1}, 3),
              "queue top-offscreen sprite");
        const auto projected = renderer.ProjectSprites({1280.0f, 720.0f});
        Check(projected.size() == 3,
              "cull fully offscreen sprites and retain partial sprites");
        Check(projected.size() == 3 && projected[0].layer == 1 &&
                  projected[1].layer == 2 && projected[2].layer == 3,
              "viewport culling preserves layer order");
        renderer.ShutdownTextures();
        ImGui::DestroyContext();
    }

    const std::array<SpriteAnimationFrame2D, 3> frames{{
        {{0.0f, 0.0f, 0.25f, 1.0f}, 2},
        {{0.25f, 0.0f, 0.5f, 1.0f}, 1},
        {{0.5f, 0.0f, 0.75f, 1.0f}, 3},
    }};
    SpriteAnimation2D animation;
    Check(animation.Configure(frames), "configure valid atlas frames");
    Check(animation.FrameIndex() == 0, "starts at first frame");
    animation.Advance(1);
    Check(animation.FrameIndex() == 0, "duration holds current frame");
    animation.Advance(1);
    Check(animation.FrameIndex() == 1, "advances on exact duration");
    animation.Advance(4);
    Check(animation.FrameIndex() == 0, "large tick advance wraps loop");
    animation.Advance(6);
    Check(animation.FrameIndex() == 0, "whole cycle leaves phase unchanged");

    Check(animation.Configure(frames, SpriteAnimation2D::Playback::Once),
          "configure one-shot playback");
    animation.Advance(100);
    Check(animation.IsFinished(), "one-shot reports completion");
    Check(animation.FrameIndex() == 2, "one-shot holds final frame");
    animation.Reset();
    Check(!animation.IsFinished() && animation.FrameIndex() == 0,
          "reset restarts playback");

    const std::array<SpriteAnimationFrame2D, 1> zeroDuration{{
        {{0.0f, 0.0f, 1.0f, 1.0f}, 0},
    }};
    Check(!animation.Configure(zeroDuration), "rejects zero duration");
    Check(animation.IsValid(), "invalid configuration preserves prior clip");

    return failures == 0 ? 0 : 1;
}
