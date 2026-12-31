#version 450

layout(location = 0) in vec2 inUV;

layout(set = 2, binding = 0) uniform sampler2D rtResult;

layout(set = 3, binding = 0, std140) uniform BlitUniforms {
    vec4 params;
} uniforms;

layout(location = 0) out vec4 fragColor;

void main() {
    vec3 hdrColor = texture(rtResult, inUV).rgb;

    if (uniforms.params.x > 0.5) {
        vec3 mapped = hdrColor / (hdrColor + vec3(1.0));
        hdrColor = pow(max(mapped, vec3(0.0)), vec3(1.0 / 2.2));
    }

    fragColor = vec4(hdrColor, 1.0);
}
