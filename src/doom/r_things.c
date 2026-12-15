//
// Copyright(C) 1993-1996 Id Software, Inc.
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


#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "doomstat.h"
#include "deh_main.h"
#include "i_swap.h"
#include "i_system.h"
#include "r_local.h"
#include "i_threads.h"
#include "r_collight.h"
#include "v_trans.h" // [crispy] colored blood sprites
#include "z_zone.h"
#include "v_video.h" // [JN] translucency tables

#include "id_func.h"


#define MINZ				(FRACUNIT*4)
#define MAXZ				(FRACUNIT*8192)
#define BASEYCENTER			(ORIGHEIGHT/2)
#define SPRITE_SHADOW_Y_SCALE       (FRACUNIT / 10)


fixed_t pspritescale;
fixed_t pspriteiscale;

static lighttable_t **spritelights;
static int spritecolorbank;

// constant arrays used for psprite clipping and initializing clipping
int negonearray[MAXWIDTH];       // [crispy] 32-bit integer math
int screenheightarray[MAXWIDTH]; // [crispy] 32-bit integer math

// variables used to look up and range check thing_t sprites patches
spritedef_t *sprites;
int    numsprites;
static spriteframe_t sprtemp[29];
static int            maxframe;
static const char    *spritename;

static size_t num_vissprite, num_vissprite_alloc, num_vissprite_ptrs; // killough
static vissprite_t *vissprites, **vissprite_ptrs;                     // killough

typedef struct drawseg_xrange_item_s
{
    short x1, x2;
    drawseg_t *user;
} drawseg_xrange_item_t;

typedef struct drawsegs_xrange_s
{
    drawseg_xrange_item_t *items;
    int count;
} drawsegs_xrange_t;

#define DS_RANGES_COUNT 3
static drawsegs_xrange_t drawsegs_xranges[DS_RANGES_COUNT];
static const drawseg_xrange_item_t *drawsegs_xrange;
static unsigned int drawsegs_xrange_size = 0;
static int drawsegs_xrange_count = 0;

// [PN] Nearby sprite queue (Woof-style idea adapted for vanilla sector links).
static mobj_t **nearby_sprites = NULL;
static size_t nearby_sprites_count = 0;
static size_t nearby_sprites_capacity = 0;
static mobj_t **nearby_sprites_seen = NULL;
static size_t nearby_sprites_seen_size = 0;
static unsigned int *nearby_adj_marks = NULL;
static size_t nearby_adj_marks_size = 0;
static unsigned int nearby_adj_mark_id = 1;


// -----------------------------------------------------------------------------
// R_NearbyHashPtr
// [PN] Hash helper for pointer keys in nearby sprite dedup table.
// -----------------------------------------------------------------------------

static inline size_t R_NearbyHashPtr(const void *ptr)
{
    uintptr_t x = (uintptr_t) ptr;
    x >>= 4;
    x ^= x >> 16;
    return (size_t) x;
}

// -----------------------------------------------------------------------------
// R_NearbyRebuildSeenTable
// [PN] Rebuilds open-addressing set used for O(1) nearby sprite dedup.
// -----------------------------------------------------------------------------

static void R_NearbyRebuildSeenTable(size_t new_size)
{
    nearby_sprites_seen = I_Realloc(nearby_sprites_seen,
                                    new_size * sizeof(*nearby_sprites_seen));
    memset(nearby_sprites_seen, 0, new_size * sizeof(*nearby_sprites_seen));
    nearby_sprites_seen_size = new_size;

    for (size_t i = 0; i < nearby_sprites_count; ++i)
    {
        mobj_t *thing = nearby_sprites[i];
        const size_t mask = nearby_sprites_seen_size - 1;
        size_t pos = R_NearbyHashPtr(thing) & mask;

        while (nearby_sprites_seen[pos] != NULL)
        {
            pos = (pos + 1) & mask;
        }

        nearby_sprites_seen[pos] = thing;
    }
}

// -----------------------------------------------------------------------------
// R_NearbySeenInsert
// [PN] Inserts sprite pointer into dedup set; returns false if already present.
// -----------------------------------------------------------------------------

static boolean R_NearbySeenInsert(mobj_t *const thing)
{
    if (nearby_sprites_seen_size == 0)
    {
        R_NearbyRebuildSeenTable(128);
    }
    else if ((nearby_sprites_count + 1) * 4 >= nearby_sprites_seen_size * 3)
    {
        R_NearbyRebuildSeenTable(nearby_sprites_seen_size * 2);
    }

    const size_t mask = nearby_sprites_seen_size - 1;
    size_t pos = R_NearbyHashPtr(thing) & mask;

    while (nearby_sprites_seen[pos] != NULL)
    {
        if (nearby_sprites_seen[pos] == thing)
        {
            return false;
        }

        pos = (pos + 1) & mask;
    }

    nearby_sprites_seen[pos] = thing;
    return true;
}

// -----------------------------------------------------------------------------
// R_NearbyEnsureAdjMarkTable
// [PN] Ensures temporary per-source-sector adjacent-sector mark table exists.
// -----------------------------------------------------------------------------

static void R_NearbyEnsureAdjMarkTable(void)
{
    if (nearby_adj_marks_size >= (size_t) numsectors)
    {
        return;
    }

    const size_t old_size = nearby_adj_marks_size;
    nearby_adj_marks = I_Realloc(nearby_adj_marks, (size_t) numsectors * sizeof(*nearby_adj_marks));
    memset(nearby_adj_marks + old_size, 0,
           ((size_t) numsectors - old_size) * sizeof(*nearby_adj_marks));
    nearby_adj_marks_size = (size_t) numsectors;
}

// -----------------------------------------------------------------------------
// R_NearbyBeginAdjPass
// [PN] Starts a new "seen adjacent sectors" pass for current source sector.
// -----------------------------------------------------------------------------

static void R_NearbyBeginAdjPass(void)
{
    nearby_adj_mark_id++;

    if (nearby_adj_mark_id == 0)
    {
        memset(nearby_adj_marks, 0, nearby_adj_marks_size * sizeof(*nearby_adj_marks));
        nearby_adj_mark_id = 1;
    }
}

// -----------------------------------------------------------------------------
// R_SetSpriteLightsForSector
// [PN] Recomputes sprite light table for a specific sector.
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// R_SpriteSectorColormap
// [PN] Fast path for sectors without colored lighting (bank 0).
// -----------------------------------------------------------------------------

static inline lighttable_t *R_SpriteSectorColormap(const lighttable_t *base)
{
    return spritecolorbank ? R_ColLight_Apply(spritecolorbank, base)
                           : (lighttable_t *)base;
}

static void R_SetSpriteLightsForSector(const sector_t *const sec)
{
    const int lightnum = BETWEEN(0, LIGHTLEVELS - 1, (sec->lightlevel >> LIGHTSEGSHIFT)
                       + (extralight * LIGHTBRIGHT));
    spritelights = scalelight[lightnum];
    spritecolorbank = sec->lightbank;
}

// -----------------------------------------------------------------------------
// R_NearbyPushSprite
// [PN] Adds a sprite to nearby queue once (deduplicated by pointer).
// -----------------------------------------------------------------------------

static void R_NearbyPushSprite(mobj_t *const thing)
{
    if (!R_NearbySeenInsert(thing))
    {
        return;
    }

    if (nearby_sprites_count >= nearby_sprites_capacity)
    {
        nearby_sprites_capacity = nearby_sprites_capacity ? nearby_sprites_capacity * 2 : 128;
        nearby_sprites = I_Realloc(nearby_sprites, nearby_sprites_capacity * sizeof(*nearby_sprites));
    }

    nearby_sprites[nearby_sprites_count++] = thing;
}


// -----------------------------------------------------------------------------
// R_InstallSpriteLump
// Local function for R_InitSprites.
// -----------------------------------------------------------------------------

