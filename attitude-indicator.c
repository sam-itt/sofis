/*
 * SPDX-FileCopyrightText: 2021-2026 Samuel Cuella <samuel.cuella@gmail.com>
 *
 * This file is part of SoFIS - an open source EFIS
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <assert.h>
#include <math.h>

#include <SDL2/SDL.h>

#include "attitude-indicator.h"
#include "attitude-indicator-atlas.h"
#include "base-animation.h"
#include "base-gauge.h"
#include "generic-layer.h"
#include "generic-ruler.h"
#include "geo-location.h"
#include "misc.h"
#include "resource-manager.h"
#include "roll-slip-gauge.h"
#include "sdl-colors.h"
#include "view.h"

#define PITCH_MAX 60 /* max positive and negative extent e.g. from -60 (down) to +60 (up) */
#define PITCH_LOCK 10 /* the gauge will enforce a virtual stop PITCH_LOCK degrees worth of pixels past the max */
#define HZ_PITCH_STEP 30 /* in 3d mode, the horizon can have ticks each HZ_PITCH_STEP degrees */

/* Size of the static array that holds the ticks during rendering .
 * A camera aperture of about 75 degrees would show about 8 ticks for a pitch of
 * 10. 16 gives enough headroom. If too low we'll just need to change it here.
 */
#define MAX_HZ_TICKS 16

#define DEBUG_EMPIRICAL_CONSTANTS 0  /* shows usage count to help adjusting the defines*/

static void attitude_indicator_render(AttitudeIndicator *self, Uint32 dt, RenderContext *ctx);
static void attitude_indicator_update_state(AttitudeIndicator *self, Uint32 dt);
static void *attitude_indicator_dispose(AttitudeIndicator *self);
static BaseGaugeOps attitude_indicator_ops = {
   .render = (RenderFunc)attitude_indicator_render,
   .update_state = (StateUpdateFunc)attitude_indicator_update_state,
   .dispose = (DisposeFunc)attitude_indicator_dispose
};


static void attitude_indicator_draw_center_marker(AttitudeIndicator *self);
static void attitude_indicator_draw_side_marker(AttitudeIndicator *self, ElementType type);
static void attitude_indicator_draw_ball(AttitudeIndicator *self);

/**
 * @brief Create a new AttitudeIndicator.
 *
 * The returned AttitudeIndicator must be freed by the calling code through
 * base_gauge_free().
 *
 * @return A pointer to the newly created AttitudeIndicator, or NULL
 * on failure.
 *
 * @see attitude_indicator_init for params
 */
AttitudeIndicator *attitude_indicator_new(int width, int height, float obliqueness)
{

    AttitudeIndicator *self;
    self = calloc(1, sizeof(AttitudeIndicator));
    if(self){
        if(!attitude_indicator_init(self, width, height, obliqueness)){
            return base_gauge_free(BASE_GAUGE(self));
        }
    }
    return self;
}

/**
 * @brief Initialize an AttitudeIndicator.
 *
 * The @p obliqueness is in NDC units to use the same value from the OpenGL
 * TerrainViewer. That value is the offset from the (0,0) NDC center. A value
 * of -0.25 means that the optical center will be moved upwards by .25 NDC
 * units, which would land at roughly 37.5% of the gauge height.
 *
 * @note width and height different from the screen resolution is untested.
 *
 * @param width The width of the gauge in pixels.
 * @param height The height of the gauge in pixels.
 * @param obliqueness The vertical offset of the optical center in NDC units.
 * @return @p self on success, NULL on failure.
 */
