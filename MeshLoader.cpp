#include "MeshLoader.h"

#define TINYOBJLOADER_IMPLEMENTATION
#include "tiny_obj_loader.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <vector>
#include <iostream>
#include <string>
#include <cmath>
#include <limits>
#include <algorithm>
#include <unordered_map>

#include <glm/glm.hpp>

namespace
{
struct VertexKey
{
    tinyobj::index_t idx;
    int material_id;
    // Include quantized fallback normals so hard edges without `vn` don't merge and smear
    int nx, ny, nz;
};

inline void HashCombine(size_t &seed, size_t v)
{
    seed ^= v + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
}

struct VertexKeyHasher
{
    size_t operator()(const VertexKey &key) const
    {
        size_t h = 0;
        HashCombine(h, std::hash<int>{}(key.idx.vertex_index));
        HashCombine(h, std::hash<int>{}(key.idx.normal_index));
        HashCombine(h, std::hash<int>{}(key.idx.texcoord_index));
        HashCombine(h, std::hash<int>{}(key.material_id));
        HashCombine(h, std::hash<int>{}(key.nx));
        HashCombine(h, std::hash<int>{}(key.ny));
        HashCombine(h, std::hash<int>{}(key.nz));
        return h;
    }
};

struct VertexKeyEqual
{
    bool operator()(const VertexKey &a, const VertexKey &b) const
    {
        return a.idx.vertex_index == b.idx.vertex_index &&
               a.idx.normal_index == b.idx.normal_index &&
               a.idx.texcoord_index == b.idx.texcoord_index &&
               a.material_id == b.material_id &&
               a.nx == b.nx && a.ny == b.ny && a.nz == b.nz;
    }
};
}

