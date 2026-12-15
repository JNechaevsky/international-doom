//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 1993-2008 Raven Software
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2016-2026 Julia Nechaevskaya
// Copyright(C) 2024-2026 Polina "Aura" N.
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


#include <stdlib.h>
#include "doomdef.h"
#include "deh_str.h"
#include "r_local.h"
#include "i_system.h"
#include "i_video.h"
#include "v_video.h"
#include "v_trans.h" // [crispy] blending functions

#include "id_vars.h"
#include "i_threads.h"


//
// All drawing to the view buffer is accomplished in this file.  The other refresh
// files only know about cordinates, not the architecture of the frame buffer.
//

int viewwidth;
int scaledviewwidth;
int viewheight;
int viewwindowx;
int viewwindowy;

int      columnofs[MAXWIDTH]; 
pixel_t *ylookup[MAXHEIGHT];

// Backing buffer containing the bezel drawn around the screen and 
// surrounding background.

static pixel_t *background_buffer = NULL;

//
// R_DrawColumn
// Source is the top of the column to scale.
//

R_TLS lighttable_t *dc_colormap[2]; // [crispy] brightmaps
R_TLS int dc_x;
R_TLS int dc_yl;
R_TLS int dc_yh;
R_TLS int dc_texheight; // [crispy] Tutti-Frutti fix

R_TLS fixed_t dc_iscale;
R_TLS fixed_t dc_texturemid;
R_TLS const byte *dc_source; // first pixel in a column (possibly virtual)
R_TLS const byte *dc_translation;
byte *translationtables;

// -----------------------------------------------------------------------------
// R_DrawColumn
//
// A column is a vertical slice/span from a wall texture that,
//  given the DOOM style restrictions on the view orientation,
//  will always have constant z depth.
// Thus a special case loop for very fast rendering can
//  be used. It has also been used with Wolfenstein 3D.
// 
// [crispy] replace R_DrawColumn() with Lee Killough's implementation
// found in MBF to fix Tutti-Frutti, taken from mbfsrc/R_DRAW.C:99-1979
//
// [PN] Optimized to use local pointers for global arrays, replaced
// do/while with for loops, and simplified arithmetic operations.
// -----------------------------------------------------------------------------