AttitudeIndicator *attitude_indicator_init(AttitudeIndicator *self, int width, int height, float obliqueness)
{
    base_gauge_init(BASE_GAUGE(self), &attitude_indicator_ops, width, height);

    /* obliqueness is in NDC units as we are going to keep the same value consistant with the OpenGL
     * terrain renderer. In NDC 0,0 is the center and -1,-1 is top left. Thus we move that to
     * 0..2 range and then scale to the height of the gauge.
     */
	self->optical_center.x = round((base_gauge_w(BASE_GAUGE(self)))/2.0);
    self->optical_center.y = roundf(((0 + obliqueness)+1.0)*0.5f * height);

    self->obliqueness_2d = obliqueness;

    self->pitch_window.w = nearest_oddf(0.25f * width);
    self->pitch_window.h = nearest_oddf(0.33f * height);
    self->pitch_window.x = self->optical_center.x - (self->pitch_window.w / 2);
    self->pitch_window.y = self->optical_center.y - (0.57f*self->pitch_window.h);

    /*TODO: handle failure*/
    attitude_indicator_draw_side_marker(self, MarkerLeft);
    attitude_indicator_draw_side_marker(self, MarkerRight);
    attitude_indicator_draw_center_marker(self);
    for(int i = 0; i < 3; i++)
        generic_layer_build_texture(&self->markers[i]);

	self->rollslip = roll_slip_gauge_new();

	int arrow_spacing = (0.31f * base_gauge_w(BASE_GAUGE(self)))/2;
	self->locations[MarkerLeft] = (SDL_Rect){
	/*The left marker has its arrow pointing right and the arrow X is at marker->w-1*/
		self->optical_center.x - arrow_spacing - (generic_layer_w(&self->markers[0])-1),
		self->optical_center.y - generic_layer_h(&self->markers[0])/2,
		generic_layer_w(&self->markers[MarkerLeft]), generic_layer_h(&self->markers[MarkerLeft])
	};
	self->locations[MarkerRight] = (SDL_Rect){
		self->optical_center.x + arrow_spacing,
		self->locations[MarkerLeft].y,
		generic_layer_w(&self->markers[MarkerRight]), generic_layer_h(&self->markers[MarkerRight])
	};
	self->locations[MarkerCenter] = (SDL_Rect){
		self->optical_center.x - roundf((generic_layer_w(&self->markers[MarkerCenter])-1)/2.0f),
		self->optical_center.y,
		generic_layer_w(&self->markers[MarkerCenter]), generic_layer_h(&self->markers[MarkerCenter])
	};


	self->locations[RollSlip] = (SDL_Rect){
		self->optical_center.x - roundf((base_gauge_h(BASE_GAUGE(self->rollslip))-1)/2.0f),
		7,
		0,0
	};
    base_gauge_add_child(BASE_GAUGE(self), BASE_GAUGE(self->rollslip),
        self->locations[RollSlip].x,
        self->locations[RollSlip].y
    );

    pitch_ruler_init(&self->pitch_ruler,
        PITCH_MAX, roundf(height*0.018f), roundf(width*0.025f),
        resource_manager_get_font(TERMINUS_12), SDL_WHITE
    );

#if ENABLE_3D
    self->focal_x = NAN;
    //get optional mtx ptr and set projection matrix?
#endif

    attitude_indicator_draw_ball(self);
    return self;
}

/**
 * @brief Internal helper function to init the roll and pitch animations.
 *
 * @param self an AttitudeIndicator
 * @return true on success, false on failure.
 */
static bool attitude_indicator_init_animations(AttitudeIndicator *self)
{
    /* We need to pre-create animations as there can/will be two
     * of them and we need to know which one is which*/
    BaseAnimation *animation;
    bool rv;

    animation = base_animation_new(TYPE_FLOAT, 2,
        &self->roll,
        &SFV_GAUGE(self->rollslip)->value
    );
    if(!animation)
        return false;
    rv = base_gauge_add_animation(BASE_GAUGE(self), animation);
    if(!rv)
        return false;

    animation = base_animation_new(TYPE_FLOAT, 1, &self->pitch);
    if(!animation)
        return false;
    rv = base_gauge_add_animation(BASE_GAUGE(self), animation);

    return rv;
}

/**
 * @brief Release resources held by @p self.
 *
 * That function is not to be called directly by the user. It's exposed through
 * the AttitudeIndicator BaseGaugeOps struct that will be called by
 * base_gauge_free().
 *
 * @param self an AttitudeIndicator
 * @return @p self (chain-up convenience)
 */
static void *attitude_indicator_dispose(AttitudeIndicator *self)
{
	for(int i = 0; i < 3; i++){
        generic_layer_dispose(&self->markers[i]);
	}
    pitch_ruler_dispose(&self->pitch_ruler);
    generic_layer_dispose(&self->ball);
#if ENABLE_3D
    attitude_indicator_atlas_dispose(&self->atlas);
#endif
    return self;
}

/**
 * @brief Set up the projection matrix that will be used to accurately render
 * the horizon, horizon ticks and pitch ruler over the 3D terrain.
 *
 * The matrix should be fed from the TerrainViewer OpenGL terrain renderer.
 *
 * This function copies over and/or computes all the values it will need without
 * holding a reference to @p matrix. The @p matrix pointer only needs to be
 * alive during the call. It won't be kept or accessed later.
 *
 * @param self an AttitudeIndicator
 * @param matrix The 4x4 projection matrix in column-major order from the
 * terrain renderer.
 *
 * @return true on success, false on failure. Will always return false when
 * SoFIS is built without 3D support.
 *
 */
