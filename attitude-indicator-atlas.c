#include <stdio.h>
#include <assert.h>

#include "attitude-indicator-atlas.h"
#include "SDL_pcf.h"
#include "SDL_stdinc.h"
#include "misc.h"
#include "resource-manager.h"
#include "sdl-colors.h"

#define ITEM_SPACING 1
#define MIN_TICK_STEP 10

#define DEBUG_HZ_ATLAS_MARKINGS 0

static void attitude_indicator_atlas_draw(AttitudeIndicatorAtlas *self, FontResource horizon_font,
                                          int horizon_length, int horizon_tick_step,
                                          int horizon_tick_height, int horizon_tick_margin,
                                          FontResource pitch_font, int pitch_max,
                                          int pitch_tenth_length, int pitch_fifth_length,
                                          int pitch_twofifth_length, int pitch_margin);
static void attitude_indicator_atlas_draw_horizon_ticks(AttitudeIndicatorAtlas *self, SDL_Surface *surface,
                                                        int x_offset, int y_offset, Uint32 color,
                                                        PCF_Font *font, int marking_step, int tick_height, int margin,
                                                        int *w, int *h);
static void attitude_indicator_atlas_draw_horizon_line(AttitudeIndicatorAtlas *self,
                                                       SDL_Surface *surface, int x_offset, int y_offset,
                                                       Uint32 color, int length,
                                                       int *w, int *h);
static void attitude_indicator_atlas_draw_pitch_ticks(AttitudeIndicatorAtlas *self,
                                                      SDL_Surface *surface, int x_offset,
                                                      int y_offset, Uint32 color,
                                                      PCF_Font *font, int pitch_max,
                                                      int tenth_length, int fifth_length,
                                                      int twofifth_length, int margin,
                                                      int *w, int *h);


/**
 * @brief Initialize an AttitudeIndicatorAtlas with the specified dimensions.
 *
 * AttitudeIndicatorAtlas handles drawing a texture atlas with the needed
 * elements to draw the horizon line, horizon ticks and pitch ticks. Those can
 * be sized to match the screen dimension of the AttitudeIndicator.
 *
 * @param self An AttitudeIndicatorAtlas instance to initialize.
 * @param font The font resource to use for drawing text (pitch and horizon
 * ticks).
 * @param horizon_length The length of the horizon line in pixels.
 * @param horizon_tick_step The step between horizon ticks in degrees.
 * @param horizon_tick_height The height of the horizon ticks in pixels, from
 * the horizon line.
 * @param horizon_tick_margin The margin between the horizon ticks and the tick
 * labels in pixels.
 * @param pitch_max The maximum pitch (absolute) value to draw ticks for.
 * @param pitch_unit_length The width/length of the smallest (2.5 degrees) pitch
 * ticks in pixels. Larger ones will be multiples of this value.
 * @param pitch_margin The margin between the pitch ticks and the tick labels in
 * pixels.
 *
 * @return A pointer to the initialized AttitudeIndicatorAtlas instance.
 */
AttitudeIndicatorAtlas *attitude_indicator_atlas_init(AttitudeIndicatorAtlas *self, FontResource font,
                                                      int horizon_length, int horizon_tick_step,
                                                      int horizon_tick_height, int horizon_tick_margin,
                                                      int pitch_max, int pitch_unit_length, int pitch_margin)
{
    attitude_indicator_atlas_draw(self, font, horizon_length, horizon_tick_step,
                                  horizon_tick_height, horizon_tick_margin,
                                  font, pitch_max,
                                  pitch_unit_length*4, pitch_unit_length*2,
                                  pitch_unit_length, pitch_margin);
    return self;
}

/**
 * @brief Release all the resources held by @p self.
 *
 * @param self The AttitudeIndicatorAtlas to dispose of.
 *
 * @return @p self (convenience)
 */
void *attitude_indicator_atlas_dispose(AttitudeIndicatorAtlas *self)
{
    generic_layer_dispose(&self->atlas);
    return self;
}

/**
 * @brief Get the rectangle of the horizon tick corresponding to the given angle.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param angle The angle in degrees for which to get the horizon tick rectangle.
 * @param rect[out] The SDL_Rect where the rectangle will be stored.
 * @param tick_x[out] Location where to write the x coordinate of the actual
 * tick within the rectangle.
 *
 * @return true if the atlas has @p angle, false otherwise.
 */
bool attitude_indicator_atlas_get_horizon_tick(AttitudeIndicatorAtlas *self, int angle, SDL_Rect *rect, int *tick_x)
{
    if(angle % self->horizon_tick_step){
        return false;
    }

    angle = (angle + 360 % 360);
    *rect = self->first_horizon_tick;
    rect->x += (angle / self->horizon_tick_step) * (ITEM_SPACING + self->first_horizon_tick.w);
    *tick_x = self->horizon_tick_offset;
    return true;
}

