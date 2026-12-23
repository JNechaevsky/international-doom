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


#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h> // [PN] slab config env
#include "doomstat.h"
#include "p_local.h"
#include "v_video.h"
#include "st_bar.h"

#include "id_vars.h"
#include "id_func.h"
#include "i_threads.h"
#include "i_timer.h"

extern int *switchlist;
extern int numswitches;

// Fineangles in the SCREENWIDTH wide window.
#define FIELDOFVIEW 2048

// [JN] Will be false if modified PLAYPAL lump is loaded.
boolean original_playpal = true;
// [JN] Will be false if modified COLORMAP lump is loaded.
boolean original_colormap = true;

int viewangleoffset;

// increment every time a check is made
int validcount = 1;

// [PN] Column-slab render contexts: per-thread slab bounds.
R_TLS int r_slab_active;
R_TLS int r_slab_start;
R_TLS int r_slab_end;
int r_slab_wall_edges;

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
int    max_project_slope = 4;  // [Woof!]

// [PN] Plane projection row, rebuilt only when the horizon position changes.
static fixed_t yslopenum;
static fixed_t ysloperow[MAXHEIGHT];
static int     ysloperowcentery = -1;

// [crispy] parameterized for smooth diminishing lighting
int NUMCOLORMAPS;
int LIGHTLEVELS;
int LIGHTSEGSHIFT;
int LIGHTBRIGHT;
int MAXLIGHTSCALE;
int LIGHTSCALESHIFT;
int MAXLIGHTZ;
int LIGHTZSHIFT;
// [JN] Maximum diminished lighting index for half-brights.
int BMAPMAXDIMINDEX;
// [JN] Shifring value for glowing and flickering brightmaps.
int BMAPANIMSHIFT;


R_TLS void (*colfunc) (void);
void (*basecolfunc) (void);
void (*fuzzcolfunc) (void);
void (*fuzztlcolfunc) (void);
void (*fuzzbwcolfunc) (void);
void (*transcolfunc) (void);
void (*tlcolfunc) (void);
void (*tladdcolfunc) (void);
void (*transtlfuzzcolfunc) (void);
void (*shadowcolfunc) (void);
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

