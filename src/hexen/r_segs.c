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


#include "i_system.h"
#include "i_threads.h"
#include "h2def.h"
#include "r_local.h"
#include "r_collight.h"

#include "id_func.h"


// True if any of the segs textures might be visible.
static R_TLS boolean segtextured;

// False if the back side is the same plane.
static R_TLS boolean markfloor;
static R_TLS boolean markceiling;

static R_TLS boolean maskedtexture;
static R_TLS int  toptexture;
static R_TLS int  bottomtexture;
static R_TLS int  midtexture;

// Regular wall
R_TLS angle_t         rw_normalangle;
R_TLS fixed_t         rw_distance;
// [PN] Full angle-clipped wall extent for the current R_ClipWallSegment call.
static R_TLS angle_t  rw_centerangle;
static R_TLS fixed_t  rw_x;
static R_TLS fixed_t  rw_stopx;
static R_TLS fixed_t  rw_offset;
static R_TLS int64_t  rw_scale;
static R_TLS int64_t  rw_scalestep;
static R_TLS fixed_t  rw_midtexturemid;
static R_TLS fixed_t  rw_toptexturemid;
static R_TLS fixed_t  rw_bottomtexturemid;

static R_TLS fixed_t  worldtop;
static R_TLS fixed_t  worldbottom;
static R_TLS fixed_t  worldhigh;
static R_TLS fixed_t  worldlow;

static R_TLS int64_t  pixhigh;
static R_TLS int64_t  pixlow;
static R_TLS int64_t  pixhighstep;
static R_TLS int64_t  pixlowstep;

static R_TLS int64_t  topfrac;
static R_TLS int64_t  topstep;

static R_TLS int64_t  bottomfrac;
static R_TLS int64_t  bottomstep;

// [PN] Per-segment column caches for the wall loop (see R_InitColumnMap).
static R_TLS r_columnmap_t rw_midcolmap;
static R_TLS r_columnmap_t rw_topcolmap;
static R_TLS r_columnmap_t rw_botcolmap;

// [PN] Precise wall scaling.
#define WALLSCALEBITS   (20 - FRACBITS)
#define WALLEDGEBITS    (2 * FRACBITS)
#define WALLEDGEUNIT    (INT64_C(1) << WALLEDGEBITS)

static inline int64_t R_ToWallScale (const fixed_t scale)
{
    return (int64_t)scale * (1 << WALLSCALEBITS);
}

static inline fixed_t R_WallScaleToFixed (const int64_t scale)
{
    return (fixed_t)(scale >> WALLSCALEBITS);
}

static inline int R_WallTopToScreen (const int64_t edge)
{
    const int64_t y = (edge + WALLEDGEUNIT - 1) >> WALLEDGEBITS;

    if (y < -1)
    {
        return -1;
    }
    if (y > viewheight)
    {
        return viewheight;
    }

    return (int)y;
}

static inline int R_WallBottomToScreen (const int64_t edge)
{
    const int64_t y = edge >> WALLEDGEBITS;

    if (y < -1)
    {
        return -1;
    }
    if (y > viewheight)
    {
        return viewheight;
    }

    return (int)y;
}

// [PN] Column lookup with the per-segment cached mask/offset/base.
static inline byte *R_WallColumn (const r_columnmap_t *const map, const int col)
{
    if (map->base != NULL && map->mask + 1 == map->width)
    {
        return (byte *)map->base + map->columnofs[(unsigned)col & (unsigned)map->mask];
    }
    return R_GetColumn(map->texnum, col);
}

R_TLS lighttable_t **walllights;

R_TLS int *maskedtexturecol;      // [JN] 32-bit integer math

// -----------------------------------------------------------------------------
// R_RenderMaskedSegRange
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// R_MaskedSegColumns
//  [PN] Draws masked mid-texture columns [c0, c1) of one drawseg (thread-safe).
// -----------------------------------------------------------------------------

typedef struct
{
    const drawseg_t *ds;
    int      texnum;
    int      x1;
    int64_t  scale0;
    int64_t  scalestep;
    fixed_t  texturemid;
    // [PN] Workers must not read the caller's TLS render state.
    int     *maskedcol;
    int     *floorclip;
    int     *ceilingclip;
    lighttable_t *const *walllights;
    const sector_t *frontsector;
    void   (*colfunc)(void);
} rmasked_job_t;

