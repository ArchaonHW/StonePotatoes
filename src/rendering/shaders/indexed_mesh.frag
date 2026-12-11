#version 450

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec3 inWorldNormal;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform MeshScene {
    mat4 viewProjection;
    vec4 viewPosition;
    vec4 lightDirection;
    vec4 lightRadiance;
    vec4 ambientRadiance;
} scene;

layout(push_constant) uniform MeshDraw {
    mat4 model;
    vec4 baseColor;
    vec4 material; // metallic, roughness, PBR enabled, reserved
} draw;

const float PI = 3.14159265358979323846;

float distributionGGX(float nDotH, float roughness) {
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    float d = nDotH * nDotH * (alphaSquared - 1.0) + 1.0;
    return alphaSquared / max(PI * d * d, 1e-7);
}

float smithG1(float nDotX, float roughness) {
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    return (2.0 * nDotX) /
        max(nDotX + sqrt(alphaSquared + (1.0 - alphaSquared) * nDotX * nDotX),
            1e-7);
}

vec3 fresnelSchlick(float vDotH, vec3 f0) {
    float factor = pow(1.0 - clamp(vDotH, 0.0, 1.0), 5.0);
    return f0 + (vec3(1.0) - f0) * factor;
}

void main() {
    vec3 albedo = clamp(draw.baseColor.rgb, vec3(0.0), vec3(1.0));
    if (draw.material.z < 0.5) {
        outColor = vec4(albedo, 1.0);
        return;
    }

    float metallic = clamp(draw.material.x, 0.0, 1.0);
    float roughness = clamp(draw.material.y, 0.045, 1.0);
    vec3 n = normalize(inWorldNormal);
    vec3 v = normalize(scene.viewPosition.xyz - inWorldPosition);
    vec3 l = normalize(scene.lightDirection.xyz);
    vec3 h = normalize(v + l);
    float nDotV = max(dot(n, v), 0.0);
    float nDotL = max(dot(n, l), 0.0);
    vec3 ambient = albedo * scene.ambientRadiance.rgb * (1.0 - metallic);
    if (nDotV <= 0.0 || nDotL <= 0.0) {
        outColor = vec4(clamp(ambient, vec3(0.0), vec3(1.0)), 1.0);
        return;
    }

    float nDotH = max(dot(n, h), 0.0);
    float vDotH = max(dot(v, h), 0.0);
    float distribution = distributionGGX(nDotH, roughness);
    float geometry = smithG1(nDotV, roughness) * smithG1(nDotL, roughness);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 fresnel = fresnelSchlick(vDotH, f0);
    vec3 specular = distribution * geometry * fresnel /
        max(4.0 * nDotV * nDotL, 1e-6);
    vec3 diffuse = (vec3(1.0) - fresnel) * (1.0 - metallic) * albedo / PI;
    vec3 direct = (diffuse + specular) * scene.lightRadiance.rgb * nDotL;
    outColor = vec4(clamp(ambient + direct, vec3(0.0), vec3(1.0)), 1.0);
}
