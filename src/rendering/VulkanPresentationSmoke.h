#pragma once

#include <memory>
#include <string>
#include <functional>
#include <cstdint>

#ifdef SP_VULKAN
#include <vulkan/vulkan.h>
struct GLFWwindow;
#endif

namespace StonePotatoes::GPU {
class VulkanContext;
}

namespace StonePotatoes::Rendering {

// Internal bring-up path for Vulkan presentation. It owns a GLFW window and
// surface, borrows a shared VulkanContext, and presents clear-only frames.
class VulkanPresentationSmoke final {
public:
    struct Config {
        int width = 640;
        int height = 480;
        const char* title = "StonePotatoes Vulkan presentation smoke";
        bool terminateGlfwOnShutdown = true;
        bool preferDynamicRendering = true;
    };

    explicit VulkanPresentationSmoke(
        std::shared_ptr<GPU::VulkanContext> context = {});
    ~VulkanPresentationSmoke();
    VulkanPresentationSmoke(const VulkanPresentationSmoke&) = delete;
    VulkanPresentationSmoke& operator=(const VulkanPresentationSmoke&) = delete;

    bool Initialize();
    bool Initialize(const Config& config);
    bool PresentClearFrame();
#ifdef SP_VULKAN
    bool PresentFrame(
        const VkClearColorValue& clearColor,
        const std::function<void(VkCommandBuffer)>& recordDrawCommands);
    GLFWwindow* GetWindow() const;
    VkRenderPass GetRenderPass() const;
    VkFormat GetColorFormat() const;
    VkFormat GetDepthFormat() const;
    bool UsesDynamicRendering() const;
    VkExtent2D GetExtent() const;
    uint32_t GetMinImageCount() const;
    uint32_t GetImageCount() const;
    std::uint64_t GetSwapchainGeneration() const;
#endif
    bool ShouldClose() const;
    void PollEvents();
    void Shutdown();

    std::shared_ptr<GPU::VulkanContext> GetContext() const;
    const std::string& LastError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

} // namespace StonePotatoes::Rendering
