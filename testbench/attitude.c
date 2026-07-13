/*
 * SPDX-FileCopyrightText: 2021 Samuel Cuella <samuel.cuella@gmail.com>
 *
 * This file is part of SoFIS - an open source EFIS
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdbool.h>

#include <SDL2/SDL.h>
#include <SDL_gpu.h>

#include "base-gauge.h"
#include "data-source.h"

#include "mock-data-source.h"
#include "resource-manager.h"
#include "attitude-indicator.h"
#include "sdl-colors.h"

#ifndef SCREEN_WIDTH
#define SCREEN_WIDTH 640
#endif

#if SCREEN_WIDTH == 640
#define SCREEN_HEIGHT 480
#elif SCREEN_WIDTH == 800
#define SCREEN_HEIGHT 600
#elif SCREEN_WIDTH == 1024
#define SCREEN_HEIGHT 768
#endif


//#define SCREEN_WIDTH 800
//#define SCREEN_HEIGHT 480


AttitudeIndicator *ai = NULL;

//float pitch = 2.19;
float pitch = 0.0;
float roll = 0.0;
float heading = 0.0;

#define PITCH_INC 1;
#define ROLL_INC 1;
#define HEADING_INC 1.0f;


/*Return true to quit the app*/
bool handle_keyboard(SDL_KeyboardEvent *event, Uint32 elapsed)
{

    if(event->state != SDL_PRESSED) return false;
    switch(event->keysym.sym){
        case SDLK_ESCAPE:
            return true;
            break;
        case SDLK_PAGEDOWN:
                pitch -= PITCH_INC;
            attitude_indicator_set_pitch(ai, pitch, true);
            break;
        case SDLK_PAGEUP:
                pitch += PITCH_INC;
            attitude_indicator_set_pitch(ai, pitch, true);
            break;
        case SDLK_LEFT:
            roll -= ROLL_INC;
            attitude_indicator_set_roll(ai, roll, true);
            break;
        case SDLK_RIGHT:
            roll += ROLL_INC;
            attitude_indicator_set_roll(ai, roll, true);
            break;
        case SDLK_KP_PLUS:
            heading += HEADING_INC;
            heading = fmodf((heading + 360.0),360.0);
            attitude_indicator_set_heading(ai, heading);
            break;
        case SDLK_KP_MINUS:
            heading -= HEADING_INC;
            heading = fmodf((heading + 360.0),360.0);
            attitude_indicator_set_heading(ai, heading);
            break;
        case SDLK_m:
            if(ai->mode == AI_MODE_2D){
                attitude_indicator_set_mode(ai, AI_MODE_3D);
            }else{
                attitude_indicator_set_mode(ai, AI_MODE_2D);
            }
            break;
        case SDLK_SPACE:
            printf("Roll: %f, Pitch: %f, Heading: %f\n", roll, pitch, heading);
            break;
        default:
            break;
    }

    return false;
}

/*Return true to quit the app*/
bool handle_events(Uint32 elapsed)
{
    SDL_Event event;

    while(SDL_PollEvent(&event) == 1){
        switch(event.type){
            case SDL_QUIT:
                return true;
                break;
        case SDL_WINDOWEVENT:
            if(event.window.event == SDL_WINDOWEVENT_CLOSE)
                return true;
            break;
            case SDL_KEYUP:
            case SDL_KEYDOWN:
                return handle_keyboard(&(event.key), elapsed);
                break;
        }
    }
    return false;
}



int main(int argc, char **argv)
{
    bool done;
    int i;
    float oldv[5] = {0,0,0,0,0};
    RenderTarget rtarget;

#if USE_SDL_GPU
    GPU_Target* gpu_screen = NULL;

	GPU_SetRequiredFeatures(GPU_FEATURE_BASIC_SHADERS);
	gpu_screen = GPU_InitRenderer(GPU_RENDERER_OPENGL_2, SCREEN_WIDTH, SCREEN_HEIGHT, GPU_DEFAULT_INIT_FLAGS);
	if(gpu_screen == NULL){
        GPU_LogError("Initialization Error: Could not create a renderer with proper feature support for this demo.\n");
		return 1;
    }
    rtarget.target = gpu_screen;
#else
    SDL_Window* window = NULL;
    SDL_Surface* screenSurface = NULL;

    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        return 1;
    }
