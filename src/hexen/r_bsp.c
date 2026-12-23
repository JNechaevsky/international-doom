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

#include "m_bbox.h"
#include "i_system.h"
#include "h2def.h"
#include "p_local.h"


R_TLS seg_t     *curline;
R_TLS side_t    *sidedef;
R_TLS line_t    *linedef;
R_TLS sector_t  *frontsector;
R_TLS sector_t  *backsector;

// [JN] killough: New code which removes 2s linedef limit
R_TLS drawseg_t *drawsegs;
R_TLS drawseg_t *ds_p;
R_TLS unsigned   maxdrawsegs;

// [JN] CPhipps - 
// Instead of clipsegs, let's try using an array with one entry for each column, 
// indicating whether it's blocked by a solid wall yet or not.
R_TLS byte *solidcol;


// -----------------------------------------------------------------------------
// R_ClearDrawSegs
// -----------------------------------------------------------------------------

void R_ClearDrawSegs (void)
{
    ds_p = drawsegs;
}

// -----------------------------------------------------------------------------
// CPhipps - 
// R_ClipWallSegment
//
// Replaces the old R_Clip*WallSegment functions. It draws bits of walls in those 
// columns which aren't solid, and updates the solidcol[] array appropriately
// -----------------------------------------------------------------------------

static void R_ClipWallSegment (int first, const int last, const boolean solid)
{
    const byte *p;
    const int wallfirst = first, walllast = last;

    while (first < last)
    {
        if (solidcol[first])
        {
            if (!(p = memchr(solidcol+first, 0, last-first)))
            {
                return; // All solid
            }
            first = p - solidcol;
        }
        else
        {
            int to;

            if (!(p = memchr(solidcol+first, 1, last-first)))
            {
                to = last;
            }
            else
            {
                to = p - solidcol;
            }

            R_StoreWallRange(first, to-1, wallfirst, walllast-1);

            if (solid)
            {
                memset(solidcol+first,1,to-first);
            }
            first = to;
        }
    }
}

// -----------------------------------------------------------------------------
// R_ComputeLineFlags
// -----------------------------------------------------------------------------

static byte R_ComputeLineFlags (line_t *line_def)
{
    byte flags;

    // First decide if the line is closed, normal, or invisible */
    if (!(line_def->flags & ML_TWOSIDED)
    || backsector->interpceilingheight <= frontsector->interpfloorheight
    || backsector->interpfloorheight >= frontsector->interpceilingheight
    ||
    // if door is closed because back is shut:
    (backsector->interpceilingheight <= backsector->interpfloorheight

    // preserve a kind of transparent door/lift special effect:
    && (backsector->interpceilingheight >= frontsector->interpceilingheight
    || curline->sidedef->toptexture)

    && (backsector->interpfloorheight <= frontsector->interpfloorheight
    || curline->sidedef->bottomtexture)

    // properly render skies (consider door "open" if both ceilings are sky):
    && (backsector->ceilingpic !=skyflatnum || frontsector->ceilingpic!=skyflatnum)))
    {
        flags = RF_CLOSED;
    }
    else
    {
        // Reject empty lines used for triggers
        //  and special events.
        // Identical floor and ceiling on both sides,
        // identical light levels on both sides,
        // and no middle texture.
        if (backsector->interpceilingheight != frontsector->interpceilingheight
        || backsector->interpfloorheight != frontsector->interpfloorheight
        || curline->sidedef->midtexture
        || backsector->ceilingpic != frontsector->ceilingpic
        || backsector->floorpic != frontsector->floorpic
        || backsector->lightlevel != frontsector->lightlevel
        || backsector->lightbank != frontsector->lightbank
        || backsector->special != frontsector->special)
        {
            return 0;
        }
        else
        {
            flags = RF_IGNORE;
        }
    }

    // cph - I'm too lazy to try and work with offsets in this
    if (curline->sidedef->rowoffset)
    {
        return flags;
    }

    // Now decide on texture tiling
    if (line_def->flags & ML_TWOSIDED)
    {
        int c;

        // Does top texture need tiling
        if ((c = frontsector->interpceilingheight - backsector->interpceilingheight) > 0
        && (textureheight[texturetranslation[curline->sidedef->toptexture]] > c))
        {
            flags |= RF_TOP_TILE;
        }

        // Does bottom texture need tiling
        if ((c = frontsector->interpfloorheight - backsector->interpfloorheight) > 0
        && (textureheight[texturetranslation[curline->sidedef->bottomtexture]] > c))
        {
            flags |= RF_BOT_TILE;
        }
    }
    else
    {
        int c;

        // Does middle texture need tiling
        if ((c = frontsector->interpceilingheight - frontsector->interpfloorheight) > 0
        && (textureheight[texturetranslation[curline->sidedef->midtexture]] > c))
        {
            flags |= RF_MID_TILE;
        }
    }

    return flags;
}

