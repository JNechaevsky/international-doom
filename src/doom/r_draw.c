//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2016-2027 Julia Nechaevskaya
// Copyright(C) 2024-2027 Polina "Aura" N.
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
#include "deh_main.h"
#include "i_system.h"
#include "z_zone.h"
#include "w_wad.h"
#include "r_local.h"
#include "v_video.h"
#include "v_trans.h"
#include "doomstat.h"
#include "i_threads.h"
#include "m_random.h"

#include "id_vars.h"


// status bar height at bottom of screen
#define SBARHEIGHT		(32 * vid_resolution)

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

                *dest++ = index;
                *dest2++ = index;
                frac += fracstep;
                if (frac >= heightshifted) frac -= heightshifted; // Avoid modulo
            }
        }
        else
        {
            for (int i = count; i >= 0; --i)
            {
                const unsigned s = sourcebase[frac >> FRACBITS]; // Texture sample
                const pixel_t index = brightmap[s] ? colormap1[s] : colormap0[s];

                *dest++ = index;
                *dest2++ = index;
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

                *dest++ = index;
                *dest2++ = index;
                frac += fracstep; // Increment frac directly
            }
        }
        else
        {
            for (int i = count; i >= 0; --i)
            {
                const unsigned s = sourcebase[(frac >> FRACBITS) & heightmask]; // Texture sample with bitmask
                const pixel_t index = brightmap[s] ? colormap1[s] : colormap0[s];

                *dest++ = index;
                *dest2++ = index;
                frac += fracstep; // Increment frac directly
            }
        }
    }
}



//
// Spectre/Invisibility.
//
#define FUZZTABLE		50 
#define FUZZOFF	(1)


static const int fuzzoffset[FUZZTABLE] =
{
    FUZZOFF,-FUZZOFF,FUZZOFF,-FUZZOFF,FUZZOFF,FUZZOFF,-FUZZOFF,
    FUZZOFF,FUZZOFF,-FUZZOFF,FUZZOFF,FUZZOFF,FUZZOFF,-FUZZOFF,
    FUZZOFF,FUZZOFF,FUZZOFF,-FUZZOFF,-FUZZOFF,-FUZZOFF,-FUZZOFF,
    FUZZOFF,-FUZZOFF,-FUZZOFF,FUZZOFF,FUZZOFF,FUZZOFF,FUZZOFF,-FUZZOFF,
    FUZZOFF,-FUZZOFF,FUZZOFF,FUZZOFF,-FUZZOFF,-FUZZOFF,FUZZOFF,
    FUZZOFF,-FUZZOFF,-FUZZOFF,-FUZZOFF,-FUZZOFF,FUZZOFF,FUZZOFF,
    FUZZOFF,FUZZOFF,-FUZZOFF,FUZZOFF,FUZZOFF,-FUZZOFF,FUZZOFF 
}; 

// [PN] Per-context fuzz position: each slab starts from the shared tic seed.
static R_TLS int fuzzpos = 0;

// [crispy] draw fuzz effect independent of rendering frame rate
static int fuzzpos_tic;
void R_SetFuzzPosTic (void)
{
	if (I_ThreadsNumThreads() > 1)
	{
		// [PN] Woof-style: one shared seed step per tic, independent of how
		// many columns any slab consumed; all slabs animate in lockstep.
		fuzzpos_tic = (fuzzpos_tic + 1) % FUZZTABLE;
		return;
	}

	// [crispy] prevent the animation from remaining static
	if (fuzzpos == fuzzpos_tic)
	{
		fuzzpos = (fuzzpos + 1) % FUZZTABLE;
	}
	fuzzpos_tic = fuzzpos;
}
void R_SetFuzzPosDraw (void)
{
	fuzzpos = fuzzpos_tic;
}

// -----------------------------------------------------------------------------
// I_BlendFuzz_8
//
// [PN] Hash lookup: We use the Knuth multiplicative hash to find the slot
// in our argb2pal_keys/vals table. That table was built earlier from all
// colormap rows + PLAYPAL.
//
// Resolve index: If the ARGB value was found, we recover its original
// palette index (idx).
//
// Vanilla fuzz logic: We remap that index through COLORMAP row #6
// (colormaps_idx[(6<<8)+idx]), exactly like DOS Doom did for fuzz.
// 
// Convert back to ARGB: Using pal_color[idx2] we return the final ARGB color
// to be drawn.
// -----------------------------------------------------------------------------

