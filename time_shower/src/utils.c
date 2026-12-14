#include "utils.h"

#include <stdlib.h>
#include <SDL2/SDL.h>

void SDL_get_error(void) {
    SDL_Log("SDL_Init failed: %s", SDL_GetError());
    return ;
}

void SDL_free(void *ptr) {
    if (!ptr) return ;
    free(ptr);
    return ;
}
