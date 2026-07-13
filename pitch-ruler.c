/*
 * SPDX-FileCopyrightText: 2026 Samuel Cuella <samuel.cuella@gmail.com>
 *
 * This file is part of SoFIS - an open source EFIS
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

#include "pitch-ruler.h"
#include "SDL_pcf.h"
#include "generic-layer.h"
#include "generic-ruler.h"
#include "misc.h"
#include "sdl-colors.h"

#define DEBUG_PITCH_RULER_MARKINGS 0

static bool pitch_ruler_will_draw_tick(GenericRuler *self, float value, int *tick_size, Uint32 *color);
static bool pitch_ruler_draw_tick_label(GenericRuler *self, float value, uint8_t precision,
                                        PCF_Font *font, Uint32 color, int x, int y,
                                        PCF_TextPlacement placement);

GenericRulerOps pitch_ruler_ops = {
    .draw_tick_label = pitch_ruler_draw_tick_label,
    .will_draw_tick = pitch_ruler_will_draw_tick
};


/**
 * @brief Create a new PitchRuler
 *
 * The PitchRuler returned must be freed by the calling code through pitch_ruler_free().
 *
 * See pitch_ruler_init() for parameters and return value.
 *
 * @return a newly allocated PitchRuler on success, NULL on failure. Must be
 * freed by the calling code through pitch_ruler_free().
 *
 * @see pitch_ruler_init
 * @see pitch_ruler_free
 */
PitchRuler *pitch_ruler_new(int max, int unit_px, int unit_width, PCF_Font *font, SDL_Color color)
{
    PitchRuler *self = calloc(1, sizeof(PitchRuler));
    if(self){
        if(!pitch_ruler_init(self, max, unit_px, unit_width, font, color)){
            return pitch_ruler_free(self);
        }
    }
    return self;
}

/**
 * @brief Initialize a PitchRuler
 *
 *  PitchRuler draws a vertical ruler with ticks and labels for pitch values.
 *  The ruler is centered at 0 degrees and extends above and below to the
 *  maximum pitch positive and negative values specified by @p max.
 *  The ruler derives all units from the vertical size (step) of the 2.5 degrees
 *  base unit and its tick width/length. 5's and 10's will be double and
 *  quadruple that width.
 *
 *  Resources allocated by the PitchRuler should be released using
 *  pitch_ruler_dispose() by the calling code when done with it.
 *
 * @param self a PitchRuler
 * @param max the maximum pitch value (positive and negative)
 * @param unit_step_px the number of pixels that represents the 2.5 degrees
 * smallest increment of the ruler.
 * @param unit_width the total width/length of the 2.5 degrees tick mark on the
 * ruler.
 * @param font the font to use for the labels
 * @param color the color to use for the ticks and labels
 * @return @p self on success, NULL on failure.
 *
 * @see pitch_ruler_dispose
 */
PitchRuler *pitch_ruler_init(PitchRuler *self, int max, int unit_step_px, int unit_width, PCF_Font *font, SDL_Color color)
{
    Uint32 col;
    int width;
    int height;
    int unit_protusion;

    self->size = max;

    /* we just compute the size to accomodate the ticks
     * generic_ruler_init_for_markings will add additional
     * space for the markings
     */
    width = unit_width*4;
    height = nearest_oddf((max*2)/2.5f * unit_step_px);

    unit_protusion = (unit_width-1)/2; /* pixels protuding from the spine, drawn both ways*/
    generic_ruler_init_for_markings(
        GENERIC_RULER(self), width, height,
        RulerVertical, RulerGrowAgainstAxis, Center,
        2.5, unit_step_px, unit_protusion, false,
        2, (RulerUnitMultiple[]){
            {.value=2, .size=unit_protusion*2, .labeled=false},
            {.value=4, .size=unit_protusion*4, .labeled=true},
        },
        (Anchor){.value=0,.position=height/2},
        font, Left|Right,
        4, 0
    );
    GENERIC_RULER(self)->ops = &pitch_ruler_ops;
    self->zero_y = GENERIC_RULER(self)->core.ruler_area.y + height/2;

    col = SDL_MapRGBA(
        GENERIC_LAYER(self)->canvas->format,
        color.r, color.g, color.b,
        SDL_ALPHA_OPAQUE
    );

    generic_ruler_draw_ticks(GENERIC_RULER(self), col, false, Center);
    generic_ruler_draw_labels(GENERIC_RULER(self), Left|Right, 4, font, col, 0);

#if DEBUG_PITCH_RULER_MARKINGS
    Uint32 red = SDL_URED(GENERIC_LAYER(self)->canvas);
    SDL_LockSurface(GENERIC_LAYER(self)->canvas);
    Uint32 *pixels = (Uint32 *)GENERIC_LAYER(self)->canvas->pixels;
    for(int y = 0; y < GENERIC_LAYER(self)->canvas->h; y++){
        int x = GENERIC_RULER(self)->core.spine_coord;
        if(pixels[y * GENERIC_LAYER(self)->canvas->w + x] == col){
            pixels[y * GENERIC_LAYER(self)->canvas->w + x] = red;
        }
    }
    SDL_UnlockSurface(GENERIC_LAYER(self)->canvas);
#endif
    generic_layer_build_texture(GENERIC_LAYER(self));
#if USE_SDL_GPU
    GPU_SetSnapMode(GENERIC_LAYER(self)->texture, GPU_SNAP_NONE);
#endif
    return self;
}