static void R_MaskedSegColumns (void *userdata, const int c0, const int c1)
{
    R_ResetSprunState();
    const rmasked_job_t *const job = (const rmasked_job_t *)userdata;
    const int texnum = job->texnum;
    int *const maskedcol = job->maskedcol;
    int64_t scale = job->scale0 + (int64_t)c0 * job->scalestep;

    dc_texturemid = job->texturemid;
    dc_x = job->x1 + c0;

    for (int i = c0; i < c1; i++, dc_x++, scale += job->scalestep)
    {
        // calculate lighting
        if (maskedcol[dc_x] != INT_MAX)  // [JN] 32-bit integer math
        {
            spryscale = R_WallScaleToFixed(scale);

            if (!fixedcolormap)
            {
                unsigned const int index = (spryscale / vid_resolution) >> LIGHTSCALESHIFT;

                // [crispy] brightmaps for mid-textures
                dc_brightmap = texturebrightmap[texnum];
                // [PN] Fast path keeps vanilla pointer when sector uses neutral bank 0.
                const lighttable_t *const base = job->walllights[MIN(index, MAXLIGHTSCALE-1)];
                dc_colormap[0] = job->frontsector->lightbank
                               ? R_ColLight_Apply(job->frontsector->lightbank, base)
                               : (lighttable_t *)base;
                dc_colormap[1] = (vis_brightmaps && LevelUseFullBright) ? colormaps : dc_colormap[0];
            }
            else
            {
                // [PN] Worker TLS colormaps are not inherited from the caller.
                dc_colormap[0] = dc_colormap[1] = fixedcolormap;
            }

            // [crispy] apply Killough's int64 sprtopscreen overflow fix
            // from winmbf/Source/r_segs.c:174-191
            // killough 3/2/98:
            //
            // This calculation used to overflow and cause crashes in Doom:
            //
            // sprtopscreen = centeryfrac - FixedMul(dc_texturemid, spryscale);
            //
            // This code fixes it, by using double-precision intermediate
            // arithmetic and by skipping the drawing of 2s normals whose
            // mapping to screen coordinates is totally out of range:
            {
                const int64_t t = ((int64_t) centeryfrac << FRACBITS)
                                -  (int64_t) dc_texturemid * spryscale;

                if (t + (int64_t) textureheight[texnum] * spryscale < 0
                ||  t > (int64_t) SCREENHEIGHT << FRACBITS * 2)
                {
                    continue;
                }

                sprtopscreen = (int64_t)(t >> FRACBITS); // [crispy] 64-bit integer math
            }

            dc_iscale = UINT_MAX / (unsigned)spryscale;

            // draw the texture
            const column_t *const col = (column_t *)((byte *)R_GetColumnMod(texnum,maskedcol[dc_x]) -3);

            R_DrawMaskedColumnClipped (col, job->floorclip[dc_x],
                                       job->ceilingclip[dc_x], -1, job->colfunc);
            maskedcol[dc_x] = INT_MAX;  // [JN] 32-bit integer math
        }
    }
}

void R_RenderMaskedSegRange (const drawseg_t *const ds, int x1, int x2)
{
    // Calculate light table.
    // Use different light tables
    //   for horizontal / vertical / diagonal. Diagonal?
    // OPTIMIZE: get rid of LIGHTSEGSHIFT globally
    curline = ds->curline;
    frontsector = curline->frontsector;
    backsector = curline->backsector;
    const int texnum = texturetranslation[curline->sidedef->midtexture];

    // [crispy] smooth diminishing lighting
    const int lightnum = (frontsector->lightlevel >> LIGHTSEGSHIFT)
                       + (extralight * LIGHTBRIGHT);

    walllights = scalelight[BETWEEN(0, LIGHTLEVELS-1, lightnum)];

    maskedtexturecol = ds->maskedtexturecol;
    int64_t scale = (r_slab_active ? ds->slab_scale0 : R_ToWallScale(ds->scale1))
                  + (x1 - ds->x1) * ds->scalestep;

    mfloorclip = ds->sprbottomclip;
    mceilingclip = ds->sprtopclip;

    // find positioning
    if (curline->linedef->flags & ML_DONTPEGBOTTOM)
    {
        dc_texturemid = frontsector->interpfloorheight > backsector->interpfloorheight
                      ? frontsector->interpfloorheight : backsector->interpfloorheight;
        dc_texturemid = dc_texturemid + textureheight[texnum] - viewz;
    }
    else
    {
        dc_texturemid = frontsector->interpceilingheight < backsector->interpceilingheight
                      ? frontsector->interpceilingheight : backsector->interpceilingheight;
        dc_texturemid = dc_texturemid - viewz;
    }

    dc_texturemid += curline->sidedef->rowoffset;

    if (fixedcolormap)
        dc_colormap[0] = dc_colormap[1] = fixedcolormap;

    // draw the columns
    rmasked_job_t job;
    job.ds = ds;
    job.texnum = texnum;
    job.x1 = x1;
    job.scale0 = scale;
    job.scalestep = ds->scalestep;
    job.texturemid = dc_texturemid;
    job.maskedcol = maskedtexturecol;
    job.floorclip = mfloorclip;
    job.ceilingclip = mceilingclip;
    job.walllights = walllights;
    job.frontsector = frontsector;
    job.colfunc = colfunc;

    // [PN] Build the composite on the main thread: R_GenerateComposite()
    // allocates from the zone and is not thread-safe.
    R_GetColumnMod(texnum, 0);

    // [PN] No nested pool dispatch from a slab thread: draw its slice inline.
    if (x2 - x1 + 1 >= 128 && !r_slab_active)
        I_ThreadsRunRange(x2 - x1 + 1, 32, R_MaskedSegColumns, &job);
    else
        R_MaskedSegColumns(&job, 0, x2 - x1 + 1);
}

// -----------------------------------------------------------------------------
// R_RenderSegLoop
// Draws zero, one, or two textures (and possibly a masked texture) for walls.
// Can draw or mark the starting pixel of floor and ceiling textures.
// -----------------------------------------------------------------------------