static void R_InstallSpriteLump (int lump, unsigned frame, char rot, boolean flipped)
{
    // [crispy] support 16 sprite rotations
    unsigned rotation = (rot >= 'A') ? rot - 'A' + 10 : (rot >= '0') ? rot - '0' : 17;

    if (frame >= 29 || rotation > 16) // [crispy] support 16 sprite rotations
    {
        I_Error("R_InstallSpriteLump: Bad frame characters in lump %i", lump);
    }

    if ((int)frame > maxframe)
        maxframe = frame;

    if (rotation == 0)
    {
        // the lump should be used for all rotations
        // [crispy] make non-fatal
        if (sprtemp[frame].rotate == false)
        {
            fprintf (stderr, "R_InitSprites: Sprite %s frame %c has "
                             "multip rot=0 lump\n", spritename, 'A'+frame);
        }

        // [crispy] make non-fatal
        if (sprtemp[frame].rotate == true)
        {
            fprintf (stderr, "R_InitSprites: Sprite %s frame %c has rotations "
		                      "and a rot=0 lump\n", spritename, 'A'+frame);
        }

        for (int r = 0 ; r < 8 ; r++)
        {
            // [crispy] only if not yet substituted
            if (sprtemp[frame].lump[r] == -1)
            {
                sprtemp[frame].lump[r] = lump - firstspritelump;
                sprtemp[frame].flip[r] = (byte)flipped;
                sprtemp[frame].rotate = false;
            }
        }
        return;
    }

    // the lump is only used for one rotation
    if (sprtemp[frame].rotate == false)
    {
        I_Error ("R_InitSprites: Sprite %s frame %c has rotations "
                 "and a rot=0 lump", spritename, 'A'+frame);
    }

    sprtemp[frame].rotate = true;

    // make 0 based
    rotation--;

    if (sprtemp[frame].lump[rotation] != -1)
    {
        I_Error ("R_InitSprites: Sprite %s : %c : %c "
                 "has two lumps mapped to it",
                 spritename, 'A'+frame, '1'+rotation);
    }

    sprtemp[frame].lump[rotation] = lump - firstspritelump;
    sprtemp[frame].flip[rotation] = (byte)flipped;
}

// -----------------------------------------------------------------------------
// R_InitSpriteDefs
// [PN] Initializes the sprite rotation matrices from a NULL-terminated list
// of sprite base names (exactly 4 characters each).
//
// Each sprite lump must follow the naming convention:
//   "NAMEFR", where:
//     - NAME is the 4-character sprite ID,
//     - F is a letter 'A'-'Z' indicating the frame,
//     - R is a digit '0'-'9' indicating the rotation (0 = no rotations).
//
// Flippable sprites can have an additional pair "FR" appended.
// The function will install lumps into temporary frame storage, validate
// completeness (especially for rotation sets), and copy finalized data
// into the engine's internal sprite table.
//
// This function is called only once at startup.
// It will print warnings for incomplete definitions and abort on fatal errors.
//
// Optimized:
// - Removed redundant string scans and pointer arithmetic
// - Reduced cache thrashing and per-lump overhead
// - Replaced strncasecmp with direct prefix comparison
// -----------------------------------------------------------------------------

static void R_InitSpriteDefs (const char **namelist)
{
    // Count how many sprite names are provided
    for (numsprites = 0; namelist[numsprites]; numsprites++) {}

    if (!numsprites)
        return;

    sprites = Z_Malloc(numsprites * sizeof(*sprites), PU_STATIC, NULL);

    int frame, rotation, patched;
    // Set the lump scan range
    const int start = firstspritelump - 1;
    const int end   = lastspritelump + 1;

    for (int i = 0; i < numsprites; i++)
    {
        spritename = DEH_String(namelist[i]);  // Apply DEH patching if active

        // Reset temporary storage for this sprite's frames
        memset(sprtemp, -1, sizeof(sprtemp));
        maxframe = -1;

        // Scan all lumps, matching the 4-character sprite name prefix
        for (int l = start + 1; l < end; l++)
        {
            const char *lname = lumpinfo[l]->name;

            // Compare first 4 chars as a 32-bit word for speed
            if (*(const uint32_t *)lname != *(const uint32_t *)spritename)
                continue;

            // Parse first frame/rotation pair
            frame    = lname[4] - 'A';
            rotation = lname[5];
            patched = (gameversion > exe_doom_1_2 && modifiedgame) ? W_GetNumForName(lname) : l;
            R_InstallSpriteLump(patched, frame, rotation, false);

            // If there's a second frame/rotation pair, install it as flipped
            if (lname[6])
            {
                frame    = lname[6] - 'A';
                rotation = lname[7];
                R_InstallSpriteLump(l, frame, rotation, true);
            }
        }

        // If no valid frames were found, skip to the next sprite
        if (maxframe == -1)
        {
            sprites[i].numframes = 0;
            continue;
        }

        maxframe++;

        // Validate all frames for this sprite
        for (frame = 0; frame < maxframe; frame++)
        {
            switch ((int)sprtemp[frame].rotate)
            {
                case -1:
                    // No rotations at all for this frame - report but do not abort
                    fprintf(stderr, "R_InitSprites: No patches found for %s frame %c\n",
                            spritename, frame + 'A');
                    break;

                case 0:
                    // Single rotation (0), valid
                    break;

                case 1:
                    // Expect full 8 rotations — ensure they're all present
                    for (rotation = 0; rotation < 8; rotation++)
                    {
                        if (sprtemp[frame].lump[rotation] == -1)
                        {
                            I_Error("R_InitSprites: Sprite %s frame %c is missing rotations",
                                    spritename, frame + 'A');
                        }
                    }

                    // [crispy] Extended check: test for additional rotations up to 16
                    sprtemp[frame].rotate = 2;

                    for (; rotation < 16; rotation++)
                    {
                        if (sprtemp[frame].lump[rotation] == -1)
                        {
                            sprtemp[frame].rotate = 1;  // Not all extended rotations found
                            break;
                        }
                    }
                    break;
            }
        }

        // Finalize this sprite: allocate permanent storage and copy data in
        sprites[i].numframes = maxframe;
        sprites[i].spriteframes = Z_Malloc(maxframe * sizeof(spriteframe_t), PU_STATIC, NULL);
        memcpy(sprites[i].spriteframes, sprtemp, maxframe * sizeof(spriteframe_t));
    }
}

// -----------------------------------------------------------------------------
// R_InitSprites
// Called at program start.
// -----------------------------------------------------------------------------

void R_InitSprites (const char **namelist)
{
    for (int i = 0 ; i < SCREENWIDTH ; i++)
    {
        negonearray[i] = -1;
    }

    R_InitSpriteDefs (namelist);
}

// -----------------------------------------------------------------------------
// R_ClearSprites
// Called at frame start.
// -----------------------------------------------------------------------------

void R_ClearSprites (void)
{
    num_vissprite = 0;  // [JN] killough
    nearby_sprites_count = 0;

    if (nearby_sprites_seen_size > 0)
    {
        memset(nearby_sprites_seen, 0,
               nearby_sprites_seen_size * sizeof(*nearby_sprites_seen));
    }
}

// -----------------------------------------------------------------------------
// R_NewVisSprite
// -----------------------------------------------------------------------------

static vissprite_t *const R_NewVisSprite (void)
{
    if (num_vissprite >= num_vissprite_alloc)   // [JN] killough
    {
        size_t num_vissprite_alloc_prev = num_vissprite_alloc;
        num_vissprite_alloc = num_vissprite_alloc ? num_vissprite_alloc*2 : 128;
        vissprites = I_Realloc(vissprites,num_vissprite_alloc*sizeof(*vissprites));

        // [JN] Andrey Budko: set all fields to zero
        memset(vissprites + num_vissprite_alloc_prev, 0,
            (num_vissprite_alloc - num_vissprite_alloc_prev)*sizeof(*vissprites));
    }

    return vissprites + num_vissprite++;
}

// -----------------------------------------------------------------------------
// R_DrawMaskedColumn
// Used for sprites and masked mid textures.
// Masked means: partly transparent, i.e. stored in posts/runs of opaque pixels.
// -----------------------------------------------------------------------------

int *mfloorclip;    // [crispy] 32-bit integer math
int *mceilingclip;  // [crispy] 32-bit integer math

R_TLS fixed_t spryscale;
R_TLS int64_t sprtopscreen; // [crispy] 64-bit integer math

// [PN] Cache projected post runs for repeated columns of magnified sprites.
typedef struct
{
    int yl, yh;
    const byte *src;
    fixed_t texmid;
} sprun_t;

#define SPRUN_MAX 256
static R_TLS sprun_t sprun[SPRUN_MAX];
static R_TLS int sprun_count = -1;         // -1: cold, -2: do not cache
static R_TLS const byte *sprun_col;
static R_TLS fixed_t sprun_scale;
static R_TLS fixed_t sprun_iscale;
static R_TLS fixed_t sprun_texmid;
static R_TLS int64_t sprun_top;

