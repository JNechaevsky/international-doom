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


#define _USE_MATH_DEFINES
#include <math.h>
#include "h2def.h"
#include "p_local.h"
#include "v_video.h"
#include "f_wipe.h"
#include "m_random.h"

#include "id_vars.h"
#include "id_func.h"
#include "i_threads.h"
#include "i_timer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>


// Fineangles in the SCREENWIDTH wide window.
#define FIELDOFVIEW 2048

int viewangleoffset;
R_TLS int r_slab_active;
R_TLS int r_slab_start;
R_TLS int r_slab_end;
int r_slab_wall_edges;
// [PN] Set during the full-view sprite/subsector collection pass.
R_TLS int r_slab_dry;
R_TLS int r_slab_collect_sprites;
R_TLS int r_slab_skip_sprites;

// increment every time a check is made
int validcount = 1;

lighttable_t *fixedcolormap;

int     centerx;
int     centery;
fixed_t centerxfrac;
fixed_t centeryfrac;
fixed_t projection;

fixed_t viewx;
fixed_t viewy;
fixed_t viewz;

angle_t     viewangle;
localview_t localview; // [crispy]

fixed_t viewcos;
fixed_t viewsin;

player_t *viewplayer;

// 0 = high, 1 = low
int detailshift;

//
// precalculated math tables
//
angle_t clipangle;

// The viewangletox[viewangle + FINEANGLES/4] lookup
// maps the visible view angles to screen X coordinates,
// flattening the arc to a flat projection plane.
// There will be many angles mapped to the same X. 
int viewangletox[FINEANGLES/2];

// The xtoviewangleangle[] table maps a screen pixel
// to the lowest viewangle that maps back to x ranges
// from clipangle to -clipangle.
angle_t xtoviewangle[MAXWIDTH+1];

// [crispy] calculate the linear sky angle component here
angle_t linearskyangle[MAXWIDTH+1];

// [crispy] lookup table for horizontal screen coordinates
int  flipscreenwidth[MAXWIDTH];
int *flipviewwidth;

// [crispy] parameterized for smooth diminishing lighting
lighttable_t ***scalelight = NULL;
lighttable_t  **scalelightfixed = NULL;
lighttable_t ***zlight = NULL;

// bumped light from gun blasts
int extralight;

// [JN] FOV from DOOM Retro, Woof! and Nugget Doom
static fixed_t fovscale;	
float  fovdiff;   // [Nugget] Used for some corrections

// [PN] Plane projection row, rebuilt only when the horizon position changes.
static fixed_t yslopenum;
static fixed_t ysloperow[MAXHEIGHT];
static int     ysloperowcentery = -1;
int    max_project_slope = 4;  // [Woof!]

// [crispy] parameterized for smooth diminishing lighting
int NUMCOLORMAPS;
int LIGHTLEVELS;
int LIGHTSEGSHIFT;
int LIGHTBRIGHT;
int MAXLIGHTSCALE;
int LIGHTSCALESHIFT;
int MAXLIGHTZ;
int LIGHTZSHIFT;

R_TLS void (*colfunc) (void);
void (*basecolfunc) (void);
void (*tlcolfunc) (void);
void (*alttlcolfunc) (void);
void (*tladdcolfunc) (void);
void (*transcolfunc) (void);
void (*transtlcolfunc) (void);
void (*extratlcolfunc) (void);
void (*spanfunc) (void);


// -----------------------------------------------------------------------------
// R_PointOnSide
// Traverse BSP (sub) tree, check point against partition plane.
// Returns side 0 (front) or 1 (back).
//
// [JN] killough 5/2/98: reformatted
// -----------------------------------------------------------------------------

int R_PointOnSide (fixed_t x, fixed_t y, const node_t *const node)
{
    if (!node->dx)
    {
        return x <= node->x ? node->dy > 0 : node->dy < 0;
    }

    if (!node->dy)
    {
        return y <= node->y ? node->dx < 0 : node->dx > 0;
    }

    x -= node->x;
    y -= node->y;

    // Try to quickly decide by looking at sign bits.
    if ((node->dy ^ node->dx ^ x ^ y) < 0)
    {
        return (node->dy ^ x) < 0;  // (left is negative)
    }

    return FixedMul(y, node->dx>>FRACBITS) >= FixedMul(node->dy>>FRACBITS, x);
}

// -----------------------------------------------------------------------------
// R_PointOnSegSide
// [PN] killough 5/2/98: reformatted
// -----------------------------------------------------------------------------

int R_PointOnSegSide (fixed_t x, fixed_t y, const seg_t *const line)
{
    const fixed_t lx = line->v1->x;
    const fixed_t ly = line->v1->y;
    const fixed_t ldx = line->v2->x - lx;
    const fixed_t ldy = line->v2->y - ly;
    
    if (!ldx)
    {
        return x <= lx ? ldy > 0 : ldy < 0;
    }

    if (!ldy)
    {
        return y <= ly ? ldx < 0 : ldx > 0;
    }

    x -= lx;
    y -= ly;

    // Try to quickly decide by looking at sign bits.
    if ((ldy ^ ldx ^ x ^ y) < 0)
        return (ldy ^ x) < 0; // (left is negative)
            return FixedMul(y, ldx>>FRACBITS) >= FixedMul(ldy>>FRACBITS, x);
}

// -----------------------------------------------------------------------------
// R_PointToAngle
// To get a global angle from cartesian coordinates,
//  the coordinates are flipped until they are in
//  the first octant of the coordinate system, then
//  the y (<=x) is scaled and divided by x to get a
//  tangent (slope) value which is looked up in the
//  tantoangle[] table.
//
// [crispy] turned into a general R_PointToAngle() flavor
// called with either slope_div = SlopeDivCrispy() from R_PointToAngleCrispy()
// or slope_div = SlopeDiv() else
// [PN] Reformatted for readability and reduced nesting
// -----------------------------------------------------------------------------

