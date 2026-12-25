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


#include "i_system.h"
#include "z_zone.h"
#include "w_wad.h"
#include "doomstat.h"
#include "m_misc.h"
#include "r_local.h"
#include "r_collight.h"
#include "i_threads.h"

#include "id_vars.h"
#include "id_func.h"

// -----------------------------------------------------------------------------
// MAXVISPLANES is no longer a limit on the number of visplanes,
// but a limit on the number of hash slots; larger numbers mean
// better performance usually but after a point they are wasted,
// and memory and time overheads creep in.
//
// Lee Killough
// -----------------------------------------------------------------------------

#define MAXVISPLANES 128                     // must be a power of 2

static R_TLS visplane_t *visplanes[MAXVISPLANES];  // [JN] killough
static R_TLS visplane_t *freetail;                 // [JN] killough
static R_TLS visplane_t **freehead;                // [JN] killough
R_TLS visplane_t *floorplane, *ceilingplane;

// [JN] killough -- hash function for visplanes
// Empirically verified to be fairly uniform:

#define visplane_hash(picnum, lightlevel, height, colorbank) \
    ((unsigned)((picnum) * 3 + (lightlevel) + (height) * 7 + (colorbank) * 11) & (MAXVISPLANES - 1))

// [JN] killough 8/1/98: set static number of openings to be large enough
// (a static limit is okay in this case and avoids difficulties in r_segs.c)

R_TLS size_t  maxopenings;
R_TLS int    *openings;     // [JN] 32-bit integer math
R_TLS int    *lastopening;  // [JN] 32-bit integer math

//
// Clip values are the solid pixel bounding the range.
//  floorclip starts out SCREENHEIGHT
//  ceilingclip starts out -1
//

R_TLS int *floorclip;    // [JN] 32-bit integer math
R_TLS int *ceilingclip;  // [JN] 32-bit integer math

//
// Texture mapping
//

fixed_t *yslope;
fixed_t  distscale[MAXWIDTH];

static R_TLS fixed_t *cachedheight;
static R_TLS fixed_t *cacheddistance;
static R_TLS fixed_t *cachedxstep;
static R_TLS fixed_t *cachedystep;
static R_TLS int     *spanstart;

// Actual coords, updates on game tic via P_UpdateSpecials:
fixed_t swirlCoord_x;
fixed_t swirlCoord_y;

// [PN] Slab contexts: pin every flat on main so workers never enter the zone.
static byte **slab_flats;
static int          slab_flats_num;

void R_SlabPinFlats (void)
{
    // [MT] Refresh every level: other code may have moved or downgraded a flat
    // since the previous map, so cached pointers must not outlive it.
    if (slab_flats == NULL || slab_flats_num != numflats)
        slab_flats = I_Realloc(slab_flats, (size_t)numflats * sizeof(*slab_flats));

    for (int i = 0 ; i < numflats ; i++)
    {
        slab_flats[i] = W_CacheLumpNumAsRaw(firstflat + i, PU_STATIC);

        // Make sure precomputed swirl tables exist before any worker asks for them.
        if (flattranslation[i] < 0)
        {
            const int effect = -flattranslation[i];
            const int lumpnum = firstflat + i;

            if (effect == 1)
                R_SwirlingFlat(lumpnum);
            else if (effect == 2)
                R_WarpingFlat1(lumpnum);
            else if (effect == 3)
                R_WarpingFlat2(lumpnum);
            else if (effect == 4)
                R_WarpingFlat3(lumpnum);
        }
    }

    slab_flats_num = numflats;
}

// Sky mapping
int skyflatnum;
int skytexture = -1; // [crispy] initialize
int skytexturemid;
// [JN] Minimal support for Doom 1 + Doom 2 multiple skies.
int skytexture_r1, skytexture_r2, skytexture_r3;
int skyflatnum_r1, skyflatnum_r2, skyflatnum_r3;
boolean have_remaster_sky;

// -----------------------------------------------------------------------------
// R_InitSkyMap
// -----------------------------------------------------------------------------

