#include "ShaderManager.h"

#include <iostream>
#include <fstream>

namespace
{
struct ShaderTarget
{
    SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_INVALID;
    std::string path;
    const char *entryPoint = "main";
    bool isTextMSL = false;
};

// Pick the native shader blob matching the GPU backend (Metal -> .msl text, Vulkan -> .spv binary)
bool ResolveShaderTarget(SDL_GPUDevice *gpu,
                         const std::string &shaderName,
                         const char *mslEntryPoint,
                         const char *spirvStageSuffix,
                         ShaderTarget &out)
{
    SDL_GPUShaderFormat supported = gpu ? SDL_GetGPUShaderFormats(gpu) : SDL_GPU_SHADERFORMAT_INVALID;
    if (supported & SDL_GPU_SHADERFORMAT_MSL)
    {
        out.format = SDL_GPU_SHADERFORMAT_MSL;
        out.path = "shaders/" + shaderName + ".msl";
        out.entryPoint = mslEntryPoint;
        out.isTextMSL = true;
        return true;
    }
    if (supported & SDL_GPU_SHADERFORMAT_SPIRV)
    {
        out.format = SDL_GPU_SHADERFORMAT_SPIRV;
        out.path = "shaders/spv/" + shaderName + spirvStageSuffix;
        out.entryPoint = "main";
        out.isTextMSL = false;
        return true;
    }

    std::cerr << "No supported shader format available for shader: " << shaderName << '\n';
    return false;
}
} // namespace

std::vector<uint8_t> ShaderManager::ReadFile(const std::string &path, bool nullTerminate)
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
    std::vector<uint8_t> buffer(fileSize + (nullTerminate ? 1 : 0));
    file.seekg(0);
    if (fileSize > 0 && !file.read(reinterpret_cast<char *>(buffer.data()), static_cast<std::streamsize>(fileSize)))
    {
        std::cerr << "Failed to read shader file: " << path << '\n';
        return {};
    }
    if (nullTerminate)
        buffer[fileSize] = '\0';

    return buffer;
}

SDL_GPUShader *ShaderManager::LoadShader(SDL_GPUDevice *gpu,
                                         const std::string &shaderName,
                                         const char *entryPoint,
                                         SDL_GPUShaderStage stage,
                                         Uint32 numUniformBuffers,
                                         Uint32 numSamplers,
                                         Uint32 numStorageBuffers,
                                         Uint32 numStorageTextures)
{
    const char *suffix = (stage == SDL_GPU_SHADERSTAGE_VERTEX) ? ".vert.spv" : ".frag.spv";
    ShaderTarget target;
    if (!ResolveShaderTarget(gpu, shaderName, entryPoint, suffix, target))
        return nullptr;

    std::vector<uint8_t> shaderCode = ReadFile(target.path, target.isTextMSL);
    if (shaderCode.empty())
        return nullptr;

    // Text MSL passes byte count excluding NUL; binary SPIR-V passes exact file size
    size_t codeSize = target.isTextMSL ? (shaderCode.size() - 1) : shaderCode.size();

    SDL_GPUShaderCreateInfo info{};
    info.code = shaderCode.data();
    info.code_size = codeSize;
    info.entrypoint = target.entryPoint;
    info.format = target.format;
    info.stage = stage;
    info.num_uniform_buffers = numUniformBuffers;
    info.num_samplers = numSamplers;
    info.num_storage_buffers = numStorageBuffers;
    info.num_storage_textures = numStorageTextures;

    SDL_GPUShader *shader = SDL_CreateGPUShader(gpu, &info);
    if (!shader)
    {
        std::cerr << "Failed to create GPU shader [" << target.entryPoint << "] from " << target.path
                  << " Error: " << SDL_GetError() << '\n';
        return nullptr;
    }

    return shader;
}

SDL_GPUComputePipeline *ShaderManager::LoadComputePipeline(
    SDL_GPUDevice *gpu,
    const std::string &shaderName,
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
    ShaderTarget target;
    if (!ResolveShaderTarget(gpu, shaderName, entryPoint, ".comp.spv", target))
        return nullptr;

    std::vector<uint8_t> shaderCode = ReadFile(target.path, target.isTextMSL);
    if (shaderCode.empty())
        return nullptr;

    size_t codeSize = target.isTextMSL ? (shaderCode.size() - 1) : shaderCode.size();

    SDL_GPUComputePipelineCreateInfo info{};
    info.code = shaderCode.data();
    info.code_size = codeSize;
    info.entrypoint = target.entryPoint;
    info.format = target.format;
    info.num_samplers = numSamplers;
    info.num_readonly_storage_textures = numReadOnlyStorageTextures;
    info.num_readonly_storage_buffers = numReadOnlyStorageBuffers;
    info.num_readwrite_storage_textures = numReadWriteStorageTextures;
    info.num_readwrite_storage_buffers = numReadWriteStorageBuffers;
    info.num_uniform_buffers = numUniformBuffers;
    info.threadcount_x = threadCountX;
    info.threadcount_y = threadCountY;
    info.threadcount_z = threadCountZ;

    SDL_GPUComputePipeline *pipeline = SDL_CreateGPUComputePipeline(gpu, &info);
    if (!pipeline)
    {
        std::cerr << "Failed to create compute pipeline [" << target.entryPoint << "] from " << target.path
                  << " Error: " << SDL_GetError() << '\n';
        return nullptr;
    }

    return pipeline;
}