/**
 * @brief Get the rectangle of the horizon line.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param rect[out] The SDL_Rect where the rectangle will be stored.
 * @param tick_y[out] Location where to write the y coordinate of the actual
 * line within the rectangle.
 */
void attitude_indicator_atlas_get_horizon_line(AttitudeIndicatorAtlas *self, SDL_Rect *rect, int *tick_y)
{
    *rect = (SDL_Rect){
        .x = 0,
        .y = self->horizon_y,
        .w = self->atlas.canvas->w,
        .h = 1
    };
    *tick_y = self->horizon_line_offset;
}

/**
 * @brief Get the rectangle of the pitch tick corresponding to the given pitch.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param pitch The pitch in degrees for which to get the pitch tick rectangle.
 * @param rect[out] The SDL_Rect where the rectangle will be stored.
 * @param tick_y[out] Location where to write the y coordinate of the actual
 * tick line within the rectangle.
 * @param center_x[out] Location where to write the x coordinate of the center
 * of the tick line within the rectangle.
 *
 * @return true if the atlas has @p pitch, false otherwise.
 */
bool attitude_indicator_atlas_get_pitch_tick(AttitudeIndicatorAtlas *self, float pitch, SDL_Rect *rect, int *tick_y, int *center_x)
{
    pitch = fabsf(pitch);
    if(pitch > self->pitch_max)
        return false;

    if(!fmodf(pitch, 10.0f)){
        *rect = self->first_pitch_tick;
        rect->x += ((pitch / 10) - 1) * (ITEM_SPACING + self->first_pitch_tick.w);
        *tick_y = self->pitch_tick_y_offset;
        *center_x = self->first_pitch_tick.w * 0.5f;
        return true;
    }else if(!fmodf(pitch, 5.0f)){
        *rect = self->pitch_fifth_tick;
        *tick_y = self->pitch_tick_y_offset;
        *center_x = self->pitch_fifth_tick.w * 0.5f;
        return true;
    }else if(!fmodf(pitch, 2.5f)){
        *rect = self->pitch_twofifth_tick;
        *tick_y = self->pitch_tick_y_offset;
        *center_x = self->pitch_twofifth_tick.w * 0.5f;
        return true;
    }
    return false;
}

/**
 * @brief Internal helper function to handle the drawing of all needed
 * elements onto the given surface.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param horizon_font The font to use for labeling horizon ticks.
 * @param horizon_length The length of the horizon line in pixels.
 * @param horizon_tick_step The step between horizon ticks in degrees.
 * @param horizon_tick_height The height of the horizon ticks in pixels, from
 * the horizon line.
 * @param horizon_tick_margin The margin between the horizon ticks and the tick
 * labels in pixels.
 * @param pitch_font The font to use for labeling pitch ticks.
 * @param pitch_max The maximum pitch (absolute) value to draw ticks for.
 * @param pitch_tenth_length The width/length of the smallest (2.5 degrees)
 * pitch ticks in pixels.
 * @param pitch_fifth_length The width/length of the 5 degrees pitch ticks in
 * pixels.
 * @param pitch_twofifth_length The width/length of the 10 degrees pitch ticks
 * in pixels.
 * @param pitch_margin The margin between the pitch ticks and the tick labels
 * in pixels.
 */
static void attitude_indicator_atlas_draw(AttitudeIndicatorAtlas *self, FontResource horizon_font,
                                          int horizon_length, int horizon_tick_step,
                                          int horizon_tick_height, int horizon_tick_margin,
                                          FontResource pitch_font, int pitch_max,
                                          int pitch_tenth_length, int pitch_fifth_length,
                                          int pitch_twofifth_length, int pitch_margin)
{

    SDL_Surface *canvas;
    int height;
    Uint32 color;
    PCF_Font *hz_fnt, *pitch_fnt;
    int w, h;
    int y_cursor;


    hz_fnt = resource_manager_get_font(horizon_font);
    pitch_fnt = resource_manager_get_font(pitch_font);

    assert(horizon_tick_step >= MIN_TICK_STEP);

    height = PCF_FontCharHeight(hz_fnt)
           + horizon_tick_margin + horizon_tick_height
           + ITEM_SPACING + 1 /*horizon line is 1px*/
           + ITEM_SPACING + 4 + PCF_FontCharHeight(pitch_fnt) + ITEM_SPACING;
    generic_layer_init(&self->atlas, horizon_length, height);

    canvas = self->atlas.canvas;
#if DEBUG_HZ_ATLAS_MARKINGS
//    color = SDL_UGREEN(canvas);
    color = SDL_URED(canvas);
#else
    color = SDL_UWHITE(canvas);
#endif

    y_cursor = 0;
    attitude_indicator_atlas_draw_horizon_ticks(
        self, canvas, 0, y_cursor, color, hz_fnt,
        horizon_tick_step, horizon_tick_height,
        horizon_tick_margin, &w, &h
    );

    y_cursor += h + ITEM_SPACING;
    attitude_indicator_atlas_draw_horizon_line(
        self, canvas, 0, y_cursor, color,
        horizon_length, &w, &h
    );

    y_cursor += h + ITEM_SPACING;
    attitude_indicator_atlas_draw_pitch_ticks(
        self, canvas, 0, y_cursor, color,
        pitch_fnt, pitch_max,
        pitch_tenth_length, pitch_fifth_length,
        pitch_twofifth_length, pitch_margin, &w, &h
    );

    generic_layer_build_texture(&self->atlas);
#if USE_SDL_GPU
    GPU_SetSnapMode(self->atlas.texture, GPU_SNAP_NONE);
#endif
}