bool attitude_indicator_set_projection_matrix(AttitudeIndicator *self, double matrix[4][4])
{
#if ENABLE_3D
    int width;
    int height;

    width = base_gauge_w(BASE_GAUGE(self));
    height = base_gauge_h(BASE_GAUGE(self));

    float P00 = matrix[0][0]; /*Horizontal projection scale*/
    float P11 = matrix[1][1]; /*Vertical projection scale*/
    float P20 = matrix[2][0]; /*Horizontal projection offset*/
    float P21 = matrix[2][1]; /*Vertical projection offset*/

    self->focal_x = width * 0.5f * P00;
    self->focal_y = height * 0.5f * P11;

    self->center_x = width * 0.5f * (1.0 - P20);
    self->center_y = height * 0.5f * (1.0 + P21);

    self->optical_center.x = roundf(self->center_x);
    self->optical_center.y = roundf(self->center_y);


    self->horizon_y = self->optical_center.y + self->focal_y * tanf(deg2rad(self->pitch));
    self->horizon_y = self->optical_center.y + self->focal_y * tanf(0.0f);

    float dx = fmaxf(self->optical_center.x, width - self->optical_center.x);
    float dy = fmaxf(self->optical_center.y, height - self->optical_center.y);

    int unit_width = roundf(base_gauge_w(BASE_GAUGE(self))*0.025f);
    return attitude_indicator_atlas_init(
        &self->atlas, TERMINUS_12,
        roundf(2.0*hypotf(dx, dy)), HZ_PITCH_STEP,
        base_gauge_w(BASE_GAUGE(self))*0.0070f, 4, PITCH_MAX,
        unit_width, 4
    ) != NULL;
#else
    return false;
#endif
}

/**
 * @brief Switche from 2D mode (classic attitude indicator) to 3D mode (horizon
 * and pitch ruler) over the terrain drawn by the TerrainViewer.
 *
 * Switching to 3D mode needs both 3D support compiled-in and a projection
 * matrix set.
 *
 * @p self an AttitudeIndicator
 * @param mode The mode to switch to: AI_MODE_2D or AI_MODE_3D
 * @return true on success, false on failure.
 *
 * @see attitude_indicator_set_projection_matrix
 */
bool attitude_indicator_set_mode(AttitudeIndicator *self, AttitudeIndicatorDisplayMode mode)
{
#if ENABLE_3D
    if(mode == AI_MODE_3D && isnan(self->focal_x) )
        return false;
#else
    if(mode == AI_MODE_3D)
        return false;
#endif
    if(mode == AI_MODE_2D && self->mode == AI_MODE_3D){
        self->optical_center.x = round((base_gauge_w(BASE_GAUGE(self)))/2.0);
        self->optical_center.y = roundf(((0 + self->obliqueness_2d)+1.0)*0.5f * base_gauge_h(BASE_GAUGE(self)));
    }else if(mode == AI_MODE_3D && self->mode == AI_MODE_2D){
#if ENABLE_3D
        self->optical_center.x = roundf(self->center_x);
        self->optical_center.y = roundf(self->center_y);
#endif
    }

    self->mode = mode;
    BASE_GAUGE(self)->dirty = true;

    return true;
}

/**
 * @brief Set roll value, with an optional animation.
 *
 * @param self an AttitudeIndicator
 * @param value The roll value in degrees. Positive is right roll,
 * negative is left roll.
 * @param animated Whether to animate the change or not. Ignored in 3D mode.
 * @return true on success, false on failure.
 *
 * @see attitude_indicator_set_pitch
 * @see attitude_indicator_set_heading
 */
bool attitude_indicator_set_roll(AttitudeIndicator *self, float value, bool animated)
{
    BaseAnimation *animation;
    bool rv;

    animated = (self->mode == AI_MODE_3D) ? false : animated;

    if(animated){
        if(BASE_GAUGE(self)->nanimations == 0){
            rv = attitude_indicator_init_animations(self);
            if(!rv)
                goto fallback;
        }
        animation = BASE_GAUGE(self)->animations[AI_ROLL_ANIMATION];
        base_animation_start(animation, self->roll, value, DEFAULT_DURATION);
    }else{
fallback:
        self->roll = value;
        roll_slip_gauge_set_value(self->rollslip, value, false);
        BASE_GAUGE(self)->dirty = true;
    }
    return true;
 }

