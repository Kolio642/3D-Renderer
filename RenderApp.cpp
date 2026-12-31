#include "RenderApp.h"

#include <filesystem>
#include <algorithm>
#include <iostream>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <cmath>
#include <limits>

#include <glm/glm.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>

namespace
{
// Locate the folder holding both resources/ and shaders/ so double-clicking build/Release/3DRenderer.exe works
void EnsureAssetWorkingDirectory()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::exists("resources", ec) && fs::exists("shaders", ec))
        return;

    const char *basePath = SDL_GetBasePath();
    if (!basePath)
        return;

    fs::path dir = fs::path(basePath).lexically_normal();
    if (dir.filename().empty())
        dir = dir.parent_path();

    for (int depth = 0; depth < 4 && !dir.empty(); depth++)
    {
        if (fs::exists(dir / "resources", ec) && fs::exists(dir / "shaders", ec))
        {
            fs::current_path(dir, ec);
            if (!ec)
                return;
        }
        dir = dir.parent_path();
    }
}

bool FailInit(SDL_Window *window, const std::string &msg)
{
    std::cerr << msg << '\n';
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "3DRenderer Initialization Error", msg.c_str(), window);
    return false;
}
} // namespace

RenderApp::~RenderApp()
{
    Cleanup();
}

void RenderApp::StopBVHBuild()
{
    bvhCancel = true;
    if (bvhBuildThread.joinable())
        bvhBuildThread.join();

    bvh.Clear();

    bvhBuilding = false;
    bvhReady = false;
    bvhCancel = false;
    bvhProgress = 0.0f;
}

void RenderApp::StartBVHBuild()
{
    StopBVHBuild();
    rtBuffersUploaded = false;
    bvhBuilding = true;

    bvhBuildThread = std::thread([this]()
                                 {
        // Thread safety: background thread only touches CPU triangles read-only (never SDL_GPU);
        // StopBVHBuild() joins it before SceneData::Clear() can mutate rtTriangles.
        const auto &tris = scene.GetTriangles();

        bvh.Build(tris, bvhCancel, bvhProgress);
            
        if(!bvhCancel)
        {
            bvhProgress = 1.0f;
            bvhReady = true;
        }

        bvhBuilding = false; });
}

void RenderApp::UpdateRTLightBuffer()
{
    SDL_GPUDevice *gpu = ctx.GetDevice();
    if (!gpu)
        return;

    if (rtLightBuffer)
    {
        SDL_ReleaseGPUBuffer(gpu, rtLightBuffer);
        rtLightBuffer = nullptr;
    }

    rtLightCount = static_cast<uint32_t>(pointLights.size());
    std::vector<app::GPUPointLight> gpuLights;
    gpuLights.reserve(std::max<size_t>(pointLights.size(), 1));
    for (const auto &light : pointLights)
    {
        app::GPUPointLight gl{};
        gl.position = glm::vec4(light.position, 0.0f);
        gl.colorIntensity = glm::vec4(light.color, light.intensity);
        gpuLights.push_back(gl);
    }
    if (gpuLights.empty())
        gpuLights.push_back(app::GPUPointLight{});

    rtLightBuffer = CreateStorageBuffer(
        gpuLights.data(), gpuLights.size() * sizeof(app::GPUPointLight), "RT Lights");
    rtLightsDirty = false;
    ResetRTAccumulation();
}

void RenderApp::UpdateRTMaterialBuffer()
{
    SDL_GPUDevice *gpu = ctx.GetDevice();
    if(!gpu)
        return;

    if(rtMaterialBuffer)
    {
        SDL_ReleaseGPUBuffer(gpu, rtMaterialBuffer);
        rtMaterialBuffer = nullptr;
    }

    const auto &cpuMats = scene.GetMaterials();
    std::vector<app::GPUMaterial> gpuMats;
    gpuMats.reserve(std::max<size_t>(cpuMats.size(), 1));
    for(const auto &mat : cpuMats)
    {
        app::GPUMaterial gm{};
        gm.albedo = glm::vec4(mat.albedo, mat.roughness);
        gm.specular = glm::vec4(mat.specular, mat.transmission);
        gm.emission = glm::vec4(mat.emission, mat.ior);
        gm.transmittance = glm::vec4(mat.transmittance, mat.normalStrength);
        gm.texInfo = glm::ivec4(mat.textureLayer, mat.alphaCutout ? 1 : 0, mat.normalLayer, 0);
        gpuMats.push_back(gm);
    }
    
    if(gpuMats.empty())
    {
        app::GPUMaterial fallback{};
        fallback.albedo = glm::vec4(0.8f, 0.8f, 0.8f, 1.0f);
        fallback.specular = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);
        fallback.emission = glm::vec4(0.0f, 0.0f, 0.0f, 1.5f);
        fallback.transmittance = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
        fallback.texInfo = glm::ivec4(-1, 0, -1, 0);
        gpuMats.push_back(fallback);
    }

    rtMaterialBuffer = CreateStorageBuffer(gpuMats.data(), gpuMats.size() * sizeof(app::GPUMaterial), "RT Material");
    rtMaterialsDirty = false;
    if (rtBuffersUploaded)
    {
        UpdateRTEmissiveBuffer();
        bool nonOpaqueChanged = (rtMaterialNonOpaque.size() != cpuMats.size());
        if (!nonOpaqueChanged)
        {
            for (size_t i = 0; i < cpuMats.size(); i++)
            {
                const uint8_t nonOpaque =
                    ((cpuMats[i].alphaCutout && cpuMats[i].textureLayer >= 0) || cpuMats[i].transmission > 1e-4f) ? 1 : 0;
                if (nonOpaque != rtMaterialNonOpaque[i])
                {
                    nonOpaqueChanged = true;
                    break;
                }
            }
        }
        if (nonOpaqueChanged)
            UploadRTTriangleBuffer();
    }
    ResetRTAccumulation();
}

void RenderApp::UploadRTTriangleBuffer()
{
    SDL_GPUDevice *gpu = ctx.GetDevice();
    if (!gpu)
        return;

    if (rtTriangleBuffer)
    {
        SDL_ReleaseGPUBuffer(gpu, rtTriangleBuffer);
        rtTriangleBuffer = nullptr;
    }

    const auto &cpuTris = scene.GetTriangles();
    const auto &cpuMats = scene.GetMaterials();
    const auto &sortedIndices = bvh.GetSortedIndices();

    rtMaterialNonOpaque.resize(cpuMats.size());
    for (size_t i = 0; i < cpuMats.size(); i++)
    {
        rtMaterialNonOpaque[i] =
            ((cpuMats[i].alphaCutout && cpuMats[i].textureLayer >= 0) || cpuMats[i].transmission > 1e-4f) ? 1 : 0;
    }

    const int maxMatIndex = std::max(0, static_cast<int>(cpuMats.size()) - 1);
    std::vector<app::GPURTTriangle> gpuTris;
    gpuTris.reserve(std::max<size_t>(sortedIndices.size(), 1));
    for (uint32_t triIdx : sortedIndices)
    {
        const auto &tri = cpuTris[triIdx];
        const int matIdx = (tri.materialIndex >= 0 && tri.materialIndex <= maxMatIndex) ? tri.materialIndex : 0;
        const bool nonOpaque = (matIdx < static_cast<int>(rtMaterialNonOpaque.size())) && (rtMaterialNonOpaque[matIdx] != 0);

        app::GPURTTriangle gt{};
        // Pack non-opaque flag in v0.w so ShadowVisibility's anyHit traversal can early-exit on opaque hits
        gt.v0 = glm::vec4(tri.v0, nonOpaque ? 1.0f : 0.0f);
        gt.e1 = glm::vec4(tri.v1 - tri.v0, 0.0f);
        gt.e2 = glm::vec4(tri.v2 - tri.v0, 0.0f);
        gpuTris.push_back(gt);
    }

    if (gpuTris.empty())
        gpuTris.push_back(app::GPURTTriangle{});

    rtTriangleBuffer = CreateStorageBuffer(gpuTris.data(), gpuTris.size() * sizeof(app::GPURTTriangle), "RT Triangles");
}