void R_InitSkyMap (void)
{
    int skyheight;

    // [crispy] stretch short skies
    if (skytexture == -1)
    {
        return;
    }

    skyheight = textureheight[skytexture] >> FRACBITS;

    if (mouse_look && skyheight < 200)
    {
        skytexturemid = -28*FRACUNIT;
    }
    else if (skyheight >= 200)
    {
        skytexturemid = 200*FRACUNIT;
    }
    else
    {
        skytexturemid = ORIGHEIGHT/2*FRACUNIT;
    }

    // [JN] Doom 1 + Doom 2 have multiple skies on MAP20: Gotcha!
    // This is done via the SKYDEFS lump, which we do not support.
    // However, we provide minimal support for this effect in the
    // new official IWAD.

    static boolean check_remaster_sky = false;

    if (!check_remaster_sky)
    {
        if (W_CheckNumForName("F_RSKY1") > 0
        &&  W_CheckNumForName("F_RSKY2") > 0
        &&  W_CheckNumForName("F_RSKY3") > 0)
        {
            skyflatnum_r1 = R_FlatNumForName("F_RSKY1");
            skyflatnum_r2 = R_FlatNumForName("F_RSKY2");
            skyflatnum_r3 = R_FlatNumForName("F_RSKY3");
            skytexture_r1 = R_TextureNumForName("SKY1");
            skytexture_r2 = R_TextureNumForName("SKY2");
            skytexture_r3 = R_TextureNumForName("SKY3");
            have_remaster_sky = true;
        }
        else
        {
            have_remaster_sky = false;
        }
        check_remaster_sky = true;
    }
}

// One plane's drawing state, shared by the slab plane helpers.

typedef struct
{
    fixed_t             planeheight;
    lighttable_t **planezlight;
    int                 planecolorbank;
    fixed_t             swirl_x;
    fixed_t             swirl_y;
    const byte         *source;
    const byte         *brightmap;

    fixed_t *cachedheight;
    fixed_t *cacheddistance;
    fixed_t *cachedxstep;
    fixed_t *cachedystep;
    int     *spanstart;

} plane_ctx_t;

// Main-thread description of one visplane.

typedef struct
{
    visplane_t *pl;
    boolean     sky;

    // Flat plane.
    const byte         *source;
    const byte         *brightmap;
    fixed_t             planeheight;
    lighttable_t **planezlight;
    int                 planecolorbank;
    fixed_t             swirl_x;
    fixed_t             swirl_y;
    int                 stop;
    int                 lumpnum;
    boolean             release;

    // Sky plane.
    int                 texture;
    angle_t             an;
    angle_t             flip;
    fixed_t             base_iscale;
    fixed_t             texturemid;
    int                 texheight;
    const lighttable_t *colormap;
} plane_work_t;

static inline boolean R_IsSkyPlane (const visplane_t *const pl)
{
    // [crispy] add support for MBF sky transfers
    // [JN] Minimal support for Doom 1 + Doom 2 multiple skies.
    return (pl->picnum == skyflatnum || (pl->picnum & PL_SKYFLAT)
         || (have_remaster_sky && (pl->picnum == skyflatnum_r1
                                || pl->picnum == skyflatnum_r2
                                || pl->picnum == skyflatnum_r3)));
}

// [PN] R_PrepareFlatPlane: main thread resolves lumps, brightmaps and swirl tables.

static void R_PrepareFlatPlane (plane_work_t *const work)
{
    visplane_t *const pl = work->pl;
    const int swirling = (flattranslation[pl->picnum] == -1) ? 1 :
                         (flattranslation[pl->picnum] == -2) ? 2 :
                         (flattranslation[pl->picnum] == -3) ? 3 :
                         (flattranslation[pl->picnum] == -4) ? 4 : 0;
    const int lumpnum = firstflat + (swirling ? pl->picnum : flattranslation[pl->picnum]);

    work->stop = pl->maxx + 1;
    work->lumpnum = lumpnum;

    if (swirling == 0 && r_slab_active)
    {
        // [PN] Slab worker: pinned flat, no zone access / release.
        work->release = false;
        work->source = slab_flats[lumpnum - firstflat];
    }
    else
    {
        work->release = (swirling == 0);

        // [crispy] add support for SMMU swirling flats
        work->source = swirling == 1 ? R_SwirlingFlat(lumpnum) :
                       swirling == 2 ? R_WarpingFlat1(lumpnum) :
                       swirling == 3 ? R_WarpingFlat2(lumpnum) :
                       swirling == 4 ? R_WarpingFlat3(lumpnum) :
                                       W_CacheLumpNumAsRaw(lumpnum, PU_STATIC);
    }
    work->brightmap = R_BrightmapForFlatNum(lumpnum - firstflat);

    // [JN] Apply flowing effect to swirling liquids.
    if (swirling == 1)
    {
        work->swirl_x = swirlCoord_x;
        work->swirl_y = swirlCoord_y;
    }
    else // Less amplitude for sludge and lava (/4).
    if (swirling > 1)
    {
        work->swirl_x = swirlCoord_x >> 2;
        work->swirl_y = swirlCoord_y >> 2;
    }
    else
    {
        work->swirl_x = 0;
        work->swirl_y = 0;
    }

    work->planeheight = abs(pl->height - viewz);
    // [PN] Ensure 'light' is within the range [0, LIGHTLEVELS - 1] inclusively.
    const int light = BETWEEN(0, LIGHTLEVELS-1, (pl->lightlevel >> LIGHTSEGSHIFT) + (extralight * LIGHTBRIGHT));
    work->planecolorbank = pl->colorbank;
    work->planezlight = zlight[light];
}

