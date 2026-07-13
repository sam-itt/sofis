/*
 * SPDX-FileCopyrightText: 2021-2026 Samuel Cuella <samuel.cuella@gmail.com>
 *
 * This file is part of SoFIS - an open source EFIS
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef ATTITUDE_INDICATOR_H
#define ATTITUDE_INDICATOR_H
#include <stdint.h>

#include "base-gauge.h"
#include "generic-layer.h"
#include "attitude-indicator-atlas.h"
#include "pitch-ruler.h"
#include "roll-slip-gauge.h"

/* Empirical value from an observation of about 15 used */
#define MAX_ATLAS_PATCHES 20

typedef enum{
    MarkerLeft,
    MarkerRight,
    MarkerCenter,
    RollSlip,
    NMarkers
}ElementType;

typedef enum{
    AI_ROLL_ANIMATION,
    AI_PITCH_ANIMATION,
    N_AI_ANIMATIONS
}AIttitudeIndicatorAnimation;

typedef enum{
    AI_MODE_2D = 0,
    AI_MODE_3D
}AttitudeIndicatorDisplayMode;

typedef struct{
    SDL_Rect src; /*src area in the atlas texture, in atlas coordinates*/
    SDL_Point pivot; /*rotation center in src(atlas) coordinates*/
}AttitudeIndicatorAtlasPatch;

typedef struct{
    SDL_Point ball_pivot;
    SDL_Point ruler_pivot;
    SDL_Rect ruler_rect;
#if ENABLE_3D
    AttitudeIndicatorAtlasPatch atlas_patches[MAX_ATLAS_PATCHES];
    int npatches;
#endif
}AttitudeIndicatorState;

typedef struct{
    BaseGauge super;
    SDL_Point optical_center;
    float obliqueness_2d;

    float roll;
    float pitch;
    float heading;

    AttitudeIndicatorDisplayMode mode;

    GenericLayer markers[3]; //left, right, center
    SDL_Rect locations[NMarkers];

    SDL_Rect pitch_window;
    PitchRuler pitch_ruler;

    GenericLayer ball;
    SDL_Point ball_center;

#if ENABLE_3D
    float focal_x;
    float focal_y;

    float center_x;
    float center_y;

    float horizon_y;

    AttitudeIndicatorAtlas atlas;
#endif
	RollSlipGauge *rollslip;

    AttitudeIndicatorState state;
}AttitudeIndicator;


AttitudeIndicator *attitude_indicator_new(int width, int height, float obliqueness);
AttitudeIndicator *attitude_indicator_init(AttitudeIndicator *self, int width, int height, float obliqueness);

bool attitude_indicator_set_projection_matrix(AttitudeIndicator *self, double matrix[4][4]);
bool attitude_indicator_set_mode(AttitudeIndicator *self, AttitudeIndicatorDisplayMode mode);

bool attitude_indicator_set_roll(AttitudeIndicator *self, float value, bool animated);
bool attitude_indicator_set_pitch(AttitudeIndicator *self, float value, bool animated);
bool attitude_indicator_set_heading(AttitudeIndicator *self, float value);

#endif /* ATTITUDE_INDICATOR_H */