// [PN] Previous column state for exact opaque-column replication.
static R_TLS int sprun_prev_x = -2;
static R_TLS int sprun_prev_floor, sprun_prev_ceil;
static R_TLS lighttable_t *sprun_prev_cm0, *sprun_prev_cm1;
static R_TLS const byte *sprun_prev_bm;

static inline void R_RememberSprunColumn(int floor_clip, int ceiling_clip)
{
    sprun_prev_x = dc_x;
    sprun_prev_floor = floor_clip;
    sprun_prev_ceil = ceiling_clip;
    sprun_prev_cm0 = dc_colormap[0];
    sprun_prev_cm1 = dc_colormap[1];
    sprun_prev_bm = dc_brightmap;
}

static inline boolean R_CanCopySprunColumn(int floor_clip, int ceiling_clip)
{
    return colfunc == basecolfunc
        && dc_x == sprun_prev_x + 1
        && floor_clip == sprun_prev_floor
        && ceiling_clip == sprun_prev_ceil
        && dc_colormap[0] == sprun_prev_cm0
        && dc_colormap[1] == sprun_prev_cm1
        && dc_brightmap == sprun_prev_bm;
}

static void R_CopySprunColumn(int floor_clip, int ceiling_clip)
{
    const int x = detailshift ? (dc_x << 1) : dc_x;
    const int prevofs = columnofs[flipviewwidth[detailshift ? (sprun_prev_x << 1) : sprun_prev_x]];
    const int ofs1 = columnofs[flipviewwidth[x]];
    const int ofs2 = columnofs[flipviewwidth[x + 1]];
    int run_yl = 0, run_yh = -1;

    // [PN] Merge touching projected posts to minimize memcpy calls.
    for (int i = 0; i < sprun_count; i++)
    {
        int yl = MAX(sprun[i].yl, ceiling_clip + 1);
        int yh = MIN(sprun[i].yh, floor_clip - 1);

        if (yl > yh)
            continue;

        if (run_yh >= 0 && yl <= run_yh + 1)
        {
            if (yh > run_yh)
                run_yh = yh;
            continue;
        }

        if (run_yh >= run_yl)
        {
            const size_t bytes = (size_t)(run_yh - run_yl + 1) * sizeof(pixel_t);

            memcpy(ylookup[run_yl] + ofs1, ylookup[run_yl] + prevofs, bytes);

            if (detailshift)
                memcpy(ylookup[run_yl] + ofs2, ylookup[run_yl] + prevofs, bytes);
        }

        run_yl = yl;
        run_yh = yh;
    }

    if (run_yh >= run_yl)
    {
        const size_t bytes = (size_t)(run_yh - run_yl + 1) * sizeof(pixel_t);

        memcpy(ylookup[run_yl] + ofs1, ylookup[run_yl] + prevofs, bytes);

        if (detailshift)
            memcpy(ylookup[run_yl] + ofs2, ylookup[run_yl] + prevofs, bytes);
    }
}

void R_DrawMaskedColumn (const column_t *const column)
{
    int64_t topscreen;    // [crispy] 64-bit integer math
    int64_t bottomscreen; // [crispy] 64-bit integer math
    fixed_t basetexturemid;
    int     top = -1;

    // [PN] Cache global variables to reduce memory access latency
    const int floor_clip = mfloorclip[dc_x];
    const int ceiling_clip = mceilingclip[dc_x];
    const byte *cur_column = (const byte *)column;
    const fixed_t l_scale = spryscale;
    const int64_t l_sprtopscreen = sprtopscreen;

    basetexturemid = dc_texturemid;
    dc_texheight = 0;  // [crispy] Tutti-Frutti fix

    const boolean same_key = (cur_column == sprun_col
                           &&  l_scale == sprun_scale
                           &&  dc_iscale == sprun_iscale
                           &&  basetexturemid == sprun_texmid
                           &&  l_sprtopscreen == sprun_top);

    if (same_key && sprun_count >= 0)
    {
        // [PN] Exact opaque repeat: copy the adjacent framebuffer column.
        if (R_CanCopySprunColumn(floor_clip, ceiling_clip))
        {
            R_CopySprunColumn(floor_clip, ceiling_clip);
            sprun_prev_x = dc_x;
            return;
        }

        // [PN] Replay cached runs with fresh clipping for this column.
        for (int i = 0; i < sprun_count; i++)
        {
            int yl = sprun[i].yl;
            int yh = sprun[i].yh;

            if (yh >= floor_clip)
                yh = floor_clip - 1;
            if (yl <= ceiling_clip)
                yl = ceiling_clip + 1;

            if (yl <= yh)
            {
                dc_yl = yl;
                dc_yh = yh;
                dc_source = sprun[i].src;
                dc_texturemid = sprun[i].texmid;
                colfunc();
            }
        }

        dc_texturemid = basetexturemid;

        R_RememberSprunColumn(floor_clip, ceiling_clip);
        return;
    }

    // [PN] Second visit of the same key starts caching; a new key resets it.
    boolean caching = false;

    if (same_key)
    {
        if (sprun_count == -1)
        {
            caching = true;
            sprun_count = 0;
        }
    }
    else
    {
        sprun_col = cur_column;
        sprun_scale = l_scale;
        sprun_iscale = dc_iscale;
        sprun_texmid = basetexturemid;
        sprun_top = l_sprtopscreen;
        sprun_count = -1;
    }

    for (;;)
    {
        const column_t *const col = (const column_t *)cur_column;

        if (col->topdelta == 0xff)
        {
            break;
        }

        // [crispy] support for DeePsea tall patches
        if (col->topdelta <= top)
        {
            top += col->topdelta;
        }
        else
        {
            top = col->topdelta;
        }

        // [PN] Calculate screen coordinates using cached scale
        int64_t scale_top = (int64_t)l_scale * top;
        topscreen = l_sprtopscreen + scale_top;
        bottomscreen = topscreen + (int64_t)l_scale * col->length;

        int yl = (int)((topscreen + FRACUNIT - 1) >> FRACBITS); // [crispy] 64-bit integer math
        int yh = (int)((bottomscreen - 1) >> FRACBITS); // [crispy] 64-bit integer math

        // [PN] Record unclipped run geometry for repeat columns.
        if (caching)
        {
            if (sprun_count < SPRUN_MAX)
            {
                sprun[sprun_count].yl = yl;
                sprun[sprun_count].yh = yh;
                sprun[sprun_count].src = cur_column + 3;
                sprun[sprun_count].texmid = basetexturemid - (top << FRACBITS);
                sprun_count++;
            }
            else
            {
                // [PN] Too many posts (pathological tall patch): never cache.
                caching = false;
                sprun_count = -2;
            }
        }

        // [PN] Use cached clip values for faster comparison
        if (yh >= floor_clip)
        {
            yh = floor_clip - 1;
        }
        if (yl <= ceiling_clip)
        {
            yl = ceiling_clip + 1;
        }

        if (yl <= yh)
        {
            dc_yl = yl;
            dc_yh = yh;
            dc_source = (byte *)col + 3;
            dc_texturemid = basetexturemid - (top << FRACBITS);

            // Drawn by either R_DrawColumn or (SHADOW) R_DrawFuzzColumn.
            colfunc();
        }

        // [PN] Advance pointer using byte arithmetic
        cur_column = cur_column + col->length + 4;
    }

    dc_texturemid = basetexturemid;
    R_RememberSprunColumn(floor_clip, ceiling_clip);
}

// -----------------------------------------------------------------------------
// R_SpriteColumnColormap
//  [PN] Selects a lighting colormap for a single sprite screen column based
//  on the sector lightlevel at the world position that this column "hits".
// -----------------------------------------------------------------------------