static void R_RecalcLineFlags (line_t *line_def)
{
    line_def->r_validcount = gametic;
    line_def->r_flags = R_ComputeLineFlags(line_def);
}

// [PN] Slab contexts cache line flags per thread: line_t fields are shared.
static R_TLS byte *r_line_flags;
static R_TLS int  *r_line_valid;
static R_TLS int   r_line_cap;
static R_TLS int   r_line_gen;
static int         r_line_gen_global = 1;

void R_BspResetLineCache (void)
{
    r_line_gen_global++;
}

byte R_GetLineFlags (line_t *line_def)
{
    if (!r_slab_active)
    {
        if (line_def->r_validcount != gametic)
        {
            R_RecalcLineFlags(line_def);
        }
        return line_def->r_flags;
    }

    if (r_line_gen != r_line_gen_global || r_line_cap < numlines)
    {
        if (r_line_cap < numlines)
        {
            r_line_flags = I_Realloc(r_line_flags, (size_t)numlines);
            r_line_valid = I_Realloc(r_line_valid, (size_t)numlines * sizeof(*r_line_valid));
            r_line_cap = numlines;
        }
        if (r_line_cap > 0)
        {
            memset(r_line_valid, 0, (size_t)r_line_cap * sizeof(*r_line_valid));
        }
        r_line_gen = r_line_gen_global;
    }

    const int idx = (int)(line_def - lines);

    if (r_line_valid[idx] != gametic)
    {
        r_line_valid[idx] = gametic;
        r_line_flags[idx] = R_ComputeLineFlags(line_def);
    }

    return r_line_flags[idx];
}

// -----------------------------------------------------------------------------
// R_ClearClipSegs
// -----------------------------------------------------------------------------

void R_ClearClipSegs (void)
{
    if (solidcol == NULL)
    {
        solidcol = I_Realloc(NULL, MAXWIDTH);
    }

    memset(solidcol, 0, MAXWIDTH);

    // [PN] Slab context: everything outside [start, end) counts as solid, so
    // BSP bbox checks and wall clipping only see this context's columns.
    if (r_slab_active)
    {
        if (r_slab_start > 0)
        {
            memset(solidcol, 1, r_slab_start);
        }
        if (r_slab_end < MAXWIDTH)
        {
            memset(solidcol + r_slab_end, 1, MAXWIDTH - r_slab_end);
        }
    }
}

// -----------------------------------------------------------------------------
// R_CheckInterpolateSector
// [AM] Interpolate the passed sector, if prudent.
// -----------------------------------------------------------------------------

static void R_CheckInterpolateSector (sector_t *sector)
{
    if (vid_uncapped_fps &&
        // Only if we moved the sector last tic ...
        sector->oldgametic == gametic - 1 &&
        // ... and it has a thinker associated with it.
        sector->specialdata)
    {
        // Interpolate between current and last floor/ceiling position.
        if (sector->floorheight != sector->oldfloorheight)
        {
            sector->interpfloorheight =
                LerpFixed(sector->oldfloorheight, sector->floorheight);
        }
        else
        {
            sector->interpfloorheight = sector->floorheight;
        }
        if (sector->ceilingheight != sector->oldceilingheight)
        {
            sector->interpceilingheight =
                LerpFixed(sector->oldceilingheight, sector->ceilingheight);
        }
        else
        {
            sector->interpceilingheight = sector->ceilingheight;
        }
    }
    else
    {
        sector->interpfloorheight = sector->floorheight;
        sector->interpceilingheight = sector->ceilingheight;
    }
}

// -----------------------------------------------------------------------------
// R_AddLine
// Clips the given segment
// and adds any visible pieces to the line list.
// -----------------------------------------------------------------------------

