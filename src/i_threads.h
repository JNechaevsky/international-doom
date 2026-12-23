//
// Copyright(C) 2026-2027 Polina "Aura" N.
// Copyright(C) 2026-207 Julia Nechaevskaya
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
//  Worker pool for column-slab rendering and 2D drawing. Wide patches,
//  scaled blocks, flats, masked/sprite columns and slab tasks are split
//  into column ranges with I_ThreadsRunRange().
//

#pragma once

#include "doomtype.h"
#include "m_fixed.h"

// A recorded draw operation.
//  Column command: x1 is the screen column, y..x2 the vertical range.
//  Span command:    y is the screen row, x1..x2 the horizontal range.

typedef enum
{
    I_DRAW_COLUMN,
    I_DRAW_SPAN
} i_drawkind_t;

typedef struct
{
    void (*func)(void);         // column or span drawer

    int kind;                   // i_drawkind_t
    int x1;
    int x2;
    int y;

    const byte *source;
    const pixel_t *colormap0;
    const pixel_t *colormap1;
    const byte *brightmap;
    const byte *translation;    // column command

    fixed_t iscale;             // column command
    fixed_t texturemid;         // column command
    int texheight;              // column command

    fixed_t xfrac;              // span command
    fixed_t yfrac;              // span command
    fixed_t xstep;              // span command
    fixed_t ystep;              // span command
} i_drawcmd_t;

typedef void (*i_threadsrange_t)(void *userdata, int start, int end);
// [PN] Barrier for a multi-threaded range pass: all `count` tasks must participate.
extern void I_ThreadsBarrier (const int count);
extern void I_ThreadsRunRange (const int count, const int chunk, i_threadsrange_t fn, void *userdata);

// Number of threads the pool will use, the main thread included.
extern int I_ThreadsNumThreads (void);

// -----------------------------------------------------------------------------
// [PN] Shared slab helpers.
//
// Column-slab rendering is used by all three games. The engine-independent
// parts live in i_threads.c: slab contexts, env/K policy and adaptive load
// balancing.
// -----------------------------------------------------------------------------

#define I_SLAB_MAX 16

typedef struct
{
    int      startcol;
    int      endcol;
    uint64_t time_us;
} i_slabctx_t;

typedef struct
{
    int    bounds[I_SLAB_MAX + 1];
    double work[I_SLAB_MAX];
    int    k;
    int    width;
} i_slabbalance_t;

extern int     I_SlabEnvK (void);
extern int     I_SlabChooseK (const int viewwidth);
extern void    I_SlabBalanceInit (i_slabbalance_t *const balance, const int width, const int k);
extern void    I_SlabBalanceNext (i_slabbalance_t *const balance,
                                  const i_slabctx_t *const ctx);
