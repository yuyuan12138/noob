#define STB_IMAGE_IMPLEMENTATION
#include <SDL2/SDL.h>
#include <stdbool.h>
#include <stdio.h>

#include "stb_image.h"
#include "utils.h"



SDL_Texture* load_texture(SDL_Renderer* renderer, const char* path, int* out_w, int* out_h) {
    int w, h, channels;

    // stb_image loads with origin at TOP-LEFT by default.
    // SDL textures expect the same orientation, so no flip needed.
    // Force 4 channels (RGBA) so the pixel format is predictable.
    stbi_set_flip_vertically_on_load(0);
    unsigned char* pixels = stbi_load(path, &w, &h, &channels, 4);
    if (!pixels) {
        fprintf(stderr, "stbi_load('%s') failed: %s\n", path, stbi_failure_reason());
        return NULL;
    }

    SDL_Texture* tex = SDL_CreateTexture(
        renderer,
        SDL_PIXELFORMAT_RGBA32,     // matches the 4-channel (RGBA) load
        SDL_TEXTUREACCESS_STATIC,
        w, h
    );
    if (!tex) {
        fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
        stbi_image_free(pixels);
        return NULL;
    }

    // Pitch = bytes per row = w * 4 (because we forced 4 channels)
    if (SDL_UpdateTexture(tex, NULL, pixels, w * 4) != 0) {
        fprintf(stderr, "SDL_UpdateTexture failed: %s\n", SDL_GetError());
        SDL_DestroyTexture(tex);
        stbi_image_free(pixels);
        return NULL;
    }

    stbi_image_free(pixels);   // SDL copied the data into GPU/backing store
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return tex;
}

int main(void) {
    int windows_height = 600, windows_width = 800;
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        SDL_get_error();
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "SDL2 in C",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        windows_width, windows_height,
        SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        SDL_get_error();
        return 1;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    bool running = true;
    SDL_Event event;
    const uint64_t freq = SDL_GetPerformanceFrequency();
    uint64_t last_time = SDL_GetPerformanceCounter();
    uint32_t frames = 0;


    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            }
        }
        frames++;
        uint64_t now = SDL_GetPerformanceCounter();
        double elapsed = (double)(now - last_time) / (double)freq;

        if (elapsed >= 0.01) {
            double fps = (double)frames / elapsed;
            char title[64];
            snprintf(title, sizeof(title), "SDL2 C - FPS: %.1f", fps);
            SDL_SetWindowTitle(window, title);

            frames = 0;
            last_time = now;
        }

        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
#if 0
        SDL_SetRenderDrawColor(renderer, 25, 40, 65, 255);
        SDL_RenderFillRect(renderer, &rect);
        SDL_RenderPresent(renderer);
#endif
        int imgx, imgy;
        SDL_Texture *tex = load_texture(renderer, "/Users/yuyuan/noob/time_shower/imgs/cat.png", &imgx, &imgy);
        if (!tex) {
            SDL_get_error();
            return 1;
        }
        SDL_GetWindowSize(window, &windows_width, &windows_height);
        SDL_Rect dst = { .x = windows_width / 2 - imgx / 2, .y = windows_height / 2 - imgy / 2, .w = imgx, .h = imgy };
        SDL_RenderCopy(renderer, tex, NULL, &dst);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