static angle_t R_PointToAngleSlope (fixed_t x, fixed_t y,
                                    int(*slope_div)(unsigned int num, unsigned int den))
{
    // [PN] Shift to local player coordinates
    x -= viewx;
    y -= viewy;

    // [PN] If the point matches the player's position
    if (!x && !y)
        return 0;

    if (x >= 0)
    {
        if (y >= 0)
        {
            // [PN] First quadrant → octants 0 or 1
            return (x > y) 
                 ? tantoangle[slope_div(y, x)]
                 : (ANG90 - 1 - tantoangle[slope_div(x, y)]);
        }
        else
        {
            // [PN] Fourth quadrant → octants 8 or 7
            return (x > -y) 
                 ? (0 - tantoangle[slope_div(-y, x)]) 
                 : (ANG270 + tantoangle[slope_div(x, -y)]);
        }
    }
    else
    {
        if (y >= 0)
        {
            // [PN] Second quadrant → octants 3 or 2
            return (-x > y)
                 ? (ANG180 - 1 - tantoangle[slope_div(y, -x)])
                 : (ANG90 + tantoangle[slope_div(-x, y)]);
        }
        else
        {
            // [PN] Third quadrant → octants 4 or 5
            return (-x > -y)
                 ? (ANG180 + tantoangle[slope_div(-y, -x)])
                 : (ANG270 - 1 - tantoangle[slope_div(-x, -y)]);
        }
    }
}

angle_t R_PointToAngle (fixed_t x, fixed_t y)
{
    return R_PointToAngleSlope (x, y, SlopeDiv);
}

// [crispy] overflow-safe R_PointToAngle() flavor
// called only from R_CheckBBox(), R_AddLine() and P_SegLengths()
angle_t R_PointToAngleCrispy (fixed_t x, fixed_t y)
{
    // [crispy] fix overflows for very long distances
    const int64_t y_viewy = (int64_t)y - viewy;
    const int64_t x_viewx = (int64_t)x - viewx;

    // [crispy] the worst that could happen is e.g. INT_MIN-INT_MAX = 2*INT_MIN
    if (x_viewx < INT_MIN || x_viewx > INT_MAX
    ||  y_viewy < INT_MIN || y_viewy > INT_MAX)
    {
        // [crispy] preserving the angle by halfing the distance in both directions
        x = x_viewx / 2 + viewx;
        y = y_viewy / 2 + viewy;
    }

    return R_PointToAngleSlope(x, y, SlopeDivCrispy);
}

angle_t R_PointToAngle2 (fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2)
{
    viewx = x1;
    viewy = y1;
    
    // [crispy] R_PointToAngle2() is never called during rendering
    return R_PointToAngleSlope (x2, y2, SlopeDiv);
}

// [crispy] in widescreen mode, make sure the same number of horizontal
// pixels shows the same part of the game scene as in regular rendering mode
static int scaledviewwidth_nonwide, viewwidth_nonwide;
static fixed_t centerxfrac_nonwide;

//
// CalcMaxProjectSlope
// [Woof!] Calculate the minimum divider needed to provide at least 45 degrees
// of FOV padding. For fast rejection during sprite/voxel projection.
//

static void CalcMaxProjectSlope (int fov)
{
    max_project_slope = 16;

    for (int i = 1; i < 16; i++)
    {
        if (atan(i) * FINEANGLES / M_PI - fov >= FINEANGLES / 8)
        {
            max_project_slope = i;
            break;
        }
    }
}

// -----------------------------------------------------------------------------
// R_InitTextureMapping
// [JN] Replaced slow linear search with binary search, merged loops,
// precomputed values, and tightened variable scopes - boosting speed
// while keeping identical behavior.
// -----------------------------------------------------------------------------

static void R_InitTextureMapping (void)
{
    // Calculate FOV
    angle_t fov;
    if (vid_fov == 90 && centerxfrac == centerxfrac_nonwide)
    {
        fov = FIELDOFVIEW;
    }
    else
    {
        const double slope = (tan(vid_fov * M_PI / 360.0)
                           * centerxfrac / centerxfrac_nonwide);
        fov = atan(slope) * FINEANGLES / M_PI;
    }

    // First pass: fill viewangletox
    const int max_x = viewwidth + 1;
    const int min_x = -1;
    const fixed_t centerxfrac_adj = centerxfrac + FRACUNIT - 1;
    // [PN] Set focallength (projection is calculated in R_ExecuteSetViewSize)
    const fixed_t focallength = projection;
    
    for (int i = 0; i < FINEANGLES/2; i++)
    {
        const fixed_t tangent = finetangent[i];
        
        if (tangent > fovscale)
        {
            viewangletox[i] = 0;
        }
        else if (tangent < -fovscale)
        {
            viewangletox[i] = viewwidth;
        }
        else
        {
            const int t = (centerxfrac_adj - FixedMul(tangent, focallength)) >> FRACBITS;
            viewangletox[i] = (t < min_x) ? min_x : (t > max_x) ? max_x : t;
        }
    }

    // Second pass: build xtoviewangle using binary search
    const int linear_factor = (((SCREENWIDTH << 6) / viewwidth)
                            * (ANG90 / (NONWIDEWIDTH << 6))) / fovdiff;
    const int width_shift = viewwidth / 2;
    const int fineangles_half = FINEANGLES / 2;
    
    for (int x = 0; x <= viewwidth; x++)
    {
        int low = 0;
        int high = fineangles_half - 1;
        
        while (low <= high)
        {
            const int mid = (low + high) >> 1;
            if (viewangletox[mid] > x)
            {
                low = mid + 1;
            }
            else
            {
                high = mid - 1;
            }
        }
        
        xtoviewangle[x] = (low << ANGLETOFINESHIFT) - ANG90;
        // [crispy] calculate sky angle for drawing horizontally linear skies.
        // Taken from GZDoom and refactored for integer math.
        linearskyangle[x] = (width_shift - x) * linear_factor;
    }
    
    // Final adjustments
    clipangle = xtoviewangle[0];
    CalcMaxProjectSlope(fov);
}

