//
// Copyright(C) 2025-2027 Julia Nechaevskaya
// Copyright(C) 2025-2027 Polina "Aura" N.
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
#include "h2def.h"
#include "r_local.h"
#include "v_video.h"

#include "id_vars.h"

// -----------------------------------------------------------------------------
// R_DrawTLColumn
// [PN/JN] Translucent column, overlay blending.
// -----------------------------------------------------------------------------

void R_DrawTLColumn (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest = ylookup[y_start] + columnofs[flipviewwidth[dc_x]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;
        if (truecolor_blend && !vis_brightmaps)
        {
            // [PN] No brightmaps: colormap1 is never selected, skip the
            // per-pixel mask lookup/branch in this overlay loop.
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t blended = I_BlendOver96_32(*dest, colormap0[s]);

                dest[0] = blended;
                dest[1] = blended;
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                dest[0] = I_BlendOver96_32(*dest, colormap0[s]);
            }
        }
        else if (!truecolor_blend && !vis_brightmaps)
        {
            // [PN] Original (paletted) renderer: no brightmap lookup and no
            // per-pixel blend-mode selection in the hot loop. Two source pixels
            // per iteration give the out-of-order engine independent blends to
            // overlap.
            while (y_start + 2 < y_end)
            {
                const unsigned s0 = sourcebase[frac >> FRACBITS];
                const unsigned s1 = sourcebase[(frac + fracstep) >> FRACBITS];
                const pixel_t blended0 = I_BlendOver96_8(*dest, colormap0[s0]);
                const pixel_t blended1 = I_BlendOver96_8(*(dest + 2), colormap0[s1]);

                dest[0] = blended0;
                dest[1] = blended0;
                dest[2] = blended1;
                dest[3] = blended1;

                dest    += step * 2;
                frac    += fracstep * 2;
                y_start += step * 2;
            }
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t blended = I_BlendOver96_8(*dest, colormap0[s]);

                dest[0] = blended;
                dest[1] = blended;

                dest    += step;
                frac    += fracstep;
                y_start += step;
            }
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                dest[0] = I_BlendOver96_8(*dest, colormap0[s]);
            }
        }
        else
        {
            // Compute one pixel, write it to two vertical lines
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendOver96_32(bg, fg)
                                                        : I_BlendOver96_8(bg, fg);

                // Write two pixels (current and next line)
                dest[0] = blended;
                dest[1] = blended;

                // Move to next pair
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }

            // Handle final odd line
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendOver96_32(bg, fg)
                                                        : I_BlendOver96_8(bg, fg);

                dest[0] = blended;
            }

        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s = sourcebase[frac >> FRACBITS];
            const pixel_t bg = *dest;
            const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended = truecolor_blend ? I_BlendOver96_32(bg, fg)
                                                    : I_BlendOver96_8(bg, fg);

            *dest = blended;
            dest++;
            frac += fracstep;
            ++y_start;
        }
    }
}