/**
 * @brief Internal drawing function to draw the horizon ticks and labels.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param surface The SDL_Surface to draw on.
 * @param x_offset The x offset on the surface to use as origin.
 * @param y_offset The y offset on the surface to use as origin.
 * @param color The color to use for drawing the ticks and labels.
 * @param font The font to use for labeling the ticks.
 * @param marking_step The step between horizon ticks in degrees.
 * @param tick_height The height of the horizon ticks in pixels, from the
 * horizon line.
 * @param margin The margin between the horizon ticks and the tick labels in
 * pixels.
 * @param w[out] Location where to write the width of the drawn area, that is
 * the increment from the original @p x_offset to the rightmost pixel drawn.
 * @param h[out] Location where to write the height of the drawn area, same as
 * above but for the y axis.
 */
static void attitude_indicator_atlas_draw_horizon_ticks(AttitudeIndicatorAtlas *self, SDL_Surface *surface,
                                                        int x_offset, int y_offset, Uint32 color,
                                                        PCF_Font *font, int marking_step, int tick_height, int margin,
                                                        int *w, int *h)
{
    int y_cursor;
    int x_cursor;
    Uint32 *pixels;
    SDL_Rect label_size;

    SDL_LockSurface(surface);
    pixels = surface->pixels;


#if 0
    x_cursor = x_offset + ITEM_SPACING;
    y_cursor = y_offset + ITEM_SPACING;
#else
    y_cursor = y_offset;
    x_cursor = x_offset;
#endif
    PCF_FontGetSizeRequestRect(font, "000", true, &label_size);
    int n_ticks = 360/marking_step;
    int ticks_x[360/MIN_TICK_STEP];
    int tick_step = nearest_oddf(label_size.w * 0.5f);
    self->horizon_tick_offset = tick_step;
    for(int i = 0; i < n_ticks; i++){
        ticks_x[i] = x_cursor + tick_step + (i * (ITEM_SPACING + label_size.w));
    }

    for(int i = 0; i < n_ticks; i++){
        int angle = i * marking_step;
        PCF_FontWriteNumberAt(font, &angle, TypeInt, 0, color, true, surface, ticks_x[i], y_cursor-1, CenterOnCol | BelowRow);
    }

    y_cursor += label_size.h + margin;
    for(int y = y_cursor; y < y_cursor + tick_height; y++){
        for(int i = 0; i < n_ticks; i++){
            pixels[y * surface->w + ticks_x[i]] = color;
        }
    }
    y_cursor += tick_height;

    self->horizon_tick_step = marking_step;
    self->first_horizon_tick = (SDL_Rect){
        .x = x_offset,
        .y = y_offset,
        .w = label_size.w,
        .h = label_size.h + margin + tick_height
    };

    SDL_UnlockSurface(surface);

    if(w)
        *w = (ticks_x[n_ticks - 1] + label_size.w * 0.5f) - x_offset;
    if(h)
        *h = y_cursor - y_offset;
}

/**
 * @brief Internal drawing function to draw the horizon line.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param surface The SDL_Surface to draw on.
 * @param x_offset The x offset on the surface to use as origin.
 * @param y_offset The y offset on the surface to use as origin.
 * @param color The color to use for drawing the line.
 * @param length The length of the horizon line in pixels.
 * @param w[out] Location where to write the width of the drawn area, that is
 * the increment from the original @p x_offset to the rightmost pixel drawn.
 * @param h[out] Location where to write the height of the drawn area, same as
 * above but for the y axis.
 */
