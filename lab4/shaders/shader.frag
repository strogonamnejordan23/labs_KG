#version 450

layout(location = 0) in vec3 fragNormal;
layout(location = 1) in vec3 fragWorldPos;
layout(location = 2) in vec2 fragTexCoord;
layout(location = 3) in vec4 fragLightSpacePos;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform UniformData {
    mat4 viewProj;
    mat4 model;
    mat4 lightSpaceMatrix;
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

layout(set = 0, binding = 1) uniform sampler2D albedoSampler;
layout(set = 0, binding = 2) uniform sampler2DShadow shadowMap;

float calcShadow(vec4 lightSpacePos, vec3 N, vec3 L) {
    if (lightSpacePos.w <= 0.0)
        return 1.0;

    vec3 projCoords = lightSpacePos.xyz / lightSpacePos.w;
    projCoords.xy = projCoords.xy * 0.5 + 0.5;

    if (projCoords.x < 0.0 || projCoords.x > 1.0 ||
        projCoords.y < 0.0 || projCoords.y > 1.0 ||
        projCoords.z < 0.0 || projCoords.z > 1.0) {
        return 1.0;
    }

    float bias = max(0.0005 * (1.0 - dot(N, L)), 0.0001);
    float compareDepth = clamp(projCoords.z - bias, 0.0, 1.0);
    return texture(shadowMap, vec3(projCoords.xy, compareDepth));
}

void main() {
    vec3 albedo;

    if (fragWorldPos.y < -1.4) {
        albedo = vec3(0.65, 0.65, 0.65); // ????? ???
    }
    else {
        albedo = texture(albedoSampler, fragTexCoord).rgb;
    }

    vec3 N = normalize(fragNormal);
    vec3 L = normalize(-ubo.lightDirection);
    vec3 V = normalize(ubo.cameraPos - fragWorldPos);
    vec3 H = normalize(L + V);

    vec3 ambient = ubo.ambientColor * albedo;
    float diff = max(dot(N, L), 0.0);
    vec3 diffuse = diff * ubo.lightColor * ubo.lightIntensity * albedo;
    float spec = pow(max(dot(N, H), 0.0), ubo.shininess);
    vec3 specular = spec * ubo.specularColor * ubo.lightColor * ubo.lightIntensity;

    float shadow = calcShadow(fragLightSpacePos, N, L);
    vec3 result = ambient + shadow * (diffuse + specular);
    outColor = vec4(result, 1.0);
}