void RenderApp::UpdateRTEmissiveBuffer()
{
    SDL_GPUDevice* gpu = ctx.GetDevice();
    if(!gpu)
        return;
    
    if(rtEmissiveBuffer)
    {
        SDL_ReleaseGPUBuffer(gpu, rtEmissiveBuffer);
        rtEmissiveBuffer = nullptr;
    }

    const auto &cpuTris = scene.GetTriangles();
    const auto &cpuMats = scene.GetMaterials();
    const auto &sortedIndices = bvh.GetSortedIndices();

    std::vector<uint32_t> rtEmissiveIndices;
    for(uint32_t gpuTriIdx = 0; gpuTriIdx < static_cast<uint32_t>(sortedIndices.size()); gpuTriIdx++)
    {
        int matId = cpuTris[sortedIndices[gpuTriIdx]].materialIndex;
        if (matId >= 0 && matId < static_cast<int>(cpuMats.size()))
        {
            const auto &ke = cpuMats[matId].emission;
            if (std::max({ke.r, ke.g, ke.b}) > 0.0f)
                rtEmissiveIndices.push_back(gpuTriIdx);
        }
    }

    rtEmissiveCount = static_cast<uint32_t>(rtEmissiveIndices.size());
    if(rtEmissiveIndices.empty())
        rtEmissiveIndices.push_back(0u);

    rtEmissiveBuffer = CreateStorageBuffer(rtEmissiveIndices.data(), rtEmissiveIndices.size() * sizeof(uint32_t), "RT Emissive");
}

void RenderApp::UploadRTResources()
{
    ReleaseRTResources();

    const auto &cpuTris = scene.GetTriangles();
    const auto &cpuMats = scene.GetMaterials();

    // Split hot intersection pre-edges (48 B) from cold shading attributes (80 B) in BVH order
    std::vector<app::GPURTTriangleAttribs> gpuAttribs;
    const auto &sortedIndices = bvh.GetSortedIndices();
    const auto &bvhNodes = bvh.GetNodes();

    gpuAttribs.reserve(std::max<size_t>(sortedIndices.size(), 1));
    const int maxMatIndex = std::max(0, static_cast<int>(cpuMats.size()) - 1);
    for (uint32_t triIdx : sortedIndices)
    {
        const auto &tri = cpuTris[triIdx];
        app::GPURTTriangleAttribs ga{};
        ga.n0 = glm::vec4(tri.n0, 0.0f);
        ga.n1 = glm::vec4(tri.n1, 0.0f);
        ga.n2 = glm::vec4(tri.n2, 0.0f);
        ga.uv01 = glm::vec4(tri.uv0, tri.uv1);
        ga.uv2 = tri.uv2;
        ga.materialIndex = (tri.materialIndex >= 0 && tri.materialIndex <= maxMatIndex)
                               ? tri.materialIndex
                               : 0;
        gpuAttribs.push_back(ga);
    }

    if (gpuAttribs.empty())
        gpuAttribs.push_back(app::GPURTTriangleAttribs{});

    std::vector<app::GPUBVHNode> uploadNodes = bvhNodes;
    if (uploadNodes.empty())
        uploadNodes.push_back(app::GPUBVHNode{});

    // Upload all storage buffers
    UploadRTTriangleBuffer();
    rtTriAttribsBuffer = CreateStorageBuffer(gpuAttribs.data(), gpuAttribs.size() * sizeof(app::GPURTTriangleAttribs), "RT TriAttribs");
    UpdateRTMaterialBuffer();
    UpdateRTLightBuffer();
    UpdateRTEmissiveBuffer();
    rtBVHBuffer = CreateStorageBuffer(uploadNodes.data(), uploadNodes.size() * sizeof(app::GPUBVHNode), "RT BVH");

    if (!rtTriangleBuffer || !rtTriAttribsBuffer || !rtMaterialBuffer || !rtLightBuffer || !rtBVHBuffer || !rtEmissiveBuffer)
    {
        ReleaseRTResources();
        return;
    }

    rtBuffersUploaded = true;

    const size_t triCountGpu = std::max<size_t>(sortedIndices.size(), 1);
    std::cout << "[RT Upload] Tris: " << cpuTris.size()
              << " (" << (triCountGpu * sizeof(app::GPURTTriangle)) << " B + "
              << (gpuAttribs.size() * sizeof(app::GPURTTriangleAttribs)) << " B attribs)"
              << " | Mats: " << cpuMats.size()
              << " (" << (std::max<size_t>(cpuMats.size(), 1) * sizeof(app::GPUMaterial)) << " B)"
              << " | Lights: " << rtLightCount
              << " | Emissive Tris: " << rtEmissiveCount
              << " | BVH: " << bvhNodes.size()
              << " nodes (" << (uploadNodes.size() * sizeof(app::GPUBVHNode)) << " B)\n";
}

void RenderApp::ReleaseRTResources()
{
    SDL_GPUDevice *gpu = ctx.GetDevice();
    if (gpu)
    {
        if (rtTriangleBuffer)
        {
            SDL_ReleaseGPUBuffer(gpu, rtTriangleBuffer);
            rtTriangleBuffer = nullptr;
        }
        if (rtTriAttribsBuffer)
        {
            SDL_ReleaseGPUBuffer(gpu, rtTriAttribsBuffer);
            rtTriAttribsBuffer = nullptr;
        }
        if (rtMaterialBuffer)
        {
            SDL_ReleaseGPUBuffer(gpu, rtMaterialBuffer);
            rtMaterialBuffer = nullptr;
        }
        if (rtLightBuffer)
        {
            SDL_ReleaseGPUBuffer(gpu, rtLightBuffer);
            rtLightBuffer = nullptr;
        }
        if(rtEmissiveBuffer)
        {
            SDL_ReleaseGPUBuffer(gpu, rtEmissiveBuffer);
            rtEmissiveBuffer = nullptr;
            rtEmissiveCount = 0;
        }
        if (rtBVHBuffer)
        {
            SDL_ReleaseGPUBuffer(gpu, rtBVHBuffer);
            rtBVHBuffer = nullptr;
        }
    }

    rtLightCount = 0;
    rtMaterialNonOpaque.clear();
    rtBuffersUploaded = false;
    rtLightsDirty = false;
    rtMaterialsDirty = false;
    ResetRTAccumulation();
    rtCameraSnapShotValid = false;
}

bool RenderApp::CreateRayTracePipeline()
{
    SDL_GPUDevice *gpu = ctx.GetDevice();

    // Metal compute binding order (must match raytrace_main):
    //   textures: [[texture(0)]] sampled array -> [[texture(1)]] readonly PrevAccum -> [[texture(2..3)]] readwrite outputs
    //   buffers:  [[buffer(0)]] uniform RTUniforms -> [[buffer(1..6)]] readonly storage buffers
    rtComputePipeline = ShaderManager::LoadComputePipeline(
        gpu,
        "raytrace",
        "raytrace_main",
        1,       // uniform buffers: RTUniforms at [[buffer(0)]]
        6,       // readonly storage buffers: tris[1], mats[2], lights[3], bvh[4], triAttribs[5], emissive[6]
        2,       // readwrite storage textures: nextAccum[2], outTexture[3]
        8, 8, 1, // threads
        1,       // samplers: sceneTextures[0] + texSampler[0]
        1,       // readonly storage textures: PrevAccum[1]
        0        // readwrite storage buffers
    );
    if (!rtComputePipeline)
        return false;

    blitVertexShader = ShaderManager::LoadShader(
        gpu,
        "blit",
        "blit_vertex",
        SDL_GPU_SHADERSTAGE_VERTEX,
        0);
    blitFragmentShader = ShaderManager::LoadShader(
        gpu,
        "blit",
        "blit_fragment",
        SDL_GPU_SHADERSTAGE_FRAGMENT,
        1,
        1);
    if (!blitVertexShader || !blitFragmentShader)
        return false;

    SDL_GPUColorTargetDescription colorTargetDesc[1]{};
    colorTargetDesc[0].format = SDL_GetGPUSwapchainTextureFormat(gpu, ctx.GetWindow());
    colorTargetDesc[0].blend_state.color_write_mask = 0xF;

    SDL_GPUGraphicsPipelineCreateInfo blitInfo{};
    blitInfo.vertex_shader = blitVertexShader;
    blitInfo.fragment_shader = blitFragmentShader;
    blitInfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    blitInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    blitInfo.target_info.num_color_targets = 1;
    blitInfo.target_info.color_target_descriptions = colorTargetDesc;
    blitInfo.target_info.has_depth_stencil_target = false;

    rtBlitPipeline = SDL_CreateGPUGraphicsPipeline(gpu, &blitInfo);

    SDL_GPUSamplerCreateInfo samplerInfo{};
    samplerInfo.min_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;

    rtSampler = SDL_CreateGPUSampler(gpu, &samplerInfo);

    SDL_GPUSamplerCreateInfo rtTexSamplerInfo{};
    rtTexSamplerInfo.min_filter = SDL_GPU_FILTER_LINEAR;
    rtTexSamplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    rtTexSamplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    rtTexSamplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    rtTexSamplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    rtTexSamplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;

    rtTexSampler = SDL_CreateGPUSampler(gpu, &rtTexSamplerInfo);

    return rtBlitPipeline != nullptr && rtSampler != nullptr && rtTexSampler != nullptr;
}

