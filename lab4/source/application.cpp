// application.cpp
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include "application.hpp"
#include <imgui.h>
#include <vector>
#include <fstream>
#include <iostream>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "graphics_internal.hpp"

namespace application {

    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec2 texCoord;
    };

    struct MeshData {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VmaAllocation vertexAlloc = VK_NULL_HANDLE;
        VkBuffer indexBuffer = VK_NULL_HANDLE;
        VmaAllocation indexAlloc = VK_NULL_HANDLE;
    };

    static glm::vec2 makePlanarUV(const glm::vec3& p) {
        return glm::vec2(p.x * 0.5f + 0.5f, 1.0f - (p.y * 0.5f + 0.5f));
    }

    const std::vector<Vertex> octaVertices = {
        {{ 0.0f,  1.0f,  0.0f}, glm::normalize(glm::vec3(0.0f,  1.0f,  0.0f)), makePlanarUV({ 0.0f,  1.0f,  0.0f})},
        {{ 1.0f,  0.0f,  0.0f}, glm::normalize(glm::vec3(1.0f,  0.0f,  0.0f)), makePlanarUV({ 1.0f,  0.0f,  0.0f})},
        {{ 0.0f,  0.0f,  1.0f}, glm::normalize(glm::vec3(0.0f,  0.0f,  1.0f)), makePlanarUV({ 0.0f,  0.0f,  1.0f})},
        {{-1.0f,  0.0f,  0.0f}, glm::normalize(glm::vec3(-1.0f,  0.0f,  0.0f)), makePlanarUV({-1.0f,  0.0f,  0.0f})},
        {{ 0.0f,  0.0f, -1.0f}, glm::normalize(glm::vec3(0.0f,  0.0f, -1.0f)), makePlanarUV({ 0.0f,  0.0f, -1.0f})},
        {{ 0.0f, -1.0f,  0.0f}, glm::normalize(glm::vec3(0.0f, -1.0f,  0.0f)), makePlanarUV({ 0.0f, -1.0f,  0.0f})}
    };

    const std::vector<uint32_t> octaIndices = {
        0, 1, 2,  0, 2, 3,  0, 3, 4,  0, 4, 1,
        5, 2, 1,  5, 3, 2,  5, 4, 3,  5, 1, 4
    };

    const std::vector<Vertex> floorVertices = {
        {{-6.0f, -1.5f, -6.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
        {{ 6.0f, -1.5f, -6.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
        {{ 6.0f, -1.5f,  6.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
        {{-6.0f, -1.5f,  6.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}}
    };

    const std::vector<uint32_t> floorIndices = {
        0, 2, 1,  0, 3, 2
    };

    struct UniformData {
        glm::mat4 viewProj;
        glm::mat4 model;
        glm::mat4 lightSpaceMatrix;
        glm::vec3 lightDirection;
        float lightIntensity;
        glm::vec3 lightColor;
        float padding1;
        glm::vec3 ambientColor;
        float padding2;
        glm::vec3 specularColor;
        float shininess;
        glm::vec3 cameraPos;
        float padding3;
    };

    struct ShadowUBO {
        glm::mat4 lightSpaceMatrix;
        glm::mat4 model;
    };

    glm::vec3 cameraPos = glm::vec3(0.0f, 2.0f, 6.0f);
    float cameraYaw = -90.0f;
    float cameraPitch = -15.0f;
    float cameraFov = 45.0f;

    glm::vec3 objectRotation = glm::vec3(0.0f, 0.0f, 0.0f);

    glm::vec3 lightDirection = glm::vec3(-0.5f, -1.0f, -0.3f);
    glm::vec3 lightColor = glm::vec3(1.0f, 1.0f, 1.0f);
    float lightIntensity = 1.0f;

    glm::vec3 ambientColor = glm::vec3(0.15f, 0.15f, 0.15f);
    glm::vec3 specularColor = glm::vec3(1.0f, 1.0f, 1.0f);
    float shininess = 32.0f;

    float shadowOrthoSize = 6.0f;
    float depthBiasConstant = 0.0f;
    float depthBiasSlope = 0.0f;

    const uint32_t shadowMapSize = 2048;
    const VkFormat shadowFormat = VK_FORMAT_D32_SFLOAT;
    const uint32_t objectCount = 2;

    MeshData octaMesh{ octaVertices, octaIndices };
    MeshData floorMesh{ floorVertices, floorIndices };

    VkCommandPool uploadCommandPool = VK_NULL_HANDLE;

    VkBuffer dynamicUniformBuffer = VK_NULL_HANDLE;
    VmaAllocation dynamicUniformAlloc = VK_NULL_HANDLE;
    VmaAllocationInfo dynamicUniformMapInfo{};
    VkDeviceSize dynamicAlignment = 0;

    VkBuffer shadowUniformBuffer = VK_NULL_HANDLE;
    VmaAllocation shadowUniformAlloc = VK_NULL_HANDLE;
    VmaAllocationInfo shadowUniformMapInfo{};
    VkDeviceSize shadowDynamicAlignment = 0;

    VkImage textureImage = VK_NULL_HANDLE;
    VmaAllocation textureAlloc = VK_NULL_HANDLE;
    VkImageView textureImageView = VK_NULL_HANDLE;
    VkSampler textureSampler = VK_NULL_HANDLE;

    VkImage shadowImage = VK_NULL_HANDLE;
    VmaAllocation shadowAlloc = VK_NULL_HANDLE;
    VkImageView shadowImageView = VK_NULL_HANDLE;
    VkSampler shadowSampler = VK_NULL_HANDLE;

    VkDescriptorSetLayout shadowDescriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool shadowDescriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet shadowDescriptorSet = VK_NULL_HANDLE;
    VkPipelineLayout shadowPipelineLayout = VK_NULL_HANDLE;
    VkPipeline shadowPipeline = VK_NULL_HANDLE;

    VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;

    PFN_vkCmdBeginRenderingKHR pfnCmdBeginRendering = nullptr;
    PFN_vkCmdEndRenderingKHR pfnCmdEndRendering = nullptr;

    double startTime = 0.0;

    std::string resolvePath(const std::string& filename) {
        std::ifstream test(filename, std::ios::binary);
        if (test.good()) return filename;
#ifdef SHADER_SOURCE_DIR
        std::string alt = std::string(SHADER_SOURCE_DIR) + "/" + filename;
        std::ifstream testAlt(alt, std::ios::binary);
        if (testAlt.good()) return alt;
#endif
#ifdef ASSET_SOURCE_DIR
        std::string alt2 = std::string(ASSET_SOURCE_DIR) + "/" + filename;
        std::ifstream testAlt2(alt2, std::ios::binary);
        if (testAlt2.good()) return alt2;
#endif
        return filename;
    }

    std::vector<char> readFile(const std::string& filename) {
        std::string fullPath = resolvePath(filename);
        std::ifstream file(fullPath, std::ios::ate | std::ios::binary);
        if (!file.is_open()) return {};
        const std::streampos end = file.tellg();
        if (end <= 0) return {};

        const size_t fileSize = static_cast<size_t>(end);
        if (fileSize % sizeof(uint32_t) != 0) {
            std::cerr << "Invalid SPIR-V file size: " << fullPath << '\n';
            return {};
        }

        std::vector<char> buffer(fileSize);
        file.seekg(0, std::ios::beg);
        if (!file.read(buffer.data(), static_cast<std::streamsize>(fileSize))) {
            std::cerr << "Failed to read file: " << fullPath << '\n';
            return {};
        }
        return buffer;
    }

    VkCommandBuffer beginSingleTimeCommands() {
        auto& ctx = graphics::internal::context;
        VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandPool = uploadCommandPool;
        allocInfo.commandBufferCount = 1;

        VkCommandBuffer cmd;
        vkAllocateCommandBuffers(ctx.device, &allocInfo, &cmd);

        VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cmd, &beginInfo);
        return cmd;
    }

    void endSingleTimeCommands(VkCommandBuffer cmd) {
        auto& ctx = graphics::internal::context;
        vkEndCommandBuffer(cmd);

        VkSubmitInfo submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &cmd;

        vkQueueSubmit(ctx.graphics_queue, 1, &submitInfo, VK_NULL_HANDLE);
        vkQueueWaitIdle(ctx.graphics_queue);
        vkFreeCommandBuffers(ctx.device, uploadCommandPool, 1, &cmd);
    }

    void uploadBufferToVRAM(const void* srcData, VkDeviceSize size, VkBufferUsageFlags usage,
        VkBuffer& dstBuffer, VmaAllocation& dstAlloc) {
        auto& ctx = graphics::internal::context;

        VkBufferCreateInfo stagingInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        stagingInfo.size = size;
        stagingInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

        VmaAllocationCreateInfo stagingAllocInfo{};
        stagingAllocInfo.usage = VMA_MEMORY_USAGE_AUTO;
        stagingAllocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        VkBuffer stagingBuffer;
        VmaAllocation stagingAlloc;
        VmaAllocationInfo stagingMapInfo;
        vmaCreateBuffer(ctx.allocator, &stagingInfo, &stagingAllocInfo,
            &stagingBuffer, &stagingAlloc, &stagingMapInfo);
        memcpy(stagingMapInfo.pMappedData, srcData, static_cast<size_t>(size));

        VkBufferCreateInfo gpuInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        gpuInfo.size = size;
        gpuInfo.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

        VmaAllocationCreateInfo gpuAllocInfo{};
        gpuAllocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;

        vmaCreateBuffer(ctx.allocator, &gpuInfo, &gpuAllocInfo,
            &dstBuffer, &dstAlloc, nullptr);

        VkCommandBuffer cmd = beginSingleTimeCommands();
        VkBufferCopy copyRegion{ 0, 0, size };
        vkCmdCopyBuffer(cmd, stagingBuffer, dstBuffer, 1, &copyRegion);
        endSingleTimeCommands(cmd);

        vmaDestroyBuffer(ctx.allocator, stagingBuffer, stagingAlloc);
    }

    void uploadMesh(MeshData& mesh) {
        uploadBufferToVRAM(mesh.vertices.data(), mesh.vertices.size() * sizeof(Vertex),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, mesh.vertexBuffer, mesh.vertexAlloc);
        uploadBufferToVRAM(mesh.indices.data(), mesh.indices.size() * sizeof(uint32_t),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT, mesh.indexBuffer, mesh.indexAlloc);
    }

    void destroyMesh(MeshData& mesh) {
        auto& ctx = graphics::internal::context;
        if (mesh.indexBuffer != VK_NULL_HANDLE) {
            vmaDestroyBuffer(ctx.allocator, mesh.indexBuffer, mesh.indexAlloc);
            mesh.indexBuffer = VK_NULL_HANDLE;
            mesh.indexAlloc = VK_NULL_HANDLE;
        }
        if (mesh.vertexBuffer != VK_NULL_HANDLE) {
            vmaDestroyBuffer(ctx.allocator, mesh.vertexBuffer, mesh.vertexAlloc);
            mesh.vertexBuffer = VK_NULL_HANDLE;
            mesh.vertexAlloc = VK_NULL_HANDLE;
        }
    }

    bool createTextureFromFile(const std::string& path) {
        auto& ctx = graphics::internal::context;

        int texWidth = 0, texHeight = 0, texChannels = 0;
        std::string fullPath = resolvePath(path);
        stbi_uc* pixels = stbi_load(fullPath.c_str(), &texWidth, &texHeight, &texChannels, STBI_rgb_alpha);
        if (!pixels) {
            std::cerr << "Failed to load texture image: " << fullPath << "\n";
            return false;
        }

        VkDeviceSize imageSize = static_cast<VkDeviceSize>(texWidth) * texHeight * 4;

        VkBufferCreateInfo stagingInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        stagingInfo.size = imageSize;
        stagingInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

        VmaAllocationCreateInfo stagingAllocInfo{};
        stagingAllocInfo.usage = VMA_MEMORY_USAGE_AUTO;
        stagingAllocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        VkBuffer stagingBuffer;
        VmaAllocation stagingAlloc;
        VmaAllocationInfo stagingMapInfo;
        vmaCreateBuffer(ctx.allocator, &stagingInfo, &stagingAllocInfo,
            &stagingBuffer, &stagingAlloc, &stagingMapInfo);
        memcpy(stagingMapInfo.pMappedData, pixels, static_cast<size_t>(imageSize));
        stbi_image_free(pixels);

        VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.extent = { static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight), 1 };
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.format = VK_FORMAT_R8G8B8A8_SRGB;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VmaAllocationCreateInfo imageAllocInfo{};
        imageAllocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
        vmaCreateImage(ctx.allocator, &imageInfo, &imageAllocInfo, &textureImage, &textureAlloc, nullptr);

        VkCommandBuffer cmd = beginSingleTimeCommands();

        VkImageMemoryBarrier toTransfer{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.image = textureImage;
        toTransfer.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &toTransfer);

        VkBufferImageCopy region{};
        region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        region.imageExtent = { static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight), 1 };
        vkCmdCopyBufferToImage(cmd, stagingBuffer, textureImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        VkImageMemoryBarrier toShaderRead{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        toShaderRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toShaderRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        toShaderRead.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.image = textureImage;
        toShaderRead.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        toShaderRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toShaderRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &toShaderRead);

        endSingleTimeCommands(cmd);
        vmaDestroyBuffer(ctx.allocator, stagingBuffer, stagingAlloc);

        VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        viewInfo.image = textureImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = VK_FORMAT_R8G8B8A8_SRGB;
        viewInfo.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        vkCreateImageView(ctx.device, &viewInfo, nullptr, &textureImageView);

        VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        vkCreateSampler(ctx.device, &samplerInfo, nullptr, &textureSampler);

        return true;
    }

    void createShadowResources() {
        auto& ctx = graphics::internal::context;

        VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.extent = { shadowMapSize, shadowMapSize, 1 };
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.format = shadowFormat;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
        vmaCreateImage(ctx.allocator, &imageInfo, &allocInfo, &shadowImage, &shadowAlloc, nullptr);

        VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        viewInfo.image = shadowImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = shadowFormat;
        viewInfo.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
        vkCreateImageView(ctx.device, &viewInfo, nullptr, &shadowImageView);

        VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        samplerInfo.compareEnable = VK_TRUE;
        samplerInfo.compareOp = VK_COMPARE_OP_LESS;
        vkCreateSampler(ctx.device, &samplerInfo, nullptr, &shadowSampler);
    }

    VkDeviceSize alignUniformSize(VkDeviceSize size, VkDeviceSize minAlign) {
        return minAlign > 0 ? ((size + minAlign - 1) & ~(minAlign - 1)) : size;
    }

    void shutdown();

    bool initialize() {
        auto& ctx = graphics::internal::context;

        auto failInit = [&]() {
            // shutdown() safely handles partially initialized resources.
            shutdown();
            return false;
            };

        if (ctx.device == VK_NULL_HANDLE || ctx.allocator == VK_NULL_HANDLE ||
            ctx.graphics_queue == VK_NULL_HANDLE) {
            std::cerr << "Vulkan context is not initialized.\n";
            return false;
        }

        startTime = glfwGetTime();

        VkCommandPoolCreateInfo poolCreateInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        poolCreateInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolCreateInfo.queueFamilyIndex = ctx.graphics_queue_index;
        const VkResult poolResult = vkCreateCommandPool(
            ctx.device, &poolCreateInfo, nullptr, &uploadCommandPool);
        if (poolResult != VK_SUCCESS) {
            std::cerr << "Failed to create upload command pool: " << poolResult << '\n';
            return failInit();
        }

        pfnCmdBeginRendering = reinterpret_cast<PFN_vkCmdBeginRenderingKHR>(
            vkGetDeviceProcAddr(ctx.device, "vkCmdBeginRenderingKHR"));
        if (!pfnCmdBeginRendering) {
            pfnCmdBeginRendering = reinterpret_cast<PFN_vkCmdBeginRenderingKHR>(
                vkGetDeviceProcAddr(ctx.device, "vkCmdBeginRendering"));
        }
        pfnCmdEndRendering = reinterpret_cast<PFN_vkCmdEndRenderingKHR>(
            vkGetDeviceProcAddr(ctx.device, "vkCmdEndRenderingKHR"));
        if (!pfnCmdEndRendering) {
            pfnCmdEndRendering = reinterpret_cast<PFN_vkCmdEndRenderingKHR>(
                vkGetDeviceProcAddr(ctx.device, "vkCmdEndRendering"));
        }
        if (!pfnCmdBeginRendering || !pfnCmdEndRendering) {
#ifdef _WIN32
            OutputDebugStringA("ERR: dynamic rendering null\n");
#endif
            std::cerr << "Dynamic rendering functions not available!\n";
            return failInit();
        }

        auto shadowVertCode = readFile("shaders/shadow.vert.spv");
        auto vertCode = readFile("shaders/shader.vert.spv");
        auto fragCode = readFile("shaders/shader.frag.spv");
        if (shadowVertCode.empty() || vertCode.empty() || fragCode.empty()) {
#ifdef _WIN32
            OutputDebugStringA("ERR: shaders not found\n");
#endif
            std::cerr << "Shaders not found! Current dir must contain shaders/*.spv\n";
            return failInit();
        }

        if (!createTextureFromFile("textures/albedo.png")) {
#ifdef _WIN32
            OutputDebugStringA("ERR: albedo.png not found\n");
#endif
            return failInit();
        }
        createShadowResources();

        uploadMesh(octaMesh);
        uploadMesh(floorMesh);

        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(ctx.physical_device, &props);
        VkDeviceSize minAlign = props.limits.minUniformBufferOffsetAlignment;

        dynamicAlignment = alignUniformSize(sizeof(UniformData), minAlign);
        shadowDynamicAlignment = alignUniformSize(sizeof(ShadowUBO), minAlign);

        VkBufferCreateInfo dynBufInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        dynBufInfo.size = dynamicAlignment * objectCount;
        dynBufInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;

        VmaAllocationCreateInfo dynAllocInfo{};
        dynAllocInfo.usage = VMA_MEMORY_USAGE_AUTO;
        dynAllocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        vmaCreateBuffer(ctx.allocator, &dynBufInfo, &dynAllocInfo,
            &dynamicUniformBuffer, &dynamicUniformAlloc, &dynamicUniformMapInfo);

        VkBufferCreateInfo shBufInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        shBufInfo.size = shadowDynamicAlignment * objectCount;
        shBufInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;

        vmaCreateBuffer(ctx.allocator, &shBufInfo, &dynAllocInfo,
            &shadowUniformBuffer, &shadowUniformAlloc, &shadowUniformMapInfo);

        VkDescriptorSetLayoutBinding shBinding{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr };
        VkDescriptorSetLayoutCreateInfo shLayoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        shLayoutInfo.bindingCount = 1;
        shLayoutInfo.pBindings = &shBinding;
        vkCreateDescriptorSetLayout(ctx.device, &shLayoutInfo, nullptr, &shadowDescriptorSetLayout);

        VkDescriptorPoolSize shPoolSize{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1 };
        VkDescriptorPoolCreateInfo shPoolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        shPoolInfo.poolSizeCount = 1;
        shPoolInfo.pPoolSizes = &shPoolSize;
        shPoolInfo.maxSets = 1;
        vkCreateDescriptorPool(ctx.device, &shPoolInfo, nullptr, &shadowDescriptorPool);

        VkDescriptorSetAllocateInfo shAllocInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        shAllocInfo.descriptorPool = shadowDescriptorPool;
        shAllocInfo.descriptorSetCount = 1;
        shAllocInfo.pSetLayouts = &shadowDescriptorSetLayout;
        vkAllocateDescriptorSets(ctx.device, &shAllocInfo, &shadowDescriptorSet);

        VkDescriptorBufferInfo shBufferDesc{ shadowUniformBuffer, 0, sizeof(ShadowUBO) };
        VkWriteDescriptorSet shWrite{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        shWrite.dstSet = shadowDescriptorSet;
        shWrite.dstBinding = 0;
        shWrite.descriptorCount = 1;
        shWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        shWrite.pBufferInfo = &shBufferDesc;
        vkUpdateDescriptorSets(ctx.device, 1, &shWrite, 0, nullptr);

        VkPipelineLayoutCreateInfo shPipeLayoutInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        shPipeLayoutInfo.setLayoutCount = 1;
        shPipeLayoutInfo.pSetLayouts = &shadowDescriptorSetLayout;
        vkCreatePipelineLayout(ctx.device, &shPipeLayoutInfo, nullptr, &shadowPipelineLayout);

        VkDescriptorSetLayoutBinding bindings[3]{};
        bindings[0] = { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
        bindings[1] = { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
        bindings[2] = { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };

        VkDescriptorSetLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        layoutInfo.bindingCount = 3;
        layoutInfo.pBindings = bindings;
        vkCreateDescriptorSetLayout(ctx.device, &layoutInfo, nullptr, &descriptorSetLayout);

        VkDescriptorPoolSize poolSizes[2]{
            { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1 },
            { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 }
        };
        VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        poolInfo.poolSizeCount = 2;
        poolInfo.pPoolSizes = poolSizes;
        poolInfo.maxSets = 1;
        vkCreateDescriptorPool(ctx.device, &poolInfo, nullptr, &descriptorPool);

        VkDescriptorSetAllocateInfo allocInfoSet{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        allocInfoSet.descriptorPool = descriptorPool;
        allocInfoSet.descriptorSetCount = 1;
        allocInfoSet.pSetLayouts = &descriptorSetLayout;
        vkAllocateDescriptorSets(ctx.device, &allocInfoSet, &descriptorSet);

        VkDescriptorBufferInfo dynBufferDesc{ dynamicUniformBuffer, 0, sizeof(UniformData) };
        VkDescriptorImageInfo albedoDesc{ textureSampler, textureImageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo shadowDesc{ shadowSampler, shadowImageView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };

        VkWriteDescriptorSet writes[3]{};
        writes[0] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &dynBufferDesc, nullptr };
        writes[1] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &albedoDesc, nullptr, nullptr };
        writes[2] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shadowDesc, nullptr, nullptr };
        vkUpdateDescriptorSets(ctx.device, 3, writes, 0, nullptr);

        VkPipelineLayoutCreateInfo pipelineLayoutInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        pipelineLayoutInfo.setLayoutCount = 1;
        pipelineLayoutInfo.pSetLayouts = &descriptorSetLayout;
        vkCreatePipelineLayout(ctx.device, &pipelineLayoutInfo, nullptr, &pipelineLayout);

        auto createModule = [&](const std::vector<char>& code) -> VkShaderModule {
            if (code.empty() || code.size() % sizeof(uint32_t) != 0) {
                return VK_NULL_HANDLE;
            }

            VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
            info.codeSize = code.size();
            info.pCode = reinterpret_cast<const uint32_t*>(code.data());

            VkShaderModule mod = VK_NULL_HANDLE;
            const VkResult result = vkCreateShaderModule(ctx.device, &info, nullptr, &mod);
            if (result != VK_SUCCESS) {
                std::cerr << "Failed to create shader module: " << result << '\n';
                return VK_NULL_HANDLE;
            }
            return mod;
            };

        VkShaderModule shadowVertMod = createModule(shadowVertCode);
        VkShaderModule vertMod = createModule(vertCode);
        VkShaderModule fragMod = createModule(fragCode);

        if (shadowVertMod == VK_NULL_HANDLE || vertMod == VK_NULL_HANDLE ||
            fragMod == VK_NULL_HANDLE) {
            if (shadowVertMod != VK_NULL_HANDLE) vkDestroyShaderModule(ctx.device, shadowVertMod, nullptr);
            if (vertMod != VK_NULL_HANDLE) vkDestroyShaderModule(ctx.device, vertMod, nullptr);
            if (fragMod != VK_NULL_HANDLE) vkDestroyShaderModule(ctx.device, fragMod, nullptr);
            return failInit();
        }

        VkVertexInputBindingDescription bindingDesc{ 0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX };
        VkVertexInputAttributeDescription attrDescs[3] = {
            { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, pos) },
            { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal) },
            { 2, 0, VK_FORMAT_R32G32_SFLOAT,    offsetof(Vertex, texCoord) }
        };

        VkPipelineVertexInputStateCreateInfo vertexInput{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &bindingDesc;
        vertexInput.vertexAttributeDescriptionCount = 3;
        vertexInput.pVertexAttributeDescriptions = attrDescs;

        VkPipelineInputAssemblyStateCreateInfo inputAssembly{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo viewportState{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
        viewportState.viewportCount = 1;
        viewportState.scissorCount = 1;

        VkPipelineMultisampleStateCreateInfo multisampling{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkDynamicState dynamicStates[] = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
            VK_DYNAMIC_STATE_DEPTH_BIAS
        };
        VkPipelineDynamicStateCreateInfo dynamicState{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
        dynamicState.dynamicStateCount = 3;
        dynamicState.pDynamicStates = dynamicStates;

        VkPipelineShaderStageCreateInfo shadowStage{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
        shadowStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
        shadowStage.module = shadowVertMod;
        shadowStage.pName = "main";

        VkPipelineRasterizationStateCreateInfo shadowRaster{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        shadowRaster.polygonMode = VK_POLYGON_MODE_FILL;
        shadowRaster.cullMode = VK_CULL_MODE_NONE;
        shadowRaster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        shadowRaster.depthBiasEnable = VK_TRUE;
        shadowRaster.lineWidth = 1.0f;

        VkPipelineDepthStencilStateCreateInfo shadowDepth{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
        shadowDepth.depthTestEnable = VK_TRUE;
        shadowDepth.depthWriteEnable = VK_TRUE;
        shadowDepth.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineRenderingCreateInfo shadowRenderingInfo{ VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
        shadowRenderingInfo.depthAttachmentFormat = shadowFormat;

        VkGraphicsPipelineCreateInfo shadowPipeInfo{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
        shadowPipeInfo.pNext = &shadowRenderingInfo;
        shadowPipeInfo.stageCount = 1;
        shadowPipeInfo.pStages = &shadowStage;
        shadowPipeInfo.pVertexInputState = &vertexInput;
        shadowPipeInfo.pInputAssemblyState = &inputAssembly;
        shadowPipeInfo.pViewportState = &viewportState;
        shadowPipeInfo.pRasterizationState = &shadowRaster;
        shadowPipeInfo.pMultisampleState = &multisampling;
        shadowPipeInfo.pDepthStencilState = &shadowDepth;
        shadowPipeInfo.pDynamicState = &dynamicState;
        shadowPipeInfo.layout = shadowPipelineLayout;
        VkResult shadowPipelineResult = vkCreateGraphicsPipelines(
            ctx.device, VK_NULL_HANDLE, 1, &shadowPipeInfo, nullptr, &shadowPipeline);


        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertMod, "main", nullptr };
        stages[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragMod, "main", nullptr };

        VkPipelineRasterizationStateCreateInfo rasterizer{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
        rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterizer.lineWidth = 1.0f;

        VkPipelineDepthStencilStateCreateInfo depthStencil{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
        depthStencil.depthTestEnable = VK_TRUE;
        depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.colorWriteMask = 0xf;

        VkPipelineColorBlendStateCreateInfo colorBlending{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
        colorBlending.attachmentCount = 1;
        colorBlending.pAttachments = &blendAttachment;

        VkPipelineDynamicStateCreateInfo mainDynamicState = dynamicState;
        mainDynamicState.dynamicStateCount = 2;

        VkGraphicsPipelineCreateInfo pipeInfo{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
        pipeInfo.stageCount = 2;
        pipeInfo.pStages = stages;
        pipeInfo.pVertexInputState = &vertexInput;
        pipeInfo.pInputAssemblyState = &inputAssembly;
        pipeInfo.pViewportState = &viewportState;
        pipeInfo.pRasterizationState = &rasterizer;
        pipeInfo.pMultisampleState = &multisampling;
        pipeInfo.pDepthStencilState = &depthStencil;
        pipeInfo.pColorBlendState = &colorBlending;
        pipeInfo.pDynamicState = &mainDynamicState;
        pipeInfo.layout = pipelineLayout;
        pipeInfo.renderPass = ctx.render_pass;
        pipeInfo.subpass = 0;
        VkResult mainPipelineResult = vkCreateGraphicsPipelines(
            ctx.device, VK_NULL_HANDLE, 1, &pipeInfo, nullptr, &pipeline);

        vkDestroyShaderModule(ctx.device, shadowVertMod, nullptr);
        vkDestroyShaderModule(ctx.device, vertMod, nullptr);
        vkDestroyShaderModule(ctx.device, fragMod, nullptr);

        if (shadowPipelineResult != VK_SUCCESS) {
            std::cerr << "Shadow pipeline creation failed: "
                << shadowPipelineResult << '\n';
            return failInit();
        }
        if (mainPipelineResult != VK_SUCCESS) {
            std::cerr << "Main graphics pipeline creation failed: "
                << mainPipelineResult << '\n';
            return failInit();
        }

        return true;
    }

    void shutdown() {
        auto& ctx = graphics::internal::context;
        if (ctx.device == VK_NULL_HANDLE) return;

        vkDeviceWaitIdle(ctx.device);

        if (pipeline != VK_NULL_HANDLE) { vkDestroyPipeline(ctx.device, pipeline, nullptr); pipeline = VK_NULL_HANDLE; }
        if (pipelineLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(ctx.device, pipelineLayout, nullptr); pipelineLayout = VK_NULL_HANDLE; }
        if (descriptorPool != VK_NULL_HANDLE) { vkDestroyDescriptorPool(ctx.device, descriptorPool, nullptr); descriptorPool = VK_NULL_HANDLE; }
        if (descriptorSetLayout != VK_NULL_HANDLE) { vkDestroyDescriptorSetLayout(ctx.device, descriptorSetLayout, nullptr); descriptorSetLayout = VK_NULL_HANDLE; }

        if (shadowPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(ctx.device, shadowPipeline, nullptr); shadowPipeline = VK_NULL_HANDLE; }
        if (shadowPipelineLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(ctx.device, shadowPipelineLayout, nullptr); shadowPipelineLayout = VK_NULL_HANDLE; }
        if (shadowDescriptorPool != VK_NULL_HANDLE) { vkDestroyDescriptorPool(ctx.device, shadowDescriptorPool, nullptr); shadowDescriptorPool = VK_NULL_HANDLE; }
        if (shadowDescriptorSetLayout != VK_NULL_HANDLE) { vkDestroyDescriptorSetLayout(ctx.device, shadowDescriptorSetLayout, nullptr); shadowDescriptorSetLayout = VK_NULL_HANDLE; }

        if (shadowSampler != VK_NULL_HANDLE) { vkDestroySampler(ctx.device, shadowSampler, nullptr); shadowSampler = VK_NULL_HANDLE; }
        if (shadowImageView != VK_NULL_HANDLE) { vkDestroyImageView(ctx.device, shadowImageView, nullptr); shadowImageView = VK_NULL_HANDLE; }
        if (shadowImage != VK_NULL_HANDLE) { vmaDestroyImage(ctx.allocator, shadowImage, shadowAlloc); shadowImage = VK_NULL_HANDLE; shadowAlloc = VK_NULL_HANDLE; }

        if (textureSampler != VK_NULL_HANDLE) { vkDestroySampler(ctx.device, textureSampler, nullptr); textureSampler = VK_NULL_HANDLE; }
        if (textureImageView != VK_NULL_HANDLE) { vkDestroyImageView(ctx.device, textureImageView, nullptr); textureImageView = VK_NULL_HANDLE; }
        if (textureImage != VK_NULL_HANDLE) { vmaDestroyImage(ctx.allocator, textureImage, textureAlloc); textureImage = VK_NULL_HANDLE; textureAlloc = VK_NULL_HANDLE; }

        if (shadowUniformBuffer != VK_NULL_HANDLE) { vmaDestroyBuffer(ctx.allocator, shadowUniformBuffer, shadowUniformAlloc); shadowUniformBuffer = VK_NULL_HANDLE; shadowUniformAlloc = VK_NULL_HANDLE; }
        if (dynamicUniformBuffer != VK_NULL_HANDLE) { vmaDestroyBuffer(ctx.allocator, dynamicUniformBuffer, dynamicUniformAlloc); dynamicUniformBuffer = VK_NULL_HANDLE; dynamicUniformAlloc = VK_NULL_HANDLE; }

        destroyMesh(floorMesh);
        destroyMesh(octaMesh);

        if (uploadCommandPool != VK_NULL_HANDLE) { vkDestroyCommandPool(ctx.device, uploadCommandPool, nullptr); uploadCommandPool = VK_NULL_HANDLE; }
    }

    void update(double time) {
        (void)time;

        ImGui::Begin("Camera");
        ImGui::SliderFloat3("Position", glm::value_ptr(cameraPos), -15.0f, 15.0f);
        ImGui::SliderFloat("Yaw", &cameraYaw, -180.0f, 180.0f);
        ImGui::SliderFloat("Pitch", &cameraPitch, -89.0f, 89.0f);
        ImGui::SliderFloat("FOV", &cameraFov, 10.0f, 120.0f);
        ImGui::End();

        ImGui::Begin("Object");
        ImGui::SliderFloat3("Rotation", glm::value_ptr(objectRotation), -180.0f, 180.0f);
        ImGui::End();

        ImGui::Begin("Light");
        ImGui::SliderFloat3("Direction", glm::value_ptr(lightDirection), -1.0f, 1.0f);
        ImGui::ColorEdit3("Color", glm::value_ptr(lightColor));
        ImGui::SliderFloat("Intensity", &lightIntensity, 0.0f, 5.0f);
        ImGui::ColorEdit3("Ambient", glm::value_ptr(ambientColor));
        ImGui::End();

        ImGui::Begin("Shadow");
        ImGui::SliderFloat("Ortho Size", &shadowOrthoSize, 2.0f, 20.0f);
        ImGui::SliderFloat("Depth Bias Constant", &depthBiasConstant, 0.0f, 10.0f);
        ImGui::SliderFloat("Depth Bias Slope", &depthBiasSlope, 0.0f, 10.0f);
        ImGui::End();

        ImGui::Begin("Material");
        ImGui::ColorEdit3("Specular", glm::value_ptr(specularColor));
        ImGui::SliderFloat("Shininess", &shininess, 1.0f, 256.0f);
        ImGui::End();
    }

    void render(const graphics::internal::FrameData& fd) {
        auto& ctx = graphics::internal::context;

        // prepare() may return an empty frame when swapchain acquisition fails.
        if (ctx.device == VK_NULL_HANDLE || fd.command_buffer == VK_NULL_HANDLE ||
            fd.framebuffer == VK_NULL_HANDLE || ctx.swapchain_extent.width == 0 ||
            ctx.swapchain_extent.height == 0 ||
            pfnCmdBeginRendering == nullptr || pfnCmdEndRendering == nullptr ||
            shadowImage == VK_NULL_HANDLE || shadowImageView == VK_NULL_HANDLE ||
            shadowPipeline == VK_NULL_HANDLE || pipeline == VK_NULL_HANDLE ||
            dynamicUniformMapInfo.pMappedData == nullptr ||
            shadowUniformMapInfo.pMappedData == nullptr) {
            return;
        }

        glm::vec3 lightDir = lightDirection;
        if (glm::length(lightDir) < 0.0001f) {
            lightDir = glm::vec3(0.0f, -1.0f, 0.0f);
        }
        lightDir = glm::normalize(lightDir);
        glm::vec3 lightPos = -lightDir * 10.0f;
        glm::mat4 lightView = glm::lookAt(lightPos, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 lightProj = glm::ortho(-shadowOrthoSize, shadowOrthoSize,
            -shadowOrthoSize, shadowOrthoSize,
            1.0f, 30.0f);
        lightProj[1][1] *= -1.0f;
        glm::mat4 lightSpaceMatrix = lightProj * lightView;

        glm::mat4 octaModel = glm::mat4(1.0f);
        octaModel = glm::rotate(octaModel, glm::radians(objectRotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
        octaModel = glm::rotate(octaModel, glm::radians(objectRotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
        octaModel = glm::rotate(octaModel, glm::radians(objectRotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
        glm::mat4 floorModel = glm::mat4(1.0f);

        glm::mat4 models[2] = { octaModel, floorModel };

        auto* shPtr = static_cast<uint8_t*>(shadowUniformMapInfo.pMappedData);
        for (uint32_t i = 0; i < objectCount; ++i) {
            ShadowUBO shUbo{ lightSpaceMatrix, models[i] };
            memcpy(shPtr + i * shadowDynamicAlignment, &shUbo, sizeof(shUbo));
        }

        glm::vec3 front;
        front.x = cos(glm::radians(cameraYaw)) * cos(glm::radians(cameraPitch));
        front.y = sin(glm::radians(cameraPitch));
        front.z = sin(glm::radians(cameraYaw)) * cos(glm::radians(cameraPitch));
        front = glm::normalize(front);
        glm::vec3 right = glm::normalize(glm::cross(front, glm::vec3(0.0f, 1.0f, 0.0f)));
        glm::vec3 up = glm::normalize(glm::cross(right, front));

        glm::mat4 view = glm::lookAt(cameraPos, cameraPos + front, up);
        glm::mat4 proj = glm::perspective(glm::radians(cameraFov),
            static_cast<float>(ctx.swapchain_extent.width) / static_cast<float>(ctx.swapchain_extent.height),
            0.1f, 100.0f);
        proj[1][1] *= -1.0f;
        glm::mat4 viewProj = proj * view;

        auto* dynPtr = static_cast<uint8_t*>(dynamicUniformMapInfo.pMappedData);
        for (uint32_t i = 0; i < objectCount; ++i) {
            UniformData ubo{};
            ubo.viewProj = viewProj;
            ubo.model = models[i];
            ubo.lightSpaceMatrix = lightSpaceMatrix;
            ubo.lightDirection = lightDir;
            ubo.lightIntensity = lightIntensity;
            ubo.lightColor = lightColor;
            ubo.ambientColor = ambientColor;
            ubo.specularColor = specularColor;
            ubo.shininess = shininess;
            ubo.cameraPos = cameraPos;
            memcpy(dynPtr + i * dynamicAlignment, &ubo, sizeof(ubo));
        }

        VkResult commandResult = vkResetCommandBuffer(fd.command_buffer, 0);
        if (commandResult != VK_SUCCESS) {
            std::cerr << "vkResetCommandBuffer failed: " << commandResult << '\n';
            return;
        }

        VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        commandResult = vkBeginCommandBuffer(fd.command_buffer, &beginInfo);
        if (commandResult != VK_SUCCESS) {
            std::cerr << "vkBeginCommandBuffer failed: " << commandResult << '\n';
            return;
        }

        VkImageMemoryBarrier toDepth{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        toDepth.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toDepth.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        toDepth.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toDepth.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toDepth.image = shadowImage;
        toDepth.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
        toDepth.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        vkCmdPipelineBarrier(fd.command_buffer,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
            0, 0, nullptr, 0, nullptr, 1, &toDepth);

        VkRenderingAttachmentInfo depthAttachment{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
        depthAttachment.imageView = shadowImageView;
        depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depthAttachment.clearValue.depthStencil = { 1.0f, 0 };

        VkRenderingInfo renderingInfo{ VK_STRUCTURE_TYPE_RENDERING_INFO };
        renderingInfo.renderArea = { {0, 0}, {shadowMapSize, shadowMapSize} };
        renderingInfo.layerCount = 1;
        renderingInfo.pDepthAttachment = &depthAttachment;

        pfnCmdBeginRendering(fd.command_buffer, &renderingInfo);
        vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline);

        VkViewport shadowViewport{ 0.0f, 0.0f, static_cast<float>(shadowMapSize), static_cast<float>(shadowMapSize), 0.0f, 1.0f };
        VkRect2D shadowScissor{ {0, 0}, {shadowMapSize, shadowMapSize} };
        vkCmdSetViewport(fd.command_buffer, 0, 1, &shadowViewport);
        vkCmdSetScissor(fd.command_buffer, 0, 1, &shadowScissor);
        // Dynamic depth bias must be set after binding the shadow pipeline
        // and before drawing the geometry into the shadow depth image.
        vkCmdSetDepthBias(fd.command_buffer,
            depthBiasConstant,
            0.0f, // depthBiasClamp; zero does not require depthBiasClamp feature
            depthBiasSlope);

        MeshData* meshes[2] = { &octaMesh, &floorMesh };
        for (uint32_t i = 0; i < objectCount; ++i) {
            uint32_t offset = static_cast<uint32_t>(i * shadowDynamicAlignment);
            vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                shadowPipelineLayout, 0, 1, &shadowDescriptorSet, 1, &offset);
            VkDeviceSize vbOffset = 0;
            vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &meshes[i]->vertexBuffer, &vbOffset);
            vkCmdBindIndexBuffer(fd.command_buffer, meshes[i]->indexBuffer, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(meshes[i]->indices.size()), 1, 0, 0, 0);
        }

        pfnCmdEndRendering(fd.command_buffer);

        VkImageMemoryBarrier toShaderRead{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        toShaderRead.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        toShaderRead.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        toShaderRead.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.image = shadowImage;
        toShaderRead.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
        toShaderRead.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        toShaderRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(fd.command_buffer,
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &toShaderRead);

        VkClearValue clearValues[2];
        clearValues[0].color = { {0.1f, 0.1f, 0.1f, 1.0f} };
        clearValues[1].depthStencil = { 1.0f, 0 };

        VkRenderPassBeginInfo renderPassInfo{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
        renderPassInfo.renderPass = ctx.render_pass;
        renderPassInfo.framebuffer = fd.framebuffer;
        renderPassInfo.renderArea.extent = ctx.swapchain_extent;
        renderPassInfo.clearValueCount = 2;
        renderPassInfo.pClearValues = clearValues;

        vkCmdBeginRenderPass(fd.command_buffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);

        VkViewport viewport{ 0.0f, 0.0f, static_cast<float>(ctx.swapchain_extent.width),
                            static_cast<float>(ctx.swapchain_extent.height), 0.0f, 1.0f };
        VkRect2D scissor{ {0, 0}, ctx.swapchain_extent };
        vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);
        vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

        for (uint32_t i = 0; i < objectCount; ++i) {
            uint32_t offset = static_cast<uint32_t>(i * dynamicAlignment);
            vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                pipelineLayout, 0, 1, &descriptorSet, 1, &offset);
            VkDeviceSize vbOffset = 0;
            vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &meshes[i]->vertexBuffer, &vbOffset);
            vkCmdBindIndexBuffer(fd.command_buffer, meshes[i]->indexBuffer, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(meshes[i]->indices.size()), 1, 0, 0, 0);
        }

        vkCmdEndRenderPass(fd.command_buffer);
        commandResult = vkEndCommandBuffer(fd.command_buffer);
        if (commandResult != VK_SUCCESS) {
            std::cerr << "vkEndCommandBuffer failed: " << commandResult << '\n';
        }
    }

} // namespace application