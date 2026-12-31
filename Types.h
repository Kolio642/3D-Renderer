#pragma once

#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/mat4x4.hpp>

#include <cstdint>
#include <vector>
#include <string>

// Internal Constants & Structs
namespace app
{
    const int WIDTH = 1200;
    const int HEIGHT = 800;
    const float CAMERA_DISTANCE = 3.6f;
    const float CAMERA_HEIGHT = 0.0f;
    const float CAMERA_SPEED = 1.5f;
    const float MOUSE_SENSITIVITY = 0.1f;

    struct SubMesh
    {
        Uint32 indexOffset;
        Uint32 indexCount;
        int materialId;
    };
    
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec3 color;
        glm::vec3 emission;
        glm::vec2 uv; // Uvs (Texture Coordinates)
    };

    // Data for the Vertex Shader
    struct VertexUniforms
    {
        glm::mat4 mvp;
        glm::mat4 model;
    };

    // Data for the Fragment Shader
    struct FragmentUniforms
    {
        glm::vec4 lightDirection; // xyz = direction (directional mode)
        glm::vec4 lightPosition;  // xyz = position (point mode), w = 1 point / 0 directional
        glm::vec4 lightColor;     // rgb = color, a = intensity
        glm::vec4 lightParams;    // x = ambientStrength, y = toneMapAndGamma (0/1)
    };


    struct SceneEntry
    {
        std::string displayName;
        std::string objPath;
        std::string mtlDir;
    };

    enum RenderMode
    {
        RASTERIZATION = 0,
        RAY_TRACING = 1
    };

    struct RTMaterial
    {
        std::string name;
        glm::vec3 albedo{0.8f};
        glm::vec3 specular{0.0f};
        glm::vec3 emission{0.0f};
        glm::vec3 transmittance{1.0f};
        float roughness = 1.0f;
        float transmission = 0.0f;
        float ior = 1.5f;
        int32_t textureLayer = -1; // -1 = untextured
        bool alphaCutout = false;
        int32_t normalLayer = -1;  // -1 = no normal/bump map
        float normalStrength = 1.0f;
    };
    
    struct RTTriangle
    {
        // Post-normalization vector normals
        glm::vec3 v0, v1, v2;
        // Per-vertex normals
        glm::vec3 n0, n1, n2;
        glm::vec2 uv0{0.0f}, uv1{0.0f}, uv2{0.0f};
        glm::vec3 faceNormal;
        int materialIndex;
    };

    struct PointLight
    {
        glm::vec3 position;
        glm::vec3 color;
        float intensity;
    };

    // GPU-data structs: Metal float3 is 16-byte aligned (same size as float4),
    // so vec3 fields are stored as vec4 with scalars packed into .w/.a to match MSL byte-for-byte.
    // Triangle data is split hot (48 B positions tested inside the BVH inner loop) vs
    // cold (80 B normals, UVs, and material ID fetched only once on the winning hit).

    struct GPURTTriangle    // Hot intersection data: 48 bytes (16-byte aligned)
    {
        glm::vec4 v0;       // xyz = vertex 0, w = 1.0 if alpha-cutout or transmissive (else 0.0)
        glm::vec4 e1;       // xyz = v1 - v0 (precomputed edge 1)
        glm::vec4 e2;       // xyz = v2 - v0 (precomputed edge 2)
    };

    struct GPURTTriangleAttribs // Cold shading data: 80 bytes (16-byte aligned)
    {
        glm::vec4 n0;           // xyz - vertex normal
        glm::vec4 n1;
        glm::vec4 n2;
        glm::vec4 uv01;         // xy = uv0, zw = uv1
        glm::vec2 uv2;          // xy = uv2
        int32_t materialIndex;  // Index to GPUMaterial buffer
        int32_t _pad0;
    };

    struct GPUMaterial  // 16-byte aligned (80 bytes)
    {
        glm::vec4 albedo;           // rgb - Kd, a - roughness
        glm::vec4 specular;         // rgb - Ks, a - transmission
        glm::vec4 emission;         // rgb - Ke, a - ior
        glm::vec4 transmittance;    // rgb - Tf, a - normalStrength
        glm::ivec4 texInfo;         // x = diffuseLayer (-1 = none), y = alphaCutout (0/1), z = normalLayer (-1 = none), w = unused
    };
    
    struct GPUPointLight
    {
        glm::vec4 position;         // xyz - world position, w - padding
        glm::vec4 colorIntensity;   // rgba (colour + intensity)
    };
    
    struct GPUBVHNode
    {
        glm::vec4 boundsMin;
        glm::vec4 boundsMax;
        int32_t leftChild;         // -1 if leaf
        int32_t rightChild;        // -1 if leaf 
        int32_t triangleStart;     // First index in triangle buffer (leaves only)
        int32_t triangleCount;     // > 0 for leaf, 0 for internal node
    };
    

    struct RTUniforms
    {
        glm::vec4 cameraPos;
        glm::vec4 cameraForward;
        glm::vec4 cameraRight;
        glm::vec4 cameraUp;
        uint32_t width;
        uint32_t height;
        uint32_t lightCount;
        float tanHalfFov;           // std::tan(glm::radians(fov) * 0.5f)
        uint32_t debugMode;         // 0 = Final, 1 = Albedo, 2 = Normals, 3 = Depth, 4 = BVH Heatmap
        float ambientStrength;
        float shadowBias;
        uint32_t sampleCount;
        uint32_t jitterEnabled;
        uint32_t maxBounces;
        uint32_t showBVHBounds;     // 0 = off, 1 = wireframe overlay
        uint32_t bvhDebugDepth;     // BVH tree depth to visualize
        uint32_t emissiveCount;
        uint32_t diffuseGI;         // 0 = off, 1 = indirect diffuse bounces
        uint32_t useAreaLights;     // 0 = point lights, 1 = sample emissive triangles
        float headlampIntensity;    // 0 = off, >0 = camera-mounted fill light
        glm::vec4 sunDir;           // xyz = direction TO sun (normalized), w = enabled (0/1)
        glm::vec4 sunColorIntensity;// rgb = sun color, a = intensity
        glm::vec4 skyParams;        // x = skyEnabled (0/1), y = skyIntensity, z = toneMapAndGamma (0/1), w = normalMapsEnabled (0/1)
    };
    
    struct LoadedMesh
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<SubMesh> subMeshes;
        std::vector<SDL_GPUTexture *> textures;
        std::vector<RTMaterial> materials;
        // Uniform-dimension texture slices packed sequentially for SDL_GPU_TEXTURETYPE_2D_ARRAY
        std::vector<uint8_t> rtTexturePixels;
        uint32_t textureWidth = 1;
        uint32_t textureHeight = 1;
        uint32_t textureLayers = 1;
    };

    static_assert(sizeof(GPURTTriangle) % 16 == 0, "GPURTTriangle must match raytrace.msl");
    static_assert(sizeof(GPURTTriangleAttribs) % 16 == 0, "GPURTTriangleAttribs must match raytrace.msl");
    static_assert(sizeof(GPUMaterial) % 16 == 0, "GPUMaterial must match raytrace.msl");
    static_assert(sizeof(GPUPointLight) % 16 == 0, "GPUPointLight must match raytrace.msl");
    static_assert(sizeof(GPUBVHNode) % 16 == 0, "GPUBVHNode must match raytrace.msl");
    static_assert(sizeof(RTUniforms) % 16 == 0, "RTUniforms must match raytrace.msl");
}