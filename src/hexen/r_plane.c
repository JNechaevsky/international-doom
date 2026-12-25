//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 1993-2008 Raven Software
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


// HEADER FILES ------------------------------------------------------------

#include "h2def.h"
#include "i_system.h"
#include "v_video.h"
#include "r_local.h"
#include "r_collight.h"
#include "p_spec.h"

#include "id_vars.h"
#include "id_func.h"
#include "i_threads.h"


// MACROS ------------------------------------------------------------------

// TYPES -------------------------------------------------------------------

// EXTERNAL FUNCTION PROTOTYPES --------------------------------------------

// PUBLIC FUNCTION PROTOTYPES ----------------------------------------------

// PRIVATE FUNCTION PROTOTYPES ---------------------------------------------

// EXTERNAL DATA DECLARATIONS ----------------------------------------------

// PUBLIC DATA DEFINITIONS -------------------------------------------------

int Sky1Texture;
int Sky2Texture;
fixed_t Sky1ColumnOffset;
fixed_t Sky2ColumnOffset;
int skyflatnum;
int skytexturemid;
fixed_t skyiscale;
boolean DoubleSky;
planefunction_t floorfunc, ceilingfunc;

// -----------------------------------------------------------------------------
// MAXVISPLANES is no longer a limit on the number of visplanes,
// but a limit on the number of hash slots; larger numbers mean
// better performance usually but after a point they are wasted,
// and memory and time overheads creep in.
//
// Lee Killough
// -----------------------------------------------------------------------------

#define MAXVISPLANES 128                     // must be a power of 2

// [PN] Column-slab render contexts: per-thread plan / clip state.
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

// -----------------------------------------------------------------------------========================================================================
// R_InitSky
// Called at level load.
// -----------------------------------------------------------------------------

void R_InitSky (int map)
{
    Sky1Texture = P_GetMapSky1Texture(map);
    Sky2Texture = P_GetMapSky2Texture(map);
    Sky1ScrollDelta = P_GetMapSky1ScrollDelta(map);
    Sky2ScrollDelta = P_GetMapSky2ScrollDelta(map);
    Sky1ColumnOffset = 0;
    Sky2ColumnOffset = 0;
    DoubleSky = P_GetMapDoubleSky(map);
}

// -----------------------------------------------------------------------------
// R_InitSkyMap
// -----------------------------------------------------------------------------

void R_InitSkyMap (void)
{
    skyflatnum = R_FlatNumForName("F_SKY");
    skytexturemid = 200 * FRACUNIT;
    skyiscale = FRACUNIT;
}

// [PN] Slab contexts draw planes inline; the main thread prepares each plane.

#define SKYTEXTUREMIDSHIFTED 200
#define FLATSCROLL(X) \
    ((interpfactor << (X)) - (((63 - ((leveltime >> 1) & 63)) << (X) & 63) * FRACUNIT))
#define SKYOFFSET2ANGLE(X) \
    ((angle_t)((int64_t)(X) * (1 << (ANGLETOSKYSHIFT - FRACBITS))))

typedef struct
{
    fixed_t             planeheight;
    lighttable_t **planezlight;
    int                 planecolorbank;
    fixed_t             swirl_x;
    fixed_t             swirl_y;
    fixed_t             xsmooth;
    fixed_t             ysmooth;
    const byte         *source;

    fixed_t *cachedheight;
    fixed_t *cacheddistance;
    fixed_t *cachedxstep;
    fixed_t *cachedystep;
    int     *spanstart;
} plane_ctx_t;

typedef struct
{
    visplane_t *pl;
    boolean     sky;

    // Flat plane.
    const byte         *source;
    fixed_t             planeheight;
    lighttable_t **planezlight;
    int                 planecolorbank;
    fixed_t             swirl_x;
    fixed_t             swirl_y;
    fixed_t             xsmooth;
    fixed_t             ysmooth;
    int                 stop;
    int                 lumpnum;
    boolean             release;

    // Sky plane.
    int                 texture;
    int                 texture2;
    boolean             double_sky;
    int                 offset;
    int                 offset2;
    angle_t             an;
    angle_t             an2;
    fixed_t             base_iscale;
    int                 texheight;
} plane_work_t;