static angle_t R_PointToAngleRelative (fixed_t x, fixed_t y,
                                       int(*slope_div)(unsigned int num, unsigned int den))
{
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

static angle_t R_PointToAngleSlope (fixed_t x, fixed_t y,
                                    int(*slope_div)(unsigned int num, unsigned int den))
{
    // [PN] Shift to local player coordinates
    return R_PointToAngleRelative(x - viewx, y - viewy, slope_div);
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
    int64_t y_viewy = (int64_t)y - viewy;
    int64_t x_viewx = (int64_t)x - viewx;

    // [crispy] the worst that could happen is e.g. INT_MIN-INT_MAX = 2*INT_MIN
    if (x_viewx < INT_MIN || x_viewx > INT_MAX
    ||  y_viewy < INT_MIN || y_viewy > INT_MAX)
    {
        // [crispy] preserving the angle by halfing the distance in both directions
        x_viewx /= 2;
        y_viewy /= 2;
    }

    // [PN] Pass the view-relative vector so the view is subtracted only once.
    return R_PointToAngleRelative((fixed_t)x_viewx, (fixed_t)y_viewy,
                                  SlopeDivCrispy);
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

// [PN] Parallel fill of the zlight[] rows: every light level is independent.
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
        BMAPMAXDIMINDEX =  376;  // 47 << 3
        BMAPANIMSHIFT  =     3;  // 0 + 3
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
        BMAPMAXDIMINDEX =  47;
        BMAPANIMSHIFT =     0;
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
        viewheight = SCREENHEIGHT-(ST_HEIGHT*vid_resolution);
    }
    else
    {
        scaledviewwidth_nonwide = (setblocks * 32) * vid_resolution;
        viewheight = ((setblocks * 168 / 10) & ~7) * vid_resolution;

        // [crispy] regular viewwidth in non-widescreen mode
        if (vid_widescreen)
        {
            const int widescreen_edge_aligner = 8 * vid_resolution;

            scaledviewwidth = viewheight*SCREENWIDTH/(SCREENHEIGHT-(ST_HEIGHT*vid_resolution));
            // [crispy] make sure scaledviewwidth is an integer multiple of the bezel patch width
            scaledviewwidth = (scaledviewwidth / widescreen_edge_aligner) * widescreen_edge_aligner;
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
        fuzzcolfunc = R_DrawFuzzColumn;
        fuzzbwcolfunc = R_DrawFuzzBWColumn;
        transcolfunc = R_DrawTranslatedColumn;
        tlcolfunc = R_DrawTLColumn;
        tladdcolfunc = R_DrawTLAddColumn;
        fuzztlcolfunc = R_DrawFuzzTLColumn;
        transtlfuzzcolfunc = R_DrawFuzzTLTransColumn;
        shadowcolfunc = R_DrawShadowColumn;
        spanfunc = R_DrawSpan;
    }
    else
    {
        colfunc = basecolfunc = R_DrawColumnLow;
        fuzzcolfunc = R_DrawFuzzColumnLow;
        fuzzbwcolfunc = R_DrawFuzzBWColumnLow;
        transcolfunc = R_DrawTranslatedColumnLow;
        tlcolfunc = R_DrawTLColumnLow;
        tladdcolfunc = R_DrawTLAddColumnLow;
        fuzztlcolfunc = R_DrawFuzzTLColumnLow;
        transtlfuzzcolfunc = R_DrawFuzzTLTransColumnLow;
        shadowcolfunc = R_DrawShadowColumnLow;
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
        // position, see R_SetupYslope(), so the free look pitch is not
        // quantized to whole lookdir steps.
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
    st_fullupdate = true;
}

// -----------------------------------------------------------------------------
// R_Init
// -----------------------------------------------------------------------------

void R_Init (void)
{
    // [JN] Check for modified PLAYPAL lump.
    if (W_CheckMultipleLumps("PLAYPAL") > 1)
    {
        original_playpal = false;
    }

    // [JN] Check for modified COLORMAP lump.
    if (W_CheckMultipleLumps("COLORMAP") > 1)
    {
        original_colormap = false;
    }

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
        // [AM] Interpolate the player camera if the feature is enabled.
        if (vid_uncapped_fps &&
            // Don't interpolate on the first tic of a level,
            // otherwise oldviewz might be garbage.
            leveltime > 1 &&
            // Don't interpolate if the player did something
            // that would necessitate turning it off for a tic.
            player->mo->interp == true &&
            // Don't interpolate during a paused state
            realleveltime > oldleveltime)
        {
            const boolean use_localview = CheckLocalView(player);

            viewx = LerpFixed(player->mo->oldx, player->mo->x);
            viewy = LerpFixed(player->mo->oldy, player->mo->y);
            viewz = LerpFixed(player->oldviewz, player->viewz);

            if (use_localview)
            {
                viewangle = I_SmoothViewAngle(player->mo->angle + localview.angle -
                            localview.ticangle + LerpAngle(localview.oldticangle,
                                                           localview.ticangle)) + viewangleoffset;
            }
            else
            {
                viewangle = LerpAngle(player->mo->oldangle, player->mo->angle) + viewangleoffset;
            }

            pitch = LerpInt(player->oldlookdir, player->lookdir);
        }
        else
        {
            viewx = player->mo->x;
            viewy = player->mo->y;
            viewz = player->viewz;
            viewangle = player->mo->angle + viewangleoffset;
            pitch = player->lookdir; // [crispy] pitch is actual lookdir and weapon pitch
        }
    }

    tableAngle = viewangle >> ANGLETOFINESHIFT;

    extralight = player->extralight;
    extralight += dp_level_brightness;  // [JN] Level Brightness feature.

    // RestlessRodent -- Just report it
    CRL_ReportPosition(viewx, viewy, viewz, viewangle);
    // [PN] Keep spectator pitch history in sync with position history.
    CRL_ReportLookdir(CRL_camera_lookdir);
    
    // [PN] lookdir is stored in MLOOKUNIT units: keep that precision all the
    // way to the horizon, otherwise the view moves in steps of
    // vid_resolution * dp_screen_size / 10 pixels instead of one pixel.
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
// [PN] Column-slab render contexts.
//
// The view is split into vertical slabs; each slab runs the whole world pass
// (BSP + planes + sprites/masks) on its own thread with thread-local render
// state. Main renders slab 0, K-1 workers run in the existing I_Threads pool.
// K=1 is a full-width serial slab used on small views and low thread counts.
// -----------------------------------------------------------------------------

extern int skytexture_r1, skytexture_r2, skytexture_r3; // r_plane.c
extern boolean have_remaster_sky;
extern int numtextures; // r_data.c

static i_slabctx_t r_slabctx[I_SLAB_MAX];

static const void *r_slab_key_sectors;
static const void *r_slab_key_nodes;
static int r_slab_key_numsectors, r_slab_key_numlines, r_slab_key_numnodes;
static int r_slab_key_episode, r_slab_key_map, r_slab_key_leveltime;
static int r_slab_key_fuzz;
static boolean r_slab_key_set;
static boolean r_slab_warmed;

static boolean R_SlabKeyChanged (void)
{
    return !r_slab_key_set
        || r_slab_key_sectors != sectors
        || r_slab_key_nodes != nodes
        || r_slab_key_numsectors != numsectors
        || r_slab_key_numlines != numlines
        || r_slab_key_numnodes != numnodes
        || r_slab_key_episode != gameepisode
        || r_slab_key_map != gamemap
        || r_slab_key_fuzz != vis_improved_fuzz
        || leveltime < r_slab_key_leveltime;
}

static void R_SlabStoreKey (void)
{
    r_slab_key_sectors = sectors;
    r_slab_key_nodes = nodes;
    r_slab_key_numsectors = numsectors;
    r_slab_key_numlines = numlines;
    r_slab_key_numnodes = numnodes;
    r_slab_key_episode = gameepisode;
    r_slab_key_map = gamemap;
    r_slab_key_leveltime = leveltime;
    r_slab_key_fuzz = vis_improved_fuzz;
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
    }

    if (switchlist != NULL)
    {
        for (int i = 0; i < numswitches * 2; i++)
        {
            R_SLAB_MARK_TEX(switchlist[i]);
        }
    }

    R_SLAB_MARK_TEX(skytexture);

    if (have_remaster_sky)
    {
        R_SLAB_MARK_TEX(skytexture_r1);
        R_SLAB_MARK_TEX(skytexture_r2);
        R_SLAB_MARK_TEX(skytexture_r3);
    }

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


// [PN] Each slab renders its clipped slice in one BSP pass. Split-slab wall
// scale and sprite clipping are anchored to the wall's screen-clipped edges,
// the same in every slab, so adaptive load balancing cannot change them.

static void R_SlabRenderOne (const int idx)
{
    const i_slabctx_t *const ctx = &r_slabctx[idx];
    const uint64_t t0 = I_GetTimeUS();

    r_slab_active = 1;
    r_slab_start = ctx->startcol;
    r_slab_end = ctx->endcol;

    colfunc = basecolfunc;
    dc_translation = NULL;
    dc_brightmap = nobrightmap;
    R_ResetSprunState();

    R_ClearClipSegs();
    R_ClearDrawSegs();
    R_ClearPlanes();
    R_ClearSprites();

    // [PN] Each slab is a render context: restart fuzz from the shared tic seed.
    R_SetFuzzPosDraw();

    R_RenderBSPNode(numnodes - 1);
    R_NearbySprites();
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

// [PN] Adaptive load balancing state (shared math in i_threads.c).
static i_slabbalance_t r_slab_balance;

static void R_SlabRenderFrame (const int k)
{
    r_slab_wall_edges = (k > 1);
    if (V_PProc_EffectsActive())
    {
        V_DrawFilledBox(viewwindowx, viewwindowy, scaledviewwidth, viewheight, 0);
        st_fullupdate = true;
    }
    else if (post_homshimmer)
    {
        V_PProc_HomShimmer(viewwindowx, viewwindowy, scaledviewwidth, viewheight);
    }

    if (r_slab_balance.k != k || r_slab_balance.width != viewwidth
    || r_slab_balance.bounds[0] != 0 || r_slab_balance.bounds[k] != viewwidth)
    {
        I_SlabBalanceInit(&r_slab_balance, viewwidth, k);
    }

    for (int i = 0 ; i < k ; i++)
    {
        r_slabctx[i].startcol = r_slab_balance.bounds[i];
        r_slabctx[i].endcol = r_slab_balance.bounds[i + 1];
        r_slabctx[i].time_us = 0;
    }

    NetUpdate();

    if (!crl_freeze)
    {
        R_InterpolateTextureOffsets();
    }

    R_EnsureSectMobjs();
    I_ThreadsRunRange(k, 1, R_SlabTask, NULL);
    if (k > 1 && getenv("R_SLAB_NO_BALANCE") == NULL)
        I_SlabBalanceNext(&r_slab_balance, r_slabctx);

    NetUpdate();

    R_SetFuzzPosDraw();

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
            st_fullupdate = true;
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
    const int slab_k = I_SlabChooseK(viewwidth);
    R_SlabRenderFrame(slab_k);
}