/**
 * @brief Set pitch value, with an optional animation.
 *
 * @param self an AttitudeIndicator
 * @param value The pitch value in degrees. Positive is nose up, negative is
 * nose down.
 * @param animated Whether to animate the change or not. Ignored in 3D mode.
 * @return true on success, false on failure.
 *
 * @see attitude_indicator_set_roll
 * @see attitude_indicator_set_heading
 */
bool attitude_indicator_set_pitch(AttitudeIndicator *self, float value, bool animated)
{
    BaseAnimation *animation;
    bool rv;

    int size = self->pitch_ruler.size;
    int lock = self->mode == AI_MODE_2D ? PITCH_LOCK : PITCH_LOCK/2;
	value = (value > size) ? size + lock : value;
	value = (value < size*-1) ? size*-1 - lock : value;

    animated = (self->mode == AI_MODE_3D) ? false : animated;
    animated = false;

    if(animated){
        if(BASE_GAUGE(self)->nanimations == 0){
            rv = attitude_indicator_init_animations(self);
            if(!rv)
                goto fallback;
        }
        animation = BASE_GAUGE(self)->animations[AI_PITCH_ANIMATION];
        base_animation_start(animation, self->pitch, value, DEFAULT_DURATION);
    }else{
fallback:
        if(value != self->pitch){
            self->pitch = value;
            BASE_GAUGE(self)->dirty = true;
        }
    }
    return true;
}

/**
 * @brief Set heading value
 *
 *  This value will be used by the 3D mode to draw the horizon ticks. It has no
 *  effect in 2D mode.
 *
 * @param self an AttitudeIndicator
 * @param value The heading value in degrees.
 * @return true on success, false on failure.
 *
 * @see attitude_indicator_set_roll
 * @see attitude_indicator_set_pitch
 */
bool attitude_indicator_set_heading(AttitudeIndicator *self, float value)
{
    bool rv;

    if(value > 360 || value < 0) return false;

    self->heading = value;
    BASE_GAUGE(self)->dirty = true;

    return true;
}

/**
 * @brief Internal help function that computes the y increment in pixels for a
 * given pitch value.
 *
 * The increment is relative to the position where the ball horizon is aligned
 * with the view "rubis", i.e. the optical center of the gauge.
 *
 * @param self an AttitudeIndicator
 * @param value The degrees pitch value to compute the increment for.
 * @return The increment in pixels. Positive values mean the horizon is below
 * the optical center, negative values mean the horizon is above the optical
 * center.
 */
static int attitude_indicator_resolve_increment(AttitudeIndicator *self, float value)
{
    return generic_ruler_get_pixel_increment_for(GENERIC_RULER(&self->pitch_ruler), value)
           - generic_ruler_get_pixel_increment_for(GENERIC_RULER(&self->pitch_ruler), 0);
}

/**
 * @brief Internal helper function that implements BaseGaugeOps.update_state for
 * the 2D mode.
 *
 * Helps splitting off the code between 2D/3D modes.
 *
 * @param self an AttitudeIndicator
 * @param dt The time delta since last frame.
 *
 * @see attitude_indicator_update_state
 * @see base_gauge_update_state
 */
static void attitude_indicator_update_state_2d(AttitudeIndicator *self, Uint32 dt)
{
    SDL_Surface *ruler;
    SDL_Rect ruler_src;
    int y_offset;

    ruler = GENERIC_LAYER(&self->pitch_ruler)->canvas;
    y_offset = attitude_indicator_resolve_increment(self, self->pitch);

    int barrier = base_gauge_h(BASE_GAUGE(self))*0.02f;
    int max_offset = self->optical_center.y - barrier;
    int min_offset = base_gauge_h(BASE_GAUGE(self)) - self->optical_center.y + barrier;
    min_offset *= -1;

    int local_zero_y;

    int horizon2d_y = self->optical_center.y + (y_offset*-1); /*optical_center.y is also the y coordinate of the horizon at 0 deg pitch*/
    int ascent = horizon2d_y - self->pitch_window.y;

    pitch_ruler_get_window(&self->pitch_ruler, ascent, self->pitch_window.h, &self->state.ruler_rect, &local_zero_y);

    self->state.ruler_pivot = (SDL_Point){
        .x = GENERIC_RULER(&self->pitch_ruler)->core.spine_coord,
        .y = local_zero_y + y_offset
    };

    self->state.ball_pivot = (SDL_Point){
        .x = self->ball_center.x,
        .y = self->ball_center.y + clamp(y_offset, min_offset, max_offset)
    };
}

