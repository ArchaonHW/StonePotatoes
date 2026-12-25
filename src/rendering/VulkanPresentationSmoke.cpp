#include "VulkanPresentationSmoke.h"

#include "../gpu/VulkanContext.h"

#ifdef SP_VULKAN

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <limits>
#include <utility>
#include <vector>

namespace StonePotatoes::Rendering {

struct VulkanPresentationSmoke::Impl {
    std::shared_ptr<GPU::VulkanContext> context;
    GLFWwindow* window = nullptr;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    uint32_t minImageCount = 0;
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkImage> depthImages;
    std::vector<VkDeviceMemory> depthMemories;
    std::vector<VkImageView> depthViews;
    std::vector<VkImageLayout> colorLayouts;
    std::vector<VkImageLayout> depthLayouts;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> commandBuffers;
    VkSemaphore imageAvailable = VK_NULL_HANDLE;
    VkSemaphore renderFinished = VK_NULL_HANDLE;
    VkFence frameFence = VK_NULL_HANDLE;
#ifdef VK_KHR_dynamic_rendering
    PFN_vkCmdBeginRenderingKHR beginRendering = nullptr;
    PFN_vkCmdEndRenderingKHR endRendering = nullptr;
#endif
    std::string lastError;
    bool glfwInitialized = false;
    bool terminateGlfwOnShutdown = true;
    bool preferDynamicRendering = true;
    bool swapchainDirty = false;
    std::uint64_t swapchainGeneration = 0;

    bool Fail(const char* message) {
        lastError = message;
        return false;
    }