static void R_PrepareSkyPlane (plane_work_t *const work)
{
    visplane_t *const pl = work->pl;
    angle_t an = viewangle, flip = 0;
    int texture;
    fixed_t texturemid;

    if (pl->picnum & PL_SKYFLAT)
    {
        const line_t *l = &lines[pl->picnum & ~PL_SKYFLAT];
        const side_t *s = *l->sidenum + sides;
        texture = texturetranslation[s->toptexture];
        texturemid = s->rowoffset - 28*FRACUNIT;
        flip = (l->special == 272) ? 0u : ~0u;
        an += s->textureoffset;
    }
    else
    {
        texture = skytexture;

        // [JN] Check for F_RSKY1/2/3 flats if using D1+D2 IWAD.
        if (have_remaster_sky)
        {
            if (pl->picnum == skyflatnum_r1)
                texture = skytexture_r1;
            else if (pl->picnum == skyflatnum_r2)
                texture = skytexture_r2;
            else if (pl->picnum == skyflatnum_r3)
                texture = skytexture_r3;
        }

        texturemid = skytexturemid;
    }

    fixed_t iscale = pspriteiscale >> detailshift;
    const int texheight = textureheight[texture] >> FRACBITS;

    // [crispy] stretch short skies
    if (mouse_look && texheight < 200)
    {
        iscale = (iscale * texheight) / SKYSTRETCH_HEIGHT;  // [PN] Adjust scale
        texturemid = (texturemid * texheight) / SKYSTRETCH_HEIGHT;  // [PN] Adjust mid
    }

    work->texture = texture;
    work->an = an;
    work->flip = flip;
    work->base_iscale = iscale;
    work->texturemid = texturemid;
    work->texheight = texheight;

    // Sky is always drawn full bright, i.e. colormaps[0] is used.
    // Because of this hack, sky is not affected by INVUL inverse mapping.
    // [JN] Make optional, "Invulnerability affects sky" feature.
    work->colormap = vis_invul_sky && fixedcolormap ? fixedcolormap : colormaps;
}

// -----------------------------------------------------------------------------
// R_MapPlane
//
// Uses viewx, viewy and the per-plane state in ctx.
// BASIC PRIMITIVE
// -----------------------------------------------------------------------------

