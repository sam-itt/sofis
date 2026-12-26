#ifndef SDL_EXT_H
#define SDL_EXT_H
#if !USE_SDL_GPU

#include "SDL_surface.h"
#include "SDL_render.h"

int SDLExt_BlitSurfaceEx(SDL_Surface *surface, SDL_Surface *src,
                         const SDL_Rect *srcrect, const SDL_Rect *dstrect,
                         const double angle, const SDL_Point *center,
                         const SDL_RendererFlip flip);

#endif /* !USE_SDL_GPU */
#endif /* SDL_EXT_H */