/**
 * @brief Internal helper function that implements BaseGaugeOps.update_state for
 * the 3D mode.
 *
 * Helps splitting off the code between 2D/3D modes.
 *
 * @param self an AttitudeIndicator
 * @param dt The time delta since last frame.
 *
 * @see attitude_indicator_update_state
 * @see base_gauge_update_state
 */
static void attitude_indicator_update_state_3d(AttitudeIndicator *self, Uint32 dt)
{
#if ENABLE_3D
    float horizon_y;
    int width;
    int height;

    width = base_gauge_w(BASE_GAUGE(self));
    height = base_gauge_h(BASE_GAUGE(self));


    horizon_y = self->optical_center.y + self->focal_y * tanf(deg2rad(self->pitch));

    self->state.npatches = 0;

    int tick_y, tick_x;

    /*first patch will be the horizon line*/
    attitude_indicator_atlas_get_horizon_line(&self->atlas, &self->state.atlas_patches[self->state.npatches].src, &tick_y);

    self->state.atlas_patches[self->state.npatches].pivot = (SDL_Point){
        .x = generic_layer_w(&self->atlas.atlas) * 0.5f,
        .y = self->optical_center.y - (horizon_y + tick_y)
    };
    self->state.npatches++;

    /*then horizon tick marks*/
    int heading_x = width * 0.5f;

    float first_bearing = deg2rad(self->heading) - atanf(heading_x * cosf(deg2rad(self->pitch)) / self->focal_x);
    float last_bearing = deg2rad(self->heading) + atanf(heading_x * cosf(deg2rad(self->pitch)) / self->focal_x);

    /*we need to round upwards for both negative and positive values*/
    /*TODO try integer div that would allow partial label drawing*/
    int first_mark = ceilf(rad2deg(first_bearing)/(HZ_PITCH_STEP*1.0f)) * HZ_PITCH_STEP;
    int last_mark = ceilf(rad2deg(last_bearing)/(HZ_PITCH_STEP*1.0f)) * HZ_PITCH_STEP;
    int ticks_x[MAX_HZ_TICKS]; //TODO: Explain why 16
    int angles[MAX_HZ_TICKS];
    int n_ticks = 0;

    for(int heading = first_mark - HZ_PITCH_STEP; heading <= last_mark; heading += HZ_PITCH_STEP, n_ticks++){
        float angle = deg2rad(heading - self->heading);
        int tick_offset = self->focal_x * tanf(angle) / cosf(deg2rad(self->pitch));
        int tick_x = heading_x + tick_offset;
        ticks_x[n_ticks] = tick_x;
        angles[n_ticks] = (heading + 360) % 360;

        attitude_indicator_atlas_get_horizon_tick(&self->atlas, angles[n_ticks], &self->state.atlas_patches[self->state.npatches].src, &tick_x);
        self->state.atlas_patches[self->state.npatches].pivot = (SDL_Point){
            .x = self->optical_center.x
                 - (ticks_x[n_ticks] - tick_x),
            .y = self->optical_center.y
                 - (horizon_y - self->state.atlas_patches[self->state.npatches].src.h)

        };

        self->state.npatches++;
        assert(self->state.npatches < MAX_ATLAS_PATCHES);
    }
#if DEBUG_EMPIRICAL_CONSTANTS
    printf("%s: n_ticks: %d\n", __FUNCTION__, n_ticks);
    printf("Intermediate npatches: %d vs max: %d\n", self->state.npatches, MAX_ATLAS_PATCHES);
#endif
    /*last, pitch ruler*/
    int bottom_limit = SDLExt_RectLastY(&self->pitch_window) + self->atlas.first_pitch_tick.h * 0.5f;
    int top_limit = self->pitch_window.y - self->atlas.first_pitch_tick.h * 0.5f;
    for(float angle = -PITCH_MAX; angle <= PITCH_MAX; angle += 2.5){
        int marking_y = round(self->optical_center.y - self->focal_y * tanf(deg2rad(angle - self->pitch)));
        if(marking_y > bottom_limit || marking_y < top_limit){
            continue;
        }
        attitude_indicator_atlas_get_pitch_tick(&self->atlas, angle, &self->state.atlas_patches[self->state.npatches].src, &tick_y, &tick_x);


        int marking_x = self->optical_center.x - tick_x;
        self->state.atlas_patches[self->state.npatches].pivot = (SDL_Point){
            .x = self->optical_center.x - marking_x,
            .y = self->optical_center.y - (marking_y - tick_y)
        };

        self->state.npatches++;
    }
#if DEBUG_EMPIRICAL_CONSTANTS
    printf("Final npatches: %d vs max: %d\n", self->state.npatches, MAX_ATLAS_PATCHES);
#endif
#endif //ENABLE_3D
}