void R_DrawTLColumnLow (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Low detail: double horizontal resolution
    const int x = dc_x << 1;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest1 = ylookup[y_start] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[y_start] + columnofs[flipviewwidth[x + 1]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;

        // Compute one pixel, write it to two vertical lines
        while (y_start < y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver96_32(bg1, fg) :
                                                       I_BlendOver96_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver96_32(bg2, fg) :
                                                       I_BlendOver96_8(bg2, fg);
            // Process two lines for both columns
            dest1[0] = blended1;
            dest1[1] = blended1;
            dest2[0] = blended2;
            dest2[1] = blended2;

            // Move to next pair of lines
            dest1 += step;
            dest2 += step;
            frac += fracstep;
            y_start += step;
        }

        // Handle final odd line
        if (y_start == y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver96_32(bg1, fg)
                                                     : I_BlendOver96_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver96_32(bg2, fg)
                                                     : I_BlendOver96_8(bg2, fg);

            dest1[0] = blended1;
            dest2[0] = blended2;
        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver96_32(bg1, fg)
                                                     : I_BlendOver96_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver96_32(bg2, fg)
                                                     : I_BlendOver96_8(bg2, fg);

            *dest1 = blended1;
            *dest2 = blended2;
            dest1++;
            dest2++;
            frac += fracstep;
            ++y_start;
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawTLColumn
// [PN/JN] Alternative translucent column, overlay blending.
// -----------------------------------------------------------------------------

void R_DrawAltTLColumn (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest = ylookup[y_start] + columnofs[flipviewwidth[dc_x]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;
        if (truecolor_blend && !vis_brightmaps)
        {
            // [PN] No brightmaps: colormap1 is never selected, skip the
            // per-pixel mask lookup/branch in this overlay loop.
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t blended = I_BlendOver142_32(*dest, colormap0[s]);

                dest[0] = blended;
                dest[1] = blended;
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                dest[0] = I_BlendOver142_32(*dest, colormap0[s]);
            }
        }
        else
        {
            // Compute one pixel, write it to two vertical lines
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendOver142_32(bg, fg)
                                                        : I_BlendOver142_8(bg, fg);

                // Write two pixels (current and next line)
                dest[0] = blended;
                dest[1] = blended;

                // Move to next pair
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }

            // Handle final odd line
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendOver142_32(bg, fg)
                                                        : I_BlendOver142_8(bg, fg);

                dest[0] = blended;
            }

        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s = sourcebase[frac >> FRACBITS];
            const pixel_t bg = *dest;
            const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended = truecolor_blend ? I_BlendOver142_32(bg, fg)
                                                    : I_BlendOver142_8(bg, fg);

            *dest = blended;
            dest++;
            frac += fracstep;
            ++y_start;
        }
    }
}

void R_DrawAltTLColumnLow (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Low detail: double horizontal resolution
    const int x = dc_x << 1;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest1 = ylookup[y_start] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[y_start] + columnofs[flipviewwidth[x + 1]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;

        // Compute one pixel, write it to two vertical lines
        while (y_start < y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver142_32(bg1, fg) :
                                                       I_BlendOver142_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver142_32(bg2, fg) :
                                                       I_BlendOver142_8(bg2, fg);
            // Process two lines for both columns
            dest1[0] = blended1;
            dest1[1] = blended1;
            dest2[0] = blended2;
            dest2[1] = blended2;

            // Move to next pair of lines
            dest1 += step;
            dest2 += step;
            frac += fracstep;
            y_start += step;
        }

        // Handle final odd line
        if (y_start == y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver142_32(bg1, fg)
                                                     : I_BlendOver142_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver142_32(bg2, fg)
                                                     : I_BlendOver142_8(bg2, fg);

            dest1[0] = blended1;
            dest2[0] = blended2;
        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver142_32(bg1, fg)
                                                     : I_BlendOver142_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver142_32(bg2, fg)
                                                     : I_BlendOver142_8(bg2, fg);

            *dest1 = blended1;
            *dest2 = blended2;
            dest1++;
            dest2++;
            frac += fracstep;
            ++y_start;
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawTLAddColumn
// [PN/JN] Translucent column, additive blending.
// -----------------------------------------------------------------------------

void R_DrawTLAddColumn (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest = ylookup[y_start] + columnofs[flipviewwidth[dc_x]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;
        if (truecolor_blend && !vis_brightmaps)
        {
            // [PN] No brightmaps: colormap1 is never selected, skip the
            // per-pixel mask lookup/branch in this overlay loop.
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t blended = I_BlendAdd_32(*dest, colormap0[s]);

                dest[0] = blended;
                dest[1] = blended;
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                dest[0] = I_BlendAdd_32(*dest, colormap0[s]);
            }
        }
        else
        {
            // Compute one pixel, write it to two vertical lines
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendAdd_32(bg, fg)
                                                        : I_BlendAdd_8(bg, fg);

                // Write two pixels (current and next line)
                dest[0] = blended;
                dest[1] = blended;

                // Move to next pair
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }

            // Handle final odd line
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendAdd_32(bg, fg)
                                                        : I_BlendAdd_8(bg, fg);

                dest[0] = blended;
            }

        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s = sourcebase[frac >> FRACBITS];
            const pixel_t bg = *dest;
            const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended = truecolor_blend ? I_BlendAdd_32(bg, fg)
                                                    : I_BlendAdd_8(bg, fg);

            *dest = blended;
            dest++;
            frac += fracstep;
            ++y_start;
        }
    }
}