// -----------------------------------------------------------------------------
// R_InitLightTables
// Only inits the zlight table,
//  because the scalelight table changes with view size.
// -----------------------------------------------------------------------------

// [PN] Parallel fill of the zlight[] rows.
static void R_InitZLightRange (void *userdata, int start, int end)
{
    const int *const scale_table = (const int *)userdata;

    for (int i = start; i < end; i++)
    {
        const int start_map = ((LIGHTLEVELS - LIGHTBRIGHT - i) << 1) * NUMCOLORMAPS / LIGHTLEVELS;

        for (int j = 0; j < MAXLIGHTZ; j++)
        {
            const int scale = scale_table[j];
            int level = start_map - (scale >> 1);

            if (level < 0)
                level = 0;
            else if (level >= NUMCOLORMAPS)
                level = NUMCOLORMAPS - 1;

            zlight[i][j] = colormaps + (level << 8);
        }
    }
}

void R_InitLightTables (void)
{
    int i;

    if (scalelight)
    {
        for (i = 0; i < LIGHTLEVELS; i++)
            free(scalelight[i]);
        free(scalelight);
    }

    if (scalelightfixed)
    {
        free(scalelightfixed);
    }

    if (zlight)
    {
        for (i = 0; i < LIGHTLEVELS; i++)
            free(zlight[i]);
        free(zlight);
    }

    // [PN] TrueColor modes always use smooth diminishing lighting.
    if (vid_truecolor)
    {
        LIGHTLEVELS =      256;  // 16 << 4
        LIGHTSEGSHIFT =      0;  // 4 - 4
        LIGHTBRIGHT =       16;  // 1 << 4
        MAXLIGHTSCALE =    384;  // 48 << 3
        LIGHTSCALESHIFT =    9;  // 12 - 3
        MAXLIGHTZ =       8192;  // 128 << 6
        LIGHTZSHIFT =       14;  // 20 - 6
    }
    else
    {
        LIGHTLEVELS =      16;
        LIGHTSEGSHIFT =     4;
        LIGHTBRIGHT =       1;
        MAXLIGHTSCALE =    48;
        LIGHTSCALESHIFT =  12;
        MAXLIGHTZ =       128;
        LIGHTZSHIFT =      20;
    }

    scalelight = malloc(LIGHTLEVELS * sizeof(*scalelight));
    scalelightfixed = malloc(MAXLIGHTSCALE * sizeof(*scalelightfixed));
    zlight = malloc(LIGHTLEVELS * sizeof(*zlight));

    // [PN] Precalculate lighting scale table before generating zlight[][]
    int *scale_table = malloc(MAXLIGHTZ * sizeof(*scale_table));
    {
        const int fracwidth = (ORIGWIDTH >> 1) * FRACUNIT;
        for (int j = 0; j < MAXLIGHTZ; ++j)
            scale_table[j] = (FixedDiv(fracwidth, (j + 1) << LIGHTZSHIFT)) >> LIGHTSCALESHIFT;
    }

    for (i = 0 ; i < LIGHTLEVELS ; i++)
    {
        scalelight[i] = malloc(MAXLIGHTSCALE * sizeof(**scalelight));
        zlight[i] = malloc(MAXLIGHTZ * sizeof(**zlight));
    }

    I_ThreadsRunRange(LIGHTLEVELS, 8, R_InitZLightRange, scale_table);

    // [PN] Free after zlight[][] is built
    free(scale_table);
}

// -----------------------------------------------------------------------------
// R_SetViewSize
// Do not really change anything here, because it might be in the middle
// of a refresh. The change will take effect next refresh.
// -----------------------------------------------------------------------------

boolean setsizeneeded;
int     setblocks;
int     setdetail;

void R_SetViewSize (int blocks, int detail)
{
    setsizeneeded = true;
    setblocks = blocks;
    setdetail = detail;
}

// -----------------------------------------------------------------------------
// FovScaleAt90
//  [PN] The light tables are built for the vanilla 90 degree projection, so the
//  wall scale has to be normalized by the ratio of the current FOV scale to
//  this one. Widescreen widens the horizontal FOV to keep the vertical one, so
//  the reference has to include the same delta as the current FOV does.
// -----------------------------------------------------------------------------

static fixed_t FovScaleAt90 (void)
{
    double deltaviewfov;

    if (vid_widescreen)
    {
        // fov * 0.82 is vertical FOV for 4:3 aspect ratio
        deltaviewfov = (atan(SCREENWIDTH / ((SCREENHEIGHT * 1.2)
                     / tan(90 * 0.82 * M_PI / 360.0))) * 360.0 / M_PI) - 90;
    }
    else
    {
        deltaviewfov = 0;
    }

    return finetangent[(int)(FINEANGLES / 4 + (90 + deltaviewfov) * FINEANGLES / 360 / 2)];
}

// -----------------------------------------------------------------------------
// R_ExecuteSetViewSize
// -----------------------------------------------------------------------------