inline static lighttable_t *const R_SpriteColumnColormap(const vissprite_t *const vis,
                                                         const int x,
                                                         lighttable_t *const fallback)
{
    const mobj_t *const thing = vis->thing;

    if (thing == NULL || fallback == NULL || fixedcolormap || (thing->frame & FF_FULLBRIGHT))
        return fallback;

    const fixed_t xscale = vis->scale >> detailshift;

    if (xscale <= 0)
        return fallback;

    const fixed_t invxscale = FixedDiv(FRACUNIT, xscale);
    const fixed_t tz = FixedMul(projection, invxscale);
    const fixed_t tx = FixedMul((x << FRACBITS) - centerxfrac, invxscale);
    
    const fixed_t worldx = viewx + FixedMul(tz, viewcos) + FixedMul(tx, viewsin);
    const fixed_t worldy = viewy + FixedMul(tz, viewsin) - FixedMul(tx, viewcos);

    const sector_t *const sec = R_PointInSubsector(worldx, worldy)->sector;
    const int lightnum = BETWEEN(0, LIGHTLEVELS - 1,
                                 (sec->lightlevel >> LIGHTSEGSHIFT)
                                 + (extralight * LIGHTBRIGHT));

    int index = (xscale / vid_resolution) >> (LIGHTSCALESHIFT - detailshift);

    if (index >= MAXLIGHTSCALE)
        index  = MAXLIGHTSCALE - 1;

    const lighttable_t *const base = scalelight[lightnum][index];
    return sec->lightbank ? R_ColLight_Apply(sec->lightbank, base)
                          : (lighttable_t *)base;
}

// -----------------------------------------------------------------------------
// R_DrawVisSprite
//  mfloorclip and mceilingclip should also be set.
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// R_SpriteColumns
//  [PN] Draws sprite columns [c0, c1) of one vissprite (thread-safe).
// -----------------------------------------------------------------------------

typedef struct
{
    const vissprite_t *vis;
    const byte        *patch;
    int                x1;
    fixed_t            startfrac;
    fixed_t            xiscale;
    fixed_t            abs_xiscale;
    lighttable_t      *base_colormap;
    boolean            allow_light;
} rsprite_job_t;

// -----------------------------------------------------------------------------
// R_ResetSprunState
//  [PN] A worker range must not reuse sprun state left from another column
//  range: its first column is always drawn from scratch.
// -----------------------------------------------------------------------------

void R_ResetSprunState (void)
{
    sprun_count = -1;
    sprun_col = NULL;
    sprun_prev_x = -2;
}


static void R_SpriteColumns (void *userdata, const int c0, const int c1)
{
    R_ResetSprunState();
    const rsprite_job_t *const job = (const rsprite_job_t *)userdata;
    const vissprite_t *const vis = job->vis;
    const patch_t *const ppatch = (const patch_t *)job->patch;
    fixed_t frac = job->startfrac + (fixed_t)c0 * job->xiscale;

    dc_iscale = job->abs_xiscale >> detailshift;
    dc_texturemid = vis->texturemid;
    spryscale = vis->scale;
    sprtopscreen = centeryfrac - FixedMul(dc_texturemid, spryscale);
    dc_colormap[0] = vis->colormap[0];
    dc_colormap[1] = vis->colormap[1];
    dc_brightmap = vis->brightmap;

    for (int i = c0; i < c1; i++)
    {
        dc_x = job->x1 + i;
        const int texturecolumn = frac >> FRACBITS;

        if (job->allow_light)
            dc_colormap[0] = R_SpriteColumnColormap(vis, dc_x, job->base_colormap);

        const column_t *const column = (const column_t *)((const byte *)ppatch
                                     + LONG(ppatch->columnofs[texturecolumn]));

        R_DrawMaskedColumn(column);
        frac += job->xiscale;
    }
}


static void R_DrawVisSprite (const vissprite_t *const vis)
{
    const patch_t *const patch = W_CacheLumpNum(vis->patch + firstspritelump, PU_CACHE);
#ifdef RANGECHECK
    const int patch_width = SHORT(patch->width);
#endif

    // [crispy] brightmaps for select sprites
    dc_colormap[0] = vis->colormap[0];
    dc_colormap[1] = vis->colormap[1];
    dc_brightmap = vis->brightmap;

    if (!dc_colormap[0])
    {
        // NULL colormap = shadow draw
        // [JN] Which function used to draw fuzz?
        colfunc = (vis_improved_fuzz == 3) ? fuzzbwcolfunc  // Grayscale
                                           : fuzzcolfunc;   // Normal or improved
    }
    // [JN] Translucent fuzz.
    else if (vis->mobjflags & MF_SHADOW && vis_improved_fuzz == 2)
    {
        if (vis->mobjflags & MF_TRANSLATION)
        {
            colfunc = transtlfuzzcolfunc;
            dc_translation = translationtables - 256
                           + ((vis->mobjflags & MF_TRANSLATION) >> (MF_TRANSSHIFT - 8));
        }
        else
        {
            colfunc = fuzztlcolfunc;
        }
    }
    else if (vis->mobjflags & MF_TRANSLATION)
    {
        colfunc = transcolfunc;
        dc_translation = translationtables - 256
                       + ((vis->mobjflags & MF_TRANSLATION) >> (MF_TRANSSHIFT - 8));
    }
    // [crispy] color-translated sprites (i.e. blood)
    else if (vis->translation)
    {
        colfunc = transcolfunc;
        dc_translation = vis->translation;
    }
    // [crispy] translucent sprites
    else if (vis_translucency && vis->mobjflags & MF_TRANSLUCENT)
    {
        // [JN] Set to "Additive" blending if this option is enabled.
        if (vis->brightframe && vis_translucency == 1)
            colfunc = tladdcolfunc;
        else
            colfunc = tlcolfunc;
    }

    // [PN] Per-column lighting
    const boolean allow_vis_sprite_light = vis_sprite_light;
    const fixed_t xiscale = vis->xiscale;
    const fixed_t abs_xiscale = abs(xiscale);
    lighttable_t *const base_colormap = vis->colormap[0];
    const mobj_t *const thing = vis->thing;
    void (*const sprite_colfunc)(void) = colfunc;

    // [PN] Sprite shadows (adapted from DOOM Retro)
    if (vis_sprite_shadows
    && thing != NULL
    && (thing->flags & (MF_SHOOTABLE | MF_CORPSE))
    && vis->scale >= (FRACUNIT / 4)
    && !(thing->flags & MF_SHADOW)
    && vis->colormap[0] != NULL)
    {
        const fixed_t shadow_scale = FixedMul(vis->scale, SPRITE_SHADOW_Y_SCALE);

        if (shadow_scale > 0)
        {
            const fixed_t sprite_floor_texel = spritetopoffset[vis->patch];
            fixed_t shadow_frac = vis->startfrac;
            const fixed_t patch_offset = spriteoffset[vis->patch];
            const fixed_t min_shadow_floor = vis->gz - (8 * FRACUNIT);
            const fixed_t max_shadow_floor_stepup = vis->gz + (8 * FRACUNIT);
            const fixed_t max_shadow_floor = viewz - (2 * FRACUNIT);
            const fixed_t floor_texturemid_base = vis->texturemid - vis->gz;
            const int angle = (viewangle - ANG90) >> ANGLETOFINESHIFT;
            const fixed_t col_cos = finecosine[angle];
            const fixed_t col_sin = finesine[angle];
            const boolean shadow_flipped = (xiscale < 0);

            colfunc = shadowcolfunc;
            dc_iscale = FixedDiv(abs_xiscale, SPRITE_SHADOW_Y_SCALE) >> detailshift;
            spryscale = shadow_scale;

            for (dc_x = vis->x1; dc_x <= vis->x2; dc_x++, shadow_frac += xiscale)
            {
                const int texturecolumn = shadow_frac >> FRACBITS;
                const fixed_t coloffset = shadow_flipped ? (patch_offset - shadow_frac)
                                                         : (shadow_frac - patch_offset);
                const fixed_t colgx = vis->gx + FixedMul(coloffset, col_cos);
                const fixed_t colgy = vis->gy + FixedMul(coloffset, col_sin);
                const fixed_t flooratcolumn = R_PointInSubsector(colgx, colgy)->sector->interpfloorheight;
                const fixed_t floor_texturemid = flooratcolumn + floor_texturemid_base;

                // [PN] Do not draw shadow columns on floors above the player's eye level.
                if (flooratcolumn > max_shadow_floor)
                    continue;

                // [PN] Skip shadow columns on abrupt upward steps near ledges.
                if (flooratcolumn > max_shadow_floor_stepup)
                    continue;

                // [PN] Skip shadow columns over steep dropoffs to avoid detached "floating" shadow.
                if (flooratcolumn < min_shadow_floor)
                    continue;

#ifdef RANGECHECK
                if (texturecolumn < 0 || texturecolumn >= patch_width)
                {
                    I_Error("R_DrawSpriteRange: bad texturecolumn");
                }
#endif

                const column_t *const column = (const column_t *)((const byte *)patch
                                         + LONG(patch->columnofs[texturecolumn]));

                dc_texturemid = sprite_floor_texel
                              + FixedDiv(floor_texturemid - sprite_floor_texel, SPRITE_SHADOW_Y_SCALE);
                sprtopscreen = centeryfrac - FixedMul(dc_texturemid, spryscale);
                R_DrawMaskedColumn(column);
            }
        }
    }

    fixed_t frac = vis->startfrac;
    dc_iscale = abs_xiscale >> detailshift;
    dc_texturemid = vis->texturemid;
    spryscale = vis->scale;
    sprtopscreen = centeryfrac - FixedMul(dc_texturemid, spryscale);
    dc_colormap[0] = vis->colormap[0];
    dc_colormap[1] = vis->colormap[1];
    dc_brightmap = vis->brightmap;
    colfunc = sprite_colfunc;

    const int sprite_cols = vis->x2 - vis->x1 + 1;

    if (sprite_colfunc == basecolfunc && !detailshift && sprite_cols >= 128)
    {
        rsprite_job_t job;
        job.vis = vis;
        job.patch = (const byte *)patch;
        job.x1 = vis->x1;
        job.startfrac = frac;
        job.xiscale = xiscale;
        job.abs_xiscale = abs_xiscale;
        job.base_colormap = base_colormap;
        job.allow_light = allow_vis_sprite_light;

        I_ThreadsRunRange(sprite_cols, 32, R_SpriteColumns, &job);
    }
    else
    {
        for (dc_x = vis->x1; dc_x <= vis->x2; dc_x++, frac += xiscale)
        {
        const int texturecolumn = frac >> FRACBITS;

#ifdef RANGECHECK
        if (texturecolumn < 0 || texturecolumn >= patch_width)
        {
            I_Error("R_DrawSpriteRange: bad texturecolumn");
        }
#endif

        if (allow_vis_sprite_light)
            dc_colormap[0] = R_SpriteColumnColormap(vis, dc_x, base_colormap);

        const column_t *const column = (const column_t *)((const byte *)patch
                                     + LONG(patch->columnofs[texturecolumn]));

        R_DrawMaskedColumn(column);
        }
    }

    colfunc = basecolfunc;
}

