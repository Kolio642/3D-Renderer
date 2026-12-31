#include "MeshLoader.h"

#define TINYOBJLOADER_IMPLEMENTATION
#include "tiny_obj_loader.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <vector>
#include <iostream>
#include <string>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <algorithm>
#include <unordered_map>

#include <glm/glm.hpp>

namespace
{
std::string NormalizeTexPath(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

std::vector<uint8_t> ResizeRGBA8(const uint8_t *src, int srcW, int srcH, int dstW, int dstH, bool normalizeRGB)
{
    std::vector<uint8_t> dst(static_cast<size_t>(dstW) * dstH * 4);
    for (int y = 0; y < dstH; y++)
    {
        // Map destination texel center onto source texel grid to avoid half-texel shifts
        float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(dstH) * srcH - 0.5f;
        int y0 = std::clamp(static_cast<int>(std::floor(v)), 0, srcH - 1);
        int y1 = std::min(y0 + 1, srcH - 1);
        float fy = std::clamp(v - static_cast<float>(y0), 0.0f, 1.0f);

        for (int x = 0; x < dstW; x++)
        {
            float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(dstW) * srcW - 0.5f;
            int x0 = std::clamp(static_cast<int>(std::floor(u)), 0, srcW - 1);
            int x1 = std::min(x0 + 1, srcW - 1);
            float fx = std::clamp(u - static_cast<float>(x0), 0.0f, 1.0f);

            float rgba[4]{};
            for (int c = 0; c < 4; c++)
            {
                float p00 = src[(y0 * srcW + x0) * 4 + c];
                float p10 = src[(y0 * srcW + x1) * 4 + c];
                float p01 = src[(y1 * srcW + x0) * 4 + c];
                float p11 = src[(y1 * srcW + x1) * 4 + c];
                rgba[c] = glm::mix(glm::mix(p00, p10, fx), glm::mix(p01, p11, fx), fy);
            }

            if (normalizeRGB)
            {
                // Bilinear averaging shortens interpolated normal vectors; re-normalize back onto the unit hemisphere
                glm::vec3 n(rgba[0] - 127.5f, rgba[1] - 127.5f, rgba[2] - 127.5f);
                float len = glm::length(n);
                if (len > 1e-4f)
                {
                    n = (n / len) * 127.5f + 127.5f;
                    rgba[0] = n.x;
                    rgba[1] = n.y;
                    rgba[2] = n.z;
                }
                rgba[3] = 255.0f;
            }

            for (int c = 0; c < 4; c++)
                dst[(y * dstW + x) * 4 + c] = static_cast<uint8_t>(std::clamp(std::lround(rgba[c]), 0L, 255L));
        }
    }
    return dst;
}

bool IsGrayscaleRGBA(const uint8_t *rgba, int w, int h)
{
    const int total = w * h;
    const int step = std::max(1, total / 4096);
    for (int i = 0; i < total; i += step)
    {
        const uint8_t r = rgba[static_cast<size_t>(i) * 4 + 0];
        const uint8_t g = rgba[static_cast<size_t>(i) * 4 + 1];
        const uint8_t b = rgba[static_cast<size_t>(i) * 4 + 2];
        if (std::abs(int(r) - int(g)) > 2 || std::abs(int(g) - int(b)) > 2)
            return false;
    }
    return true;
}

// Convert a grayscale bump/height texture into a tangent-space normal map (+X right, +Y down matching flipped UVs).
// Uses wrap-around 3x3 Sobel derivatives so tiled bricks and marble floors stay seamless across UV boundaries.
std::vector<uint8_t> HeightToNormalRGBA8(const uint8_t *rgba, int w, int h, float strength)
{
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 4);
    auto sampleH = [&](int x, int y) -> float
    {
        int wx = ((x % w) + w) % w;
        int wy = ((y % h) + h) % h;
        const uint8_t *p = rgba + (static_cast<size_t>(wy) * w + wx) * 4;
        return (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * (1.0f / 255.0f);
    };

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            float tl = sampleH(x - 1, y - 1);
            float t  = sampleH(x,     y - 1);
            float tr = sampleH(x + 1, y - 1);
            float l  = sampleH(x - 1, y);
            float r  = sampleH(x + 1, y);
            float bl = sampleH(x - 1, y + 1);
            float b  = sampleH(x,     y + 1);
            float br = sampleH(x + 1, y + 1);

            float dX = (-tl + tr - 2.0f * l + 2.0f * r - bl + br) * 0.125f;
            float dY = (-tl - 2.0f * t - tr + bl + 2.0f * b + br) * 0.125f;

            glm::vec3 n = glm::normalize(glm::vec3(-dX * strength, -dY * strength, 1.0f));
            size_t idx = (static_cast<size_t>(y) * w + x) * 4;
            out[idx + 0] = static_cast<uint8_t>(std::clamp(std::lround((n.x * 0.5f + 0.5f) * 255.0f), 0L, 255L));
            out[idx + 1] = static_cast<uint8_t>(std::clamp(std::lround((n.y * 0.5f + 0.5f) * 255.0f), 0L, 255L));
            out[idx + 2] = static_cast<uint8_t>(std::clamp(std::lround((n.z * 0.5f + 0.5f) * 255.0f), 0L, 255L));
            out[idx + 3] = 255;
        }
    }
    return out;
}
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

    struct StagedLayer
    {
        std::vector<uint8_t> pixels;
        int width = 0;
        int height = 0;
        bool isNormal = false;
    };

    result.textures.resize(materials.size(), nullptr);
    result.materials.reserve(materials.size());

    std::vector<StagedLayer> stagedLayers;
    std::unordered_map<std::string, int> layerCache;
    int maxLayerDim = 0;

    // Stage unique diffuse ("D|...") and normal/bump ("N|...") layers into one texture2d_array
    // so the ray-tracing compute kernel only needs a single sampler slot regardless of scene size.
    auto registerLayer = [&](const std::string &cacheKey, std::vector<uint8_t> pixels,
                             int w, int h, bool isNormal) -> int
    {
        auto it = layerCache.find(cacheKey);
        if (it != layerCache.end())
            return it->second;

        int layerIdx = static_cast<int>(stagedLayers.size());
        layerCache[cacheKey] = layerIdx;
        maxLayerDim = std::max({maxLayerDim, w, h});
        stagedLayers.push_back({std::move(pixels), w, h, isNormal});
        return layerIdx;
    };

    for (size_t i = 0; i < materials.size(); i++)
    {
        const auto& m = materials[i];

        const std::string diffuseName = NormalizeTexPath(m.diffuse_texname);
        const std::string alphaName = NormalizeTexPath(m.alpha_texname);
        const std::string normalTexName = NormalizeTexPath(!m.bump_texname.empty() ? m.bump_texname : m.displacement_texname);

        app::RTMaterial rtMat{};
        rtMat.name = m.name.empty() ? ("Material_" + std::to_string(i)) : m.name;
        rtMat.alphaCutout = !alphaName.empty();

        if (!diffuseName.empty())
        {
            std::string texPath = mtlDir + diffuseName;
            int w = 0, h = 0, ch = 0;
            stbi_uc *raw = stbi_load(texPath.c_str(), &w, &h, &ch, STBI_rgb_alpha);
            if (raw && w > 0 && h > 0)
            {
                std::vector<uint8_t> rgba(raw, raw + static_cast<size_t>(w) * h * 4);
                stbi_image_free(raw);

                // If a separate map_d file exists on disk, merge it into the alpha channel;
                // otherwise keep map_Kd's embedded alpha (e.g. Sponza TGA cutouts), and force
                // opaque alpha when the material has no map_d (e.g. Sponza lion.tga).
                if (!alphaName.empty())
                {
                    int aw = 0, ah = 0, ach = 0;
                    stbi_uc *mask = stbi_load((mtlDir + alphaName).c_str(), &aw, &ah, &ach, 1);
                    if (mask && aw > 0 && ah > 0)
                    {
                        for (int y = 0; y < h; y++)
                        {
                            int sy = (ah == h) ? y : std::clamp((y * ah) / h, 0, ah - 1);
                            for (int x = 0; x < w; x++)
                            {
                                int sx = (aw == w) ? x : std::clamp((x * aw) / w, 0, aw - 1);
                                rgba[(static_cast<size_t>(y) * w + x) * 4 + 3] = mask[static_cast<size_t>(sy) * aw + sx];
                            }
                        }
                        stbi_image_free(mask);
                    }
                }
                else
                {
                    for (size_t p = 3; p < rgba.size(); p += 4)
                        rgba[p] = 255;
                }

                result.textures[i] = Create2DFromRGBA(gpu, rgba.data(), w, h);
                if (result.textures[i] != nullptr)
                    std::cout << "Loaded texture: " << texPath << '\n';

                std::string cacheKey = "D|" + diffuseName + "|" + alphaName;
                rtMat.textureLayer = registerLayer(cacheKey, std::move(rgba), w, h, false);
            }
            else
            {
                if (raw) stbi_image_free(raw);
                std::cerr << "Failed to load texture " << texPath << '\n';
            }
        }

        if (!normalTexName.empty())
        {
            const float bumpMul = (m.bump_texopt.bump_multiplier > 0.0f) ? m.bump_texopt.bump_multiplier : 1.0f;
            std::string cacheKey = "N|" + normalTexName + "|" + std::to_string(bumpMul);
            auto cached = layerCache.find(cacheKey);
            if (cached != layerCache.end())
            {
                rtMat.normalLayer = cached->second;
            }
            else
            {
                std::string normPath = mtlDir + normalTexName;
                int nw = 0, nh = 0, nch = 0;
                stbi_uc *raw = stbi_load(normPath.c_str(), &nw, &nh, &nch, STBI_rgb_alpha);
                if (raw && nw > 0 && nh > 0)
                {
                    std::vector<uint8_t> normRgba(raw, raw + static_cast<size_t>(nw) * nh * 4);
                    stbi_image_free(raw);

                    // Wavefront bump/map_bump files are often grayscale height maps (e.g. sibenik),
                    // whereas map_Disp in Sponza provides pre-baked RGB tangent-space normal maps (*_ddn.tga).
                    const bool isHeightMap = (nch <= 2) || IsGrayscaleRGBA(normRgba.data(), nw, nh);
                    if (isHeightMap)
                    {
                        float heightScale = (bumpMul != 1.0f) ? (4.0f * bumpMul) : 4.0f;
                        normRgba = HeightToNormalRGBA8(normRgba.data(), nw, nh, heightScale);
                    }

                    rtMat.normalLayer = registerLayer(cacheKey, std::move(normRgba), nw, nh, true);
                }
                else
                {
                    if (raw) stbi_image_free(raw);
                    std::cerr << "Failed to load normal/bump map " << normPath << '\n';
                }
            }
        }
        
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

        // Wavefront illum 6/7 = refractive glass; 0 < d < 1 = partial dissolve (ignore d == 0 since
        // Blender's export of Crytek Sponza sets d=0.0 on opaque illum 2 brick/stone/fabric materials);
        // require Kd=0 and Tf<1 on illum 4 because Blender exports opaque walls with illum 4 + Tf=1.
        bool hasRefractionIllum = (m.illum == 6 || m.illum == 7);
        bool hasPartialDissolve = (m.dissolve > 1e-4f && m.dissolve < 0.999f);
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

    if (stagedLayers.empty())
    {
        result.textureWidth = 1;
        result.textureHeight = 1;
        result.textureLayers = 1;
        result.rtTexturePixels = {255, 255, 255, 255};
    }
    else
    {
        const int targetDim = std::clamp(maxLayerDim, 1, 1024);
        const size_t layerBytes = static_cast<size_t>(targetDim) * targetDim * 4;
        result.textureWidth = static_cast<uint32_t>(targetDim);
        result.textureHeight = static_cast<uint32_t>(targetDim);
        result.textureLayers = static_cast<uint32_t>(stagedLayers.size());
        result.rtTexturePixels.reserve(layerBytes * stagedLayers.size());

        for (const auto &layer : stagedLayers)
        {
            if (layer.width == targetDim && layer.height == targetDim)
            {
                result.rtTexturePixels.insert(result.rtTexturePixels.end(),
                                              layer.pixels.begin(), layer.pixels.end());
            }
            else
            {
                std::vector<uint8_t> resized = ResizeRGBA8(
                    layer.pixels.data(), layer.width, layer.height, targetDim, targetDim, layer.isNormal);
                result.rtTexturePixels.insert(result.rtTexturePixels.end(),
                                              resized.begin(), resized.end());
            }
        }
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

SDL_GPUTexture* MeshLoader::Create2DFromRGBA(SDL_GPUDevice* gpu,
                                             const uint8_t* pixels,
                                             int width,
                                             int height)
{
    if (!gpu || !pixels || width <= 0 || height <= 0)
        return nullptr;

    Uint32 imageSize = static_cast<Uint32>(width) * static_cast<Uint32>(height) * 4u;

    SDL_GPUTextureCreateInfo texInfo{};
    texInfo.type = SDL_GPU_TEXTURETYPE_2D;
    texInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    texInfo.width = static_cast<Uint32>(width);
    texInfo.height = static_cast<Uint32>(height);
    texInfo.layer_count_or_depth = 1;
    texInfo.num_levels = 1;
    texInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(gpu, &texInfo);

    SDL_GPUTransferBufferCreateInfo transferInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, imageSize, 0};
    SDL_GPUTransferBuffer *transferBuffer = SDL_CreateGPUTransferBuffer(gpu, &transferInfo);
    void *mapped = transferBuffer ? SDL_MapGPUTransferBuffer(gpu, transferBuffer, false) : nullptr;
    SDL_GPUCommandBuffer *cmd = (texture && mapped) ? SDL_AcquireGPUCommandBuffer(gpu) : nullptr;
    if (!cmd)
    {
        if (mapped) SDL_UnmapGPUTransferBuffer(gpu, transferBuffer);
        if (transferBuffer) SDL_ReleaseGPUTransferBuffer(gpu, transferBuffer);
        if (texture) SDL_ReleaseGPUTexture(gpu, texture);
        return nullptr;
    }

    std::memcpy(mapped, pixels, imageSize);
    SDL_UnmapGPUTransferBuffer(gpu, transferBuffer);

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

SDL_GPUTexture* MeshLoader::LoadTexture(SDL_GPUDevice* gpu,
                                       const std::string& path)
{
    int width, height, channels;
    stbi_uc *pixels = stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (!pixels)
    {
        std::cerr << "Failed to load texture " << path << '\n';
        return nullptr;
    }

    SDL_GPUTexture *texture = Create2DFromRGBA(gpu, pixels, width, height);
    stbi_image_free(pixels);
    return texture;
}