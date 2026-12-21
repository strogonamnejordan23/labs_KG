#include "application.hpp"
#include <imgui.h>
#include <vector>
#include <fstream>
#include <iostream>
#include <cstring>
#include <cmath>
#include <algorithm>
#define GLFW_INCLUDE_NONE
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include "graphics_internal.hpp"

namespace application {

    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec2 texCoord;
    };

    static glm::vec2 makePlanarUV(const glm::vec3& p) {
        return glm::vec2(p.x * 0.5f + 0.5f, 1.0f - (p.y * 0.5f + 0.5f));
    }

    const std::vector<Vertex> vertices = {
        {{ 0.0f,  1.0f,  0.0f}, glm::normalize(glm::vec3(0.0f,  1.0f,  0.0f)), makePlanarUV({ 0.0f,  1.0f,  0.0f})},
        {{ 1.0f,  0.0f,  0.0f}, glm::normalize(glm::vec3(1.0f,  0.0f,  0.0f)), makePlanarUV({ 1.0f,  0.0f,  0.0f})},
        {{ 0.0f,  0.0f,  1.0f}, glm::normalize(glm::vec3(0.0f,  0.0f,  1.0f)), makePlanarUV({ 0.0f,  0.0f,  1.0f})},
        {{-1.0f,  0.0f,  0.0f}, glm::normalize(glm::vec3(-1.0f,  0.0f,  0.0f)), makePlanarUV({-1.0f,  0.0f,  0.0f})},
        {{ 0.0f,  0.0f, -1.0f}, glm::normalize(glm::vec3(0.0f,  0.0f, -1.0f)), makePlanarUV({ 0.0f,  0.0f, -1.0f})},
        {{ 0.0f, -1.0f,  0.0f}, glm::normalize(glm::vec3(0.0f, -1.0f,  0.0f)), makePlanarUV({ 0.0f, -1.0f,  0.0f})}
    };

    const std::vector<uint32_t> indices = {
        0, 1, 2,  0, 2, 3,  0, 3, 4,  0, 4, 1,
        5, 2, 1,  5, 3, 2,  5, 4, 3,  5, 1, 4
    };

    struct UniformData {
        glm::mat4 viewProj;
        glm::mat4 model;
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

    glm::vec3 cameraPos = glm::vec3(0.0f, 0.0f, 3.0f);
    float cameraYaw = -90.0f;
    float cameraPitch = 0.0f;
    float cameraFov = 45.0f;

    glm::vec3 objectRotation = glm::vec3(0.0f, 0.0f, 0.0f);

    glm::vec3 lightDirection = glm::vec3(-0.5f, -1.0f, -0.3f);
    glm::vec3 lightColor = glm::vec3(1.0f, 1.0f, 1.0f);
    float lightIntensity = 1.0f;

    glm::vec3 ambientColor = glm::vec3(0.1f, 0.1f, 0.1f);

    glm::vec3 specularColor = glm::vec3(1.0f, 1.0f, 1.0f);
    float shininess = 32.0f;

    VkBuffer vertexBuffer = VK_NULL_HANDLE;
    VmaAllocation vertexAlloc = VK_NULL_HANDLE;
    VkBuffer indexBuffer = VK_NULL_HANDLE;
    VmaAllocation indexAlloc = VK_NULL_HANDLE;

    VkBuffer dynamicUniformBuffer = VK_NULL_HANDLE;
    VmaAllocation dynamicUniformAlloc = VK_NULL_HANDLE;
    VmaAllocationInfo dynamicUniformMapInfo{};
    VkDeviceSize dynamicAlignment = 0;
    const uint32_t objectCount = 1;

    VkImage textureImage = VK_NULL_HANDLE;
    VmaAllocation textureAlloc = VK_NULL_HANDLE;
    VkImageView textureImageView = VK_NULL_HANDLE;
    VkSampler textureSampler = VK_NULL_HANDLE;

    VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    double startTime = 0.0;
    VkCommandPool uploadCommandPool = VK_NULL_HANDLE;

    std::string resolvePath(const std::string& filename) {
        std::ifstream test(filename, std::ios::binary);
        if (test.good()) return filename;
#ifdef SHADER_SOURCE_DIR
        std::string alt = std::string(SHADER_SOURCE_DIR) + "/" + filename;
        std::ifstream testAlt(alt, std::ios::binary);
        if (testAlt.good()) return alt;
#endif
        return filename;
    }

    std::vector<char> readFile(const std::string& filename) {
        std::string fullPath = resolvePath(filename);
        std::ifstream file(fullPath, std::ios::ate | std::ios::binary);
        if (!file.is_open()) return {};
        size_t fileSize = static_cast<size_t>(file.tellg());
        std::vector<char> buffer(fileSize);
        file.seekg(0);
        file.read(buffer.data(), fileSize);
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
        VkBufferCopy copyRegion{};
        copyRegion.srcOffset = 0;
        copyRegion.dstOffset = 0;
        copyRegion.size = size;
        vkCmdCopyBuffer(cmd, stagingBuffer, dstBuffer, 1, &copyRegion);
        endSingleTimeCommands(cmd);

        vmaDestroyBuffer(ctx.allocator, stagingBuffer, stagingAlloc);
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
        imageInfo.extent.width = static_cast<uint32_t>(texWidth);
        imageInfo.extent.height = static_cast<uint32_t>(texHeight);
        imageInfo.extent.depth = 1;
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

        vmaCreateImage(ctx.allocator, &imageInfo, &imageAllocInfo,
            &textureImage, &textureAlloc, nullptr);

        VkCommandBuffer cmd = beginSingleTimeCommands();

        VkImageMemoryBarrier toTransfer{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.image = textureImage;
        toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toTransfer.subresourceRange.baseMipLevel = 0;
        toTransfer.subresourceRange.levelCount = 1;
        toTransfer.subresourceRange.baseArrayLayer = 0;
        toTransfer.subresourceRange.layerCount = 1;
        toTransfer.srcAccessMask = 0;
        toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

        vkCmdPipelineBarrier(cmd,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &toTransfer);

        VkBufferImageCopy region{};
        region.bufferOffset = 0;
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.mipLevel = 0;
        region.imageSubresource.baseArrayLayer = 0;
        region.imageSubresource.layerCount = 1;
        region.imageOffset = { 0, 0, 0 };
        region.imageExtent = { static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight), 1 };

        vkCmdCopyBufferToImage(cmd, stagingBuffer, textureImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        VkImageMemoryBarrier toShaderRead{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        toShaderRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toShaderRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        toShaderRead.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.image = textureImage;
        toShaderRead.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toShaderRead.subresourceRange.baseMipLevel = 0;
        toShaderRead.subresourceRange.levelCount = 1;
        toShaderRead.subresourceRange.baseArrayLayer = 0;
        toShaderRead.subresourceRange.layerCount = 1;
        toShaderRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toShaderRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        vkCmdPipelineBarrier(cmd,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &toShaderRead);

        endSingleTimeCommands(cmd);
        vmaDestroyBuffer(ctx.allocator, stagingBuffer, stagingAlloc);

        VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        viewInfo.image = textureImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = VK_FORMAT_R8G8B8A8_SRGB;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        vkCreateImageView(ctx.device, &viewInfo, nullptr, &textureImageView);

        VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.anisotropyEnable = VK_FALSE;
        samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        samplerInfo.unnormalizedCoordinates = VK_FALSE;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        vkCreateSampler(ctx.device, &samplerInfo, nullptr, &textureSampler);

        return true;
    }

    bool initialize() {
        auto& ctx = graphics::internal::context;
        startTime = glfwGetTime();
        VkCommandPoolCreateInfo cpInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        cpInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpInfo.queueFamilyIndex = ctx.graphics_queue_index;
        vkCreateCommandPool(ctx.device, &cpInfo, nullptr, &uploadCommandPool);

        auto vertCode = readFile("shaders/shader.vert.spv");
        auto fragCode = readFile("shaders/shader.frag.spv");
        if (vertCode.empty() || fragCode.empty()) {
            std::cerr << "Shaders not found! Current dir must contain shaders/*.spv\n";
            return false;
        }

        if (!createTextureFromFile("textures/albedo.png")) {
            return false;
        }

        VkShaderModule vertModule, fragModule;
        VkShaderModuleCreateInfo shaderInfo{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
        shaderInfo.codeSize = vertCode.size();
        shaderInfo.pCode = reinterpret_cast<const uint32_t*>(vertCode.data());
        vkCreateShaderModule(ctx.device, &shaderInfo, nullptr, &vertModule);
        shaderInfo.codeSize = fragCode.size();
        shaderInfo.pCode = reinterpret_cast<const uint32_t*>(fragCode.data());
        vkCreateShaderModule(ctx.device, &shaderInfo, nullptr, &fragModule);

        uploadBufferToVRAM(vertices.data(), vertices.size() * sizeof(Vertex),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertexBuffer, vertexAlloc);
        uploadBufferToVRAM(indices.data(), indices.size() * sizeof(uint32_t),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indexBuffer, indexAlloc);

        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(ctx.physical_device, &props);
        VkDeviceSize minUboAlignment = props.limits.minUniformBufferOffsetAlignment;
        dynamicAlignment = sizeof(UniformData);
        if (minUboAlignment > 0) {
            dynamicAlignment = (dynamicAlignment + minUboAlignment - 1) & ~(minUboAlignment - 1);
        }

        VkBufferCreateInfo dynUboInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        dynUboInfo.size = dynamicAlignment * objectCount;
        dynUboInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;

        VmaAllocationCreateInfo dynAllocInfo{};
        dynAllocInfo.usage = VMA_MEMORY_USAGE_AUTO;
        dynAllocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        vmaCreateBuffer(ctx.allocator, &dynUboInfo, &dynAllocInfo,
            &dynamicUniformBuffer, &dynamicUniformAlloc, &dynamicUniformMapInfo);

        VkDescriptorSetLayoutBinding bindings[2]{};
        bindings[0].binding = 0;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

        bindings[1].binding = 1;
        bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        layoutInfo.bindingCount = 2;
        layoutInfo.pBindings = bindings;
        vkCreateDescriptorSetLayout(ctx.device, &layoutInfo, nullptr, &descriptorSetLayout);

        VkDescriptorPoolSize poolSizes[2]{};
        poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        poolSizes[0].descriptorCount = 1;
        poolSizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        poolSizes[1].descriptorCount = 1;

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

        VkDescriptorBufferInfo dynBufferDescInfo{};
        dynBufferDescInfo.buffer = dynamicUniformBuffer;
        dynBufferDescInfo.offset = 0;
        dynBufferDescInfo.range = sizeof(UniformData);

        VkDescriptorImageInfo imageDescInfo{};
        imageDescInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageDescInfo.imageView = textureImageView;
        imageDescInfo.sampler = textureSampler;

        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = descriptorSet;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[0].pBufferInfo = &dynBufferDescInfo;

        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = descriptorSet;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &imageDescInfo;

        vkUpdateDescriptorSets(ctx.device, 2, writes, 0, nullptr);

        VkPipelineLayoutCreateInfo pipelineLayoutInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        pipelineLayoutInfo.setLayoutCount = 1;
        pipelineLayoutInfo.pSetLayouts = &descriptorSetLayout;
        vkCreatePipelineLayout(ctx.device, &pipelineLayoutInfo, nullptr, &pipelineLayout);

        VkPipelineShaderStageCreateInfo shaderStages[2]{};
        shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        shaderStages[0].module = vertModule;
        shaderStages[0].pName = "main";
        shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        shaderStages[1].module = fragModule;
        shaderStages[1].pName = "main";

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

        VkPipelineRasterizationStateCreateInfo rasterizer{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
        rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterizer.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisampling{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depthStencil{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
        depthStencil.depthTestEnable = VK_TRUE;
        depthStencil.depthWriteEnable = VK_TRUE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment.colorWriteMask = 0xf;
        colorBlendAttachment.blendEnable = VK_FALSE;

        VkPipelineColorBlendStateCreateInfo colorBlending{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
        colorBlending.attachmentCount = 1;
        colorBlending.pAttachments = &colorBlendAttachment;

        VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkPipelineDynamicStateCreateInfo dynamicState{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
        dynamicState.dynamicStateCount = 2;
        dynamicState.pDynamicStates = dynamicStates;

        VkGraphicsPipelineCreateInfo pipelineInfo{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = shaderStages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &colorBlending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = pipelineLayout;
        pipelineInfo.renderPass = ctx.render_pass;
        pipelineInfo.subpass = 0;

        vkCreateGraphicsPipelines(ctx.device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline);

        vkDestroyShaderModule(ctx.device, vertModule, nullptr);
        vkDestroyShaderModule(ctx.device, fragModule, nullptr);

        return true;
    }

    void shutdown() {
        auto& ctx = graphics::internal::context;
        vkDeviceWaitIdle(ctx.device);

        vkDestroyPipeline(ctx.device, pipeline, nullptr);
        vkDestroyPipelineLayout(ctx.device, pipelineLayout, nullptr);
        vkDestroyDescriptorPool(ctx.device, descriptorPool, nullptr);
        vkDestroyDescriptorSetLayout(ctx.device, descriptorSetLayout, nullptr);

        vkDestroySampler(ctx.device, textureSampler, nullptr);
        vkDestroyImageView(ctx.device, textureImageView, nullptr);
        vmaDestroyImage(ctx.allocator, textureImage, textureAlloc);

        vmaDestroyBuffer(ctx.allocator, dynamicUniformBuffer, dynamicUniformAlloc);
        vmaDestroyBuffer(ctx.allocator, vertexBuffer, vertexAlloc);
        vmaDestroyBuffer(ctx.allocator, indexBuffer, indexAlloc);
        vkDestroyCommandPool(ctx.device, uploadCommandPool, nullptr);
    }

    void update(double time) {
        (void)time;

        ImGui::Begin("Camera");
        ImGui::SliderFloat3("Position", glm::value_ptr(cameraPos), -10.0f, 10.0f);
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

        ImGui::Begin("Material");
        ImGui::ColorEdit3("Specular", glm::value_ptr(specularColor));
        ImGui::SliderFloat("Shininess", &shininess, 1.0f, 256.0f);
        ImGui::End();
    }

    void render(const graphics::internal::FrameData& fd) {
        auto& ctx = graphics::internal::context;

        UniformData ubo{};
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
        proj[1][1] *= -1;
        ubo.viewProj = proj * view;

        glm::mat4 modelMat = glm::mat4(1.0f);
        modelMat = glm::rotate(modelMat, glm::radians(objectRotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
        modelMat = glm::rotate(modelMat, glm::radians(objectRotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
        modelMat = glm::rotate(modelMat, glm::radians(objectRotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
        ubo.model = modelMat;

        ubo.lightDirection = glm::normalize(lightDirection);
        ubo.lightIntensity = lightIntensity;
        ubo.lightColor = lightColor;
        ubo.ambientColor = ambientColor;
        ubo.specularColor = specularColor;
        ubo.shininess = shininess;
        ubo.cameraPos = cameraPos;

        auto* dstPtr = static_cast<uint8_t*>(dynamicUniformMapInfo.pMappedData);
        memcpy(dstPtr, &ubo, sizeof(ubo));

        vkResetCommandBuffer(fd.command_buffer, 0);
        VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(fd.command_buffer, &beginInfo);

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

        uint32_t dynamicOffset = 0;
        vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipelineLayout, 0, 1, &descriptorSet, 1, &dynamicOffset);

        VkDeviceSize offsets[] = { 0 };
        vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertexBuffer, offsets);
        vkCmdBindIndexBuffer(fd.command_buffer, indexBuffer, 0, VK_INDEX_TYPE_UINT32);

        VkViewport viewport{ 0, 0, static_cast<float>(ctx.swapchain_extent.width),
                            static_cast<float>(ctx.swapchain_extent.height), 0.0f, 1.0f };
        vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);

        VkRect2D scissor{ {0, 0}, ctx.swapchain_extent };
        vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

        vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(indices.size()), 1, 0, 0, 0);

        vkCmdEndRenderPass(fd.command_buffer);
        vkEndCommandBuffer(fd.command_buffer);
    }

} // namespace application