// -----------------------------------------------------------------------------
// R_ProjectSprite
// Generates a vissprite for a thing if it might be visible.
// -----------------------------------------------------------------------------

static void R_ProjectSprite (const mobj_t *const thing)
{
	// interpolate position
    fixed_t interpx, interpy, interpz;
    angle_t interpangle;

    // [AM] Interpolate between current and last position,
    //      if prudent.
    if (vid_uncapped_fps
    && thing->interp == true
    && realleveltime > oldleveltime
    && (!crl_freeze || thing->type == MT_PLAYER))
    {
        interpx = LerpFixed(thing->oldx, thing->x);
        interpy = LerpFixed(thing->oldy, thing->y);
        interpz = LerpFixed(thing->oldz, thing->z);
        interpangle = LerpAngle(thing->oldangle, thing->angle);
    }
    else
    {
        interpx = thing->x;
        interpy = thing->y;
        interpz = thing->z;
        interpangle = thing->angle;
    }

    // [JN] Apply amplitude to floating powerups:
    if (phys_floating_powerups
    && (thing->type == MT_MEGA   // Megasphere
    || thing->type == MT_MISC12  // Supercharge
    || thing->type == MT_INV     // Invulnerability
    || thing->type == MT_INS))   // Partial invisibility
    {
        if (realleveltime > oldleveltime && !crl_freeze)
        {
            interpz = thing->old_float_z
                    + FixedMul(thing->float_z - thing->old_float_z, fractionaltic);
        }
        else
        {
            interpz = thing->float_z;
        }
    }

    // transform the origin point
    const fixed_t tr_x = interpx - viewx;
    const fixed_t tr_y = interpy - viewy;

    const fixed_t gxt = FixedMul(tr_x, viewcos);
    const fixed_t gyt = -FixedMul(tr_y, viewsin);
    const fixed_t tz = gxt - gyt;

    // thing is behind view plane?
    if (tz < MINZ || tz > MAXZ)
        return;

    const fixed_t gxt_side = -FixedMul(tr_x, viewsin);
    const fixed_t gyt_side = FixedMul(tr_y, viewcos);
    fixed_t tx = -(gyt_side + gxt_side);

    // too far off the side?
    if (abs(tx) / max_project_slope > tz)
        return;

    const fixed_t xscale = FixedDiv(projection, tz);

    // decide which patch to use for sprite relative to player
#ifdef RANGECHECK
    if ((unsigned int)thing->sprite >= (unsigned int)numsprites)
        I_Error("R_ProjectSprite: invalid sprite number %i", thing->sprite);
#endif

    const spritedef_t *const restrict sprdef = &sprites[thing->sprite];

    // [crispy] the TNT1 sprite is not supposed to be rendered anyway
    if (!sprdef->numframes && thing->sprite == SPR_TNT1)
        return;

#ifdef RANGECHECK
    if ((thing->frame & FF_FRAMEMASK) >= sprdef->numframes)
        I_Error("R_ProjectSprite: invalid sprite frame %i : %i",
                thing->sprite, thing->frame);
#endif

    const spriteframe_t *const restrict sprframe =
        &sprdef->spriteframes[thing->frame & FF_FRAMEMASK];

    int lump;
    boolean flip;

    if (sprframe->rotate)
    {
        // choose a different rotation based on player view
        const angle_t ang = R_PointToAngle(interpx, interpy);

        // [crispy] now made non-fatal
        if (sprframe->rotate == -1)
            return;

        // [crispy] support 16 sprite rotations
        // [PN] If the level is horizontally mirrored, invert left/right
        const angle_t rel = gp_flip_levels ? 0 - (ang - interpangle)
                                           : (ang - interpangle);
        unsigned rot;

        if (sprframe->rotate == 2)
        {
            const unsigned rot2 = rel + (unsigned)(ANG45 / 4) * 17;
            rot = (rot2 >> 29) + ((rot2 >> 25) & 8);
        }
        else
        {
            rot = (rel + (unsigned)(ANG45 / 2) * 9) >> 29;
        }

        lump = sprframe->lump[rot];
        flip = (boolean)sprframe->flip[rot];
    }
    else
    {
        // use single rotation for all views
        lump = sprframe->lump[0];
        flip = (boolean)sprframe->flip[0];
    }

    // [PN] Compensate level mirroring for world sprites
    flip ^= (boolean)gp_flip_levels;

    // [crispy] randomly flip corpse, blood and death animation sprites
    if (vis_flip_corpses
    && (thing->flags & MF_FLIPPABLE)
    &&!(thing->flags & MF_SHOOTABLE)
    && (thing->health & 1))
    {
        flip = !flip;
    }

    // calculate edges of the shape
    // [crispy] fix sprite offsets for mirrored sprites
    const fixed_t tx_left = tx - (flip ? spritewidth[lump] - spriteoffset[lump]
                                       : spriteoffset[lump]);
    const int x1 = (centerxfrac + FixedMul64(tx_left, xscale)) >> FRACBITS;

    // off the right side?
    if (x1 > viewwidth)
        return;

    const fixed_t tx_right = tx_left + spritewidth[lump];
    const int x2 = ((centerxfrac + FixedMul64(tx_right, xscale)) >> FRACBITS) - 1;

    // off the left side
    if (x2 < 0)
        return;

    // [JN] killough 4/9/98: clip things which are out of view due to height
    const fixed_t gzt = interpz + spritetopoffset[lump];
    // [PN] Sprite bottom world Z.
    const fixed_t gzb = gzt - spriteheight[lump];

    // [PN] Pitch-aware: distances from centery to top/bottom screen rows.
    // The top clip must use the sprite's actual bottom (gzb), not the thing's
    // feet Z (interpz). Sprites with topoffsets extend below the anchor,
    // so interpz culled them too early. Also, thanks Alaux!
    // [Alaux] Calculate this early so we can perform height clipping
    // using multiplications instead of divisions
    const fixed_t iscale = FixedDiv(FRACUNIT, xscale);
    const fixed_t yiscale = iscale >> detailshift;
    const int64_t top_world    = viewz + FixedMul64(centeryfrac, yiscale);
    const int64_t bottom_world = viewz - FixedMul64((viewheight - centery) << FRACBITS, yiscale);

    if (gzb > top_world || gzt < bottom_world)
    {
        return;
    }

    // store information in a vissprite
    vissprite_t *const restrict vis = R_NewVisSprite();

    vis->translation = NULL; // [crispy] no color translation
    vis->thing = thing; // [PN] Point this mobj to per column lighting
    vis->mobjflags = thing->flags;
    vis->scale = xscale << detailshift;
    vis->gx = interpx;
    vis->gy = interpy;
    vis->gz = interpz;
    vis->gzt = gzt; // [JN] killough 3/27/98
    vis->texturemid = gzt - viewz;
    vis->x1 = x1 < 0 ? 0 : x1;
    vis->x2 = x2 >= viewwidth ? viewwidth - 1 : x2;

    if (flip)
    {
        vis->startfrac = spritewidth[lump] - 1;
        vis->xiscale = -iscale;
    }
    else
    {
        vis->startfrac = 0;
        vis->xiscale = iscale;
    }

    if (vis->x1 > x1)
        vis->startfrac += vis->xiscale * (vis->x1 - x1);

    vis->patch = lump;

    // get light level
    // [JN] Do not zero-out colormap for translucent fuzz.
    if (thing->flags & MF_SHADOW && vis_improved_fuzz != 2)
    {
        // shadow draw
        vis->colormap[0] = NULL;
        vis->colormap[1] = NULL;
    }
    else if (fixedcolormap)
    {
        // fixed map
        vis->colormap[0] = fixedcolormap;
        vis->colormap[1] = fixedcolormap;
    }
    else if (thing->frame & FF_FULLBRIGHT)
    {
        // full bright
        vis->colormap[0] = colormaps;
        vis->colormap[1] = colormaps;
    }
    else
    {
        // diminished light
        int index = (xscale / vid_resolution) >> (LIGHTSCALESHIFT - detailshift);

        if (index >= MAXLIGHTSCALE)
            index  = MAXLIGHTSCALE - 1;

        // [crispy] brightmaps for select sprites
        vis->colormap[0] = R_SpriteSectorColormap(spritelights[index]);

        // [JN] Apply different types half-brights for certain objects.
        //  Not to be confused:
        //   * Semi-bright. Lits up brightmapped pixels with non-full power.
        //     If sector brightness is below ~48, no brighting will be applied.
        //   * Demi-bright. Lits up brightmapped pixels with full power,
        //     and non-brightmapped pixels with distance index miltipled by 2.
        //   * Hemi-bright. Lits up brightmapped pixels with full power,
        //     and non-brightmapped pixels with distance index miltipled by 4.
        //   * Just animated. Lits up all sprite pixels and applies animation.
        // Semi-brigths:
        if (thing->sprite == SPR_BON2   // Armor Bonus
        ||  thing->sprite == SPR_BAR1)  // Explosive Barrel
        {
            vis->colormap[1] = R_SpriteSectorColormap(spritelights[BMAPMAXDIMINDEX]);
        }
        // Demi-brigths:
        else if (thing->sprite == SPR_CAND   // Candestick
             ||  thing->sprite == SPR_CBRA   // Candelabra
             ||  thing->sprite == SPR_COLU   // Floor Lamp
             ||  thing->sprite == SPR_FCAN   // Flaming Barrel
             ||  thing->sprite == SPR_TLMP   // Tall Tech Lamp
             ||  thing->sprite == SPR_TLP2)  // Short Tech Lamp
        {
            const int demi_bright = MIN(index * 2, BMAPMAXDIMINDEX);

            vis->colormap[0] = R_SpriteSectorColormap(spritelights[demi_bright]);

            // Animated brightmaps:
            if (thing->sprite == SPR_CAND   // Candestick
            ||  thing->sprite == SPR_CBRA)  // Candelabra
            {
                vis->colormap[1] = &colormaps[(thing->bmap_flick << BMAPANIMSHIFT) * 256];
            }
            else if (thing->sprite == SPR_FCAN)  // Flaming Barrel
            {
                vis->colormap[1] = &colormaps[(thing->bmap_glow << BMAPANIMSHIFT) * 256];
            }
            else
            {
                vis->colormap[1] = colormaps;
            }
        }
        // Hemi-brigths:
        else if (thing->sprite == SPR_TBLU   // Tall Blue Torch
             ||  thing->sprite == SPR_TGRN   // Tall Green Torch
             ||  thing->sprite == SPR_TRED)  // Tall Red Torch
        {
            const int hemi_bright = MIN(index * 4, BMAPMAXDIMINDEX);

            vis->colormap[0] = R_SpriteSectorColormap(spritelights[hemi_bright]);
            vis->colormap[1] = &colormaps[(thing->bmap_flick << BMAPANIMSHIFT) / 3 * 256];
        }
        // Just animated:
        else if (thing->sprite == SPR_SMBT   // Short Blue Torch
             ||  thing->sprite == SPR_SMGT   // Short Green Torch
             ||  thing->sprite == SPR_SMRT)  // Short Red Torch
        {
            vis->colormap[0] = vis->colormap[1]
                             = &colormaps[(thing->bmap_flick << BMAPANIMSHIFT) / 4 * 256];
        }
        else if (thing->sprite == SPR_CEYE   // Evil Eye
             ||  thing->sprite == SPR_FSKU)  // Floating Skull Rock
        {
            vis->colormap[0] = vis->colormap[1]
                             = &colormaps[(thing->bmap_glow << BMAPANIMSHIFT) * 256];
        }
        else if (thing->sprite == SPR_POL3)  // Pile of Skulls and Candles
        {
            vis->colormap[0] = vis->colormap[1]
                             = &colormaps[(thing->bmap_flick << BMAPANIMSHIFT) / 3 * 256];
        }
        // Normal brightmap:
        else
        {
            vis->colormap[1] = colormaps;
        }
    }

    vis->brightmap = R_BrightmapForSprite(thing->sprite);

    // [crispy] colored blood
    if (vis_colored_blood
    && (thing->type == MT_BLOOD || thing->state - states == S_GIBS)
    && thing->target)
    {
        // [crispy] Thorn Things in Hacx bleed green blood
        if (gamemission == pack_hacx)
        {
            if (thing->target->type == MT_BABY)
                vis->translation = cr[CR_RED2GREEN];
        }
        else
        {
            if (thing->target->type == MT_BRUISER || thing->target->type == MT_KNIGHT)
            {
                // [crispy] Barons of Hell and Hell Knights bleed green blood
                vis->translation = cr[CR_RED2GREEN];
            }
            else if (thing->target->type == MT_HEAD)
            {
                // [crispy] Cacodemons bleed blue blood
                vis->translation = cr[CR_RED2BLUE];
            }
        }
    }

    // [crispy] translucent sprites
    if (thing->flags & MF_TRANSLUCENT)
    {
        // [JN] If thing's frame is bright, mark it's
        // vissprite flag for possible additive blending.
        vis->brightframe = (thing->frame & FF_FULLBRIGHT);
    }
}

