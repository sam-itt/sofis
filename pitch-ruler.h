/*
 * SPDX-FileCopyrightText: 2026 Samuel Cuella <samuel.cuella@gmail.com>
 *
 * This file is part of SoFIS - an open source EFIS
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef PITCH_RULER_H
#define PITCH_RULER_H

#include "generic-ruler.h"

typedef struct{
    GenericRuler super;
	int size;
    int zero_y;
}PitchRuler;

PitchRuler *pitch_ruler_new(int max, int unit_px, int unit_width, PCF_Font *font, SDL_Color color);
PitchRuler *pitch_ruler_init(PitchRuler *self, int max, int unit_px, int unit_width,  PCF_Font *font, SDL_Color color);

void *pitch_ruler_dispose(PitchRuler *self);
void *pitch_ruler_free(PitchRuler *self);

void pitch_ruler_get_window(PitchRuler *self, int ascent, int window_height, SDL_Rect *window, int *zero_y);
#endif /* PITCH_RULER_H */
