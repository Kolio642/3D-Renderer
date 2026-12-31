#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec3 inEmission;
layout(location = 4) in vec2 inUV;

layout(set = 2, binding = 0) uniform sampler2D diffuseTex;

layout(set = 3, binding = 0, std140) uniform LightUniforms {
    vec4 lightDirection; // xyz = direction (directional mode)
    vec4 lightPosition;  // xyz = position (point mode), w = 1 point / 0 directional
    vec4 lightColor;     // rgb = color, a = intensity
    vec4 lightParams;    // x = ambientStrength, y = toneMapAndGamma (0 or 1)
} lightData;

layout(location = 0) out vec4 fragColor;

void main() {
    float normLen = length(inNormal);
    vec3 N = normLen > 1e-6 ? (inNormal / normLen) : vec3(0.0, 1.0, 0.0);

    vec4 texColor = texture(diffuseTex, inUV);
    // Discard alpha-cutout pixels (opaque textures have alpha pinned to 1.0 on load)
    if (texColor.a < 0.5)
        discard;

    // Decode sRGB textures to linear space before lighting when tone mapping + gamma encoding is active
    if (lightData.lightParams.y > 0.5) {
        texColor.rgb = pow(max(texColor.rgb, vec3(0.0)), vec3(2.2));
    }
    vec3 baseColor = inColor * texColor.rgb;

    float ambientStrength = lightData.lightParams.x;
    float intensity = lightData.lightColor.w;
    bool isPointLight = lightData.lightPosition.w > 0.5;

    vec3 L;
    float attenuation = 1.0;
    if (isPointLight) {
        vec3 toLight = lightData.lightPosition.xyz - inWorldPos;
        float dist = length(toLight);
        L = dist > 1e-6 ? (toLight / dist) : vec3(0.0, 1.0, 0.0);
        attenuation = 1.0 / (1.0 + 0.35 * dist * dist);
    } else {
        L = normalize(-lightData.lightDirection.xyz);
    }

    float diff = max(dot(N, L), 0.0);

    vec3 ambient = baseColor * ambientStrength;
    vec3 diffuse = baseColor * lightData.lightColor.rgb * intensity * attenuation * diff;
    vec3 finalColor = ambient + diffuse + inEmission;

    if (lightData.lightParams.y > 0.5) {
        finalColor = finalColor / (finalColor + vec3(1.0));
        finalColor = pow(max(finalColor, vec3(0.0)), vec3(1.0 / 2.2));
    }

    fragColor = vec4(finalColor, 1.0);
}
