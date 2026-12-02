// Pseudo Scaler 86 - painter for SDL's 2D renderer (see paint.h).
#pragma once
#include <SDL.h>

#include "frontend/paint.h"

namespace vp {

struct SdlPainter {
    SDL_Renderer* r;
    void fill(FRect f, Rgba c) const
    {
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
        SDL_FRect q{f.x, f.y, f.w, f.h};
        SDL_RenderFillRectF(r, &q);
    }
    void outline(FRect f, Rgba c) const
    {
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
        SDL_FRect q{f.x, f.y, f.w, f.h};
        SDL_RenderDrawRectF(r, &q);
    }
};

} // namespace vp
