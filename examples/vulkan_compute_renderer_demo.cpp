#include "core/platform/Platform.h"
#include "gpu/VulkanBackend.h"
#include "gpu/VulkanContext.h"
#include "rendering/Renderer.h"
#include "rendering/SpriteAnimation2D.h"

#include <imgui.h>

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string_view>

namespace {

constexpr uint32_t kElementCount = 64;

struct PushConstants {
    float alpha;
    uint32_t count;
};
static_assert(sizeof(PushConstants) == 8);

int RunDemo(uint32_t maxFrames) {
    using namespace StonePotatoes;

    auto context = std::make_shared<GPU::VulkanContext>();
    Rendering::Renderer renderer(context);
    if (!renderer.Initialize({1024, 640, "StonePotatoes Vulkan Compute + Renderer"})) {
        std::fprintf(stderr, "Renderer initialization failed\n");
        return 1;
    }
    std::printf("Presentation rendering mode: %s\n",
        renderer.GetVulkanContext()->SupportsDynamicRendering()
            ? "dynamic rendering" : "Vulkan render pass");
    if (!renderer.SetCamera3D({3.0f, 2.0f, 5.0f}, {0.0f, 0.0f, 0.0f})) {
        std::fprintf(stderr, "3D camera configuration failed\n");
        renderer.Shutdown();
        return 1;
    }

    // A 2x2 atlas demonstrates normalized UV selection and shared-texture
    // sprite batching through the same renderer backend.
    constexpr std::array<std::uint8_t, 4 * 4 * 4> atlasPixels{{
        240, 65, 55, 255, 240, 65, 55, 255, 45, 190, 110, 255, 45, 190, 110, 255,
        240, 65, 55, 255, 240, 65, 55, 255, 45, 190, 110, 255, 45, 190, 110, 255,
        55, 125, 235, 255, 55, 125, 235, 255, 245, 195, 55, 255, 245, 195, 55, 255,
        55, 125, 235, 255, 55, 125, 235, 255, 245, 195, 55, 255, 245, 195, 55, 255,
    }};
    const auto atlas = renderer.CreateTexture2D(4, 4, atlasPixels);
    if (atlas == Rendering::Renderer::InvalidTexture2D) {
        std::fprintf(stderr, "Failed to create sprite atlas\n");
        renderer.Shutdown();
        return 1;
    }
    const std::array<Rendering::SpriteAnimationFrame2D, 4> walkFrames{{
        {{0.0f, 0.0f, 0.5f, 0.5f}, 1},
        {{0.5f, 0.0f, 1.0f, 0.5f}, 1},
        {{0.5f, 0.5f, 1.0f, 1.0f}, 1},
        {{0.0f, 0.5f, 0.5f, 1.0f}, 1},
    }};
    Rendering::SpriteAnimation2D walkAnimation;
    if (!walkAnimation.Configure(walkFrames)) {
        std::fprintf(stderr, "Failed to configure sprite animation\n");
        renderer.DestroyTexture2D(atlas);
        renderer.Shutdown();
        return 1;
    }

    GPU::VulkanBackend compute(context);
    if (!compute.Initialize()) {
        std::fprintf(stderr, "Vulkan compute initialization failed: %s\n",
                     compute.LastError().c_str());
        return 1;
    }

    const auto renderContext = renderer.GetVulkanContext();
    const auto computeContext = compute.GetContext();
    if (!renderContext || !computeContext ||
        renderContext.get() != computeContext.get() ||
        renderContext->GetDevice() != computeContext->GetDevice()) {
        std::fprintf(stderr, "Renderer and compute do not share one VkDevice\n");
        return 1;
    }

    std::array<float, kElementCount> a{};
    std::array<float, kElementCount> b{};
    std::array<float, kElementCount> output{};
    for (uint32_t i = 0; i < kElementCount; ++i) {
        a[i] = static_cast<float>(i) * 0.1f;
        b[i] = 2.0f;
    }

    const auto bufferA = compute.CreateBuffer(sizeof(a));
    const auto bufferB = compute.CreateBuffer(sizeof(b));
    const auto bufferOutput = compute.CreateBuffer(sizeof(output));
    const auto kernel = compute.CreateKernelFromFile(
        SP_SHADER_DIR "/saxpy.spv", 3, sizeof(PushConstants));
    if (!bufferA.Valid() || !bufferB.Valid() || !bufferOutput.Valid() ||
        !kernel.Valid()) {
        std::fprintf(stderr, "Failed to create Vulkan compute resources: %s\n",
                     compute.LastError().c_str());
        return 1;
    }

    if (!compute.WriteBuffer(bufferA, a.data(), sizeof(a)) ||
        !compute.WriteBuffer(bufferB, b.data(), sizeof(b))) {
        std::fprintf(stderr, "Failed to upload compute inputs: %s\n",
                     compute.LastError().c_str());
        return 1;
    }
    const PushConstants constants{3.0f, kElementCount};
    const auto dispatch = compute.Dispatch(
        kernel, {bufferA, bufferB, bufferOutput}, 1, 1, 1, &constants,
        sizeof(constants));
    if (!dispatch.ok ||
        !compute.ReadBuffer(bufferOutput, output.data(), sizeof(output))) {
        std::fprintf(stderr, "Vulkan compute dispatch/read failed: %s\n",
                     compute.LastError().c_str());
        return 1;
    }
    for (uint32_t i = 0; i < kElementCount; ++i) {
        const float expected = constants.alpha * a[i] + b[i];
        if (std::abs(output[i] - expected) > 1.0e-5f) {
            std::fprintf(stderr,
                         "Compute result mismatch at %u: got %.6f, expected %.6f\n",
                         i, output[i], expected);
            return 1;
        }
    }

    std::printf("Shared VkDevice verified; SAXPY validated %u values (%.3f ms GPU, %.3f ms wall).\n",
                kElementCount, dispatch.gpuMs, dispatch.wallMs);
    renderer.SetPbrLighting3D({-0.4f, 0.8f, 1.0f}, {1.2f, 1.2f, 1.2f},
                              {0.04f, 0.04f, 0.04f});
    constexpr glm::vec3 nearQuad[] = {
        {1.2f, -0.2f, 0.8f}, {2.0f, -0.2f, 0.8f},
        {2.0f, 0.6f, 0.8f}, {1.2f, 0.6f, 0.8f}};
    constexpr std::uint32_t quadIndices[]{0, 1, 2, 2, 3, 0};
    constexpr glm::vec3 pbrQuad[] = {
        {-0.3f, -0.3f, 0.0f}, {0.3f, -0.3f, 0.0f},
        {0.3f, 0.3f, 0.0f}, {-0.3f, 0.3f, 0.0f}};
    constexpr glm::vec3 pbrNormals[] = {
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}};
    const auto depthMesh = renderer.CreateIndexedMesh3D(nearQuad, quadIndices);
    const auto materialMesh = renderer.CreateIndexedPbrMesh3D(
        pbrQuad, pbrNormals, quadIndices);
    if (depthMesh == Rendering::Renderer::InvalidIndexedMesh3D ||
        materialMesh == Rendering::Renderer::InvalidIndexedMesh3D) {
        std::fprintf(stderr, "Failed to create indexed mesh resources\n");
        if (depthMesh) renderer.DestroyIndexedMesh3D(depthMesh);
        if (materialMesh) renderer.DestroyIndexedMesh3D(materialMesh);
        renderer.DestroyTexture2D(atlas);
        compute.Shutdown();
        renderer.Shutdown();
        return 1;
    }
    glm::mat4 farTransform(1.0f);
    farTransform[3].z = -0.8f;
    const auto makeTransform = [](float x, float y, float z,
                                  float angle, float scaleX, float scaleY) {
        glm::mat4 transform(1.0f);
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);
        transform[0] = {cosine * scaleX, sine * scaleX, 0.0f, 0.0f};
        transform[1] = {-sine * scaleY, cosine * scaleY, 0.0f, 0.0f};
        transform[3] = {x, y, z, 1.0f};
        return transform;
    };
    const glm::mat4 copperTransform = makeTransform(2.45f, -0.85f,
        0.8f, 0.24f, 0.95f, 0.7f);
    const glm::mat4 dielectricTransform = makeTransform(3.3f, -0.85f,
        0.8f, -0.18f, 0.75f, 1.0f);
    uint32_t renderedFrames = 0;
    while (!renderer.ShouldClose() &&
           (maxFrames == 0 || renderedFrames < maxFrames)) {
        renderer.BeginFrame();
        // The tetrahedron exercises the CPU triangle/PBR path. The retained
        // indexed resources below reuse GPU geometry across frames and instances.
        renderer.DrawPbrTriangle3D({-0.8f, -0.6f, 0.5f},
                                   {0.8f, -0.6f, 0.5f},
                                   {0.0f, 0.8f, 0.5f},
                                   {{0.95f, 0.25f, 0.12f}, 0.55f, 0.28f});
        renderer.DrawTriangle3D({-0.8f, -0.6f, 0.5f},
                                {0.0f, 0.0f, -0.8f},
                                {0.0f, 0.8f, 0.5f},
                                {0.15f, 0.7f, 0.9f});
        renderer.DrawTriangle3D({0.8f, -0.6f, 0.5f},
                                {0.0f, 0.8f, 0.5f},
                                {0.0f, 0.0f, -0.8f},
                                {0.3f, 0.8f, 0.25f});
        renderer.DrawTriangle3D({0.8f, -0.6f, 0.5f},
                                {0.0f, 0.0f, -0.8f},
                                {-0.8f, -0.6f, 0.5f},
                                {0.9f, 0.72f, 0.12f});
        // Submit the near face first and the farther one second. The depth
        // attachment must preserve the near instance despite reusing the same mesh.
        renderer.DrawIndexedMesh3D(depthMesh, {0.95f, 0.12f, 0.08f});
        renderer.DrawIndexedMesh3D(depthMesh, {0.1f, 0.2f, 0.95f}, farTransform);
        renderer.DrawIndexedPbrMesh3D(materialMesh,
            {{0.9f, 0.28f, 0.08f}, 0.85f, 0.24f}, copperTransform);
        renderer.DrawIndexedPbrMesh3D(materialMesh,
            {{0.12f, 0.3f, 0.9f}, 0.0f, 0.9f}, dielectricTransform);
        renderer.DrawSprite2D(atlas, {-1.35f, -0.9f}, {0.35f, 0.35f},
                              {0.0f, 0.0f, 0.5f, 0.5f}, 0.0f,
                              {1.0f, 1.0f, 1.0f, 1.0f}, 1);
        renderer.DrawSprite2D(atlas, {-0.95f, -0.9f}, {0.35f, 0.35f},
                              {0.5f, 0.0f, 1.0f, 0.5f}, 0.2f,
                              {1.0f, 1.0f, 1.0f, 1.0f}, 1);
        renderer.DrawSprite2D(atlas, {-1.35f, -1.3f}, {0.35f, 0.35f},
                              {0.0f, 0.5f, 0.5f, 1.0f}, 0.0f,
                              {1.0f, 1.0f, 1.0f, 1.0f}, 1);
        renderer.DrawSprite2D(atlas, {-0.95f, -1.3f}, {0.35f, 0.35f},
                              {0.5f, 0.5f, 1.0f, 1.0f}, -0.2f,
                              {1.0f, 1.0f, 1.0f, 1.0f}, 1);
        renderer.DrawSprite2D(atlas, {0.9f, -1.1f}, {0.45f, 0.45f},
                              walkAnimation.UVRect(), 0.0f,
                              {1.0f, 1.0f, 1.0f, 1.0f}, 1);
        for (uint32_t i = 0; i < kElementCount; ++i) {
            const float x = static_cast<float>(i % 8) * 0.20f - 0.10f;
            const float y = 0.70f - static_cast<float>(i / 8) * 0.19f;
            const float intensity = output[i] / 22.0f;
            renderer.DrawPoint(x, y, 0.8f,
                               {0.15f, intensity, 1.0f - intensity * 0.6f});
        }
        renderer.BeginImGui();
        ImGui::Text("Device: %s", compute.GetCaps().name.c_str());
        ImGui::Text("Shared VkDevice: verified");
        ImGui::Text("Indexed mesh: retained geometry + transformed instances");
        ImGui::Text("Indexed PBR: shared mesh, copper vs rough dielectric");
        ImGui::Text("SAXPY values checked: %u", kElementCount);
        ImGui::Text("GPU: %.3f ms | wall: %.3f ms", dispatch.gpuMs,
                    dispatch.wallMs);
        ImGui::Text("Close the window to exit.");
        renderer.EndImGui();
        if (!renderer.EndFrame()) {
            std::fprintf(stderr, "Renderer failed to present a frame\n");
            compute.Shutdown();
            renderer.Shutdown();
            return 1;
        }
        walkAnimation.Advance();
        ++renderedFrames;
    }

    compute.Shutdown();
    renderer.DestroyIndexedMesh3D(depthMesh);
    renderer.DestroyIndexedMesh3D(materialMesh);
    renderer.DestroyTexture2D(atlas);
    renderer.Shutdown();
    if (maxFrames != 0) {
        if (renderedFrames != maxFrames) {
            std::fprintf(stderr,
                         "Renderer stopped after %u of %u requested frames\n",
                         renderedFrames, maxFrames);
            return 1;
        }
        std::printf("Presented %u renderer frames; shutdown completed.\n",
                    renderedFrames);
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    uint32_t maxFrames = 0;
    if (argc == 3 && std::string_view(argv[1]) == "--frames") {
        const std::string_view value(argv[2]);
        const auto parsed = std::from_chars(
            value.data(), value.data() + value.size(), maxFrames);
        if (parsed.ec != std::errc{} ||
            parsed.ptr != value.data() + value.size() || maxFrames == 0) {
            std::fprintf(stderr, "Usage: %s [--frames positive-count]\n", argv[0]);
            return 2;
        }
    } else if (argc != 1) {
        std::fprintf(stderr, "Usage: %s [--frames positive-count]\n", argv[0]);
        return 2;
    }

    if (!StonePotatoes::Platform::Initialize()) {
        std::fprintf(stderr, "Platform initialization failed\n");
        return 1;
    }
    const int result = RunDemo(maxFrames);
    StonePotatoes::Platform::Shutdown();
    return result;
}
