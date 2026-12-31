#pragma once

#include "Camera.h"
#include "GPUContext.h"
#include "MeshLoader.h"
#include "SceneData.h"
#include "ShaderManager.h"
#include "BVH.h"
#include "Types.h"

#include <SDL3/SDL.h>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/mat4x4.hpp>

#include <vector>
#include <string>
#include <atomic>
#include <thread>

class RenderApp
{
public:
    RenderApp() = default;
    ~RenderApp();

    bool Initialize();
    void Run();

private:
    // Camera
    Camera camera {glm::vec3(0.0f, app::CAMERA_HEIGHT, app::CAMERA_DISTANCE)};
    bool mouseCaptured = false;
    Uint64 lastFrameTime = 0;

    // Lifecycle phases
    void DiscoverScenes();
    bool LoadScene(int index);
    void SeedLightFromScene();
    bool CreatePipeline();
    bool InitImGui();
    void RenderFrame();
    void HandleEvents(bool &running);
    void Cleanup();

    // ImGui drawing (called inside RenderFrame)
    void DrawImGui(SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTexture* swapchainTexture);

    // Helpers
    void UpdateDepthTexture(Uint32 width, Uint32 height);
    void StartBVHBuild();
    void StopBVHBuild();
    void UploadRTResources();
    void ReleaseRTResources();
    void RenderRasterFrame(SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTexture* swapchainTexture, Uint32 width, Uint32 height);
    void RenderRayTraceFrame(SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTexture* swapchainTexture, Uint32 width, Uint32 height);
    SDL_GPUBuffer* CreateStorageBuffer(const void* data, size_t sizeBytes, const char* debugName = nullptr);
    bool CreateRayTracePipeline();
    void UpdateRTTextures(Uint32 width, Uint32 height);
    void ResetRTAccumulation();
    void UpdateRTLightBuffer();
    void UpdateRTMaterialBuffer();
    void UpdateRTEmissiveBuffer();
    void UploadRTTriangleBuffer();

    // Global light
    app::FragmentUniforms mainLight{};

    // Core SDL State
    GPUContext ctx;

    // Graphics State
    SDL_GPUShader *vertexShader = nullptr;
    SDL_GPUShader *fragmentShader = nullptr;
    SDL_GPUGraphicsPipeline *pipeline = nullptr;

    SceneData scene;
    std::vector<app::SceneEntry> availableScenes;
    int currentSceneIndex = -1;
    int pendingSceneIndex = -1;
    std::vector<app::PointLight> pointLights;

    SDL_GPUSampler* sampler = nullptr;               // Tells the GPU how to read the pixels   

    // Depth Texture State
    SDL_GPUTexture *depthTexture = nullptr;
    Uint32 currentDepthWidth = 0;
    Uint32 currentDepthHeight = 0;

    // Mode & background BVH state
    BVH bvh;
    app::RenderMode currentMode = app::RASTERIZATION;
    bool wantsRayTracing = false;

    std::thread bvhBuildThread;
    std::atomic<bool> bvhBuilding{false};
    std::atomic<bool>    bvhReady{false};
    std::atomic<bool>   bvhCancel{false};
    std::atomic<float> bvhProgress{0.0f};
    bool rtBuffersUploaded = false;

    // Ray tracing GPU buffers
    SDL_GPUBuffer* rtTriangleBuffer   = nullptr;
    SDL_GPUBuffer* rtTriAttribsBuffer = nullptr;
    SDL_GPUBuffer* rtMaterialBuffer   = nullptr;
    SDL_GPUBuffer* rtLightBuffer      = nullptr;
    SDL_GPUBuffer* rtBVHBuffer        = nullptr;
    SDL_GPUBuffer* rtEmissiveBuffer   = nullptr;
    uint32_t rtLightCount = 0;
    uint32_t rtEmissiveCount = 0;
    std::vector<uint8_t> rtMaterialNonOpaque;


      // Ray tracing pipeline, blit, and output texture (under private:)
    SDL_GPUComputePipeline*  rtComputePipeline = nullptr;
    SDL_GPUShader*           blitVertexShader = nullptr;
    SDL_GPUShader*           blitFragmentShader = nullptr;
    SDL_GPUGraphicsPipeline* rtBlitPipeline = nullptr;
    SDL_GPUSampler*          rtSampler = nullptr;
    SDL_GPUSampler*          rtTexSampler = nullptr;

    SDL_GPUTexture* rtOutputTexture = nullptr;
    SDL_GPUTexture* rtAccumTextures[2] {nullptr, nullptr};
    int             rtAccumReadIndex = 0;
    Uint32          currentRTWidth = 0;
    Uint32          currentRTHeight = 0;

    int rtDebugMode = 0; // 0 = Final, 1 = Albedo, 2 = Normals, 3 = Depth, 4 = BVH Heatmap
    float rtAmbientStrength = 0.05f;
    float rtShadowBias = 0.001f;
    bool rtLightsDirty = false;
    bool rtMaterialsDirty = false;
    bool rtShowBVHBounds = false;
    int rtBVHDebugDepth = 2;
    bool rtDiffuseGI = true;
    bool rtUseAreaLights = true;
    bool rtNormalMapsEnabled = true;
    bool rtSkyEnabled = true;
    float rtSkyIntensity = 0.7f;
    bool rtSunEnabled = true;
    glm::vec3 rtSunDir{0.55f, 0.75f, 0.45f};
    glm::vec3 rtSunColor{1.0f, 0.96f, 0.90f};
    float rtSunIntensity = 2.5f;
    bool rtHeadlampEnabled = false;
    float rtHeadlampIntensity = 1.2f;

    uint32_t rtSampleCount = 0;
    int rtMaxSamples = 1024;
    bool rtJitterEnabled = true;
    int rtMaxBounces = 8;

    glm::vec3 lastRTCamPos{0.0f};
    glm::vec3 lastRTCamFront{0.0f};
    float     lastRTFov = 0.0f;
    bool      rtCameraSnapShotValid = false;

    // ImGui state
    bool imguiInitialized = false;

    // FPS tracking
    float fps = 0.0f;
    float fpsUpdateTimer = 0.0f;
    int   frameCount = 0;
};
