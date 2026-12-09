#include <SDL2/SDL.h>
#include <stdbool.h>
#include <stdio.h>

int main(void) {
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        printf("SDL could not initialize! SDL_Error: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "SDL2 in C",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        800, 600,
        SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        printf("Window could not be created! SDL_Error: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC);
    bool running = true;
    SDL_Event event;
    SDL_Rect rect = {
        .x = 400,
        .y = 300,
        .h = 50,
        .w = 50,
    };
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

        SDL_SetRenderDrawColor(renderer, 25, 40, 65, 255);
        SDL_RenderFillRect(renderer, &rect);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