app::LoadedMesh MeshLoader::LoadOBJ(SDL_GPUDevice* gpu,
                              const std::string& objPath,
                              const std::string& mtlDir) 
{
    app::LoadedMesh result;

    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warn, err;

    if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err, objPath.c_str(), mtlDir.c_str()))
    {
        std::cerr << "Failed to load OBJ " << warn << err << '\n';
        return result;
    }

    result.textures.resize(materials.size(), nullptr);
    result.materials.reserve(materials.size());
    for (size_t i = 0; i < materials.size(); i++)
    {
        const auto& m = materials[i];
        if (!m.diffuse_texname.empty())
        {
            std::string texPath = mtlDir + m.diffuse_texname;
            result.textures[i] = LoadTexture(gpu, texPath);
            if (result.textures[i] != nullptr)
            {
                std::cout << "Loaded texture: " << texPath << '\n';
            }
        }

        app::RTMaterial rtMat{};
        rtMat.name = m.name.empty() ? ("Material_" + std::to_string(i)) : m.name;
        
        glm::vec3 kd(m.diffuse[0], m.diffuse[1], m.diffuse[2]);
        // Some exporters emit Kd=0 alongside map_Kd; treat as white so texture multiply stays visible
        if (!m.diffuse_texname.empty() && glm::length(kd) < 1e-4)
            kd = glm::vec3(1.0f);

        rtMat.albedo = kd;
        rtMat.specular = glm::vec3(m.specular[0], m.specular[1], m.specular[2]);
        rtMat.emission = glm::vec3(m.emission[0], m.emission[1], m.emission[2]);
        // Blinn-Phong exponent Ns -> microfacet roughness approximation
        rtMat.roughness = glm::clamp(std::sqrt(2.0f / (std::max(m.shininess, 0.0f) + 2.0f)), 0.0f, 1.0f);
        rtMat.ior = std::max(m.ior, 1.0f);

        glm::vec3 tf(m.transmittance[0], m.transmittance[1], m.transmittance[2]);
        float maxTf = std::max({tf.r, tf.g, tf.b});

        // Wavefront illum 6/7 = refractive glass; d < 1 = partial dissolve;
        // require Kd=0 and Tf<1 on illum 4 because Blender exports opaque walls with illum 4 + Tf=1
        bool hasRefractionIllum = (m.illum == 6 || m.illum == 7);
        bool hasPartialDissolve = (m.dissolve < 1.0f);
        bool hasFilteredIllum4 = (m.illum == 4 && maxTf > 0.0f && maxTf < 0.999f && glm::length(kd) < 1e-4f);

        if(hasRefractionIllum)
            rtMat.transmission = 1.0f;
        else if(hasPartialDissolve)
            rtMat.transmission = glm::clamp(1.0f - m.dissolve, 0.0f, 1.0f);
        else if(hasFilteredIllum4)
            rtMat.transmission = 1.0f;
        else
            rtMat.transmission = 0.0f;

        rtMat.transmittance = (maxTf > 0.0f) ? tf : glm::vec3(1.0f);

        result.materials.push_back(rtMat);
    }

    std::vector<app::Vertex> vertices;

    // Map: material_id -> list of indices using the same Texture (material)
    std::unordered_map<int, std::vector<Uint32>> materialIndices;

    // Center and scale the model
    glm::vec3 minBounds(std::numeric_limits<float>::max());
    glm::vec3 maxBounds(std::numeric_limits<float>::lowest());

    std::unordered_map<VertexKey, Uint32, VertexKeyHasher, VertexKeyEqual> uniqueVertices;
    uniqueVertices.reserve(attrib.vertices.size() / 3);

    int defaultMaterialId = -1;

    for (const auto &shape : shapes)
    {
        size_t index_offset = 0;

        // Loop over faces (polygons)
        for (size_t f = 0; f < shape.mesh.num_face_vertices.size(); f++)
        {
            // Number of vertices in this face
            size_t fv = size_t(shape.mesh.num_face_vertices[f]);

            // Get the material ID for this face
            int material_id = shape.mesh.material_ids[f];

            if(material_id <0 || material_id >= static_cast<int>(materials.size()))
            {
                if(defaultMaterialId == -1)
                {
                    defaultMaterialId = static_cast<int>(result.materials.size());
                    app::RTMaterial fallback{};
                    fallback.name = "Default";
                    result.materials.push_back(fallback);
                    result.textures.push_back(nullptr);
                }
                material_id = defaultMaterialId;
            }

            // Extract diffuse and emissive colors from the material
            glm::vec3 matColor = glm::vec3(1.0f, 1.0f, 1.0f);
            glm::vec3 matEmission = glm::vec3(0.0f, 0.0f, 0.0f);
            if (material_id >= 0 && material_id < static_cast<int>(materials.size()))
            {
                if (materials[material_id].diffuse_texname.empty() || result.textures[material_id] == nullptr)
                {
                    matColor = glm::vec3(
                        materials[material_id].diffuse[0],
                        materials[material_id].diffuse[1],
                        materials[material_id].diffuse[2]);
                }
                matEmission = glm::vec3(
                    materials[material_id].emission[0],
                    materials[material_id].emission[1],
                    materials[material_id].emission[2]);
            }
            else if (material_id == defaultMaterialId)
            {
                matColor = result.materials[defaultMaterialId].albedo;
            }

            // Compute geometric face normal as fallback when the OBJ lacks vertex normals
            glm::vec3 faceNormal(0.0f, 1.0f, 0.0f);
            if (fv >= 3)
            {
                tinyobj::index_t i0 = shape.mesh.indices[index_offset + 0];
                tinyobj::index_t i1 = shape.mesh.indices[index_offset + 1];
                tinyobj::index_t i2 = shape.mesh.indices[index_offset + 2];
                glm::vec3 p0(
                    attrib.vertices[3 * i0.vertex_index + 0],
                    attrib.vertices[3 * i0.vertex_index + 1],
                    attrib.vertices[3 * i0.vertex_index + 2]);
                glm::vec3 p1(
                    attrib.vertices[3 * i1.vertex_index + 0],
                    attrib.vertices[3 * i1.vertex_index + 1],
                    attrib.vertices[3 * i1.vertex_index + 2]);
                glm::vec3 p2(
                    attrib.vertices[3 * i2.vertex_index + 0],
                    attrib.vertices[3 * i2.vertex_index + 1],
                    attrib.vertices[3 * i2.vertex_index + 2]);
                glm::vec3 crossN = glm::cross(p1 - p0, p2 - p0);
                float len = glm::length(crossN);
                if (len > 1e-8f)
                    faceNormal = crossN / len;
            }

            for (size_t v = 0; v < fv; v++)
            {
                tinyobj::index_t idx = shape.mesh.indices[index_offset + v];
                int qnx = 0, qny = 0, qnz = 0;
                if (idx.normal_index < 0)
                {
                    qnx = static_cast<int>(std::lround(faceNormal.x * 1000.0f));
                    qny = static_cast<int>(std::lround(faceNormal.y * 1000.0f));
                    qnz = static_cast<int>(std::lround(faceNormal.z * 1000.0f));
                }
                VertexKey key{idx, material_id, qnx, qny, qnz};

                // If we haven't seen this vertex, create and store it
                if (uniqueVertices.count(key) == 0)
                {
                    app::Vertex vertex{};
                    vertex.position = {
                        attrib.vertices[3 * idx.vertex_index + 0],
                        attrib.vertices[3 * idx.vertex_index + 1],
                        attrib.vertices[3 * idx.vertex_index + 2]};

                    if (idx.normal_index >= 0)
                    {
                        vertex.normal = {
                            attrib.normals[3 * idx.normal_index + 0],
                            attrib.normals[3 * idx.normal_index + 1],
                            attrib.normals[3 * idx.normal_index + 2]};
                    }
                    else
                    {
                        vertex.normal = faceNormal;
                    }

                    vertex.color = matColor;
                    vertex.emission = matEmission;

                    if (idx.texcoord_index >= 0)
                    {
                        vertex.uv = {
                            attrib.texcoords[2 * idx.texcoord_index + 0],
                            // OBJ UVs have V=0 at bottom-left; Metal/SDL_GPU expects V=0 at top-left
                            1.0f - attrib.texcoords[2 * idx.texcoord_index + 1]
                        };
                    }

                    minBounds = glm::min(minBounds, vertex.position);
                    maxBounds = glm::max(maxBounds, vertex.position);

                    // Add new vertex to array
                    vertices.push_back(vertex);

                    // Record it's location in the hash map
                    uniqueVertices[key] = static_cast<Uint32>(vertices.size() - 1);
                }

                materialIndices[material_id].push_back(uniqueVertices[key]);
            }

            index_offset += fv;
        }
    }

    // Flatten the Indices-Map into a single indices map
    std::vector<Uint32> indices;
    for (const auto &[matId, matIdxList] : materialIndices)
    {
        app::SubMesh subMesh{};
        subMesh.materialId = matId;
        subMesh.indexOffset = static_cast<Uint32>(indices.size());
        subMesh.indexCount = static_cast<Uint32>(matIdxList.size());
        result.subMeshes.push_back(subMesh); // Store the Mesh in the member variable

        indices.insert(indices.end(), matIdxList.begin(), matIdxList.end());
    }

    // Normalize every model into [-1, +1]^3 around origin so camera, light falloff, and bias stay scale-invariant
    if(vertices.empty())
        return result;

    glm::vec3 center = (minBounds + maxBounds) * 0.5f;
    glm::vec3 extents = maxBounds - minBounds;
    float maxExtent = std::max({extents.x, extents.y, extents.z});
    float scale = (maxExtent > 1e-8f) ? (2.0f / maxExtent) : 1.0f;

    for (auto &v : vertices)
    {
        v.position = (v.position - center) * scale;
    }

    result.vertices = std::move(vertices);
    result.indices  = std::move(indices);

    return result;
}