void R_DrawTLAddColumnLow (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Low detail: double horizontal resolution
    const int x = dc_x << 1;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest1 = ylookup[y_start] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[y_start] + columnofs[flipviewwidth[x + 1]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;

        // Compute one pixel, write it to two vertical lines
        while (y_start < y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendAdd_32(bg1, fg) :
                                                       I_BlendAdd_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendAdd_32(bg2, fg) :
                                                       I_BlendAdd_8(bg2, fg);
            // Process two lines for both columns
            dest1[0] = blended1;
            dest1[1] = blended1;
            dest2[0] = blended2;
            dest2[1] = blended2;

            // Move to next pair of lines
            dest1 += step;
            dest2 += step;
            frac += fracstep;
            y_start += step;
        }

        // Handle final odd line
        if (y_start == y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendAdd_32(bg1, fg)
                                                     : I_BlendAdd_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendAdd_32(bg2, fg)
                                                     : I_BlendAdd_8(bg2, fg);

            dest1[0] = blended1;
            dest2[0] = blended2;
        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendAdd_32(bg1, fg)
                                                     : I_BlendAdd_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendAdd_32(bg2, fg)
                                                     : I_BlendAdd_8(bg2, fg);

            *dest1 = blended1;
            *dest2 = blended2;
            dest1++;
            dest2++;
            frac += fracstep;
            ++y_start;
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawTranslatedTLColumn
// [PN/JN] Color translucent, translucent column.
// -----------------------------------------------------------------------------

void R_DrawTranslatedTLColumn (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const translation  = dc_translation;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest = ylookup[y_start] + columnofs[flipviewwidth[dc_x]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;
        if (truecolor_blend)
        {
            // [PN] Fast path: hoist the truecolor selection; the
            // translated colour is an L1 table lookup.
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t blended = I_BlendOver96_32(*dest, colormap0[translation[s]]);

                dest[0] = blended;
                dest[1] = blended;
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                dest[0] = I_BlendOver96_32(*dest, colormap0[translation[s]]);
            }
        }
        else
        {
            // Compute one pixel, write it to two vertical lines
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = colormap0[translation[s]];
                const pixel_t blended = truecolor_blend ? I_BlendOver96_32(bg, fg)
                                                        : I_BlendOver96_8(bg, fg);

                // Write two pixels (current and next line)
                dest[0] = blended;
                dest[1] = blended;

                // Move to next pair
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }

            // Handle final odd line
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = colormap0[translation[s]];
                const pixel_t blended = truecolor_blend ? I_BlendOver96_32(bg, fg)
                                                        : I_BlendOver96_8(bg, fg);

                dest[0] = blended;
            }

        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s = sourcebase[frac >> FRACBITS];
            const pixel_t bg = *dest;
            const pixel_t fg = colormap0[translation[s]];
            const pixel_t blended = truecolor_blend ? I_BlendOver96_32(bg, fg)
                                                    : I_BlendOver96_8(bg, fg);

            *dest = blended;
            dest++;
            frac += fracstep;
            ++y_start;
        }
    }
}