void R_DrawColumn(void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Pre-calculate destination pointer
    pixel_t *restrict dest = ylookup[dc_yl] + columnofs[flipviewwidth[dc_x]];

    // Pre-calculate scaling factors
    const fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + ((dc_yl - centery) * fracstep);

    // Load base pointers for texture data and colormaps
    const byte *restrict const sourcebase = dc_source;
    const byte *restrict const brightmap = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];

    // Texture wrapping specifics
    const int heightmask = dc_texheight - 1;
    const fixed_t heightshifted = dc_texheight << FRACBITS;

    // [PN] Nothing to brighten on this column: skip the brightmap lookup and
    // the per-pixel colormap selection, which cuts one dependent load and a
    // branch out of the innermost loop of the renderer.
    const boolean plain = (colormap0 == colormap1 || brightmap == nobrightmap);

    if (dc_texheight & heightmask) // Non-power-of-two texture
    {
        frac = (frac % heightshifted + heightshifted) % heightshifted; // Normalize frac

        if (plain)
        {
            for (int i = 0; i <= count; ++i)
            {
                *dest++ = colormap0[sourcebase[frac >> FRACBITS]]; // Texture sample
                frac += fracstep;
                if (frac >= heightshifted)
                    frac -= heightshifted; // Normalize frac inline
            }
        }
        else
        {
            for (int i = 0; i <= count; ++i)
            {
                const unsigned s = sourcebase[frac >> FRACBITS]; // Texture sample
                *dest++ = brightmap[s] ? colormap1[s] : colormap0[s];
                frac += fracstep;
                if (frac >= heightshifted)
                    frac -= heightshifted; // Normalize frac inline
            }
        }
    }
    else // Power-of-two texture
    {
        if (plain)
        {
            for (int i = 0; i <= count; ++i)
            {
                *dest++ = colormap0[sourcebase[(frac >> FRACBITS) & heightmask]]; // Texture sample with mask
                frac += fracstep;
            }
        }
        else
        {
            for (int i = 0; i <= count; ++i)
            {
                const unsigned s = sourcebase[(frac >> FRACBITS) & heightmask]; // Texture sample with mask
                *dest++ = brightmap[s] ? colormap1[s] : colormap0[s];
                frac += fracstep;
            }
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawColumnLow
// [PN] Optimized to use local pointers for global arrays, replaced
// do/while with for loops, and simplified arithmetic operations.
// -----------------------------------------------------------------------------

void R_DrawColumnLow(void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Blocky mode: double the x coordinate
    const int x = dc_x << 1;

    // Destination pointer calculations
    pixel_t *restrict dest = ylookup[dc_yl] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[dc_yl] + columnofs[flipviewwidth[x + 1]];

    // Setup scaling
    const fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + (dc_yl - centery) * fracstep;

    // Local pointers for faster access to global arrays
    const byte *restrict const sourcebase = dc_source;
    const byte *restrict const brightmap = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];

    const int heightmask = dc_texheight - 1;
    const fixed_t heightshifted = dc_texheight << FRACBITS; // Pre-shifted height for modulo

    // [PN] Nothing to brighten on this column, see R_DrawColumn.
    const boolean plain = (colormap0 == colormap1 || brightmap == nobrightmap);

    if (dc_texheight & heightmask) // Non-power-of-two texture
    {
        frac = ((frac % heightshifted) + heightshifted) % heightshifted; // Normalize frac within bounds

        if (plain)
        {
            for (int i = count; i >= 0; --i)
            {
                const pixel_t index = colormap0[sourcebase[frac >> FRACBITS]]; // Texture sample

                *dest = index;
                *dest2 = index;
                dest++;
                dest2++;
                frac += fracstep;
                if (frac >= heightshifted) frac -= heightshifted; // Avoid modulo
            }
        }
        else
        {
            for (int i = count; i >= 0; --i)
            {
                const unsigned s = sourcebase[frac >> FRACBITS]; // Texture sample
                const unsigned index = brightmap[s] ? colormap1[s] : colormap0[s];

                *dest = index;
                *dest2 = index;
                dest++;
                dest2++;
                frac += fracstep;
                if (frac >= heightshifted) frac -= heightshifted; // Avoid modulo
            }
        }
    }
    else // Power-of-two texture
    {
        if (plain)
        {
            for (int i = count; i >= 0; --i)
            {
                const pixel_t index =
                    colormap0[sourcebase[(frac >> FRACBITS) & heightmask]]; // Texture sample with bitmask

                *dest = index;
                *dest2 = index;
                dest++;
                dest2++;
                frac += fracstep; // Increment frac directly
            }
        }
        else
        {
            for (int i = count; i >= 0; --i)
            {
                const unsigned s = sourcebase[(frac >> FRACBITS) & heightmask]; // Texture sample with bitmask
                const unsigned index = brightmap[s] ? colormap1[s] : colormap0[s];

                *dest = index;
                *dest2 = index;
                dest++;
                dest2++;
                frac += fracstep; // Increment frac directly
            }
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawTranslatedColumn
// Used to draw player sprites with the green colorramp mapped to others.
// Could be used with different translation tables, e.g. the lighter colored
// version of the BaronOfHell, the HellKnight, uses identical sprites,
// kinda brightened up.
//
// [PN] Optimized to use local pointers for global arrays, replaced
// do/while with for loops, and simplified arithmetic operations.
// -----------------------------------------------------------------------------

void R_DrawTranslatedColumn(void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Destination pointer calculation
    pixel_t *restrict dest = ylookup[dc_yl] + columnofs[flipviewwidth[dc_x]];

    // Setup scaling
    const fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + (dc_yl - centery) * fracstep;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase = dc_source;
    const byte *restrict const brightmap = dc_brightmap;
    const byte *restrict const translation = dc_translation;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];

    // Aggressive optimization: minimize overhead inside the loop
    const int iterations = count + 1;
    for (int i = 0; i < iterations; ++i)
    {
        const unsigned s = sourcebase[frac >> FRACBITS];  // Texture sample
        const unsigned t = translation[s];               // Translation lookup
        *dest = brightmap[s] ? colormap1[t] : colormap0[t]; // Conditionally blend using colormap

        dest++; // Advance destination pointer
        frac += fracstep;    // Increment texture coordinate
    }
}

void R_DrawTranslatedColumnLow(void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Blocky mode: double the x coordinate
    const int x = dc_x << 1;

    // Destination pointer calculations
    pixel_t *restrict dest = ylookup[dc_yl] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[dc_yl] + columnofs[flipviewwidth[x + 1]];

    // Setup scaling
    const fixed_t fracstep = dc_iscale;
    fixed_t frac = dc_texturemid + (dc_yl - centery) * fracstep;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase = dc_source;
    const byte *restrict const brightmap = dc_brightmap;
    const byte *restrict const translation = dc_translation;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];

    // Aggressively optimized loop for blending pixels
    const int iterations = count + 1;
    for (int i = 0; i < iterations; ++i)
    {
        const unsigned s = sourcebase[frac >> FRACBITS];  // Texture sample
        const unsigned t = translation[s];               // Translation lookup
        const pixel_t index = brightmap[s] ? colormap1[t] : colormap0[t]; // Conditional colormap lookup

        *dest = index;
        *dest2 = index;

        // Advance destination pointers and texture coordinate
        dest++;
        dest2++;
        frac += fracstep;
    }
}

//
// R_InitTranslationTables
// Creates the translation tables to map
//  the green color ramp to yellow, red, blue.
// Assumes a given structure of the PLAYPAL.
// Could be read from a lump instead.
//

void R_InitTranslationTables (void)
{
    // Allocate translation tables
    translationtables = Z_Malloc(256 * 3, PU_STATIC, 0);

    // Fill out the translation tables
    for (int i = 0; i < 256; i++)
    {
        // [PN] Default case: all tables point to the original value
        translationtables[i] = i;
        translationtables[i + 256] = i;
        translationtables[i + 512] = i;

        // [PN] Special case: remap colors in the range 225-240
        if (i >= 225 && i <= 240)
        {
            const int offset = i - 225;

            translationtables[i] = 114 + offset;         // yellow
            translationtables[i + 256] = 145 + offset;   // red
            translationtables[i + 512] = 190 + offset;   // blue
        }
    }
}

//
// R_DrawSpan 
// With DOOM style restrictions on view orientation,
//  the floors and ceilings consist of horizontal slices
//  or spans with constant z depth.
// However, rotation around the world z axis is possible,
//  thus this mapping, while simpler and faster than
//  perspective correct texture mapping, has to traverse
//  the texture at an angle in all but a few cases.
// In consequence, flats are not stored by column (like walls),
//  and the inner loop has to step in texture space u and v.
//

R_TLS int ds_y;
R_TLS int ds_x1;
R_TLS int ds_x2;

R_TLS lighttable_t *ds_colormap[2];   // [crispy] brightmaps
R_TLS const byte *ds_brightmap;       // [crispy] brightmaps

R_TLS fixed_t ds_xfrac;
R_TLS fixed_t ds_yfrac;
R_TLS fixed_t ds_xstep;
R_TLS fixed_t ds_ystep;

R_TLS const byte *ds_source; // start of a 64*64 tile image

// -----------------------------------------------------------------------------
// R_DrawSpan
// Draws a horizontal span of pixels.
//
// [PN] Uses a different approach depending on whether mirrored levels are enabled.
// Optimized by introducing local pointers for ds_source, ds_brightmap, ds_colormap,
// and converting do/while loops into for loops. This approach can improve readability and may
// allow better compiler optimizations, reducing overhead from repeated global lookups.
// The loop unrolling by four is retained for performance reasons.
// -----------------------------------------------------------------------------

void R_DrawSpan(void)
{
    // Calculate the span length
    int count = ds_x2 - ds_x1 + 1;
    if (count <= 0)
        return; // No pixels to draw

    // Local pointers to global arrays
    const byte *restrict const sourcebase = ds_source;
    const byte *restrict const brightmap = ds_brightmap;
    const pixel_t *restrict const colormap0 = ds_colormap[0];
    const pixel_t *restrict const colormap1 = ds_colormap[1];
    const fixed_t xstep = ds_xstep;
    const fixed_t ystep = ds_ystep;
    const int sh = SCREENHEIGHT;

    // Local copies of fractional coordinates
    fixed_t xfrac = ds_xfrac;
    fixed_t yfrac = ds_yfrac;

    if (!gp_flip_levels)
    {
        // Precompute the destination pointer for normal levels
        pixel_t *restrict dest = ylookup[ds_y] + columnofs[ds_x1];

        // Process in chunks of four pixels
        while (count >= 4)
        {
            for (int j = 0; j < 4; ++j)
            {
                const unsigned ytemp = (yfrac >> 10) & 0x0FC0;
                const unsigned xtemp = (xfrac >> 16) & 0x3F;
                const int spot = xtemp | ytemp;

                const byte source = sourcebase[spot];
                dest[j * sh] = brightmap[source] ? colormap1[source] : colormap0[source];

                xfrac += xstep;
                yfrac += ystep;
            }

            dest += 4 * sh;
            count -= 4;
        }

        // Render remaining pixels if any
        while (count > 0)
        {
            const unsigned ytemp = (yfrac >> 10) & 0x0FC0;
            const unsigned xtemp = (xfrac >> 16) & 0x3F;
            const int spot = xtemp | ytemp;

            const byte source = sourcebase[spot];
            *dest = brightmap[source] ? colormap1[source] : colormap0[source];

            dest += sh;
            xfrac += xstep;
            yfrac += ystep;
            --count;
        }
    }
    else
    {
        // Flipped levels
        for (int i = 0; i < count; ++i)
        {
            const unsigned ytemp = (yfrac >> 10) & 0x0FC0;
            const unsigned xtemp = (xfrac >> 16) & 0x3F;
            const int spot = xtemp | ytemp;

            const byte source = sourcebase[spot];
            pixel_t *restrict dest = ylookup[ds_y] + columnofs[flipviewwidth[ds_x1++]];
            *dest = brightmap[source] ? colormap1[source] : colormap0[source];

            xfrac += xstep;
            yfrac += ystep;
        }
    }

    // Store back updated fractional values
    ds_xfrac = xfrac;
    ds_yfrac = yfrac;
}

// -----------------------------------------------------------------------------
// R_DrawSpanLow
// Draws a horizontal span of pixels in blocky mode (low resolution).
// [PN] Uses a different approach depending on whether mirrored levels are enabled.
// Optimized by introducing local pointers for ds_source, ds_brightmap, ds_colormap,
// and converting do/while loops into for loops. This approach can improve readability and may
// allow better compiler optimizations, reducing overhead from repeated global lookups.
// The loop unrolling by four is retained for performance reasons.
// -----------------------------------------------------------------------------

void R_DrawSpanLow(void)
{
    // Calculate the span length
    int count = ds_x2 - ds_x1 + 1;
    if (count <= 0)
        return; // No pixels to draw

    // Blocky mode, multiply by 2
    ds_x1 <<= 1;
    ds_x2 <<= 1;

    // Local pointers to global arrays
    const byte *restrict const sourcebase = ds_source;
    const byte *restrict const brightmap = ds_brightmap;
    const pixel_t *restrict const colormap0 = ds_colormap[0];
    const pixel_t *restrict const colormap1 = ds_colormap[1];
    const fixed_t xstep = ds_xstep;
    const fixed_t ystep = ds_ystep;
    const int sh = SCREENHEIGHT;

    // Local copies of fractional coordinates
    fixed_t xfrac = ds_xfrac;
    fixed_t yfrac = ds_yfrac;

    if (!gp_flip_levels)
    {
        // Precompute the destination pointer for normal levels
        pixel_t *restrict dest = ylookup[ds_y] + columnofs[ds_x1];

        // Process in chunks of four pixels
        while (count >= 4)
        {
            for (int j = 0; j < 4; ++j)
            {
                const unsigned ytemp = (yfrac >> 10) & 0x0FC0;
                const unsigned xtemp = (xfrac >> 16) & 0x3F;
                const int spot = xtemp | ytemp;
                const byte source = sourcebase[spot];
                const pixel_t pix = brightmap[source] ? colormap1[source] : colormap0[source];
                dest[0] = pix;
                dest[sh] = pix;
                dest += 2 * sh;
                xfrac += xstep;
                yfrac += ystep;
            }

            count -= 4;
        }

        // Render remaining pixels if any
        while (count-- > 0)
        {
            const unsigned ytemp = (yfrac >> 10) & 0x0FC0;
            const unsigned xtemp = (xfrac >> 16) & 0x3F;
            const int spot = xtemp | ytemp;

            const byte source = sourcebase[spot];
            const pixel_t pix = brightmap[source] ? colormap1[source] : colormap0[source];
            dest[0] = pix;
            dest[sh] = pix;
            dest += 2 * sh;

            xfrac += xstep;
            yfrac += ystep;
        }
    }
    else
    {
        // Flipped levels
        for (int i = 0; i < count; ++i)
        {
            const unsigned ytemp = (yfrac >> 10) & 0x0FC0;
            const unsigned xtemp = (xfrac >> 16) & 0x3F;
            const int spot = xtemp | ytemp;

            const byte source = sourcebase[spot];

            pixel_t *restrict dest = ylookup[ds_y] + columnofs[flipviewwidth[ds_x1++]];
            *dest = brightmap[source] ? colormap1[source] : colormap0[source];

            dest = ylookup[ds_y] + columnofs[flipviewwidth[ds_x1++]];
            *dest = brightmap[source] ? colormap1[source] : colormap0[source];

            xfrac += xstep;
            yfrac += ystep;
        }
    }

    // Store back updated fractional values
    ds_xfrac = xfrac;
    ds_yfrac = yfrac;
}

// -----------------------------------------------------------------------------
// R_InitBuffer 
// Initializes the buffer for a given view width and height.
// Handles border offsets and row/column calculations.
// [PN] Simplified logic and improved readability for better understanding.
// -----------------------------------------------------------------------------

void R_InitBuffer(int width, int height)
{
    int i;

    // [PN] Handle resize: calculate horizontal offset (viewwindowx).
    viewwindowx = (SCREENWIDTH - width) >> 1;
    viewwindowx -= viewwindowx % vid_resolution;

    // [PN] Calculate column offsets (columnofs).
    for (i = 0; i < width; i++) 
    {
        columnofs[i] = (viewwindowx + i) * SCREENHEIGHT;
    }

    // [PN] Calculate vertical offset (viewwindowy).
    // Simplified using ternary operator.
    viewwindowy = (width == SCREENWIDTH) ? 0 : (SCREENHEIGHT - SBARHEIGHT - height) >> 1;

    // [PN] Keep the offset aligned to the renderer scale: the bezel patches are
    // drawn in unscaled coordinates and must land exactly on the view edges,
    // otherwise a one pixel strip of the background shows up at vid_resolution
    // higher than 1.
    viewwindowy -= viewwindowy % vid_resolution;

    // [PN] Precalculate row offsets (ylookup) for each row.
    for (i = 0; i < height; i++) 
    {
        ylookup[i] = I_VideoBuffer + (i + viewwindowy);
    }

    // [PN] Free the background buffer if it exists.
    if (background_buffer != NULL)
    {
        Z_Free(background_buffer);
        background_buffer = NULL;
    }
}

// -----------------------------------------------------------------------------
// [JN] Replaced Heretic's original R_DrawViewBorder and R_DrawTopBorder
// functions with Doom's implementation to improve performance and avoid
// precision problems when drawing beveled edges on smaller screen sizes.
// [PN] Optimized for readability and reduced code duplication.
// Pre-cache patches and precompute commonly used values to improve efficiency.
// -----------------------------------------------------------------------------

void R_FillBackScreen (void)
{
    // [PN] Allocate the background buffer if necessary
    if (scaledviewwidth == SCREENWIDTH)
        return;

    if (background_buffer == NULL)
    {
        const int size = SCREENAREA;
        background_buffer = Z_Malloc(size * sizeof(*background_buffer), PU_STATIC, 0);
    }

    // [PN] Use a separate buffer for drawing
    V_UseBuffer(background_buffer);

    // [PN] Retrieve the source flat for the background
    const byte *src = W_CacheLumpName(DEH_String(gamemode == shareware ? "FLOOR04" : "FLAT513"), PU_CACHE);

    // [crispy] Unified flat filling function
    V_FillFlat(0, SCREENHEIGHT - SBARHEIGHT, 0, SCREENWIDTH, src, background_buffer);

    // [PN] Calculate patch positions from the actual view offset, rounding
    // towards the top/left so the bezel overlaps the view instead of leaving a
    // gap on the opposite side.
    const int view_x = viewwindowx / vid_resolution;
    const int view_y = viewwindowy / vid_resolution;
    const int view_w = scaledviewwidth / vid_resolution;
    const int view_h = viewheight / vid_resolution;
    const int delta = WIDESCREENDELTA;

    // [PN] Draw top and bottom borders
    for (int x = view_x; x < view_x + view_w; x += 16)
    {
        V_DrawPatch(x - delta, view_y - 4, W_CacheLumpName(DEH_String("bordt"), PU_CACHE));
        V_DrawPatch(x - delta, view_y + view_h, W_CacheLumpName(DEH_String("bordb"), PU_CACHE));
    }

    // [PN] Draw left and right borders
    for (int y = view_y; y < view_y + view_h; y += 16)
    {
        V_DrawPatch(view_x - 4 - delta, y, W_CacheLumpName(DEH_String("bordl"), PU_CACHE));
        V_DrawPatch(view_x + view_w - delta, y, W_CacheLumpName(DEH_String("bordr"), PU_CACHE));
    }

    // [PN] Draw corners
    V_DrawPatch(view_x - 4 - delta, view_y - 4, W_CacheLumpName(DEH_String("bordtl"), PU_CACHE));
    V_DrawPatch(view_x + view_w - delta, view_y - 4, W_CacheLumpName(DEH_String("bordtr"), PU_CACHE));
    V_DrawPatch(view_x + view_w - delta, view_y + view_h, W_CacheLumpName(DEH_String("bordbr"), PU_CACHE));
    V_DrawPatch(view_x - 4 - delta, view_y + view_h, W_CacheLumpName(DEH_String("bordbl"), PU_CACHE));

    // [PN] Restore the original buffer
    V_RestoreBuffer();
}


// -----------------------------------------------------------------------------
// Copy a screen buffer rectangle.
// [PN] Transposed layout: erase runs along y (contiguous) per column.
// -----------------------------------------------------------------------------

static void R_VideoErase (int x, int y, int w, int h)
{
    const int sh = SCREENHEIGHT;

    if (background_buffer == NULL)
    {
        return;
    }

    for (int i = 0; i < w; i++)
    {
        memcpy(I_VideoBuffer + (x + i) * sh + y,
               background_buffer + (x + i) * sh + y,
               (size_t)h * sizeof(*I_VideoBuffer));
    }
}

// -----------------------------------------------------------------------------
// R_DrawViewBorder
// Draws the border around the view for different size windows.
// [PN] Transposed: erase the bezel as rectangles instead of linear runs.
// -----------------------------------------------------------------------------

void R_DrawViewBorder (void)
{
    if (scaledviewwidth == SCREENWIDTH || background_buffer == NULL)
    {
        return;
    }

    // [PN] Take the actual view offset: it is not always (avail - viewheight)/2,
    // and a one pixel mismatch leaves an unpainted row between the view and the
    // bezel, which keeps whatever was on the screen before.
    const int avail = SCREENHEIGHT - SBARHEIGHT;
    const int top = viewwindowy;
    const int side = viewwindowx;
    const int bottom = avail - top - viewheight;

    // Top and bottom full-width bands.
    if (top > 0)
    {
        R_VideoErase(0, 0, SCREENWIDTH, top);
        R_VideoErase(0, top + viewheight, SCREENWIDTH, bottom);
    }

    // Left and right borders along the view height.
    if (side > 0)
    {
        R_VideoErase(0, top, side, avail - top);
        R_VideoErase(SCREENWIDTH - side, top, side, avail - top);
    }
}

// -----------------------------------------------------------------------------
// Threaded rasterization
// [PN] The wall, sky and plane passes call these instead of the column and span
// drawers. Everything the drawers need is captured here, the actual pixels
// are filled by R_DrawQueued(), in parallel when Render Threads is set.
// -----------------------------------------------------------------------------

void R_QueueColumn (void)
{
    i_drawcmd_t cmd;

    cmd.func = colfunc;
    cmd.kind = I_DRAW_COLUMN;
    cmd.x1 = dc_x;
    cmd.x2 = dc_yh;
    cmd.y = dc_yl;
    cmd.source = dc_source;
    cmd.colormap0 = dc_colormap[0];
    cmd.colormap1 = dc_colormap[1];
    cmd.brightmap = dc_brightmap;
    cmd.translation = dc_translation;
    cmd.iscale = dc_iscale;
    cmd.texturemid = dc_texturemid;
    cmd.texheight = dc_texheight;
    cmd.xfrac = cmd.yfrac = cmd.xstep = cmd.ystep = 0;

    I_ThreadsAddColumn(&cmd);
}

void R_QueueSpan (void)
{
    i_drawcmd_t cmd;

    cmd.func = spanfunc;
    cmd.kind = I_DRAW_SPAN;
    cmd.x1 = ds_x1;
    cmd.x2 = ds_x2;
    cmd.y = ds_y;
    cmd.source = ds_source;
    cmd.colormap0 = ds_colormap[0];
    cmd.colormap1 = ds_colormap[1];
    cmd.brightmap = ds_brightmap;
    cmd.translation = NULL;
    cmd.iscale = cmd.texturemid = 0;
    cmd.texheight = 0;
    cmd.xfrac = ds_xfrac;
    cmd.yfrac = ds_yfrac;
    cmd.xstep = ds_xstep;
    cmd.ystep = ds_ystep;

    I_ThreadsAddSpan(&cmd);
}

// -----------------------------------------------------------------------------
// R_ApplyQueued
//  [PN] Runs one recorded command in the current thread.
// -----------------------------------------------------------------------------

static void R_ApplyQueued (const i_drawcmd_t *const cmd, const int x1, const int x2)
{
    if (cmd->kind == I_DRAW_COLUMN)
    {
        dc_x = cmd->x1;
        dc_yl = cmd->y;
        dc_yh = cmd->x2;
        dc_source = cmd->source;
        dc_colormap[0] = (lighttable_t *)cmd->colormap0;
        dc_colormap[1] = (lighttable_t *)cmd->colormap1;
        dc_brightmap = cmd->brightmap;
        dc_translation = cmd->translation;
        dc_iscale = cmd->iscale;
        dc_texturemid = cmd->texturemid;
        dc_texheight = cmd->texheight;

        cmd->func();
    }
    else
    {
        const int dx = x1 - cmd->x1;

        ds_x1 = x1;
        ds_x2 = x2;
        ds_y = cmd->y;
        ds_source = cmd->source;
        ds_colormap[0] = (lighttable_t *)cmd->colormap0;
        ds_colormap[1] = (lighttable_t *)cmd->colormap1;
        ds_brightmap = cmd->brightmap;
        ds_xstep = cmd->xstep;
        ds_ystep = cmd->ystep;
        ds_xfrac = cmd->xfrac + (fixed_t)((int64_t)dx * cmd->xstep);
        ds_yfrac = cmd->yfrac + (fixed_t)((int64_t)dx * cmd->ystep);

        cmd->func();
    }
}

void R_DrawQueued (void)
{
    I_ThreadsReplay(R_ApplyQueued);
}
