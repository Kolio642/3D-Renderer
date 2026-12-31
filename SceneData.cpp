#include "Types.h"

#include "SceneData.h"

#include <vector>
#include <cstring>

#include <glm/glm.hpp>

void SceneData::UploadMesh(SDL_GPUDevice *gpu, app::LoadedMesh &&mesh)
{
    Clear();
    this->gpu = gpu;

    if (!gpu || mesh.indices.empty())
    {
        if (gpu)
        {
            for (SDL_GPUTexture *tex : mesh.textures)
                if (tex) SDL_ReleaseGPUTexture(gpu, tex);
        }
        mesh.textures.clear();
        return;
    }

    // 1. Create the 1x1 white FallBackTexture so untextured raster submeshes can bind cleanly without shader branches
    SDL_GPUTextureCreateInfo fallbackInfo{};
    fallbackInfo.type = SDL_GPU_TEXTURETYPE_2D;
    fallbackInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    fallbackInfo.width = 1;
    fallbackInfo.height = 1;
    fallbackInfo.layer_count_or_depth = 1;
    fallbackInfo.num_levels = 1;
    fallbackInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    fallBackTexture = SDL_CreateGPUTexture(gpu, &fallbackInfo);

    SDL_GPUTransferBufferCreateInfo fallbackTransferInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 4, 0};
    SDL_GPUTransferBuffer *fallbackTransfer = SDL_CreateGPUTransferBuffer(gpu, &fallbackTransferInfo);
    void *map = fallbackTransfer ? SDL_MapGPUTransferBuffer(gpu, fallbackTransfer, false) : nullptr;
    SDL_GPUCommandBuffer *fallbackCmd = (fallBackTexture && map) ? SDL_AcquireGPUCommandBuffer(gpu) : nullptr;
    if (!fallBackTexture || !fallbackTransfer || !map || !fallbackCmd)
    {
        if (map) SDL_UnmapGPUTransferBuffer(gpu, fallbackTransfer);
        if (fallbackTransfer) SDL_ReleaseGPUTransferBuffer(gpu, fallbackTransfer);
        for (SDL_GPUTexture *tex : mesh.textures)
            if (tex) SDL_ReleaseGPUTexture(gpu, tex);
        mesh.textures.clear();
        Clear();
        return;
    }

    Uint8 whitePixel[4] = {255, 255, 255, 255};
    std::memcpy(map, whitePixel, 4);
    SDL_UnmapGPUTransferBuffer(gpu, fallbackTransfer);

    SDL_GPUCopyPass *fallbackCopy = SDL_BeginGPUCopyPass(fallbackCmd);

    SDL_GPUTextureTransferInfo fallbackSource{};
    fallbackSource.transfer_buffer = fallbackTransfer;
    fallbackSource.offset = 0;

    SDL_GPUTextureRegion fallbackDest{};
    fallbackDest.texture = fallBackTexture;
    fallbackDest.w = 1;
    fallbackDest.h = 1;
    fallbackDest.d = 1;

    SDL_UploadToGPUTexture(fallbackCopy, &fallbackSource, &fallbackDest, false);
    SDL_EndGPUCopyPass(fallbackCopy);
    SDL_SubmitGPUCommandBuffer(fallbackCmd);
    SDL_ReleaseGPUTransferBuffer(gpu, fallbackTransfer);
    
    // 2. Keep ownership of submeshes, textures and CPU ray-tracing data
    subMeshes = std::move(mesh.subMeshes);
    textures = std::move(mesh.textures);
    rtMaterials = std::move(mesh.materials);

    // Upload 2D texture array for ray tracing compute shader (always at least a 1x1x1 white slice
    // so texture2d_array<float> binds validly even on untextured scenes) with hardware REPEAT per slice.
    if (mesh.textureWidth > 0 && mesh.textureHeight > 0 && mesh.textureLayers > 0 && !mesh.rtTexturePixels.empty())
    {
        SDL_GPUTextureCreateInfo arrInfo{};
        arrInfo.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        arrInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        arrInfo.width = mesh.textureWidth;
        arrInfo.height = mesh.textureHeight;
        arrInfo.layer_count_or_depth = mesh.textureLayers;
        arrInfo.num_levels = 1;
        arrInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        rtTextureArray = SDL_CreateGPUTexture(gpu, &arrInfo);

        Uint32 totalBytes = static_cast<Uint32>(mesh.rtTexturePixels.size());
        SDL_GPUTransferBufferCreateInfo arrTransferInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, totalBytes, 0};
        SDL_GPUTransferBuffer *arrTransfer = SDL_CreateGPUTransferBuffer(gpu, &arrTransferInfo);
        void *arrMap = arrTransfer ? SDL_MapGPUTransferBuffer(gpu, arrTransfer, false) : nullptr;
        SDL_GPUCommandBuffer *arrCmd = (rtTextureArray && arrMap) ? SDL_AcquireGPUCommandBuffer(gpu) : nullptr;

        if (arrCmd)
        {
            std::memcpy(arrMap, mesh.rtTexturePixels.data(), totalBytes);
            SDL_UnmapGPUTransferBuffer(gpu, arrTransfer);

            SDL_GPUCopyPass *arrCopy = SDL_BeginGPUCopyPass(arrCmd);
            Uint32 layerBytes = mesh.textureWidth * mesh.textureHeight * 4u;
            for (Uint32 layer = 0; layer < mesh.textureLayers; layer++)
            {
                SDL_GPUTextureTransferInfo src{};
                src.transfer_buffer = arrTransfer;
                src.offset = layer * layerBytes;
                src.pixels_per_row = mesh.textureWidth;
                src.rows_per_layer = mesh.textureHeight;

                SDL_GPUTextureRegion dst{};
                dst.texture = rtTextureArray;
                dst.layer = layer;
                dst.w = mesh.textureWidth;
                dst.h = mesh.textureHeight;
                dst.d = 1;

                SDL_UploadToGPUTexture(arrCopy, &src, &dst, false);
            }
            SDL_EndGPUCopyPass(arrCopy);
            SDL_SubmitGPUCommandBuffer(arrCmd);
        }
        else if (arrMap)
        {
            SDL_UnmapGPUTransferBuffer(gpu, arrTransfer);
        }
        if (arrTransfer)
            SDL_ReleaseGPUTransferBuffer(gpu, arrTransfer);
    }
    // All slices are already copied into GPU memory via SDL_SubmitGPUCommandBuffer; release CPU staging buffer now
    mesh.rtTexturePixels.clear();
    mesh.rtTexturePixels.shrink_to_fit();

    rtTriangles.clear();
    rtTriangles.reserve(mesh.indices.size() / 3);
    for(const auto &sub : subMeshes)
    {
        for(Uint32 i = 0; i + 2 < sub.indexCount; i += 3)
        {
            const auto &v0 = mesh.vertices[mesh.indices[sub.indexOffset + i + 0]];
            const auto &v1 = mesh.vertices[mesh.indices[sub.indexOffset + i + 1]];
            const auto &v2 = mesh.vertices[mesh.indices[sub.indexOffset + i + 2]];

            app::RTTriangle tri{};
            tri.v0 = v0.position;
            tri.v1 = v1.position;
            tri.v2 = v2.position;
            tri.n0 = v0.normal;
            tri.n1 = v1.normal;
            tri.n2 = v2.normal;
            tri.uv0 = v0.uv;
            tri.uv1 = v1.uv;
            tri.uv2 = v2.uv;

            glm::vec3 crossN = glm::cross(tri.v1 - tri.v0, tri.v2 - tri.v0);
            float len = glm::length(crossN);
            tri.faceNormal = (len > 1e-8f) ? (crossN / len) : glm::vec3(0.0f, 1.0f, 0.0f);
            tri.materialIndex = sub.materialId;

            rtTriangles.push_back(tri);
        }
    }

    // 3. Vertex Buffer setup
    uint32_t vertexCount = static_cast<uint32_t>(mesh.vertices.size());
    size_t vertexBufferSize = vertexCount * sizeof(app::Vertex);

    SDL_GPUBufferCreateInfo vertexBufferInfo{SDL_GPU_BUFFERUSAGE_VERTEX, (Uint32)vertexBufferSize, 0};
    vertexBuffer = SDL_CreateGPUBuffer(gpu, &vertexBufferInfo);

    SDL_GPUTransferBufferCreateInfo vertexTransferInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)vertexBufferSize, 0};
    SDL_GPUTransferBuffer *vertexTransferBuffer = SDL_CreateGPUTransferBuffer(gpu, &vertexTransferInfo);
    void *vertexMapPtr = vertexTransferBuffer ? SDL_MapGPUTransferBuffer(gpu, vertexTransferBuffer, false) : nullptr;

    // 4. Index Buffer setup
    uint32_t indexCount = static_cast<uint32_t>(mesh.indices.size());
    size_t indexBufferSize = indexCount * sizeof(Uint32);

    SDL_GPUBufferCreateInfo indexBufferInfo{SDL_GPU_BUFFERUSAGE_INDEX, (Uint32)indexBufferSize, 0};
    indexBuffer = SDL_CreateGPUBuffer(gpu, &indexBufferInfo);

    SDL_GPUTransferBufferCreateInfo indicesTransferInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)indexBufferSize, 0};
    SDL_GPUTransferBuffer *indicesTransferBuffer = SDL_CreateGPUTransferBuffer(gpu, &indicesTransferInfo);
    void *indicesMapPtr = indicesTransferBuffer ? SDL_MapGPUTransferBuffer(gpu, indicesTransferBuffer, false) : nullptr;

    SDL_GPUCommandBuffer *uploadCmdBuf = (vertexBuffer && vertexMapPtr && indexBuffer && indicesMapPtr)
                                             ? SDL_AcquireGPUCommandBuffer(gpu)
                                             : nullptr;
    if (!uploadCmdBuf)
    {
        if (vertexMapPtr) SDL_UnmapGPUTransferBuffer(gpu, vertexTransferBuffer);
        if (indicesMapPtr) SDL_UnmapGPUTransferBuffer(gpu, indicesTransferBuffer);
        if (vertexTransferBuffer) SDL_ReleaseGPUTransferBuffer(gpu, vertexTransferBuffer);
        if (indicesTransferBuffer) SDL_ReleaseGPUTransferBuffer(gpu, indicesTransferBuffer);
        Clear();
        return;
    }

    std::memcpy(vertexMapPtr, mesh.vertices.data(), vertexBufferSize);
    SDL_UnmapGPUTransferBuffer(gpu, vertexTransferBuffer);

    std::memcpy(indicesMapPtr, mesh.indices.data(), indexBufferSize);
    SDL_UnmapGPUTransferBuffer(gpu, indicesTransferBuffer);

    // 5. Upload both Buffers to GPU
    SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(uploadCmdBuf);

    SDL_GPUTransferBufferLocation vertexSource = {vertexTransferBuffer, 0};
    SDL_GPUBufferRegion vertexDestination = {vertexBuffer, 0, (Uint32)vertexBufferSize};
    SDL_UploadToGPUBuffer(copyPass, &vertexSource, &vertexDestination, false);

    SDL_GPUTransferBufferLocation indicesSource = {indicesTransferBuffer, 0};
    SDL_GPUBufferRegion indicesDestination = {indexBuffer, 0, (Uint32)indexBufferSize};
    SDL_UploadToGPUBuffer(copyPass, &indicesSource, &indicesDestination, false);

    SDL_EndGPUCopyPass(copyPass);
    SDL_SubmitGPUCommandBuffer(uploadCmdBuf);

    SDL_ReleaseGPUTransferBuffer(gpu, vertexTransferBuffer);
    SDL_ReleaseGPUTransferBuffer(gpu, indicesTransferBuffer);
}

