//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 2000, 2005-2014 Simon Howard
// Copyright(C) 2019 Fabian Greffrath
// Copyright(C) 2025-2026 Julia Nechaevskaya
// Copyright(C) 2025-2026 Polina "Aura" N.
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	[crispy] add support for SMMU swirling flats
//

// [crispy] adapted from smmu/r_ripple.c, by Simon Howard

#include <stdlib.h>
#include "tables.h"
#include "i_system.h"
#include "w_wad.h"
#include "z_zone.h"
#include "doomdef.h"
#include "r_local.h"
#include "i_threads.h"
#include "id_vars.h"


// swirl factors
#define SWIRLFACTOR  (FINEANGLES / 64)  // [PN] Defines the number of waves per 64 units.
#define SWIRLFACTOR2 (FINEANGLES / 32)  // [PN] Defines the number of waves per 32 units.

#define SEQUENCE 256                    // [PN] Number of frames in the distortion sequence.
#define FLATSIZE (64 * 64)              // [PN] Flat texture size (64x64 pixels).

#define AMP 2                           // [PN] Amplitude for the primary distortion.
#define AMP2 2                          // [PN] Amplitude for the secondary distortion.
#define SPEED 32                        // [PN] Speed of the wave distortion.

// [PN] Swirl animation precision: 1/256 of a fine angle unit and of a game tic.
#define SWIRL_SCALE 256

// [PN] Wrapped source coordinate mask for one 64x64 flat in 16.16 fixed.
#define SWIRL_WRAP_MASK ((64 << FRACBITS) - 1)

static inline int R_SwirlSine (const int angle)
{
    return finesine[(angle & (FINEMASK * SWIRL_SCALE)) >> 8];
}

static inline int R_SwirlCosine (const int angle)
{
    return finecosine[(angle & (FINEMASK * SWIRL_SCALE)) >> 8];
}

// [PN] Builders fill the source coordinates (16.16 fixed, wrapped) of every texel.

// Classic SMMU swirling effect.
static void R_SwirlOffsets (const int time, int *const sx, int *const sy)
{
    const int speed5 = time * (SPEED * 5);
    const int speed4 = time * (SPEED * 4);

    for (int y = 0; y < 64; y++)
    {
        for (int x = 0; x < 64; x++)
        {
            const int sin1 = y * SWIRLFACTOR * SWIRL_SCALE + speed5 + 900 * SWIRL_SCALE;
            const int sin2 = x * SWIRLFACTOR2 * SWIRL_SCALE + speed4 + 300 * SWIRL_SCALE;
            const int sin3 = x * SWIRLFACTOR * SWIRL_SCALE + speed5 + 900 * SWIRL_SCALE;
            const int sin4 = y * SWIRLFACTOR2 * SWIRL_SCALE + speed4 + 300 * SWIRL_SCALE;

            const int dx = R_SwirlSine(sin1) * AMP + R_SwirlSine(sin2) * AMP2;
            const int dy = R_SwirlSine(sin3) * AMP + R_SwirlSine(sin4) * AMP2;

            const int idx = (y << 6) + x;
            sx[idx] = (((x + 128) << FRACBITS) + dx) & SWIRL_WRAP_MASK;
            sy[idx] = (((y + 128) << FRACBITS) + dy) & SWIRL_WRAP_MASK;
        }
    }
}

// Warping effect 1, more uniform. Used for slime and blood.
static void R_Warp1Offsets (const int time, int *const sx, int *const sy)
{
    const int phase_scale = time * (SPEED * FINEANGLES / SEQUENCE / 8);
    const int phase_scale_half = time * (SPEED * FINEANGLES / SEQUENCE / 16);

    for (int y = 0; y < 64; y++)
    {
        for (int x = 0; x < 64; x++)
        {
            const int u = R_SwirlSine(y * SWIRLFACTOR * SWIRL_SCALE + phase_scale) * 3;
            const int v = R_SwirlSine(x * SWIRLFACTOR2 * SWIRL_SCALE + phase_scale_half) * 3;

            const int idx = (y << 6) + x;
            sx[idx] = ((x << FRACBITS) + u) & SWIRL_WRAP_MASK;
            sy[idx] = ((y << FRACBITS) + v) & SWIRL_WRAP_MASK;
        }
    }
}

