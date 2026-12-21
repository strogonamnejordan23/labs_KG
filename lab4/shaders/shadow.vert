#version 450

layout(location = 0) in vec3 inPosition;

layout(set = 0, binding = 0) uniform ShadowUBO {
    mat4 lightSpaceMatrix;
    mat4 model;
} shadowUbo;

void main() {
    gl_Position = shadowUbo.lightSpaceMatrix * shadowUbo.model * vec4(inPosition, 1.0);
}