// -----------------------------------------------------------------------------
// R_AddSprites
// During BSP traversal, this adds sprites by sector.
// -----------------------------------------------------------------------------

void R_AddSprites (const sector_t *const sec)
{
    const fixed_t nearby_margin = 32 * FRACUNIT;

    R_SetSpriteLightsForSector(sec);

    // Handle all things in sector.
    for (mobj_t *thing = sec->thinglist ; thing ; thing = thing->snext)
    {
        R_ProjectSprite (thing);
    }

    R_NearbyEnsureAdjMarkTable();
    R_NearbyBeginAdjPass();

    // [PN] Collect candidate sprites from adjacent sectors, but only those
    // close to the shared boundary line (approximation of Woof's touching list).
    for (int i = 0; i < sec->linecount; ++i)
    {
        const line_t *line = sec->lines[i];
        fixed_t minx, maxx, miny, maxy;
        int adj_index;

        if (!(line->flags & ML_TWOSIDED)
        ||  line->frontsector == NULL
        ||  line->backsector == NULL)
        {
            continue;
        }

        const sector_t *adj = (line->frontsector == sec) ? line->backsector : line->frontsector;

        if (adj == sec || adj->validcount == validcount)
        {
            continue;
        }

        adj_index = (int) (adj - sectors);

        if ((unsigned int) adj_index >= (unsigned int) numsectors)
        {
            continue;
        }

        if (nearby_adj_marks[adj_index] == nearby_adj_mark_id)
        {
            continue;
        }

        nearby_adj_marks[adj_index] = nearby_adj_mark_id;

        minx = line->v1->x < line->v2->x ? line->v1->x : line->v2->x;
        maxx = line->v1->x > line->v2->x ? line->v1->x : line->v2->x;
        miny = line->v1->y < line->v2->y ? line->v1->y : line->v2->y;
        maxy = line->v1->y > line->v2->y ? line->v1->y : line->v2->y;

        minx -= nearby_margin;
        maxx += nearby_margin;
        miny -= nearby_margin;
        maxy += nearby_margin;

        for (mobj_t *thing = adj->thinglist; thing; thing = thing->snext)
        {
            const fixed_t x1 = thing->x - thing->radius;
            const fixed_t x2 = thing->x + thing->radius;
            const fixed_t y1 = thing->y - thing->radius;
            const fixed_t y2 = thing->y + thing->radius;

            if (x2 < minx || x1 > maxx || y2 < miny || y1 > maxy)
            {
                continue;
            }

            R_NearbyPushSprite(thing);
        }
    }
}