//    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
//    SDL_SetHintWithPriority(SDL_HINT_RENDER_SCALE_QUALITY, "0", SDL_HINT_OVERRIDE);

    window = SDL_CreateWindow(
                "hello_sdl2",
                SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                SCREEN_WIDTH, SCREEN_HEIGHT,
                SDL_WINDOW_SHOWN
                );
    if (window == NULL) {
        fprintf(stderr, "could not create window: %s\n", SDL_GetError());
        return 1;
    }

    screenSurface = SDL_GetWindowSurface(window);
    if(!screenSurface){
        printf("Error: %s\n",SDL_GetError());
        exit(-1);
    }
    rtarget.surface = screenSurface;
#endif
    data_source_set((DataSource*)mock_data_source_new());

    double mtx[4][4];
    mtx[0][0] = 1.2990381717681885;
    mtx[1][1] = 1.732050895690918;
    mtx[2][0] = 0;
    mtx[2][1] = -0.25;

    ai = attitude_indicator_new(SCREEN_WIDTH,SCREEN_HEIGHT, -0.25f);
    attitude_indicator_set_pitch(ai, pitch, true);
    attitude_indicator_set_roll(ai, roll, true);
    attitude_indicator_set_projection_matrix(ai, mtx);

    SDL_Rect whole = {0,0,SCREEN_WIDTH,SCREEN_HEIGHT};

#if USE_SDL_GPU
    GPU_ClearRGB(gpu_screen, 0x11, 0x56, 0xFF);
#else
    SDL_FillRect(screenSurface, NULL, SDL_UFBLUE(screenSurface));
#endif

    done = false;
    Uint32 ticks;
    Uint32 last_ticks = 0;
    Uint32 elapsed = 0;
    Uint32 acc = 0;
    i = 3;
    do{
        ticks = SDL_GetTicks();
        elapsed = ticks - last_ticks;
        acc += elapsed;

        done = handle_events(elapsed);

        /* Not having this in the loop breaks ladder-gauge display
         * TODO: Check why and fix
         * */
#if USE_SDL_GPU
        GPU_ClearRGB(gpu_screen, 0x11, 0x56, 0xFF);
#else
        SDL_FillRect(screenSurface, NULL, SDL_UFBLUE(screenSurface));
#endif

        base_gauge_render(BASE_GAUGE(ai), elapsed, &(RenderContext){rtarget, &whole, NULL});

#if USE_SDL_GPU
		GPU_Flip(gpu_screen);
#else
        SDL_UpdateWindowSurface(window);
#endif
#if 1
        if(elapsed < 200){
            SDL_Delay(200 - elapsed);
        }
#endif
        if(acc >= 10000){
            /*if(ANIMATED_GAUGE(ai)->value != oldv[3]){*/
                /*printf("Attitude pitch: %0.2f\n",ANIMATED_GAUGE(ai)->value);*/
                /*oldv[3] = ANIMATED_GAUGE(ai)->value;*/
            /*}*/
#if 0
            if(ai->rollslip->super.value != oldv[4]){
                printf("Attitude roll: %0.2f\n", ai->rollslip->super.value);
                oldv[4] = ai->rollslip->super.value;
            }
#endif

            acc = 0;
        }

        last_ticks = ticks;
    }while(!done);

    base_gauge_free(BASE_GAUGE(ai));
    resource_manager_shutdown();
    data_source_free(data_source_get_instance());
#if USE_SDL_GPU
	GPU_Quit();
#else
    SDL_DestroyWindow(window);
    SDL_Quit();
#endif
    return 0;

}

