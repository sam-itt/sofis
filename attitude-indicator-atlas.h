#ifndef ATTITUDE_INDICATOR_ATLAS_H
#define ATTITUDE_INDICATOR_ATLAS_H

#include "generic-layer.h"
#include "resource-manager.h"

typedef struct{
    GenericLayer atlas;

    SDL_Rect first_horizon_tick;
    int horizon_tick_offset;
    int horizon_tick_step;

    int horizon_y;
    int horizon_line_offset;

    SDL_Rect first_pitch_tick;
    SDL_Rect pitch_fifth_tick;
    SDL_Rect pitch_twofifth_tick;
    int pitch_tick_y_offset;

    int pitch_max;
}AttitudeIndicatorAtlas;

AttitudeIndicatorAtlas *attitude_indicator_atlas_init(AttitudeIndicatorAtlas *self, FontResource font,
                                                      int horizon_length, int horizon_tick_step,
                                                      int horizon_tick_height, int horizon_tick_margin,
                                                      int pitch_max, int pitch_unit_length, int pitch_margin);
void *attitude_indicator_atlas_dispose(AttitudeIndicatorAtlas *self);

bool attitude_indicator_atlas_get_horizon_tick(AttitudeIndicatorAtlas *self, int angle, SDL_Rect *rect, int *tick_x);
void attitude_indicator_atlas_get_horizon_line(AttitudeIndicatorAtlas *self, SDL_Rect *rect, int *tick_y);
bool attitude_indicator_atlas_get_pitch_tick(AttitudeIndicatorAtlas *self, float pitch, SDL_Rect *rect, int *tick_y, int *center_x);
#endif /* ATTITUDE_INDICATOR_ATLAS_H */
