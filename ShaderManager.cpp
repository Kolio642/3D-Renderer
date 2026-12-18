#include "ShaderManager.h"

#include <iostream>
#include <fstream>

std::vector<char> ShaderManager::ReadFile(const std::string &path)
{
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    if (!file.is_open())
    {
        std::cerr << "Failed to open shader file: " << path << '\n';
        return {};
    }

    std::streampos endPos = file.tellg();
    if (endPos < 0)
    {
        std::cerr << "Failed to determine shader file size: " << path << '\n';
        return {};
    }

    size_t fileSize = static_cast<size_t>(endPos);
    std::vector<char> buffer(fileSize + 1);
    file.seekg(0);
    if (fileSize > 0 && !file.read(buffer.data(), static_cast<std::streamsize>(fileSize)))
    {
        std::cerr << "Failed to read shader file: " << path << '\n';
        return {};
    }
    buffer[fileSize] = '\0';

    return buffer;
}

SDL_GPUShader *ShaderManager::LoadShader(SDL_GPUDevice *gpu,
                                         const std::string &path,
                                         const char *entryPoint,
                                         SDL_GPUShaderStage stage,
                                         Uint32 numUniformBuffers,
                                         Uint32 numSamplers,
                                         Uint32 numStorageBuffers,
                                         Uint32 numStorageTextures)
{
    std::vector<char> shaderCode = ReadFile(path);
    if (shaderCode.empty())
    {
        return nullptr;
    }

    // In MSL, the code size passed to SDL_GPU should exclude the null terminator
    size_t codeSize = shaderCode.size() - 1;

    SDL_GPUShaderCreateInfo info{};
    info.code = reinterpret_cast<const Uint8 *>(shaderCode.data());
    info.code_size = codeSize;
    info.entrypoint = entryPoint;
    info.format = SDL_GPU_SHADERFORMAT_MSL;
    info.stage = stage;
    info.num_uniform_buffers = numUniformBuffers;
    info.num_samplers = numSamplers;
    info.num_storage_buffers = numStorageBuffers;
    info.num_storage_textures = numStorageTextures;

    SDL_GPUShader *shader = SDL_CreateGPUShader(gpu, &info);
    if (!shader)
    {
        std::cerr << "Failed to create GPU shader [" << entryPoint << "] from " << path
                  << " Error: " << SDL_GetError() << '\n';
        return nullptr;
    }

    return shader;
}

SDL_GPUComputePipeline *ShaderManager::LoadComputePipeline(
    SDL_GPUDevice *gpu,
    const std::string &path,
    const char *entryPoint,
    Uint32 numUniformBuffers,
    Uint32 numReadOnlyStorageBuffers,
    Uint32 numReadWriteStorageTextures,
    Uint32 threadCountX,
    Uint32 threadCountY,
    Uint32 threadCountZ,
    Uint32 numSamplers,
    Uint32 numReadOnlyStorageTextures,
    Uint32 numReadWriteStorageBuffers)
{
    std::vector<char> shaderCode = ReadFile(path);
    if(shaderCode.empty())
        return nullptr;

    size_t codeSize = shaderCode.size() - 1;

    SDL_GPUComputePipelineCreateInfo info{};
    info.code = reinterpret_cast<const Uint8*>(shaderCode.data());
    info.code_size = codeSize;
    info.entrypoint = entryPoint;
    info.format = SDL_GPU_SHADERFORMAT_MSL;
    info.num_samplers = numSamplers;
    info.num_readonly_storage_textures = numReadOnlyStorageTextures;
    info.num_readonly_storage_buffers = numReadOnlyStorageBuffers;
    info.num_readwrite_storage_textures = numReadWriteStorageTextures;
    info.num_readwrite_storage_buffers = numReadWriteStorageBuffers;
    info.num_uniform_buffers = numUniformBuffers;
    info.threadcount_x = threadCountX;
    info.threadcount_y = threadCountY;
    info.threadcount_z = threadCountZ;

    SDL_GPUComputePipeline* pipeline = SDL_CreateGPUComputePipeline(gpu, &info);
    if(!pipeline)
    {
        std::cerr << "Failed to create compute pipeline [" << entryPoint << "] from " << path << " Error: " << SDL_GetError() << '\n';
        return nullptr;
    }

    return pipeline;
}