static void R_MapPlane (plane_ctx_t *const ctx, const int y, const int x1, const int x2)
{
    fixed_t distance;

#ifdef RANGECHECK
    if (x2 < x1 || x1 < 0 || x2 >= viewwidth || y > viewheight)
    {
        I_Error("R_MapPlane: %i, %i at %i",x1,x2,y);
    }
#endif

    // [crispy] visplanes with the same flats now match up far better than before
    // adapted from prboom-plus/src/r_plane.c:191-239, translated to fixed-point math
    //
    // SoM: because centery is an actual row of pixels (and it isn't really the
    // center row because there are an even number of rows) some corrections need
    // to be made depending on where the row lies relative to the centery row.

    if (centery == y)
    {
        return;
    }

    const int dy = abs((centery - y) << FRACBITS);

    if (ctx->planeheight != ctx->cachedheight[y])
    {
        ctx->cachedheight[y] = ctx->planeheight;
        distance = ctx->cacheddistance[y] = FixedMul(ctx->planeheight, yslope[y]);
        // [FG] avoid right-shifting in FixedMul() followed by left-shifting in FixedDiv()
        ctx->cachedxstep[y] = (fixed_t)((int64_t)viewsin * ctx->planeheight / dy) << detailshift;
        ctx->cachedystep[y] = (fixed_t)((int64_t)viewcos * ctx->planeheight / dy) << detailshift;
    }
    else
    {
        distance = ctx->cacheddistance[y];
    }

    const int dx = x1 - centerx;
    fixed_t xfrac = viewx + FixedMul(viewcos, distance) + dx * ctx->cachedxstep[y];
    fixed_t yfrac = -viewy - FixedMul(viewsin, distance) + dx * ctx->cachedystep[y];

    // [JN] Add flowing offsets.
    xfrac += ctx->swirl_x;
    yfrac += ctx->swirl_y;

    const lighttable_t *cm0, *cm1;

    if (fixedcolormap)
    {
        cm0 = cm1 = fixedcolormap;
    }
    else
    {
        unsigned int index = distance >> LIGHTZSHIFT;

        if (index >= MAXLIGHTZ)
            index = MAXLIGHTZ - 1;

        // [PN] Fast path keeps vanilla pointer when visplane uses neutral bank 0.
        const lighttable_t *const base = ctx->planezlight[index];
        cm0 = ctx->planecolorbank
            ? R_ColLight_Apply(ctx->planecolorbank, base)
            : (lighttable_t *)base;
        cm1 = colormaps;
    }

    ds_x1 = x1;
    ds_x2 = x2;
    ds_y = y;
    ds_source = ctx->source;
    ds_colormap[0] = (lighttable_t *)cm0;
    ds_colormap[1] = (lighttable_t *)cm1;
    ds_brightmap = ctx->brightmap;
    ds_xstep = ctx->cachedxstep[y];
    ds_ystep = ctx->cachedystep[y];
    ds_xfrac = xfrac;
    ds_yfrac = yfrac;

    spanfunc();
}

// -----------------------------------------------------------------------------
// R_MakeSpans
// -----------------------------------------------------------------------------

static void
R_MakeSpans
( plane_ctx_t *const ctx,
  unsigned int x,   // [JN] 32-bit integer math
  unsigned int t1,  // [JN] 32-bit integer math
  unsigned int b1,  // [JN] 32-bit integer math
  unsigned int t2,  // [JN] 32-bit integer math
  unsigned int b2)  // [JN] 32-bit integer math
{
    for ( ; t1 < t2 && t1 <= b1 ; t1++)
    {
        R_MapPlane(ctx, t1, ctx->spanstart[t1], x-1);
    }
    for ( ; b1 > b2 && b1 >= t1 ; b1--)
    {
        R_MapPlane(ctx, b1, ctx->spanstart[b1], x-1);
    }
    while (t2 < t1 && t2 <= b2)
    {
        ctx->spanstart[t2++] = x;
    }
    while (b2 > b1 && b2 >= t2)
    {
        ctx->spanstart[b2--] = x;
    }
}

// [PN] R_DrawFlatPlane: emits one flat visplane's spans in R_MakeSpans order.

static void R_DrawFlatPlane (plane_ctx_t *const ctx, const plane_work_t *const work)
{
    visplane_t *const pl = work->pl;

    ctx->planeheight = work->planeheight;
    ctx->planezlight = work->planezlight;
    ctx->planecolorbank = work->planecolorbank;
    ctx->swirl_x = work->swirl_x;
    ctx->swirl_y = work->swirl_y;
    ctx->source = work->source;
    ctx->brightmap = work->brightmap;

    pl->top[pl->minx-1] = pl->top[work->stop] = USHRT_MAX;

    for (int x = pl->minx ; x <= work->stop ; x++)
    {
        R_MakeSpans(ctx, x, pl->top[x-1], pl->bottom[x-1], pl->top[x], pl->bottom[x]);
    }
}

// [PN] R_DrawSkyPlane: emits one visplane's sky columns; composites are pre-warmed.

