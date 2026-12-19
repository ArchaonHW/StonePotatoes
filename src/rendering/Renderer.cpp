#include "Renderer.h"
#include "Renderer2D.h"
#include "Renderer3D.h"

#include "../core/logging/Logger.h"

#include <cmath>
#include <limits>
#include <vector>

namespace StonePotatoes::Rendering {
namespace {
struct IndexedMeshData {
    std::vector<glm::vec3> vertices;
    std::vector<glm::vec3> normals;
    std::vector<std::uint32_t> indices;
    bool pbr = false;
};

struct IndexedMeshInstance {
    Renderer::IndexedMesh3DHandle mesh = Renderer::InvalidIndexedMesh3D;
    glm::mat4 transform{1.0f};
    glm::vec4 baseColor{1.0f};
    glm::vec4 material{};
};

bool IsFiniteVector(const glm::vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
           std::isfinite(value.z);
}

bool IsValidModelTransform(const glm::mat4& transform) {
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            if (!std::isfinite(transform[column][row])) return false;
    constexpr float affineTolerance = 1.0e-5f;
    if (std::abs(transform[0].w) > affineTolerance ||
        std::abs(transform[1].w) > affineTolerance ||
        std::abs(transform[2].w) > affineTolerance ||
        std::abs(transform[3].w - 1.0f) > affineTolerance)
        return false;
    const glm::mat3 basis(transform);
    const float determinant = glm::dot(basis[0], glm::cross(basis[1], basis[2]));
    return std::isfinite(determinant) && std::abs(determinant) > 1.0e-8f;
}

glm::vec3 TransformPosition(const glm::mat4& transform,
                            const glm::vec3& position) {
    return glm::vec3(transform * glm::vec4(position, 1.0f));
}

} // namespace
} // namespace StonePotatoes::Rendering

#ifdef SP_VULKAN

#include "VulkanPresentationSmoke.h"
#include "../gpu/VulkanContext.h"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>
#include <vector>

namespace StonePotatoes::Rendering {

namespace {
struct IndexedMeshRange {
    std::uint32_t firstIndex = 0;
    std::uint32_t indexCount = 0;
    glm::vec4 baseColor{1.0f};
    glm::vec4 material{};
};

struct MeshVertex {
    glm::vec3 position{};
    glm::vec3 normal{0.0f, 0.0f, 1.0f};
};

struct MeshPushConstants {
    glm::mat4 model{1.0f};
    glm::vec4 baseColor{1.0f};
    glm::vec4 material{};
};
struct MeshSceneUniform {
    glm::mat4 viewProjection{1.0f};
    glm::vec4 viewPosition{0.0f, 0.0f, 5.0f, 1.0f};
    glm::vec4 lightDirection{0.4f, 0.8f, 0.5f, 0.0f};
    glm::vec4 lightRadiance{1.0f};
    glm::vec4 ambientRadiance{0.08f};
};
static_assert(sizeof(glm::vec3) == sizeof(float) * 3);
static_assert(sizeof(MeshVertex) == sizeof(float) * 6);
static_assert(sizeof(MeshPushConstants) == sizeof(float) * 24);
static_assert(sizeof(MeshSceneUniform) == sizeof(float) * 32);

std::vector<std::uint32_t> ReadSpirv(const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return {};
    const std::streamsize size = stream.tellg();
    if (size <= 0 || size % sizeof(std::uint32_t) != 0) return {};
    std::vector<std::uint32_t> words(static_cast<std::size_t>(size) /
                                     sizeof(std::uint32_t));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(words.data()), size)) return {};
    return words;
}
} // namespace

struct Renderer::Impl {
    struct StaticIndexedMesh {
        IndexedMeshData data;
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
        VkBuffer indexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    };

    explicit Impl(std::shared_ptr<GPU::VulkanContext> sharedContext)
        : context(std::move(sharedContext)),
          presentation(std::make_unique<VulkanPresentationSmoke>(context)) {}

    std::shared_ptr<GPU::VulkanContext> context;
    std::unique_ptr<VulkanPresentationSmoke> presentation;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkRenderPass imguiPipelineRenderPass = VK_NULL_HANDLE;
    std::uint64_t imguiPipelineGeneration = 0;
    VkPipeline meshPipeline = VK_NULL_HANDLE;
    VkPipelineLayout meshPipelineLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout meshDescriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet meshDescriptorSet = VK_NULL_HANDLE;
    VkBuffer meshSceneUniformBuffer = VK_NULL_HANDLE;
    VkDeviceMemory meshSceneUniformMemory = VK_NULL_HANDLE;
    VkRenderPass meshPipelineRenderPass = VK_NULL_HANDLE;
    std::uint64_t meshPipelineGeneration = 0;
    std::vector<MeshVertex> indexedVertices;
    std::vector<std::uint32_t> indexedIndices;
    std::vector<IndexedMeshRange> indexedMeshes;
    std::vector<std::unique_ptr<StaticIndexedMesh>> staticMeshes;
    std::vector<std::unique_ptr<StaticIndexedMesh>> retiredMeshes;
    std::vector<IndexedMeshInstance> meshInstances;
    Detail::Renderer2D sprites2D;
    Detail::Renderer3D geometry3D;
    glm::vec2 viewCenter{0.0f, 0.0f};
    float zoom = 1.0f;
    bool imguiContext = false;
    bool imguiGlfw = false;
    bool imguiVulkan = false;
    bool initialized = false;

