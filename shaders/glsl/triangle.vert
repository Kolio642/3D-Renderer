#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec3 inEmission;
layout(location = 4) in vec2 inUV;

layout(set = 1, binding = 0, std140) uniform Uniforms {
    mat4 mvp;
    mat4 model;
} uniforms;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec3 outColor;
layout(location = 3) out vec3 outEmission;
layout(location = 4) out vec2 outUV;

void main() {
    vec4 worldPosition = uniforms.model * vec4(inPosition, 1.0);
    gl_Position = uniforms.mvp * vec4(inPosition, 1.0);
    outWorldPos = worldPosition.xyz;
    outNormal = (uniforms.model * vec4(inNormal, 0.0)).xyz;
    outColor = inColor;
    outEmission = inEmission;
    outUV = inUV;
}