static void R_AddLine (seg_t *line)
{
    int			x1;
    int			x2;
    angle_t		angle1;
    angle_t		angle2;
    angle_t		span;
    angle_t		tspan;
    
    curline = line;

    // OPTIMIZE: quickly reject orthogonal back sides.
    // [crispy] remove slime trails
    angle1 = R_PointToAngleCrispy (line->v1->r_x, line->v1->r_y);
    angle2 = R_PointToAngleCrispy (line->v2->r_x, line->v2->r_y);

    // Clip to view edges.
    span = angle1 - angle2;

    // Back side? I.e. backface culling?
    if (span >= ANG180)
    {
        return;
    }

    // Global angle needed by segcalc.
    angle1 -= viewangle;
    angle2 -= viewangle;

    tspan = angle1 + clipangle;
    if (tspan > 2*clipangle)
    {
        tspan -= 2*clipangle;

        // Totally off the left edge?
        if (tspan >= span)
        {
            return;
        }
	    angle1 = clipangle;
    }

    tspan = clipangle - angle2;
    if (tspan > 2*clipangle)
    {
        tspan -= 2*clipangle;

        // Totally off the left edge?
        if (tspan >= span)
        {
            return;
        }
        angle2 = 0-clipangle;
    }

    // The seg is in the view range,
    // but not necessarily visible.
    angle1 = (angle1+ANG90)>>ANGLETOFINESHIFT;
    angle2 = (angle2+ANG90)>>ANGLETOFINESHIFT;
    x1 = viewangletox[angle1];
    x2 = viewangletox[angle2];

    // Does not cross a pixel?
    if (x1 >= x2)  // [JN] killough 1/31/98 -- change == to >= for robustness
    {
        return;
    }
    if (r_slab_collect_sprites)
        R_SlabNoteSubsectorRange(x1, x2);

    backsector = line->backsector;

    // Single sided line?
    if (backsector)
    {
        // [AM] Interpolate sector movement before
        //      running clipping tests.  Frontsector
        //      should already be interpolated.
        R_CheckInterpolateSector(backsector);
    }
    else
    {
        // [JN] If no backsector is present, 
        // just clip the line as a solid segment.
        R_ClipWallSegment (x1, x2, true);
        return;
    }

    // [JN] cph - roll up linedef properties in flags
    linedef = curline->linedef;
    const byte line_flags = R_GetLineFlags(linedef);

    if (line_flags & RF_IGNORE)
    {
        return;
    }
    else
    {
        R_ClipWallSegment (x1, x2, line_flags & RF_CLOSED);
    }
}

// -----------------------------------------------------------------------------
// R_CheckBBox
// Checks BSP node/subtree bounding box.
// Returns true if some part of the bbox might be visible.
// -----------------------------------------------------------------------------

static const int checkcoord[12][4] =
{
    {3,0,2,1},
    {3,0,2,0},
    {3,1,2,0},
    {0},
    {2,0,2,1},
    {0,0,0,0},
    {3,1,3,0},
    {0},
    {2,0,3,1},
    {2,1,3,1},
    {2,1,3,0}
};

// -----------------------------------------------------------------------------
// R_CheckBBox
// -----------------------------------------------------------------------------

static boolean R_CheckBBox (const fixed_t *bspcoord)
{
    angle_t    angle1, angle2;
    int        boxpos;
    const int *check;

    // Find the corners of the box that define the edges from current viewpoint.
    boxpos = (viewx <= bspcoord[BOXLEFT] ? 0 : viewx < bspcoord[BOXRIGHT ] ? 1 : 2) +
             (viewy >= bspcoord[BOXTOP ] ? 0 : viewy > bspcoord[BOXBOTTOM] ? 4 : 8);

    if (boxpos == 5)
    {
        return true;
    }

    check = checkcoord[boxpos];

    angle1 = R_PointToAngleCrispy (bspcoord[check[0]], bspcoord[check[1]]) - viewangle;
    angle2 = R_PointToAngleCrispy (bspcoord[check[2]], bspcoord[check[3]]) - viewangle;

    // [JN] cph - replaced old code, which was unclear and badly commented
    // Much more efficient code now
    if ((signed)angle1 < (signed)angle2)
    { 
        // it's "behind" us
        // Either angle1 or angle2 is behind us, so it doesn't matter if we 
        // change it to the corect sign
        if ((angle1 >= ANG180) && (angle1 < ANG270))
        {
            angle1 = INT_MAX; // which is ANG180-1
        }
        else
        {
            angle2 = INT_MIN;
        }
    }

    if ((signed)angle2 >= (signed)clipangle) return false; // Both off left edge
    if ((signed)angle1 <= -(signed)clipangle) return false; // Both off right edge
    if ((signed)angle1 >= (signed)clipangle) angle1 = clipangle; // Clip at left edge
    if ((signed)angle2 <= -(signed)clipangle) angle2 = 0-clipangle; // Clip at right edge

    // Find the first clippost that touches the 
    // source post (adjacent pixels are touching).
    angle1 = (angle1+ANG90)>>ANGLETOFINESHIFT;
    angle2 = (angle2+ANG90)>>ANGLETOFINESHIFT;
    {
        int sx1 = viewangletox[angle1];
        int sx2 = viewangletox[angle2];

        // Does not cross a pixel.
        if (sx1 == sx2)
        {
            return false;
        }

        if (!memchr(solidcol+sx1, 0, sx2-sx1)) return false; 
        // All columns it covers are already solidly covered
    }

    return true;
}

// -----------------------------------------------------------------------------
// R_Subsector
// Determine floor/ceiling planes. Add sprites of things in sector.
// Draw one or more line segments.
//
// [JN] killough 1/31/98 -- made static, polished
// -----------------------------------------------------------------------------