// Warping effect 2. Used for lava.
// [PN] Quake-style warping: three travelling diagonal waves per axis. Spatial
// frequencies are multiples of 128 so the field tiles over 64 texels, and time
// rates are multiples of 32 so 256 tics (SEQUENCE) wrap without a jump.
static void R_Warp2Offsets (const int time, int *const sx, int *const sy)
{
    const int t1 = time * 32;
    const int t2 = time * 64;
    const int t3 = time * 96;

    for (int y = 0; y < 64; y++)
    {
        for (int x = 0; x < 64; x++)
        {
            // [PN] Amplitudes: 2.4 / 1.6 / 1.6 texels (calmer than water).
            const int dx = (R_SwirlSine(x * 128 * SWIRL_SCALE + y * 128 * SWIRL_SCALE + t1) * 12
                          + R_SwirlSine(x * 256 * SWIRL_SCALE - y * 128 * SWIRL_SCALE + t2) * 8
                          + R_SwirlSine(x * 128 * SWIRL_SCALE - y * 256 * SWIRL_SCALE + t3) * 8) / 5;
            const int dy = (R_SwirlSine(y * 128 * SWIRL_SCALE - x * 128 * SWIRL_SCALE + t1) * 12
                          + R_SwirlSine(x * 128 * SWIRL_SCALE + y * 256 * SWIRL_SCALE + t2) * 8
                          + R_SwirlSine(x * 256 * SWIRL_SCALE + y * 128 * SWIRL_SCALE + t3) * 8) / 5;

            const int idx = (y << 6) + x;
            sx[idx] = ((x << FRACBITS) + dx) & SWIRL_WRAP_MASK;
            sy[idx] = ((y << FRACBITS) + dy) & SWIRL_WRAP_MASK;
        }
    }
}

// Warping effect 3, weak diagonal effect. Used for sludge.
static void R_Warp3Offsets (const int time, int *const sx, int *const sy)
{
    const int speed_term = time * (SPEED << 1);

    for (int y = 0; y < 64; y++)
    {
        for (int x = 0; x < 64; x++)
        {
            const int wave = (x + y) * SWIRLFACTOR * SWIRL_SCALE + speed_term;
            const int dx = R_SwirlSine(wave) * AMP;
            const int dy = R_SwirlCosine(wave) * AMP2;

            const int idx = (y << 6) + x;
            sx[idx] = ((x << FRACBITS) + dx) & SWIRL_WRAP_MASK;
            sy[idx] = ((y << FRACBITS) + dy) & SWIRL_WRAP_MASK;
        }
    }
}

// [PN] Nearest-texel sampling: the distortion only moves texels, the colour
// of every pixel is left completely untouched.
static inline byte R_SwirlSample (const byte *const flat, const int sx, const int sy)
{
    const int x = ((sx + (1 << (FRACBITS - 1))) >> FRACBITS) & 63;
    const int y = ((sy + (1 << (FRACBITS - 1))) >> FRACBITS) & 63;

    return flat[(y << 6) + x];
}

// -----------------------------------------------------------------------------
// [PN] Precomputed sub-tic animation tables.
//
// Every flat is baked into SWIRL_SUBFRAMES images per game tic, so rendering
// only picks a ready 64x64 image and does no maths per frame. Tables are built
// in parallel at program start (see R_PrecomputeSwirlFlat).
// -----------------------------------------------------------------------------

#define SWIRL_SUBFRAMES 16

#define SWIRL_STATES (SEQUENCE * SWIRL_SUBFRAMES)

typedef void (*swirl_build_t)(int time, int *sx, int *sy);