/**
 * @brief Release the resources held by self.
 *
 * @param self a PitchRuler
 *
 * @see pitch_ruler_free
 */
void *pitch_ruler_dispose(PitchRuler *self)
{
    generic_ruler_dispose(GENERIC_RULER(self));
    return self;
}

/**
 * @brief Free a PitchRuler (and any resources it has allocated) that was
 * returned by pitch_ruler_new().
 *
 * @param self a PitchRuler
 * @return NULL (convenience)
 *
 * @see pitch_ruler_dispose
 */
void *pitch_ruler_free(PitchRuler *self)
{
    free(pitch_ruler_dispose(self));
    return NULL;
}

/**
 *  @brief Compute the window/portion of the pitch ruler to be drawn given the
 *  ascent (how far from the zero tick the window top is) and the window height.
 *
 *  @param self a PitchRuler
 *  @param ascent How far (in pixels) is the top of the window from the zero tick
 *  @param window_height The amount of vertical pixels to take starting from
 *  the top of the window.
 *  @param[out] window Pointer to a SDL_Rect the will be filled with the window
 *  coordinates (x,y,w,h)
 *  @param[out] zero_y Pointer where to store the y coordinate of the zero tick in
 *  the window coordinates
 */
void pitch_ruler_get_window(PitchRuler *self, int ascent, int window_height, SDL_Rect *window, int *zero_y)
{
    int raw_y;
    int available;

    raw_y = self->zero_y - ascent;
    window->x = 0;
    window->y = max_int(0, raw_y);
    window->w = generic_layer_w(GENERIC_LAYER(self));

    available = (generic_layer_h(GENERIC_LAYER(self))-1) - window->y;
    window->h = min_int(available, window_height);
    *zero_y = raw_y > 0 ? ascent : ascent + raw_y;

    assert(window->y + (window->h-1) < generic_layer_h(GENERIC_LAYER(self)));
}


/**
 * @brief Internal helper function that implements GenericRulerOps.draw_tick_label
 * for PitchRulers.
 *
 * @param self a GenericRuler
 * @param value The value of the tick to draw the label for.
 * @param precision The number of decimal places to use for the label.
 * @param font The font to use for the label.
 * @param color The color to use for the label.
 * @param x The x coordinate where to draw the label.
 * @param y The y coordinate where to draw the label.
 * @return true on success, false otherwise.
 */
static bool pitch_ruler_draw_tick_label(GenericRuler *self, float value, uint8_t precision,
                                        PCF_Font *font, Uint32 color, int x, int y,
                                        PCF_TextPlacement placement)
{
    if(value == 0) return true;

    return ruler_core_draw_tick_label_impl(
        &(self->core), GENERIC_STRIP(self), fabs(value),
        precision, font, color, x, y, placement
    );
}


/**
 * @brief Internal helper function that implements GenericRulerOps.will_draw_tick
 * for PitchRulers.
 *
 * @param self a GenericRuler
 * @param value The value of the tick to draw the label for.
 * @param tick_size Pointer where to store the size of the tick mark.
 * @param color Pointer where to store the color of the tick mark.
 * @return true on success, false otherwise.
 */
static bool pitch_ruler_will_draw_tick(GenericRuler *self, float value, int *tick_size, Uint32 *color)
{

    if(value == 0){
#if DEBUG_PITCH_RULER_MARKINGS
        *color = SDL_URED(GENERIC_LAYER(self)->canvas);
#else
        *tick_size = 0;
#endif
    }
    return true;
}