void R_ExecuteSetViewSize (void)
{
    int	    i;
    int	    j;
    fixed_t cosadj;
    double  WIDEFOVDELTA;  // [JN] FOV from DOOM Retro and Nugget Doom

    setsizeneeded = false;

    if (setblocks >= 11) // [crispy] Crispy HUD
    {
        scaledviewwidth_nonwide = NONWIDEWIDTH;
        scaledviewwidth = SCREENWIDTH;
        viewheight = SCREENHEIGHT;
    }
    // [crispy] hard-code to SCREENWIDTH and SCREENHEIGHT minus status bar height
    else if (setblocks == 10)
    {
        scaledviewwidth_nonwide = NONWIDEWIDTH;
        scaledviewwidth = SCREENWIDTH;
        viewheight = SCREENHEIGHT-SBARHEIGHT;
    }
    else
    {
        scaledviewwidth_nonwide = (setblocks * 32) * vid_resolution;
        viewheight = (setblocks * 161 / 10) * vid_resolution;

        // [crispy] regular viewwidth in non-widescreen mode
        if (vid_widescreen)
        {
            const int widescreen_edge_aligner = (16 * vid_resolution) - 1;

            scaledviewwidth = viewheight*SCREENWIDTH/(SCREENHEIGHT-SBARHEIGHT);
            // [crispy] make sure scaledviewwidth is an integer multiple of the bezel patch width
            scaledviewwidth = (scaledviewwidth + widescreen_edge_aligner) & (int)~widescreen_edge_aligner;
            scaledviewwidth = MIN(scaledviewwidth, SCREENWIDTH);
        }
        else
        {
            scaledviewwidth = scaledviewwidth_nonwide;
        }
    }

    detailshift = setdetail;
    viewwidth = scaledviewwidth >> detailshift;
    viewwidth_nonwide = scaledviewwidth_nonwide >> detailshift;

    // [JN] FOV from DOOM Retro and Nugget Doom
    fovdiff = (float) 90 / vid_fov;
    if (vid_widescreen) 
    {
        // fov * 0.82 is vertical FOV for 4:3 aspect ratio
        WIDEFOVDELTA = (atan(SCREENWIDTH / ((SCREENHEIGHT * 1.2)
                     / tan(vid_fov * 0.82 * M_PI / 360.0))) * 360.0 / M_PI) - vid_fov;
    }
    else
    {
        WIDEFOVDELTA = 0;
    }

    centery = viewheight / 2;
    centerx = viewwidth / 2;
    centerxfrac = centerx << FRACBITS;
    centeryfrac = centery << FRACBITS;
    centerxfrac_nonwide = (viewwidth_nonwide / 2) << FRACBITS;
    // [JN] FOV from DOOM Retro and Nugget Doom
    fovscale = finetangent[(int)(FINEANGLES / 4 + (vid_fov + WIDEFOVDELTA) * FINEANGLES / 360 / 2)];
    projection = FixedDiv(centerxfrac, fovscale);

    if (!detailshift)
    {
        colfunc = basecolfunc = R_DrawColumn;
        tlcolfunc = R_DrawTLColumn;
        alttlcolfunc = R_DrawAltTLColumn;
        tladdcolfunc = R_DrawTLAddColumn;
        transtlcolfunc = R_DrawTranslatedTLColumn;
        extratlcolfunc = R_DrawExtraTLColumn;
        transcolfunc = R_DrawTranslatedColumn;
        spanfunc = R_DrawSpan;
    }
    else
    {
        colfunc = basecolfunc = R_DrawColumnLow;
        tlcolfunc = R_DrawTLColumnLow;
        alttlcolfunc = R_DrawAltTLColumnLow;
        tladdcolfunc = R_DrawTLAddColumnLow;
        transtlcolfunc = R_DrawTranslatedTLColumnLow;
        extratlcolfunc = R_DrawExtraTLColumnLow;
        transcolfunc = R_DrawTranslatedColumnLow;
        spanfunc = R_DrawSpanLow;
    }

    R_InitBuffer(scaledviewwidth, viewheight);

    R_InitTextureMapping();

    // psprite scales
    pspritescale = FRACUNIT * viewwidth_nonwide / ORIGWIDTH;
    pspriteiscale = FRACUNIT * ORIGWIDTH / viewwidth_nonwide;

    // thing clipping
    for (i = 0 ; i < viewwidth ; i++)
        screenheightarray[i] = viewheight;

    // planes
    {
        // [crispy] re-generate lookup-table for yslope[] (free look)
        // whenever "dp_detail_level" or "dp_screen_size" change
        // [JN] FOV from DOOM Retro and Nugget Doom
        // [PN] The projection row is built on demand for the exact horizon
        // position, see R_SetupYslope().
        yslopenum = FixedMul(FixedDiv(FRACUNIT, fovscale), (viewwidth << detailshift) * (FRACUNIT >> 1));
    }
    yslope = ysloperow;
    ysloperowcentery = -1;

    for (i = 0 ; i < viewwidth ; i++)
    {
        cosadj = abs(finecosine[xtoviewangle[i] >> ANGLETOFINESHIFT]);
        distscale[i] = FixedDiv(FRACUNIT, cosadj);
    }

    // [PN] Precalculate lighting scale table before generating scalelight[][].
    // Wall lighting follows the screen scale, which shrinks with the FOV,
    // while planes use the true distance: normalize to the 90 degree reference.
    const fixed_t light_fov_scale = FixedDiv(fovscale, FovScaleAt90());
    int *scale_table = malloc(MAXLIGHTSCALE * sizeof(*scale_table));
    {
        const int divisor = viewwidth_nonwide << detailshift;
        for (j = 0; j < MAXLIGHTSCALE; ++j)
            scale_table[j] = FixedMul(j * NONWIDEWIDTH / divisor, light_fov_scale) >> 1;
    }

    // Calculate the light levels to use
    //  for each level / scale combination.
    for (i = 0 ; i < LIGHTLEVELS ; i++)
    {
        const int start_map = ((LIGHTLEVELS - LIGHTBRIGHT - i) << 1) * NUMCOLORMAPS / LIGHTLEVELS;

        for (j = 0 ; j < MAXLIGHTSCALE ; j++)
        {
            int level = start_map - scale_table[j];

            if (level < 0)
                level = 0;
            else if (level >= NUMCOLORMAPS)
                level = NUMCOLORMAPS - 1;

            scalelight[i][j] = colormaps + (level << 8);
        }
    }

    // [PN] Free after scalelight[][] is built
    free(scale_table);

    // [crispy] lookup table for horizontal screen coordinates
    for (i = 0, j = SCREENWIDTH - 1; i < SCREENWIDTH; i++, j--)
    {
        flipscreenwidth[i] = gp_flip_levels ? j : i;
    }

    flipviewwidth = flipscreenwidth + (gp_flip_levels ? (SCREENWIDTH - scaledviewwidth) : 0);

    // Erase old menu stuff
    R_FillBackScreen();

    // [crispy] Redraw status bar, needed for widescreen HUD
    SB_ForceRedraw();
}

