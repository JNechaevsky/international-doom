//
// Copyright(C) 2026 Polina "Aura" N.
// Copyright(C) 2026 Julia Nechaevskaya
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
//  Threaded rasterization of the software renderer. The wall, sky and plane
//  passes only record their per-column and per-span parameters; the pixels
//  are filled afterwards, column tile by column tile, on SDL threads.
//  The same pool also runs masked mid-texture and sprite columns and wide
//  2D patches, split into column ranges with I_ThreadsRunRange().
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

// A recorded command applied to a range of columns [x1, x2].
// Column commands ignore the range and use their own parameters.
typedef void (*i_drawapply_t)(const i_drawcmd_t *cmd, int x1, int x2);

extern void I_ThreadsBegin (const int width);
extern void I_ThreadsAddColumn (const i_drawcmd_t *const cmd);
extern void I_ThreadsAddSpan (const i_drawcmd_t *const cmd);
extern void I_ThreadsReplay (const i_drawapply_t apply);

typedef void (*i_threadsrange_t)(void *userdata, int start, int end);
extern void I_ThreadsRunRange (const int count, const int chunk, i_threadsrange_t fn, void *userdata);

// Number of threads the pool will use, the main thread included.
extern int I_ThreadsNumThreads (void);