static R_TLS boolean didsolidcol;  // True if at least one column was marked solid

// [PN] R_RenderSegLoopSingle: fast path for a textured single-sided wall.

static void R_RenderSegLoopSingle (void)
{
    int            x = rw_x;
    const int      stopx = rw_stopx;
    int64_t        scale = rw_scale;
    const int64_t  scalestep = rw_scalestep;
    int64_t        topfrac_l = topfrac;
    const int64_t  topstep_l = topstep;
    int64_t        bottomfrac_l = bottomfrac;
    const int64_t  bottomstep_l = bottomstep;
    const angle_t  centerangle = rw_centerangle;
    const fixed_t  offset = rw_offset;
    const fixed_t  distance = rw_distance;
    const fixed_t  midtexturemid_l = rw_midtexturemid;
    const boolean  do_ceiling = markceiling;
    const boolean  do_floor = markfloor;
    const int      midtex = midtexture;
    const int      lightbank = frontsector->lightbank;
    const boolean  brightmaps = vis_brightmaps && LevelUseFullBright;
    const lighttable_t *const fixedcm = fixedcolormap;
    lighttable_t *const *const walllights_l = walllights;
    visplane_t *const ceilingplane_l = ceilingplane;
    visplane_t *const floorplane_l = floorplane;
    const r_columnmap_t *const midcolmap = &rw_midcolmap;
    const int      texheight_l = textureheight[midtex] >> FRACBITS;
    const byte    *const brightmap_l = texturebrightmap[midtex];
    fixed_t texturecolumn = 0;

    for ( ; x < stopx ; x++)
    {
        // mark floor / ceiling areas
        int yl = R_WallTopToScreen(topfrac_l);
        int yh = R_WallBottomToScreen(bottomfrac_l);

        int r_bottom, r_top = ceilingclip[x]+1;

        if (yl < r_top)
        {
            yl = r_top;
        }

        if (do_ceiling)
        {
            r_bottom = yl-1;

            if (r_bottom >= floorclip[x])
            {
                r_bottom = floorclip[x]-1;
            }
            if (r_top <= r_bottom && !r_slab_dry)
            {
                ceilingplane_l->top[x] = r_top;
                ceilingplane_l->bottom[x] = r_bottom;
            }

            ceilingclip[x] = r_bottom;
        }

        r_bottom = floorclip[x]-1;

        if (yh > r_bottom)
        {
            yh = r_bottom;
        }

        if (do_floor)
        {
            r_top = yh < ceilingclip[x] ? ceilingclip[x] : yh;

            if (++r_top <= r_bottom && !r_slab_dry)
            {
                floorplane_l->top[x] = r_top;
                floorplane_l->bottom[x] = r_bottom;
            }

            floorclip[x] = r_top;
        }

        if (!r_slab_dry)
        {
            // texturecolumn and lighting
            const fixed_t fracscale = R_WallScaleToFixed(scale);
            const angle_t angle = ((centerangle + xtoviewangle[x]) >> ANGLETOFINESHIFT) & 0xFFF;

            texturecolumn = offset - FixedMul(finetangent[angle], distance);
            texturecolumn >>= FRACBITS;

            if (!fixedcm)
            {
                int index = (fracscale / vid_resolution) >> LIGHTSCALESHIFT;

                if (index >= MAXLIGHTSCALE)
                {
                    index = MAXLIGHTSCALE-1;
                }

                const lighttable_t *const base = walllights_l[index];
                dc_colormap[0] = lightbank
                               ? R_ColLight_Apply(lightbank, base)
                               : (lighttable_t *)base;
                dc_colormap[1] = brightmaps ? colormaps : dc_colormap[0];
            }
            else
            {
                dc_colormap[0] = dc_colormap[1] = (lighttable_t *)fixedcm;
            }

            dc_x = x;
            dc_iscale = UINT_MAX / (unsigned)fracscale;

            // single-sided middle texture
            dc_yl = yl;
            dc_yh = yh;
            dc_texturemid = midtexturemid_l;
            dc_source = R_WallColumn(midcolmap, texturecolumn);
            dc_texheight = texheight_l;
            dc_brightmap = brightmap_l;
            R_QueueColumn ();
        }
        ceilingclip[x] = viewheight;
        floorclip[x] = -1;

        scale += scalestep;
        topfrac_l += topstep_l;
        bottomfrac_l += bottomstep_l;
    }

    rw_x = x;
    rw_scale = scale;
    topfrac = topfrac_l;
    bottomfrac = bottomfrac_l;
}

