#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec3 outWorldNormal;

layout(set = 0, binding = 0) uniform MeshScene {
    mat4 viewProjection;
    vec4 viewPosition;
    vec4 lightDirection;
    vec4 lightRadiance;
    vec4 ambientRadiance;
} scene;

void main() {
    outWorldPosition = inPosition;
    outWorldNormal = inNormal;
    gl_Position = scene.viewProjection * vec4(inPosition, 1.0);
}