static R_TLS int            interpfactor;
static R_TLS int            spanstart[MAXHEIGHT];
static R_TLS fixed_t        plane_sky_offset1, plane_sky_offset2;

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

        work->source = swirling == 1 ? R_SwirlingFlat(lumpnum) :
                       swirling == 2 ? R_WarpingFlat1(lumpnum) :
                       swirling == 3 ? R_WarpingFlat2(lumpnum) :
                       swirling == 4 ? R_WarpingFlat3(lumpnum) :
                                       W_CacheLumpNumAsRaw(lumpnum, PU_STATIC);
    }

    if (swirling == 1)
    {
        work->swirl_x = swirlCoord_x;
        work->swirl_y = swirlCoord_y;
    }
    else if (swirling > 1)
    {
        work->swirl_x = swirlCoord_x >> 2;
        work->swirl_y = swirlCoord_y >> 2;
    }
    else
    {
        work->swirl_x = 0;
        work->swirl_y = 0;
    }

    // [crispy] Use old value of interpfactor if uncapped and paused.
    if (vid_uncapped_fps && realleveltime > oldleveltime && !crl_freeze)
    {
        if (leveltime & 1)
        {
            interpfactor = (FRACUNIT + fractionaltic) >> 1;
        }
        else
        {
            interpfactor = fractionaltic >> 1;
        }
    }
    else if (!vid_uncapped_fps)
    {
        interpfactor = 0;
    }

    // [crispy] use smoothscrolloffsets to unconditionally animate scrolling floors
    switch (pl->special)
    {
        case 201:
        case 202:
        case 203:          // Scroll_North_xxx
            work->xsmooth = 0;
            work->ysmooth = FLATSCROLL(pl->special - 201);
            break;
        case 204:
        case 205:
        case 206:          // Scroll_East_xxx
            work->xsmooth = -FLATSCROLL(pl->special - 204);
            work->ysmooth = 0;
            break;
        case 207:
        case 208:
        case 209:          // Scroll_South_xxx
            work->xsmooth = 0;
            work->ysmooth = -FLATSCROLL(pl->special - 207);
            break;
        case 210:
        case 211:
        case 212:          // Scroll_West_xxx
            work->xsmooth = FLATSCROLL(pl->special - 210);
            work->ysmooth = 0;
            break;
        case 213:
        case 214:
        case 215:          // Scroll_NorthWest_xxx
            work->xsmooth = FLATSCROLL(pl->special - 213);
            work->ysmooth = FLATSCROLL(pl->special - 213);
            break;
        case 216:
        case 217:
        case 218:          // Scroll_NorthEast_xxx
            work->xsmooth = -FLATSCROLL(pl->special - 216);
            work->ysmooth = FLATSCROLL(pl->special - 216);
            break;
        case 219:
        case 220:
        case 221:          // Scroll_SouthEast_xxx
            work->xsmooth = -FLATSCROLL(pl->special - 219);
            work->ysmooth = -FLATSCROLL(pl->special - 219);
            break;
        case 222:
        case 223:
        case 224:          // Scroll_SouthWest_xxx
            work->xsmooth = FLATSCROLL(pl->special - 222);
            work->ysmooth = -FLATSCROLL(pl->special - 222);
            break;
        default:
            work->xsmooth = 0;
            work->ysmooth = 0;
            break;
    }

    work->planeheight = abs(pl->height - viewz);
    const int light = BETWEEN(0, LIGHTLEVELS-1, (pl->lightlevel >> LIGHTSEGSHIFT) + (extralight * LIGHTBRIGHT));
    work->planecolorbank = pl->colorbank;
    work->planezlight = zlight[light];
}

static void R_PrepareSkyPlane (plane_work_t *const work)
{
    visplane_t *const pl = work->pl;
    int texture, texture2 = 0;
    int offset = 0, offset2 = 0;
    angle_t an = viewangle, an2 = viewangle;
    int skyheight;

    if (DoubleSky)
    {
        texture = texturetranslation[Sky1Texture];
        texture2 = texturetranslation[Sky2Texture];

        if (vid_uncapped_fps)
        {
            an += SKYOFFSET2ANGLE(plane_sky_offset1);
            an2 += SKYOFFSET2ANGLE(plane_sky_offset2);
        }
        else
        {
            offset = Sky1ColumnOffset >> FRACBITS;
            offset2 = Sky2ColumnOffset >> FRACBITS;
        }

        skyheight = MIN(R_GetPatchHeight(texture, 0), R_GetPatchHeight(texture2, 0));
        work->double_sky = true;
    }
    else
    {
        if (pl->special == 200)
        {
            if (vid_uncapped_fps)
                an += SKYOFFSET2ANGLE(plane_sky_offset2);
            else
                offset = Sky2ColumnOffset >> FRACBITS;

            texture = texturetranslation[Sky2Texture];
        }
        else
        {
            if (vid_uncapped_fps)
                an += SKYOFFSET2ANGLE(plane_sky_offset1);
            else
                offset = Sky1ColumnOffset >> FRACBITS;

            texture = texturetranslation[Sky1Texture];
        }

        skyheight = R_GetPatchHeight(texture, 0);
        work->double_sky = false;
    }

    work->texture = texture;
    work->texture2 = texture2;
    work->offset = offset;
    work->offset2 = offset2;
    work->an = an;
    work->an2 = an2;
    work->base_iscale = FRACUNIT / vid_resolution;
    work->texheight = skyheight;
}