// -----------------------------------------------------------------------------
// R_Init
// -----------------------------------------------------------------------------

void R_Init (void)
{
    R_InitData();
    printf(".");
    // viewwidth / viewheight / dp_detail_level are set by the defaults
    R_SetViewSize(dp_screen_size, dp_detail_level);
    printf(".");
    R_InitLightTables();
    printf(".");
    R_InitSkyMap();
    printf(".");
    R_InitTranslationTables();
    printf(".");
    printf ("]");
}

// -----------------------------------------------------------------------------
// R_PointInSubsector
// -----------------------------------------------------------------------------

subsector_t *R_PointInSubsector (fixed_t x, fixed_t y)
{
    node_t *node;
    int     side;
    int     nodenum;

    // single subsector is a special case
    if (!numnodes)
        return subsectors;

    nodenum = numnodes-1;

    while (! (nodenum & NF_SUBSECTOR) )
    {
        node = &nodes[nodenum];
        side = R_PointOnSide (x, y, node);
        nodenum = node->children[side];
    }

    return &subsectors[nodenum & ~NF_SUBSECTOR];
}

// [crispy]
static inline boolean CheckLocalView(const player_t *player)
{
  return (
    // Don't use localview if the player is spying.
    player == &players[consoleplayer] &&
    // Don't use localview if the player is dead.
    player->playerstate != PST_DEAD &&
    // Don't use localview if the player just teleported.
    !player->mo->reactiontime &&
    // Don't use localview if a demo is playing or recording.
    !demoplayback && !demorecording &&
    // Don't use localview during a netgame (single-player only).
    // But "-solo-net" runs without a session, so it is fine there.
    (!netgame || solonet)
  );
}

// -----------------------------------------------------------------------------
// R_SetupYslope
//  [PN] Plane projection row for the exact horizon position, rebuilt only when
//  the horizon moves, so free look keeps its full precision.
// -----------------------------------------------------------------------------

static void R_SetupYslope (const int horizon)
{
    if (ysloperowcentery == horizon)
    {
        return;
    }

    ysloperowcentery = horizon;

    for (int i = 0; i < viewheight; ++i)
    {
        const fixed_t dy = abs(i - horizon) << FRACBITS;

        ysloperow[i] = FixedDiv(yslopenum, dy);
    }
}

// -----------------------------------------------------------------------------
// R_SetupFrame
// -----------------------------------------------------------------------------

static void R_SetupFrame (player_t *const player)
{
    int tempCentery;
    int pitch; // [crispy]
    int tableAngle;
    int intensity;
    static int x_quake, y_quake, quaketime; // [crispy]

    viewplayer = player;

    if (crl_spectating)
    {
        fixed_t bx, by, bz;
        angle_t ba;

        // RestlessRodent -- Get camera position
        CRL_GetCameraPos(&bx, &by, &bz, &ba);
        
        if (vid_uncapped_fps)
        {
            viewx = LerpFixed(CRL_camera_oldx, bx);
            viewy = LerpFixed(CRL_camera_oldy, by);
            viewz = LerpFixed(CRL_camera_oldz, bz);
            viewangle = LerpAngle(CRL_camera_oldang, ba);
            pitch = LerpFixed(CRL_camera_oldlookdir, CRL_camera_lookdir);
        }
        else
        {
            viewx = bx;
            viewy = by;
            viewz = bz;
            viewangle = ba;
            pitch = CRL_camera_lookdir;
        }
    }
    else
    {
        const boolean use_localview = CheckLocalView(player);

        // [AM] Interpolate the player camera if the feature is enabled.
        if (vid_uncapped_fps &&
            // Don't interpolate on the first tic of a level,
            // otherwise oldviewz might be garbage.
            leveltime > 1 &&
            // Don't interpolate if the player did something
            // that would necessitate turning it off for a tic.
            player->mo->interp == true &&
            // Don't interpolate during a paused state
            realleveltime > oldleveltime &&
            // [JN] Don't interpolate while screen wiping
            !do_wipe)
        {
            viewx = LerpFixed(player->mo->oldx, player->mo->x);
            viewy = LerpFixed(player->mo->oldy, player->mo->y);
            viewz = LerpFixed(player->oldviewz, player->viewz);

            if (use_localview)
            {
                viewangle = I_SmoothViewAngle(player->mo->angle + localview.angle -
                            localview.ticangle + LerpAngle(localview.oldticangle,
                                                           localview.ticangle)) + viewangleoffset;
                pitch = LerpInt(player->r_oldlookdir, player->r_lookdir);
            }
            else
            {
                viewangle = LerpAngle(player->mo->oldangle, player->mo->angle) + viewangleoffset;
                pitch = LerpInt(player->oldlookdir, player->lookdir) * MLOOKUNIT;
            }
        }
        else
        {
            viewx = player->mo->x;
            viewy = player->mo->y;
            viewz = player->viewz;
            viewangle = player->mo->angle + viewangleoffset;
            pitch = use_localview ? player->r_lookdir : // [JN] Precise vertical mouse look.
                                    player->lookdir * MLOOKUNIT; // [crispy]
        }
    }

    tableAngle = viewangle >> ANGLETOFINESHIFT;

    // [JN] Limit pitch (lookdir amplitude) for higher FOV levels.
    if (vid_fov > 90)
    {
        pitch *= fovdiff*fovdiff;
    }

    if (localQuakeHappening[displayplayer] && !paused && !crl_freeze)
    {
        // [crispy] only get new quake values once every gametic
        if (leveltime > quaketime)
        {
            intensity = localQuakeHappening[displayplayer];
            x_quake = ((M_Random() % (intensity << 2))
                           - (intensity << 1)) << FRACBITS;
            y_quake = ((M_Random() % (intensity << 2))
                           - (intensity << 1)) << FRACBITS;
                           
            // [JN] A11Y - Maximum quake intensity.
            // Compute reduction factor dynamically based on the pattern.
            if (a11y_quake_intensity < 20)
            {
                x_quake *= (a11y_quake_intensity * 0.05);
                y_quake *= (a11y_quake_intensity * 0.05);
            }
                           
            quaketime = leveltime;
        }

        if (vid_uncapped_fps)
        {
            viewx += FixedMul(x_quake, fractionaltic);
            viewy += FixedMul(y_quake, fractionaltic);
        }
        else
        {
            viewx += x_quake;
            viewy += y_quake;
        }
    }
    else if (!localQuakeHappening[displayplayer])
    {
        quaketime = 0;
    }

    extralight = player->extralight;
    extralight += dp_level_brightness;  // [JN] Level Brightness feature.

    // RestlessRodent -- Just report it
    CRL_ReportPosition(viewx, viewy, viewz, viewangle);
    // [PN] Keep spectator pitch history in sync with position history.
    CRL_ReportLookdir(CRL_camera_lookdir);

    // [PN] pitch is kept in MLOOKUNIT units: the horizon then moves in one
    // pixel steps instead of vid_resolution * dp_screen_size / 10.
    pitch = BETWEEN(-LOOKDIRMIN * MLOOKUNIT, LOOKDIRMAX * MLOOKUNIT, pitch);

    // [crispy] apply new yslope[] whenever "lookdir", "detailshift" or
    // "dp_screen_size" change
    {
        const int step = (dp_screen_size < 11 ? dp_screen_size : 11);

        tempCentery = viewheight / 2 + (int)(((int64_t)pitch
                    * (vid_resolution * step)) / (10 * MLOOKUNIT));
    }

    if (centery != tempCentery)
    {
        centery = tempCentery;
        centeryfrac = centery << FRACBITS;
    }

    R_SetupYslope(centery);

    viewsin = finesine[tableAngle];
    viewcos = finecosine[tableAngle];

    if (player->fixedcolormap)
    {
        fixedcolormap = colormaps
                      + player->fixedcolormap * (NUMCOLORMAPS / 32) * 256; // [crispy] smooth diminishing lighting

        walllights = scalelightfixed;

        for (int i = 0 ; i < MAXLIGHTSCALE ; i++)
            scalelightfixed[i] = fixedcolormap;
    }
    else
    {
        fixedcolormap = 0;
    }

    validcount++;
}