typedef struct
{
    int   flatnum;
    byte *table;                        // [SWIRL_STATES][FLATSIZE]
} swirl_table_t;

typedef struct
{
    swirl_table_t *flats;
    int            numflats;
} swirl_effect_t;

typedef struct
{
    byte         *table;
    const byte   *normalflat;
    swirl_build_t build;
} swirl_build_job_t;

static void R_BuildSwirlTable (void *const userdata, const int first, const int last)
{
    const swirl_build_job_t *const job = (const swirl_build_job_t *)userdata;
    int sx[FLATSIZE], sy[FLATSIZE];

    for (int state = first; state < last; state++)
    {
        // Time in 1/256 tic units: midpoint of the state's sub-tic slot.
        const int time = state * (256 / SWIRL_SUBFRAMES) + (128 / SWIRL_SUBFRAMES);

        job->build(time, sx, sy);

        byte *const out = job->table + (size_t)state * FLATSIZE;
        for (int i = 0; i < FLATSIZE; i++)
            out[i] = R_SwirlSample(job->normalflat, sx[i], sy[i]);
    }
}

// [PN] Current state index: level time plus the fractional tic time.
// The fractional value keeps its last setting while the game is paused, so
// the liquid stands still instead of jumping.
static inline int R_SwirlState (void)
{
    static fixed_t frac = 0;

    if (vid_uncapped_fps && realleveltime > oldleveltime)
        frac = fractionaltic;

    return (leveltime & (SEQUENCE - 1)) * SWIRL_SUBFRAMES + (frac >> 12);
}

static byte *R_SwirlTable (swirl_effect_t *const effect, const int flatnum,
                           const swirl_build_t build)
{
    for (int i = 0; i < effect->numflats; i++)
    {
        if (effect->flats[i].flatnum == flatnum)
            return effect->flats[i].table + R_SwirlState() * FLATSIZE;
    }

    const byte *const normalflat = (const byte *)W_CacheLumpNumAsRaw(flatnum, PU_STATIC);

    effect->flats = I_Realloc(effect->flats, (effect->numflats + 1) * sizeof(*effect->flats));
    swirl_table_t *const entry = &effect->flats[effect->numflats++];
    entry->flatnum = flatnum;
    entry->table = malloc((size_t)SWIRL_STATES * FLATSIZE);

    swirl_build_job_t job = { entry->table, normalflat, build };
    I_ThreadsRunRange(SWIRL_STATES, 128, R_BuildSwirlTable, &job);

    W_ReleaseLumpNum(flatnum);

    return entry->table + R_SwirlState() * FLATSIZE;
}

static swirl_effect_t swirl_effects[4];

byte *R_SwirlingFlat (int flatnum)
{
    return R_SwirlTable(&swirl_effects[0], flatnum, R_SwirlOffsets);
}

byte *R_WarpingFlat1 (int flatnum)
{
    return R_SwirlTable(&swirl_effects[1], flatnum, R_Warp1Offsets);
}

byte *R_WarpingFlat2 (int flatnum)
{
    return R_SwirlTable(&swirl_effects[2], flatnum, R_Warp2Offsets);
}

byte *R_WarpingFlat3 (int flatnum)
{
    return R_SwirlTable(&swirl_effects[3], flatnum, R_Warp3Offsets);
}

// [PN] Precompute the animation table of one swirling flat up-front.
void R_PrecomputeSwirlFlat (const int flatnum, const int effect)
{
    switch (effect)
    {
        case 1: R_SwirlTable(&swirl_effects[0], flatnum, R_SwirlOffsets); break;
        case 2: R_SwirlTable(&swirl_effects[1], flatnum, R_Warp1Offsets); break;
        case 3: R_SwirlTable(&swirl_effects[2], flatnum, R_Warp2Offsets); break;
        case 4: R_SwirlTable(&swirl_effects[3], flatnum, R_Warp3Offsets); break;
        default: break;
    }
}
