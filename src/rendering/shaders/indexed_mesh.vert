#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 0) out vec3 outColor;

layout(push_constant) uniform MeshPushConstants {
    mat4 viewProjection;
    vec4 color;
} mesh;

void main() {
    gl_Position = mesh.viewProjection * vec4(inPosition, 1.0);
    outColor = mesh.color.rgb;
}