// -----------------------------------------------------------------------------
// R_RenderView
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// [PN] Column-slab parallel world renderer
//
// Each slab context runs the whole world pipeline (BSP, planes, masked) for
// its own column range with per-thread TLS state. Hexen first collects sprites
// and subsector ranges in one full-view pass; slabs then replay their recorded
// subsectors. Wall scale and sprite clipping are anchored to the wall's
// screen-clipped edges, the same in every slab, so adaptive load balancing
// does not change the output.
// -----------------------------------------------------------------------------

extern int numtextures; // r_data.c

#define R_SLAB_MAX          16
#define R_SLAB_DEFAULT      16
typedef struct
{
    int      startcol;
    int      endcol;
    uint64_t time_us;
} r_slabctx_t;

static r_slabctx_t r_slabctx[R_SLAB_MAX];

static const void *r_slab_key_sectors;
static const void *r_slab_key_nodes;
static int r_slab_key_numsectors, r_slab_key_numlines, r_slab_key_numnodes;
static int r_slab_key_map, r_slab_key_leveltime;
static boolean r_slab_key_set;
static boolean r_slab_warmed;

static int R_SlabEnvK (void)
{
    static int k = -2;

    if (k == -2)
    {
        const char *const s = getenv("R_SLAB_K");
        k = s ? atoi(s) : -1;
    }

    return k;
}

static boolean R_SlabKeyChanged (void)
{
    return !r_slab_key_set
        || r_slab_key_sectors != sectors
        || r_slab_key_nodes != nodes
        || r_slab_key_numsectors != numsectors
        || r_slab_key_numlines != numlines
        || r_slab_key_numnodes != numnodes
        || 0
        || r_slab_key_map != gamemap
        || leveltime < r_slab_key_leveltime;
}

static void R_SlabStoreKey (void)
{
    r_slab_key_sectors = sectors;
    r_slab_key_nodes = nodes;
    r_slab_key_numsectors = numsectors;
    r_slab_key_numlines = numlines;
    r_slab_key_numnodes = numnodes;
    r_slab_key_map = gamemap;
    r_slab_key_leveltime = leveltime;
    r_slab_key_set = true;
}

// Build every composite texture the level can show, on main, before slabs.
static void R_SlabWarmTextures (void)
{
    byte *const hitlist = calloc((size_t)numtextures, 1);

    if (hitlist == NULL)
    {
        return;
    }

    #define R_SLAB_MARK_TEX(t) \
        do { const int tex_ = (t); if ((unsigned)tex_ < (unsigned)numtextures) hitlist[tex_] = 1; } while (0)

    for (int i = 0 ; i < numsides ; i++)
    {
        R_SLAB_MARK_TEX(sides[i].toptexture);
        R_SLAB_MARK_TEX(sides[i].midtexture);
        R_SLAB_MARK_TEX(sides[i].bottomtexture);
        // [PN] texturetranslation maps switches / animation frames: warm the
        // translated textures too, or a worker could lazily build a composite.
        R_SLAB_MARK_TEX(texturetranslation[sides[i].toptexture]);
        R_SLAB_MARK_TEX(texturetranslation[sides[i].midtexture]);
        R_SLAB_MARK_TEX(texturetranslation[sides[i].bottomtexture]);
    }

    R_SLAB_MARK_TEX(Sky1Texture);
    R_SLAB_MARK_TEX(Sky2Texture);
    R_SLAB_MARK_TEX(texturetranslation[Sky1Texture]);
    R_SLAB_MARK_TEX(texturetranslation[Sky2Texture]);

    #undef R_SLAB_MARK_TEX

    P_MarkAnimatedTextureFrames(hitlist, numtextures);

    for (int i = 0 ; i < numtextures ; i++)
    {
        if (hitlist[i])
        {
            R_GetColumn(i, 0);
        }
    }

    free(hitlist);
}