// -----------------------------------------------------------------------------
// R_MapPlane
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

    xfrac += ctx->xsmooth + ctx->swirl_x;
    yfrac += ctx->ysmooth + ctx->swirl_y;

    lighttable_t *cm;

    if (fixedcolormap)
    {
        cm = fixedcolormap;
    }
    else
    {
        unsigned int index = distance >> LIGHTZSHIFT;

        if (index >= MAXLIGHTZ)
            index = MAXLIGHTZ - 1;

        const lighttable_t *const base = ctx->planezlight[index];
        cm = ctx->planecolorbank
           ? R_ColLight_Apply(ctx->planecolorbank, base)
           : (lighttable_t *)base;
    }

    ds_x1 = x1;
    ds_x2 = x2;
    ds_y = y;
    ds_source = ctx->source;
    ds_colormap = cm;
    ds_xstep = ctx->cachedxstep[y];
    ds_ystep = ctx->cachedystep[y];
    ds_xfrac = xfrac;
    ds_yfrac = yfrac;
    spanfunc();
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

    // [PN] Per-thread clip rows, row caches and span starts (kept out of the TLS image).
    if (floorclip == NULL)
    {
        floorclip = I_Realloc(NULL, MAXWIDTH * sizeof(*floorclip));
        ceilingclip = I_Realloc(NULL, MAXWIDTH * sizeof(*ceilingclip));
        memset(floorclip, 0, MAXWIDTH * sizeof(*floorclip));
        memset(ceilingclip, 0, MAXWIDTH * sizeof(*ceilingclip));
    }
    if (cachedheight == NULL)
    {
        // [PN] The serial static arrays were zero-initialised; keep that for
        // flats at eye height, where cachedheight[y] == planeheight == 0 on
        // the first access and the remaining row caches are read directly.
        cachedheight = I_Realloc(NULL, MAXHEIGHT * sizeof(*cachedheight));
        cacheddistance = I_Realloc(NULL, MAXHEIGHT * sizeof(*cacheddistance));
        cachedxstep = I_Realloc(NULL, MAXHEIGHT * sizeof(*cachedxstep));
        cachedystep = I_Realloc(NULL, MAXHEIGHT * sizeof(*cachedystep));
        memset(cachedheight, 0, MAXHEIGHT * sizeof(*cachedheight));
        memset(cacheddistance, 0, MAXHEIGHT * sizeof(*cacheddistance));
        memset(cachedxstep, 0, MAXHEIGHT * sizeof(*cachedxstep));
        memset(cachedystep, 0, MAXHEIGHT * sizeof(*cachedystep));
        memset(spanstart, 0, MAXHEIGHT * sizeof(*spanstart));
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

visplane_t *const R_FindPlane (fixed_t height, int picnum, int lightlevel, int colorbank, int special)
{
    visplane_t *check;
    unsigned int hash;

    // Don't let low specials affect search
    if (special < 150)
        special = 0;

    if (picnum == skyflatnum)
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
        && lightlevel == check->lightlevel
        && colorbank == check->colorbank
        && special == check->special)
            return check;

    check = new_visplane(hash);

    check->height = height;
    check->picnum = picnum;
    check->lightlevel = lightlevel;
    check->colorbank = (unsigned short)colorbank;
    check->special = special;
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
    new_pl->special = pl->special;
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
    ctx->xsmooth = work->xsmooth;
    ctx->ysmooth = work->ysmooth;
    ctx->source = work->source;

    pl->top[pl->minx-1] = pl->top[work->stop] = USHRT_MAX;

    for (int x = pl->minx ; x <= work->stop ; x++)
    {
        R_MakeSpans(ctx, x, pl->top[x-1], pl->bottom[x-1], pl->top[x], pl->bottom[x]);
    }
}

// [PN] R_DrawSkyPlane: draws one visplane's sky columns with R_DrawSkyColumn.

static void R_ApplyPlaneCommand (const i_drawcmd_t *const cmd, const int x1, const int x2);