static inline pixel_t I_BlendFuzz_8(uint32_t argb)
{
    // Inline variant: resolve palette index directly from ARGB using
    // our linear-probing hash table, then apply COLORMAP[6][].
    int i = (argb * 2654435761u) & argb2pal_mask;    // Knuth multiplicative hash
    uint32_t key;
    
    while ((key = argb2pal_keys[i]) && key != argb)
        i = (i + 1) & argb2pal_mask;
    
    const byte idx  = key ? argb2pal_vals[i] : 0;    // fallback = 0 if not found
    const byte idx2 = colormaps_idx[(6 << 8) + idx]; // vanilla fuzz (COLORMAP row 6)

    return pal_color[idx2];                          // final ARGB color
}

static inline pixel_t I_BlendFuzz(pixel_t bg, int amount,
                                  boolean truecolor_blend,
                                  boolean invul_colormap)
{
    if (truecolor_blend)
    {
        return I_BlendDark_32(bg, amount);
    }
    else
    {
        return invul_colormap ? I_BlendDark_8(bg, amount)
                              : I_BlendFuzz_8(bg);
    }
}

// [PN] Improved-fuzz wrap jitter. In a slab we must not touch the shared
// gameplay/visual RNG from workers; use a deterministic per-column phase instead.
static inline int R_FuzzWrapPos (const int x)
{
    if (I_ThreadsNumThreads() > 1)
    {
        return (x * 37 + fuzzpos_tic * 17) % 49;
    }

    return ID_Random() % 49;
}

// -----------------------------------------------------------------------------
// R_DrawFuzzColumn
// Framebuffer postprocessing.
// Creates a fuzzy image by copying pixels from adjacent ones to left and right.
// Used with an all black colormap, this could create the SHADOW effect,
// i.e. spectres and invisible players.
//
// [PN] Adopted Woof!-style blocky rendering so fuzz “pixels” scale with
// vid_resolution (draw only from block-leading columns; fill block-wide
// rectangles; clamp width at viewport edge). Preserves original cutoff strip.
// [PN] Micro-optimizations: hoisted constants (pitch, bounds, alpha), reduced
// inner-branching (single top clamp + in-bounds check), compact fuzzpos wrap
// with optional jitter, hot pointers kept in registers.
// -----------------------------------------------------------------------------

static void R_DrawFuzzColumnState (int *const fuzzpos_state)
{
    // Bottom-row cutoff
    const boolean cutoff = (dc_yh == viewheight - 1); // [crispy]
    if (cutoff)
        dc_yh = viewheight - 2;

    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Precompute destination pointer
    pixel_t *restrict dest = ylookup[dc_yl] + columnofs[flipviewwidth[dc_x]];

    // Local pointers to improve memory access
    const int *restrict const fuzzoffsetbase = fuzzoffset;
    int local_fuzzpos = *fuzzpos_state;
    const int sh = SCREENHEIGHT;
    const pixel_t *restrict const vbuf_start = I_VideoBuffer;
    const pixel_t *restrict const vbuf_end = I_VideoBuffer + SCREENAREA;
    const int fuzzwrap = FUZZTABLE;
    const int fuzzalpha = fuzz_alpha;
    const int block = (vid_resolution > 1) ? vid_resolution : 1;
    const int truecolor_blend = vid_truecolor;
    const boolean invul_colormap = (fixedcolormap != NULL);

    // Precompute "improved fuzz" flag once; behavior identical to original
    const boolean improved_fuzz =
        (vis_improved_fuzz == 1) && (realleveltime > oldleveltime);

    // --- Blocky mode for hi-res ---
    // [JN] vis_improved_fuzz == 4 is "unscaled", skip this block
    if (block > 1 && vis_improved_fuzz < 4)
    {
        // [PN] Slabs restart the block grid at their left edge so a fuzz block
        // can never straddle two workers' x ranges.
        const int grid_origin = r_slab_active ? r_slab_start : 0;
        if ((dc_x - grid_origin) % block)
            return;

        // Horizontal block width, clamped by the viewport or slab boundary
        const int x_in_view = flipviewwidth[dc_x];
        int fuzzblockwidth = scaledviewwidth - x_in_view;
        if (fuzzblockwidth > block) fuzzblockwidth = block;
        if (r_slab_active)
        {
            const int slab_remain = r_slab_end - dc_x;
            if (fuzzblockwidth > slab_remain) fuzzblockwidth = slab_remain;
        }
        if (fuzzblockwidth <= 0) return;

        // Lines to align with vertical block grid
        int grid_lines = block - (dc_yl % block);
        int remaining = count + 1;

        while (remaining > 0)
        {
            int write_lines = grid_lines;
            if (write_lines > remaining) write_lines = remaining;

            // Sample source (one row up/down per fuzzoffset)
            const int off = fuzzoffsetbase[local_fuzzpos];
            const pixel_t *restrict src = dest + off;

            // Clamp against top, then in-bounds guard
            if (src < vbuf_start) src = dest + sh - 1;
            if (src < vbuf_end)
            {
                const pixel_t blended = I_BlendFuzz(*src, fuzzalpha, truecolor_blend, invul_colormap);

                // Fill rectangle: fuzzblockwidth columns × write_lines rows.
                for (int j = 0; j < fuzzblockwidth; ++j)
                {
                    pixel_t *col = dest + (size_t)j * sh;
                    for (int ly = 0; ly < write_lines; ++ly)
                        col[ly] = blended;
                }
            }

            // Advance vertically
            remaining -= write_lines;
            dest += write_lines;

            // Update fuzz position (compact wrap & optional jitter)
            if (++local_fuzzpos == fuzzwrap)
            {
                local_fuzzpos = 0;
                if (improved_fuzz)
                    local_fuzzpos = R_FuzzWrapPos(dc_x);
            }

            grid_lines = block;
        }

        // Bottom cutoff: one extra strip
        if (cutoff)
        {
            const int fuzz_off = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
            const pixel_t blended = I_BlendFuzz(dest[fuzz_off], fuzzalpha, truecolor_blend, invul_colormap);
            for (int j = 0; j < fuzzblockwidth; ++j)
                dest[j * sh] = blended;
        }

        *fuzzpos_state = local_fuzzpos;
        return;
    }

    // --- Classic path for vid_resolution == 1 ---
    int iterations = count + 1;
    while (iterations--)
    {
        const int offset = fuzzoffsetbase[local_fuzzpos];
        const pixel_t *restrict src = dest + offset;

        // Top clamp + in-bounds guard
        if (src < vbuf_start) src = dest + sh - 1;
        if (src < vbuf_end)
            *dest = I_BlendFuzz(*src, fuzzalpha, truecolor_blend, invul_colormap);

        // Update fuzz position (compact wrap & optional jitter)
        if (++local_fuzzpos == fuzzwrap)
        {
            local_fuzzpos = 0;
            if (improved_fuzz)
                local_fuzzpos = R_FuzzWrapPos(dc_x);
        }

        dest++;
    }

    // Bottom cutoff
    if (cutoff)
    {
        const int fuzz_offset = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
        *dest = I_BlendFuzz(dest[fuzz_offset], fuzzalpha, truecolor_blend, invul_colormap);
    }

    *fuzzpos_state = local_fuzzpos;
}

