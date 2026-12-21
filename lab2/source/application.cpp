#include "application.hpp"
#include <imgui.h>
#include <vector>
#include <fstream>
#include <iostream>
#include <cstring>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include "graphics_internal.hpp"

namespace application {

    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
    };

    const std::vector<Vertex> vertices = {
        {{ 0.0f,  1.0f,  0.0f}, glm::normalize(glm::vec3(0.0f,  1.0f,  0.0f))},
        {{ 1.0f,  0.0f,  0.0f}, glm::normalize(glm::vec3(1.0f,  0.0f,  0.0f))},
        {{ 0.0f,  0.0f,  1.0f}, glm::normalize(glm::vec3(0.0f,  0.0f,  1.0f))},
        {{-1.0f,  0.0f,  0.0f}, glm::normalize(glm::vec3(-1.0f,  0.0f,  0.0f))},
        {{ 0.0f,  0.0f, -1.0f}, glm::normalize(glm::vec3(0.0f,  0.0f, -1.0f))},
        {{ 0.0f, -1.0f,  0.0f}, glm::normalize(glm::vec3(0.0f, -1.0f,  0.0f))}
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
        glm::vec3 albedo;
        float padding3;
        glm::vec3 specularColor;
        float shininess;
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

    glm::vec3 albedo = glm::vec3(0.5f, 0.5f, 0.5f);
    glm::vec3 specularColor = glm::vec3(1.0f, 1.0f, 1.0f);
    float shininess = 32.0f;

    VkBuffer vertexBuffer; VmaAllocation vertexAlloc;
    VkBuffer indexBuffer;  VmaAllocation indexAlloc;
    VkBuffer uniformBuffer; VmaAllocation uniformAlloc;
    VmaAllocationInfo uniformMapInfo;
    VkDescriptorSetLayout descriptorSetLayout;
    VkDescriptorPool descriptorPool;
    VkDescriptorSet descriptorSet;
    VkPipelineLayout pipelineLayout;
    VkPipeline pipeline;
    double startTime = 0.0;

    std::vector<char> readFile(const std::string& filename) {
        std::ifstream file(filename, std::ios::ate | std::ios::binary);
        if (!file.is_open()) {
#ifdef SHADER_SOURCE_DIR
            file.clear();
            file.open(std::string(SHADER_SOURCE_DIR) + "/" + filename, std::ios::ate | std::ios::binary);
#endif
        }
        if (!file.is_open()) return {};
        size_t fileSize = (size_t)file.tellg();
        std::vector<char> buffer(fileSize);
        file.seekg(0);
        file.read(buffer.data(), fileSize);
        return buffer;
    }

    bool initialize() {
        auto& ctx = graphics::internal::context;
        startTime = glfwGetTime();

        auto vertCode = readFile("shaders/shader.vert.spv");
        auto fragCode = readFile("shaders/shader.frag.spv");
        if (vertCode.empty() || fragCode.empty()) {
            std::cerr << "Shaders not found! Current dir must contain shaders/*.spv\n";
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

        VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
        allocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo mapInfo;

        bufferInfo.size = vertices.size() * sizeof(Vertex);
        bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        vmaCreateBuffer(ctx.allocator, &bufferInfo, &allocInfo, &vertexBuffer, &vertexAlloc, &mapInfo);
        memcpy(mapInfo.pMappedData, vertices.data(), bufferInfo.size);

        bufferInfo.size = indices.size() * sizeof(uint32_t);
        bufferInfo.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        vmaCreateBuffer(ctx.allocator, &bufferInfo, &allocInfo, &indexBuffer, &indexAlloc, &mapInfo);
        memcpy(mapInfo.pMappedData, indices.data(), bufferInfo.size);

        bufferInfo.size = sizeof(UniformData);
        bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        vmaCreateBuffer(ctx.allocator, &bufferInfo, &allocInfo, &uniformBuffer, &uniformAlloc, &uniformMapInfo);

        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        layoutInfo.bindingCount = 1;
        layoutInfo.pBindings = &binding;
        vkCreateDescriptorSetLayout(ctx.device, &layoutInfo, nullptr, &descriptorSetLayout);

        VkDescriptorPoolSize poolSize{};
        poolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        poolSize.descriptorCount = 1;

        VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        poolInfo.maxSets = 1;
        vkCreateDescriptorPool(ctx.device, &poolInfo, nullptr, &descriptorPool);

        VkDescriptorSetAllocateInfo allocInfoSet{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        allocInfoSet.descriptorPool = descriptorPool;
        allocInfoSet.descriptorSetCount = 1;
        allocInfoSet.pSetLayouts = &descriptorSetLayout;
        vkAllocateDescriptorSets(ctx.device, &allocInfoSet, &descriptorSet);

        VkDescriptorBufferInfo bufferDescInfo{};
        bufferDescInfo.buffer = uniformBuffer;
        bufferDescInfo.offset = 0;
        bufferDescInfo.range = sizeof(UniformData);

        VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        write.dstSet = descriptorSet;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &bufferDescInfo;
        vkUpdateDescriptorSets(ctx.device, 1, &write, 0, nullptr);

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
        VkVertexInputAttributeDescription attrDescs[2] = {
            { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, pos) },
            { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal) }
        };

        VkPipelineVertexInputStateCreateInfo vertexInput{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &bindingDesc;
        vertexInput.vertexAttributeDescriptionCount = 2;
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
        vmaDestroyBuffer(ctx.allocator, uniformBuffer, uniformAlloc);
        vmaDestroyBuffer(ctx.allocator, vertexBuffer, vertexAlloc);
        vmaDestroyBuffer(ctx.allocator, indexBuffer, indexAlloc);
    }

    void update(double time) {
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
        ImGui::ColorEdit3("Albedo", glm::value_ptr(albedo));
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
            (float)ctx.swapchain_extent.width / (float)ctx.swapchain_extent.height,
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
        ubo.albedo = albedo;
        ubo.specularColor = specularColor;
        ubo.shininess = shininess;

        memcpy(uniformMapInfo.pMappedData, &ubo, sizeof(ubo));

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
        vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipelineLayout, 0, 1, &descriptorSet, 0, nullptr);

        VkDeviceSize offsets[] = { 0 };
        vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertexBuffer, offsets);
        vkCmdBindIndexBuffer(fd.command_buffer, indexBuffer, 0, VK_INDEX_TYPE_UINT32);

        VkViewport viewport{ 0, 0, (float)ctx.swapchain_extent.width, (float)ctx.swapchain_extent.height, 0.0f, 1.0f };
        vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);

        VkRect2D scissor{ {0, 0}, ctx.swapchain_extent };
        vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

        vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(indices.size()), 1, 0, 0, 0);

        vkCmdEndRenderPass(fd.command_buffer);
        vkEndCommandBuffer(fd.command_buffer);
    }

} // namespace application