void R_DrawTranslatedTLColumnLow (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Low detail: double horizontal resolution
    const int x = dc_x << 1;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const translation  = dc_translation;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest1 = ylookup[y_start] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[y_start] + columnofs[flipviewwidth[x + 1]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;

        // Compute one pixel, write it to two vertical lines
        while (y_start < y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = colormap0[translation[s]];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver96_32(bg1, fg) :
                                                       I_BlendOver96_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver96_32(bg2, fg) :
                                                       I_BlendOver96_8(bg2, fg);
            // Process two lines for both columns
            dest1[0] = blended1;
            dest1[1] = blended1;
            dest2[0] = blended2;
            dest2[1] = blended2;

            // Move to next pair of lines
            dest1 += step;
            dest2 += step;
            frac += fracstep;
            y_start += step;
        }

        // Handle final odd line
        if (y_start == y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = colormap0[translation[s]];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver96_32(bg1, fg)
                                                     : I_BlendOver96_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver96_32(bg2, fg)
                                                     : I_BlendOver96_8(bg2, fg);

            dest1[0] = blended1;
            dest2[0] = blended2;
        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = colormap0[translation[s]];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver96_32(bg1, fg)
                                                     : I_BlendOver96_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver96_32(bg2, fg)
                                                     : I_BlendOver96_8(bg2, fg);

            *dest1 = blended1;
            *dest2 = blended2;
            dest1++;
            dest2++;
            frac += fracstep;
            ++y_start;
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawTLColumn
// [PN/JN] Extra translucent column, overlay blending.
// -----------------------------------------------------------------------------

void R_DrawExtraTLColumn (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest = ylookup[y_start] + columnofs[flipviewwidth[dc_x]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;
        if (truecolor_blend && !vis_brightmaps)
        {
            // [PN] No brightmaps: colormap1 is never selected, skip the
            // per-pixel mask lookup/branch in this overlay loop.
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t blended = I_BlendOver142_32(*dest, colormap0[s]);

                dest[0] = blended;
                dest[1] = blended;
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                dest[0] = I_BlendOver142_32(*dest, colormap0[s]);
            }
        }
        else
        {
            // Compute one pixel, write it to two vertical lines
            while (y_start < y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendOver142_32(bg, fg)
                                                        : I_BlendOver142_8(bg, fg);

                // Write two pixels (current and next line)
                dest[0] = blended;
                dest[1] = blended;

                // Move to next pair
                dest    += step;
                frac    += fracstep;
                y_start += step;
            }

            // Handle final odd line
            if (y_start == y_end)
            {
                const unsigned s = sourcebase[frac >> FRACBITS];
                const pixel_t bg = *dest;
                const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
                const pixel_t blended = truecolor_blend ? I_BlendOver142_32(bg, fg)
                                                        : I_BlendOver142_8(bg, fg);

                dest[0] = blended;
            }

        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s = sourcebase[frac >> FRACBITS];
            const pixel_t bg = *dest;
            const pixel_t fg = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended = truecolor_blend ? I_BlendOver142_32(bg, fg)
                                                    : I_BlendOver142_8(bg, fg);

            *dest = blended;
            dest++;
            frac += fracstep;
            ++y_start;
        }
    }
}

void R_DrawExtraTLColumnLow (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Low detail: double horizontal resolution
    const int x = dc_x << 1;

    // Local pointers for improved memory access
    const byte *restrict const sourcebase   = dc_source;
    const byte *restrict const brightmap    = dc_brightmap;
    const pixel_t *restrict const colormap0 = dc_colormap[0];
    const pixel_t *restrict const colormap1 = dc_colormap[1];
    const int truecolor_blend = vid_truecolor;
    int y_start = dc_yl;
    int y_end = dc_yh;

    // Setup scaling
    fixed_t frac = dc_texturemid + (y_start - centery) * dc_iscale;

    // Precompute initial destination pointer
    pixel_t *restrict dest1 = ylookup[y_start] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[y_start] + columnofs[flipviewwidth[x + 1]];

    if (vid_resolution > 1) // Duplicate pixels vertically for performance
    {
        const int step = 2;
        const fixed_t fracstep = dc_iscale * step;

        // Compute one pixel, write it to two vertical lines
        while (y_start < y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver142_32(bg1, fg) :
                                                       I_BlendOver142_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver142_32(bg2, fg) :
                                                       I_BlendOver142_8(bg2, fg);
            // Process two lines for both columns
            dest1[0] = blended1;
            dest1[1] = blended1;
            dest2[0] = blended2;
            dest2[1] = blended2;

            // Move to next pair of lines
            dest1 += step;
            dest2 += step;
            frac += fracstep;
            y_start += step;
        }

        // Handle final odd line
        if (y_start == y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver142_32(bg1, fg)
                                                     : I_BlendOver142_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver142_32(bg2, fg)
                                                     : I_BlendOver142_8(bg2, fg);

            dest1[0] = blended1;
            dest2[0] = blended2;
        }
    }
    else // No vertical duplication in 1× mode
    {
        const fixed_t fracstep = dc_iscale;

        while (y_start <= y_end)
        {
            const unsigned s  = sourcebase[frac >> FRACBITS];
            const pixel_t bg1 = *dest1;
            const pixel_t bg2 = *dest2;
            const pixel_t fg  = brightmap[s] ? colormap1[s] : colormap0[s];
            const pixel_t blended1 = truecolor_blend ? I_BlendOver142_32(bg1, fg)
                                                     : I_BlendOver142_8(bg1, fg);
            const pixel_t blended2 = truecolor_blend ? I_BlendOver142_32(bg2, fg)
                                                     : I_BlendOver142_8(bg2, fg);

            *dest1 = blended1;
            *dest2 = blended2;
            dest1++;
            dest2++;
            frac += fracstep;
            ++y_start;
        }
    }
}

// -----------------------------------------------------------------------------
// R_DrawShadowColumn
// [PN/JN] Darken destination pixels using I_BlendDark, preserving sprite mask.
// -----------------------------------------------------------------------------

void R_DrawShadowColumn (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    const int truecolor_blend = vid_truecolor;
    const int dark_amount = sprite_shadow_alpha;
    int y_start = dc_yl;
    int y_end = dc_yh;
    pixel_t *restrict dest = ylookup[y_start] + columnofs[flipviewwidth[dc_x]];

    if (vid_resolution > 1)
    {
        const int step = 2;

        while (y_start < y_end)
        {
            const pixel_t blended = truecolor_blend ? I_BlendDark_32(*dest, dark_amount)
                                                    : I_BlendDark_8(*dest, dark_amount);

            dest[0] = blended;
            dest[1] = blended;

            dest += step;
            y_start += step;
        }

        if (y_start == y_end)
        {
            dest[0] = truecolor_blend ? I_BlendDark_32(*dest, dark_amount)
                                      : I_BlendDark_8(*dest, dark_amount);
        }
    }
    else
    {
        while (y_start <= y_end)
        {
            *dest = truecolor_blend ? I_BlendDark_32(*dest, dark_amount)
                                    : I_BlendDark_8(*dest, dark_amount);
            dest++;
            ++y_start;
        }
    }
}

void R_DrawShadowColumnLow (void)
{
    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    const int x = dc_x << 1;
    const int truecolor_blend = vid_truecolor;
    const int dark_amount = sprite_shadow_alpha;
    int y_start = dc_yl;
    int y_end = dc_yh;
    pixel_t *restrict dest1 = ylookup[y_start] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[y_start] + columnofs[flipviewwidth[x + 1]];

    if (vid_resolution > 1)
    {
        const int step = 2;

        while (y_start < y_end)
        {
            const pixel_t blended1 = truecolor_blend ? I_BlendDark_32(*dest1, dark_amount)
                                                     : I_BlendDark_8(*dest1, dark_amount);
            const pixel_t blended2 = truecolor_blend ? I_BlendDark_32(*dest2, dark_amount)
                                                     : I_BlendDark_8(*dest2, dark_amount);

            dest1[0] = blended1;
            dest1[1] = blended1;
            dest2[0] = blended2;
            dest2[1] = blended2;

            dest1 += step;
            dest2 += step;
            y_start += step;
        }

        if (y_start == y_end)
        {
            dest1[0] = truecolor_blend ? I_BlendDark_32(*dest1, dark_amount)
                                       : I_BlendDark_8(*dest1, dark_amount);
            dest2[0] = truecolor_blend ? I_BlendDark_32(*dest2, dark_amount)
                                       : I_BlendDark_8(*dest2, dark_amount);
        }
    }
    else
    {
        while (y_start <= y_end)
        {
            *dest1 = truecolor_blend ? I_BlendDark_32(*dest1, dark_amount)
                                     : I_BlendDark_8(*dest1, dark_amount);
            *dest2 = truecolor_blend ? I_BlendDark_32(*dest2, dark_amount)
                                     : I_BlendDark_8(*dest2, dark_amount);
            dest1++;
            dest2++;
            ++y_start;
        }
    }
}