void R_DrawFuzzColumn (void)
{
    R_DrawFuzzColumnState(&fuzzpos);
}

// -----------------------------------------------------------------------------
// R_DrawFuzzColumnLow
// Draws a vertical slice of pixels in blocky mode (low detail).
// Creates a fuzzy effect by copying pixels from adjacent ones.
//
// [PN] Adopted Woof!-style blocky rendering with robust anchoring for odd
// vid_resolution (3×, 5×): treat the call as leader if x%block==0 OR
// (x+1)%block==0 and anchor drawing to that physical column. Fill block-wide
// rectangles and clamp to viewport; preserve cutoff strip.
// [PN] Micro-optimizations: hoisted constants, fewer per-iteration branches,
// compact fuzzpos wrap with optional jitter, and hot pointers in registers.
// -----------------------------------------------------------------------------

void R_DrawFuzzColumnLow(void)
{
    // Bottom-row cutoff (as in original)
    const boolean cutoff = (dc_yh == viewheight - 1); // [crispy]
    if (cutoff)
        dc_yh = viewheight - 2;

    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // Zero-length check

    // Low-detail doubles the X coordinate (two physical columns per logical x)
    const int x = dc_x << 1;

    // Destination pointers for classic path / bookkeeping
    pixel_t *restrict dest  = ylookup[dc_yl] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[dc_yl] + columnofs[flipviewwidth[x + 1]];

    // Hoisted constants and caches
    const int *restrict const fuzzoffsetbase = fuzzoffset;
    int local_fuzzpos = fuzzpos;

    const int sh = SCREENHEIGHT;
    const pixel_t *restrict const vbuf_start = I_VideoBuffer;
    const pixel_t *restrict const vbuf_end   = I_VideoBuffer + SCREENAREA;
    const int fuzzwrap = FUZZTABLE;
    const int fuzzalpha = fuzz_alpha;
    const int block = (vid_resolution > 1) ? vid_resolution : 1;
    const int truecolor_blend = vid_truecolor;
    const boolean invul_colormap = (fixedcolormap != NULL);

    // Precompute "improved fuzz" once
    const boolean improved_fuzz =
        (vis_improved_fuzz == 1) && (realleveltime > oldleveltime);

    // --- Blocky mode for hi-res: draw rectangles aligned to the grid ---
    // [JN] vis_improved_fuzz == 4 is "unscaled", skip this block
    if (block > 1 && vis_improved_fuzz < 4)
    {
        // [PN] Slabs restart the block grid at their left edge; low detail
        // works in physical x (dc_x << 1) and must clamp to the slab end too.
        const int grid_origin = r_slab_active ? (r_slab_start << 1) : 0;

        // Choose block anchor among the two physical columns (x or x+1)
        int anchorShift = -1;
        if (((x - grid_origin) % block) == 0)
            anchorShift = 0;
        else if (((x + 1 - grid_origin) % block) == 0)
            anchorShift = 1;

        if (anchorShift < 0)
            return;

        const int x_anchor = x + anchorShift;

        // Draw pointer starts at the anchored column
        pixel_t *restrict draw =
            ylookup[dc_yl] + columnofs[flipviewwidth[x_anchor]];

        // Horizontal block width, clamped by the viewport or slab boundary
        const int x_in_view = flipviewwidth[x_anchor];
        int fuzzblockwidth = scaledviewwidth - x_in_view;
        if (fuzzblockwidth > block) fuzzblockwidth = block;
        if (r_slab_active)
        {
            const int slab_remain = (r_slab_end << 1) - x_anchor;
            if (fuzzblockwidth > slab_remain) fuzzblockwidth = slab_remain;
        }
        if (fuzzblockwidth <= 0) return;

        // Lines to align with vertical block grid
        int grid_lines = block - (dc_yl % block);
        int remaining = count + 1;

        while (remaining > 0)
        {
            int write_lines = grid_lines;
            if (write_lines > remaining) write_lines = remaining;

            // Sample source (one row up/down per fuzzoffset)
            const int off = fuzzoffsetbase[local_fuzzpos];
            const pixel_t *restrict src = draw + off;

            // Top clamp + in-bounds guard
            if (src < vbuf_start) src = draw + sh - 1;
            if (src < vbuf_end)
            {
                const pixel_t blended = I_BlendFuzz(*src, fuzzalpha, truecolor_blend, invul_colormap);

                // Fill rectangle: fuzzblockwidth columns × write_lines rows.
                for (int j = 0; j < fuzzblockwidth; ++j)
                {
                    pixel_t *col = draw + (size_t)j * sh;
                    for (int ly = 0; ly < write_lines; ++ly)
                        col[ly] = blended;
                }
            }

            // Advance vertically; keep dest/dest2 in step for classic cutoff data
            remaining -= write_lines;
            draw  += write_lines;
            dest  += write_lines;
            dest2 += write_lines;

            // Update fuzzpos (compact wrap & optional jitter)
            if (++local_fuzzpos == fuzzwrap)
            {
                local_fuzzpos = 0;
                if (improved_fuzz)
                    local_fuzzpos = R_FuzzWrapPos(dc_x);
            }

            grid_lines = block;
        }

        // Bottom cutoff: one extra strip at the anchor
        if (cutoff)
        {
            const int fuzz_off = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
            const pixel_t blended = I_BlendFuzz(draw[fuzz_off], fuzzalpha, truecolor_blend, invul_colormap);
            for (int j = 0; j < fuzzblockwidth; ++j)
                draw[j * sh] = blended;
        }

        fuzzpos = local_fuzzpos;
        return;
    }

    // --- Classic path for vid_resolution == 1 (two physical columns) ---
    int iterations = count + 1;
    while (iterations--)
    {
        const int off = fuzzoffsetbase[local_fuzzpos];

        const pixel_t *restrict src1 = dest  + off;
        const pixel_t *restrict src2 = dest2 + off;

        // Top clamp + in-bounds guard
        if (src1 < vbuf_start) src1 = dest  + sh - 1;
        if (src2 < vbuf_start) src2 = dest2 + sh - 1;

        if (src1 < vbuf_end)
            *dest = I_BlendFuzz(*src1, fuzzalpha, truecolor_blend, invul_colormap);
        if (src2 < vbuf_end)
            *dest2 = I_BlendFuzz(*src2, fuzzalpha, truecolor_blend, invul_colormap);

        // Update fuzzpos (compact wrap & optional jitter)
        if (++local_fuzzpos == fuzzwrap)
        {
            local_fuzzpos = 0;
            if (improved_fuzz)
                local_fuzzpos = R_FuzzWrapPos(dc_x);
        }

        dest++;
        dest2++;
    }

    // Bottom cutoff (classic)
    if (cutoff)
    {
        const int fuzz_offset = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
        *dest  = I_BlendFuzz(dest [fuzz_offset], fuzzalpha, truecolor_blend, invul_colormap);
        *dest2 = I_BlendFuzz(dest2[fuzz_offset], fuzzalpha, truecolor_blend, invul_colormap);
    }

    // Persist fuzz position
    fuzzpos = local_fuzzpos;
}