    bool CreateImGuiDescriptorPool() {
        constexpr uint32_t descriptorsPerType = 256;
        const std::array<VkDescriptorPoolSize, 11> sizes{{
            {VK_DESCRIPTOR_TYPE_SAMPLER, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, descriptorsPerType},
            {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, descriptorsPerType},
        }};
        VkDescriptorPoolCreateInfo info{
            VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        info.maxSets = descriptorsPerType *
                       static_cast<uint32_t>(sizes.size());
        info.poolSizeCount = static_cast<uint32_t>(sizes.size());
        info.pPoolSizes = sizes.data();
        return vkCreateDescriptorPool(context->GetDevice(), &info, nullptr,
                                      &descriptorPool) == VK_SUCCESS;
    }

    bool CreateMeshPipeline() {
#ifdef SP_RENDERING_MESH_SHADERS
        const auto generation = presentation->GetSwapchainGeneration();
        const VkRenderPass renderPass = presentation->GetRenderPass();
        if (meshPipeline && meshPipelineRenderPass == renderPass &&
            meshPipelineGeneration == generation)
            return true;
        if (meshPipeline) vkDestroyPipeline(context->GetDevice(), meshPipeline,
                                             nullptr);
        meshPipeline = VK_NULL_HANDLE;
        const auto vertexWords = ReadSpirv(
            SP_RENDERING_SHADER_DIR "/indexed_mesh.vert.spv");
        const auto fragmentWords = ReadSpirv(
            SP_RENDERING_SHADER_DIR "/indexed_mesh.frag.spv");
        if (vertexWords.empty() || fragmentWords.empty()) return false;
        const auto makeShader = [&](const std::vector<std::uint32_t>& words,
                                    VkShaderModule& module) {
            VkShaderModuleCreateInfo info{
                VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            info.codeSize = words.size() * sizeof(std::uint32_t);
            info.pCode = words.data();
            return vkCreateShaderModule(context->GetDevice(), &info, nullptr,
                                        &module) == VK_SUCCESS;
        };
        VkShaderModule vertexModule = VK_NULL_HANDLE;
        VkShaderModule fragmentModule = VK_NULL_HANDLE;
        if (!makeShader(vertexWords, vertexModule) ||
            !makeShader(fragmentWords, fragmentModule)) {
            if (vertexModule) vkDestroyShaderModule(context->GetDevice(),
                                                    vertexModule, nullptr);
            if (fragmentModule) vkDestroyShaderModule(context->GetDevice(),
                                                      fragmentModule, nullptr);
            return false;
        }
        if (!EnsureMeshSceneResources()) {
            vkDestroyShaderModule(context->GetDevice(), vertexModule, nullptr);
            vkDestroyShaderModule(context->GetDevice(), fragmentModule, nullptr);
            return false;
        }
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertexModule;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragmentModule;
        stages[1].pName = "main";
        VkVertexInputBindingDescription binding{0, sizeof(MeshVertex),
                                                VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attribute{
            0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        VkVertexInputAttributeDescription normalAttribute{
            1, 0, VK_FORMAT_R32G32B32_SFLOAT, sizeof(glm::vec3)};
        VkPipelineVertexInputStateCreateInfo vertexInput{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &binding;
        const VkVertexInputAttributeDescription attributes[]{attribute,
                                                              normalAttribute};
        vertexInput.vertexAttributeDescriptionCount = 2;
        vertexInput.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rasterization{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rasterization.polygonMode = VK_POLYGON_MODE_FILL;
        rasterization.cullMode = VK_CULL_MODE_NONE;
        rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterization.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth.depthTestEnable = VK_TRUE;
        depth.depthWriteEnable = VK_TRUE;
        depth.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;
        blend.pAttachments = &blendAttachment;
        constexpr VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT,
                                                  VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamicStates;
        if (!meshPipelineLayout) {
            VkPushConstantRange pushRange{
                                          VK_SHADER_STAGE_VERTEX_BIT |
                                              VK_SHADER_STAGE_FRAGMENT_BIT,
                                          0,
                                          sizeof(MeshPushConstants)};
            VkPipelineLayoutCreateInfo layout{
                VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            layout.setLayoutCount = 1;
            layout.pSetLayouts = &meshDescriptorSetLayout;
            layout.pushConstantRangeCount = 1;
            layout.pPushConstantRanges = &pushRange;
            if (vkCreatePipelineLayout(context->GetDevice(), &layout, nullptr,
                                       &meshPipelineLayout) != VK_SUCCESS) {
                vkDestroyShaderModule(context->GetDevice(), vertexModule, nullptr);
                vkDestroyShaderModule(context->GetDevice(), fragmentModule, nullptr);
                return false;
            }
        }
        VkGraphicsPipelineCreateInfo pipelineInfo{
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &assembly;
        pipelineInfo.pViewportState = &viewport;
        pipelineInfo.pRasterizationState = &rasterization;
        pipelineInfo.pMultisampleState = &multisample;
        pipelineInfo.pDepthStencilState = &depth;
        pipelineInfo.pColorBlendState = &blend;
        pipelineInfo.pDynamicState = &dynamic;
        pipelineInfo.layout = meshPipelineLayout;
        if (presentation->UsesDynamicRendering()) {
#ifdef VK_KHR_dynamic_rendering
            VkPipelineRenderingCreateInfoKHR renderingInfo{
                VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
            const VkFormat colorFormat = presentation->GetColorFormat();
            renderingInfo.colorAttachmentCount = 1;
            renderingInfo.pColorAttachmentFormats = &colorFormat;
            renderingInfo.depthAttachmentFormat =
                presentation->GetDepthFormat();
            if (renderingInfo.depthAttachmentFormat ==
                VK_FORMAT_D24_UNORM_S8_UINT) {
                renderingInfo.stencilAttachmentFormat =
                    renderingInfo.depthAttachmentFormat;
            }
            pipelineInfo.pNext = &renderingInfo;
            pipelineInfo.renderPass = VK_NULL_HANDLE;
#else
            vkDestroyShaderModule(context->GetDevice(), vertexModule, nullptr);
            vkDestroyShaderModule(context->GetDevice(), fragmentModule, nullptr);
            return false;
#endif
        } else {
            pipelineInfo.renderPass = renderPass;
            pipelineInfo.subpass = 0;
        }
        const VkResult result = vkCreateGraphicsPipelines(
            context->GetDevice(), VK_NULL_HANDLE, 1, &pipelineInfo, nullptr,
            &meshPipeline);
        vkDestroyShaderModule(context->GetDevice(), vertexModule, nullptr);
        vkDestroyShaderModule(context->GetDevice(), fragmentModule, nullptr);
        if (result != VK_SUCCESS) return false;
        meshPipelineRenderPass = renderPass;
        meshPipelineGeneration = generation;
        return true;
#else
        return false;
#endif
    }

    bool EnsureMeshSceneResources() {
        const VkDevice device = context->GetDevice();
        if (!meshDescriptorSetLayout) {
            VkDescriptorSetLayoutBinding binding{};
            binding.binding = 0;
            binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            binding.descriptorCount = 1;
            binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT |
                                 VK_SHADER_STAGE_FRAGMENT_BIT;
            VkDescriptorSetLayoutCreateInfo layout{
                VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            layout.bindingCount = 1;
            layout.pBindings = &binding;
            if (vkCreateDescriptorSetLayout(device, &layout, nullptr,
                    &meshDescriptorSetLayout) != VK_SUCCESS)
                return false;
        }
        if (!meshSceneUniformBuffer) {
            VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            bufferInfo.size = sizeof(MeshSceneUniform);
            bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
            bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateBuffer(device, &bufferInfo, nullptr,
                    &meshSceneUniformBuffer) != VK_SUCCESS)
                return false;
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, meshSceneUniformBuffer,
                                         &requirements);
            VkPhysicalDeviceMemoryProperties properties{};
            vkGetPhysicalDeviceMemoryProperties(context->GetPhysicalDevice(),
                                                 &properties);
            uint32_t memoryType = UINT32_MAX;
            for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
                const VkMemoryPropertyFlags flags =
                    properties.memoryTypes[i].propertyFlags;
                if ((requirements.memoryTypeBits & (1u << i)) &&
                    (flags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                        (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
                    memoryType = i;
                    break;
                }
            }
            if (memoryType == UINT32_MAX) return false;
            VkMemoryAllocateInfo allocate{
                VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocate.allocationSize = requirements.size;
            allocate.memoryTypeIndex = memoryType;
            if (vkAllocateMemory(device, &allocate, nullptr,
                    &meshSceneUniformMemory) != VK_SUCCESS ||
                vkBindBufferMemory(device, meshSceneUniformBuffer,
                    meshSceneUniformMemory, 0) != VK_SUCCESS)
                return false;
        }
        if (!meshDescriptorSet) {
            VkDescriptorSetAllocateInfo allocate{
                VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = descriptorPool;
            allocate.descriptorSetCount = 1;
            allocate.pSetLayouts = &meshDescriptorSetLayout;
            if (vkAllocateDescriptorSets(device, &allocate,
                    &meshDescriptorSet) != VK_SUCCESS)
                return false;
            VkDescriptorBufferInfo bufferInfo{};
            bufferInfo.buffer = meshSceneUniformBuffer;
            bufferInfo.range = sizeof(MeshSceneUniform);
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = meshDescriptorSet;
            write.dstBinding = 0;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            write.pBufferInfo = &bufferInfo;
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }
        return true;
    }

    bool UpdateMeshSceneUniform(const VkExtent2D& extent) {
        if (!meshSceneUniformMemory || !extent.width || !extent.height)
            return false;
        MeshSceneUniform scene;
        scene.viewProjection = geometry3D.ViewProjection(
            {static_cast<float>(extent.width), static_cast<float>(extent.height)});
        scene.viewPosition = glm::vec4(geometry3D.CameraPosition(), 1.0f);
        scene.lightDirection = glm::vec4(geometry3D.PbrLightDirection(), 0.0f);
        scene.lightRadiance = glm::vec4(geometry3D.PbrLightRadiance(), 0.0f);
        scene.ambientRadiance = glm::vec4(geometry3D.PbrAmbientRadiance(), 0.0f);
        void* mapped = nullptr;
        if (vkMapMemory(context->GetDevice(), meshSceneUniformMemory, 0,
                sizeof(scene), 0, &mapped) != VK_SUCCESS)
            return false;
        std::memcpy(mapped, &scene, sizeof(scene));
        vkUnmapMemory(context->GetDevice(), meshSceneUniformMemory);
        return true;
    }

    void ShutdownMeshPipeline() {
        if (!context || !context->GetDevice()) return;
        if (meshPipeline) vkDestroyPipeline(context->GetDevice(), meshPipeline,
                                             nullptr);
        if (meshPipelineLayout) vkDestroyPipelineLayout(context->GetDevice(),
                                                         meshPipelineLayout,
                                                         nullptr);
        meshPipeline = VK_NULL_HANDLE;
        meshPipelineLayout = VK_NULL_HANDLE;
        if (meshDescriptorSet && descriptorPool)
            vkFreeDescriptorSets(context->GetDevice(), descriptorPool, 1,
                                 &meshDescriptorSet);
        meshDescriptorSet = VK_NULL_HANDLE;
        if (meshSceneUniformBuffer)
            vkDestroyBuffer(context->GetDevice(), meshSceneUniformBuffer, nullptr);
        if (meshSceneUniformMemory)
            vkFreeMemory(context->GetDevice(), meshSceneUniformMemory, nullptr);
        meshSceneUniformBuffer = VK_NULL_HANDLE;
        meshSceneUniformMemory = VK_NULL_HANDLE;
        if (meshDescriptorSetLayout)
            vkDestroyDescriptorSetLayout(context->GetDevice(),
                                          meshDescriptorSetLayout, nullptr);
        meshDescriptorSetLayout = VK_NULL_HANDLE;
        meshPipelineRenderPass = VK_NULL_HANDLE;
        meshPipelineGeneration = 0;
    }

    bool UploadBuffer(VkBufferUsageFlags usage, const void* data,
                      VkDeviceSize size, VkBuffer& buffer,
                      VkDeviceMemory& memory) {
        if (size == 0) return false;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        const VkDevice device = context->GetDevice();
        if (vkCreateBuffer(device, &info, nullptr, &buffer) != VK_SUCCESS)
            return false;
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(context->GetPhysicalDevice(),
                                             &properties);
        uint32_t memoryType = UINT32_MAX;
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (properties.memoryTypes[i].propertyFlags &
                 (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                    (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
                memoryType = i;
                break;
            }
        }
        if (memoryType == UINT32_MAX) return false;
        VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex = memoryType;
        if (vkAllocateMemory(device, &allocate, nullptr, &memory) != VK_SUCCESS)
            return false;
        if (vkBindBufferMemory(device, buffer, memory, 0) != VK_SUCCESS)
            return false;
        void* mapped = nullptr;
        if (vkMapMemory(device, memory, 0, size, 0, &mapped) != VK_SUCCESS)
            return false;
        std::memcpy(mapped, data, static_cast<std::size_t>(size));
        vkUnmapMemory(device, memory);
        return true;
    }

    void DestroyStaticMesh(StaticIndexedMesh& mesh) {
        const VkDevice device = context ? context->GetDevice() : VK_NULL_HANDLE;
        if (!device) return;
        if (mesh.vertexBuffer) vkDestroyBuffer(device, mesh.vertexBuffer, nullptr);
        if (mesh.vertexMemory) vkFreeMemory(device, mesh.vertexMemory, nullptr);
        if (mesh.indexBuffer) vkDestroyBuffer(device, mesh.indexBuffer, nullptr);
        if (mesh.indexMemory) vkFreeMemory(device, mesh.indexMemory, nullptr);
        mesh.vertexBuffer = VK_NULL_HANDLE;
        mesh.vertexMemory = VK_NULL_HANDLE;
        mesh.indexBuffer = VK_NULL_HANDLE;
        mesh.indexMemory = VK_NULL_HANDLE;
    }

    bool UploadStaticMesh(StaticIndexedMesh& mesh) {
        std::vector<MeshVertex> vertices;
        vertices.reserve(mesh.data.vertices.size());
        for (std::size_t i = 0; i < mesh.data.vertices.size(); ++i) {
            const glm::vec3 normal = mesh.data.pbr
                ? glm::normalize(mesh.data.normals[i])
                : glm::vec3(0.0f, 0.0f, 1.0f);
            vertices.push_back({mesh.data.vertices[i], normal});
        }
        const VkDeviceSize vertexBytes = vertices.size() * sizeof(MeshVertex);
        const VkDeviceSize indexBytes =
            mesh.data.indices.size() * sizeof(std::uint32_t);
        if (!UploadBuffer(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices.data(),
                          vertexBytes, mesh.vertexBuffer, mesh.vertexMemory) ||
            !UploadBuffer(VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                mesh.data.indices.data(), indexBytes, mesh.indexBuffer,
                mesh.indexMemory)) {
            DestroyStaticMesh(mesh);
            return false;
        }
        return true;
    }

    void DestroyAllStaticMeshes() {
        for (auto& mesh : staticMeshes)
            if (mesh) DestroyStaticMesh(*mesh);
        for (auto& mesh : retiredMeshes)
            if (mesh) DestroyStaticMesh(*mesh);
        staticMeshes.clear();
        retiredMeshes.clear();
        meshInstances.clear();
    }

    void CollectRetiredStaticMeshes() {
        for (auto& mesh : retiredMeshes)
            if (mesh) DestroyStaticMesh(*mesh);
        retiredMeshes.clear();
    }

    void RecordIndexedMeshes(VkCommandBuffer commandBuffer,
                             const VkExtent2D& extent,
                             VkBuffer vertexBuffer, VkBuffer indexBuffer) {
#ifdef SP_RENDERING_MESH_SHADERS
        if (indexedMeshes.empty() || !meshPipeline) return;
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          meshPipeline);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            meshPipelineLayout, 0, 1, &meshDescriptorSet, 0, nullptr);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &offset);
        vkCmdBindIndexBuffer(commandBuffer, indexBuffer, 0,
                             VK_INDEX_TYPE_UINT32);
        VkViewport viewport{0.0f, 0.0f, static_cast<float>(extent.width),
                            static_cast<float>(extent.height), 0.0f, 1.0f};
        VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
        for (const auto& range : indexedMeshes) {
            const MeshPushConstants push{glm::mat4(1.0f), range.baseColor,
                                         range.material};
            vkCmdPushConstants(commandBuffer, meshPipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(push), &push);
            vkCmdDrawIndexed(commandBuffer, range.indexCount, 1,
                             range.firstIndex, 0, 0);
        }
#else
        (void)commandBuffer;
        (void)extent;
        (void)vertexBuffer;
        (void)indexBuffer;
#endif
    }

    void RecordMeshInstances(VkCommandBuffer commandBuffer,
                             const VkExtent2D& extent) {
#ifdef SP_RENDERING_MESH_SHADERS
        if (meshInstances.empty() || !meshPipeline) return;
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          meshPipeline);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            meshPipelineLayout, 0, 1, &meshDescriptorSet, 0, nullptr);
        VkViewport viewport{0.0f, 0.0f, static_cast<float>(extent.width),
                            static_cast<float>(extent.height), 0.0f, 1.0f};
        VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
        for (const auto& instance : meshInstances) {
            const std::size_t slot = static_cast<std::size_t>(instance.mesh - 1);
            if (slot >= staticMeshes.size() || !staticMeshes[slot]) continue;
            const StaticIndexedMesh& mesh = *staticMeshes[slot];
            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(commandBuffer, 0, 1,
                                   &mesh.vertexBuffer, &offset);
            vkCmdBindIndexBuffer(commandBuffer, mesh.indexBuffer, 0,
                                 VK_INDEX_TYPE_UINT32);
            const MeshPushConstants push{instance.transform,
                                         instance.baseColor,
                                         instance.material};
            vkCmdPushConstants(commandBuffer, meshPipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(push), &push);
            vkCmdDrawIndexed(commandBuffer,
                static_cast<std::uint32_t>(mesh.data.indices.size()), 1,
                0, 0, 0);
        }
#else
        (void)commandBuffer;
        (void)extent;
#endif
    }

    void QueueIndexedMeshFallback() {
        for (const auto& range : indexedMeshes) {
            const PBRMaterial pbrMaterial{
                glm::vec3(range.baseColor), range.material.x,
                range.material.y};
            for (std::uint32_t i = 0; i + 2 < range.indexCount; i += 3) {
                const auto base = range.firstIndex + i;
                const auto& a = indexedVertices[indexedIndices[base]];
                const auto& b = indexedVertices[indexedIndices[base + 1]];
                const auto& c = indexedVertices[indexedIndices[base + 2]];
                if (range.material.z >= 0.5f)
                    geometry3D.DrawPbrTriangle(a.position, b.position,
                        c.position, pbrMaterial);
                else
                    geometry3D.DrawTriangle(a.position, b.position,
                        c.position, glm::vec3(range.baseColor));
            }
        }
    }

    void QueueMeshInstanceFallback() {
        for (const auto& instance : meshInstances) {
            const std::size_t slot = static_cast<std::size_t>(instance.mesh - 1);
            if (slot >= staticMeshes.size() || !staticMeshes[slot]) continue;
            const IndexedMeshData& mesh = staticMeshes[slot]->data;
            for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
                const glm::vec3 a = TransformPosition(instance.transform,
                    mesh.vertices[mesh.indices[i]]);
                const glm::vec3 b = TransformPosition(instance.transform,
                    mesh.vertices[mesh.indices[i + 1]]);
                const glm::vec3 c = TransformPosition(instance.transform,
                    mesh.vertices[mesh.indices[i + 2]]);
                if (instance.material.z >= 0.5f)
                    geometry3D.DrawPbrTriangle(a, b, c,
                        {glm::vec3(instance.baseColor), instance.material.x,
                         instance.material.y});
                else
                    geometry3D.DrawTriangle(a, b, c,
                                             glm::vec3(instance.baseColor));
            }
        }
    }

    bool InitializeImGui() {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        imguiContext = true;
        ImGui::StyleColorsDark();
        if (!ImGui_ImplGlfw_InitForVulkan(presentation->GetWindow(), true))
            return false;
        imguiGlfw = true;
        if (!CreateImGuiDescriptorPool()) return false;

        const uint32_t imageCount = presentation->GetImageCount();
        if (imageCount < 2) return false;
        ImGui_ImplVulkan_InitInfo info{};
        info.ApiVersion = VK_API_VERSION_1_1;
        info.Instance = context->GetInstance();
        info.PhysicalDevice = context->GetPhysicalDevice();
        info.Device = context->GetDevice();
        info.QueueFamily = context->GetGraphicsQueueFamily();
        info.Queue = context->GetGraphicsQueue();
        info.DescriptorPool = descriptorPool;
        info.MinImageCount = imageCount;
        info.ImageCount = imageCount;
        info.PipelineInfoMain.RenderPass = presentation->GetRenderPass();
        info.PipelineInfoMain.Subpass = 0;
        info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        info.UseDynamicRendering = presentation->UsesDynamicRendering();
#ifdef VK_KHR_dynamic_rendering
        VkPipelineRenderingCreateInfoKHR dynamicRenderingInfo{
            VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
        const VkFormat colorFormat = presentation->GetColorFormat();
        dynamicRenderingInfo.colorAttachmentCount = 1;
        dynamicRenderingInfo.pColorAttachmentFormats = &colorFormat;
        dynamicRenderingInfo.depthAttachmentFormat =
            presentation->GetDepthFormat();
        if (dynamicRenderingInfo.depthAttachmentFormat ==
            VK_FORMAT_D24_UNORM_S8_UINT) {
            dynamicRenderingInfo.stencilAttachmentFormat =
                dynamicRenderingInfo.depthAttachmentFormat;
        }
        if (info.UseDynamicRendering) {
            info.PipelineInfoMain.PipelineRenderingCreateInfo =
                dynamicRenderingInfo;
        }
#endif
        if (!ImGui_ImplVulkan_Init(&info)) return false;
        imguiVulkan = true;
        imguiPipelineRenderPass = presentation->GetRenderPass();
        imguiPipelineGeneration = presentation->GetSwapchainGeneration();
        return true;
    }

    void ShutdownImGui() {
        if (context && context->GetDevice()) vkDeviceWaitIdle(context->GetDevice());
        DestroyAllStaticMeshes();
        ShutdownMeshPipeline();
        sprites2D.ReleaseUserTextureReferences();
        if (imguiVulkan) ImGui_ImplVulkan_Shutdown();
        imguiVulkan = false;
        if (imguiGlfw) ImGui_ImplGlfw_Shutdown();
        imguiGlfw = false;
        sprites2D.ShutdownTextures();
        if (imguiContext) ImGui::DestroyContext();
        imguiContext = false;
        if (descriptorPool && context && context->GetDevice())
            vkDestroyDescriptorPool(context->GetDevice(), descriptorPool,
                                    nullptr);
        descriptorPool = VK_NULL_HANDLE;
        imguiPipelineRenderPass = VK_NULL_HANDLE;
    }
};

Renderer::Renderer() : Renderer(std::shared_ptr<GPU::VulkanContext>{}) {}
Renderer::Renderer(std::shared_ptr<GPU::VulkanContext> context)
    : m_Impl(std::make_unique<Impl>(std::move(context))) {}
Renderer::~Renderer() { Shutdown(); }

bool Renderer::Initialize(const Config& cfg) {
    Impl& im = *m_Impl;
    if (im.initialized) return true;
    VulkanPresentationSmoke::Config presentationConfig;
    presentationConfig.width = cfg.width;
    presentationConfig.height = cfg.height;
    presentationConfig.title = cfg.title;
    presentationConfig.terminateGlfwOnShutdown = false;
    if (!im.presentation->Initialize(presentationConfig)) {
        STONEPOTATOES_LOG_ERROR("Vulkan renderer initialization failed: %s",
                                im.presentation->LastError().c_str());
        return false;
    }
    im.context = im.presentation->GetContext();
    if (!im.InitializeImGui()) {
        STONEPOTATOES_LOG_ERROR("Vulkan ImGui initialization failed");
        Shutdown();
        return false;
    }
    im.initialized = true;
    STONEPOTATOES_LOG_INFO("Vulkan renderer initialized: %dx%d", cfg.width,
                           cfg.height);
    return true;
}

void Renderer::Shutdown() {
    if (!m_Impl) return;
    Impl& im = *m_Impl;
    im.ShutdownImGui();
    if (im.presentation) im.presentation->Shutdown();
    im.initialized = false;
}

bool Renderer::ShouldClose() const {
    return !m_Impl->initialized || m_Impl->presentation->ShouldClose();
}

void Renderer::BeginFrame() {
    Impl& im = *m_Impl;
    if (!im.initialized) return;
    im.presentation->PollEvents();
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    im.sprites2D.CollectDestroyedTextures();
}

bool Renderer::EndFrame() {
    Impl& im = *m_Impl;
    if (!im.initialized) return false;
    im.geometry3D.Flush(ImGui::GetBackgroundDrawList(),
                        {ImGui::GetIO().DisplaySize.x,
                         ImGui::GetIO().DisplaySize.y});
    im.sprites2D.Flush(ImGui::GetBackgroundDrawList(),
                       {ImGui::GetIO().DisplaySize.x,
                        ImGui::GetIO().DisplaySize.y});
    VkBuffer vertexBuffer = VK_NULL_HANDLE;
    VkBuffer indexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
    VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    bool meshUploadReady = false;
    bool meshPipelineReady = false;
    bool meshFallbackQueued = false;
    if (!im.indexedMeshes.empty() && !im.indexedVertices.empty() &&
        !im.indexedIndices.empty() &&
        im.indexedVertices.size() <= std::numeric_limits<VkDeviceSize>::max() /
                                         sizeof(MeshVertex) &&
        im.indexedIndices.size() <= std::numeric_limits<VkDeviceSize>::max() /
                                        sizeof(std::uint32_t)) {
        const VkDeviceSize vertexBytes =
            im.indexedVertices.size() * sizeof(MeshVertex);
        const VkDeviceSize indexBytes =
            im.indexedIndices.size() * sizeof(std::uint32_t);
        meshUploadReady = im.UploadBuffer(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            im.indexedVertices.data(), vertexBytes, vertexBuffer, vertexMemory) &&
            im.UploadBuffer(VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                im.indexedIndices.data(), indexBytes, indexBuffer, indexMemory);
        if (!meshUploadReady) {
            STONEPOTATOES_LOG_ERROR("Vulkan indexed mesh buffer upload failed");
            meshFallbackQueued = true;
            im.QueueIndexedMeshFallback();
        }
    }
    if (meshUploadReady || !im.meshInstances.empty()) {
        meshPipelineReady = im.CreateMeshPipeline();
        if (!meshPipelineReady) {
            STONEPOTATOES_LOG_ERROR("Vulkan indexed mesh pipeline creation failed");
            if (meshUploadReady) {
                meshUploadReady = false;
                meshFallbackQueued = true;
                im.QueueIndexedMeshFallback();
            }
            if (!im.meshInstances.empty()) {
                meshFallbackQueued = true;
                im.QueueMeshInstanceFallback();
            }
        }
    }
    if (meshFallbackQueued)
        im.geometry3D.Flush(ImGui::GetBackgroundDrawList(),
            {ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y});
    ImGui::Render();
    VkClearColorValue clear{};
    clear.float32[0] = 0.1f;
    clear.float32[1] = 0.1f;
    clear.float32[2] = 0.12f;
    clear.float32[3] = 1.0f;
    ImDrawData* drawData = ImGui::GetDrawData();
    const bool presented = im.presentation->PresentFrame(
        clear, [&im, drawData, meshUploadReady, meshPipelineReady, vertexBuffer,
                indexBuffer](VkCommandBuffer commandBuffer) {
            const VkRenderPass renderPass = im.presentation->GetRenderPass();
            const std::uint64_t generation =
                im.presentation->GetSwapchainGeneration();
            if (renderPass != im.imguiPipelineRenderPass ||
                generation != im.imguiPipelineGeneration) {
                ImGui_ImplVulkan_PipelineInfo pipelineInfo{};
                pipelineInfo.RenderPass = renderPass;
                pipelineInfo.Subpass = 0;
                pipelineInfo.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
#ifdef VK_KHR_dynamic_rendering
                VkPipelineRenderingCreateInfoKHR dynamicRenderingInfo{
                    VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
                const VkFormat colorFormat = im.presentation->GetColorFormat();
                dynamicRenderingInfo.colorAttachmentCount = 1;
                dynamicRenderingInfo.pColorAttachmentFormats = &colorFormat;
                dynamicRenderingInfo.depthAttachmentFormat =
                    im.presentation->GetDepthFormat();
                if (dynamicRenderingInfo.depthAttachmentFormat ==
                    VK_FORMAT_D24_UNORM_S8_UINT) {
                    dynamicRenderingInfo.stencilAttachmentFormat =
                        dynamicRenderingInfo.depthAttachmentFormat;
                }
                if (im.presentation->UsesDynamicRendering()) {
                    pipelineInfo.PipelineRenderingCreateInfo =
                        dynamicRenderingInfo;
                }
#endif
                ImGui_ImplVulkan_CreateMainPipeline(&pipelineInfo);
                im.imguiPipelineRenderPass = renderPass;
                im.imguiPipelineGeneration = generation;
            }
            if (meshPipelineReady) {
                const VkExtent2D extent = im.presentation->GetExtent();
                if (im.UpdateMeshSceneUniform(extent)) {
                    if (meshUploadReady)
                        im.RecordIndexedMeshes(commandBuffer, extent,
                            vertexBuffer, indexBuffer);
                    im.RecordMeshInstances(commandBuffer, extent);
                } else {
                    STONEPOTATOES_LOG_ERROR("Vulkan mesh scene uniform update failed");
                }
            }
            ImGui_ImplVulkan_RenderDrawData(drawData, commandBuffer);
        });
    // PresentFrame waits for presentation completion. Its return therefore
    // marks the safe point for reclaiming buffers retired between frames.
    if (presented) im.CollectRetiredStaticMeshes();
    const VkDevice device = im.context->GetDevice();
    if (vertexBuffer) vkDestroyBuffer(device, vertexBuffer, nullptr);
    if (vertexMemory) vkFreeMemory(device, vertexMemory, nullptr);
    if (indexBuffer) vkDestroyBuffer(device, indexBuffer, nullptr);
    if (indexMemory) vkFreeMemory(device, indexMemory, nullptr);
    im.indexedVertices.clear();
    im.indexedIndices.clear();
    im.indexedMeshes.clear();
    im.meshInstances.clear();
    if (!presented) {
        STONEPOTATOES_LOG_ERROR("Vulkan renderer frame failed: %s",
                                im.presentation->LastError().c_str());
    }
    return presented;
}

void Renderer::SetView(float centerX, float centerY, float zoom) {
    m_Impl->viewCenter = {centerX, centerY};
    m_Impl->zoom = zoom;
    m_Impl->sprites2D.SetView(centerX, centerY, zoom);
}

Renderer::Texture2DHandle Renderer::CreateTexture2D(
    int width, int height, std::span<const std::uint8_t> rgba8) {
    if (!m_Impl->initialized) return InvalidTexture2D;
    return m_Impl->sprites2D.CreateTexture(width, height, rgba8.data(),
                                           rgba8.size());
}

bool Renderer::DestroyTexture2D(Texture2DHandle texture) {
    return m_Impl->initialized && m_Impl->sprites2D.DestroyTexture(texture);
}

void Renderer::DrawSprite2D(Texture2DHandle texture, const glm::vec2& center,
                            const glm::vec2& size, const glm::vec4& uvRect,
                            float rotationRadians, const glm::vec4& tint,
                            int layer) {
    if (m_Impl->initialized)
        m_Impl->sprites2D.QueueSprite(texture, center, size, uvRect,
                                       rotationRadians, tint, layer);
}

void Renderer::DrawPoint(float x, float y, float radius,
                         const glm::vec3& color) {
    Impl& im = *m_Impl;
    if (!im.initialized || im.zoom <= 0.0f) return;
    int width = 0, height = 0;
    glfwGetFramebufferSize(im.presentation->GetWindow(), &width, &height);
    if (width <= 0 || height <= 0) return;
    const float aspect = static_cast<float>(width) / height;
    const ImVec2 screen(
        (x - im.viewCenter.x) * im.zoom / aspect * width * 0.5f + width * 0.5f,
        height * 0.5f - (y - im.viewCenter.y) * im.zoom * height * 0.5f);
    const ImU32 packedColor = ImGui::ColorConvertFloat4ToU32(
        ImVec4(color.r, color.g, color.b, 1.0f));
    ImGui::GetBackgroundDrawList()->AddCircleFilled(
        screen, std::abs(radius) * 5.0f, packedColor, 16);
}

void Renderer::DrawCircle(float x, float y, float radius,
                          const glm::vec3& color) {
    Impl& im = *m_Impl;
    if (!im.initialized || im.zoom <= 0.0f) return;
    int width = 0, height = 0;
    glfwGetFramebufferSize(im.presentation->GetWindow(), &width, &height);
    if (width <= 0 || height <= 0) return;
    const float aspect = static_cast<float>(width) / height;
    const ImVec2 screen(
        (x - im.viewCenter.x) * im.zoom / aspect * width * 0.5f + width * 0.5f,
        height * 0.5f - (y - im.viewCenter.y) * im.zoom * height * 0.5f);
    const ImU32 packedColor = ImGui::ColorConvertFloat4ToU32(
        ImVec4(color.r, color.g, color.b, 1.0f));
    ImGui::GetBackgroundDrawList()->AddCircle(
        screen, std::abs(radius) * im.zoom * height * 0.5f, packedColor, 32,
        2.0f);
}

bool Renderer::SetCamera3D(const glm::vec3& position,
                           const glm::vec3& target, const glm::vec3& up,
                           float verticalFovRadians, float nearPlane,
                           float farPlane) {
    return m_Impl->geometry3D.SetCamera(position, target, up,
                                        verticalFovRadians, nearPlane,
                                        farPlane);
}

void Renderer::DrawTriangle3D(const glm::vec3& a, const glm::vec3& b,
                              const glm::vec3& c, const glm::vec3& color) {
    m_Impl->geometry3D.DrawTriangle(a, b, c, color);
}

void Renderer::SetPbrLighting3D(const glm::vec3& lightDirection,
                                const glm::vec3& lightRadiance,
                                const glm::vec3& ambientRadiance) {
    m_Impl->geometry3D.SetPbrLighting(lightDirection, lightRadiance,
                                      ambientRadiance);
}

void Renderer::DrawPbrTriangle3D(const glm::vec3& a, const glm::vec3& b,
                                 const glm::vec3& c,
                                 const PBRMaterial& material) {
    m_Impl->geometry3D.DrawPbrTriangle(a, b, c, material);
}

Renderer::IndexedMesh3DHandle Renderer::CreateIndexedMesh3D(
    std::span<const glm::vec3> vertices,
    std::span<const std::uint32_t> indices) {
    Impl& im = *m_Impl;
    if (!im.initialized || vertices.size() < 3 || indices.empty() ||
        indices.size() % 3 != 0 ||
        vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        im.staticMeshes.size() >=
            std::numeric_limits<IndexedMesh3DHandle>::max() - 1)
        return InvalidIndexedMesh3D;
    for (const auto& vertex : vertices)
        if (!IsFiniteVector(vertex)) return InvalidIndexedMesh3D;
    for (const auto index : indices)
        if (index >= vertices.size()) return InvalidIndexedMesh3D;
    auto mesh = std::make_unique<Impl::StaticIndexedMesh>();
    mesh->data.vertices.assign(vertices.begin(), vertices.end());
    mesh->data.indices.assign(indices.begin(), indices.end());
#ifdef SP_RENDERING_MESH_SHADERS
    if (!im.UploadStaticMesh(*mesh)) return InvalidIndexedMesh3D;
#endif
    im.staticMeshes.push_back(std::move(mesh));
    return static_cast<IndexedMesh3DHandle>(im.staticMeshes.size());
}

Renderer::IndexedMesh3DHandle Renderer::CreateIndexedPbrMesh3D(
    std::span<const glm::vec3> vertices, std::span<const glm::vec3> normals,
    std::span<const std::uint32_t> indices) {
    Impl& im = *m_Impl;
    if (!im.initialized || vertices.size() < 3 || vertices.size() != normals.size() ||
        indices.empty() || indices.size() % 3 != 0 ||
        vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        im.staticMeshes.size() >=
            std::numeric_limits<IndexedMesh3DHandle>::max() - 1)
        return InvalidIndexedMesh3D;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (!IsFiniteVector(vertices[i]) || !IsFiniteVector(normals[i]) ||
            glm::dot(normals[i], normals[i]) <= 1.0e-12f)
            return InvalidIndexedMesh3D;
    }
    for (const auto index : indices)
        if (index >= vertices.size()) return InvalidIndexedMesh3D;
    auto mesh = std::make_unique<Impl::StaticIndexedMesh>();
    mesh->data.vertices.assign(vertices.begin(), vertices.end());
    mesh->data.normals.assign(normals.begin(), normals.end());
    mesh->data.indices.assign(indices.begin(), indices.end());
    mesh->data.pbr = true;
#ifdef SP_RENDERING_MESH_SHADERS
    if (!im.UploadStaticMesh(*mesh)) return InvalidIndexedMesh3D;
#endif
    im.staticMeshes.push_back(std::move(mesh));
    return static_cast<IndexedMesh3DHandle>(im.staticMeshes.size());
}

bool Renderer::DestroyIndexedMesh3D(IndexedMesh3DHandle handle) {
    Impl& im = *m_Impl;
    if (!handle || handle > im.staticMeshes.size() ||
        !im.staticMeshes[handle - 1]) return false;
    std::erase_if(im.meshInstances, [handle](const IndexedMeshInstance& draw) {
        return draw.mesh == handle;
    });
    im.retiredMeshes.push_back(std::move(im.staticMeshes[handle - 1]));
    im.staticMeshes[handle - 1].reset();
    return true;
}

void Renderer::DrawIndexedMesh3D(IndexedMesh3DHandle handle,
                                 const glm::vec3& color,
                                 const glm::mat4& modelTransform) {
    Impl& im = *m_Impl;
    if (!im.initialized || !handle || handle > im.staticMeshes.size() ||
        !im.staticMeshes[handle - 1] || !IsFiniteVector(color) ||
        !IsValidModelTransform(modelTransform)) return;
    const glm::vec3 clamped = glm::clamp(color, glm::vec3(0.0f), glm::vec3(1.0f));
    im.meshInstances.push_back({handle, modelTransform,
        glm::vec4(clamped, 1.0f), {0.0f, 0.5f, 0.0f, 0.0f}});
}

void Renderer::DrawIndexedPbrMesh3D(
    IndexedMesh3DHandle handle, const PBRMaterial& material,
    const glm::mat4& modelTransform) {
    Impl& im = *m_Impl;
    if (!im.initialized || !handle || handle > im.staticMeshes.size() ||
        !im.staticMeshes[handle - 1] || !IsFiniteVector(material.baseColor) ||
        !std::isfinite(material.metallic) || !std::isfinite(material.roughness) ||
        !IsValidModelTransform(modelTransform)) return;
    const glm::vec3 baseColor = glm::clamp(material.baseColor,
        glm::vec3(0.0f), glm::vec3(1.0f));
    im.meshInstances.push_back({handle, modelTransform,
        glm::vec4(baseColor, 1.0f),
        {std::clamp(material.metallic, 0.0f, 1.0f),
         std::clamp(material.roughness, 0.045f, 1.0f), 1.0f, 0.0f}});
}

void Renderer::DrawIndexedMesh3D(std::span<const glm::vec3> vertices,
                                 std::span<const std::uint32_t> indices,
                                 const glm::vec3& color) {
    DrawIndexedMesh3D(vertices, indices, color, glm::mat4(1.0f));
}

void Renderer::DrawIndexedMesh3D(std::span<const glm::vec3> vertices,
                                 std::span<const std::uint32_t> indices,
                                 const glm::vec3& color,
                                 const glm::mat4& modelTransform) {
    if (vertices.size() < 3 || indices.empty() || indices.size() % 3 != 0 ||
        indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        !std::isfinite(color.x) || !std::isfinite(color.y) ||
        !std::isfinite(color.z) ||
        !IsValidModelTransform(modelTransform) ||
        vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        m_Impl->indexedVertices.size() >
            std::numeric_limits<std::uint32_t>::max() - vertices.size() ||
        m_Impl->indexedIndices.size() >
            std::numeric_limits<std::uint32_t>::max() - indices.size())
        return;
    for (const auto& vertex : vertices)
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) ||
            !std::isfinite(vertex.z)) return;
    for (const auto& vertex : vertices)
        if (!IsFiniteVector(TransformPosition(modelTransform, vertex))) return;
    for (std::uint32_t index : indices)
        if (index >= vertices.size()) return;
#ifdef SP_RENDERING_MESH_SHADERS
    const auto firstIndex = static_cast<std::uint32_t>(
        m_Impl->indexedIndices.size());
    const auto vertexOffset = static_cast<std::uint32_t>(
        m_Impl->indexedVertices.size());
    for (const auto& vertex : vertices)
        m_Impl->indexedVertices.push_back(
            {TransformPosition(modelTransform, vertex), {0.0f, 0.0f, 1.0f}});
    for (std::uint32_t index : indices)
        m_Impl->indexedIndices.push_back(vertexOffset + index);
    m_Impl->indexedMeshes.push_back({firstIndex,
        static_cast<std::uint32_t>(indices.size()),
        glm::vec4(glm::clamp(color, glm::vec3(0.0f), glm::vec3(1.0f)), 1.0f),
        {0.0f, 0.5f, 0.0f, 0.0f}});
#else
    for (std::size_t index = 0; index < indices.size(); index += 3)
        m_Impl->geometry3D.DrawTriangle(
            TransformPosition(modelTransform, vertices[indices[index]]),
            TransformPosition(modelTransform, vertices[indices[index + 1]]),
            TransformPosition(modelTransform, vertices[indices[index + 2]]),
            color);
#endif
}

void Renderer::DrawIndexedPbrMesh3D(
    std::span<const glm::vec3> vertices, std::span<const glm::vec3> normals,
    std::span<const std::uint32_t> indices, const PBRMaterial& material) {
    DrawIndexedPbrMesh3D(vertices, normals, indices, material,
                         glm::mat4(1.0f));
}

void Renderer::DrawIndexedPbrMesh3D(
    std::span<const glm::vec3> vertices, std::span<const glm::vec3> normals,
    std::span<const std::uint32_t> indices, const PBRMaterial& material,
    const glm::mat4& modelTransform) {
    if (vertices.size() < 3 || vertices.size() != normals.size() ||
        indices.empty() || indices.size() % 3 != 0 ||
        indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        m_Impl->indexedVertices.size() >
            std::numeric_limits<std::uint32_t>::max() - vertices.size() ||
        m_Impl->indexedIndices.size() >
            std::numeric_limits<std::uint32_t>::max() - indices.size() ||
        !std::isfinite(material.baseColor.x) ||
        !std::isfinite(material.baseColor.y) ||
        !std::isfinite(material.baseColor.z) ||
        !std::isfinite(material.metallic) ||
        !std::isfinite(material.roughness) ||
        !IsValidModelTransform(modelTransform))
        return;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const auto& position = vertices[i];
        const auto& normal = normals[i];
        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
            !std::isfinite(position.z) || !std::isfinite(normal.x) ||
            !std::isfinite(normal.y) || !std::isfinite(normal.z) ||
            glm::dot(normal, normal) <= 1.0e-12f)
            return;
    }
    const glm::mat3 normalTransform = glm::transpose(
        glm::inverse(glm::mat3(modelTransform)));
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (!IsFiniteVector(TransformPosition(modelTransform, vertices[i])))
            return;
        const glm::vec3 transformedNormal = normalTransform * normals[i];
        if (!IsFiniteVector(transformedNormal) ||
            glm::dot(transformedNormal, transformedNormal) <= 1.0e-12f)
            return;
    }
    for (std::uint32_t index : indices)
        if (index >= vertices.size()) return;
#ifdef SP_RENDERING_MESH_SHADERS
    const auto firstIndex = static_cast<std::uint32_t>(
        m_Impl->indexedIndices.size());
    const auto vertexOffset = static_cast<std::uint32_t>(
        m_Impl->indexedVertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i)
        m_Impl->indexedVertices.push_back({
            TransformPosition(modelTransform, vertices[i]),
            glm::normalize(normalTransform * normals[i])});
    for (std::uint32_t index : indices)
        m_Impl->indexedIndices.push_back(vertexOffset + index);
    const glm::vec3 baseColor = glm::clamp(material.baseColor,
        glm::vec3(0.0f), glm::vec3(1.0f));
    m_Impl->indexedMeshes.push_back({firstIndex,
        static_cast<std::uint32_t>(indices.size()), glm::vec4(baseColor, 1.0f),
        {std::clamp(material.metallic, 0.0f, 1.0f),
         std::clamp(material.roughness, 0.045f, 1.0f), 1.0f, 0.0f}});
#else
    for (std::size_t i = 0; i < indices.size(); i += 3)
        m_Impl->geometry3D.DrawPbrTriangle(
            TransformPosition(modelTransform, vertices[indices[i]]),
            TransformPosition(modelTransform, vertices[indices[i + 1]]),
            TransformPosition(modelTransform, vertices[indices[i + 2]]),
            material);
#endif
}

void Renderer::BeginImGui() {
    if (m_Impl->initialized) ImGui::Begin("StonePotatoes Stats");
}
void Renderer::EndImGui() {
    if (m_Impl->initialized) ImGui::End();
}

std::shared_ptr<GPU::VulkanContext> Renderer::GetVulkanContext() const {
    return m_Impl->context;
}

} // namespace StonePotatoes::Rendering

#else

#include <GLFW/glfw3.h>
#include <GL/gl.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl2.h>

#include <cmath>

namespace StonePotatoes::Rendering {

struct Renderer::Impl {
    GLFWwindow* window = nullptr;
    glm::vec2 viewCenter{0.0f, 0.0f};
    float zoom = 1.0f;
    int width = 0, height = 0;
    bool imguiContext = false;
    bool imguiGlfw = false;
    bool imguiOpenGL = false;
    std::vector<std::unique_ptr<IndexedMeshData>> staticMeshes;
    Detail::Renderer2D sprites2D;
    Detail::Renderer3D geometry3D;
};

Renderer::Renderer() : m_Impl(std::make_unique<Impl>()) {}
Renderer::Renderer(std::shared_ptr<GPU::VulkanContext>)
    : Renderer() {}
Renderer::~Renderer() { Shutdown(); }

bool Renderer::Initialize(const Config& cfg) {
    m_Impl->width = cfg.width;
    m_Impl->height = cfg.height;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    m_Impl->window = glfwCreateWindow(cfg.width, cfg.height, cfg.title,
                                      nullptr, nullptr);
    if (!m_Impl->window) {
        STONEPOTATOES_LOG_ERROR("Failed to create GLFW window");
        return false;
    }
    glfwMakeContextCurrent(m_Impl->window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    m_Impl->imguiContext = true;
    ImGui::GetIO();
    ImGui::StyleColorsDark();
    m_Impl->imguiGlfw = ImGui_ImplGlfw_InitForOpenGL(m_Impl->window, true);
    m_Impl->imguiOpenGL = ImGui_ImplOpenGL2_Init();
    if (!m_Impl->imguiGlfw || !m_Impl->imguiOpenGL) {
        Shutdown();
        return false;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POINT_SMOOTH);
    STONEPOTATOES_LOG_INFO("OpenGL fallback renderer initialized: %dx%d",
                           cfg.width, cfg.height);
    return true;
}

void Renderer::Shutdown() {
    if (!m_Impl) return;
    m_Impl->sprites2D.ReleaseUserTextureReferences();
    m_Impl->staticMeshes.clear();
    if (m_Impl->imguiOpenGL) ImGui_ImplOpenGL2_Shutdown();
    m_Impl->imguiOpenGL = false;
    if (m_Impl->imguiGlfw) ImGui_ImplGlfw_Shutdown();
    m_Impl->imguiGlfw = false;
    m_Impl->sprites2D.ShutdownTextures();
    if (m_Impl->imguiContext) ImGui::DestroyContext();
    m_Impl->imguiContext = false;
    if (m_Impl->window) glfwDestroyWindow(m_Impl->window);
    m_Impl->window = nullptr;
}

bool Renderer::ShouldClose() const {
    return !m_Impl->window || glfwWindowShouldClose(m_Impl->window);
}

void Renderer::BeginFrame() {
    if (!m_Impl->window) return;
    glfwPollEvents();
    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    m_Impl->sprites2D.CollectDestroyedTextures();
    glClearColor(0.1f, 0.1f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(0, 0, m_Impl->width, m_Impl->height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    const float aspect = static_cast<float>(m_Impl->width) / m_Impl->height;
    const float h = 2.0f / m_Impl->zoom;
    const float w = h * aspect;
    glOrtho(m_Impl->viewCenter.x - w / 2, m_Impl->viewCenter.x + w / 2,
            m_Impl->viewCenter.y - h / 2, m_Impl->viewCenter.y + h / 2,
            -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

bool Renderer::EndFrame() {
    if (!m_Impl->window) return false;
    m_Impl->geometry3D.Flush(ImGui::GetBackgroundDrawList(),
                             {ImGui::GetIO().DisplaySize.x,
                              ImGui::GetIO().DisplaySize.y});
    m_Impl->sprites2D.Flush(ImGui::GetBackgroundDrawList(),
                            {ImGui::GetIO().DisplaySize.x,
                             ImGui::GetIO().DisplaySize.y});
    ImGui::Render();
    ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(m_Impl->window);
    return true;
}

void Renderer::SetView(float centerX, float centerY, float zoom) {
    m_Impl->viewCenter = {centerX, centerY};
    m_Impl->zoom = zoom;
    m_Impl->sprites2D.SetView(centerX, centerY, zoom);
}

Renderer::Texture2DHandle Renderer::CreateTexture2D(
    int width, int height, std::span<const std::uint8_t> rgba8) {
    if (!m_Impl->imguiContext || !m_Impl->window)
        return InvalidTexture2D;
    return m_Impl->sprites2D.CreateTexture(width, height, rgba8.data(),
                                           rgba8.size());
}

bool Renderer::DestroyTexture2D(Texture2DHandle texture) {
    return m_Impl->imguiContext && m_Impl->sprites2D.DestroyTexture(texture);
}

void Renderer::DrawSprite2D(Texture2DHandle texture, const glm::vec2& center,
                            const glm::vec2& size, const glm::vec4& uvRect,
                            float rotationRadians, const glm::vec4& tint,
                            int layer) {
    if (m_Impl->imguiContext)
        m_Impl->sprites2D.QueueSprite(texture, center, size, uvRect,
                                       rotationRadians, tint, layer);
}

void Renderer::DrawPoint(float x, float y, float radius,
                         const glm::vec3& color) {
    glColor3f(color.r, color.g, color.b);
    glPointSize(radius * 10.0f);
    glBegin(GL_POINTS);
    glVertex2f(x, y);
    glEnd();
}

void Renderer::DrawCircle(float x, float y, float radius,
                          const glm::vec3& color) {
    glColor3f(color.r, color.g, color.b);
    glLineWidth(2.0f);
    glBegin(GL_LINE_LOOP);
    constexpr int segments = 32;
    constexpr float tau = 6.28318530718f;
    for (int i = 0; i < segments; ++i) {
        const float angle = i * tau / segments;
        glVertex2f(x + std::cos(angle) * radius,
                   y + std::sin(angle) * radius);
    }
    glEnd();
}

bool Renderer::SetCamera3D(const glm::vec3& position,
                           const glm::vec3& target, const glm::vec3& up,
                           float verticalFovRadians, float nearPlane,
                           float farPlane) {
    return m_Impl->geometry3D.SetCamera(position, target, up,
                                        verticalFovRadians, nearPlane,
                                        farPlane);
}

void Renderer::DrawTriangle3D(const glm::vec3& a, const glm::vec3& b,
                              const glm::vec3& c, const glm::vec3& color) {
    m_Impl->geometry3D.DrawTriangle(a, b, c, color);
}

void Renderer::SetPbrLighting3D(const glm::vec3& lightDirection,
                                const glm::vec3& lightRadiance,
                                const glm::vec3& ambientRadiance) {
    m_Impl->geometry3D.SetPbrLighting(lightDirection, lightRadiance,
                                      ambientRadiance);
}

void Renderer::DrawPbrTriangle3D(const glm::vec3& a, const glm::vec3& b,
                                 const glm::vec3& c,
                                 const PBRMaterial& material) {
    m_Impl->geometry3D.DrawPbrTriangle(a, b, c, material);
}

Renderer::IndexedMesh3DHandle Renderer::CreateIndexedMesh3D(
    std::span<const glm::vec3> vertices,
    std::span<const std::uint32_t> indices) {
    if (!m_Impl->window || vertices.size() < 3 || indices.empty() ||
        indices.size() % 3 != 0 ||
        m_Impl->staticMeshes.size() >=
            std::numeric_limits<IndexedMesh3DHandle>::max() - 1)
        return InvalidIndexedMesh3D;
    for (const auto& vertex : vertices)
        if (!IsFiniteVector(vertex)) return InvalidIndexedMesh3D;
    for (const auto index : indices)
        if (index >= vertices.size()) return InvalidIndexedMesh3D;
    auto mesh = std::make_unique<IndexedMeshData>();
    mesh->vertices.assign(vertices.begin(), vertices.end());
    mesh->indices.assign(indices.begin(), indices.end());
    m_Impl->staticMeshes.push_back(std::move(mesh));
    return static_cast<IndexedMesh3DHandle>(m_Impl->staticMeshes.size());
}

Renderer::IndexedMesh3DHandle Renderer::CreateIndexedPbrMesh3D(
    std::span<const glm::vec3> vertices, std::span<const glm::vec3> normals,
    std::span<const std::uint32_t> indices) {
    if (!m_Impl->window || vertices.size() < 3 || vertices.size() != normals.size() ||
        indices.empty() || indices.size() % 3 != 0 ||
        m_Impl->staticMeshes.size() >=
            std::numeric_limits<IndexedMesh3DHandle>::max() - 1)
        return InvalidIndexedMesh3D;
    for (std::size_t i = 0; i < vertices.size(); ++i)
        if (!IsFiniteVector(vertices[i]) || !IsFiniteVector(normals[i]) ||
            glm::dot(normals[i], normals[i]) <= 1.0e-12f)
            return InvalidIndexedMesh3D;
    for (const auto index : indices)
        if (index >= vertices.size()) return InvalidIndexedMesh3D;
    auto mesh = std::make_unique<IndexedMeshData>();
    mesh->vertices.assign(vertices.begin(), vertices.end());
    mesh->normals.assign(normals.begin(), normals.end());
    mesh->indices.assign(indices.begin(), indices.end());
    mesh->pbr = true;
    m_Impl->staticMeshes.push_back(std::move(mesh));
    return static_cast<IndexedMesh3DHandle>(m_Impl->staticMeshes.size());
}

bool Renderer::DestroyIndexedMesh3D(IndexedMesh3DHandle handle) {
    if (!handle || handle > m_Impl->staticMeshes.size() ||
        !m_Impl->staticMeshes[handle - 1]) return false;
    m_Impl->staticMeshes[handle - 1].reset();
    return true;
}

void Renderer::DrawIndexedMesh3D(IndexedMesh3DHandle handle,
                                 const glm::vec3& color,
                                 const glm::mat4& modelTransform) {
    if (!m_Impl->window || !handle || handle > m_Impl->staticMeshes.size() ||
        !m_Impl->staticMeshes[handle - 1] || !IsFiniteVector(color) ||
        !IsValidModelTransform(modelTransform)) return;
    const auto& mesh = *m_Impl->staticMeshes[handle - 1];
    DrawIndexedMesh3D(mesh.vertices, mesh.indices, color, modelTransform);
}

void Renderer::DrawIndexedPbrMesh3D(
    IndexedMesh3DHandle handle, const PBRMaterial& material,
    const glm::mat4& modelTransform) {
    if (!m_Impl->window || !handle || handle > m_Impl->staticMeshes.size() ||
        !m_Impl->staticMeshes[handle - 1] ||
        !m_Impl->staticMeshes[handle - 1]->pbr) return;
    const auto& mesh = *m_Impl->staticMeshes[handle - 1];
    DrawIndexedPbrMesh3D(mesh.vertices, mesh.normals, mesh.indices,
                         material, modelTransform);
}

void Renderer::DrawIndexedMesh3D(std::span<const glm::vec3> vertices,
                                 std::span<const std::uint32_t> indices,
                                 const glm::vec3& color) {
    DrawIndexedMesh3D(vertices, indices, color, glm::mat4(1.0f));
}

void Renderer::DrawIndexedMesh3D(std::span<const glm::vec3> vertices,
                                 std::span<const std::uint32_t> indices,
                                 const glm::vec3& color,
                                 const glm::mat4& modelTransform) {
    if (vertices.size() < 3 || indices.empty() || indices.size() % 3 != 0 ||
        !std::isfinite(color.x) || !std::isfinite(color.y) ||
        !std::isfinite(color.z) || !IsValidModelTransform(modelTransform))
        return;
    for (const auto& vertex : vertices)
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) ||
            !std::isfinite(vertex.z)) return;
    for (const auto& vertex : vertices)
        if (!IsFiniteVector(TransformPosition(modelTransform, vertex))) return;
    for (std::uint32_t index : indices)
        if (index >= vertices.size()) return;
    for (std::size_t index = 0; index < indices.size(); index += 3)
        m_Impl->geometry3D.DrawTriangle(
            TransformPosition(modelTransform, vertices[indices[index]]),
            TransformPosition(modelTransform, vertices[indices[index + 1]]),
            TransformPosition(modelTransform, vertices[indices[index + 2]]),
            color);
}

void Renderer::DrawIndexedPbrMesh3D(
    std::span<const glm::vec3> vertices, std::span<const glm::vec3> normals,
    std::span<const std::uint32_t> indices, const PBRMaterial& material) {
    DrawIndexedPbrMesh3D(vertices, normals, indices, material,
                         glm::mat4(1.0f));
}

void Renderer::DrawIndexedPbrMesh3D(
    std::span<const glm::vec3> vertices, std::span<const glm::vec3> normals,
    std::span<const std::uint32_t> indices, const PBRMaterial& material,
    const glm::mat4& modelTransform) {
    if (vertices.size() < 3 || vertices.size() != normals.size() ||
        indices.empty() || indices.size() % 3 != 0 ||
        !IsValidModelTransform(modelTransform))
        return;
    for (std::uint32_t index : indices)
        if (index >= vertices.size()) return;
    for (std::size_t i = 0; i < indices.size(); i += 3)
        m_Impl->geometry3D.DrawPbrTriangle(
            TransformPosition(modelTransform, vertices[indices[i]]),
            TransformPosition(modelTransform, vertices[indices[i + 1]]),
            TransformPosition(modelTransform, vertices[indices[i + 2]]),
            material);
}

void Renderer::BeginImGui() {
    if (m_Impl->window) ImGui::Begin("StonePotatoes Stats");
}
void Renderer::EndImGui() {
    if (m_Impl->window) ImGui::End();
}
std::shared_ptr<GPU::VulkanContext> Renderer::GetVulkanContext() const {
    return {};
}

} // namespace StonePotatoes::Rendering

#endif
