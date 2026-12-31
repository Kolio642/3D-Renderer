#include "GPUContext.h"

#include <iostream>
#include <string>

namespace
{
void ReportStartupError(SDL_Window *window, const std::string &message)
{
    std::cerr << message << '\n';
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "3DRenderer Startup Error", message.c_str(), window);
}
} // namespace

SDL_Window* GPUContext::GetWindow() const{
    return window;
}

SDL_GPUDevice* GPUContext::GetDevice() const {
    return gpu;
}

bool GPUContext::Initialize(const char* title, int w, int h) {

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        ReportStartupError(nullptr, std::string("SDL_Init failed: ") + SDL_GetError());
        return false;
    }
    sdlInitialized = true;

    window = SDL_CreateWindow(title ? title : "3D Renderer", w, h, SDL_WINDOW_RESIZABLE);
    if (!window)
    {
        ReportStartupError(nullptr, std::string("SDL_CreateWindow failed: ") + SDL_GetError());
        return false;
    }

#ifdef NDEBUG
    constexpr bool debugMode = false;
#else
    constexpr bool debugMode = true;
#endif

    // Advertise Metal (macOS) and SPIR-V (Vulkan on Linux/Windows) while keeping optional Vulkan
    // extensions disabled so integrated GPUs / older drivers don't reject device creation.
    auto createDevice = [&](bool enableDebug) -> SDL_GPUDevice *
    {
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, enableDebug);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN, false);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, false);
        SDL_GPUDevice *dev = SDL_CreateGPUDeviceWithProperties(props);
        SDL_DestroyProperties(props);
        return dev;
    };

    gpu = createDevice(debugMode);
    if (!gpu && debugMode)
    {
        // Retry without debug validation layers in case Vulkan validation layers aren't installed or fail
        gpu = createDevice(false);
    }
    if (!gpu)
    {
        ReportStartupError(
            window,
            std::string("Failed to initialize SDL_GPU device (requires Metal on macOS or a Vulkan driver on Windows/Linux).\nSDL Error: ") +
                SDL_GetError());
        return false;
    }

    if (!SDL_ClaimWindowForGPUDevice(gpu, window))
    {
        ReportStartupError(window, std::string("SDL_ClaimWindowForGPUDevice failed: ") + SDL_GetError());
        return false;
    }
    windowClaimed = true;

    std::cout << "GPU Device initialized successfully using: " << SDL_GetGPUDeviceDriver(gpu) << '\n';
    
    return true;
} 

void GPUContext::Cleanup() {
    if (gpu && window && windowClaimed) {
        SDL_ReleaseWindowFromGPUDevice(gpu, window);
        windowClaimed = false;
    }
    if (window) {
        SDL_DestroyWindow(window);
        window = nullptr;
    }
    if (gpu) {
        SDL_DestroyGPUDevice(gpu);
        gpu = nullptr;
    }
}

GPUContext::~GPUContext() {
    Cleanup();

    if (sdlInitialized) {
        SDL_Quit();
        sdlInitialized = false;
    }
}