// -----------------------------------------------------------------------------
// R_DrawFuzzBWColumn
// Grayscale variant of the spectre fuzz (uses I_BlendDarkGrayscale), high detail.
//
// [PN] Adopted Woof!-style blocky rendering so grayscale fuzz scales with
// vid_resolution (leader-column draws, block-wide fill, viewport clamp).
// [PN] Micro-optimizations: hoisted constants (pitch, bounds), single top clamp
// + in-bounds guard, compact fuzzpos wrap, fewer array index recalculations.
// -----------------------------------------------------------------------------

void R_DrawFuzzBWColumn(void)
{
    // Bottom-row cutoff (as in original)
    const boolean cutoff = (dc_yh == viewheight - 1); // [crispy]
    if (cutoff)
        dc_yh = viewheight - 2;

    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Base destination
    pixel_t *restrict dest =
        ylookup[dc_yl] + columnofs[flipviewwidth[dc_x]];

    // Hoisted constants / caches
    const int *restrict const fuzzoffsetbase = fuzzoffset;
    int local_fuzzpos = fuzzpos;

    const int sh = SCREENHEIGHT;
    const pixel_t *restrict const vbuf_start = I_VideoBuffer;
    const pixel_t *restrict const vbuf_end   = I_VideoBuffer + SCREENAREA;
    const int fuzzwrap = FUZZTABLE;
    const int fuzzalpha = fuzz_alpha;
    const int block = (vid_resolution > 1) ? vid_resolution : 1;
    const int truecolor_blend = vid_truecolor;

    // --- Blocky mode for hi-res: rectangles aligned to the block grid ---
    if (block > 1)
    {
        // [PN] Slabs restart the block grid at their left edge so a fuzz block
        // can never straddle two workers' x ranges.
        const int grid_origin = r_slab_active ? r_slab_start : 0;
        if ((dc_x - grid_origin) % block)
            return;

        // Horizontal block width, clamped by the viewport or slab boundary
        const int x_in_view = flipviewwidth[dc_x];
        int fuzzblockwidth = scaledviewwidth - x_in_view;
        if (fuzzblockwidth > block) fuzzblockwidth = block;
        if (r_slab_active)
        {
            const int slab_remain = r_slab_end - dc_x;
            if (fuzzblockwidth > slab_remain) fuzzblockwidth = slab_remain;
        }
        if (fuzzblockwidth <= 0) return;

        // Lines to align with vertical block grid
        int grid_lines = block - (dc_yl % block);
        int remaining = count + 1;

        while (remaining > 0)
        {
            int write_lines = grid_lines;
            if (write_lines > remaining) write_lines = remaining;

            // Source sample (one row up/down per fuzzoffset)
            const int off = fuzzoffsetbase[local_fuzzpos];
            const pixel_t *restrict src = dest + off;

            // Top clamp + in-bounds guard
            if (src < vbuf_start) src = dest + sh - 1;
            if (src < vbuf_end)
            {
                const pixel_t blended = truecolor_blend ? I_BlendDarkGrayscale_32(*src, fuzzalpha) :
                                                          I_BlendDarkGrayscale_8(*src, fuzzalpha);

                // Fill rectangle: fuzzblockwidth columns × write_lines rows.
                for (int j = 0; j < fuzzblockwidth; ++j)
                {
                    pixel_t *col = dest + (size_t)j * sh;
                    for (int ly = 0; ly < write_lines; ++ly)
                        col[ly] = blended;
                }
            }

            // Advance vertically
            remaining -= write_lines;
            dest += write_lines;

            // Update fuzz position (compact wrap)
            if (++local_fuzzpos == fuzzwrap)
                local_fuzzpos = 0;

            grid_lines = block;
        }

        // Bottom cutoff: one extra horizontal strip
        if (cutoff)
        {
            const int fuzz_off = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
            const pixel_t blended = truecolor_blend ? I_BlendDarkGrayscale_32(dest[fuzz_off], fuzzalpha) :
                                                      I_BlendDarkGrayscale_8(dest[fuzz_off], fuzzalpha);
            for (int j = 0; j < fuzzblockwidth; ++j)
                dest[j * sh] = blended;
        }

        fuzzpos = local_fuzzpos;
        return;
    }

    // --- Classic path for vid_resolution == 1 ---
    int iterations = count + 1;
    while (iterations--)
    {
        const int off = fuzzoffsetbase[local_fuzzpos];
        const pixel_t *restrict src = dest + off;

        // Top clamp + in-bounds guard
        if (src < vbuf_start) src = dest + sh - 1;
        if (src < vbuf_end)
            *dest = truecolor_blend ? I_BlendDarkGrayscale_32(*src, fuzzalpha) :
                                      I_BlendDarkGrayscale_8(*src, fuzzalpha);

        // Update fuzz position (compact wrap)
        if (++local_fuzzpos == fuzzwrap)
            local_fuzzpos = 0;

        dest++;
    }

    // Bottom cutoff
    if (cutoff)
    {
        const int fuzz_offset = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
        *dest = truecolor_blend ? I_BlendDarkGrayscale_32(dest[fuzz_offset], fuzzalpha) :
                                  I_BlendDarkGrayscale_8(dest[fuzz_offset], fuzzalpha);
    }

    // Persist fuzz position
    fuzzpos = local_fuzzpos;
}