/**
 * @brief Implement BaseGaugeOps.update_state. This function is not supposed to
 * be called directly by client code. It will be called automatically by the
 * BaseGauge infrastructure.
 *
 * @param self an AttitudeIndicator
 * @param dt The time delta since last frame.
 *
 * @see attitude_indicator_update_state_2d
 * @see attitude_indicator_update_state_3d
 * @see base_gauge_update_state
 */
static void attitude_indicator_update_state(AttitudeIndicator *self, Uint32 dt)
{
    BaseAnimation *animation;

    if(BASE_GAUGE(self)->nanimations > 0){
        animation = BASE_GAUGE(self)->animations[0];
        if(!animation->finished){
            BASE_GAUGE(self->rollslip)->dirty = true;
        }
    }

    return self->mode == AI_MODE_2D
           ? attitude_indicator_update_state_2d(self, dt)
           : attitude_indicator_update_state_3d(self, dt);
}

/**
 * @brief Implement BaseGaugeOps.render. This function is not supposed to be
 * called directly by client code. It will be called automatically by the
 * BaseGauge infrastructure.
 *
 * @param self an AttitudeIndicator
 * @param dt The time delta since last frame.
 * @param ctx The RenderContext to use for rendering.
 *
 * @see base_gauge_render
 */
static void attitude_indicator_render(AttitudeIndicator *self, Uint32 dt, RenderContext *ctx)
{
    if(self->mode == AI_MODE_2D){
        base_gauge_blit_rotated_layer(BASE_GAUGE(self), ctx,
            &self->ball, NULL,
            -self->roll, &self->state.ball_pivot,
            &self->optical_center, DST_TYPE_B
        );

        base_gauge_blit_rotated_layer(BASE_GAUGE(self), ctx,
            GENERIC_LAYER(&self->pitch_ruler), &self->state.ruler_rect,
            -self->roll, &self->state.ruler_pivot,
            &self->optical_center, DST_TYPE_B
        );

    }else{
#if ENABLE_3D
        for(int i = 0; i < self->state.npatches; i++){
            SDL_Rect *src = &self->state.atlas_patches[i].src;
            SDL_Point *pivot = &self->state.atlas_patches[i].pivot;
            base_gauge_blit_rotated_layer(BASE_GAUGE(self), ctx,
                &self->atlas.atlas, src,
                -self->roll, pivot,
                &self->optical_center, DST_TYPE_B
            );
        }
#endif //ENABLE_3D
    }
    base_gauge_blit_layer(BASE_GAUGE(self), ctx, &self->markers[MarkerLeft], NULL, &self->locations[MarkerLeft]);
    base_gauge_blit_layer(BASE_GAUGE(self), ctx, &self->markers[MarkerRight], NULL, &self->locations[MarkerRight]);
    base_gauge_blit_layer(BASE_GAUGE(self), ctx, &self->markers[MarkerCenter], NULL, &self->locations[MarkerCenter]);
}

/**
 * @brief Internal helper function that does the drawing of the horizon ball.
 *
 * @param self an AttitudeIndicator
 */
