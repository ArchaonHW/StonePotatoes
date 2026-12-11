#include "core/platform/Platform.h"
#include "rendering/Renderer.h"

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
using StonePotatoes::Rendering::Renderer;

struct Options { std::uint32_t instances = 500, frames = 120; };

bool ParsePositive(std::string_view arg, std::string_view prefix,
                   std::uint32_t& value) {
    if (!arg.starts_with(prefix)) return false;
    const std::string text(arg.substr(prefix.size()));
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text.c_str(), &end, 10);
    if (!end || *end != '\0' || parsed == 0 || parsed > 20'000) return false;
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool ParseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help") {
            std::puts("Usage: StonePotatoesIndexedMeshSubmissionBenchmark "
                      "[--instances=N] [--frames=N]\n"
                      "Frames are measured per mode; modes alternate. "
                      "Defaults: --instances=500 --frames=120");
            return false;
        }
        if (ParsePositive(arg, "--instances=", options.instances) ||
            ParsePositive(arg, "--frames=", options.frames)) continue;
        std::fprintf(stderr, "Invalid argument: %s\n", argv[i]);
        return false;
    }
    if (options.frames < 11) {
        std::fputs("--frames must be at least 11 (10 warm-up frames per mode)\n",
                   stderr);
        return false;
    }
    return true;
}

double Milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}

double Percentile(std::vector<double> values, double p) {
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(
        p * static_cast<double>(values.size() - 1));
    return values[index];
}

glm::mat4 InstanceTransform(std::uint32_t index) {
    constexpr std::uint32_t columns = 32;
    const float x = (static_cast<float>(index % columns) - 15.5f) * 0.78f;
    const float y = (7.5f - static_cast<float>(index / columns)) * 0.78f;
    glm::mat4 transform(1.0f);
    transform[3] = {x, y, 0.0f, 1.0f};
    return transform;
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
    Renderer renderer;
    if (!renderer.Initialize({1280, 720, "StonePotatoes Indexed Mesh Benchmark"})) {
        std::fputs("Renderer initialization failed\n", stderr);
        StonePotatoes::Platform::Shutdown();
        return 1;
    }
    renderer.SetCamera3D({0.0f, 0.0f, 28.0f}, {0.0f, 0.0f, 0.0f});

    constexpr std::array<glm::vec3, 4> vertices{{
        {-0.32f, -0.32f, 0.0f}, {0.32f, -0.32f, 0.0f},
        {0.32f, 0.32f, 0.0f}, {-0.32f, 0.32f, 0.0f}}};
    constexpr std::array<std::uint32_t, 6> indices{{0, 1, 2, 2, 3, 0}};
    const auto retainedMesh = renderer.CreateIndexedMesh3D(vertices, indices);
    if (retainedMesh == Renderer::InvalidIndexedMesh3D) {
        std::fputs("Failed to create retained mesh\n", stderr);
        renderer.Shutdown();
        StonePotatoes::Platform::Shutdown();
        return 1;
    }

    std::array<std::vector<double>, 2> queueMs, frameMs;
    for (auto& v : queueMs) v.reserve(options.frames - 10);
    for (auto& v : frameMs) v.reserve(options.frames - 10);
    std::array<std::uint32_t, 2> modeFrames{};
    std::uint32_t totalFrames = 0;
    bool succeeded = true;
    const std::uint64_t payloadBytes = vertices.size() * sizeof(glm::vec3) +
                                       indices.size() * sizeof(std::uint32_t);
    // Mirrors Vulkan's packed position+normal MeshVertex plus uint32 indices.
    const std::uint64_t vulkanUploadBytes =
        vertices.size() * sizeof(glm::vec3) * 2 +
        indices.size() * sizeof(std::uint32_t);

    while (!renderer.ShouldClose() &&
           (modeFrames[0] < options.frames || modeFrames[1] < options.frames)) {
        const std::uint32_t mode = totalFrames % 2;
        if (modeFrames[mode] >= options.frames) { ++totalFrames; continue; }
        const auto frameStart = Clock::now();
        renderer.BeginFrame();
        const auto queueStart = Clock::now();
        for (std::uint32_t i = 0; i < options.instances; ++i) {
            const glm::mat4 transform = InstanceTransform(i);
            const glm::vec3 color{
                0.25f + 0.7f * static_cast<float>((i * 17u) % 97u) / 96.0f,
                0.35f + 0.6f * static_cast<float>((i * 31u) % 89u) / 88.0f,
                0.55f + 0.4f * static_cast<float>((i * 47u) % 83u) / 82.0f};
            if (mode == 0)
                renderer.DrawIndexedMesh3D(vertices, indices, color, transform);
            else
                renderer.DrawIndexedMesh3D(retainedMesh, color, transform);
        }
        const auto queueEnd = Clock::now();
        succeeded = renderer.EndFrame();
        if (!succeeded) break;
        const auto frameEnd = Clock::now();
        if (modeFrames[mode] >= 10) {
            queueMs[mode].push_back(Milliseconds(queueEnd - queueStart));
            frameMs[mode].push_back(Milliseconds(frameEnd - frameStart));
        }
        ++modeFrames[mode];
        ++totalFrames;
    }
    const char* backend = renderer.GetVulkanContext() ? "Vulkan" : "CPU fallback";
    renderer.DestroyIndexedMesh3D(retainedMesh);
    renderer.Shutdown();
    StonePotatoes::Platform::Shutdown();
    if (!succeeded) { std::fputs("Frame presentation failed\n", stderr); return 1; }
    if (modeFrames[0] != options.frames || modeFrames[1] != options.frames) {
        std::fprintf(stderr, "Window closed early: immediate=%u retained=%u\n",
                     modeFrames[0], modeFrames[1]);
        return 1;
    }

    std::printf("backend=%s instances=%u frames_per_mode=%u warmup=10\n",
                backend, options.instances, options.frames);
    std::printf("logical_draws_per_frame=%u api_payload_bytes_per_mesh=%llu "
                "estimated_vulkan_upload_bytes_immediate_per_frame=%llu "
                "estimated_vulkan_upload_bytes_retained_create=%llu\n",
                options.instances, static_cast<unsigned long long>(payloadBytes),
                static_cast<unsigned long long>(vulkanUploadBytes * options.instances),
                static_cast<unsigned long long>(vulkanUploadBytes));
    constexpr std::array<const char*, 2> names{"immediate", "retained"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        std::printf("%s queue_ms p50=%.3f p95=%.3f\n", names[i],
                    Percentile(queueMs[i], 0.50), Percentile(queueMs[i], 0.95));
        std::printf("%s frame_ms p50=%.3f p95=%.3f "
                    "(includes presentation/vsync)\n", names[i],
                    Percentile(frameMs[i], 0.50), Percentile(frameMs[i], 0.95));
    }
    return 0;
}