void SceneData::Clear()
{
    if(!gpu)
        return;

    // Previously submitted frames may still reference these buffers/textures on the GPU
    SDL_WaitForGPUIdle(gpu);

    for(SDL_GPUTexture *tex : textures)
    {
        if(tex != nullptr)
            SDL_ReleaseGPUTexture(gpu, tex);
    }
    textures.clear();

    if(fallBackTexture)
    {
        SDL_ReleaseGPUTexture(gpu, fallBackTexture);
        fallBackTexture = nullptr;
    }

    if(rtTextureArray)
    {
        SDL_ReleaseGPUTexture(gpu, rtTextureArray);
        rtTextureArray = nullptr;
    }

    if(vertexBuffer)
    {
        SDL_ReleaseGPUBuffer(gpu, vertexBuffer);
        vertexBuffer = nullptr;
    }
    
    if(indexBuffer)
    {
        SDL_ReleaseGPUBuffer(gpu, indexBuffer);
        indexBuffer = nullptr;
    }

    subMeshes.clear();
    rtTriangles.clear();
    rtMaterials.clear();
    this->gpu = nullptr;
}

SceneData::~SceneData()
{
    Clear();
}

SDL_GPUBuffer *SceneData::GetVertexBuffer() const
{
    return vertexBuffer;
}

SDL_GPUBuffer *SceneData::GetIndexBuffer() const
{
    return indexBuffer;
}

const std::vector<app::SubMesh> &SceneData::GetSubMeshes() const
{
    return subMeshes;
}

SDL_GPUTexture *SceneData::GetTexture(int materialId) const
{
    if (materialId >= 0 && static_cast<size_t>(materialId) < textures.size() && textures[materialId] != nullptr)
        return textures[materialId];
    
    // Untextured submeshes bind a 1x1 white fallback so shader texture multiply acts as 1.0
    return fallBackTexture;
}

SDL_GPUTexture *SceneData::GetFallBackTexture() const
{
    return fallBackTexture;
}

SDL_GPUTexture *SceneData::GetRTTextureArray() const
{
    return rtTextureArray ? rtTextureArray : fallBackTexture;
}

const std::vector<app::RTTriangle>& SceneData::GetTriangles() const
{
    return rtTriangles;
}

const std::vector<app::RTMaterial>& SceneData::GetMaterials() const
{
    return rtMaterials;
}

std::vector<app::RTMaterial>& SceneData::GetMaterialsMutable()
{
    return rtMaterials;
}