// -----------------------------------------------------------------------------
// R_DrawFuzzBWColumnLow
// Grayscale fuzz in low detail (two physical columns per logical x).
//
// [PN] Adopted Woof!-style blocky rendering with odd-scale–safe anchoring:
// leader if x%block==0 or (x+1)%block==0; draw from anchored column; clamp
// block width; preserve cutoff strip.
// [PN] Micro-optimizations: constants hoisted, reduced inner-loop branching,
// compact fuzzpos wrap, and hot pointers kept in registers.
// -----------------------------------------------------------------------------

void R_DrawFuzzBWColumnLow(void)
{
    // Bottom-row cutoff (as in original)
    const boolean cutoff = (dc_yh == viewheight - 1); // [crispy]
    if (cutoff)
        dc_yh = viewheight - 2;

    const int count = dc_yh - dc_yl;
    if (count < 0)
        return; // No pixels to draw

    // Low-detail doubles X: two physical columns per logical x
    const int x = dc_x << 1;

    // Dest pointers for classic path / bookkeeping
    pixel_t *restrict dest  = ylookup[dc_yl] + columnofs[flipviewwidth[x]];
    pixel_t *restrict dest2 = ylookup[dc_yl] + columnofs[flipviewwidth[x + 1]];

    // Hoisted constants / caches
    const int *restrict const fuzzoffsetbase = fuzzoffset;
    int local_fuzzpos = fuzzpos;

    const int sh = SCREENHEIGHT;
    const pixel_t *restrict const vbuf_start = I_VideoBuffer;
    const pixel_t *restrict const vbuf_end   = I_VideoBuffer + SCREENAREA;
    const int fuzzwrap = FUZZTABLE;
    const int fuzzalpha = fuzz_alpha;
    const int block = (vid_resolution > 1) ? vid_resolution : 1;
    const int truecolor_blend = vid_truecolor;

    // --- Blocky mode for hi-res: rectangles aligned to the block grid ---
    if (block > 1)
    {
        // [PN] Slabs restart the block grid at their left edge; low detail
        // works in physical x (dc_x << 1) and must clamp to the slab end too.
        const int grid_origin = r_slab_active ? (r_slab_start << 1) : 0;

        // Pick the block anchor among the two physical columns (x or x+1)
        int anchorShift = -1;
        if (((x - grid_origin) % block) == 0)
            anchorShift = 0;
        else if (((x + 1 - grid_origin) % block) == 0)
            anchorShift = 1;

        if (anchorShift < 0)
            return;

        const int x_anchor = x + anchorShift;

        // Draw pointer starts at the anchored column
        pixel_t *restrict draw =
            ylookup[dc_yl] + columnofs[flipviewwidth[x_anchor]];

        // Horizontal block width, clamped by the viewport or slab boundary
        const int x_in_view = flipviewwidth[x_anchor];
        int fuzzblockwidth = scaledviewwidth - x_in_view;
        if (fuzzblockwidth > block) fuzzblockwidth = block;
        if (r_slab_active)
        {
            const int slab_remain = (r_slab_end << 1) - x_anchor;
            if (fuzzblockwidth > slab_remain) fuzzblockwidth = slab_remain;
        }
        if (fuzzblockwidth <= 0) return;

        // Lines to align with the vertical block grid
        int grid_lines = block - (dc_yl % block);
        int remaining = count + 1;

        while (remaining > 0)
        {
            int write_lines = grid_lines;
            if (write_lines > remaining) write_lines = remaining;

            // Source sample (one row up/down per fuzzoffset)
            const int off = fuzzoffsetbase[local_fuzzpos];
            const pixel_t *restrict src = draw + off;

            // Top clamp + in-bounds guard
            if (src < vbuf_start) src = draw + sh - 1;
            if (src < vbuf_end)
            {
                const pixel_t blended = truecolor_blend ? I_BlendDarkGrayscale_32(*src, fuzzalpha) :
                                                          I_BlendDarkGrayscale_8(*src, fuzzalpha);

                // Fill rectangle: fuzzblockwidth columns × write_lines rows.
                for (int j = 0; j < fuzzblockwidth; ++j)
                {
                    pixel_t *col = draw + (size_t)j * sh;
                    for (int ly = 0; ly < write_lines; ++ly)
                        col[ly] = blended;
                }
            }

            // Advance vertically; keep dest/dest2 in step for cutoff bookkeeping
            remaining -= write_lines;
            draw  += write_lines;
            dest  += write_lines;
            dest2 += write_lines;

            // Update fuzz position (compact wrap)
            if (++local_fuzzpos == fuzzwrap)
                local_fuzzpos = 0;

            grid_lines = block;
        }

        // Bottom cutoff: one extra strip at the anchor
        if (cutoff)
        {
            const int fuzz_off = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
            const pixel_t blended = truecolor_blend ? I_BlendDarkGrayscale_32(draw[fuzz_off], fuzzalpha) :
                                                      I_BlendDarkGrayscale_8(draw[fuzz_off], fuzzalpha);
            for (int j = 0; j < fuzzblockwidth; ++j)
                draw[j * sh] = blended;
        }

        // Persist fuzz position and exit
        fuzzpos = local_fuzzpos;
        return;
    }

    // --- Classic path for vid_resolution == 1 (two physical columns) ---
    int iterations = count + 1;
    while (iterations--)
    {
        const int off = fuzzoffsetbase[local_fuzzpos];

        const pixel_t *restrict src1 = dest  + off;
        const pixel_t *restrict src2 = dest2 + off;

        // Top clamp + in-bounds guard
        if (src1 < vbuf_start) src1 = dest  + sh - 1;
        if (src2 < vbuf_start) src2 = dest2 + sh - 1;

        if (src1 < vbuf_end)
            *dest = truecolor_blend ? I_BlendDarkGrayscale_32(*src1, fuzzalpha) :
                                      I_BlendDarkGrayscale_8(*src1, fuzzalpha);
        if (src2 < vbuf_end)
            *dest2 = truecolor_blend ? I_BlendDarkGrayscale_32(*src2, fuzzalpha) :
                                       I_BlendDarkGrayscale_8(*src2, fuzzalpha);

        // Update fuzz position (compact wrap)
        if (++local_fuzzpos == fuzzwrap)
            local_fuzzpos = 0;

        dest++;
        dest2++;
    }

    // Bottom cutoff
    if (cutoff)
    {
        const int fuzz_offset = (fuzzoffsetbase[local_fuzzpos] - FUZZOFF) / 2;
        *dest  = truecolor_blend ? I_BlendDarkGrayscale_32(dest [fuzz_offset], fuzzalpha) :
                                   I_BlendDarkGrayscale_8(dest [fuzz_offset], fuzzalpha);
        *dest2 = truecolor_blend ? I_BlendDarkGrayscale_32(dest2[fuzz_offset], fuzzalpha) :
                                   I_BlendDarkGrayscale_8(dest [fuzz_offset], fuzzalpha);
    }

    // Restore fuzz position
    fuzzpos = local_fuzzpos;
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
        *dest++ = brightmap[s] ? colormap1[t] : colormap0[t];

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

        *dest++  = index;
        *dest2++ = index;

        frac += fracstep;
    }
}