static void R_RenderSegLoop (void)
{
    // [PN] The common single-sided wall has no tiers at all.
    if (midtexture)
    {
        R_RenderSegLoopSingle ();
        return;
    }

    // [PN] Local copies of the per-segment state, written back once after the loop.
    int            x = rw_x;
    const int      stopx = rw_stopx;
    int64_t        scale = rw_scale;
    const int64_t  scalestep = rw_scalestep;
    int64_t        topfrac_l = topfrac;
    const int64_t  topstep_l = topstep;
    int64_t        bottomfrac_l = bottomfrac;
    const int64_t  bottomstep_l = bottomstep;
    int64_t        pixhigh_l = pixhigh;
    const int64_t  pixhighstep_l = pixhighstep;
    int64_t        pixlow_l = pixlow;
    const int64_t  pixlowstep_l = pixlowstep;
    const angle_t  centerangle = rw_centerangle;
    const fixed_t  offset = rw_offset;
    const fixed_t  distance = rw_distance;
    const fixed_t  toptexturemid_l = rw_toptexturemid;
    const fixed_t  bottomtexturemid_l = rw_bottomtexturemid;
    const boolean  do_ceiling = markceiling;
    const boolean  do_floor = markfloor;
    const boolean  textured = segtextured;
    const int      toptex = toptexture;
    const int      bottex = bottomtexture;
    const boolean  masked = maskedtexture;
    const int      lightbank = frontsector->lightbank;
    const boolean  brightmaps = vis_brightmaps && LevelUseFullBright;
    const lighttable_t *const fixedcm = fixedcolormap;
    lighttable_t *const *const walllights_l = walllights;
    visplane_t *const ceilingplane_l = ceilingplane;
    visplane_t *const floorplane_l = floorplane;
    boolean        solid_marked = false;
    const r_columnmap_t *const topcolmap = &rw_topcolmap;
    const r_columnmap_t *const botcolmap = &rw_botcolmap;
    const int      toptexheight = toptex ? (textureheight[toptex] >> FRACBITS) : 0;
    const int      bottexheight = bottex ? (textureheight[bottex] >> FRACBITS) : 0;
    const byte    *const topbrightmap = toptex ? texturebrightmap[toptex] : NULL;
    const byte    *const botbrightmap = bottex ? texturebrightmap[bottex] : NULL;
    fixed_t texturecolumn = 0;

    for ( ; x < stopx ; x++)
    {
        // mark floor / ceiling areas
        int yl = R_WallTopToScreen(topfrac_l);
        int yh = R_WallBottomToScreen(bottomfrac_l);

        // no space above wall?
        int r_bottom, r_top = ceilingclip[x]+1;

        if (yl < r_top)
        {
            yl = r_top;
        }

        if (do_ceiling)
        {
            r_bottom = yl-1;

            if (r_bottom >= floorclip[x])
            {
                r_bottom = floorclip[x]-1;
            }
            if (r_top <= r_bottom && !r_slab_dry)
            {
                ceilingplane_l->top[x] = r_top;
                ceilingplane_l->bottom[x] = r_bottom;
            }

            ceilingclip[x] = r_bottom;
        }

        r_bottom = floorclip[x]-1;

        if (yh > r_bottom)
        {
            yh = r_bottom;
        }

        if (do_floor)
        {
            r_top = yh < ceilingclip[x] ? ceilingclip[x] : yh;

            if (++r_top <= r_bottom && !r_slab_dry)
            {
                floorplane_l->top[x] = r_top;
                floorplane_l->bottom[x] = r_bottom;
            }

            floorclip[x] = r_top;
        }

        // texturecolumn and lighting are independent of wall tiers
        if (textured && !r_slab_dry)
        {
            const fixed_t fracscale = R_WallScaleToFixed(scale);

            // calculate texture offset
            // [PN] ASAN: Keep angle in finetangent array
            const angle_t angle = ((centerangle + xtoviewangle[x]) >> ANGLETOFINESHIFT) & 0xFFF;
            texturecolumn = offset - FixedMul(finetangent[angle], distance);
            texturecolumn >>= FRACBITS;

            // calculate lighting
            if (!fixedcm)
            {
                int index = (fracscale / vid_resolution) >> LIGHTSCALESHIFT;

                if (index >= MAXLIGHTSCALE)
                {
                    index = MAXLIGHTSCALE-1;
                }

                // [crispy] optional brightmaps
                // [PN] Fast path keeps vanilla pointer when sector uses neutral bank 0.
                const lighttable_t *const base = walllights_l[index];
                dc_colormap[0] = lightbank
                               ? R_ColLight_Apply(lightbank, base)
                               : (lighttable_t *)base;
                dc_colormap[1] = brightmaps ? colormaps : dc_colormap[0];
            }
            else
            {
                dc_colormap[0] = dc_colormap[1] = (lighttable_t *)fixedcm;
            }

            dc_x = x;
            dc_iscale = UINT_MAX / (unsigned)fracscale;
        }

        // [PN] Only two-sided walls reach this loop.
        if (toptex)
        {
            // top wall
            const int mid = MIN(R_WallBottomToScreen(pixhigh_l), floorclip[x] - 1);
            pixhigh_l += pixhighstep_l;

            if (mid >= yl)
            {
                if (!r_slab_dry)
                {
                    dc_yl = yl;
                    dc_yh = mid;
                    dc_texturemid = toptexturemid_l;
                    dc_source = R_WallColumn(topcolmap, texturecolumn);
                    dc_texheight = toptexheight;
                    dc_brightmap = topbrightmap;
                    R_QueueColumn ();
                }
                ceilingclip[x] = mid;
            }
            else
            {
                ceilingclip[x] = yl-1;
            }
        }
        else
        {
            // no top wall
            if (do_ceiling)
            {
                ceilingclip[x] = yl-1;
            }
        }

        if (bottex)
        {
            // bottom wall
            const int mid = MAX(R_WallTopToScreen(pixlow_l), ceilingclip[x] + 1);
            pixlow_l += pixlowstep_l;

            if (mid <= yh)
            {
                if (!r_slab_dry)
                {
                    dc_yl = mid;
                    dc_yh = yh;
                    dc_texturemid = bottomtexturemid_l;
                    dc_source = R_WallColumn(botcolmap, texturecolumn);
                    dc_texheight = bottexheight;
                    dc_brightmap = botbrightmap;
                    R_QueueColumn ();
                }
                floorclip[x] = mid;
            }
            else
            {
                floorclip[x] = yh+1;
            }
        }
        else
        {
            // no bottom wall
            if (do_floor)
            {
                floorclip[x] = yh+1;
            }
        }

        // [JN] cph - if we completely blocked further sight through this column,
        // add this info to the solid columns array for r_bsp.c
        if ((do_ceiling || do_floor) && (floorclip[x] <= ceilingclip[x] + 1))
        {
            solidcol[x] = 1;
            solid_marked = true;
        }

        if (masked && !r_slab_dry)
        {
            // save texturecol for backdrawing of masked mid texture
            maskedtexturecol[x] = texturecolumn;
        }

        scale += scalestep;
        topfrac_l += topstep_l;
        bottomfrac_l += bottomstep_l;
    }

    rw_x = x;
    rw_scale = scale;
    topfrac = topfrac_l;
    bottomfrac = bottomfrac_l;
    pixhigh = pixhigh_l;
    pixlow = pixlow_l;
    didsolidcol = solid_marked;
}

