#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec3 outWorldNormal;

layout(push_constant) uniform MeshDraw {
    mat4 model;
    vec4 baseColor;
    vec4 material;
} draw;

layout(set = 0, binding = 0) uniform MeshScene {
    mat4 viewProjection;
    vec4 viewPosition;
    vec4 lightDirection;
    vec4 lightRadiance;
    vec4 ambientRadiance;
} scene;

void main() {
    vec4 worldPosition = draw.model * vec4(inPosition, 1.0);
    outWorldPosition = worldPosition.xyz;
    outWorldNormal = normalize(transpose(inverse(mat3(draw.model))) * inNormal);
    gl_Position = scene.viewProjection * worldPosition;
}
