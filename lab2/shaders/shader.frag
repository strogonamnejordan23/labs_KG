#version 450

layout(location = 0) in vec3 fragNormal;
layout(location = 1) in vec3 fragWorldPos;

layout(location = 0) out vec4 outColor;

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
    vec3 cameraPos;
    float padding4;
} ubo;

void main() {
    vec3 N = normalize(fragNormal);
    vec3 L = normalize(-ubo.lightDirection);
    vec3 V = normalize(ubo.cameraPos - fragWorldPos);
    vec3 H = normalize(L + V);

    vec3 ambient = ubo.ambientColor * ubo.albedo;

    float diff = max(dot(N, L), 0.0);
    vec3 diffuse = diff * ubo.lightColor * ubo.lightIntensity * ubo.albedo;

    float spec = pow(max(dot(N, H), 0.0), ubo.shininess);
    vec3 specular = spec * ubo.specularColor * ubo.lightColor * ubo.lightIntensity;

    vec3 result = ambient + diffuse + specular;
    outColor = vec4(result, 1.0);
}