//
// R_InitTranslationTables
// Creates the translation tables to map
//  the green color ramp to gray, brown, red.
// Assumes a given structure of the PLAYPAL.
// Could be read from a lump instead.
//

void R_InitTranslationTables (void)
{
    // Allocate translation tables
    translationtables = Z_Malloc(256 * 3, PU_STATIC, 0);

    // translate just the 16 green colors
    for (int i=0 ; i<256 ; i++)
    {
        if (i >= 0x70 && i<= 0x7f)
        {
            // map green ramp to gray, brown, red
            const int offset = i & 0xf;  // [PN] Precalculate value

            translationtables[i] = 0x60 + offset;
            translationtables [i+256] = 0x40 + offset;
            translationtables [i+512] = 0x20 + offset;
        }
        else
        {
            // Keep all other colors as is.
            translationtables[i] = translationtables[i+256] 
            = translationtables[i+512] = i;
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
// [PN] Transposed backbuffer: columnofs[x] is now the column base offset
// (x * SCREENHEIGHT), ylookup[y] the in-column row offset, so
// ylookup[yl] + columnofs[x] still addresses pixel (x, y).
// -----------------------------------------------------------------------------

void R_InitBuffer(int width, int height)
{
    int i;

    // [PN] Handle resize: calculate horizontal offset (viewwindowx).
    viewwindowx = (SCREENWIDTH - width) >> 1;
    viewwindowx -= viewwindowx % vid_resolution;

    // [PN] Column base offsets in transposed memory.
    for (i = 0; i < width; i++) 
    {
        columnofs[i] = (viewwindowx + i) * SCREENHEIGHT;
    }

    // [PN] Calculate vertical offset (viewwindowy).
    viewwindowy = (width == SCREENWIDTH) ? 0 : (SCREENHEIGHT - SBARHEIGHT - height) >> 1;

    // [PN] Keep the offset aligned to the renderer scale: the bezel patches are
    // drawn in unscaled coordinates and must land exactly on the view edges,
    // otherwise a one pixel strip of the background shows up at vid_resolution
    // higher than 1.
    viewwindowy -= viewwindowy % vid_resolution;

    // [PN] Precalculate row pointers (offset within the transposed column).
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

// [PN] R_UpdateViewBuffer: refresh column row pointers; ylookup[] embeds I_VideoBuffer.

void R_UpdateViewBuffer (void)
{
    for (int i = 0; i < viewheight; i++)
    {
        ylookup[i] = I_VideoBuffer + (i + viewwindowy);
    }
}

// -----------------------------------------------------------------------------
// R_FillBackScreen
// Fills the back screen with a pattern for variable screen sizes.
// Also draws a beveled edge.
// [PN] Optimized for readability and reduced code duplication.
//      Pre-cache patches and precompute commonly used values to improve efficiency.
// -----------------------------------------------------------------------------

void R_FillBackScreen (void)
{
    // If we are running full screen, there is no need to do any of this,
    // and the background buffer can be freed if it was previously in use.
    if (scaledviewwidth == SCREENWIDTH)
    {
        return;
    }

    // Allocate the background buffer if necessary
    if (background_buffer == NULL)
    {
        const int size = SCREENAREA;
        background_buffer = Z_Malloc(size * sizeof(*background_buffer), PU_STATIC, 0);
    }

    // [PN] Use background buffer for drawing
    V_UseBuffer(background_buffer);

    // [PN] Cache the background texture and fill the screen
    const byte *src = W_CacheLumpName(DEH_String(gamemode == commercial ? "GRNROCK" : "FLOOR7_2"), PU_CACHE); 
    pixel_t *dest = background_buffer;

    // [PN] Pre-cache patches for border drawing
    patch_t *patch_top = W_CacheLumpName(DEH_String("brdr_t"), PU_CACHE);
    patch_t *patch_bottom = W_CacheLumpName(DEH_String("brdr_b"), PU_CACHE);
    patch_t *patch_left = W_CacheLumpName(DEH_String("brdr_l"), PU_CACHE);
    patch_t *patch_right = W_CacheLumpName(DEH_String("brdr_r"), PU_CACHE);
    patch_t *patch_tl = W_CacheLumpName(DEH_String("brdr_tl"), PU_CACHE);
    patch_t *patch_tr = W_CacheLumpName(DEH_String("brdr_tr"), PU_CACHE);
    patch_t *patch_bl = W_CacheLumpName(DEH_String("brdr_bl"), PU_CACHE);
    patch_t *patch_br = W_CacheLumpName(DEH_String("brdr_br"), PU_CACHE);

    // [PN] Precompute commonly used values
    const int view_x = viewwindowx / vid_resolution;
    const int view_y = viewwindowy / vid_resolution;
    const int scaledwidth = scaledviewwidth / vid_resolution;
    const int viewheight_res = viewheight / vid_resolution;

    // [crispy] Unified flat filling function
    V_FillFlat(0, SCREENHEIGHT - SBARHEIGHT, 0, SCREENWIDTH, src, dest);

    // [PN] Draw top and bottom borders
    for (int x = 0; x < scaledwidth; x += 8)
    {
        V_DrawPatch(view_x + x - WIDESCREENDELTA, view_y - 8, patch_top);
        V_DrawPatch(view_x + x - WIDESCREENDELTA, view_y + viewheight_res, patch_bottom);
    }

    // [PN] Draw left and right borders
    for (int y = 0; y < viewheight_res; y += 8)
    {
        V_DrawPatch(view_x - 8 - WIDESCREENDELTA, view_y + y, patch_left);
        V_DrawPatch(view_x + scaledwidth - WIDESCREENDELTA, view_y + y, patch_right);
    }

    // [PN] Draw corners
    V_DrawPatch(view_x - 8 - WIDESCREENDELTA, view_y - 8, patch_tl);
    V_DrawPatch(view_x + scaledwidth - WIDESCREENDELTA, view_y - 8, patch_tr);
    V_DrawPatch(view_x - 8 - WIDESCREENDELTA, view_y + viewheight_res, patch_bl);
    V_DrawPatch(view_x + scaledwidth - WIDESCREENDELTA, view_y + viewheight_res, patch_br);

    // [PN] Restore the previous buffer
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

    const int avail = SCREENHEIGHT - SBARHEIGHT;
    const int top = (avail - viewheight) / 2;
    const int side = (SCREENWIDTH - scaledviewwidth) / 2;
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
// Slab rasterization
// [PN] Wall and sky columns call R_QueueColumn(); slab contexts draw them inline.
// -----------------------------------------------------------------------------

void R_QueueColumn (void)
{
    colfunc();
}