void RenderApp::ResetRTAccumulation()
{
    rtSampleCount = 0;
    rtAccumReadIndex = 0;
}

void RenderApp::UpdateRTTextures(Uint32 width, Uint32 height)
{
    if (width == 0 || height == 0)
        return;

    if (rtOutputTexture == nullptr ||
        rtAccumTextures[0] == nullptr ||
        rtAccumTextures[1] == nullptr ||
        currentRTWidth != width ||
        currentRTHeight != height)
    {
        SDL_GPUDevice *gpu = ctx.GetDevice();
        if (rtOutputTexture)
        {
            SDL_ReleaseGPUTexture(gpu, rtOutputTexture);
            rtOutputTexture = nullptr;
        }
        for (int i = 0; i < 2; i++)
        {
            if (rtAccumTextures[i])
            {
                SDL_ReleaseGPUTexture(gpu, rtAccumTextures[i]);
                rtAccumTextures[i] = nullptr;
            }
        }

        SDL_GPUTextureCreateInfo texInfo{};
        texInfo.type = SDL_GPU_TEXTURETYPE_2D;
        texInfo.format = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;
        texInfo.width = width;
        texInfo.height = height;
        texInfo.layer_count_or_depth = 1;
        texInfo.num_levels = 1;
        texInfo.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_SAMPLER;

        rtOutputTexture = SDL_CreateGPUTexture(gpu, &texInfo);

        texInfo.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
        rtAccumTextures[0] = SDL_CreateGPUTexture(gpu, &texInfo);
        rtAccumTextures[1] = SDL_CreateGPUTexture(gpu, &texInfo);

        currentRTWidth = width;
        currentRTHeight = height;
        ResetRTAccumulation();
    }
}

bool RenderApp::Initialize()
{
    if (!ctx.Initialize("3D Renderer", app::WIDTH, app::HEIGHT))
        return false;

    EnsureAssetWorkingDirectory();

    mainLight.lightDirection = glm::vec4(0.3f, -1.0f, -0.5f, 0.0f);
    mainLight.lightParams = glm::vec4(0.20f, 0.0f, 0.0f, 0.0f);

    DiscoverScenes();
    if (availableScenes.empty())
    {
        std::error_code ec;
        std::string cwd = std::filesystem::current_path(ec).string();
        return FailInit(
            ctx.GetWindow(),
            "No .obj scenes found in 'resources/'.\nCurrent working directory: " + cwd +
                "\nRun from the repository root or copy 'resources/' and 'shaders/' next to the executable.");
    }

    int startIndex = 0;
    std::ifstream in("last_scene.txt");
    std::string savedScene;
    if (in && std::getline(in, savedScene))
    {
        for (int i = 0; i < static_cast<int>(availableScenes.size()); i++)
        {
            if (availableScenes[i].displayName == savedScene)
            {
                startIndex = i;
                break;
            }
        }
    }

    if (!LoadScene(startIndex))
        return FailInit(ctx.GetWindow(), "Failed to load startup scene from resources/.");
    if (!CreatePipeline())
        return FailInit(ctx.GetWindow(), "Failed to create rasterization shader/graphics pipeline (check shaders/ and Vulkan driver).");
    if (!CreateRayTracePipeline())
        return FailInit(ctx.GetWindow(), "Failed to create ray tracing shader/compute pipeline (check shaders/ and Vulkan driver).");
    if (!InitImGui())
        return FailInit(ctx.GetWindow(), "Failed to initialize Dear ImGui SDL_GPU backend.");

    return true;
}

bool RenderApp::InitImGui()
{
    // Create ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    // Use the dark theme
    ImGui::StyleColorsDark();

    // Initialize the SDL3 platform backend
    if (!ImGui_ImplSDL3_InitForSDLGPU(ctx.GetWindow()))
    {
        std::cerr << "Failed to initialize ImGui SDL3 backend!\n";
        ImGui::DestroyContext();
        return false;
    }

    // Initialize the SDL GPU renderer backend
    ImGui_ImplSDLGPU3_InitInfo gpuInitInfo{};
    gpuInitInfo.Device = ctx.GetDevice();
    gpuInitInfo.ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(ctx.GetDevice(), ctx.GetWindow());
    gpuInitInfo.MSAASamples = SDL_GPU_SAMPLECOUNT_1;

    if (!ImGui_ImplSDLGPU3_Init(&gpuInitInfo))
    {
        std::cerr << "Failed to initialize ImGui SDL GPU3 backend!\n";
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    imguiInitialized = true;
    std::cout << "Dear ImGui initialized successfully.\n";
    return true;
}

void RenderApp::DiscoverScenes()
{
    namespace fs = std::filesystem;
    availableScenes.clear();

    std::error_code ec;
    if (!fs::exists("resources", ec) || ec)
        return;

    fs::recursive_directory_iterator it("resources", fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec))
    {
        const auto &entry = *it;
        if (!entry.is_regular_file(ec) || entry.path().extension() != ".obj")
            continue;

        app::SceneEntry sceneEntry{};
        sceneEntry.objPath = entry.path().generic_string();
        fs::path parent = entry.path().parent_path();
        sceneEntry.mtlDir = parent.empty() ? "" : (parent.generic_string() + "/");
        sceneEntry.displayName = fs::relative(entry.path(), "resources", ec).generic_string();
        availableScenes.push_back(sceneEntry);
    }

    // Sort Scenes by displayName
    std::sort(availableScenes.begin(), availableScenes.end(),
              [](const app::SceneEntry &a, const app::SceneEntry &b)
              { return a.displayName < b.displayName; });
}

bool RenderApp::LoadScene(int index)
{
    if (index < 0 || index >= static_cast<int>(availableScenes.size()))
        return false;

    const app::SceneEntry &entry = availableScenes[index];
    app::LoadedMesh mesh = MeshLoader::LoadOBJ(ctx.GetDevice(), entry.objPath, entry.mtlDir);

    if (mesh.vertices.empty())
    {
        if (ctx.GetDevice())
        {
            for (SDL_GPUTexture *tex : mesh.textures)
                if (tex)
                    SDL_ReleaseGPUTexture(ctx.GetDevice(), tex);
        }
        std::cerr << "Failed to load mesh or mesh has no vertices: " << entry.objPath << '\n';
        return false;
    }

    StopBVHBuild();
    SDL_WaitForGPUIdle(ctx.GetDevice());
    ReleaseRTResources();
    currentMode = app::RASTERIZATION;

    scene.UploadMesh(ctx.GetDevice(), std::move(mesh));
    currentSceneIndex = index;
    SeedLightFromScene();

    StartBVHBuild();

    std::ofstream out("last_scene.txt");
    if (out)
        out << entry.displayName << '\n';

    return true;
}