// -----------------------------------------------------------------------------
// R_ScaleFromGlobalAngle
// -----------------------------------------------------------------------------

static fixed_t R_ScaleFromGlobalAngle (angle_t visangle)
{
    const angle_t anglea = ANG90 + (visangle - viewangle);
    const angle_t angleb = ANG90 + (visangle - rw_normalangle);
    const fixed_t den = FixedMul(rw_distance, finesine[anglea >> ANGLETOFINESHIFT]);
    const fixed_t num = FixedMul(projection, finesine[angleb >> ANGLETOFINESHIFT]) << detailshift;

    return MAX(256, FixedDiv(num, den));
}

// -----------------------------------------------------------------------------
// R_StoreWallRange
// A wall segment will be drawn
//  between start and stop pixels (inclusive).
// -----------------------------------------------------------------------------

// [Alaux] wallstart and wallstop are the edges of the wall
// clipped to the screen (but not necessarily the slab)
//
void R_StoreWallRange (int start, int stop, int wallstart, int wallstop)
{
    if (!r_slab_active)
        IDRender.numsegs++;

    // [crispy] remove MAXDRAWSEGS Vanilla limit
    if (ds_p == drawsegs+maxdrawsegs)
    {
        unsigned newmax = maxdrawsegs ? maxdrawsegs*2 : 128; // killough
        drawsegs = I_Realloc(drawsegs,newmax*sizeof(*drawsegs));
        ds_p = drawsegs+maxdrawsegs;
        maxdrawsegs = newmax;
    }

#ifdef RANGECHECK
    if (start >= viewwidth || start > stop)
        I_Error("Bad R_RenderWallRange: %i to %i", start , stop);
#endif

    sidedef = curline->sidedef;
    linedef = curline->linedef;

    // mark the segment as visible for auto map
    linedef->flags |= ML_MAPPED;

    // [crispy] (flags & ML_MAPPED) is all we need to know for automap
    if (automapactive && !automap_overlay)
    {
        return;
    }

    // calculate rw_distance for scale calculation
    rw_normalangle = curline->r_angle + ANG90; // [crispy] use recalculated angle

    // [crispy] fix long wall wobble
    // thank you very much Linguica, Andrey Budko and kb1
    // http://www.doomworld.com/vb/post/1340718
    // shift right to avoid possibility of int64 overflow in rw_distance calculation
    const uint32_t len = curline->length;
    const int64_t dx = ((int64_t)curline->v2->r_x - curline->v1->r_x) >> 1;
    const int64_t dy = ((int64_t)curline->v2->r_y - curline->v1->r_y) >> 1;
    const int64_t dx1 = ((int64_t)viewx - curline->v1->r_x) >> 1;
    const int64_t dy1 = ((int64_t)viewy - curline->v1->r_y) >> 1;
    const int64_t dist = ((dy * dx1 - dx * dy1) / len) << 1;
    rw_distance = (fixed_t)BETWEEN(INT_MIN, INT_MAX, dist);

    ds_p->x1 = rw_x = start;
    ds_p->x2 = stop;
    ds_p->curline = curline;
    rw_stopx = stop+1;

    // [JN] killough 1/6/98, 2/1/98: remove limit on openings
    {     
        const size_t pos = lastopening - openings;
        const size_t need = (rw_stopx - start)*sizeof(*lastopening) + pos;

        if (need > maxopenings)
        {
            drawseg_t *ds;                // jff 8/9/98 needed for fix from ZDoom
            const int *const oldopenings = openings;  // dropoff overflow
            const int *const oldlast = lastopening;   // dropoff overflow

            do
            {
                maxopenings = maxopenings ? maxopenings*2 : 16384;
            } while (need > maxopenings);

            openings = I_Realloc(openings, maxopenings * sizeof(*openings));
            lastopening = openings + pos;

            // jff 8/9/98 borrowed fix for openings from ZDOOM1.14
            // [RH] We also need to adjust the openings pointers that
            //    were already stored in drawsegs.
            for (ds = drawsegs; ds < ds_p; ds++)
            {
#define ADJUST(p) if (ds->p + ds->x1 >= oldopenings && ds->p + ds->x1 <= oldlast)\
            ds->p = ds->p - oldopenings + openings;
                ADJUST (maskedtexturecol);
                ADJUST (sprtopclip);
                ADJUST (sprbottomclip);
            }
#undef ADJUST
        }
    }

    // calculate scale at both ends and step
    //
    // [Alaux] When using multithreading with load balancing, when the slabs are resized,
    // the walls may shimmer because the texture-mapping parameters differ slightly
    // depending on where the wall begins and ends on the screen
    //
    // To mitigate this, we calculate the scales at the edges of the wall
    // clipped only to the screen (which will be consistent across slabs)
    // and use the step between them to calculate the scales at the edges
    // of the slice of wall that this slab is going to draw
    //
    // [PN] Serial K=1 keeps the exact old local-endpoint scale path.
    fixed_t edge_scale1, edge_delta;
    int     edge_steps;
    int     edge_advance = 0;
    {
        const fixed_t scale_a = R_ScaleFromGlobalAngle (viewangle + xtoviewangle[start]);
        const fixed_t scale_b = (stop > start)
                              ? R_ScaleFromGlobalAngle (viewangle + xtoviewangle[stop])
                              : scale_a;

        if (r_slab_wall_edges && wallstop > wallstart)
        {
            const int steps = wallstop - wallstart;
            const fixed_t wall_scale_a = R_ScaleFromGlobalAngle (viewangle + xtoviewangle[wallstart]);
            const fixed_t wall_scale_b = R_ScaleFromGlobalAngle (viewangle + xtoviewangle[wallstop]);
            const int64_t full_step = R_ToWallScale(wall_scale_b - wall_scale_a) / steps;
            const int64_t local_scale = R_ToWallScale(wall_scale_a)
                                      + (int64_t)(start - wallstart) * full_step;

            rw_scale = local_scale;
            rw_scalestep = full_step;
            ds_p->scale1 = R_WallScaleToFixed(local_scale);
            ds_p->scale2 = (stop > start)
                         ? R_WallScaleToFixed(local_scale + (int64_t)(stop - start) * full_step)
                         : ds_p->scale1;
            ds_p->scalestep = full_step;
            // [Alaux] Save these for sprite clipping
            ds_p->clipscale1 = wall_scale_a;
            ds_p->clipscale2 = wall_scale_b;

            edge_scale1 = wall_scale_a;
            edge_delta = wall_scale_a - wall_scale_b;
            edge_steps = steps;
            edge_advance = start - wallstart;
        }
        else
        {
            const int steps = MAX(1, stop - start);
            const int64_t full_scale = R_ToWallScale(scale_a);
            const int64_t full_step = R_ToWallScale(scale_b - scale_a) / steps;

            ds_p->scale1 = scale_a;
            ds_p->scale2 = scale_b;
            ds_p->clipscale1 = scale_a;
            ds_p->clipscale2 = scale_b;
            rw_scale = full_scale;
            ds_p->scalestep = rw_scalestep = full_step;

            edge_scale1 = scale_a;
            edge_delta = scale_a - scale_b;
            edge_steps = steps;
        }
    }

    ds_p->slab_scale0 = rw_scale;

    // calculate texture boundaries
    //  and decide if floor / ceiling marks are needed
    worldtop = frontsector->interpceilingheight - viewz;
    worldbottom = frontsector->interpfloorheight - viewz;

    midtexture = toptexture = bottomtexture = maskedtexture = 0;
    ds_p->maskedtexturecol = NULL;

    if (!backsector)
    {
        // single sided line
        midtexture = texturetranslation[sidedef->midtexture];
        // a single sided line is terminal, so it must mark ends
        markfloor = markceiling = true;
        if (!r_slab_dry)
        {
            if (linedef->flags & ML_DONTPEGBOTTOM)
            {
                const fixed_t vtop = frontsector->interpfloorheight
                                   + textureheight[sidedef->midtexture];
                // bottom of texture at bottom
                rw_midtexturemid = vtop - viewz;
            }
            else
            {
                // top of texture at top
                rw_midtexturemid = worldtop;
            }

            rw_midtexturemid += sidedef->rowoffset;

            ds_p->silhouette = SIL_BOTH;
            ds_p->sprtopclip = screenheightarray;
            ds_p->sprbottomclip = negonearray;
            ds_p->bsilheight = INT_MAX;
            ds_p->tsilheight = INT_MIN;
        }
    }
    else
    {
        // two sided line
        ds_p->sprtopclip = ds_p->sprbottomclip = NULL;
        ds_p->silhouette = 0;

        if (!r_slab_dry)
        {
            // [JN] cph - closed 2S line e.g. door
            if (R_GetLineFlags(linedef) & RF_CLOSED)
            {
                // cph - killough's (outdated) comment follows - this deals with both
                // "automap fixes", his and mine
                // killough 1/17/98: this test is required if the fix
                // for the automap bug (r_bsp.c) is used, or else some
                // sprites will be displayed behind closed doors. That
                // fix prevents lines behind closed doors with dropoffs
                // from being displayed on the automap.

                ds_p->silhouette = SIL_BOTH;
                ds_p->sprbottomclip = negonearray;
                ds_p->bsilheight = INT_MAX;
                ds_p->sprtopclip = screenheightarray;
                ds_p->tsilheight = INT_MIN;
            }
            else
            {
                // [JN] Not solid - old code.
                if (frontsector->interpfloorheight > backsector->interpfloorheight)
                {
                    ds_p->silhouette = SIL_BOTTOM;
                    ds_p->bsilheight = frontsector->interpfloorheight;
                }
                else if (backsector->interpfloorheight > viewz)
                {
                    ds_p->silhouette = SIL_BOTTOM;
                    ds_p->bsilheight = INT_MAX;
                }

                if (frontsector->interpceilingheight < backsector->interpceilingheight)
                {
                    ds_p->silhouette |= SIL_TOP;
                    ds_p->tsilheight = frontsector->interpceilingheight;
                }
                else if (backsector->interpceilingheight < viewz)
                {
                    ds_p->silhouette |= SIL_TOP;
                    ds_p->tsilheight = INT_MIN;
    
                }
            }

        }

        worldhigh = backsector->interpceilingheight - viewz;
        worldlow = backsector->interpfloorheight - viewz;

        // hack to allow height changes in outdoor areas
        if (frontsector->ceilingpic == skyflatnum && backsector->ceilingpic == skyflatnum)
        {
            worldtop = worldhigh;
        }

        if (worldlow != worldbottom 
        ||  backsector->floorpic != frontsector->floorpic
        ||  backsector->lightlevel != frontsector->lightlevel
        ||  backsector->lightbank != frontsector->lightbank
        ||  backsector->special != frontsector->special)
        {
            markfloor = true;
        }
        else
        {
            // same plane on both sides
            markfloor = false;
        }

        if (worldhigh != worldtop
        ||  backsector->ceilingpic != frontsector->ceilingpic
        ||  backsector->lightlevel != frontsector->lightlevel
        ||  backsector->lightbank != frontsector->lightbank)
        {
            markceiling = true;
        }
        else
        {
            // same plane on both sides
            markceiling = false;
        }

        if (backsector->interpceilingheight <= frontsector->interpfloorheight
        ||  backsector->interpfloorheight >= frontsector->interpceilingheight)
        {
            // closed door
            markceiling = markfloor = true;
        }

        if (worldhigh < worldtop)
        {
            // top texture
            toptexture = texturetranslation[sidedef->toptexture];
            if (!r_slab_dry)
            {
                if (linedef->flags & ML_DONTPEGTOP)
                {
                    // top of texture at top
                    rw_toptexturemid = worldtop;
                }
                else
                {
                    const fixed_t vtop = backsector->interpceilingheight
                                       + textureheight[sidedef->toptexture];

                    // bottom of texture
                    rw_toptexturemid = vtop - viewz;
                }
            }
        }
        if (worldlow > worldbottom)
        {
            // bottom texture
            bottomtexture = texturetranslation[sidedef->bottomtexture];

            if (!r_slab_dry)
            {
                if (linedef->flags & ML_DONTPEGBOTTOM )
                {
                    // bottom of texture at bottom
                    // top of texture at top
                    rw_bottomtexturemid = worldtop;
                }
                else    // top of texture at top
                rw_bottomtexturemid = worldlow;
            }
        }

        if (!r_slab_dry)
        {
            rw_toptexturemid += sidedef->rowoffset;
            rw_bottomtexturemid += sidedef->rowoffset;
        }

        // allocate space for masked texture tables
        if (sidedef->midtexture)
        {
            // masked midtexture
            maskedtexture = true;
            if (!r_slab_dry)
            {
                ds_p->maskedtexturecol = maskedtexturecol = lastopening - rw_x;
                lastopening += rw_stopx - rw_x;
            }
        }
    }

    // calculate rw_offset (only needed for textured lines)
    segtextured = midtexture | toptexture | bottomtexture | maskedtexture;

    if (segtextured && !r_slab_dry)
    {
        // [crispy] fix long wall wobble
        rw_offset = (fixed_t)(((dx*dx1 + dy*dy1) / len) << 1);
        rw_offset += sidedef->textureoffset + curline->offset;
        rw_centerangle = ANG90 + viewangle - rw_normalangle;

        // calculate light table use different light tables
        //  for horizontal / vertical / diagonal
        // OPTIMIZE: get rid of LIGHTSEGSHIFT globally
        if (!fixedcolormap)
        {
            // [crispy] smooth diminishing lighting
            const int lightnum = (frontsector->lightlevel >> LIGHTSEGSHIFT)
                               + (extralight * LIGHTBRIGHT);

            walllights = scalelight[BETWEEN(0, LIGHTLEVELS - 1, lightnum)];
        }

        if (midtexture)
        {
            R_InitColumnMap(midtexture, &rw_midcolmap);
        }
        if (toptexture)
        {
            R_InitColumnMap(toptexture, &rw_topcolmap);
        }
        if (bottomtexture)
        {
            R_InitColumnMap(bottomtexture, &rw_botcolmap);
        }
    }

    // if a floor / ceiling plane is on the wrong side
    //  of the view plane, it is definitely invisible
    //  and doesn't need to be marked.

    if (frontsector->interpfloorheight >= viewz)
    {
        // above view plane
        markfloor = false;
    }

    if (frontsector->interpceilingheight <= viewz 
    &&  frontsector->ceilingpic != skyflatnum)
    {
        // below view plane
        markceiling = false;
    }

    // calculate incremental stepping values for texture edges
    const int64_t screenmid = (int64_t)centery * WALLEDGEUNIT;
    const int64_t scaledelta = (int64_t)edge_delta;

    topfrac = screenmid - (int64_t)worldtop * edge_scale1;
    topstep = (int64_t)worldtop * scaledelta / edge_steps;
    topfrac += (int64_t)edge_advance * topstep;

    bottomfrac = screenmid - (int64_t)worldbottom * edge_scale1;
    bottomstep = (int64_t)worldbottom * scaledelta / edge_steps;
    bottomfrac += (int64_t)edge_advance * bottomstep;

    if (backsector)
    {
        if (worldhigh < worldtop)
        {
            pixhigh = screenmid - (int64_t)worldhigh * edge_scale1;
            pixhighstep = (int64_t)worldhigh * scaledelta / edge_steps;
            pixhigh += (int64_t)edge_advance * pixhighstep;
        }

        if (worldlow > worldbottom)
        {
            pixlow = screenmid - (int64_t)worldlow * edge_scale1;
            pixlowstep = (int64_t)worldlow * scaledelta / edge_steps;
            pixlow += (int64_t)edge_advance * pixlowstep;
        }
    }

    // render it
    if (markceiling)
    {
        if (ceilingplane)  // [JN] killough 4/11/98: add NULL ptr checks
        {
            if (!r_slab_dry)
                ceilingplane = R_CheckPlane (ceilingplane, rw_x, rw_stopx-1);
        }
        else
        {
            markceiling = 0;
        }
    }

    if (markfloor)
    {
        if (floorplane)  // [JN] killough 4/11/98: add NULL ptr checks
        // [JN] cph 2003/04/18  - ceilingplane and floorplane might be the same
        // visplane (e.g. if both skies); R_CheckPlane doesn't know about
        // modifications to the plane that might happen in parallel with the check
        // being made, so we have to override it and split them anyway if that is
        // a possibility, otherwise the floor marking would overwrite the ceiling
        // marking, resulting in HOM.
        {
            if (!r_slab_dry)
            {
                if (markceiling && ceilingplane == floorplane)
                {
                    floorplane = R_DupPlane (floorplane, rw_x, rw_stopx-1);
                }
                else
                {
                    floorplane = R_CheckPlane (floorplane, rw_x, rw_stopx-1);
                }
            }
        }
        else
        {
            markfloor = 0;
        }
    }

    didsolidcol = false;
    R_RenderSegLoop ();

    // [JN] cph - if a column was made solid by this wall,
    // we _must_ save full clipping info.
    if (!r_slab_dry && backsector && didsolidcol)
    {
        if (!(ds_p->silhouette & SIL_BOTTOM))
        {
            ds_p->silhouette |= SIL_BOTTOM;
            ds_p->bsilheight = backsector->floorheight;
        }
        if (!(ds_p->silhouette & SIL_TOP))
        {
            ds_p->silhouette |= SIL_TOP;
            ds_p->tsilheight = backsector->ceilingheight;
        }
    }

    // save sprite clipping info
    if (!r_slab_dry && ((ds_p->silhouette & SIL_TOP) || maskedtexture) && !ds_p->sprtopclip)
    {
        memcpy (lastopening, ceilingclip+start, sizeof(*lastopening)*(rw_stopx-start));
        ds_p->sprtopclip = lastopening - start;
        lastopening += rw_stopx - start;
    }

    if (!r_slab_dry && ((ds_p->silhouette & SIL_BOTTOM) || maskedtexture) && !ds_p->sprbottomclip)
    {
        memcpy (lastopening, floorclip+start, sizeof(*lastopening)*(rw_stopx-start));
        ds_p->sprbottomclip = lastopening - start;
        lastopening += rw_stopx - start;
    }

    if (maskedtexture && !(ds_p->silhouette&SIL_TOP))
    {
        ds_p->silhouette |= SIL_TOP;
        ds_p->tsilheight = INT_MIN;
    }
    if (maskedtexture && !(ds_p->silhouette&SIL_BOTTOM))
    {
        ds_p->silhouette |= SIL_BOTTOM;
        ds_p->bsilheight = INT_MAX;
    }
    ds_p++;
}