SDL_GPUTexture* MeshLoader::LoadTexture(SDL_GPUDevice* gpu,
                                       const std::string& path)
{
    int width, height, channels;
    // Force 4 channels (RGBA)
    stbi_uc *pixels = stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (!pixels)
    {
        std::cerr << "Failed to load texture " << path << '\n';
        return nullptr;
    }

    if (!gpu || width <= 0 || height <= 0)
    {
        stbi_image_free(pixels);
        return nullptr;
    }

    Uint32 imageSize = static_cast<Uint32>(width) * static_cast<Uint32>(height) * 4u;

    // Create the GPU Texture
    SDL_GPUTextureCreateInfo texInfo{};
    texInfo.type = SDL_GPU_TEXTURETYPE_2D;
    texInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    texInfo.width = static_cast<Uint32>(width);
    texInfo.height = static_cast<Uint32>(height);
    texInfo.layer_count_or_depth = 1;
    texInfo.num_levels = 1;
    texInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER; // This tell SDL that we will sample the texture in a shader
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(gpu, &texInfo);

    // Create Transfer Buffer and Copy Pixels
    SDL_GPUTransferBufferCreateInfo transferInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, imageSize, 0};
    SDL_GPUTransferBuffer *transferBuffer = SDL_CreateGPUTransferBuffer(gpu, &transferInfo);
    void *mapped = transferBuffer ? SDL_MapGPUTransferBuffer(gpu, transferBuffer, false) : nullptr;
    SDL_GPUCommandBuffer *cmd = (texture && mapped) ? SDL_AcquireGPUCommandBuffer(gpu) : nullptr;
    if (!cmd)
    {
        if (mapped) SDL_UnmapGPUTransferBuffer(gpu, transferBuffer);
        if (transferBuffer) SDL_ReleaseGPUTransferBuffer(gpu, transferBuffer);
        if (texture) SDL_ReleaseGPUTexture(gpu, texture);
        stbi_image_free(pixels);
        return nullptr;
    }

    std::memcpy(mapped, pixels, imageSize);
    SDL_UnmapGPUTransferBuffer(gpu, transferBuffer);
    stbi_image_free(pixels);

    // Upload to GPU texture using a copy pass
    SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(cmd);

    SDL_GPUTextureTransferInfo source{};
    source.transfer_buffer = transferBuffer;
    source.offset = 0;

    SDL_GPUTextureRegion destination{};
    destination.texture = texture;
    destination.w = static_cast<Uint32>(width);
    destination.h = static_cast<Uint32>(height);
    destination.d = 1;

    SDL_UploadToGPUTexture(copyPass, &source, &destination, false);

    SDL_EndGPUCopyPass(copyPass);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(gpu, transferBuffer);

    return texture;
}