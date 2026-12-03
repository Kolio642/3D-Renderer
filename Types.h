#pragma once

#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/mat4x4.hpp>

#include <vector>
#include <string>

// Internal Constants & Structs
namespace app
{
    const int WIDTH = 1200;
    const int HEIGHT = 800;
    const float CAMERA_DISTANCE = 3.6f;
    const float CAMERA_HEIGHT = 0.0f;
    const float WORLD_SPIN_SPEED = 0.6f;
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
    
    enum MaterialType
    {
        DIFFUSE = 0,
        MIRROR = 1,
        EMISSIVE = 2
    };

    enum RenderMode
    {
        RASTERIZATION = 0,
        RAY_TRACING = 1
    };

    struct RTMaterial
    {
        std::string name;
        // Surface reflectance
        glm::vec3 albedo;
        // Emitted light (Ke)
        glm::vec3 emission;
        float roughness;
        MaterialType type;
    };
    
    struct RTTriangle
    {
        // Post-normalization vector normals
        glm::vec3 v0, v1, v2;
        // Per-vertex normals
        glm::vec3 n0, n1, n2;
        glm::vec3 faceNormal;
        int materialIndex;
    };

    struct PointLight
    {
        glm::vec3 position;
        glm::vec3 color;
        float intensity;
    };
    
    struct LoadedMesh
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<SubMesh> subMeshes;
        std::vector<SDL_GPUTexture *> textures;
        std::vector<RTMaterial> materials;
    };
}