static void attitude_indicator_draw_ball(AttitudeIndicator *self)
{
    Uint32 *pixels;
    SDL_Surface *surface;
    int x, y;
    Uint32 white;
    Uint32 sky,sky_down;
    Uint32 earth;
    int pitch_extent;

    float dx = base_gauge_w(BASE_GAUGE(self)) - self->optical_center.x;
    float dy = base_gauge_h(BASE_GAUGE(self)) - self->optical_center.y;

    int ball_width = 2.0*hypotf(dx, dy);
    /* Total travel of the pitch ruler in a given direction (up or down)
     * plus a pixel allocation to account for the "lock" position, PITCH_LOCK
     * degrees past the maximum range.
     */
    pitch_extent = generic_layer_h(GENERIC_LAYER(&self->pitch_ruler))/2 +
                 -1 * attitude_indicator_resolve_increment(self, PITCH_LOCK);
    /* That space will be visble when rotating from the max pitch value.
     * We add pixels to match the radius of a circle self->optical_centered on the optical
     * self->optical_center having the ball width as radius.
     */
    pitch_extent += ball_width/2 - self->optical_center.y;

    int ball_height = base_gauge_h(BASE_GAUGE(self)) + 2*pitch_extent;

    generic_layer_init(&self->ball, ball_width, ball_height);

    surface = self->ball.canvas;
    SDL_LockSurface(surface);
    pixels = surface->pixels;

    white = SDL_UWHITE(surface);
    earth = SDL_MapRGB(surface->format, 0x58, 0x34, 0x0a);
    sky = SDL_MapRGB(surface->format, 0x00, 0x50, 0xff);
    sky_down = SDL_MapRGB(surface->format, 0x52, 0x6c, 0xd0);

    self->ball_center.y = self->optical_center.y + pitch_extent;
    self->ball_center.x = roundf(ball_width * 0.5f);

	int first_gradient = round(self->ball_center.y * 0.25); /*First gradiant from the centerline to 25% up*/
	int first_gradiant_stop = self->ball_center.y - first_gradient;
	Uint32 color;

    /*Draw the sky*/
    for(y = self->ball_center.y; y >= 0; y--){
		if(y  > first_gradiant_stop){
			float progress;
			progress = range_progressf(y, self->ball_center.y, first_gradiant_stop);

			color = SDLExt_InterpolateColor(surface->format, sky_down, sky, progress);
		}else{
			color = sky;
		}
        for(int x = 0; x < surface->w; x++){
	        pixels[y * surface->w + x] = color;
        }
    }

    /*Draw a white center line*/
	y = self->ball_center.y;
    for(x = 0; x < surface->w; x++){
        pixels[y * surface->w + x] = white;
    }

    /*Draw the earth*/
    int start = y +1;
    for(y = start; y < surface->h; y++){
        for(int x = 0; x < surface->w; x++){
//            pixels[y * surface->w + x] = interpolate_color(surface->format, white, earth, y, start, surface->h-1);
            pixels[y * surface->w + x] = earth;
        }
    }
    SDL_UnlockSurface(surface);
    generic_layer_build_texture(&self->ball);
#if USE_SDL_GPU
    GPU_SetSnapMode(self->ball.texture, GPU_SNAP_NONE);
#endif
}

/**
 * @brief Internal helper function that draws the center marker
 * (inverted V shape).
 *
 * @param self an AttitudeIndicator
 */
static void attitude_indicator_draw_center_marker(AttitudeIndicator *self)
{
    SDL_Surface *canvas;
    int width = nearest_oddf(0.23f*base_gauge_w(BASE_GAUGE(self))); /*We need a center pixel*/
    int height = roundf(0.04*base_gauge_h(BASE_GAUGE(self)));

    int base_width = roundf(0.053*base_gauge_w(BASE_GAUGE(self)));
    int midpoint = width / 2;

    generic_layer_init(&self->markers[MarkerCenter], width, height);

    canvas = self->markers[MarkerCenter].canvas;
    /*left triangle border*/
    view_draw_line(canvas, 0, height - 1, midpoint, 0, &(SDL_BLACK));
    view_draw_line(canvas, 0 + base_width, height - 1, midpoint, 0, &(SDL_BLACK));

    /*right triangle border*/
    view_draw_line(canvas, (width-1) - base_width, height - 1, midpoint, 0, &(SDL_BLACK));
    view_draw_line(canvas, width-1, height - 1, midpoint, 0, &(SDL_BLACK));

    SDL_LockSurface(canvas);

    /*paint inside the first triangle*/
    Uint32 *pixels = canvas->pixels;
    Uint32 black = SDL_UBLACK(canvas);

    SDL_Color yellow1_dim = {.r = 0xda, .g = 0xbd, .b = 0x30};
    SDL_Color yellow1_bright = {.r = 0xfb, .g = 0xea, .b = 0x41};
    SDL_Color yellow2_bright = {.r = 0xa3, .g = 0x97, .b = 0x00};
    SDL_Color yellow2_dim = {.r = 0x7c, .g = 0x6b, .b = 0x07};

    int starts[2] = {0, midpoint};
    for(int y = height - 1; y >= 0; y--){
        for(int i = 0, x; i < 2; i++){
            int firstx, lastx, midx;

            /*find the triangle left edge first pixel*/
            for(x = starts[i]; x < width && pixels[y * canvas->w + x] != black; x++);
            if(x == width) continue;

            /*advance to the first pixel inside the triangle*/
            for(; x < width && pixels[y * canvas->w + x] == black; x++);
            if(x == width) continue;
            firstx = x;

            /*find the triangle right edge first pixel*/
            for(; x < width && pixels[y * canvas->w + x] != black; x++);
            if(x == width || (i < 1 && x >= midpoint)) continue; /*going past midpoint is outside of the triangle*/
            lastx = x - 1;

            midx = roundf((firstx + lastx) / 2.0f);
            for(x = firstx; x <= lastx; x++){
                Uint32 color;
                if(i == 0){
                    color = (x <= midx)
                                 ? SDLExt_ColorGradient(canvas->format, yellow1_dim, yellow1_bright, (float)(x-firstx) / (float)(midx-firstx))
                                 : SDLExt_ColorGradient(canvas->format, yellow2_bright, yellow2_dim, (float)(x - midx) / (float)(lastx-midx));
                }else{
                    color = (x >= midx)
                                 ? SDLExt_ColorGradient(canvas->format, yellow1_bright, yellow1_dim, (float)(x - midx) / (float)(lastx-midx))
                                 : SDLExt_ColorGradient(canvas->format, yellow2_dim, yellow2_bright, (float)(x-firstx) / (float)(midx-firstx));
                }

                if(y == height - 1 || firstx == lastx){
                    pixels[y * canvas->w + x] = black;
                }else if ( i == 0) {
                    pixels[y * canvas->w + x] = color;
                }else{ // i == 1
                    pixels[y * canvas->w + x] = color;
                }
            }
        }
    }
    SDL_UnlockSurface(canvas);
}