static void R_DrawSkyPlane (const plane_work_t *const work, const byte *const brightmap,
                            const byte *const translation)
{
    visplane_t *const pl = work->pl;
    const fixed_t base_iscale = work->base_iscale;
    // [PN] Hoist invariants: R_GetColumn() is opaque, so per-column reloads are not free.
    const int sky_mode = vis_linear_sky;
    const angle_t an = work->an;
    const angle_t flip = work->flip;
    const fixed_t texturemid = work->texturemid;
    const int texheight = work->texheight;
    const lighttable_t *const colormap = work->colormap;
    int last_angle = -1;
    byte *last_source = NULL;

    for (int x = pl->minx ; x <= pl->maxx ; x++)
    {
        const int yl = pl->top[x];

        // [PN] Skip fully occluded columns before any sky math.
        if (yl == USHRT_MAX || yl > (const int)pl->bottom[x])
        {
            continue;
        }

        const int yh = pl->bottom[x];

        // [PN] Cylindrical sky projection.
        const fixed_t iscale = (sky_mode == 2)
                             ? FixedMul(base_iscale, abs(finecosine[xtoviewangle[x] >> ANGLETOFINESHIFT]))
                             : base_iscale;

        // [crispy] Optionally draw skies horizontally linear.
        const int angle = ((an + (sky_mode == 1 ?
                            linearskyangle[x] : xtoviewangle[x])) ^ flip) >> ANGLETOSKYSHIFT;

        // [PN] Adjacent columns often share a sky angle: look up the column on change.
        if (angle != last_angle)
        {
            last_angle = angle;
            last_source = R_GetColumn(work->texture, angle);
        }

        // [PN] Sky columns always use the base column drawer.
        dc_x = x;
        dc_yl = yl;
        dc_yh = yh;
        dc_source = last_source;
        dc_colormap[0] = (lighttable_t *)colormap;
        dc_colormap[1] = (lighttable_t *)colormap;
        dc_brightmap = brightmap;
        dc_translation = translation;
        dc_iscale = iscale;
        dc_texturemid = texturemid;
        dc_texheight = texheight;

        basecolfunc();
    }
}

// -----------------------------------------------------------------------------
// R_ClearPlanes
// At begining of frame.
// -----------------------------------------------------------------------------

void R_ClearPlanes (void)
{
    int i;

    // [PN] Per-thread free list: the head is a TLS pointer, so init it lazily.
    if (freehead == NULL)
    {
        freehead = &freetail;
    }

    // [PN] Per-thread clip rows and row caches (kept out of the TLS image).
    if (floorclip == NULL)
    {
        floorclip = I_Realloc(NULL, MAXWIDTH * sizeof(*floorclip));
        ceilingclip = I_Realloc(NULL, MAXWIDTH * sizeof(*ceilingclip));
    }
    if (cachedheight == NULL)
    {
        cachedheight = I_Realloc(NULL, MAXHEIGHT * sizeof(*cachedheight));
        cacheddistance = I_Realloc(NULL, MAXHEIGHT * sizeof(*cacheddistance));
        cachedxstep = I_Realloc(NULL, MAXHEIGHT * sizeof(*cachedxstep));
        cachedystep = I_Realloc(NULL, MAXHEIGHT * sizeof(*cachedystep));
        spanstart = I_Realloc(NULL, MAXHEIGHT * sizeof(*spanstart));
    }

    // opening / clipping determination
    for (i = 0 ; i < viewwidth ; i++)
    {
        floorclip[i] = viewheight;
        ceilingclip[i] = -1;
    }

    // [PN] Optimize loop by avoiding unnecessary assignments and checks.
    // Only process non-null visplanes and simplify inner loop performance.
    for (i = 0; i < MAXVISPLANES; i++)
    {
        if (visplanes[i] != NULL)
        {
            *freehead = visplanes[i];
            visplanes[i] = NULL;
            while (*freehead)
            {
                freehead = &(*freehead)->next;
            }
        }
    }

    lastopening = openings;

    // texture calculation
    memset(cachedheight, 0, MAXHEIGHT * sizeof(*cachedheight));
}

// -----------------------------------------------------------------------------
// [crispy] remove MAXVISPLANES Vanilla limit
// New function, by Lee Killough
// -----------------------------------------------------------------------------

static visplane_t *const new_visplane (unsigned const int hash)
{
    visplane_t *check = freetail;

    if (!check)
    {
        check = calloc(1, sizeof(*check));
    }
    else if (!(freetail = freetail->next))
    {
        freehead = &freetail;
    }

    check->next = visplanes[hash];
    visplanes[hash] = check;

    return check;
}

// -----------------------------------------------------------------------------
// R_FindPlane
// -----------------------------------------------------------------------------