void RenderApp::SeedLightFromScene()
{
    pointLights.clear();

    const auto &tris = scene.GetTriangles();
    const auto &mats = scene.GetMaterials();

    glm::vec3 sceneMin(std::numeric_limits<float>::max());
    glm::vec3 sceneMax(std::numeric_limits<float>::lowest());

    glm::vec3 sumPos(0.0f);
    glm::vec3 sumNormal(0.0f);
    glm::vec3 sumEmission(0.0f);
    int emissiveCount = 0;

    // Track 6-axis ray hits from origin to detect enclosed interiors vs open exteriors without hardcoding
    const glm::vec3 axisDirs[6] = {
        { 1.0f,  0.0f,  0.0f}, {-1.0f,  0.0f,  0.0f},
        { 0.0f,  1.0f,  0.0f}, { 0.0f, -1.0f,  0.0f},
        { 0.0f,  0.0f,  1.0f}, { 0.0f,  0.0f, -1.0f}
    };
    float axisBestT[6] = {1e9f, 1e9f, 1e9f, 1e9f, 1e9f, 1e9f};
    bool axisFrontHit[6] = {false, false, false, false, false, false};

    for (const auto &tri : tris)
    {
        sceneMin = glm::min(sceneMin, glm::min(glm::min(tri.v0, tri.v1), tri.v2));
        sceneMax = glm::max(sceneMax, glm::max(glm::max(tri.v0, tri.v1), tri.v2));

        if (tri.materialIndex >= 0 && tri.materialIndex < static_cast<int>(mats.size()))
        {
            const auto &mat = mats[tri.materialIndex];
            float maxEmit = std::max({mat.emission.r, mat.emission.g, mat.emission.b});
            if (maxEmit > 0.0f)
            {
                sumPos += (tri.v0 + tri.v1 + tri.v2) / 3.0f;
                sumNormal += tri.faceNormal;
                sumEmission += mat.emission;
                emissiveCount++;
            }
        }

        // Fast 2D straddle reject before Moller-Trumbore for the 6 axis probes
        const glm::vec3 e1 = tri.v1 - tri.v0;
        const glm::vec3 e2 = tri.v2 - tri.v0;
        for (int r = 0; r < 6; r++)
        {
            int axis = r / 2;
            int uAx = (axis + 1) % 3;
            int vAx = (axis + 2) % 3;
            if (std::max({tri.v0[uAx], tri.v1[uAx], tri.v2[uAx]}) < 0.0f ||
                std::min({tri.v0[uAx], tri.v1[uAx], tri.v2[uAx]}) > 0.0f ||
                std::max({tri.v0[vAx], tri.v1[vAx], tri.v2[vAx]}) < 0.0f ||
                std::min({tri.v0[vAx], tri.v1[vAx], tri.v2[vAx]}) > 0.0f)
                continue;

            const glm::vec3 &dir = axisDirs[r];
            glm::vec3 h = glm::cross(dir, e2);
            float a = glm::dot(e1, h);
            if (std::abs(a) < 1e-8f)
                continue;

            float f = 1.0f / a;
            glm::vec3 s = -tri.v0;
            float u = f * glm::dot(s, h);
            if (u < 0.0f || u > 1.0f)
                continue;

            glm::vec3 q = glm::cross(s, e1);
            float v = f * glm::dot(dir, q);
            if (v < 0.0f || (u + v) > 1.0f)
                continue;

            float t = f * glm::dot(e2, q);
            if (t > 1e-4f && t < axisBestT[r])
            {
                axisBestT[r] = t;
                axisFrontHit[r] = glm::dot(dir, tri.faceNormal) < 0.0f;
            }
        }
    }

    if (tris.empty())
    {
        sceneMin = glm::vec3(-1.0f);
        sceneMax = glm::vec3(1.0f);
    }

    int frontHitsBeyond035 = 0;
    for (int r = 0; r < 6; r++)
    {
        if (axisBestT[r] < 1e8f && axisFrontHit[r] && axisBestT[r] > 0.35f)
            frontHitsBeyond035++;
    }

    const bool isInteriorRoom = (frontHitsBeyond035 >= 2);
    const bool hitUp = (axisBestT[2] < 1e8f);
    const bool openSkyAbove = (!hitUp || !axisFrontHit[2]);
    const bool isInteriorWithEmissives = isInteriorRoom && !openSkyAbove && (emissiveCount > 0);

    if (isInteriorWithEmissives)
    {
        // Enclosed room with its own emissive fixtures (e.g., Cornell Box): keep studio mood
        rtSkyEnabled = false;
        rtSunEnabled = false;

        glm::vec3 avgPos = sumPos / static_cast<float>(emissiveCount);
        glm::vec3 avgNorms = glm::length(sumNormal) > 1e-6f ? glm::normalize(sumNormal) : glm::vec3(0.0f, -1.0f, 0.0f);
        glm::vec3 avgEmit = sumEmission / static_cast<float>(emissiveCount);
        float peak = std::max({avgEmit.r, avgEmit.g, avgEmit.b, 1e-4f});

        // Nudge slightly inside the room along the emissive normal so shadow rays don't start inside ceiling geometry
        pointLights.push_back({avgPos + avgNorms * 0.12f, avgEmit / peak, 2.2f});
    }
    else
    {
        // Daylight sun + sky for open objects, open courtyards, and windowed interiors
        rtSkyEnabled = true;
        rtSkyIntensity = 0.7f;
        rtSunEnabled = true;
        rtSunDir = glm::normalize(glm::vec3(0.55f, 0.75f, 0.45f));
        rtSunColor = glm::vec3(1.0f, 0.96f, 0.90f);
        rtSunIntensity = 2.5f;

        if (isInteriorRoom && !openSkyAbove)
        {
            // Enclosed room with no emitters (e.g., cathedral, conference): place fill light under the ceiling
            float lightY = std::min(axisBestT[2] * 0.7f, sceneMax.y * 0.7f);
            pointLights.push_back({glm::vec3(0.0f, lightY, 0.0f), glm::vec3(1.0f, 0.97f, 0.92f), 1.0f});
        }
        else if (isInteriorRoom)
        {
            // Open-roof courtyard (e.g., Sponza): gentle central fill under open sky
            pointLights.push_back({glm::vec3(0.0f, sceneMax.y * 0.6f, 0.0f), glm::vec3(1.0f, 0.97f, 0.92f), 1.2f});
        }
        else
        {
            // Exterior object (e.g., Dragon, Sports Car): place key light outside above-front-right
            pointLights.push_back({glm::vec3(0.8f, sceneMax.y + 1.0f, 1.4f), glm::vec3(1.0f, 0.98f, 0.95f), 2.0f});
        }
    }

    mainLight.lightDirection = glm::vec4(-glm::normalize(rtSunDir), 0.0f);
    mainLight.lightPosition = glm::vec4(pointLights[0].position, 1.0f);
    mainLight.lightColor = glm::vec4(pointLights[0].color, pointLights[0].intensity);
}

bool RenderApp::CreatePipeline()
{
    vertexShader = ShaderManager::LoadShader(
        ctx.GetDevice(),
        "triangle",
        "vertex_main",
        SDL_GPU_SHADERSTAGE_VERTEX,
        1 // 1 uniform buffer (VertexUniforms)
    );

    fragmentShader = ShaderManager::LoadShader(
        ctx.GetDevice(),
        "triangle",
        "fragment_main",
        SDL_GPU_SHADERSTAGE_FRAGMENT,
        1, // 1 uniform buffer (FragmentUniforms / LightData)
        1  // 1 sampler (Diffuse texture)
    );

    if (!vertexShader || !fragmentShader)
        return false;

    SDL_GPUVertexBufferDescription vertexBufferDesc[1] = {
        {0, sizeof(app::Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}};

    SDL_GPUVertexAttribute vertexAttributes[5] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(app::Vertex, position)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(app::Vertex, normal)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(app::Vertex, color)},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(app::Vertex, emission)},
        {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(app::Vertex, uv)}};

    SDL_GPUColorTargetDescription colorTargetDesc[1]{};
    colorTargetDesc[0].format = SDL_GetGPUSwapchainTextureFormat(ctx.GetDevice(), ctx.GetWindow());
    colorTargetDesc[0].blend_state.color_write_mask = 0xF;

    SDL_GPUGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.vertex_shader = vertexShader;
    pipelineInfo.fragment_shader = fragmentShader;
    pipelineInfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;

    pipelineInfo.vertex_input_state.num_vertex_buffers = 1;
    pipelineInfo.vertex_input_state.vertex_buffer_descriptions = vertexBufferDesc;
    pipelineInfo.vertex_input_state.num_vertex_attributes = 5;
    pipelineInfo.vertex_input_state.vertex_attributes = vertexAttributes;

    pipelineInfo.target_info.num_color_targets = 1;
    pipelineInfo.target_info.color_target_descriptions = colorTargetDesc;

    pipelineInfo.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pipelineInfo.depth_stencil_state.enable_depth_test = true;
    pipelineInfo.depth_stencil_state.enable_depth_write = true;
    pipelineInfo.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;

    pipelineInfo.target_info.has_depth_stencil_target = true;
    pipelineInfo.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;

    pipeline = SDL_CreateGPUGraphicsPipeline(ctx.GetDevice(), &pipelineInfo);

    // Create the Sampler
    SDL_GPUSamplerCreateInfo samplerInfo{};
    samplerInfo.min_filter = SDL_GPU_FILTER_LINEAR;
    samplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;

    sampler = SDL_CreateGPUSampler(ctx.GetDevice(), &samplerInfo);

    return pipeline != nullptr && sampler != nullptr;
}

