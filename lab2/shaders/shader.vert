#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;

layout(location = 0) out vec3 fragNormal;
layout(location = 1) out vec3 fragWorldPos;

layout(set = 0, binding = 0) uniform UniformData {
    mat4 viewProj;
    mat4 model;
    vec3 lightDirection;
    float lightIntensity;
    vec3 lightColor;
    float padding1;
    vec3 ambientColor;
    float padding2;
    vec3 albedo;
    float padding3;
    vec3 specularColor;
    float shininess;
} ubo;

void main() {
    vec4 worldPos = ubo.model * vec4(inPosition, 1.0);
    gl_Position = ubo.viewProj * worldPos;
    fragNormal = mat3(ubo.model) * inNormal;
    fragWorldPos = worldPos.xyz;
}