static void R_Subsector (int num, boolean walls)
{
    if (r_slab_collect_sprites && walls)
        R_SlabRecordSubsector(num);

    subsector_t *sub = &subsectors[num];
    seg_t       *line = &segs[sub->firstline];
    int   count = sub->numlines;
    int polyCount;
    seg_t **polySeg;

#ifdef RANGECHECK
    if (num >= numsubsectors)
	I_Error ("R_Subsector: ss %i with numss = %i", num, numsubsectors);
#endif

    frontsector = sub->sector;

    // [AM] Interpolate sector movement.  Usually only needed
    //      when you're standing inside the sector.
    R_CheckInterpolateSector(frontsector);

  if (walls)
  {
    if (r_slab_dry)
    {
        // Sprite/subsector collection pass: only clip arrays/solidcol and
        // subsector ranges matter; dummy planes keep markfloor/ceiling.
        static visplane_t dry_plane;
        floorplane = ceilingplane = &dry_plane;
    }
    else
    {
        floorplane = frontsector->interpfloorheight < viewz ?
                     R_FindPlane (frontsector->interpfloorheight,
                                  frontsector->floorpic,
                                  frontsector->lightlevel,
                                  frontsector->lightbank,
                                  frontsector->special) : NULL;

        ceilingplane = frontsector->interpceilingheight > viewz ||
                       frontsector->ceilingpic == skyflatnum ?
                       R_FindPlane (frontsector->interpceilingheight,
                                    frontsector->ceilingpic,
                                    frontsector->lightlevel,
                                    frontsector->lightbank,
                                    0) : NULL;
    }
  }
  else
  {
    floorplane = NULL;
    ceilingplane = NULL;
   }

    // BSP is traversed by subsector.
    // A sector might have been split into several 
    //  subsectors during BSP building.
    // Thus we check whether its already added.
    if ((!r_slab_dry || r_slab_collect_sprites) && !r_slab_skip_sprites
    && !R_SectorVisited(sub->sector) && (!automapactive || automap_overlay))
    {
        R_MarkSectorVisited(sub->sector);
        R_AddSprites (frontsector);
    }

  if (walls)
  {
    if (sub->poly)
    {                           // Render the polyobj in the subsector first
        polyCount = sub->poly->numsegs;
        polySeg = sub->poly->segs;
        while (polyCount--)
        {
            R_AddLine(*polySeg++);
        }
    }
    while (count--)
    {
        R_AddLine (line++);
    }
  }
}

void R_SlabSubsector (const int num)
{
    R_Subsector(num, true);
}

// -----------------------------------------------------------------------------
// RenderBSPNode
// Renders all subsectors below a given node, traversing subtree recursively.
// Just call with BSP root.
// -----------------------------------------------------------------------------
static void R_RenderBSPNodeRecursive (int bspnum, boolean walls);

void R_RenderBSPNode (int bspnum)
{
    R_RenderBSPNodeRecursive(bspnum, true);
}

// -----------------------------------------------------------------------------
// R_RenderBSPNodeRecursive
// -----------------------------------------------------------------------------

static void R_RenderBSPNodeRecursive (int bspnum, boolean walls)
{
    while (!(bspnum & NF_SUBSECTOR))  // Found a subsector?
    {
        const node_t *bsp = &nodes[bspnum];

        // Decide which side the view point is on.
        int side = R_PointOnSide(viewx, viewy, bsp);

        // [PN] Recursively render the near side first (where the viewer is located).
        // This establishes front-to-back rendering order for proper occlusion.
        R_RenderBSPNodeRecursive(bsp->children[side], walls);

        // Possibly divide back space.
        // [PN] First try the original bbox (full rendering with walls).
        if (!R_CheckBBox(bsp->bbox[side^1]))
        {
            // [PN] Expand bounding boxes by MAXRADIUS to keep wide sprites from
            // disappearing when their centers are just behind a solid wall.
            fixed_t expanded[4];
            expanded[BOXLEFT]   = bsp->bbox[side^1][BOXLEFT]   - MAXRADIUS;
            expanded[BOXRIGHT]  = bsp->bbox[side^1][BOXRIGHT]  + MAXRADIUS;
            expanded[BOXTOP]    = bsp->bbox[side^1][BOXTOP]    + MAXRADIUS;
            expanded[BOXBOTTOM] = bsp->bbox[side^1][BOXBOTTOM] - MAXRADIUS;

            if (R_CheckBBox(expanded))
            {
                // [PN] Expanded check passes: visit in sprites-only mode to avoid
                // rendering artifacts on polyobjects and moved geometry.
                R_RenderBSPNodeRecursive(bsp->children[side^1], false);
            }
            return;
        }

        bspnum = bsp->children[side^1];
    }

    R_Subsector(bspnum == -1 ? 0 : bspnum & ~NF_SUBSECTOR, walls);
}