visplane_t *const R_FindPlane (fixed_t height, int picnum, int lightlevel, int colorbank)
{
    visplane_t *check;
    unsigned int hash;

    // [crispy] add support for MBF sky transfers
    if (picnum == skyflatnum || picnum & PL_SKYFLAT)
    {
        lightlevel = 0;   // killough 7/19/98: most skies map together
        colorbank = 0;    // [PN] Sky is always fullbright and not sector-tinted.

        // haleyjd 05/06/08: but not all. If height > viewpoint.z, set height to 1
        // instead of 0, to keep ceilings mapping with ceilings, and floors mapping
        // with floors.
        if (height > viewz)
        {
            height = 1;
        }
        else
        {
            height = 0;
        }
    }

    // New visplane algorithm uses hash table -- killough
    hash = visplane_hash(picnum, lightlevel, height, colorbank);

    for (check = visplanes[hash]; check; check = check->next)
        if (height == check->height && picnum == check->picnum 
        && lightlevel == check->lightlevel && colorbank == check->colorbank)
            return check;

    check = new_visplane(hash);

    check->height = height;
    check->picnum = picnum;
    check->lightlevel = lightlevel;
    check->colorbank = (unsigned short)colorbank;
    check->minx = SCREENWIDTH;
    check->maxx = -1;

    memset(check->top, UCHAR_MAX, viewwidth * sizeof(*check->top));

    return check;
}

// -----------------------------------------------------------------------------
// R_DupPlane
// -----------------------------------------------------------------------------

visplane_t *const R_DupPlane(const visplane_t *const pl, int start, int stop)
{
    visplane_t *new_pl = new_visplane(visplane_hash(pl->picnum, pl->lightlevel, pl->height, pl->colorbank));

    new_pl->height = pl->height;
    new_pl->picnum = pl->picnum;
    new_pl->lightlevel = pl->lightlevel;
    new_pl->colorbank = pl->colorbank;
    new_pl->minx = start;
    new_pl->maxx = stop;

    memset(new_pl->top, UCHAR_MAX, viewwidth * sizeof(*new_pl->top));

    return new_pl;
}

// -----------------------------------------------------------------------------
// R_CheckPlane
// -----------------------------------------------------------------------------

visplane_t *const R_CheckPlane (visplane_t *const pl, int start, int stop)
{
    int intrl, intrh, unionl, unionh, x;

    if (start < pl->minx)
    {
        intrl = pl->minx, unionl = start;
    }
    else
    {
        unionl = pl->minx, intrl = start;
    }

    if (stop  > pl->maxx)
    {
        intrh = pl->maxx, unionh = stop;
    }
    else
    {
        unionh = pl->maxx, intrh  = stop;
    }

    for (x=intrl ; x <= intrh && pl->top[x] == USHRT_MAX; x++);
    if (x > intrh)
    {
        // Can use existing plane; extend range
        pl->minx = unionl, pl->maxx = unionh;
        return pl;
    }
    else
    {
        // Cannot use existing plane; create a new one
        return R_DupPlane(pl, start, stop);
    }
}

// -----------------------------------------------------------------------------
// R_DrawPlanes
// At the end of each frame.
// -----------------------------------------------------------------------------

void R_DrawPlanes (void)
{
    plane_ctx_t seq_ctx = { 0 };
    seq_ctx.cachedheight = cachedheight;
    seq_ctx.cacheddistance = cacheddistance;
    seq_ctx.cachedxstep = cachedxstep;
    seq_ctx.cachedystep = cachedystep;
    seq_ctx.spanstart = spanstart;

    // [PN] Sky columns carry the current dc_brightmap and dc_translation.
    const byte *const sky_brightmap = dc_brightmap;
    const byte *const sky_translation = dc_translation;

    for (int i = 0 ; i < MAXVISPLANES ; i++)
    for (visplane_t *pl = visplanes[i] ; pl ; pl = pl->next, IDRender.numplanes++)
    if (pl->minx <= pl->maxx)
    {
        plane_work_t work;
        work.pl = pl;
        work.sky = R_IsSkyPlane(pl);

        if (work.sky)
        {
            R_PrepareSkyPlane(&work);
            R_DrawSkyPlane(&work, sky_brightmap, sky_translation);
        }
        else
        {
            R_PrepareFlatPlane(&work);
            R_DrawFlatPlane(&seq_ctx, &work);

            if (work.release)
            {
                W_ReleaseLumpNum(work.lumpnum);
            }
        }
    }
}
