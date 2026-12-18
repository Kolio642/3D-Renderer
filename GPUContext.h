#pragma once

#include <SDL3/SDL.h>

class GPUContext
{
public:
    bool Initialize(const char* title, int w, int h);
    ~GPUContext();

    SDL_Window* GetWindow() const;
    SDL_GPUDevice* GetDevice() const;

private:
    void Cleanup();
    SDL_Window* window = nullptr;
    SDL_GPUDevice* gpu = nullptr;
    bool windowClaimed = false;
    bool sdlInitialized = false;
};