/**
 * @brief Internal helper function that draws left and right side markers
 * (arrow shape).
 *
 * @param self an AttitudeIndicator
 * @param type The type of marker to draw: MarkerLeft or MarkerRight.
 */
static void attitude_indicator_draw_side_marker(AttitudeIndicator *self, ElementType type)
{
    SDL_Surface *canvas;
#if 1
    int width = roundf(0.045f*base_gauge_w(BASE_GAUGE(self)));
    int height = nearest_oddf(0.012*base_gauge_h(BASE_GAUGE(self)));
#else
    int width = 24;
    int height = 7;
#endif

    int midpoint = height / 2;

    int nose_height = roundf(1/3.0f * height);
    int nose_first_y = 0 + nose_height;
    int nose_last_y = (height - 1) - nose_height;

    generic_layer_init(&self->markers[type], width, height);
    canvas = self->markers[type].canvas;

    SDL_LockSurface(canvas);
    Uint32 *pixels = canvas->pixels;
    Uint32 black = SDL_UBLACK(canvas);
    Uint32 yellow1 = SDL_MapRGB(canvas->format, 0xff, 0xff, 0x00);
    Uint32 yellow2 = SDL_MapRGB(canvas->format, 0x83, 0x81, 0x00);
    Uint32 yellow3 = SDL_MapRGB(canvas->format, 0xc3, 0xc3, 0x17);

    SDL_Color yellow1_start = {.r = 0xda, .g = 0xbd, .b = 0x30};
    SDL_Color yellow1_end = {.r = 0xfb, .g = 0xea, .b = 0x41};
    SDL_Color yellow2_start = {.r = 0xa3, .g = 0x97, .b = 0x00};
    SDL_Color yellow2_end = {.r = 0x7c, .g = 0x6b, .b = 0x07};

    /*Nose height will also be the number of slope rows*/
    int lastx = (type == MarkerLeft) ? (width-1) - nose_height : width - 1;
    int firstx = (type == MarkerLeft) ? 0 : nose_height;

    for(int x = firstx; x <= lastx; x++){
        pixels[0 * canvas->w + x] = black;
    }
    for(int x = firstx; x <= lastx; x++){
        pixels[(height-1) * canvas->w + x] = black;
    }

    for(int y = 1; y < height-1; y++){
        if(y >= nose_first_y && y <= nose_last_y){
                lastx = width - 1;
                firstx = 0;
        }else{
            if(y < nose_first_y){
                if(type == MarkerLeft)
                    lastx++;
                else
                    firstx--;
            }else{
                if(type == MarkerLeft)
                    lastx--;
                else
                    firstx++;
            }
        }

        pixels[y * canvas->w + firstx] = black;
        Uint32 color = (y <= midpoint)
                     ? SDLExt_ColorGradient(canvas->format, yellow1_start, yellow1_end, (float)y / (float)midpoint)
                     : SDLExt_ColorGradient(canvas->format, yellow2_start, yellow2_end, (float)(y - midpoint) / (float)(height - 1 - midpoint - 1));
        for(int x = firstx+1; x < lastx; x++){
            pixels[y * canvas->w + x] = color;
        }
        pixels[y * canvas->w + lastx] = black;
    }

    SDL_UnlockSurface(canvas);
}