// -----------------------------------------------------------------------------
// R_NearbySprites
// [PN] Projects queued nearby sprites from adjacent sectors after BSP traversal.
// -----------------------------------------------------------------------------
void R_NearbySprites (void)
{
    for (size_t i = 0; i < nearby_sprites_count; ++i)
    {
        mobj_t *thing = nearby_sprites[i];

        if (thing == NULL || thing->subsector == NULL || thing->subsector->sector == NULL)
        {
            continue;
        }

        sector_t *sec = thing->subsector->sector;

        // Sprite was already projected from its own traversed sector.
        if (sec->validcount == validcount)
        {
            continue;
        }

        R_SetSpriteLightsForSector(sec);
        R_ProjectSprite(thing);
    }

    nearby_sprites_count = 0;
}

// -----------------------------------------------------------------------------
// R_DrawPSprite
// -----------------------------------------------------------------------------

static void R_DrawPSprite (const pspdef_t *const psp)
{
    const state_t *const state = psp->state;

    // decide which patch to use
#ifdef RANGECHECK
    if ((unsigned)state->sprite >= (unsigned int)numsprites)
    {
        I_Error("R_ProjectSprite: invalid sprite number %i ",
                state->sprite);
    }
#endif

    const spritedef_t *const sprdef = &sprites[state->sprite];

#ifdef RANGECHECK
    if ((state->frame & FF_FRAMEMASK) >= sprdef->numframes)
    {
        I_Error("R_ProjectSprite: invalid sprite frame %i : %i ",
                state->sprite, state->frame);
    }
#endif

    const spriteframe_t *const sprframe =
        &sprdef->spriteframes[state->frame & FF_FRAMEMASK];

    const int lump = sprframe->lump[0];
    const boolean flip = (boolean)sprframe->flip[0] ^ (boolean)gp_flip_levels;

    fixed_t sx2;
    fixed_t sy2;

    if (vid_uncapped_fps && oldleveltime < realleveltime)
    {
        sx2 = LerpFixed(psp->oldsx2, psp->sx2);
        sy2 = LerpFixed(psp->oldsy2, psp->sy2);
    }
    else
    {
        sx2 = psp->sx2;
        sy2 = psp->sy2;
    }

    // calculate edges of the shape
    fixed_t tx = sx2 - 160 * FRACUNIT;

    // [crispy] fix sprite offsets for mirrored sprites
    tx -= flip ? 2 * tx - spriteoffset[lump] + spritewidth[lump]
               : spriteoffset[lump];

    const int x1 = (centerxfrac + FixedMul(tx, pspritescale)) >> FRACBITS;

    // off the right side
    if (x1 > viewwidth)
        return;

    tx += spritewidth[lump];

    const int x2 = ((centerxfrac + FixedMul(tx, pspritescale)) >> FRACBITS) - 1;

    // off the left side
    if (x2 < 0)
        return;

    // store information in a vissprite
    vissprite_t avis;
    vissprite_t *const vis = &avis;

    vis->translation = NULL; // [crispy] no color translation
    vis->thing = NULL; // [PN] No per column lighting for psprite
    vis->mobjflags = 0;

    // [crispy] weapons drawn 1 pixel too high when player is idle
    vis->texturemid = (BASEYCENTER << FRACBITS)
                    + FRACUNIT / (1 + vid_resolution)
                    - (sy2 - spritetopoffset[lump]);

    vis->x1 = x1 < 0 ? 0 : x1;
    vis->x2 = x2 >= viewwidth ? viewwidth - 1 : x2;
    vis->scale = pspritescale << detailshift;

    if (flip)
    {
        vis->xiscale = -pspriteiscale;
        vis->startfrac = spritewidth[lump] - 1;
    }
    else
    {
        vis->xiscale = pspriteiscale;
        vis->startfrac = 0;
    }

    if (vis->x1 > x1)
    {
        vis->startfrac += vis->xiscale * (vis->x1 - x1);
    }

    vis->patch = lump;

    if (viewplayer->powers[pw_invisibility] > 4 * 32
    ||  viewplayer->powers[pw_invisibility] & 8)
    {
        // shadow draw
        if (vis_improved_fuzz != 2)
        {
            vis->colormap[0] = NULL;
            vis->colormap[1] = NULL;
        }
        else
        {
            // [JN] Account invulnerability effect for translucent fuzz.
            vis->colormap[0] = vis->colormap[1] = 
                fixedcolormap ? fixedcolormap
                              : R_SpriteSectorColormap(spritelights[MAXLIGHTSCALE - 1]);
            vis->mobjflags |= MF_SHADOW;
        }
    }
    else if (fixedcolormap)
    {
        // fixed color
        vis->colormap[0] = fixedcolormap;
        vis->colormap[1] = fixedcolormap;
    }
    else if (state->frame & FF_FULLBRIGHT)
    {
        // full bright
        vis->colormap[0] = colormaps;
        vis->colormap[1] = colormaps;
    }
    else
    {
        // local light
        vis->colormap[0] = R_SpriteSectorColormap(spritelights[MAXLIGHTSCALE - 1]);
        vis->colormap[1] = colormaps;
    }

    vis->brightmap = R_BrightmapForState(state - states);

    // [crispy] free look
    vis->texturemid += FixedMul(((centery - viewheight / 2) << FRACBITS),
                                  pspriteiscale) >> detailshift;

    R_DrawVisSprite(vis);
}

// -----------------------------------------------------------------------------
// R_DrawPlayerSprites
// -----------------------------------------------------------------------------

static void R_DrawPlayerSprites (void)
{
    // RestlessRodent -- Do not draw player gun sprite if spectating
    // [PN] Skip weapon sprites for clean screenshot capture.
    if (crl_spectating || cleanshot_pending)
        return;

    // get light level
    // [crispy] smooth diminishing lighting
    const int lightnum = BETWEEN(0, LIGHTLEVELS - 1, (viewplayer->mo->subsector->sector->lightlevel >> LIGHTSEGSHIFT)
                       + (extralight * LIGHTBRIGHT));
    spritelights = scalelight[lightnum];
    spritecolorbank = viewplayer->mo->subsector->sector->lightbank;

    // clip to screen bounds
    mfloorclip = screenheightarray;
    mceilingclip = negonearray;

    // add all active psprites
    int i;
    pspdef_t *psp;
    for (i = 0, psp = viewplayer->psprites; i < NUMPSPRITES; i++, psp++)
    {
        if (psp->state)
            R_DrawPSprite(psp);
    }
}

// -----------------------------------------------------------------------------
// R_SortVisSprites
//
// Rewritten by Lee Killough to avoid using unnecessary
// linked lists, and to use faster sorting algorithm.
// -----------------------------------------------------------------------------

#define bcopyp(d, s, n) memcpy(d, s, (n) * sizeof(void *))

// killough 9/2/98: merge sort

inline static void msort(vissprite_t **s, vissprite_t **t, const int n)
{
    if (n >= 16)
    {
        int n1 = n/2, n2 = n - n1;
        vissprite_t **s1 = s, **s2 = s + n1, **d = t;

        msort(s1, t, n1);
        msort(s2, t, n2);

        while ((*s1)->scale >= (*s2)->scale ?
              (*d++ = *s1++, --n1) : (*d++ = *s2++, --n2));

        if (n2)
        bcopyp(d, s2, n2);
        else
        bcopyp(d, s1, n1);

        bcopyp(s, t, n);
    }
    else
    {
        for (int i = 1; i < n; i++)
        {
            vissprite_t *temp = s[i];

            if (s[i-1]->scale < temp->scale)
            {
                int j = i;

                while ((s[j] = s[j-1])->scale < temp->scale && --j);
                s[j] = temp;
            }
        }
    }
}

