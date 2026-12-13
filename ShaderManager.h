#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

class ShaderManager
{
public:
    // Loads, configures, and compiles an MSL shader from disk for SDL_GPU
    static SDL_GPUShader* LoadShader(SDL_GPUDevice* gpu,
                                     const std::string& path,
                                     const char* entryPoint,
                                     SDL_GPUShaderStage stage,
                                     Uint32 numUniformBuffers,
                                     Uint32 numSamplers = 0,
                                     Uint32 numStorageBuffers = 0,
                                     Uint32 numStorageTextures = 0);

    static SDL_GPUComputePipeline* LoadComputePipeline(
        SDL_GPUDevice* gpu,
        const std::string &path,
        const char* entryPoint,
        Uint32 numUniformBuffers,
        Uint32 numReadOnlyStorageBuffers,
        Uint32 numReadWriteStorageTextures,
        Uint32 threadCountX,
        Uint32 threadCountY,
        Uint32 threadCountZ = 1,
        Uint32 numSamplers = 0,
        Uint32 numReadOnlyStorageTextures = 0,
        Uint32 numReadWriteStorageBuffers = 0);

private:
    // Helper to read raw bytes from disk
    static std::vector<char> ReadFile(const std::string& path);
};