static void attitude_indicator_atlas_draw_horizon_line(AttitudeIndicatorAtlas *self,
                                                       SDL_Surface *surface, int x_offset, int y_offset,
                                                       Uint32 color, int length,
                                                       int *w, int *h)
{
    Uint32 *pixels;
    int y_cursor;

    SDL_LockSurface(surface);
    pixels = surface->pixels;

    y_cursor = y_offset;
    self->horizon_y = y_cursor;
    for(int limit = y_cursor + 1; y_cursor < limit; y_cursor++){
        for(int x = x_offset; x < min_int(length, surface->w); x++){
            pixels[y_cursor * surface->w + x] = color;
        }
    }
    self->horizon_line_offset = 0;

    if(w)
        *w = length;
    if(h)
        *h = y_cursor - y_offset;

    SDL_UnlockSurface(surface);
}

/**
 * @brief Internal drawing function to draw the pitch ticks and labels.
 *
 * @param self An AttitudeIndicatorAtlas.
 * @param surface The SDL_Surface to draw on.
 * @param x_offset The x offset on the surface to use as origin.
 * @param y_offset The y offset on the surface to use as origin.
 * @param color The color to use for drawing the ticks and labels.
 * @param font The font to use for labeling the ticks.
 * @param pitch_max The maximum pitch (absolute) value to draw ticks for.
 * @param tenth_length The width/length of the smallest (2.5 degrees) pitch
 * ticks in pixels.
 * @param fifth_length The width/length of the 5s (5,15,...) degrees pitch ticks
 * in pixels.
 * @param twofifth_length The width/length of the 10s (10,20,...) degrees pitch
 * ticks in pixels.
 * @param margin The margin between the pitch ticks and the tick labels in
 * pixels.
 * @param w[out] Location where to write the width of the drawn area, that is
 * the increment from the original @p x_offset to the rightmost pixel drawn.
 * @param h[out] Location where to write the height of the drawn area, same as
 * above but for the y axis.
 */
static void attitude_indicator_atlas_draw_pitch_ticks(AttitudeIndicatorAtlas *self,
                                                      SDL_Surface *surface, int x_offset,
                                                      int y_offset, Uint32 color,
                                                      PCF_Font *font, int pitch_max,
                                                      int tenth_length, int fifth_length,
                                                      int twofifth_length, int margin,
                                                      int *w, int *h)
{
    int x_cursor;
    int y_cursor;
    SDL_Rect label_size;
    Uint32 *pixels;

    SDL_LockSurface(surface);
    pixels = surface->pixels;

    y_cursor = y_offset;
    x_cursor = x_offset;
    PCF_FontGetSizeRequestRect(font, "00", true, &label_size);
    self->pitch_max = pitch_max;
    int tick_y = y_cursor+label_size.h * 0.5f;
    self->pitch_tick_y_offset = label_size.h * 0.5f;
    for(int i = 10; i <= pitch_max; i += 10){
        PCF_FontWriteNumberAt(
            font, &i, TypeInt, 0,
            color, true, surface,
            x_cursor, y_cursor - 1, /*There is no "OnRow" placement, BelowRow adds 1*/
            RightToCol | BelowRow
        );
        x_cursor += label_size.w;
        x_cursor += margin;
        for(int limit = x_cursor + tenth_length; x_cursor < limit; x_cursor++){
            pixels[tick_y * surface->w + x_cursor] = color;
        }
        x_cursor += margin;
        PCF_FontWriteNumberAt(
            font, &i, TypeInt, 0,
            color, true, surface,
            x_cursor, y_cursor - 1, /*There is no "OnRow" placement, BelowRow adds 1*/
            RightToCol | BelowRow
        );
        x_cursor += label_size.w;
        x_cursor += ITEM_SPACING;
    }
    self->first_pitch_tick = (SDL_Rect){
        .x = x_offset + /*ITEM_SPACING*/ 0,
        .y = y_cursor,
        .w = label_size.w + margin + tenth_length + margin + label_size.w,
        .h = label_size.h
    };

    x_cursor += ITEM_SPACING;
    for(int limit = x_cursor + fifth_length; x_cursor < limit; x_cursor++){
        pixels[tick_y * surface->w + x_cursor] = color;
    }
    self->pitch_fifth_tick = (SDL_Rect){
        .x = x_cursor - fifth_length,
        .y = y_cursor,
        .w = fifth_length,
        .h = label_size.h
    };

    x_cursor += ITEM_SPACING;
    for(int limit = x_cursor + twofifth_length; x_cursor < limit; x_cursor++){
        pixels[tick_y * surface->w + x_cursor] = color;
    }
    self->pitch_twofifth_tick = (SDL_Rect){
        .x = x_cursor - twofifth_length,
        .y = y_cursor,
        .w = twofifth_length,
        .h = label_size.h
    };

    SDL_UnlockSurface(surface);

    if(w)
        *w = x_cursor - x_offset;
    if(h)
        *h = y_cursor + label_size.h - y_offset;
}