static void R_SlabWarmLevel (void)
{
    R_BspResetLineCache();
    R_SlabPinFlats();
    R_SlabPinSprites();
    R_SlabPinPatchHeights();
    R_SlabWarmTextures();
    r_slab_warmed = true;
}

static boolean R_SlabPrepareLevel (void)
{
    if (R_SlabKeyChanged())
    {
        R_SlabStoreKey();
        r_slab_warmed = false;
    }

    if (!r_slab_warmed)
    {
        R_SlabWarmLevel();
    }

    return true;
}


static int R_SlabK (void)
{
    int k = R_SlabEnvK();

    if (k < 0)
    {
        const int threads = I_ThreadsNumThreads();

        k = (threads >= R_SLAB_MAX) ? R_SLAB_MAX
          : (threads >= 8) ? 8 : 1;
    }

    // [PN] 0/1 = one full-width serial slab (old "serial reference" semantics).
    if (k < 1)
        k = 1;

    if (k > I_ThreadsNumThreads())
        k = I_ThreadsNumThreads();
    if (k > R_SLAB_MAX)
        k = R_SLAB_MAX;

    while (k > 1 && viewwidth / k < 32)
        k--;

    return k;
}

// [PN] Slab contexts replay the subsector order of the full-view collection
// pass, so the pruned traversal of one slab cannot skip a seg that another
// slab's columns need (bbox rounding at slab edges).
static int *r_slab_subs;
static int *r_slab_sub_x1, *r_slab_sub_x2;
static int  r_slab_subs_n, r_slab_subs_cap;
static int  r_slab_rec_idx = -1;

void R_SlabRecordSubsector (const int num)
{
    if (r_slab_subs_n >= r_slab_subs_cap)
    {
        r_slab_subs_cap = r_slab_subs_cap ? r_slab_subs_cap * 2 : 1024;
        r_slab_subs = realloc(r_slab_subs, (size_t)r_slab_subs_cap * sizeof(*r_slab_subs));
        r_slab_sub_x1 = realloc(r_slab_sub_x1, (size_t)r_slab_subs_cap * sizeof(*r_slab_sub_x1));
        r_slab_sub_x2 = realloc(r_slab_sub_x2, (size_t)r_slab_subs_cap * sizeof(*r_slab_sub_x2));
    }
    r_slab_sub_x1[r_slab_subs_n] = 0x7fffffff;
    r_slab_sub_x2[r_slab_subs_n] = -0x7fffffff;
    r_slab_rec_idx = r_slab_subs_n;
    r_slab_subs[r_slab_subs_n++] = num;
}

void R_SlabNoteSubsectorRange (const int x1, const int x2)
{
    if (r_slab_rec_idx >= 0 && r_slab_rec_idx < r_slab_subs_n)
    {
        if (x1 < r_slab_sub_x1[r_slab_rec_idx])
            r_slab_sub_x1[r_slab_rec_idx] = x1;
        if (x2 > r_slab_sub_x2[r_slab_rec_idx])
            r_slab_sub_x2[r_slab_rec_idx] = x2;
    }
}

// [PN] Slab contexts: sprites are collected once for the whole view, exactly
// like the serial traversal does, then every slab takes the clipped slice of
// that list. A slab's own BSP walk is pruned by solidcol outside its columns,
// so sectors whose wide sprites poke into the slab may never be visited.
static void R_SlabCollectSprites (void)
{
    r_slab_active = 1;
    r_slab_start = 0;
    r_slab_end = viewwidth;
    r_slab_dry = 1;
    r_slab_collect_sprites = 1;
    r_slab_skip_sprites = 0;
    r_slab_subs_n = 0;
    r_slab_rec_idx = -1;

    colfunc = basecolfunc;
    dc_translation = NULL;
    dc_brightmap = nobrightmap;
    R_ResetSprunState();

    R_ClearClipSegs();
    R_ClearDrawSegs();
    R_ClearPlanes();
    R_ClearSprites();

    R_RenderBSPNode(numnodes - 1);
    R_NearbySprites();

    r_slab_collect_sprites = 0;
    r_slab_dry = 0;
    r_slab_active = 0;

    R_SlabCaptureSprites();
}

static void R_SlabRenderOne (const int idx)
{
    const r_slabctx_t *const ctx = &r_slabctx[idx];
    const uint64_t t0 = I_GetTimeUS();

    r_slab_active = 1;
    r_slab_start = ctx->startcol;
    r_slab_end = ctx->endcol;
    r_slab_dry = 0;
    r_slab_skip_sprites = 1;

    colfunc = basecolfunc;
    dc_translation = NULL;
    dc_brightmap = nobrightmap;
    R_ResetSprunState();

    R_ClearClipSegs();
    R_ClearDrawSegs();
    R_ClearPlanes();
    R_ClearSprites();

    for (int i = 0 ; i < r_slab_subs_n ; i++)
    {
        if (r_slab_sub_x2[i] <= r_slab_start || r_slab_sub_x1[i] >= r_slab_end)
            continue;
        R_SlabSubsector(r_slab_subs[i]);
    }
    R_SlabImportSprites();
    r_slab_skip_sprites = 0;
    R_DrawPlanes();
    R_DrawMasked();

    r_slab_active = 0;
    r_slabctx[idx].time_us += I_GetTimeUS() - t0;
}

static void R_SlabTask (void *userdata, const int start, const int end)
{
    (void)userdata;

    for (int i = start ; i < end ; i++)
    {
        R_SlabRenderOne(i);
    }
}