// -----------------------------------------------------------------------------
// R_SortVisSprites
// -----------------------------------------------------------------------------

static void R_SortVisSprites (void)
{
    if (num_vissprite)
    {
        int i = num_vissprite;

        // If we need to allocate more pointers for the vissprites,
        // allocate as many as were allocated for sprites -- killough
        // killough 9/22/98: allocate twice as many

        if (num_vissprite_ptrs < num_vissprite*2)
        {
            free(vissprite_ptrs);  // better than realloc -- no preserving needed
            vissprite_ptrs = malloc((num_vissprite_ptrs = num_vissprite_alloc*2)
                                    * sizeof *vissprite_ptrs);
        }

        // Sprites of equal distance need to be sorted in inverse order.
        // This is most easily achieved by filling the sort array
        // backwards before the sort.

        while (--i >= 0)
        {
            vissprite_ptrs[num_vissprite-i-1] = vissprites+i;
        }

        // killough 9/22/98: replace qsort with merge sort, since the keys
        // are roughly in order to begin with, due to BSP rendering.

        msort(vissprite_ptrs, vissprite_ptrs + num_vissprite, num_vissprite);
    }
}

// -----------------------------------------------------------------------------
// R_DrawSprite
// -----------------------------------------------------------------------------

static void R_DrawSprite (const vissprite_t *const spr)
{
    int clipbot[MAXWIDTH]; // [crispy] 32-bit integer math
    int cliptop[MAXWIDTH]; // [crispy] 32-bit integer math

    for (int x = spr->x1; x <= spr->x2; x++)
    {
        clipbot[x] = -2;
        cliptop[x] = -2;
    }

    // [PN] Consume the subrange that R_DrawMasked pre-filtered by screen side,
    // instead of scanning all drawsegs (Andrey Budko's xrange optimization).
    if (drawsegs_xrange_size)
    {
        const drawseg_xrange_item_t *last = &drawsegs_xrange[drawsegs_xrange_count - 1];
        const drawseg_xrange_item_t *curr = &drawsegs_xrange[-1];

        // Scan obscuring segs, nearest first (order R_DrawMasked filled them).
        // The first drawseg that has a greater scale is the clip seg.
        while (++curr <= last)
        {
            const drawseg_t *const ds = curr->user;

            // determine if the drawseg obscures the sprite
            // (no silhouette/masked check needed: the range holds only those)
            if (ds->x1 > spr->x2 || ds->x2 < spr->x1)
            {
                // does not cover sprite
                continue;
            }

            const int r1 = ds->x1 < spr->x1 ? spr->x1 : ds->x1;
            const int r2 = ds->x2 > spr->x2 ? spr->x2 : ds->x2;

            fixed_t lowscale;
            fixed_t scale;

            if (ds->scale1 > ds->scale2)
            {
                lowscale = ds->scale2;
                scale = ds->scale1;
            }
            else
            {
                lowscale = ds->scale1;
                scale = ds->scale2;
            }

            if (scale < spr->scale || (lowscale < spr->scale
            && !R_PointOnSegSide(spr->gx, spr->gy, ds->curline)))
            {
                // masked mid texture?
                if (ds->maskedtexturecol)
                    R_RenderMaskedSegRange(ds, r1, r2);

                // seg is behind sprite
                continue;
            }

            // clip this piece of the sprite
            int silhouette = ds->silhouette;

            if (spr->gz >= ds->bsilheight)
                silhouette &= ~SIL_BOTTOM;

            if (spr->gzt <= ds->tsilheight)
                silhouette &= ~SIL_TOP;

            if (silhouette == 1)
            {
                // bottom sil
                for (int x = r1; x <= r2; x++)
                    if (clipbot[x] == -2)
                        clipbot[x] = ds->sprbottomclip[x];
            }
            else if (silhouette == 2)
            {
                // top sil
                for (int x = r1; x <= r2; x++)
                    if (cliptop[x] == -2)
                        cliptop[x] = ds->sprtopclip[x];
            }
            else if (silhouette == 3)
            {
                // both
                for (int x = r1; x <= r2; x++)
                {
                    if (clipbot[x] == -2)
                        clipbot[x] = ds->sprbottomclip[x];

                    if (cliptop[x] == -2)
                        cliptop[x] = ds->sprtopclip[x];
                }
            }
        }
    }

    // all clipping has been performed, so draw the sprite

    // check for unclipped columns
    for (int x = spr->x1; x <= spr->x2; x++)
    {
        if (clipbot[x] == -2)
            clipbot[x] = viewheight;

        if (cliptop[x] == -2)
            cliptop[x] = -1;
    }

    mfloorclip = clipbot;
    mceilingclip = cliptop;
    R_DrawVisSprite(spr);
}

// -------------------------------------------------------------------------
// R_DrawMasked
// -------------------------------------------------------------------------

void R_DrawMasked (void)
{
    int        i;
    drawseg_t *ds;

    R_SortVisSprites();

    // [JN] Andrey Budko
    // Makes sense for scenes with huge amount of drawsegs.
    // ~12% of speed improvement on epic.wad map05
    for (i = 0 ; i < DS_RANGES_COUNT ; i++)
    {
        drawsegs_xranges[i].count = 0;
    }

    if (num_vissprite > 0)
    {
        if (drawsegs_xrange_size < maxdrawsegs)
        {
            drawsegs_xrange_size = 2 * maxdrawsegs;

            for(i = 0; i < DS_RANGES_COUNT; i++)
            {
                drawsegs_xranges[i].items = I_Realloc(
                drawsegs_xranges[i].items,
                drawsegs_xrange_size * sizeof(drawsegs_xranges[i].items[0]));
            }
        }

        for (ds = ds_p; ds-- > drawsegs;)
        {
            if (ds->silhouette || ds->maskedtexturecol)
            {
                drawsegs_xranges[0].items[drawsegs_xranges[0].count].x1 = ds->x1;
                drawsegs_xranges[0].items[drawsegs_xranges[0].count].x2 = ds->x2;
                drawsegs_xranges[0].items[drawsegs_xranges[0].count].user = ds;

                // [JN] Andrey Budko: ~13% of speed improvement on sunder.wad map10
                if (ds->x1 < centerx)
                {
                    drawsegs_xranges[1].items[drawsegs_xranges[1].count] = 
                    drawsegs_xranges[0].items[drawsegs_xranges[0].count];
                    drawsegs_xranges[1].count++;
                }
                if (ds->x2 >= centerx)
                {
                    drawsegs_xranges[2].items[drawsegs_xranges[2].count] = 
                    drawsegs_xranges[0].items[drawsegs_xranges[0].count];
                    drawsegs_xranges[2].count++;
                }

                drawsegs_xranges[0].count++;
            }
        }
    }

    // draw all vissprites back to front

    IDRender.numsprites = num_vissprite;
    for (i = num_vissprite ; --i>=0 ; )
    {
        const vissprite_t *const spr = vissprite_ptrs[i];

        if (spr->x2 < centerx)
        {
            drawsegs_xrange = drawsegs_xranges[1].items;
            drawsegs_xrange_count = drawsegs_xranges[1].count;
        }
        else if (spr->x1 >= centerx)
        {
            drawsegs_xrange = drawsegs_xranges[2].items;
            drawsegs_xrange_count = drawsegs_xranges[2].count;
        }
        else
        {
            drawsegs_xrange = drawsegs_xranges[0].items;
            drawsegs_xrange_count = drawsegs_xranges[0].count;
        }

        R_DrawSprite(vissprite_ptrs[i]);    // [JN] killough
    }

    // render any remaining masked mid textures

    // Modified by Lee Killough:
    // (pointer check was originally nonportable
    // and buggy, by going past LEFT end of array):
    for (ds = ds_p ; ds-- > drawsegs ; )
        if (ds->maskedtexturecol)
            R_RenderMaskedSegRange (ds, ds->x1, ds->x2);

    // [JN] Post-processing effect: Supersampled Smoothing.
    // Call before PSPrites (player weapons) drawing.
    if (post_supersample)
    {
        const boolean st_background_on = 
            dp_screen_size <= 10 || (automapactive && !automap_overlay);
        V_PProc_SupersampledSmoothing(st_background_on, 32 * vid_resolution);
    }

    // draw the psprites on top of everything
    //  but does not draw on side views
    if (!viewangleoffset)
    {
        R_DrawPlayerSprites ();
    }
}
