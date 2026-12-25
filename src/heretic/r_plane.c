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

#include "i_system.h"
#include "deh_str.h"
#include "doomdef.h"
#include "m_misc.h"
#include "r_local.h"
#include "r_collight.h"

#include "id_vars.h"
#include "id_func.h"
#include "i_threads.h"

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

fixed_t swirlCoord_x;
fixed_t swirlCoord_y;

// Sky mapping
int skyflatnum;
int skytexture;
int skytexturemid;
fixed_t skyiscale;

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

// -----------------------------------------------------------------------------
// R_InitSkyMap
// -----------------------------------------------------------------------------

void R_InitSkyMap (void)
{
    skyflatnum = R_FlatNumForName(DEH_String("F_SKY1"));
    skytexturemid = 200 * FRACUNIT;
    skyiscale = FRACUNIT / vid_resolution;
}

#define FLATSCROLL(X) \
    ((interpfactor << (X)) - (((63 - ((leveltime >> 1) & 63)) << (X) & 63) * FRACUNIT))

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
    const byte         *brightmap;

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
    const byte         *brightmap;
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
    angle_t             an;
    angle_t             flip;
    fixed_t             base_iscale;
    fixed_t             texturemid;
    int                 texheight;
    const lighttable_t *colormap;
} plane_work_t;

static R_TLS int      interpfactor;
static R_TLS int     *spanstart;

static inline boolean R_IsSkyPlane (const visplane_t *const pl)
{
    return (pl->picnum == skyflatnum || (pl->picnum & PL_SKYFLAT));
}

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
    work->brightmap = R_BrightmapForFlatNum(lumpnum - firstflat);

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
        case 25:
        case 26:
        case 27:
        case 28:
        case 29:           // Scroll_North
            work->xsmooth = 0;
            work->ysmooth = FLATSCROLL(pl->special - 25);
            break;
        case 20:
        case 21:
        case 22:
        case 23:
        case 24:           // Scroll_East
            work->xsmooth = -FLATSCROLL(pl->special - 20);
            work->ysmooth = 0;
            break;
        case 30:
        case 31:
        case 32:
        case 33:
        case 34:           // Scroll_South
            work->xsmooth = 0;
            work->ysmooth = -FLATSCROLL(pl->special - 30);
            break;
        case 35:
        case 36:
        case 37:
        case 38:
        case 39:           // Scroll_West
            work->xsmooth = FLATSCROLL(pl->special - 35);
            work->ysmooth = 0;
            break;
        case 4:            // Scroll_EastLavaDamage
            work->xsmooth = -FLATSCROLL(3);
            work->ysmooth = 0;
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
        texturemid = skytexturemid;
    }

    work->texture = texture;
    work->an = an;
    work->flip = flip;
    work->base_iscale = skyiscale;
    work->texturemid = texturemid;
    work->texheight = R_GetPatchHeight(texture, 0);

    // [JN] Invulnerability affects sky feature.
    if (vis_invul_sky
    && (players[displayplayer].powers[pw_invulnerability] > BLINKTHRESHOLD
    || (players[displayplayer].powers[pw_invulnerability] & 8)))
    {
        work->colormap = fixedcolormap;
    }
    else
    {
        work->colormap = colormaps;
    }
}

static void R_ApplyPlaneCommand (const i_drawcmd_t *const cmd, const int x1, const int x2);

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

    i_drawcmd_t cmd;

    cmd.func = spanfunc;
    cmd.kind = I_DRAW_SPAN;
    cmd.x1 = x1;
    cmd.x2 = x2;
    cmd.y = y;
    cmd.source = ctx->source;
    cmd.colormap0 = cm0;
    cmd.colormap1 = cm1;
    cmd.brightmap = ctx->brightmap;
    cmd.translation = NULL;
    cmd.iscale = cmd.texturemid = 0;
    cmd.texheight = 0;
    cmd.xfrac = xfrac;
    cmd.yfrac = yfrac;
    cmd.xstep = ctx->cachedxstep[y];
    cmd.ystep = ctx->cachedystep[y];

    R_ApplyPlaneCommand(&cmd, x1, x2);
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
        spanstart = I_Realloc(NULL, MAXHEIGHT * sizeof(*spanstart));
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
    ctx->brightmap = work->brightmap;

    pl->top[pl->minx-1] = pl->top[work->stop] = USHRT_MAX;

    for (int x = pl->minx ; x <= work->stop ; x++)
    {
        R_MakeSpans(ctx, x, pl->top[x-1], pl->bottom[x-1], pl->top[x], pl->bottom[x]);
    }
}

// [PN] R_DrawSkyPlane: emits one visplane's sky columns.

static void R_DrawSkyPlane (const plane_work_t *const work,
                            const byte *const brightmap, const byte *const translation)
{
    visplane_t *const pl = work->pl;
    const fixed_t base_iscale = work->base_iscale;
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
                            linearskyangle[x] : xtoviewangle[x])) ^ gp_flip_levels ^ flip) >> ANGLETOSKYSHIFT;

        if (angle != last_angle)
        {
            last_angle = angle;
            last_source = R_GetColumn(work->texture, angle);
        }

        i_drawcmd_t cmd;

        // [PN] Sky columns always use the base column drawer.
        cmd.func = basecolfunc;
        cmd.kind = I_DRAW_COLUMN;
        cmd.x1 = x;
        cmd.x2 = yh;
        cmd.y = yl;
        cmd.source = last_source;
        cmd.colormap0 = colormap;
        cmd.colormap1 = colormap;
        cmd.brightmap = brightmap;
        cmd.translation = translation;
        cmd.iscale = iscale;
        cmd.texturemid = texturemid;
        cmd.texheight = texheight;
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

void R_DrawPlanes (void)
{
    plane_ctx_t seq_ctx = { 0 };
    seq_ctx.cachedheight = cachedheight;
    seq_ctx.cacheddistance = cacheddistance;
    seq_ctx.cachedxstep = cachedxstep;
    seq_ctx.cachedystep = cachedystep;
    seq_ctx.spanstart = spanstart;

    // [PN] Sky columns carry the main thread's current dc_brightmap and dc_translation.
    const byte *const sky_brightmap = dc_brightmap;
    const byte *const sky_translation = dc_translation;

    for (int i = 0 ; i < MAXVISPLANES ; i++)
    for (visplane_t *pl = visplanes[i] ; pl ; pl = pl->next)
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
        }
    }
}