// [PN] Adaptive load balancing: every frame slowly move a small
// share of the view width from slower slabs to faster ones. Output is
// independent of the split points; the plan is damped and has hysteresis.
static int r_slab_bounds[R_SLAB_MAX + 1];
static double r_slab_work[R_SLAB_MAX];
static int r_slab_bounds_k, r_slab_bounds_width;

static void R_SlabInitBounds (const int k)
{
    for (int i = 0; i <= k; i++)
        r_slab_bounds[i] = (viewwidth * i) / k;
    for (int i = 0; i < k; i++)
        r_slab_work[i] = 0.0;
    r_slab_bounds_k = k;
    r_slab_bounds_width = viewwidth;
}

static void R_SlabNextBounds (const int k)
{
    const int width = viewwidth;
    double total = 0.0;

    for (int i = 0; i < k; i++)
    {
        const double w = (double)r_slabctx[i].time_us;
        r_slab_work[i] = r_slab_work[i] * 0.9 + w * 0.1;
        total += r_slab_work[i];
    }
    if (total <= 0.0)
        return;

    const double ideal = 1.0 / k;
    int over = 0, under = 0;
    double worst = 0.0;
    double tp[R_SLAB_MAX];

    for (int i = 0; i < k; i++)
    {
        tp[i] = r_slab_work[i] / total;
        if (tp[i] > ideal)
            over++;
        else
            under++;
        if (tp[i] > worst)
            worst = tp[i];
    }

    if (worst <= ideal * 1.10)
        return;

    const double shuffle = ideal * 0.25;
    double remove = shuffle / 2.0;
    double add = shuffle - remove;
    if (over > 0)
        remove /= over;
    if (under > 0)
        add /= under;

    double widths[R_SLAB_MAX];
    double sum = 0.0;
    for (int i = 0; i < k; i++)
    {
        const double oldw = (double)(r_slab_bounds[i + 1] - r_slab_bounds[i]) / width;
        const double imbalance = fabs(tp[i] - ideal);
        widths[i] = (imbalance > ideal * 0.10)
                  ? oldw + ((tp[i] > ideal) ? -remove : add)
                  : oldw;
        sum += widths[i];
    }
    if (sum <= 0.0)
        return;

    int start = 0;
    double cum = 0.0;
    for (int i = 0; i < k - 1; i++)
    {
        cum += widths[i] / sum;
        int end = (int)lround((double)width * cum);
        end = MAX(end, start + 1);
        end = MIN(end, width - (k - 1 - i));
        r_slab_bounds[i + 1] = end;
        start = end;
    }
}


static void R_SlabRenderFrame (const int k)
{
    r_slab_wall_edges = (k > 1);
    if (getenv("R_SLAB_DIAG"))
        fprintf(stderr, "SLABDIAG map=%d numnodes=%d viewwidth=%d k=%d\n",
                gamemap, numnodes, viewwidth, k);

    if (V_PProc_EffectsActive())
    {
        V_DrawFilledBox(viewwindowx, viewwindowy, scaledviewwidth, viewheight, 0);
        SB_state = -1;
    }
    else if (post_homshimmer)
    {
        V_PProc_HomShimmer(viewwindowx, viewwindowy, scaledviewwidth, viewheight);
    }

    if (r_slab_bounds_k != k || r_slab_bounds_width != viewwidth
    || r_slab_bounds[0] != 0 || r_slab_bounds[k] != viewwidth)
    {
        R_SlabInitBounds(k);
    }

    for (int i = 0 ; i < k ; i++)
    {
        r_slabctx[i].startcol = r_slab_bounds[i];
        r_slabctx[i].endcol = r_slab_bounds[i + 1];
        r_slabctx[i].time_us = 0;
    }

    NetUpdate();

    if (!crl_freeze)
    {
        PO_InterpolatePolyObjects(); // [crisp] Interpolate polyobjects here
        R_InterpolateTextureOffsets();
    }

    // [PN] Switch/animated textures can change during the level: make sure every
    // currently mapped composite exists before worker slabs ask for it.
    R_SlabWarmTextures();

    const boolean quake = localQuakeHappening[displayplayer] && gamestate == GS_LEVEL;
    if (quake)
        players[displayplayer].mo->flags2 |= MF2_DONTDRAW;
    R_EnsureSectMobjs();
    R_SlabCollectSprites();
    I_ThreadsRunRange(k, 1, R_SlabTask, NULL);
    if (quake)
        players[displayplayer].mo->flags2 &= ~MF2_DONTDRAW;
    if (k > 1 && getenv("R_SLAB_NO_BALANCE") == NULL)
        R_SlabNextBounds(k);

    NetUpdate();

    if (!viewangleoffset)
    {
        R_DrawPlayerSprites();
    }

    NetUpdate();

    V_PProc_PlayerView();
}

void R_RenderPlayerView (player_t *player)
{
    // [JN] Reset render counters.
    memset(&IDRender, 0, sizeof(IDRender));

    // Start frame
    R_SetupFrame(player);
    r_slab_active = 0;

    if (automapactive && !automap_overlay)
    {
        // [PN] Only mark newly seen lines as mapped; the automap itself is 2D.
        if (V_PProc_EffectsActive())
        {
            V_DrawFilledBox(viewwindowx, viewwindowy, scaledviewwidth, viewheight, 0);
            SB_state = -1;
        }
        else if (post_homshimmer)
        {
            // [PN] CRL - Shimmering HOM effect.
            V_PProc_HomShimmer(viewwindowx, viewwindowy, scaledviewwidth, viewheight);
        }

        R_ClearClipSegs();
        R_ClearDrawSegs();
        R_ClearPlanes();
        R_ClearSprites();

        R_RenderBSPNode(numnodes - 1);
        return;
    }

    // [PN] One 3D renderer: split slab when profitable, otherwise one
    // full-width serial slab.
    R_SlabPrepareLevel();
    const int slab_k = R_SlabK();
    R_SlabRenderFrame(slab_k);
}
