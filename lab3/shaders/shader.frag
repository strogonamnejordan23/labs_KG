#version 450

layout(location = 0) in vec3 fragPos;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec2 fragUV;

layout(binding = 0) uniform UBO {
    mat4 viewProj;
    mat4 model;
    vec3 lightDirection;
    float lightIntensity;
    vec3 lightColor;
    float padding1;
    vec3 ambientColor;
    float padding2;
    vec3 specularColor;
    float shininess;
    vec3 cameraPos;
    float padding3;
} ubo;

layout(binding = 1) uniform sampler2D albedoTex;

layout(location = 0) out vec4 outColor;

void main() {
    vec3 albedo = texture(albedoTex, fragUV).rgb;

    vec3 N = normalize(fragNormal);
    vec3 L = normalize(-ubo.lightDirection);
    vec3 V = normalize(ubo.cameraPos - fragPos);
    vec3 H = normalize(L + V);

    float diff = max(dot(N, L), 0.0);
    float spec = pow(max(dot(N, H), 0.0), ubo.shininess);

    vec3 ambient  = ubo.ambientColor * albedo;
    vec3 diffuse  = diff * ubo.lightColor * ubo.lightIntensity * albedo;
    vec3 specular = spec * ubo.specularColor * ubo.lightColor * ubo.lightIntensity;

    outColor = vec4(ambient + diffuse + specular, 1.0);
}