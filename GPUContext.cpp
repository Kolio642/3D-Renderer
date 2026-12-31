#include "GPUContext.h"

#include <iostream>

SDL_Window* GPUContext::GetWindow() const{
    return window;
}

SDL_GPUDevice* GPUContext::GetDevice() const {
    return gpu;
}

bool GPUContext::Initialize(const char* title, int w, int h) {

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::cerr << "SDL_Init Error: " << SDL_GetError() << '\n';
        return false;
    }
    sdlInitialized = true;

    window = SDL_CreateWindow(title ? title : "3D Renderer", w, h, SDL_WINDOW_RESIZABLE);
    if (!window)
        return false;

#ifdef NDEBUG
    constexpr bool debugMode = false;
#else
    constexpr bool debugMode = true;
#endif
    // Advertise both Metal (macOS) and SPIR-V (Vulkan on Linux/Windows) shader support
    gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV, debugMode, nullptr);
    if (!gpu)
        return false;

    if (!SDL_ClaimWindowForGPUDevice(gpu, window))
        return false;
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