static void R_DrawSkyPlane (const plane_work_t *const work)
{
    visplane_t *const pl = work->pl;
    const fixed_t base_fracstep = work->base_iscale;
    const int sky_mode = vis_linear_sky;
    const int skyheight = work->texheight;
    const int texture = work->texture;
    const int texture2 = work->texture2;
    const int offset = work->offset;
    const int offset2 = work->offset2;

    for (int x = pl->minx ; x <= pl->maxx ; x++)
    {
        const int yl = pl->top[x];

        if (yl == USHRT_MAX || yl > (const int)pl->bottom[x])
        {
            continue;
        }

        const int yh = pl->bottom[x];

        // [PN] Cylindrical sky projection.
        const int fracstep = (sky_mode == 2)
                           ? FixedMul(base_fracstep, abs(finecosine[xtoviewangle[x] >> ANGLETOFINESHIFT]))
                           : base_fracstep;

        const byte *source;
        const byte *source2 = NULL;

        if (work->double_sky)
        {
            // [crispy] Optionally draw skies horizontally linear.
            const int angle = ((work->an + (sky_mode == 1 ?
                                linearskyangle[x] : xtoviewangle[x])) ^ gp_flip_levels) >> ANGLETOSKYSHIFT;
            const int angle2 = ((work->an2 + (sky_mode == 1 ?
                                 linearskyangle[x] : xtoviewangle[x])) ^ gp_flip_levels) >> ANGLETOSKYSHIFT;

            source = R_GetColumn(texture, angle + offset);
            source2 = R_GetColumn(texture2, angle2 + offset2);
        }
        else
        {
            const int angle = ((work->an + (sky_mode == 1 ?
                                linearskyangle[x] : xtoviewangle[x])) ^ gp_flip_levels) >> ANGLETOSKYSHIFT;

            source = R_GetColumn(texture, angle + offset);
        }

        i_drawcmd_t cmd;

        cmd.func = R_DrawSkyColumn;
        cmd.kind = I_DRAW_COLUMN;
        cmd.x1 = x;
        cmd.x2 = yh;
        cmd.y = yl;
        cmd.source = source;
        cmd.colormap0 = NULL;
        cmd.colormap1 = NULL;
        cmd.brightmap = source2;
        cmd.translation = NULL;
        cmd.iscale = fracstep;
        cmd.texturemid = SKYTEXTUREMIDSHIFTED * FRACUNIT + (yl - centery) * fracstep;
        cmd.texheight = skyheight;
        cmd.xfrac = cmd.yfrac = cmd.xstep = cmd.ystep = 0;

        R_ApplyPlaneCommand(&cmd, x, x);
    }
}

static void R_ApplyPlaneCommand (const i_drawcmd_t *const cmd, const int x1, const int x2)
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
        ds_colormap = (lighttable_t *)cmd->colormap0;
        ds_xstep = cmd->xstep;
        ds_ystep = cmd->ystep;
        ds_xfrac = cmd->xfrac + (fixed_t)((int64_t)dx * cmd->xstep);
        ds_yfrac = cmd->yfrac + (fixed_t)((int64_t)dx * cmd->ystep);

        cmd->func();
    }
}

void R_DrawPlanes (void)
{
    // [PN] Interpolate sky scrolling for uncapped framerate.
    plane_sky_offset1 = Sky1ColumnOffset;
    plane_sky_offset2 = Sky2ColumnOffset;

    if (vid_uncapped_fps && realleveltime > oldleveltime && !crl_freeze)
    {
        plane_sky_offset1 += FixedMul(fractionaltic, Sky1ScrollDelta);
        plane_sky_offset2 += FixedMul(fractionaltic, Sky2ScrollDelta);
    }

    plane_ctx_t seq_ctx = { 0 };
    seq_ctx.cachedheight = cachedheight;
    seq_ctx.cacheddistance = cacheddistance;
    seq_ctx.cachedxstep = cachedxstep;
    seq_ctx.cachedystep = cachedystep;
    seq_ctx.spanstart = spanstart;

    for (int i = 0 ; i < MAXVISPLANES ; i++)
    for (visplane_t *pl = visplanes[i] ; pl ; pl = pl->next)
    if (pl->minx <= pl->maxx)
    {
        plane_work_t work;
        work.pl = pl;
        work.sky = (pl->picnum == skyflatnum);

        if (work.sky)
        {
            R_PrepareSkyPlane(&work);
            R_DrawSkyPlane(&work);
        }
        else
        {
            R_PrepareFlatPlane(&work);
            R_DrawFlatPlane(&seq_ctx, &work);
        }
    }
}