void RenderApp::Run()
{

    bool running = true;
    lastFrameTime = SDL_GetTicksNS();

    while (running)
    {
        Uint64 currentTime = SDL_GetTicksNS();
        float rawDelta = static_cast<float>(currentTime - lastFrameTime) / 1e9f;
        float deltaTime = std::min(rawDelta, 0.1f);
        lastFrameTime = currentTime;

        // FPS counter
        frameCount++;
        fpsUpdateTimer += rawDelta;
        if (fpsUpdateTimer >= 0.5f)
        {
            fps = frameCount / fpsUpdateTimer;
            frameCount = 0;
            fpsUpdateTimer = 0.0f;
        }

        if (pendingSceneIndex >= 0 && pendingSceneIndex != currentSceneIndex)
        {
            LoadScene(pendingSceneIndex);
            pendingSceneIndex = -1;
            lastFrameTime = SDL_GetTicksNS();
        }

        if (bvhReady && !rtBuffersUploaded)
        {
            // Worker thread never allocates GPU objects; finish joining here before uploading buffers on the main thread
            if (bvhBuildThread.joinable())
                bvhBuildThread.join();

            bvhBuilding = false;
            UploadRTResources();
            bvhReady = false;
        }

        if (wantsRayTracing && rtBuffersUploaded)
            currentMode = app::RAY_TRACING;
        else
            currentMode = app::RASTERIZATION;

        HandleEvents(running);
        if (mouseCaptured || !imguiInitialized || !ImGui::GetIO().WantCaptureKeyboard)
            camera.ProcessKeyboard(SDL_GetKeyboardState(nullptr), deltaTime);

        // Flush dirty GPU uploads cleanly between frames; DrawImGui() runs mid-frame
        // after RenderRayTraceFrame() has already bound these buffers to cmdBuf.
        if (rtBuffersUploaded && rtLightsDirty)
            UpdateRTLightBuffer();
        if (rtBuffersUploaded && rtMaterialsDirty)
            UpdateRTMaterialBuffer();

        RenderFrame();
    }
}

void RenderApp::HandleEvents(bool &running)
{
    auto setMouseCaptured = [this](bool captured)
    {
        mouseCaptured = captured;
        SDL_SetWindowRelativeMouseMode(ctx.GetWindow(), captured);
        if (imguiInitialized)
        {
            ImGuiIO &io = ImGui::GetIO();
            if (captured)
                io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
            else
                io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        }
    };

    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        // Always feed events to ImGui so button release state never gets stuck
        if (imguiInitialized)
            ImGui_ImplSDL3_ProcessEvent(&event);

        if (event.type == SDL_EVENT_QUIT)
        {
            running = false;
        }
        else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
        {
            if (mouseCaptured)
                setMouseCaptured(false);
        }
        else if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE)
        {
            if (mouseCaptured)
                setMouseCaptured(false);
        }
        else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
        {
            // Only capture mouse if ImGui doesn't want it
            bool imguiWantsMouse = imguiInitialized && ImGui::GetIO().WantCaptureMouse;
            if (!mouseCaptured && !imguiWantsMouse)
                setMouseCaptured(true);
        }
        else if (event.type == SDL_EVENT_MOUSE_MOTION && mouseCaptured)
        {
            camera.ProcessMouseMovement(event.motion.xrel, event.motion.yrel);
        }
    }
}

