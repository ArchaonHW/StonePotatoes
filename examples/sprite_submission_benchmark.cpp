#include "core/platform/Platform.h"
#include "rendering/Renderer.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;

struct Options {
    std::uint32_t sprites = 1000;
    std::uint32_t frames = 180;
};

bool ParsePositive(std::string_view arg, std::string_view prefix,
                   std::uint32_t& value) {
    if (!arg.starts_with(prefix)) return false;
    const std::string text(arg.substr(prefix.size()));
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text.c_str(), &end, 10);
    if (!end || *end != '\0' || parsed == 0 || parsed > 1'000'000)
        return false;
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool ParseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help") {
            std::puts("Usage: StonePotatoesSpriteSubmissionBenchmark "
                      "[--sprites=N] [--frames=N]\n"
                      "Defaults: --sprites=1000 --frames=180");
            return false;
        }
        if (ParsePositive(arg, "--sprites=", options.sprites) ||
            ParsePositive(arg, "--frames=", options.frames))
            continue;
        std::fprintf(stderr, "Invalid argument: %s\n", argv[i]);
        return false;
    }
    return true;
}

double Milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!ParseOptions(argc, argv, options))
        return argc > 1 && std::string_view(argv[1]) == "--help" ? 0 : 2;
    if (!StonePotatoes::Platform::Initialize()) {
        std::fputs("Platform initialization failed\n", stderr);
        return 1;
    }

    StonePotatoes::Rendering::Renderer renderer;
    if (!renderer.Initialize({1280, 720, "StonePotatoes Sprite Benchmark"})) {
        std::fputs("Renderer initialization failed\n", stderr);
        StonePotatoes::Platform::Shutdown();
        return 1;
    }
    constexpr std::array<std::uint8_t, 16> pixel{
        220, 235, 255, 255, 220, 235, 255, 255,
        220, 235, 255, 255, 220, 235, 255, 255};
    const auto texture = renderer.CreateTexture2D(2, 2, pixel);
    if (texture == StonePotatoes::Rendering::Renderer::InvalidTexture2D) {
        std::fputs("Atlas texture creation failed\n", stderr);
        renderer.Shutdown();
        StonePotatoes::Platform::Shutdown();
        return 1;
    }

    std::vector<double> queueMilliseconds;
    std::vector<double> frameMilliseconds;
    queueMilliseconds.reserve(options.frames);
    frameMilliseconds.reserve(options.frames);
    std::uint64_t vertices = 0;
    std::uint64_t indices = 0;
    std::uint64_t drawCommands = 0;
    std::uint64_t visibleSprites = 0;
    std::uint32_t completedFrames = 0;
    bool succeeded = true;

    while (!renderer.ShouldClose() && completedFrames < options.frames) {
        const auto frameStart = Clock::now();
        renderer.BeginFrame();
        const auto queueStart = Clock::now();
        const std::uint32_t columns = 64;
        for (std::uint32_t i = 0; i < options.sprites; ++i) {
            const float column = static_cast<float>(i % columns);
            const float row = static_cast<float>(i / columns);
            const float x = -9.8f + column * 0.31f;
            const float y = 5.2f - row * 0.31f;
            const float tint = 0.65f + 0.35f *
                static_cast<float>((i * 37u) % 101u) / 100.0f;
            renderer.DrawSprite2D(texture, {x, y}, {0.28f, 0.28f},
                                  {0, 0, 1, 1}, 0.0f,
                                  {tint, 0.85f, 1.0f, 1.0f},
                                  static_cast<int>(i % 4));
        }
        const auto queueEnd = Clock::now();
        succeeded = renderer.EndFrame();
        if (!succeeded) break;

        if (completedFrames == options.frames - 1) {
            const ImDrawData* data = ImGui::GetDrawData();
            if (data) {
                for (int list = 0; list < data->CmdListsCount; ++list) {
                    const ImDrawList* drawList = data->CmdLists[list];
                    vertices += static_cast<std::uint64_t>(drawList->VtxBuffer.Size);
                    indices += static_cast<std::uint64_t>(drawList->IdxBuffer.Size);
                    drawCommands += static_cast<std::uint64_t>(
                        drawList->CmdBuffer.Size);
                }
                visibleSprites = vertices / 4;
            }
        }
        const auto frameEnd = Clock::now();
        if (completedFrames >= 10) {
            queueMilliseconds.push_back(Milliseconds(queueEnd - queueStart));
            frameMilliseconds.push_back(Milliseconds(frameEnd - frameStart));
        }
        ++completedFrames;
    }

    renderer.DestroyTexture2D(texture);
    renderer.Shutdown();
    StonePotatoes::Platform::Shutdown();
    if (!succeeded) {
        std::fputs("Frame presentation failed\n", stderr);
        return 1;
    }
    if (completedFrames != options.frames) {
        std::fprintf(stderr, "Window closed after %u of %u frames\n",
                     completedFrames, options.frames);
        return 1;
    }
    if (queueMilliseconds.empty() || frameMilliseconds.empty()) {
        std::fputs("Use at least 11 frames to collect timings\n", stderr);
        return 2;
    }

    const auto percentile = [](std::vector<double> values, double p) {
        std::sort(values.begin(), values.end());
        const auto index = static_cast<std::size_t>(
            p * static_cast<double>(values.size() - 1));
        return values[index];
    };
    std::printf("sprites=%u frames=%u warmup=10\n", options.sprites,
                completedFrames);
    std::printf("draw_data visible_sprites=%llu vertices=%llu indices=%llu commands=%llu\n",
        static_cast<unsigned long long>(visibleSprites),
        static_cast<unsigned long long>(vertices),
        static_cast<unsigned long long>(indices),
        static_cast<unsigned long long>(drawCommands));
    std::printf("queue_ms p50=%.3f p95=%.3f\n",
        percentile(queueMilliseconds, 0.50),
        percentile(queueMilliseconds, 0.95));
    std::printf("frame_ms p50=%.3f p95=%.3f (includes presentation/vsync)\n",
        percentile(frameMilliseconds, 0.50),
        percentile(frameMilliseconds, 0.95));
    return 0;
}