    bool CreateSwapchain() {
        VkPhysicalDevice physical = context->GetPhysicalDevice();
        VkDevice device = context->GetDevice();
        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
                physical, surface, &caps) != VK_SUCCESS)
            return Fail("failed to query Vulkan surface capabilities");
        if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) == 0)
            return Fail("surface images do not support color attachments");

        uint32_t formatCount = 0;
        if (vkGetPhysicalDeviceSurfaceFormatsKHR(
                physical, surface, &formatCount, nullptr) != VK_SUCCESS ||
            formatCount == 0)
            return Fail("surface has no supported formats");
        std::vector<VkSurfaceFormatKHR> formats(formatCount);
        if (vkGetPhysicalDeviceSurfaceFormatsKHR(
                physical, surface, &formatCount, formats.data()) != VK_SUCCESS)
            return Fail("failed to enumerate surface formats");
        formats.resize(formatCount);
        if (formats.empty()) return Fail("surface has no supported formats");
        VkSurfaceFormatKHR selectedFormat = formats.front();
        if (formats.size() == 1 && selectedFormat.format == VK_FORMAT_UNDEFINED) {
            selectedFormat.format = VK_FORMAT_B8G8R8A8_UNORM;
        } else {
            for (const auto& candidate : formats) {
                if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM ||
                    candidate.format == VK_FORMAT_B8G8R8A8_SRGB) {
                    selectedFormat = candidate;
                    break;
                }
            }
        }

        if (caps.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
            extent = caps.currentExtent;
        } else {
            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0)
                return Fail("window framebuffer has zero extent");
            extent.width = std::clamp(static_cast<uint32_t>(width),
                caps.minImageExtent.width, caps.maxImageExtent.width);
            extent.height = std::clamp(static_cast<uint32_t>(height),
                caps.minImageExtent.height, caps.maxImageExtent.height);
        }

        uint32_t imageCount = caps.minImageCount + 1;
        if (caps.maxImageCount != 0 && imageCount > caps.maxImageCount)
            imageCount = caps.maxImageCount;
        minImageCount = imageCount;
        const uint32_t graphicsFamily = context->GetGraphicsQueueFamily();
        const uint32_t presentFamily = context->GetPresentQueueFamily();
        const std::array<uint32_t, 2> families{graphicsFamily, presentFamily};
        VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        info.surface = surface;
        info.minImageCount = imageCount;
        info.imageFormat = selectedFormat.format;
        info.imageColorSpace = selectedFormat.colorSpace;
        info.imageExtent = extent;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (graphicsFamily != presentFamily) {
            info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            info.queueFamilyIndexCount = static_cast<uint32_t>(families.size());
            info.pQueueFamilyIndices = families.data();
        } else {
            info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        }
        info.preTransform = caps.currentTransform;
        const std::array<VkCompositeAlphaFlagBitsKHR, 4> alphaModes{
            VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
            VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR};
        for (auto mode : alphaModes) {
            if (caps.supportedCompositeAlpha & mode) {
                info.compositeAlpha = mode;
                break;
            }
        }
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        info.clipped = VK_TRUE;
        if (vkCreateSwapchainKHR(device, &info, nullptr, &swapchain) != VK_SUCCESS)
            return Fail("vkCreateSwapchainKHR failed");
        format = selectedFormat.format;

        if (vkGetSwapchainImagesKHR(device, swapchain, &imageCount, nullptr) !=
            VK_SUCCESS)
            return Fail("failed to query swapchain images");
        images.resize(imageCount);
        colorLayouts.assign(images.size(), VK_IMAGE_LAYOUT_UNDEFINED);
        if (vkGetSwapchainImagesKHR(device, swapchain, &imageCount,
                                    images.data()) != VK_SUCCESS)
            return Fail("failed to enumerate swapchain images");
        images.resize(imageCount);
        views.reserve(images.size());
        for (VkImage image : images) {
            VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            viewInfo.image = image;
            viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
            viewInfo.format = format;
            viewInfo.components = {VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY};
            viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            viewInfo.subresourceRange.levelCount = 1;
            viewInfo.subresourceRange.layerCount = 1;
            VkImageView view = VK_NULL_HANDLE;
            if (vkCreateImageView(device, &viewInfo, nullptr, &view) != VK_SUCCESS)
                return Fail("vkCreateImageView failed");
            views.push_back(view);
        }

        constexpr std::array<VkFormat, 3> depthCandidates{
            VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT,
            VK_FORMAT_D16_UNORM};
        VkFormatProperties depthProperties{};
        for (VkFormat candidate : depthCandidates) {
            vkGetPhysicalDeviceFormatProperties(physical, candidate,
                                                 &depthProperties);
            if (depthProperties.optimalTilingFeatures &
                VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
                depthFormat = candidate;
                break;
            }
        }
        if (depthFormat == VK_FORMAT_UNDEFINED)
            return Fail("no supported Vulkan depth attachment format");
        depthLayouts.assign(images.size(), VK_IMAGE_LAYOUT_UNDEFINED);

        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        for (std::size_t i = 0; i < images.size(); ++i) {
            VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            imageInfo.imageType = VK_IMAGE_TYPE_2D;
            imageInfo.format = depthFormat;
            imageInfo.extent = {extent.width, extent.height, 1};
            imageInfo.mipLevels = 1;
            imageInfo.arrayLayers = 1;
            imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
            imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
            imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            VkImage depthImage = VK_NULL_HANDLE;
            if (vkCreateImage(device, &imageInfo, nullptr, &depthImage) != VK_SUCCESS)
                return Fail("vkCreateImage failed for depth attachment");
            depthImages.push_back(depthImage);
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(device, depthImage, &requirements);
            uint32_t memoryType = UINT32_MAX;
            for (uint32_t type = 0; type < memoryProperties.memoryTypeCount; ++type) {
                if ((requirements.memoryTypeBits & (1u << type)) &&
                    (memoryProperties.memoryTypes[type].propertyFlags &
                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                    memoryType = type;
                    break;
                }
            }
            if (memoryType == UINT32_MAX)
                return Fail("no device-local memory for depth attachment");
            VkMemoryAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocateInfo.allocationSize = requirements.size;
            allocateInfo.memoryTypeIndex = memoryType;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            if (vkAllocateMemory(device, &allocateInfo, nullptr, &memory) != VK_SUCCESS)
                return Fail("vkAllocateMemory failed for depth attachment");
            depthMemories.push_back(memory);
            if (vkBindImageMemory(device, depthImage, memory, 0) != VK_SUCCESS)
                return Fail("vkBindImageMemory failed for depth attachment");
            VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            viewInfo.image = depthImage;
            viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
            viewInfo.format = depthFormat;
            viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            if (depthFormat == VK_FORMAT_D24_UNORM_S8_UINT)
                viewInfo.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
            viewInfo.subresourceRange.levelCount = 1;
            viewInfo.subresourceRange.layerCount = 1;
            VkImageView depthView = VK_NULL_HANDLE;
            if (vkCreateImageView(device, &viewInfo, nullptr, &depthView) != VK_SUCCESS)
                return Fail("vkCreateImageView failed for depth attachment");
            depthViews.push_back(depthView);
        }

        std::array<VkAttachmentDescription, 2> attachments{};
        attachments[0].format = format;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachments[1].format = depthFormat;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        subpass.pDepthStencilAttachment = &depth;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo renderPassInfo{
            VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        renderPassInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
        renderPassInfo.pAttachments = attachments.data();
        renderPassInfo.subpassCount = 1;
        renderPassInfo.pSubpasses = &subpass;
        renderPassInfo.dependencyCount = 1;
        renderPassInfo.pDependencies = &dependency;
        if (vkCreateRenderPass(device, &renderPassInfo, nullptr, &renderPass) !=
            VK_SUCCESS)
            return Fail("vkCreateRenderPass failed");

        framebuffers.reserve(views.size());
        for (std::size_t i = 0; i < views.size(); ++i) {
            const std::array<VkImageView, 2> framebufferViews{
                views[i], depthViews[i]};
            VkFramebufferCreateInfo framebufferInfo{
                VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            framebufferInfo.renderPass = renderPass;
            framebufferInfo.attachmentCount = static_cast<uint32_t>(framebufferViews.size());
            framebufferInfo.pAttachments = framebufferViews.data();
            framebufferInfo.width = extent.width;
            framebufferInfo.height = extent.height;
            framebufferInfo.layers = 1;
            VkFramebuffer framebuffer = VK_NULL_HANDLE;
            if (vkCreateFramebuffer(device, &framebufferInfo, nullptr,
                                   &framebuffer) != VK_SUCCESS)
                return Fail("vkCreateFramebuffer failed");
            framebuffers.push_back(framebuffer);
        }

        if (commandPool == VK_NULL_HANDLE) {
            VkCommandPoolCreateInfo poolInfo{
                VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            poolInfo.queueFamilyIndex = graphicsFamily;
            if (vkCreateCommandPool(device, &poolInfo, nullptr, &commandPool) !=
                VK_SUCCESS)
                return Fail("vkCreateCommandPool failed");
        }
        if (!commandBuffers.empty()) {
            vkFreeCommandBuffers(device, commandPool,
                static_cast<uint32_t>(commandBuffers.size()), commandBuffers.data());
            commandBuffers.clear();
        }
        commandBuffers.resize(images.size());
        VkCommandBufferAllocateInfo allocateInfo{
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocateInfo.commandPool = commandPool;
        allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocateInfo.commandBufferCount = static_cast<uint32_t>(commandBuffers.size());
        if (vkAllocateCommandBuffers(device, &allocateInfo,
                                     commandBuffers.data()) != VK_SUCCESS)
            return Fail("vkAllocateCommandBuffers failed");
        swapchainDirty = false;
        ++swapchainGeneration;
        return true;
    }

    void DestroySwapchain() {
        if (!context || !context->GetDevice()) return;
        VkDevice device = context->GetDevice();
        if (!commandBuffers.empty() && commandPool) {
            vkFreeCommandBuffers(device, commandPool,
                static_cast<uint32_t>(commandBuffers.size()), commandBuffers.data());
            commandBuffers.clear();
        }
        for (auto framebuffer : framebuffers)
            vkDestroyFramebuffer(device, framebuffer, nullptr);
        framebuffers.clear();
        for (auto view : depthViews) vkDestroyImageView(device, view, nullptr);
        depthViews.clear();
        colorLayouts.clear();
        depthLayouts.clear();
        for (auto image : depthImages) vkDestroyImage(device, image, nullptr);
        depthImages.clear();
        for (auto memory : depthMemories) vkFreeMemory(device, memory, nullptr);
        depthMemories.clear();
        if (renderPass) vkDestroyRenderPass(device, renderPass, nullptr);
        renderPass = VK_NULL_HANDLE;
        for (auto view : views) vkDestroyImageView(device, view, nullptr);
        views.clear();
        images.clear();
        if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
        format = VK_FORMAT_UNDEFINED;
        depthFormat = VK_FORMAT_UNDEFINED;
        extent = {};
        minImageCount = 0;
    }
};

VulkanPresentationSmoke::VulkanPresentationSmoke(
    std::shared_ptr<GPU::VulkanContext> context)
    : m_Impl(std::make_unique<Impl>()) {
    m_Impl->context = std::move(context);
}

VulkanPresentationSmoke::~VulkanPresentationSmoke() { Shutdown(); }

bool VulkanPresentationSmoke::Initialize(const Config& config) {
    Impl& im = *m_Impl;
    im.lastError.clear();
    if (im.window) return true;
    im.terminateGlfwOnShutdown = config.terminateGlfwOnShutdown;
    im.preferDynamicRendering = config.preferDynamicRendering;
    if (!glfwInit()) return im.Fail("glfwInit failed");
    im.glfwInitialized = true;
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    im.window = glfwCreateWindow(config.width, config.height, config.title,
                                 nullptr, nullptr);
    if (!im.window) {
        Shutdown();
        return im.Fail("failed to create Vulkan GLFW window");
    }

    uint32_t extensionCount = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
    if (!extensions || extensionCount == 0) {
        Shutdown();
        return im.Fail("GLFW returned no Vulkan instance extensions");
    }
    if (!im.context) im.context = std::make_shared<GPU::VulkanContext>();
    std::vector<const char*> requiredExtensions(extensions,
                                                extensions + extensionCount);
    if (!im.context->CreateInstance(requiredExtensions)) {
        const std::string error = im.context->LastError();
        Shutdown();
        return im.Fail(error.c_str());
    }
    if (glfwCreateWindowSurface(im.context->GetInstance(), im.window, nullptr,
                                &im.surface) != VK_SUCCESS) {
        Shutdown();
        return im.Fail("glfwCreateWindowSurface failed");
    }
    if (!im.context->InitializeDevice(0, im.surface)) {
        const std::string error = im.context->LastError();
        Shutdown();
        return im.Fail(error.c_str());
    }
#ifdef VK_KHR_dynamic_rendering
    if (im.preferDynamicRendering &&
        im.context->SupportsDynamicRendering()) {
        im.beginRendering = reinterpret_cast<PFN_vkCmdBeginRenderingKHR>(
            vkGetDeviceProcAddr(im.context->GetDevice(),
                                "vkCmdBeginRenderingKHR"));
        im.endRendering = reinterpret_cast<PFN_vkCmdEndRenderingKHR>(
            vkGetDeviceProcAddr(im.context->GetDevice(),
                                "vkCmdEndRenderingKHR"));
        if (!im.beginRendering || !im.endRendering) {
            Shutdown();
            return im.Fail("dynamic rendering device commands are unavailable");
        }
    }
#endif
    if (!im.CreateSwapchain()) {
        const std::string error = im.lastError;
        Shutdown();
        return im.Fail(error.c_str());
    }
    VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (vkCreateSemaphore(im.context->GetDevice(), &semaphoreInfo, nullptr,
                          &im.imageAvailable) != VK_SUCCESS ||
        vkCreateSemaphore(im.context->GetDevice(), &semaphoreInfo, nullptr,
                          &im.renderFinished) != VK_SUCCESS) {
        Shutdown();
        return im.Fail("failed to create presentation semaphores");
    }
    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (vkCreateFence(im.context->GetDevice(), &fenceInfo, nullptr,
                      &im.frameFence) != VK_SUCCESS) {
        Shutdown();
        return im.Fail("failed to create presentation fence");
    }
    return true;
}

bool VulkanPresentationSmoke::PresentClearFrame() {
    VkClearColorValue clear{};
    clear.float32[0] = 0.08f;
    clear.float32[1] = 0.12f;
    clear.float32[2] = 0.18f;
    clear.float32[3] = 1.0f;
    return PresentFrame(clear, {});
}

bool VulkanPresentationSmoke::PresentFrame(
    const VkClearColorValue& clearColor,
    const std::function<void(VkCommandBuffer)>& recordDrawCommands) {
    Impl& im = *m_Impl;
    if (!im.window || !im.context || !im.context->IsInitialized())
        return im.Fail("Vulkan presentation is not initialized");
    VkDevice device = im.context->GetDevice();
    int width = 0, height = 0;
    glfwGetFramebufferSize(im.window, &width, &height);
    if (width <= 0 || height <= 0) return true;
    if (im.swapchainDirty ||
        static_cast<uint32_t>(width) != im.extent.width ||
        static_cast<uint32_t>(height) != im.extent.height) {
        if (vkDeviceWaitIdle(device) != VK_SUCCESS)
            return im.Fail("vkDeviceWaitIdle failed before swapchain recreation");
        im.DestroySwapchain();
        if (!im.CreateSwapchain()) return false;
    }
    if (vkWaitForFences(device, 1, &im.frameFence, VK_TRUE, UINT64_MAX) !=
        VK_SUCCESS)
        return im.Fail("vkWaitForFences failed");
    uint32_t imageIndex = 0;
    VkResult acquire = vkAcquireNextImageKHR(device, im.swapchain, UINT64_MAX,
        im.imageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
        im.swapchainDirty = true;
        return true;
    }
    if (acquire != VK_SUCCESS && acquire != VK_SUBOPTIMAL_KHR)
        return im.Fail("vkAcquireNextImageKHR failed");
    VkCommandBuffer commandBuffer = im.commandBuffers[imageIndex];
    if (vkResetCommandBuffer(commandBuffer, 0) != VK_SUCCESS)
        return im.Fail("vkResetCommandBuffer failed");
    VkCommandBufferBeginInfo beginInfo{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    if (vkBeginCommandBuffer(commandBuffer, &beginInfo) != VK_SUCCESS)
        return im.Fail("vkBeginCommandBuffer failed");
#ifdef VK_KHR_dynamic_rendering
    if (im.preferDynamicRendering &&
        im.context->SupportsDynamicRendering()) {
        VkImageMemoryBarrier colorToAttachment{
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        colorToAttachment.srcAccessMask = 0;
        colorToAttachment.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        colorToAttachment.oldLayout = im.colorLayouts[imageIndex];
        colorToAttachment.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorToAttachment.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        colorToAttachment.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        colorToAttachment.image = im.images[imageIndex];
        colorToAttachment.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        colorToAttachment.subresourceRange.levelCount = 1;
        colorToAttachment.subresourceRange.layerCount = 1;
        const VkPipelineStageFlags colorSourceStage =
            im.colorLayouts[imageIndex] == VK_IMAGE_LAYOUT_UNDEFINED
                ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

        VkImageMemoryBarrier depthToAttachment{
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        depthToAttachment.srcAccessMask =
            im.depthLayouts[imageIndex] == VK_IMAGE_LAYOUT_UNDEFINED
                ? 0 : VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        depthToAttachment.dstAccessMask =
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        depthToAttachment.oldLayout = im.depthLayouts[imageIndex];
        depthToAttachment.newLayout =
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthToAttachment.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        depthToAttachment.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        depthToAttachment.image = im.depthImages[imageIndex];
        depthToAttachment.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (im.depthFormat == VK_FORMAT_D24_UNORM_S8_UINT)
            depthToAttachment.subresourceRange.aspectMask |=
                VK_IMAGE_ASPECT_STENCIL_BIT;
        depthToAttachment.subresourceRange.levelCount = 1;
        depthToAttachment.subresourceRange.layerCount = 1;
        const VkPipelineStageFlags depthSourceStage =
            im.depthLayouts[imageIndex] == VK_IMAGE_LAYOUT_UNDEFINED
                ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                : VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        vkCmdPipelineBarrier(commandBuffer,
            colorSourceStage | depthSourceStage,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
            0, 0, nullptr, 0, nullptr, 2,
            std::array<VkImageMemoryBarrier, 2>{
                colorToAttachment, depthToAttachment}.data());

        VkClearValue colorClear{};
        colorClear.color = clearColor;
        VkRenderingAttachmentInfoKHR colorAttachment{
            VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
        colorAttachment.imageView = im.views[imageIndex];
        colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorAttachment.clearValue = colorClear;
        VkClearValue depthClear{};
        depthClear.depthStencil = {1.0f, 0};
        VkRenderingAttachmentInfoKHR depthAttachment{
            VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR};
        depthAttachment.imageView = im.depthViews[imageIndex];
        depthAttachment.imageLayout =
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.clearValue = depthClear;
        VkRenderingInfoKHR renderingInfo{
            VK_STRUCTURE_TYPE_RENDERING_INFO_KHR};
        renderingInfo.renderArea.extent = im.extent;
        renderingInfo.layerCount = 1;
        renderingInfo.colorAttachmentCount = 1;
        renderingInfo.pColorAttachments = &colorAttachment;
        renderingInfo.pDepthAttachment = &depthAttachment;
        im.beginRendering(commandBuffer, &renderingInfo);
        if (recordDrawCommands) recordDrawCommands(commandBuffer);
        im.endRendering(commandBuffer);

        VkImageMemoryBarrier colorToPresent{
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        colorToPresent.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        colorToPresent.dstAccessMask = 0;
        colorToPresent.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorToPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        colorToPresent.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        colorToPresent.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        colorToPresent.image = im.images[imageIndex];
        colorToPresent.subresourceRange = colorToAttachment.subresourceRange;
        vkCmdPipelineBarrier(commandBuffer,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
            0, nullptr, 0, nullptr, 1, &colorToPresent);
        im.colorLayouts[imageIndex] = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        im.depthLayouts[imageIndex] =
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    } else
#endif
    {
        std::array<VkClearValue, 2> clear{};
        clear[0].color = clearColor;
        clear[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo passInfo{
            VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        passInfo.renderPass = im.renderPass;
        passInfo.framebuffer = im.framebuffers[imageIndex];
        passInfo.renderArea.extent = im.extent;
        passInfo.clearValueCount = static_cast<uint32_t>(clear.size());
        passInfo.pClearValues = clear.data();
        vkCmdBeginRenderPass(commandBuffer, &passInfo,
                             VK_SUBPASS_CONTENTS_INLINE);
        if (recordDrawCommands) recordDrawCommands(commandBuffer);
        vkCmdEndRenderPass(commandBuffer);
    }
    if (vkEndCommandBuffer(commandBuffer) != VK_SUCCESS)
        return im.Fail("vkEndCommandBuffer failed");
    if (vkResetFences(device, 1, &im.frameFence) != VK_SUCCESS)
        return im.Fail("vkResetFences failed");
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &im.imageAvailable;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commandBuffer;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &im.renderFinished;
    if (vkQueueSubmit(im.context->GetGraphicsQueue(), 1, &submit,
                      im.frameFence) != VK_SUCCESS)
        return im.Fail("vkQueueSubmit failed");
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &im.renderFinished;
    present.swapchainCount = 1;
    present.pSwapchains = &im.swapchain;
    present.pImageIndices = &imageIndex;
    const VkResult result = vkQueuePresentKHR(im.context->GetPresentQueue(),
                                              &present);
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR &&
        result != VK_ERROR_OUT_OF_DATE_KHR)
        return im.Fail("vkQueuePresentKHR failed");
    if (vkQueueWaitIdle(im.context->GetPresentQueue()) != VK_SUCCESS)
        return im.Fail("vkQueueWaitIdle failed after presentation");
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR ||
        acquire == VK_SUBOPTIMAL_KHR)
        im.swapchainDirty = true;
    return true;
}

GLFWwindow* VulkanPresentationSmoke::GetWindow() const {
    return m_Impl->window;
}
VkRenderPass VulkanPresentationSmoke::GetRenderPass() const {
    return m_Impl->renderPass;
}
VkFormat VulkanPresentationSmoke::GetColorFormat() const {
    return m_Impl->format;
}
VkFormat VulkanPresentationSmoke::GetDepthFormat() const {
    return m_Impl->depthFormat;
}
bool VulkanPresentationSmoke::UsesDynamicRendering() const {
    return m_Impl->preferDynamicRendering && m_Impl->context &&
           m_Impl->context->SupportsDynamicRendering();
}
VkExtent2D VulkanPresentationSmoke::GetExtent() const { return m_Impl->extent; }
uint32_t VulkanPresentationSmoke::GetMinImageCount() const {
    return m_Impl->minImageCount;
}
uint32_t VulkanPresentationSmoke::GetImageCount() const {
    return static_cast<uint32_t>(m_Impl->images.size());
}
std::uint64_t VulkanPresentationSmoke::GetSwapchainGeneration() const {
    return m_Impl->swapchainGeneration;
}

bool VulkanPresentationSmoke::ShouldClose() const {
    return !m_Impl->window || glfwWindowShouldClose(m_Impl->window) != 0;
}
void VulkanPresentationSmoke::PollEvents() { glfwPollEvents(); }
std::shared_ptr<GPU::VulkanContext> VulkanPresentationSmoke::GetContext() const {
    return m_Impl->context;
}
const std::string& VulkanPresentationSmoke::LastError() const {
    return m_Impl->lastError;
}

void VulkanPresentationSmoke::Shutdown() {
    Impl& im = *m_Impl;
    if (im.context && im.context->GetDevice())
        vkDeviceWaitIdle(im.context->GetDevice());
    if (im.context && im.context->GetDevice()) {
        VkDevice device = im.context->GetDevice();
        if (im.frameFence) vkDestroyFence(device, im.frameFence, nullptr);
        im.frameFence = VK_NULL_HANDLE;
        if (im.renderFinished)
            vkDestroySemaphore(device, im.renderFinished, nullptr);
        im.renderFinished = VK_NULL_HANDLE;
        if (im.imageAvailable)
            vkDestroySemaphore(device, im.imageAvailable, nullptr);
        im.imageAvailable = VK_NULL_HANDLE;
        im.DestroySwapchain();
        if (im.commandPool) vkDestroyCommandPool(device, im.commandPool, nullptr);
        im.commandPool = VK_NULL_HANDLE;
    }
    if (im.surface && im.context && im.context->GetInstance())
        vkDestroySurfaceKHR(im.context->GetInstance(), im.surface, nullptr);
    im.surface = VK_NULL_HANDLE;
    if (im.window) glfwDestroyWindow(im.window);
    im.window = nullptr;
    if (im.glfwInitialized && im.terminateGlfwOnShutdown) glfwTerminate();
    im.glfwInitialized = false;
}

} // namespace StonePotatoes::Rendering

#else

namespace StonePotatoes::Rendering {

struct VulkanPresentationSmoke::Impl {
    std::shared_ptr<GPU::VulkanContext> context;
    std::string lastError = "StonePotatoes was built without Vulkan support";
};

VulkanPresentationSmoke::VulkanPresentationSmoke(
    std::shared_ptr<GPU::VulkanContext> context)
    : m_Impl(std::make_unique<Impl>()) { m_Impl->context = std::move(context); }
VulkanPresentationSmoke::~VulkanPresentationSmoke() = default;
bool VulkanPresentationSmoke::Initialize(const Config&) { return false; }
bool VulkanPresentationSmoke::PresentClearFrame() { return false; }
bool VulkanPresentationSmoke::ShouldClose() const { return true; }
void VulkanPresentationSmoke::PollEvents() {}
void VulkanPresentationSmoke::Shutdown() {}
std::shared_ptr<GPU::VulkanContext> VulkanPresentationSmoke::GetContext() const {
    return m_Impl->context;
}
const std::string& VulkanPresentationSmoke::LastError() const {
    return m_Impl->lastError;
}

} // namespace StonePotatoes::Rendering

#endif

namespace StonePotatoes::Rendering {

bool VulkanPresentationSmoke::Initialize() {
    return Initialize(Config{});
}

} // namespace StonePotatoes::Rendering