void RenderApp::DrawImGui(SDL_GPUCommandBuffer *cmdBuf, SDL_GPUTexture *swapchainTexture)
{
    // Start the ImGui frame
    ImGui_ImplSDLGPU3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    // ── Renderer Controls Panel ──
    ImGui::Begin("Renderer Controls");

    ImGui::Text("FPS: %.1f", fps);
    if (currentMode == app::RAY_TRACING)
    {
        bool converged = (rtMaxSamples > 0) && (rtSampleCount >= static_cast<uint32_t>(rtMaxSamples));
        ImGui::SameLine();
        if (converged)
        {
            ImGui::Text("| Converged");
        }
        else
        {
            double mrays = (static_cast<double>(currentRTWidth) * currentRTHeight * fps) / 1e6;
            ImGui::Text("| %.2f M rays/s", mrays);
        }
    }

    ImGui::SeparatorText("Scene");
    if (!availableScenes.empty() && currentSceneIndex >= 0)
    {
        const char *preview = availableScenes[currentSceneIndex].displayName.c_str();
        if (ImGui::BeginCombo("Scene", preview))
        {
            for (int i = 0; i < static_cast<int>(availableScenes.size()); i++)
            {
                bool selected = (i == currentSceneIndex);
                if (ImGui::Selectable(availableScenes[i].displayName.c_str(), selected))
                    pendingSceneIndex = i;
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::Text("Tris: %zu | Mats: %zu | BVH Nodes: %zu",
                    scene.GetTriangles().size(), scene.GetMaterials().size(), bvh.GetNodeCount());
    }

    ImGui::SeparatorText("Renderer");
    int modeChoice = wantsRayTracing ? 1 : 0;
    if (ImGui::RadioButton("Rasterization", &modeChoice, 0))
        wantsRayTracing = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Ray Tracing", &modeChoice, 1))
        wantsRayTracing = true;

    if (bvhBuilding)
        ImGui::ProgressBar(bvhProgress.load(), ImVec2(-1.0f, 0.0f), "Building BVH...");
    else if (rtBuffersUploaded)
        ImGui::TextDisabled("BVH: Ready");

    if (currentMode == app::RAY_TRACING)
    {
        ImGui::SeparatorText("Ray Tracing");
        if (ImGui::SliderFloat("Shadow Bias", &rtShadowBias, 0.0f, 0.02f, "%.4f"))
            ResetRTAccumulation();
        if (ImGui::Checkbox("Jitter (AA)", &rtJitterEnabled))
            ResetRTAccumulation();
        if (ImGui::SliderInt("Max Bounces", &rtMaxBounces, 0, 12))
            ResetRTAccumulation();
        if (ImGui::Checkbox("Diffuse GI (Color Bleeding)", &rtDiffuseGI))
            ResetRTAccumulation();
        if (ImGui::Checkbox("Area Lights (Soft Shadows)", &rtUseAreaLights))
            ResetRTAccumulation();
        if (ImGui::Checkbox("Normal Mapping", &rtNormalMapsEnabled))
            ResetRTAccumulation();
        ImGui::SliderInt("Max Samples", &rtMaxSamples, 1, 4096);

        bool converged = (rtMaxSamples > 0) && (rtSampleCount >= static_cast<uint32_t>(rtMaxSamples));
        ImGui::Text("Samples: %u / %d (%s)",
                    rtSampleCount, rtMaxSamples, converged ? "Converged" : "Sampling...");
        if (ImGui::Button("Reset Accumulation"))
            ResetRTAccumulation();

        ImGui::SeparatorText("Debug");
        const char *debugViews[] = {"Lit (Final)", "Albedo (Flat)", "Normals", "Depth", "BVH Heatmap"};
        if (ImGui::Combo("Debug View", &rtDebugMode, debugViews, IM_ARRAYSIZE(debugViews)))
            ResetRTAccumulation();
        if (ImGui::Checkbox("Show BVH Bounds", &rtShowBVHBounds))
            ResetRTAccumulation();
        if (rtShowBVHBounds)
        {
            if (ImGui::SliderInt("BVH Depth", &rtBVHDebugDepth, 0, 12))
                ResetRTAccumulation();
        }
    }

    bool toneMap = mainLight.lightParams.y > 0.5f;
    if (ImGui::Checkbox("Tone Map + Gamma", &toneMap))
    {
        mainLight.lightParams.y = toneMap ? 1.0f : 0.0f;
        if (currentMode == app::RAY_TRACING)
            ResetRTAccumulation();
    }

    ImGui::SeparatorText("Lighting");
    ImGui::PushID("Lighting");
    if (currentMode == app::RASTERIZATION)
    {
        ImGui::SliderFloat("Ambient", &mainLight.lightParams.x, 0.0f, 1.0f);

        bool isPointLight = mainLight.lightPosition.w > 0.5f;
        if (ImGui::Checkbox("Point Light", &isPointLight))
            mainLight.lightPosition.w = isPointLight ? 1.0f : 0.0f;

        if (isPointLight)
            ImGui::SliderFloat3("Position", &mainLight.lightPosition.x, -5.0f, 5.0f);
        else
            ImGui::SliderFloat3("Direction", &mainLight.lightDirection.x, -5.0f, 5.0f);

        ImGui::ColorEdit3("Colour", &mainLight.lightColor.x);
        ImGui::SliderFloat("Intensity", &mainLight.lightColor.w, 0.0f, 10.0f);
    }
    else
    {
        if (ImGui::SliderFloat("Ambient", &rtAmbientStrength, 0.0f, 0.5f))
            ResetRTAccumulation();

        if (ImGui::Checkbox("Sky Dome", &rtSkyEnabled))
            ResetRTAccumulation();
        if (rtSkyEnabled)
        {
            if (ImGui::SliderFloat("Sky Intensity", &rtSkyIntensity, 0.0f, 3.0f))
                ResetRTAccumulation();
        }

        if (ImGui::Checkbox("Sun Light", &rtSunEnabled))
            ResetRTAccumulation();
        if (rtSunEnabled)
        {
            if (ImGui::DragFloat3("Sun Direction", &rtSunDir.x, 0.02f, -1.0f, 1.0f))
                ResetRTAccumulation();
            if (ImGui::ColorEdit3("Sun Colour", &rtSunColor.x))
                ResetRTAccumulation();
            if (ImGui::SliderFloat("Sun Intensity", &rtSunIntensity, 0.0f, 10.0f))
                ResetRTAccumulation();
        }

        if (ImGui::Checkbox("Camera Headlamp", &rtHeadlampEnabled))
            ResetRTAccumulation();
        if (rtHeadlampEnabled)
        {
            if (ImGui::SliderFloat("Headlamp Intensity", &rtHeadlampIntensity, 0.1f, 5.0f))
                ResetRTAccumulation();
        }

        ImGui::Text("Point Lights: %zu", pointLights.size());
        if (ImGui::Button("+ Add Light"))
        {
            pointLights.push_back({glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(1.0f), 1.5f});
            rtLightsDirty = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Light at Camera"))
        {
            pointLights.push_back({camera.position + camera.front * 0.25f, glm::vec3(1.0f), 1.5f});
            rtLightsDirty = true;
        }

        for (size_t i = 0; i < pointLights.size(); i++)
        {
            ImGui::PushID(static_cast<int>(i));
            std::string header = "Light " + std::to_string(i);
            if (ImGui::TreeNodeEx(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
            {
                if (ImGui::DragFloat3("Position", &pointLights[i].position.x, 0.02f, -3.0f, 3.0f))
                    rtLightsDirty = true;
                if (ImGui::ColorEdit3("Colour", &pointLights[i].color.x))
                    rtLightsDirty = true;
                if (ImGui::SliderFloat("Intensity", &pointLights[i].intensity, 0.0f, 20.0f))
                    rtLightsDirty = true;
                if (ImGui::Button("Move Here"))
                {
                    pointLights[i].position = camera.position + camera.front * 0.25f;
                    rtLightsDirty = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("Remove"))
                {
                    pointLights.erase(pointLights.begin() + static_cast<std::ptrdiff_t>(i));
                    rtLightsDirty = true;
                    ImGui::TreePop();
                    ImGui::PopID();
                    break;
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::PopID();

    if (currentMode == app::RAY_TRACING && ImGui::CollapsingHeader("Materials"))
    {
        auto &mats = scene.GetMaterialsMutable();

        for (size_t i = 0; i < mats.size(); i++)
        {
            auto &mat = mats[i];
            ImGui::PushID(static_cast<int>(i));

            // "###Mat<i>" fixes the ImGui ID hash independently of any label text changes
            std::string label = mat.name + "###Mat" + std::to_string(i);
            if (ImGui::TreeNode(label.c_str()))
            {
                if (ImGui::ColorEdit3("Albedo (Kd)", &mat.albedo.x))
                    rtMaterialsDirty = true;
                if (ImGui::ColorEdit3("Specular (Ks)", &mat.specular.x))
                    rtMaterialsDirty = true;
                if (ImGui::SliderFloat("Roughness", &mat.roughness, 0.0f, 1.0f, "%.2f"))
                    rtMaterialsDirty = true;
                if (ImGui::SliderFloat("Transmission", &mat.transmission, 0.0f, 1.0f, "%.2f"))
                    rtMaterialsDirty = true;
                if (ImGui::ColorEdit3("Transmittance (Tf)", &mat.transmittance.x))
                    rtMaterialsDirty = true;
                if (ImGui::SliderFloat("IOR (Ni)", &mat.ior, 1.0f, 2.5f, "%.2f"))
                    rtMaterialsDirty = true;
                if (ImGui::ColorEdit3("Emission (Ke)", &mat.emission.x,
                                      ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float))
                    rtMaterialsDirty = true;
                if (mat.textureLayer >= 0)
                {
                    ImGui::TextDisabled("Texture Layer: %d", mat.textureLayer);
                    if (ImGui::Checkbox("Alpha Cutout", &mat.alphaCutout))
                        rtMaterialsDirty = true;
                }
                if (mat.normalLayer >= 0)
                {
                    ImGui::TextDisabled("Normal Layer: %d", mat.normalLayer);
                    if (ImGui::SliderFloat("Normal Strength", &mat.normalStrength, 0.0f, 2.0f, "%.2f"))
                        rtMaterialsDirty = true;
                }

                ImGui::TreePop();
            }

            ImGui::PopID();
        }
    }

    ImGui::SeparatorText("Camera");
    ImGui::PushID("Camera");
    ImGui::DragFloat3("Position", &camera.position.x, 0.02f, -20.0f, 20.0f, "%.2f");
    ImGui::SliderFloat("FOV", &camera.fov, 20.0f, 110.0f, "%.1f deg");
    ImGui::SliderFloat("Move Speed", &camera.moveSpeed, 0.2f, 10.0f, "%.1f");
    if (ImGui::Button("Reset Camera"))
        camera = Camera(glm::vec3(0.0f, app::CAMERA_HEIGHT, app::CAMERA_DISTANCE));
    ImGui::PopID();

    ImGui::End();

    // Finalise ImGui rendering
    ImGui::Render();
    ImDrawData *drawData = ImGui::GetDrawData();

    // MANDATORY: Prepare draw data before the render pass
    ImGui_ImplSDLGPU3_PrepareDrawData(drawData, cmdBuf);

    // Create a render pass that LOADs (not clears) the existing scene
    SDL_GPUColorTargetInfo imguiColorTarget{};
    imguiColorTarget.texture = swapchainTexture;
    imguiColorTarget.load_op = SDL_GPU_LOADOP_LOAD; // Composite on top of the 3D scene
    imguiColorTarget.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass *imguiPass = SDL_BeginGPURenderPass(cmdBuf, &imguiColorTarget, 1, nullptr);
    ImGui_ImplSDLGPU3_RenderDrawData(drawData, cmdBuf, imguiPass);
    SDL_EndGPURenderPass(imguiPass);
}

void RenderApp::UpdateDepthTexture(Uint32 width, Uint32 height)
{

    if (depthTexture == nullptr || currentDepthWidth != width || currentDepthHeight != height)
    {
        if (depthTexture)
            SDL_ReleaseGPUTexture(ctx.GetDevice(), depthTexture);

        // Create the new Texture based on the newly resized dimensions of the screen
        SDL_GPUTextureCreateInfo depthTextureInfo{};
        depthTextureInfo.type = SDL_GPU_TEXTURETYPE_2D;
        depthTextureInfo.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        depthTextureInfo.width = width;
        depthTextureInfo.height = height;
        depthTextureInfo.layer_count_or_depth = 1;
        depthTextureInfo.num_levels = 1;
        depthTextureInfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;

        depthTexture = SDL_CreateGPUTexture(ctx.GetDevice(), &depthTextureInfo);
        currentDepthWidth = width;
        currentDepthHeight = height;
    }
}

SDL_GPUBuffer *RenderApp::CreateStorageBuffer(const void *data, size_t sizeBytes, const char *debugName)
{
    SDL_GPUDevice *gpu = ctx.GetDevice();
    if (!gpu || !data || sizeBytes == 0 || sizeBytes > UINT32_MAX)
    {
        std::cerr << "CreateStorageBuffer: invalid arguments (size =" << sizeBytes << ")\n";
        return nullptr;
    }

    Uint32 byteSize = static_cast<Uint32>(sizeBytes);

    SDL_PropertiesID props = 0;
    if (debugName != nullptr)
    {
        props = SDL_CreateProperties();
        SDL_SetStringProperty(props, SDL_PROP_GPU_BUFFER_CREATE_NAME_STRING, debugName);
    }

    SDL_GPUBufferCreateInfo bufInfo{};
    bufInfo.usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ;
    bufInfo.size = byteSize;
    bufInfo.props = props;

    SDL_GPUBuffer *gpuBuffer = SDL_CreateGPUBuffer(gpu, &bufInfo);
    if (props)
        SDL_DestroyProperties(props);

    if (!gpuBuffer)
    {
        std::cerr << "SDL_CreateGPUBuffer failed: " << SDL_GetError() << "\n";
        return nullptr;
    }

    SDL_GPUTransferBufferCreateInfo transferInfo{};
    transferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    transferInfo.size = byteSize;

    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(gpu, &transferInfo);
    if (!transfer)
    {
        std::cerr << "SDL_CreateGPUTransferBuffer failed: " << SDL_GetError() << "\n";
        SDL_ReleaseGPUBuffer(gpu, gpuBuffer);
        return nullptr;
    }

    void *mapped = SDL_MapGPUTransferBuffer(gpu, transfer, false);
    if (!mapped)
    {
        std::cerr << "SDL_MapGPUTransferBuffer failed: " << SDL_GetError() << "\n";
        SDL_ReleaseGPUTransferBuffer(gpu, transfer);
        SDL_ReleaseGPUBuffer(gpu, gpuBuffer);
        return nullptr;
    }
    std::memcpy(mapped, data, byteSize);
    SDL_UnmapGPUTransferBuffer(gpu, transfer);

    SDL_GPUCommandBuffer *cmdBuf = SDL_AcquireGPUCommandBuffer(gpu);
    if (!cmdBuf)
    {
        std::cerr << "SDL_AcquireGPUCommandBuffer failed: " << SDL_GetError() << "\n";
        SDL_ReleaseGPUTransferBuffer(gpu, transfer);
        SDL_ReleaseGPUBuffer(gpu, gpuBuffer);
        return nullptr;
    }

    SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(cmdBuf);

    SDL_GPUTransferBufferLocation src{};
    src.transfer_buffer = transfer;
    src.offset = 0;

    SDL_GPUBufferRegion dst{};
    dst.buffer = gpuBuffer;
    dst.offset = 0;
    dst.size = byteSize;

    SDL_UploadToGPUBuffer(copyPass, &src, &dst, false);
    SDL_EndGPUCopyPass(copyPass);
    SDL_SubmitGPUCommandBuffer(cmdBuf);

    SDL_ReleaseGPUTransferBuffer(gpu, transfer);
    return gpuBuffer;
}

void RenderApp::RenderRayTraceFrame(SDL_GPUCommandBuffer *cmdBuf, SDL_GPUTexture *swapchainTexture, Uint32 width, Uint32 height)
{
    if (!rtBuffersUploaded || !rtComputePipeline || !rtBlitPipeline || width == 0 || height == 0)
        return;

    UpdateRTTextures(width, height);
    if (!rtOutputTexture || !rtAccumTextures[0] || !rtAccumTextures[1])
        return;

    if (!rtCameraSnapShotValid ||
        camera.position != lastRTCamPos ||
        camera.front != lastRTCamFront ||
        camera.fov != lastRTFov)
    {
        ResetRTAccumulation();
        lastRTCamPos = camera.position;
        lastRTCamFront = camera.front;
        lastRTFov = camera.fov;
        rtCameraSnapShotValid = true;
    }

    const bool needsSample = (rtMaxSamples <= 0) || (rtSampleCount < static_cast<uint32_t>(rtMaxSamples));
    if (needsSample)
    {
        rtSampleCount++;

        int readIdx = rtAccumReadIndex;
        int writeIdx = 1 - readIdx;

        app::RTUniforms uniforms{};
        uniforms.cameraPos = glm::vec4(camera.position, 0.0f);
        uniforms.cameraForward = glm::vec4(camera.front, 0.0f);
        uniforms.cameraRight = glm::vec4(camera.right, 0.0f);
        uniforms.cameraUp = glm::vec4(camera.up, 0.0f);
        uniforms.width = width;
        uniforms.height = height;
        uniforms.lightCount = rtLightCount;
        uniforms.tanHalfFov = std::tan(glm::radians(camera.fov) * 0.5f);
        uniforms.debugMode = static_cast<uint32_t>(rtDebugMode);
        uniforms.ambientStrength = rtAmbientStrength;
        uniforms.shadowBias = rtShadowBias;
        uniforms.sampleCount = rtSampleCount;
        uniforms.jitterEnabled = rtJitterEnabled ? 1u : 0u;
        uniforms.maxBounces = static_cast<uint32_t>(std::max(rtMaxBounces, 0));
        uniforms.showBVHBounds = rtShowBVHBounds ? 1u : 0u;
        uniforms.bvhDebugDepth = static_cast<uint32_t>(std::max(rtBVHDebugDepth, 0));
        uniforms.emissiveCount = rtEmissiveCount;
        uniforms.diffuseGI = rtDiffuseGI ? 1u : 0u;
        uniforms.useAreaLights = rtUseAreaLights ? 1u : 0u;
        uniforms.headlampIntensity = rtHeadlampEnabled ? rtHeadlampIntensity : 0.0f;

        glm::vec3 sunDirNorm = (glm::length(rtSunDir) > 1e-6f)
                                   ? glm::normalize(rtSunDir)
                                   : glm::vec3(0.0f, 1.0f, 0.0f);
        uniforms.sunDir = glm::vec4(sunDirNorm, rtSunEnabled ? 1.0f : 0.0f);
        uniforms.sunColorIntensity = glm::vec4(rtSunColor, rtSunIntensity);
        uniforms.skyParams = glm::vec4(
            rtSkyEnabled ? 1.0f : 0.0f,
            rtSkyIntensity,
            (mainLight.lightParams.y > 0.5f) ? 1.0f : 0.0f,
            rtNormalMapsEnabled ? 1.0f : 0.0f);

        // Ping-pong accumulation textures: sample/read PrevAccum[readIdx] while writing nextAccum[writeIdx].
        // Keep cycle = false on nextAccum so Metal preserves prior sample sums rather than reallocating garbage.
        SDL_GPUStorageTextureReadWriteBinding rwTexBindings[2]{};
        rwTexBindings[0].texture = rtAccumTextures[writeIdx];
        rwTexBindings[0].mip_level = 0;
        rwTexBindings[0].layer = 0;
        rwTexBindings[0].cycle = false; // Keep ping-pong history deterministic

        rwTexBindings[1].texture = rtOutputTexture;
        rwTexBindings[1].mip_level = 0;
        rwTexBindings[1].layer = 0;
        rwTexBindings[1].cycle = true;

        SDL_GPUComputePass *computePass = SDL_BeginGPUComputePass(cmdBuf, rwTexBindings, 2, nullptr, 0);
        SDL_BindGPUComputePipeline(computePass, rtComputePipeline);
        SDL_PushGPUComputeUniformData(cmdBuf, 0, &uniforms, sizeof(uniforms));

        SDL_BindGPUComputeStorageTextures(computePass, 0, &rtAccumTextures[readIdx], 1);

        SDL_GPUTextureSamplerBinding rtTexBinding{scene.GetRTTextureArray(), rtTexSampler};
        SDL_BindGPUComputeSamplers(computePass, 0, &rtTexBinding, 1);

        SDL_GPUBuffer *storageBuffers[6] = {
            rtTriangleBuffer,
            rtMaterialBuffer,
            rtLightBuffer,
            rtBVHBuffer,
            rtTriAttribsBuffer,
            rtEmissiveBuffer};
        SDL_BindGPUComputeStorageBuffers(computePass, 0, storageBuffers, 6);

        Uint32 groupsX = (width + 7) / 8;
        Uint32 groupsY = (height + 7) / 8;
        SDL_DispatchGPUCompute(computePass, groupsX, groupsY, 1);
        SDL_EndGPUComputePass(computePass);

        rtAccumReadIndex = writeIdx;
    }

    // 2. Blit pass: fullscreen triangle samples rtOutputTexture -> swapchain
    SDL_GPUColorTargetInfo colorTarget{};
    colorTarget.texture = swapchainTexture;
    colorTarget.load_op = SDL_GPU_LOADOP_DONT_CARE;
    colorTarget.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass *blitPass = SDL_BeginGPURenderPass(cmdBuf, &colorTarget, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(blitPass, rtBlitPipeline);

    glm::vec4 blitParams(mainLight.lightParams.y, 0.0f, 0.0f, 0.0f);
    SDL_PushGPUFragmentUniformData(cmdBuf, 0, &blitParams, sizeof(blitParams));

    SDL_GPUTextureSamplerBinding texBinding{rtOutputTexture, rtSampler};
    SDL_BindGPUFragmentSamplers(blitPass, 0, &texBinding, 1);

    SDL_DrawGPUPrimitives(blitPass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(blitPass);
}

void RenderApp::RenderRasterFrame(SDL_GPUCommandBuffer *cmdBuf, SDL_GPUTexture *swapchainTexture, Uint32 width, Uint32 height)
{
    if (width == 0 || height == 0 || !pipeline || !scene.GetVertexBuffer() || !scene.GetIndexBuffer())
        return;

    UpdateDepthTexture(width, height);
    if (!depthTexture)
        return;

    float aspect = height > 0 ? (float)width / (float)height : 1.0f;

    // Math behind MVP Matrix
    glm::mat4 proj = camera.GetProjectionMatrix(aspect);
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 world = glm::mat4(1.0f);
    glm::mat4 mvp = proj * view * world;

    SDL_GPUColorTargetInfo colorTargetInfo{};
    colorTargetInfo.texture = swapchainTexture;
    colorTargetInfo.clear_color = SDL_FColor{0.1f, 0.1f, 0.1f, 1.0f};
    colorTargetInfo.load_op = SDL_GPU_LOADOP_CLEAR;
    colorTargetInfo.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPUDepthStencilTargetInfo depthTargetInfo{};
    depthTargetInfo.texture = depthTexture;
    depthTargetInfo.clear_depth = 1.0f;
    depthTargetInfo.load_op = SDL_GPU_LOADOP_CLEAR;
    depthTargetInfo.store_op = SDL_GPU_STOREOP_DONT_CARE;
    depthTargetInfo.cycle = true;
    depthTargetInfo.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depthTargetInfo.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

    SDL_GPURenderPass *renderPass = SDL_BeginGPURenderPass(cmdBuf, &colorTargetInfo, 1, &depthTargetInfo);
    SDL_BindGPUGraphicsPipeline(renderPass, pipeline);

    // Bind the vertexBuffer
    SDL_GPUBufferBinding vertexBinding{scene.GetVertexBuffer(), 0};
    SDL_BindGPUVertexBuffers(renderPass, 0, &vertexBinding, 1);

    // Bind the indexBuffer
    SDL_GPUBufferBinding indexBinding{scene.GetIndexBuffer(), 0};
    SDL_BindGPUIndexBuffer(renderPass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);

    app::VertexUniforms vertData{};
    vertData.mvp = mvp;
    vertData.model = world;

    SDL_PushGPUVertexUniformData(cmdBuf, 0, &vertData, sizeof(app::VertexUniforms));
    SDL_PushGPUFragmentUniformData(cmdBuf, 0, &mainLight, sizeof(app::FragmentUniforms));

    for (const auto &sub : scene.GetSubMeshes())
    {
        SDL_GPUTexture *texToBind = scene.GetTexture(sub.materialId);

        SDL_GPUTextureSamplerBinding texBinding{};
        texBinding.texture = texToBind;
        texBinding.sampler = sampler;

        SDL_BindGPUFragmentSamplers(renderPass, 0, &texBinding, 1);

        // Draw only the indices belonging to this material
        SDL_DrawGPUIndexedPrimitives(renderPass, sub.indexCount, 1, sub.indexOffset, 0, 0);
    }

    SDL_EndGPURenderPass(renderPass);
}

void RenderApp::RenderFrame()
{
    SDL_GPUCommandBuffer *cmdBuf = SDL_AcquireGPUCommandBuffer(ctx.GetDevice());
    if (!cmdBuf)
        return;

    SDL_GPUTexture *swapchainTexture = nullptr;
    Uint32 swapchainWidth = 0, swapchainHeight = 0;

    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmdBuf, ctx.GetWindow(), &swapchainTexture, &swapchainWidth, &swapchainHeight))
    {
        SDL_SubmitGPUCommandBuffer(cmdBuf);
        return;
    }

    if (swapchainTexture != nullptr)
    {
        if (currentMode == app::RAY_TRACING)
            RenderRayTraceFrame(cmdBuf, swapchainTexture, swapchainWidth, swapchainHeight);
        else
            RenderRasterFrame(cmdBuf, swapchainTexture, swapchainWidth, swapchainHeight);

        // ── ImGui pass (renders on top of 3D scene) ──
        if (imguiInitialized)
            DrawImGui(cmdBuf, swapchainTexture);
    }

    SDL_SubmitGPUCommandBuffer(cmdBuf);
}

void RenderApp::Cleanup()
{
    // Release the BVH thread
    StopBVHBuild();

    SDL_GPUDevice *gpu = ctx.GetDevice();

    // Wait for all GPU work to finish before releasing resources
    if (gpu)
        SDL_WaitForGPUIdle(gpu);

    scene.Clear();

    if (gpu)
    {
        for (int i = 0; i < 2; i++)
        {
            if (rtAccumTextures[i])
            {
                SDL_ReleaseGPUTexture(gpu, rtAccumTextures[i]);
                rtAccumTextures[i] = nullptr;
            }
        }
        if (rtOutputTexture)
        {
            SDL_ReleaseGPUTexture(gpu, rtOutputTexture);
            rtOutputTexture = nullptr;
        }
        if (rtSampler)
        {
            SDL_ReleaseGPUSampler(gpu, rtSampler);
            rtSampler = nullptr;
        }
        if (rtTexSampler)
        {
            SDL_ReleaseGPUSampler(gpu, rtTexSampler);
            rtTexSampler = nullptr;
        }
        if (rtBlitPipeline)
        {
            SDL_ReleaseGPUGraphicsPipeline(gpu, rtBlitPipeline);
            rtBlitPipeline = nullptr;
        }
        if (blitVertexShader)
        {
            SDL_ReleaseGPUShader(gpu, blitVertexShader);
            blitVertexShader = nullptr;
        }
        if (blitFragmentShader)
        {
            SDL_ReleaseGPUShader(gpu, blitFragmentShader);
            blitFragmentShader = nullptr;
        }
        if (rtComputePipeline)
        {
            SDL_ReleaseGPUComputePipeline(gpu, rtComputePipeline);
            rtComputePipeline = nullptr;
        }
    }

    // Shutdown ImGui
    if (imguiInitialized)
    {
        ImGui_ImplSDLGPU3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        imguiInitialized = false;
    }

    ReleaseRTResources();

    if (gpu)
    {
        if (sampler)
        {
            SDL_ReleaseGPUSampler(gpu, sampler);
            sampler = nullptr;
        }
        if (depthTexture)
        {
            SDL_ReleaseGPUTexture(gpu, depthTexture);
            depthTexture = nullptr;
        }
        if (pipeline)
        {
            SDL_ReleaseGPUGraphicsPipeline(gpu, pipeline);
            pipeline = nullptr;
        }
        if (vertexShader)
        {
            SDL_ReleaseGPUShader(gpu, vertexShader);
            vertexShader = nullptr;
        }
        if (fragmentShader)
        {
            SDL_ReleaseGPUShader(gpu, fragmentShader);
            fragmentShader = nullptr;
        }
    }
}
