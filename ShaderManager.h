#pragma once

#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
#include <vector>

class ShaderManager
{
public:
    // Loads and compiles a logical shader (e.g. "triangle", "blit") using the active backend format (MSL or SPIR-V)
    static SDL_GPUShader* LoadShader(SDL_GPUDevice* gpu,
                                     const std::string& shaderName,
                                     const char* entryPoint,
                                     SDL_GPUShaderStage stage,
                                     Uint32 numUniformBuffers,
                                     Uint32 numSamplers = 0,
                                     Uint32 numStorageBuffers = 0,
                                     Uint32 numStorageTextures = 0);

    static SDL_GPUComputePipeline* LoadComputePipeline(
        SDL_GPUDevice* gpu,
        const std::string& shaderName,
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
    static std::vector<uint8_t> ReadFile(const std::string& path, bool nullTerminate);
};