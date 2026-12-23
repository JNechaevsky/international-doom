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
//
// DESCRIPTION:  the automap code
//


#include <stdio.h>
#include <stdlib.h>     // free, memset, realloc
#include <math.h>

#include "doomdef.h"
#include "deh_str.h"
#include "i_timer.h"
#include "i_video.h"
#include "v_trans.h"
#include "m_controls.h"
#include "i_system.h"
#include "i_threads.h"
#include "m_misc.h"
#include "p_local.h"
#include "am_map.h"
#include "ct_chat.h"
#include "doomkeys.h"
#include "v_video.h"
#include "p_action.h"

#include "id_vars.h"


const char *LevelNames[] = {
    // EPISODE 1 - THE CITY OF THE DAMNED
    "E1M1:  THE DOCKS",
    "E1M2:  THE DUNGEONS",
    "E1M3:  THE GATEHOUSE",
    "E1M4:  THE GUARD TOWER",
    "E1M5:  THE CITADEL",
    "E1M6:  THE CATHEDRAL",
    "E1M7:  THE CRYPTS",
    "E1M8:  HELL'S MAW",
    "E1M9:  THE GRAVEYARD",
    // EPISODE 2 - HELL'S MAW
    "E2M1:  THE CRATER",
    "E2M2:  THE LAVA PITS",
    "E2M3:  THE RIVER OF FIRE",
    "E2M4:  THE ICE GROTTO",
    "E2M5:  THE CATACOMBS",
    "E2M6:  THE LABYRINTH",
    "E2M7:  THE GREAT HALL",
    "E2M8:  THE PORTALS OF CHAOS",
    "E2M9:  THE GLACIER",
    // EPISODE 3 - THE DOME OF D'SPARIL
    "E3M1:  THE STOREHOUSE",
    "E3M2:  THE CESSPOOL",
    "E3M3:  THE CONFLUENCE",
    "E3M4:  THE AZURE FORTRESS",
    "E3M5:  THE OPHIDIAN LAIR",
    "E3M6:  THE HALLS OF FEAR",
    "E3M7:  THE CHASM",
    "E3M8:  D'SPARIL'S KEEP",
    "E3M9:  THE AQUIFER",
    // EPISODE 4: THE OSSUARY
    "E4M1:  CATAFALQUE",
    "E4M2:  BLOCKHOUSE",
    "E4M3:  AMBULATORY",
    "E4M4:  SEPULCHER",
    "E4M5:  GREAT STAIR",
    "E4M6:  HALLS OF THE APOSTATE",
    "E4M7:  RAMPARTS OF PERDITION",
    "E4M8:  SHATTERED BRIDGE",
    "E4M9:  MAUSOLEUM",
    // EPISODE 5: THE STAGNANT DEMESNE
    "E5M1:  OCHRE CLIFFS",
    "E5M2:  RAPIDS",
    "E5M3:  QUAY",
    "E5M4:  COURTYARD",
    "E5M5:  HYDRATYR",
    "E5M6:  COLONNADE",
    "E5M7:  FOETID MANSE",
    "E5M8:  FIELD OF JUDGEMENT",
    "E5M9:  SKEIN OF D'SPARIL",
    // EPISODE 6: unnamed
    "E6M1:  ",
    "E6M2:  ",
    "E6M3:  ",
};

// [crispy] simplify (automap framebuffer)
#define fb I_VideoBuffer

// [crispy] Used for automap background tiling and scrolling
#define MAPBGROUNDWIDTH  (ORIGWIDTH)
#define MAPBGROUNDHEIGHT (ORIGHEIGHT - 42)

// [JN] FRACTOMAPBITS: overflow-safe coordinate system.
// Written by Andrey Budko (entryway), adapted from prboom-plus/src/am_map.*
#define MAPBITS 12
#define FRACTOMAPBITS (FRACBITS-MAPBITS)

// scale on entry
#define INITSCALEMTOF (.2*FRACUNIT)

// [JN] How much the automap moves window per tic in frame-buffer coordinates.
static int f_paninc;
#define F_PANINC_SLOW 4  // 140 map units in 1 second.
#define F_PANINC_FAST 8  // 280 map units in 1 second.
static int f_paninc_zoom;
#define F_PANINC_ZOOM_SLOW 8   // 280 map units in 1 second.
#define F_PANINC_ZOOM_FAST 16  // 560 map units in 1 second.

// [JN] How much zoom-in per tic goes to 2x in 1 second.
static int m_zoomin;
#define M_ZOOMIN_SLOW ((int) (1.04*FRACUNIT))
#define M_ZOOMIN_FAST ((int) (1.08*FRACUNIT))

// [JN] How much zoom-out per tic pulls out to 0.5x in 1 second.
static int m_zoomout;
#define M_ZOOMOUT_SLOW ((int) (FRACUNIT/1.04))
#define M_ZOOMOUT_FAST ((int) (FRACUNIT/1.08))

// [crispy] zoom faster with the mouse wheel
#define M2_ZOOMIN_SLOW  ((int) (1.08*FRACUNIT))
#define M2_ZOOMOUT_SLOW ((int) (FRACUNIT/1.08))
#define M2_ZOOMIN_FAST  ((int) (1.5*FRACUNIT))
#define M2_ZOOMOUT_FAST ((int) (FRACUNIT/1.5))
static int m_zoomin_mouse;
static int m_zoomout_mouse;
static boolean mousewheelzoom;

// translates between frame-buffer and map distances
#define FTOM(x) (((int64_t)((x)<<16) * scale_ftom) >> FRACBITS)
#define MTOF(x) ((((int64_t)(x) * scale_mtof) >> FRACBITS)>>16)

// translates between frame-buffer and map coordinates
#define CXMTOF(x) (f_x + MTOF((x)-m_x))
#define CYMTOF(y) (f_y + (f_h - MTOF((y)-m_y)))

// [JN] ReMood-inspired IDDT monster coloring, slightly optimized
// for uncapped framerate and uses different coloring logics:
// Active monsters: up-up-up-up
// Inactive monsters: up-down-up-down
#define IDDT_REDS_RANGE (7)
#define IDDT_REDS_MIN   (152)
#define IDDT_REDS_MAX   (IDDT_REDS_MIN + IDDT_REDS_RANGE)
static  int     iddt_reds = IDDT_REDS_MIN;
static  boolean iddt_reds_direction = false;
// [JN] Pulse player arrow in Spectator mode.
#define ARROW_WHITE_RANGE (10)
#define ARROW_WHITE_MIN   (19)
#define ARROW_WHITE_MAX   (35)
static  int     arrow_color = 19;
static  boolean arrow_color_direction = false;

typedef struct
{
    int x, y;
} fpoint_t;

typedef struct
{
    fpoint_t a, b;
} fline_t;

typedef struct
{
    mpoint_t a, b;
} mline_t;

#define M_ARRAY_INIT_CAPACITY 500
#include "m_array.h"

typedef struct
{
    mline_t l;
    int color;
} am_line_t;

static am_line_t *lines_1S = NULL;

vertex_t KeyPoints[NUM_KEY_TYPES];

// -----------------------------------------------------------------------------
// [PN] Tag highlight ("tag finder"), adapted from dsda-doom. Sector mode
// keys off sec->tag, line mode off line->tag (CRL line_t has no action args).
// -----------------------------------------------------------------------------

// One connector segment, stored in world (fixed_t) coordinates.
typedef struct
{
    int ax, ay;
    int bx, by;
} hlconn_t;

typedef struct
{
    int       tag;    // active tag (0 = nothing highlighted)
    int64_t   cx, cy; // last centered point, in map coords (for repeat detect)
    sector_t *sec;    // highlighted sector (NULL in line mode)
    line_t   *line;   // highlighted line (NULL in sector mode)

    hlconn_t *connections;      // dynamic array of segments to draw
    int       connection_count;
    int       connection_max;
} highlight_t;

static highlight_t highlight;   // zero-initialized: tag==0, ptrs==NULL

static void AM_ResetTagHighlight (void);

// -----------------------------------------------------------------------------
// The vector graphics for the automap.
// A line drawing of the player pointing right, starting from the middle.
// -----------------------------------------------------------------------------

#define R ((8*FRACUNIT)/7)

static mline_t player_arrow[] = {
    { { -R+R/4,    0 }, {      0,    0 } }, // center line.
    { { -R+R/4,  R/8 }, {      R,    0 } }, // blade
    { { -R+R/4, -R/8 }, {      R,    0 } },
    { { -R+R/4, -R/4 }, { -R+R/4,  R/4 } }, // crosspiece
    { { -R+R/8, -R/4 }, { -R+R/8,  R/4 } },
    { { -R+R/8, -R/4 }, { -R+R/4, -R/4 } }, //crosspiece connectors
    { { -R+R/8,  R/4 }, { -R+R/4,  R/4 } },
    { { -R-R/4,  R/8 }, { -R-R/4, -R/8 } }, //pommel
    { { -R-R/4,  R/8 }, { -R+R/8,  R/8 } },
    { { -R-R/4, -R/8 }, { -R+R/8, -R/8 } }
};

static mline_t keysquare[] = {
    { {      0,    0 }, {    R/4, -R/2 } },
    { {    R/4, -R/2 }, {    R/2, -R/2 } },
    { {    R/2, -R/2 }, {    R/2,  R/2 } },
    { {    R/2,  R/2 }, {    R/4,  R/2 } },
    { {    R/4,  R/2 }, {      0,    0 } }, // handle part type thing
    { {      0,    0 }, {     -R,    0 } }, // stem
    { {     -R,    0 }, {     -R, -R/2 } }, // end lockpick part
    { { -3*R/4,    0 }, { -3*R/4, -R/4 } }
};
#undef R

#define NUMPLYRLINES (sizeof(player_arrow)/sizeof(mline_t))
#define NUMKEYSQUARELINES (sizeof(keysquare)/sizeof(mline_t))

#define R (FRACUNIT)
#define NUMTRIANGLEGUYLINES (sizeof(triangle_guy)/sizeof(mline_t))
mline_t triangle_guy[] = {
  { { (fixed_t)(-.867*R), (fixed_t)(-.5*R) }, { (fixed_t)(.867*R ), (fixed_t)(-.5*R) } },
  { { (fixed_t)(.867*R ), (fixed_t)(-.5*R) }, { (fixed_t)(0      ), (fixed_t)(R    ) } },
  { { (fixed_t)(0      ), (fixed_t)(R    ) }, { (fixed_t)(-.867*R), (fixed_t)(-.5*R) } }
  };

mline_t thintriangle_guy[] = {
  { { (fixed_t)(-.5*R), (fixed_t)(-.7*R) }, { (fixed_t)(R    ), (fixed_t)(0    ) } },
  { { (fixed_t)(R    ), (fixed_t)(0    ) }, { (fixed_t)(-.5*R), (fixed_t)(.7*R ) } },
  { { (fixed_t)(-.5*R), (fixed_t)(.7*R ) }, { (fixed_t)(-.5*R), (fixed_t)(-.7*R) } }
  };
#undef R
#define NUMTHINTRIANGLEGUYLINES (sizeof(thintriangle_guy)/sizeof(mline_t))


int ravmap_cheating = 0;
int am_grid = 0;

// location of window on screen
static int  f_x;
static int  f_y;

// size of window on screen
static int  f_w;
static int  f_h;

static mpoint_t m_paninc;     // how far the window pans each tic (map coords)
static fixed_t  mtof_zoommul; // how far the window zooms in each tic (map coords)
static fixed_t  ftom_zoommul; // how far the window zooms in each tic (fb coords)
static fixed_t  curr_mtof_zoommul; // [JN] Zooming interpolation.

int64_t m_x, m_y;             // LL x,y where the window is on the map (map coords)
static int64_t  m_x2, m_y2;   // UR x,y where the window is on the map (map coords)

// width/height of window on map (map coords)
static int64_t  m_w;
static int64_t  m_h;

// based on level size
static fixed_t  min_x;
static fixed_t  min_y; 
static fixed_t  max_x;
static fixed_t  max_y;

static fixed_t  max_w; // max_x-min_x,
static fixed_t  max_h; // max_y-min_y

static fixed_t  min_scale_mtof; // used to tell when to stop zooming out
static fixed_t  max_scale_mtof; // used to tell when to stop zooming in

// old stuff for recovery later
static int64_t old_m_w, old_m_h;
static int64_t old_m_x, old_m_y;

// used by MTOF to scale from map-to-frame-buffer coords
static fixed_t scale_mtof = (fixed_t)INITSCALEMTOF;
static fixed_t prev_scale_mtof = (fixed_t)INITSCALEMTOF; // [JN] Panning interpolation.
// used by FTOM to scale from frame-buffer-to-map coords (=1/scale_mtof)
static fixed_t scale_ftom;
// [PN] Keep save-restored zoom until AM_Start has initialized level bounds. Fixes:
// https://doomwiki.org/wiki/Automap_scale_preserved_after_warps_in_Heretic_and_Hexen
static fixed_t loaded_scale_mtof;
static boolean loaded_scale_mtof_pending;

static player_t *plr; // the player represented by an arrow

static patch_t *marknums[10]; // numbers used for marking by the automap
// [JN] killough 2/22/98: Remove limit on automap marks,
// and make variables external for use in savegames.
mpoint_t *markpoints = NULL;     // where the points are
int       markpointnum = 0;      // next point to be assigned (also number of points now)
int       markpointnum_max = 0;  // killough 2/22/98

#define NUMALIAS      24
#define NUMLEVELS     8
#define INTENSITYBITS 3

// [crispy] line colors for map normal mode
static byte antialias_normal[NUMALIAS][NUMLEVELS] = {
    { 96,  97,  98,  99, 100, 101, 102, 103},   // WALLCOLORS
    {110, 109, 108, 107, 106, 105, 104, 103},   // FDWALLCOLORS
    { 75,  76,  77,  78,  79,  80,  81, 103},   // CDWALLCOLORS
    { 40,  40,  41,  41,  42,  42,  43,  43},   // MLDONTDRAW1
    { 40,  40,  41,  41,  42,  42,  43,  43},   // MLDONTDRAW2
    {143, 143, 142, 142, 141, 141, 141, 141},   // YELLOWKEY
    {223, 223, 222, 222, 221, 221, 220, 220},   // GREENKEY
    {197, 197, 197, 196, 196, 196, 195, 195},   // BLUEKEY
    {173, 173, 173, 173, 173, 173, 173, 173},   // SECRETCOLORS
    {206, 206, 206, 206, 206, 206, 206, 206},   // FSECRETCOLORS (revealed secrets)
    {182, 182, 182, 182, 181, 181, 181, 181},   // EXITS
    // IDDT extended colors
    {224, 224, 223, 223, 222, 222, 221, 221},   // IDDT_GREEN
    {142, 142, 141, 141, 141, 140, 140, 140},   // IDDT_YELLOW
    {150, 150, 149, 149, 148, 148, 147, 147},   // IDDT_RED
    {151, 151, 150, 150, 149, 149, 148, 148},
    {152, 152, 151, 151, 150, 150, 149, 149},
    {153, 153, 152, 152, 151, 151, 150, 150},
    {154, 154, 153, 153, 152, 152, 151, 151},
    {155, 155, 154, 154, 153, 153, 152, 152},
    {156, 156, 155, 155, 154, 154, 153, 153},   // Used for TELEPORTERS as well
    {157, 157, 156, 156, 155, 155, 154, 154},
    {158, 158, 157, 157, 156, 156, 155, 155},
    {159, 159, 158, 158, 157, 157, 156, 156},    
};

// [crispy] line colors for map overlay mode
static byte antialias_overlay[NUMALIAS][NUMLEVELS] = {
    {100,  99,  98,  98,  97,  97,  96,  96},   // WALLCOLORS
    {106, 105, 104, 103, 102, 101, 100,  99},   // FDWALLCOLORS
    { 75,  75,  74,  74,  73,  73,  72,  72},   // CDWALLCOLORS
    { 40,  39,  39,  38,  38,  37,  37,  36},   // MLDONTDRAW1
    { 43,  42,  41,  40,  39,  38,  37,  36},   // MLDONTDRAW2
    {143, 143, 142, 142, 141, 141, 140, 140},   // YELLOWKEY
    {223, 222, 221, 220, 219, 218, 217, 216},   // GREENKEY
    {198, 198, 197, 197, 196, 196, 195, 195},   // BLUEKEY
    {175, 175, 174, 174, 173, 173, 172, 172},   // SECRETCOLORS
    {206, 206, 206, 205, 205, 205, 204, 204},   // FSECRETCOLORS
    {182, 182, 181, 181, 180, 180, 179, 179},   // EXITS
    // IDDT extended colors
    {224, 223, 222, 221, 220, 219, 218, 217},   // IDDT_GREEN
    {142, 142, 141, 141, 140, 139, 138, 137},   // IDDT_YELLOW
    {150, 150, 149, 149, 148, 148, 147, 147},   // IDDT_RED
    {151, 151, 150, 150, 149, 149, 148, 148},
    {152, 152, 151, 151, 150, 150, 149, 149},
    {153, 153, 152, 152, 151, 151, 150, 150},
    {154, 154, 153, 153, 152, 152, 151, 151},
    {155, 155, 154, 154, 153, 153, 152, 152},
    {156, 156, 155, 155, 154, 154, 153, 153},   // Used for TELEPORTERS as well
    {157, 157, 156, 156, 155, 155, 154, 154},
    {158, 158, 157, 157, 156, 156, 155, 155},
    {159, 159, 158, 158, 157, 157, 156, 156},   
};

static byte (*antialias)[NUMALIAS][NUMLEVELS]; // [crispy]
static byte *maplump;           // pointer to the raw data for the automap background.

int am_followplayer = 1; // specifies whether to follow the player around
// [PN] Accumulated automap pan delta from mouse movement
static int mouse_pan_x = 0;
static int mouse_pan_y = 0;
// [PN] Keep sub-pixel remainder to avoid frame-rate dependent jitter.
static int64_t m_paninc_frac_x = 0;
static int64_t m_paninc_frac_y = 0;
static int64_t mouse_pan_frac_x = 0;
static int64_t mouse_pan_frac_y = 0;
// [PN] Sub-pixel accumulators (1/32 px), so slow motion isn't truncated away.
static int64_t mouse_pan_sub_x = 0;
static int64_t mouse_pan_sub_y = 0;

boolean automapactive = false;
static boolean stopped = true;

// [crispy/Woof!] automap rotate mode and square aspect ratio need these early on
#define ADJUST_ASPECT_RATIO (vid_aspect_ratio_correct == 1 && automap_square)
static void AM_rotate (int64_t *x, int64_t *y, angle_t a);
static void AM_transformPoint (mpoint_t *pt);
static mpoint_t mapcenter;
angle_t mapangle;
static boolean mini_use_static_mapangle = false;
static boolean mini_disable_edge_fade = false;
static boolean drawing_minimap = false;

// [PN] Column band owned by the current automap worker (whole view by default).
static R_TLS int am_band_x0, am_band_x1;

static void DrawWuLine(fline_t* fl, byte BaseColor);


// -----------------------------------------------------------------------------
// AM_Init
// [JN] Predefine some variables at program startup.
// -----------------------------------------------------------------------------

void AM_Init (void)
{
    char namebuf[9];

    for (int i = 0 ; i < 10 ; i++)
    {
        DEH_snprintf(namebuf, 9, "SMALLIN%d", i);
        marknums[i] = W_CacheLumpName(namebuf, PU_STATIC);
    }
    maplump = W_CacheLumpName(DEH_String("AUTOPAGE"), PU_STATIC);
}

// -----------------------------------------------------------------------------
// AM_activateNewScale
// Changes the map scale after zooming or translating.
// -----------------------------------------------------------------------------

static void AM_activateNewScale (void)
{
    m_x += m_w/2;
    m_y += m_h/2;
    m_w  = FTOM(f_w);
    m_h  = FTOM(f_h);
    m_x -= m_w/2;
    m_y -= m_h/2;
    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}

// -----------------------------------------------------------------------------
// AM_saveScaleAndLoc
// Saves the current center and zoom.
// Affects the variables that remember old scale and loc.
// -----------------------------------------------------------------------------

static void AM_saveScaleAndLoc (void)
{
    old_m_x = m_x;
    old_m_y = m_y;
    old_m_w = m_w;
    old_m_h = m_h;
}

// -----------------------------------------------------------------------------
// AM_restoreScaleAndLoc
// Restores the center and zoom from locally saved values.
// Affects global variables for location and scale.
// -----------------------------------------------------------------------------

static void AM_restoreScaleAndLoc (void)
{
    m_w = old_m_w;
    m_h = old_m_h;

    if (!am_followplayer)
    {
        m_x = old_m_x;
        m_y = old_m_y;
    }
    else 
    {
        m_x = (plr->mo->x >> FRACTOMAPBITS) - m_w/2;
        m_y = (plr->mo->y >> FRACTOMAPBITS) - m_h/2;
    }

    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;

    // Change the scaling multipliers
    scale_mtof = FixedDiv(f_w<<FRACBITS, m_w);
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
}

// -----------------------------------------------------------------------------
// AM_(Un)ArchiveScaleMtof
//  [PN] Saves/Restores zooming level for saved games.
// -----------------------------------------------------------------------------

static void AM_RestoreLoadedScaleMtof (void)
{
    if (!loaded_scale_mtof_pending)
    {
        return;
    }

    scale_mtof = loaded_scale_mtof;

    if (scale_mtof < min_scale_mtof)
    {
        scale_mtof = min_scale_mtof;
    }
    else if (scale_mtof > max_scale_mtof)
    {
        scale_mtof = max_scale_mtof;
    }

    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
}

void AM_ArchiveScaleMtof (fixed_t scale)
{
    scale_mtof = scale;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    loaded_scale_mtof = scale;
    loaded_scale_mtof_pending = true;

    // If automap is opened, recalculate map extents from restored scale.
    if (automapactive)
    {
        m_w = FTOM(f_w);
        m_h = FTOM(f_h);
        m_x2 = m_x + m_w;
        m_y2 = m_y + m_h;
    }
}

fixed_t AM_UnArchiveScaleMtof (void)
{
    return scale_mtof;
}

// -----------------------------------------------------------------------------
// AM_addMark
// Adds a marker at the current location.
// -----------------------------------------------------------------------------

static void AM_addMark (void)
{
    // [JN] killough 2/22/98: remove limit on automap marks
    if (markpointnum >= markpointnum_max)
    {
        markpoints = I_Realloc(markpoints,
                              (markpointnum_max = markpointnum_max ? 
                               markpointnum_max*2 : 16) * sizeof(*markpoints));
    }

    // [crispy] keep the map static in overlay mode if not following the player
    if (!am_followplayer)
    {
        markpoints[markpointnum].x = m_x + m_w/2;
        markpoints[markpointnum].y = m_y + m_h/2;
    }
    else
    {
        markpoints[markpointnum].x = plr->mo->x >> FRACTOMAPBITS;
        markpoints[markpointnum].y = plr->mo->y >> FRACTOMAPBITS;
    }
    markpointnum++;
}

// -----------------------------------------------------------------------------
// AM_findMinMaxBoundaries
// Determines bounding box of all vertices, 
// sets global variables controlling zoom range.
// -----------------------------------------------------------------------------

static void AM_findMinMaxBoundaries (void)
{
    int     i;
    fixed_t a, b;

    min_x = min_y =  INT_MAX;
    max_x = max_y = -INT_MAX;

    for (i = 0 ; i < numvertexes ; i++)
    {
        if (vertexes[i].x < min_x)
        {
            min_x = vertexes[i].x;
        }
        else if (vertexes[i].x > max_x)
        {
            max_x = vertexes[i].x;
        }

        if (vertexes[i].y < min_y)
        {
            min_y = vertexes[i].y;
        }
        else if (vertexes[i].y > max_y)
        {
            max_y = vertexes[i].y;
        }
    }

    // [crispy] cope with huge level dimensions which span the entire INT range
    max_w = (max_x >>= FRACTOMAPBITS) - (min_x >>= FRACTOMAPBITS);
    max_h = (max_y >>= FRACTOMAPBITS) - (min_y >>= FRACTOMAPBITS);

    a = FixedDiv(f_w<<FRACBITS, max_w);
    b = FixedDiv(f_h<<FRACBITS, max_h);

    min_scale_mtof = a < b ? a : b;
    max_scale_mtof = FixedDiv(f_h<<FRACBITS, 2*FRACUNIT);
}

// -----------------------------------------------------------------------------
// AM_changeWindowLoc
//  [PN] Moves the map window by the global variables m_paninc.x, m_paninc.y
// -----------------------------------------------------------------------------

static void AM_changeWindowLoc (void)
{
    static fixed_t prev_frac = 0;

    if (m_paninc.x || m_paninc.y)
        am_followplayer = 0;

    // Compute frame delta
    const fixed_t delta = (vid_uncapped_fps && realleveltime > oldleveltime)
                        ? (fractionaltic - prev_frac + FRACUNIT) & (FRACUNIT - 1)
                        : FRACUNIT;

    prev_frac = fractionaltic;

    // Compute movement delta with remainder carry for high-FPS stability.
    int64_t incx_acc = m_paninc.x * delta + m_paninc_frac_x;
    int64_t incy_acc = m_paninc.y * delta + m_paninc_frac_y;
    int64_t incx = incx_acc / FRACUNIT;
    int64_t incy = incy_acc / FRACUNIT;

    m_paninc_frac_x = incx_acc - incx * FRACUNIT;
    m_paninc_frac_y = incy_acc - incy * FRACUNIT;

    if (m_paninc.x == 0)
        m_paninc_frac_x = 0;
    if (m_paninc.y == 0)
        m_paninc_frac_y = 0;

    int64_t dx = incx;
    int64_t dy = incy;

    // Rotate movement vector if automap is rotated
    if (automap_rotate)
        AM_rotate(&dx, &dy, 0-mapangle);

    // Apply panning movement
    m_x += dx;
    m_y += dy;

    const int32_t half_w = m_w >> 1;
    const int32_t half_h = m_h >> 1;

    const int32_t center_x = m_x + half_w;
    const int32_t center_y = m_y + half_h;

    // Clamp to map bounds
    if (center_x > max_x) m_x = max_x - half_w;
    else if (center_x < min_x) m_x = min_x - half_w;

    if (center_y > max_y) m_y = max_y - half_h;
    else if (center_y < min_y) m_y = min_y - half_h;

    // Update extents
    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}

// -----------------------------------------------------------------------------
// AM_SetMapCenter
//  [PN] Centers automap view at world coordinates and clamps to map bounds.
// -----------------------------------------------------------------------------

void AM_SetMapCenter (fixed_t x, fixed_t y)
{
    const int64_t center_x = x >> FRACTOMAPBITS;
    const int64_t center_y = y >> FRACTOMAPBITS;
    const int64_t half_w = m_w >> 1;
    const int64_t half_h = m_h >> 1;

    m_x = center_x - half_w;
    m_y = center_y - half_h;

    if (center_x > max_x)
    {
        m_x = max_x - half_w;
    }
    else if (center_x < min_x)
    {
        m_x = min_x - half_w;
    }

    if (center_y > max_y)
    {
        m_y = max_y - half_h;
    }
    else if (center_y < min_y)
    {
        m_y = min_y - half_h;
    }

    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}

// -----------------------------------------------------------------------------
// AM_MousePanning
//  [PN] Moves the map window by using the mouse.
// -----------------------------------------------------------------------------

static void AM_MousePanning (void)
{
    static fixed_t prev_frac = 0;

    // Compute frame delta
    fixed_t delta = (vid_uncapped_fps && realleveltime > oldleveltime)
                  ? (fractionaltic - prev_frac + FRACUNIT) & (FRACUNIT - 1)
                  : FRACUNIT;

    prev_frac = fractionaltic;

    // Interpolated movement step with remainder carry, so very small frame
    // deltas at high FPS don't collapse to zero and cause jitter.
    int64_t step_x_acc = (int64_t) mouse_pan_x * delta + mouse_pan_frac_x;
    int64_t step_y_acc = (int64_t) mouse_pan_y * delta + mouse_pan_frac_y;
    int64_t step_x = step_x_acc / FRACUNIT;
    int64_t step_y = step_y_acc / FRACUNIT;

    mouse_pan_frac_x = step_x_acc - step_x * FRACUNIT;
    mouse_pan_frac_y = step_y_acc - step_y * FRACUNIT;

    // Save original unrotated values
    const int64_t original_x = step_x;
    const int64_t original_y = step_y;

    if (!(step_x | step_y))
        return;

    // [PN] In flipped-level mode the screen x axis is mirrored: invert the
    // horizontal screen-space movement first, then rotate.
    if (gp_flip_levels)
        step_x = -step_x;

    // [PN] Convert the screen-space step into map axes in rotate mode.
    // Rotating at full fixed precision and rounding to nearest: rotating
    // the tiny raw per-event deltas collapsed direction onto world axes
    // (the diagonal drift).
    if (automap_rotate)
    {
        int64_t fx = step_x << FRACBITS;
        int64_t fy = step_y << FRACBITS;

        AM_rotate(&fx, &fy, 0 - mapangle);

        step_x = (fx + FRACUNIT / 2) >> FRACBITS;
        step_y = (fy + FRACUNIT / 2) >> FRACBITS;
    }

    const int32_t center_x = m_x + (m_w >> 1) + FTOM(step_x);
    const int32_t center_y = m_y + (m_h >> 1) + FTOM(step_y);

    // Clamp to map bounds
    if (center_x > max_x) step_x -= MTOF(center_x - max_x);
    else if (center_x < min_x) step_x += MTOF(min_x - center_x);

    if (center_y > max_y) step_y -= MTOF(center_y - max_y);
    else if (center_y < min_y) step_y += MTOF(min_y - center_y);

    // Apply pan
    m_x += FTOM(step_x);
    m_y += FTOM(step_y);

    // Remove applied portion from accumulator
    mouse_pan_x -= original_x;
    mouse_pan_y -= original_y;

    // Drop residual sub-pixel carry once axis movement is fully consumed.
    if (mouse_pan_x == 0)
        mouse_pan_frac_x = 0;
    if (mouse_pan_y == 0)
        mouse_pan_frac_y = 0;

    // Update extents
    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}

// -----------------------------------------------------------------------------
// AM_initOverlayMode
// -----------------------------------------------------------------------------

void AM_initOverlayMode (void)
{
    // [crispy] pointer to antialiased tables for line drawing
    antialias = (automap_overlay || !automap_textured_bg) ? &antialias_overlay : &antialias_normal;
}

// -----------------------------------------------------------------------------
// AM_initVariables
// -----------------------------------------------------------------------------

void AM_initVariables (void)
{
    const thinker_t *think;
    const mobj_t *mo;

    automapactive = true;

    m_paninc.x = m_paninc.y = 0;
    m_paninc_frac_x = m_paninc_frac_y = 0;
    ftom_zoommul = FRACUNIT;
    mtof_zoommul = FRACUNIT;
    mousewheelzoom = false; // [crispy]
    mouse_pan_x = mouse_pan_y = 0;
    mouse_pan_sub_x = mouse_pan_sub_y = 0; // [PN]
    mouse_pan_frac_x = mouse_pan_frac_y = 0;

    m_w = FTOM(f_w);
    m_h = FTOM(f_h);

    // [JN] Find player to center.
    plr = &players[displayplayer];

    m_x = (plr->mo->x >> FRACTOMAPBITS) - m_w/2;
    m_y = (plr->mo->y >> FRACTOMAPBITS) - m_h/2;

    AM_Ticker();
    AM_changeWindowLoc();

    // for saving & restoring
    old_m_x = m_x;
    old_m_y = m_y;
    old_m_w = m_w;
    old_m_h = m_h;

    // [PN] Clear stale highlight state.
    AM_ResetTagHighlight();

    // load in the location of keys, if in baby mode

    memset(KeyPoints, 0, sizeof(vertex_t) * 3);
    if (gameskill == sk_baby)
    {
        for (think = thinkercap.next; think != &thinkercap;
             think = think->next)
        {
            if (think->function != P_MobjThinker)
            {                   //not a mobj
                continue;
            }
            mo = (mobj_t *) think;
            if (mo->type == MT_CKEY)
            {
                KeyPoints[0].x = mo->x;
                KeyPoints[0].y = mo->y;
            }
            else if (mo->type == MT_AKYY)
            {
                KeyPoints[1].x = mo->x;
                KeyPoints[1].y = mo->y;
            }
            else if (mo->type == MT_BKYY)
            {
                KeyPoints[2].x = mo->x;
                KeyPoints[2].y = mo->y;
            }
        }
    }

    AM_initOverlayMode();
}

// -----------------------------------------------------------------------------
// AM_ClearMarks
// -----------------------------------------------------------------------------

void AM_ClearMarks (void)
{
    markpointnum = 0;
}

// -----------------------------------------------------------------------------
// AM_LevelInit
// Should be called at the start of every level.
// Right now, i figure it out myself.
// -----------------------------------------------------------------------------

void AM_LevelInit (boolean reinit)
{
    static int f_h_old;

    f_x = f_y = 0;
    f_w = SCREENWIDTH;
    f_h = SCREENHEIGHT - SBARHEIGHT;

    AM_findMinMaxBoundaries();

    // [crispy] preserve map scale when re-initializing
    if (reinit && f_h_old)
    {
        scale_mtof = scale_mtof * f_h / f_h_old;
    }
    else
    {
        scale_mtof = FixedDiv(min_scale_mtof, (int) (0.7*FRACUNIT));
    }

    if (scale_mtof > max_scale_mtof)
    {
        scale_mtof = min_scale_mtof;
    }

    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);

    f_h_old = f_h;

    // [JN] If running Deathmatch mode, mark all automap lines as mapped
    // so they will appear initially. DM mode is not about map reveal.
    if (deathmatch)
    {
        for (int i = 0 ; i < numlines ; i++)
        {
            lines[i].flags |= ML_MAPPED;
        }
    }
}

// -----------------------------------------------------------------------------
// AM_Stop
// -----------------------------------------------------------------------------

void AM_Stop (void)
{
    automapactive = false;
    stopped = true;
}

// -----------------------------------------------------------------------------
// AM_Start
// -----------------------------------------------------------------------------

void AM_Start (void)
{
    static int lastlevel = -1, lastepisode = -1;

    if (!stopped)
    {
        AM_Stop();
    }

    stopped = false;

    if (gamestate != GS_LEVEL)
    {
        return;                 // don't show automap if we aren't in a game!
    }
    if (lastlevel != gamemap || lastepisode != gameepisode)
    {
        AM_LevelInit(false);
        lastlevel = gamemap;
        lastepisode = gameepisode;
    }
    AM_RestoreLoadedScaleMtof();
    loaded_scale_mtof_pending = false;

    AM_initVariables();
}

// -----------------------------------------------------------------------------
// AM_minOutWindowScale
// Set the window scale to the maximum size.
// -----------------------------------------------------------------------------

static void AM_minOutWindowScale (void)
{
    scale_mtof = min_scale_mtof;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    AM_activateNewScale();
}

// -----------------------------------------------------------------------------
// AM_maxOutWindowScale
// Set the window scale to the minimum size.
// -----------------------------------------------------------------------------

static void AM_maxOutWindowScale (void)
{
    scale_mtof = max_scale_mtof;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    AM_activateNewScale();
}

// -----------------------------------------------------------------------------
// Tag highlight connection functions.
//  [PN] Press: highlight sector under center; again: its closest linedef;
//  again: clear. Connectors link everything sharing the tag.
// -----------------------------------------------------------------------------

static void AM_ResetTagHighlight (void)
{
    free(highlight.connections);
    memset(&highlight, 0, sizeof (highlight));
}

static void AM_AddHighlightConnection (int ax, int ay, int bx, int by)
{
    if (highlight.connection_count >= highlight.connection_max)
    {
        hlconn_t *grown;
        const int new_max = highlight.connection_max ?
                            highlight.connection_max * 2 : 16;

        grown = realloc(highlight.connections, new_max * sizeof (*grown));

        if (grown == NULL)
        {
            return;   // out of memory: simply skip this connector
        }

        highlight.connections = grown;
        highlight.connection_max = new_max;
    }

    highlight.connections[highlight.connection_count].ax = ax;
    highlight.connections[highlight.connection_count].ay = ay;
    highlight.connections[highlight.connection_count].bx = bx;
    highlight.connections[highlight.connection_count].by = by;
    ++highlight.connection_count;
}

// [PN] Squared distance from point (px,py) to segment (x1,y1)-(x2,y2), map coords.
static double AM_DistPointToSeg2 (int64_t x1, int64_t y1,
                                  int64_t x2, int64_t y2,
                                  int64_t px, int64_t py)
{
    const double dx = (double)(x2 - x1);
    const double dy = (double)(y2 - y1);
    const double l2 = dx * dx + dy * dy;
    double cx, cy, ex, ey;

    if (l2 == 0.0)
    {
        ex = (double)(px - x1);
        ey = (double)(py - y1);
        return ex * ex + ey * ey;
    }

    double t = ((double)(px - x1) * dx + (double)(py - y1) * dy) / l2;

    if (t < 0.0)
    {
        t = 0.0;
    }
    else if (t > 1.0)
    {
        t = 1.0;
    }

    cx = (double)x1 + t * dx;
    cy = (double)y1 + t * dy;
    ex = (double)px - cx;
    ey = (double)py - cy;
    return ex * ex + ey * ey;
}

// [PN] Closest linedef of the sector to a map-coordinate point.
static line_t *const AM_ClosestLine (int64_t x, int64_t y, const sector_t *const sec)
{
    line_t *closest_line = NULL;
    double  closest_distance = 0.0;

    for (int i = 0; i < sec->linecount; ++i)
    {
        const line_t *line = sec->lines[i];
        const double dist = AM_DistPointToSeg2(line->v1->x >> FRACTOMAPBITS,
                                               line->v1->y >> FRACTOMAPBITS,
                                               line->v2->x >> FRACTOMAPBITS,
                                               line->v2->y >> FRACTOMAPBITS,
                                               x, y);

        if (!closest_line || dist < closest_distance)
        {
            closest_line = sec->lines[i];
            closest_distance = dist;
        }
    }

    return closest_line;
}

// [PN] Average of sector vertices (int64 accum), vertex fallback for concave.
static void AM_SectorCenter (fixed_t *x, fixed_t *y, sector_t *sec)
{
    int64_t sx = 0, sy = 0;

    *x = *y = 0;

    if (!sec->linecount)
    {
        return;
    }

    for (int i = 0; i < sec->linecount; ++i)
    {
        sx += sec->lines[i]->v1->x;
        sy += sec->lines[i]->v1->y;
    }

    sx /= sec->linecount;
    sy /= sec->linecount;

    if (R_PointInSubsector((fixed_t)sx, (fixed_t)sy)->sector != sec)
    {
        sx = sec->lines[0]->v1->x;
        sy = sec->lines[0]->v1->y;
    }

    *x = (fixed_t) sx;
    *y = (fixed_t) sy;
}

static void AM_LineCenter (fixed_t *x, fixed_t *y, line_t *line)
{
    // [PN] int64 intermediate so (v1 + v2) can't overflow fixed_t.
    *x = (fixed_t)(((int64_t)line->v1->x + line->v2->x) / 2);
    *y = (fixed_t)(((int64_t)line->v1->y + line->v2->y) / 2);
}

static void AM_HighlightByTag (void)
{
    static char hlmsg[80];
    const int64_t cx = m_x + (m_w >> 1);
    const int64_t cy = m_y + (m_h >> 1);
    const boolean repeat = (cx == highlight.cx && cy == highlight.cy);
    const fixed_t wx = (fixed_t)(cx << FRACTOMAPBITS);
    const fixed_t wy = (fixed_t)(cy << FRACTOMAPBITS);
    sector_t *sec;
    line_t *line;
    fixed_t ox = 0, oy = 0;
    int i;

    highlight.cx = cx;
    highlight.cy = cy;

    sec = R_PointInSubsector (wx, wy)->sector;

    if (!repeat || (!highlight.sec && !highlight.line))
    {
        highlight.sec = sec;
        highlight.line = NULL;
        highlight.tag = sec->tag;

        M_snprintf(hlmsg, sizeof (hlmsg), "HIGHLIGHT SECTOR %d, TAG %d",
                   (int)(sec - sectors), (int)sec->tag);
    }
    else if (highlight.sec && (line = AM_ClosestLine (cx, cy, highlight.sec)) != NULL)
    {
        highlight.sec = NULL;
        highlight.line = line;
        // [PN] CRL line_t has no action args: use the linedef's own tag.
        highlight.tag = line->tag;

        M_snprintf(hlmsg, sizeof (hlmsg), "HIGHLIGHT LINE %d, TAG %d",
                   (int)(line - lines), (int)line->tag);
    }
    else
    {
        highlight.sec = NULL;
        highlight.line = NULL;
        highlight.tag = 0;

        M_snprintf(hlmsg, sizeof (hlmsg), "HIGHLIGHT CLEARED");
    }

    CT_SetMessage (plr, hlmsg, false, NULL);

    // Rebuild the connector list for the new selection.
    free (highlight.connections);
    highlight.connections = NULL;
    highlight.connection_count = 0;
    highlight.connection_max = 0;

    if (highlight.tag)
    {
        if (highlight.line)
        {
            // line mode: link the line to every sector carrying the tag
            AM_LineCenter(&ox, &oy, highlight.line);

            for (i = 0; i < numsectors; i++)
            {
                fixed_t dx, dy;

                if (sectors[i].tag == highlight.tag)
                {
                    AM_SectorCenter(&dx, &dy, &sectors[i]);
                    AM_AddHighlightConnection(ox, oy, dx, dy);
                }
            }
        }
        else if (highlight.sec)
        {
            // sector mode: link the sector to every linedef carrying the tag
            AM_SectorCenter(&ox, &oy, highlight.sec);

            for (i = 0; i < numlines; i++)
            {
                fixed_t dx, dy;

                if (lines[i].tag == highlight.tag)
                {
                    AM_LineCenter(&dx, &dy, &lines[i]);
                    AM_AddHighlightConnection(ox, oy, dx, dy);
                }
            }
        }
    }
}

// -----------------------------------------------------------------------------
// AM_Responder
// Handle events (user inputs) in automap mode.
// -----------------------------------------------------------------------------

boolean AM_Responder (const event_t *ev)
{
    int         rc;
    static int  bigstate=0;
    static char buffer[20];
    static int  joy_wait = 0;
    int         key;

    key = ev->data1;

    // [JN] If run button is hold, pan/zoom Automap faster.    
    if (speedkeydown())
    {
        f_paninc = F_PANINC_FAST;
        f_paninc_zoom = F_PANINC_ZOOM_FAST;
        m_zoomin = M_ZOOMIN_FAST;
        m_zoomout = M_ZOOMOUT_FAST;
        m_zoomin_mouse = M2_ZOOMIN_FAST;
        m_zoomout_mouse = M2_ZOOMOUT_FAST;
    }
    else
    {
        f_paninc = F_PANINC_SLOW;
        f_paninc_zoom = F_PANINC_ZOOM_SLOW;
        m_zoomin = M_ZOOMIN_SLOW;
        m_zoomout = M_ZOOMOUT_SLOW;
        m_zoomin_mouse = M2_ZOOMIN_SLOW;
        m_zoomout_mouse = M2_ZOOMOUT_SLOW;
    }

    rc = false;

    if (ev->type == ev_joystick && joybautomap >= 0
    && (ev->data1 & (1 << joybautomap)) != 0 && joy_wait < I_GetTime())
    {
        joy_wait = I_GetTime() + 5;

        if (!automapactive)
        {
            AM_Start ();
            if (!automap_overlay)
            {
                // [JN] Redraw status bar background.
                SB_state = -1;
            }
        }
        else
        {
            bigstate = 0;
            AM_Stop ();
        }
    }

    if (!automapactive)
    {
        if (ev->type == ev_keydown && (key == key_map_toggle || key == key_map_toggle2)
         && gamestate == GS_LEVEL)
        {
            AM_Start ();
            if (!automap_overlay)
            {
                // [JN] Redraw status bar background.
                SB_state = -1;
            }
            rc = true;
        }
        if (ev->type == ev_keydown && (ev->data1 == key_map_mini || ev->data1 == key_map_mini2)
         && gamestate == GS_LEVEL)
        {
            automap_mini ^= 1;
            rc = true;
        }
    }
    // [crispy] zoom Automap with the mouse wheel
    // [JN] Mouse wheel "buttons" hardcoded.
    else if (ev->type == ev_mouse && !MenuActive && !askforquit)
    {
        if (/*mousebmapzoomout >= 0 &&*/ ev->data1 & (1 << 4 /*mousebmapzoomout*/))
        {
            mtof_zoommul = m_zoomout_mouse;
            ftom_zoommul = m_zoomin_mouse;
            curr_mtof_zoommul = mtof_zoommul;
            mousewheelzoom = true;
            rc = true;
        }
        else
        if (/*mousebmapzoomin >= 0 &&*/ ev->data1 & (1 << 3 /*mousebmapzoomin*/))
        {
            mtof_zoommul = m_zoomin_mouse;
            ftom_zoommul = m_zoomout_mouse;
            curr_mtof_zoommul = mtof_zoommul;
            mousewheelzoom = true;
            rc = true;
        }
        else // [PN] Move the map window by using the mouse
        if (!am_followplayer && automap_mouse_pan && (ev->data2 || ev->data3))
        {
            // [PN] Accumulate raw screen-space movement with a sub-pixel
            // carry: slow, smooth motion used to floor to 0 through the
            // per-event >> 5. Flip inversion and rotate-mode conversion
            // happen at consumption, in AM_MousePanning().
            mouse_pan_sub_x += (int64_t) ev->data2 * vid_resolution * mouse_x_sensitivity;
            mouse_pan_sub_y += (int64_t) ev->data3 * vid_resolution * mouse_y_sensitivity;

            const int pan_x = (int) (mouse_pan_sub_x >> 5);
            const int pan_y = (int) (mouse_pan_sub_y >> 5);

            mouse_pan_sub_x -= (int64_t) pan_x << 5;
            mouse_pan_sub_y -= (int64_t) pan_y << 5;

            mouse_pan_x += pan_x;
            mouse_pan_y += pan_y;

            rc = true;
        }
    }
    else if (ev->type == ev_keydown)
    {
        rc = true;

        if (key == key_map_east)          // pan right
        {
            if (!am_followplayer)
            {
                m_paninc.x = gp_flip_levels ?
                             -FTOM(f_paninc * vid_resolution) : FTOM(f_paninc * vid_resolution);
            }
            else
            {
                rc = false;
            }
        }
        else if (key == key_map_west)     // pan left
        {
            if (!am_followplayer)
            {
                m_paninc.x = gp_flip_levels ?
                             FTOM(f_paninc * vid_resolution) : -FTOM(f_paninc * vid_resolution);
            }
            else
            {
                rc = false;
            }
        }
        else if (key == key_map_north)    // pan up
        {
            if (!am_followplayer)
            {
                m_paninc.y = FTOM(f_paninc * vid_resolution);
            }
            else
            {
                rc = false;
            }
        }
        else if (key == key_map_south)    // pan down
        {
            if (!am_followplayer)
            {
                m_paninc.y = -FTOM(f_paninc * vid_resolution);
            }
            else
            {
                rc = false;
            }
        }
        else if (key == key_map_zoomout || key == key_map_zoomout2)  // zoom out
        {
            mtof_zoommul = m_zoomout;
            ftom_zoommul = m_zoomin;
            curr_mtof_zoommul = mtof_zoommul;
        }
        else if (key == key_map_zoomin || key == key_map_zoomin2)   // zoom in
        {
            mtof_zoommul = m_zoomin;
            ftom_zoommul = m_zoomout;
            curr_mtof_zoommul = mtof_zoommul;
        }
        else if (key == key_map_toggle || key == key_map_toggle2)   // toggle map (tab)
        {
            bigstate = 0;
            AM_Stop ();
        }
        else if (key == key_map_maxzoom || key == key_map_maxzoom2)
        {
            bigstate = !bigstate;

            if (bigstate)
            {
                AM_saveScaleAndLoc();
                AM_minOutWindowScale();
            }
            else
            {
                AM_restoreScaleAndLoc();
            }
        }
        else if (key == key_map_follow || key == key_map_follow2)
        {
            am_followplayer = !am_followplayer;

            CT_SetMessage(plr, DEH_String(am_followplayer ?
                          AMSTR_FOLLOWON : AMSTR_FOLLOWOFF), false, NULL);
        }
        else if (key == key_map_grid || key == key_map_grid2)
        {
            am_grid = !am_grid;

            CT_SetMessage(plr, DEH_String(am_grid ?
                          AMSTR_GRIDON : AMSTR_GRIDOFF), false, NULL);
        }
        else if (key == key_map_mark || key == key_map_mark2)
        {
            M_snprintf(buffer, sizeof(buffer), "%s %d",
                       DEH_String(AMSTR_MARKEDSPOT), markpointnum);
            CT_SetMessage(plr, buffer, false, NULL);
            AM_addMark();
        }
        else if ((key == key_map_clearmark || key == key_map_clearmark2) && markpointnum > 0)
        {
            // [JN] Clear all mark by holding "run" button and pressing "clear mark".
            if (speedkeydown())
            {
                AM_ClearMarks();
                CT_SetMessage(plr, DEH_String(AMSTR_MARKSCLEARED), false, NULL);
            }
            else
            {
                markpointnum--;
                M_snprintf(buffer, sizeof(buffer), "%s %d",
                        DEH_String(AMSTR_MARKCLEARED), markpointnum);
                CT_SetMessage(plr, buffer, false, NULL);
            }
        }
        else if (key == key_map_rotate || key == key_map_rotate2)
        {
            // [JN] Automap rotate mode.
            automap_rotate = !automap_rotate;
            CT_SetMessage(plr, DEH_String(automap_rotate ?
                          ID_AUTOMAPROTATE_ON : ID_AUTOMAPROTATE_OFF), false, NULL);
        }
        else if (key == key_map_overlay || key == key_map_overlay2)
        {
            // [JN] Automap overlay mode.
            automap_overlay = !automap_overlay;
            CT_SetMessage(plr, DEH_String(automap_overlay ? ID_AUTOMAPOVERLAY_ON :
                                                            ID_AUTOMAPOVERLAY_OFF), false, NULL);
            // [JN] Redraw status bar background.
            SB_state = -1;
            AM_initOverlayMode();
        }
        else if (key == key_map_mousepan || key == key_map_mousepan2)
        {
            // [PN] Mouse panning mode.
            automap_mouse_pan = !automap_mouse_pan;
            CT_SetMessage(plr, DEH_String(automap_mouse_pan ?
                          ID_AUTOMAPMOUSEPAN_ON : ID_AUTOMAPMOUSEPAN_OFF), false, NULL);

        }
        else if (key == key_map_highlight || key == key_map_highlight2)
        {
            // [PN] CRL - Sector/line tag highlight ("tag finder").
            AM_HighlightByTag();
        }
        else
        {
            rc = false;
        }
    }
    else if (ev->type == ev_keyup)
    {
        rc = false;

        if (key == key_map_east)
        {
            if (!am_followplayer)
            {
                m_paninc.x = 0;
            }
        }
        else if (key == key_map_west)
        {
            if (!am_followplayer)
            {
                m_paninc.x = 0;
            }
        }
        else if (key == key_map_north)
        {
            if (!am_followplayer)
            {
                m_paninc.y = 0;
            }
        }
        else if (key == key_map_south)
        {
            if (!am_followplayer)
            {
                m_paninc.y = 0;
            }
        }
        else if (key == key_map_zoomout || key == key_map_zoomin || key == key_map_zoomout2 || key == key_map_zoomin2)
        {
            mtof_zoommul = FRACUNIT;
            ftom_zoommul = FRACUNIT;
        }
    }

    return rc;
}

// -----------------------------------------------------------------------------
// AM_changeWindowScale
// Automap zooming.
// -----------------------------------------------------------------------------

static void AM_changeWindowScale (void)
{
    if (vid_uncapped_fps && realleveltime > oldleveltime)
    {
        float f_paninc_smooth = (float)f_paninc_zoom / (float)FRACUNIT * (float)fractionaltic;

        if (f_paninc_smooth < 0.01f)
        {
            f_paninc_smooth = 0.01f;
        }
    
        scale_mtof = prev_scale_mtof;

        if (curr_mtof_zoommul == m_zoomin)
        {
            mtof_zoommul = ((int) ((float)FRACUNIT * (1.00f + f_paninc_smooth / 200.0f)));
            ftom_zoommul = ((int) ((float)FRACUNIT / (1.00f + f_paninc_smooth / 200.0f)));
        }
        if (curr_mtof_zoommul == m_zoomout)
        {
            mtof_zoommul = ((int) ((float)FRACUNIT / (1.00f + f_paninc_smooth / 200.0f)));
            ftom_zoommul = ((int) ((float)FRACUNIT * (1.00f + f_paninc_smooth / 200.0f)));
        }
    }

    // Change the scaling multipliers
    scale_mtof = FixedMul(scale_mtof, mtof_zoommul);
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);

    // [crispy] reset after zooming with the mouse wheel
    if (mousewheelzoom)
    {
        mtof_zoommul = FRACUNIT;
        ftom_zoommul = FRACUNIT;
        mousewheelzoom = false;
    }

    if (scale_mtof < min_scale_mtof)
    {
        AM_minOutWindowScale();
    }
    else if (scale_mtof > max_scale_mtof)
    {
        AM_maxOutWindowScale();
    }
    else
    {
        AM_activateNewScale();
    }
}

// -----------------------------------------------------------------------------
// AM_doFollowPlayer
// Turn on follow mode - the map scrolls opposite to player motion.
// -----------------------------------------------------------------------------

static void AM_doFollowPlayer (void)
{
    // [PN] Follow the interpolated view directly. The old MTOF/FTOM round
    // trip re-quantised the centre to whole screen pixels on every frame,
    // and since that rounding shifts as the scale changes, the whole map
    // trembled by a pixel while zooming.
    m_x = (viewx >> FRACTOMAPBITS) - m_w/2;
    m_y = (viewy >> FRACTOMAPBITS) - m_h/2;

    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}

// -----------------------------------------------------------------------------
// AM_Ticker
// Updates automap states for each game tick, handling zoom, player arrow color
// pulsation, and IDDT mode animations.
// [PN] Optimized by reducing redundant conditions and consolidating
// color animations
// -----------------------------------------------------------------------------

void AM_Ticker (void)
{
    if (!automapactive)
    {
        return;
    }

    prev_scale_mtof = scale_mtof;

    // [JN/PN] Animate IDDT monster colors (inactive and active states):
    if (gametic & 1)
    {
        if (iddt_reds_direction)
        {
            // Darkening
            if (--iddt_reds == IDDT_REDS_MIN)
            {
                iddt_reds_direction = false;
            }
        }
        else
        {
            // Brightening
            if (++iddt_reds == IDDT_REDS_MAX)
            {
                iddt_reds_direction = true;
            }
        }
    }

    // [JN/PN] Pulse player arrow in Spectator mode:
    arrow_color += arrow_color_direction ? -1 : 1;
    if (arrow_color == ARROW_WHITE_MAX || arrow_color == ARROW_WHITE_MIN)
    {
        arrow_color_direction = !arrow_color_direction;
    }
}

// -----------------------------------------------------------------------------
// AM_drawBackground
//  [PN] Unified background drawing: smoothly scrolls with map movement when
//  automap_rotate is off, and freezes the offset when automap_rotate is on
//  to avoid visual jump of background drawing.
// -----------------------------------------------------------------------------

static void AM_drawBackground (void)
{
    if (automap_textured_bg)
    {
        pixel_t *restrict dest = I_VideoBuffer;
        const byte *restrict src = maplump;
        static int bg_xoffs = 0;
        static int bg_yoffs = 0;

        // [PN] Update background offsets only when automap_rotate is disabled
        if (!automap_rotate && automap_scroll_bg)
        {
            bg_xoffs = (MTOF(m_x) / 4) % MAPBGROUNDWIDTH;
            bg_yoffs = (MTOF(m_y) / 8) % MAPBGROUNDHEIGHT;
            if (bg_xoffs < 0) bg_xoffs += MAPBGROUNDWIDTH;
            if (bg_yoffs < 0) bg_yoffs += MAPBGROUNDHEIGHT;
        }

        for (int y = 0; y < SCREENHEIGHT - SBARHEIGHT; y++)
        {
            const int ysrc = (y + bg_yoffs) % MAPBGROUNDHEIGHT;
            const byte *restrict row = src + ysrc * MAPBGROUNDWIDTH;
            pixel_t *dst = dest + y;

            for (int x = 0; x < SCREENWIDTH; x++, dst += SCREENHEIGHT)
            {
                const int xsrc = (x + bg_xoffs) % MAPBGROUNDWIDTH;
                *dst = pal_color[row[xsrc]];
            }
        }
    }
    else
    {
        pixel_t *clear = I_VideoBuffer;

        for (int x = 0; x < f_w; x++, clear += SCREENHEIGHT)
        {
            memset(clear, 0, (size_t)f_h * sizeof(*I_VideoBuffer));
        }
    }
}

// -----------------------------------------------------------------------------
// AM_shadeBackground
//  [JN] Shade background in overlay mode.
// -----------------------------------------------------------------------------

static void AM_shadeBackground (void)
{
    const int shade = automap_shading;
    const int hgt = (dp_screen_size > 10)
                  ? SCREENHEIGHT
                  : SCREENHEIGHT - SBARHEIGHT;

    if (vid_truecolor)
    {
        for (int cx = 0; cx < SCREENWIDTH; cx++)
        {
            pixel_t *dest = I_VideoBuffer + (size_t)cx * SCREENHEIGHT;

            for (int i = 0; i < hgt; i++, dest++)
                *dest = I_BlendDark_32(*dest, I_ShadeFactor[shade]);
        }
    }
    else
    {
        for (int cx = 0; cx < SCREENWIDTH; cx++)
        {
            pixel_t *dest = I_VideoBuffer + (size_t)cx * SCREENHEIGHT;

            for (int i = 0; i < hgt; i++, dest++)
                *dest = I_BlendDark_8(*dest, I_ShadeFactor[shade]);
        }
    }
}

// -----------------------------------------------------------------------------
// AM_clipMline
// Automap clipping of lines.
//
// Based on Cohen-Sutherland clipping algorithm but with a slightly
// faster reject and precalculated slopes.  If the speed is needed,
// use a hash algorithm to handle  the common cases.
//
// [PN] Optimized by consolidating boundary checks, refining clip logic for
// edge cases, and improving readability in the clipping loop.
// -----------------------------------------------------------------------------

static boolean AM_clipMline (mline_t *ml, fline_t *fl)
{
    enum { LEFT = 1, RIGHT = 2, BOTTOM = 4, TOP = 8 };

    int outcode1 = 0, outcode2 = 0, outside;
    int dx, dy;
    fpoint_t tmp = { 0, 0 };

#define DOOUTCODE(oc, mx, my) \
    (oc) = 0; \
    if ((my) < f_y) (oc) |= TOP; \
    else if ((my) >= f_y + f_h) (oc) |= BOTTOM; \
    if ((mx) < f_x) (oc) |= LEFT; \
    else if ((mx) >= f_x + f_w) (oc) |= RIGHT;

    // [PN] Perform trivial rejects
    if (ml->a.y < m_y && ml->b.y < m_y) return false;
    if (ml->a.y > m_y2 && ml->b.y > m_y2) return false;
    if (ml->a.x < m_x && ml->b.x < m_x) return false;
    if (ml->a.x > m_x2 && ml->b.x > m_x2) return false;

    // [PN] Transform coordinates to frame-buffer
    fl->a.x = CXMTOF(ml->a.x);
    fl->a.y = CYMTOF(ml->a.y);
    fl->b.x = CXMTOF(ml->b.x);
    fl->b.y = CYMTOF(ml->b.y);

    DOOUTCODE(outcode1, fl->a.x, fl->a.y);
    DOOUTCODE(outcode2, fl->b.x, fl->b.y);

    // [PN] Check for full outside overlap
    if (outcode1 & outcode2) return false;

    // [PN] Clip loop
    while (outcode1 | outcode2)
    {
        outside = outcode1 ? outcode1 : outcode2;
        dx = fl->b.x - fl->a.x;
        dy = fl->b.y - fl->a.y;

        if (outside & TOP)
        {
            tmp.x = fl->a.x + (fixed_t)(((int64_t)dx * (f_y - fl->a.y)) / dy);
            tmp.y = f_y;
        }
        else if (outside & BOTTOM)
        {
            tmp.x = fl->a.x + (fixed_t)(((int64_t)dx * (f_y + f_h - 1 - fl->a.y)) / dy);
            tmp.y = f_y + f_h - 1;
        }
        else if (outside & RIGHT)
        {
            tmp.y = fl->a.y + (fixed_t)(((int64_t)dy * (f_x + f_w - 1 - fl->a.x)) / dx);
            tmp.x = f_x + f_w - 1;
        }
        else if (outside & LEFT)
        {
            tmp.y = fl->a.y + (fixed_t)(((int64_t)dy * (f_x - fl->a.x)) / dx);
            tmp.x = f_x;
        }

        if (outside == outcode1)
        {
            fl->a = tmp;
            DOOUTCODE(outcode1, fl->a.x, fl->a.y);
        }
        else
        {
            fl->b = tmp;
            DOOUTCODE(outcode2, fl->b.x, fl->b.y);
        }

        if (outcode1 & outcode2) return false;
    }

    return true;
}
#undef DOOUTCODE

// -----------------------------------------------------------------------------
// PUTDOT_THICK
// [PN] Draws a resolution-aware “thick” pixel (filled disc) at (x, y).
// - Thickness: user-defined (1x..6x) or auto (scales with resolution).
// - Edge fade: 0..6 steps based on proximity to screen borders.
//   In truecolor, applies alpha blending over the background (I_BlendOver with
//   preselected alpha levels). Integer math only — no floats.
// - Bounds safety: clamps the drawing bbox to [0..f_w-1] × [0..f_h-1].
// - Hot-path optimizations: cached frame buffer pointer and line color;
//   precomputed fw / (f_w-1) / (f_h-1); per-column flip index;
//   pointer walking per row; dx^2 hoisted out of the inner loop;
//   small LUT for fade→alpha.
// [JN] With support for "user-defined" (1x...6x) and "auto" thickness.
// -----------------------------------------------------------------------------

static inline void PUTDOT_THICK(int x, int y, byte *cc)
{
    const int thick_setting = drawing_minimap ? automap_mini_thick : automap_thick;

    // Thickness (auto==6 → depends on resolution)
    const int thickness = (thick_setting == 6) ? (vid_resolution >> 1) : thick_setting;

    // Clamp bbox once
    const int fwm1 = f_w - 1;
    const int fhm1 = f_h - 1;

    // Precompute valid bounding box to reduce per-pixel checks
    int minx = x - thickness; if (minx < 0)   minx = 0;
    int maxx = x + thickness; if (maxx > fwm1) maxx = fwm1;
    int miny = y - thickness; if (miny < 0)   miny = 0;
    int maxy = y + thickness; if (maxy > fhm1) maxy = fhm1;

    const int thick_sq = thickness * thickness;

    // Cache frequently used
    uint32_t *restrict fbuf = (uint32_t *)fb;
    const int stride = SCREENHEIGHT;
    const int fx = f_x;
    const int fy = f_y;
    const uint32_t fg = (uint32_t)pal_color[(int)*cc];

    // Fade→alpha lookup (0..6)
    static const unsigned char aLUT[7] = { 255, 220, 180, 160, 120, 80, 40 };

    for (int nx = minx; nx <= maxx; ++nx)
    {
        if ((unsigned int) (nx - am_band_x0) >= (unsigned int) (am_band_x1 - am_band_x0))
            continue;

        const int dx  = nx - x;
        const int dx2 = dx * dx;

        // fade_x for this column
        int fade_x = 0;
        if (!mini_disable_edge_fade)
        {
            if (nx < 32) fade_x = (32 - nx) >> 2;
            else if (nx > fwm1 - 32)
            {
                const int d = fwm1 - nx;
                if (d < 32) fade_x = (32 - d) >> 2;
            }
        }

        const int flipx = drawing_minimap
                        ? (gp_flip_levels ? (fx + (f_w - 1 - nx)) : (fx + nx))
                        : flipscreenwidth[fx + nx];
        uint32_t *pix = fbuf + flipx * stride + (fy + miny);

        for (int ny = miny; ny <= maxy; ++ny, pix++)
        {
            const int dy  = ny - y;
            const int d2  = dx2 + dy * dy;
            if (d2 > thick_sq) continue;

            int fade = 0;

            if (!mini_disable_edge_fade)
            {
                // fade_y for this row
                int fade_y = 0;
                if (ny < 32) fade_y = (32 - ny) >> 2;
                else if (ny > fhm1 - 32)
                {
                    const int d = fhm1 - ny;
                    if (d < 32) fade_y = (32 - d) >> 2;
                }

                fade = fade_x + fade_y;
                if (fade > 6) fade = 6;
            }

            unsigned char a = aLUT[fade];
            if (a == 255)
            {
                *pix = fg;                       // fast path: no blend
            }
            else
            {
                // [PN] No need to have 8-bit translucensy (I_BlendOver_8) here
                *pix = I_BlendOver_32(*pix, fg, a); // alpha blend with bg
            }
        }
    }
}

// -----------------------------------------------------------------------------
// PUTDOT_THICK_BLEND
// [PN] Draws a thick automap point like PUTDOT_THICK, but applies additional
// Wu alpha over the base line color while preserving edge fade behavior.
// -----------------------------------------------------------------------------

static inline void PUTDOT_THICK_BLEND(int x, int y, byte color, pixel_t fg, unsigned char alpha)
{
    const int thick_setting = drawing_minimap ? automap_mini_thick : automap_thick;

    if (alpha == 0)
    {
        return;
    }

    // Preserve original fast/visual path for fully opaque points.
    if (alpha == 255)
    {
        PUTDOT_THICK(x, y, &color);
        return;
    }

    // [PN] On bright textured automap background, make AA fade a bit stronger.
    unsigned int wu_alpha = alpha;
    if (!automap_overlay && automap_textured_bg)
    {
        wu_alpha = (wu_alpha * 200 + 127) >> 8;
        if (wu_alpha == 0)
        {
            return;
        }
    }

    // Thickness (auto==6 -> depends on resolution)
    const int thickness = (thick_setting == 6) ? (vid_resolution >> 1) : thick_setting;

    // Clamp bbox once
    const int fwm1 = f_w - 1;
    const int fhm1 = f_h - 1;
    int minx = x - thickness; if (minx < 0)    minx = 0;
    int maxx = x + thickness; if (maxx > fwm1) maxx = fwm1;
    int miny = y - thickness; if (miny < 0)    miny = 0;
    int maxy = y + thickness; if (maxy > fhm1) maxy = fhm1;

    const int thick_sq = thickness * thickness;

    uint32_t *restrict fbuf = (uint32_t *)fb;
    const int stride = SCREENHEIGHT;
    const int fx = f_x;
    const int fy = f_y;

    // Edge-fade alpha lookup (0..6)
    static const unsigned char aLUT[7] = { 255, 220, 180, 160, 120, 80, 40 };

    for (int nx = minx; nx <= maxx; ++nx)
    {
        if ((unsigned int) (nx - am_band_x0) >= (unsigned int) (am_band_x1 - am_band_x0))
            continue;

        const int dx  = nx - x;
        const int dx2 = dx * dx;

        int fade_x = 0;
        if (!mini_disable_edge_fade)
        {
            if (nx < 32) fade_x = (32 - nx) >> 2;
            else if (nx > fwm1 - 32)
            {
                const int d = fwm1 - nx;
                if (d < 32) fade_x = (32 - d) >> 2;
            }
        }

        const int flipx = drawing_minimap
                        ? (gp_flip_levels ? (fx + (f_w - 1 - nx)) : (fx + nx))
                        : flipscreenwidth[fx + nx];
        uint32_t *pix = fbuf + flipx * stride + (fy + miny);

        for (int ny = miny; ny <= maxy; ++ny, pix++)
        {
            const int dy = ny - y;
            if (dx2 + dy * dy > thick_sq) continue;

            unsigned int a = wu_alpha;

            if (!mini_disable_edge_fade)
            {
                int fade_y = 0;
                if (ny < 32) fade_y = (32 - ny) >> 2;
                else if (ny > fhm1 - 32)
                {
                    const int d = fhm1 - ny;
                    if (d < 32) fade_y = (32 - d) >> 2;
                }

                int fade = fade_x + fade_y;
                if (fade > 6) fade = 6;

                // Compose Wu alpha with edge-fade alpha.
                a = ((unsigned int)aLUT[fade] * wu_alpha + 255) >> 8;
            }

            *pix = (a == 255) ? fg : I_BlendOver_32(*pix, fg, (unsigned char)a);
        }
    }
}

// -----------------------------------------------------------------------------
// AM_drawFline
// Classic Bresenham w/ whatever optimizations needed for speed.
// [PN] Refactored to handle both antialiased and non-antialiased line drawing.
// -----------------------------------------------------------------------------

static void AM_drawFline(fline_t * fl, int color)
{
    int actual_color = 0;

    if (automap_smooth_hr)
    {
        // Use antialiasing if enabled
        switch (color)
        {
            case WALLCOLORS:    DrawWuLine(fl, (*antialias)[0][0]);  return;
            case FDWALLCOLORS:  DrawWuLine(fl, (*antialias)[1][0]);  return;
            case CDWALLCOLORS:  DrawWuLine(fl, (*antialias)[2][0]);  return;
            // [JN] Apply antialiasing for some extra lines as well:
            case MLDONTDRAW1:   DrawWuLine(fl, (*antialias)[3][0]);  return;
            case MLDONTDRAW2:   DrawWuLine(fl, (*antialias)[4][0]);  return;
            case YELLOWKEY:     DrawWuLine(fl, (*antialias)[5][0]);  return;
            case GREENKEY:      DrawWuLine(fl, (*antialias)[6][0]);  return;
            case BLUEKEY:       DrawWuLine(fl, (*antialias)[7][0]);  return;
            case SECRETCOLORS:  DrawWuLine(fl, (*antialias)[8][0]);  return;
            case FSECRETCOLORS: DrawWuLine(fl, (*antialias)[9][0]);  return;
            case EXITS:         DrawWuLine(fl, (*antialias)[10][0]); return;
            // IDDT extended colors:
            case IDDT_GREEN:    DrawWuLine(fl, (*antialias)[11][0]); return;
            case IDDT_YELLOW:   DrawWuLine(fl, (*antialias)[12][0]); return;
            case 150:           DrawWuLine(fl, (*antialias)[13][0]); return;
            case 151:           DrawWuLine(fl, (*antialias)[14][0]); return;
            case 152:           DrawWuLine(fl, (*antialias)[15][0]); return;
            case 153:           DrawWuLine(fl, (*antialias)[16][0]); return;
            case 154:           DrawWuLine(fl, (*antialias)[17][0]); return;
            case 155:           DrawWuLine(fl, (*antialias)[18][0]); return;
            case 156:           DrawWuLine(fl, (*antialias)[19][0]); return;  // Used for TELEPORTERS as well
            case 157:           DrawWuLine(fl, (*antialias)[20][0]); return;
            case 158:           DrawWuLine(fl, (*antialias)[21][0]); return;
            case 159:           DrawWuLine(fl, (*antialias)[22][0]); return;
            default: break;
        }
    }
    else
    {
        // No antialiasing: map colors
        switch (color)
        {
            case WALLCOLORS:    actual_color = automap_overlay ? 100 : 96;  break;
            case FDWALLCOLORS:  actual_color = automap_overlay ? 106 : 110; break;
            case CDWALLCOLORS:  actual_color = 75; break;
            default: actual_color = color; break;
        }
    }

    // Debugging: check bounds
    if (fl->a.x < 0 || fl->a.x >= f_w || fl->a.y < 0 || fl->a.y >= f_h
    ||  fl->b.x < 0 || fl->b.x >= f_w || fl->b.y < 0 || fl->b.y >= f_h)
    {
        return;
    }

    // Bresenham's line algorithm
    const int dx = fl->b.x - fl->a.x;
    const int ax = 2 * (dx < 0 ? -dx : dx);
    const int sx = dx < 0 ? -1 : 1;

    const int dy = fl->b.y - fl->a.y;
    const int ay = 2 * (dy < 0 ? -dy : dy);
    const int sy = dy < 0 ? -1 : 1;

    int x = fl->a.x;
    int y = fl->a.y;

    // Base for PUTDOT_THICK
    byte base = (byte)(automap_smooth_hr ? color : actual_color);

    if (ax > ay)
    {
        int d = ay - ax / 2;
        while (1)
        {
            PUTDOT_THICK(x, y, &base);
            if (x == fl->b.x)
                return;
            if (d >= 0)
            {
                y += sy;
                d -= ax;
            }
            x += sx;
            d += ay;
        }
    }
    else
    {
        int d = ax - ay / 2;
        while (1)
        {
            PUTDOT_THICK(x, y, &base);
            if (y == fl->b.y)
                return;
            if (d >= 0)
            {
                x += sx;
                d -= ay;
            }
            y += sy;
            d += ax;
        }
    }
}

// -----------------------------------------------------------------------------
// AM_drawFline_Thick
//  [PN] Trial thick smooth line: the segment is treated as a capsule (a disc
//  swept along the segment). Every screen column is filled with one span and
//  only the top/bottom boundary rows are alpha-blended, so each pixel is
//  written exactly once.
// -----------------------------------------------------------------------------

static void AM_drawFline_Thick (fline_t *fl, byte BaseColor)
{
    int x0 = fl->a.x, y0 = fl->a.y;
    int x1 = fl->b.x, y1 = fl->b.y;

    // [PN] Work left to right.
    if (x0 > x1)
    {
        int tmp = x0; x0 = x1; x1 = tmp;
        tmp = y0; y0 = y1; y1 = tmp;
    }

    const int thick_setting = drawing_minimap ? automap_mini_thick : automap_thick;
    int thickness = (thick_setting == 6) ? (vid_resolution >> 1) : thick_setting;

    if (thickness <= 0)
        return;

    const pixel_t fg = pal_color[(int) BaseColor];

    static const unsigned char fade_alpha[7] = {
        255, 220, 180, 160, 120, 80, 40
    };

    const int fwm1 = f_w - 1;
    const int fhm1 = f_h - 1;

    const double R  = (double) thickness;
    const double dx = (double) (x1 - x0);
    const double dy = (double) (y1 - y0);
    const double L2 = dx * dx + dy * dy;
    const double RL = R * sqrt(L2);
    const double invdx = (dx > 0.0) ? 1.0 / dx : 0.0;
    const double invdy = (dy != 0.0) ? 1.0 / dy : 0.0;

    int cx0 = x0 - thickness;
    int cx1 = x1 + thickness;

    if (cx0 < am_band_x0) cx0 = am_band_x0;
    if (cx1 >= am_band_x1) cx1 = am_band_x1 - 1;
    if (cx0 < 0) cx0 = 0;
    if (cx1 > fwm1) cx1 = fwm1;

    for (int x = cx0; x <= cx1; x++)
    {
        double lo = 1e9, hi = -1e9;

        if (dx == 0.0)
        {
            // Vertical segment: a single column with rounded caps.
            const double ex = (double) (x - x0);

            if (ex * ex <= R * R)
            {
                const double e = sqrt(R * R - ex * ex);
                const double ya = (y0 < y1 ? y0 : y1);
                const double yb = (y0 < y1 ? y1 : y0);

                lo = ya - e;
                hi = yb + e;
            }
        }
        else
        {
            // Round caps.
            double ex = (double) (x - x0);

            if (ex * ex <= R * R)
            {
                const double e = sqrt(R * R - ex * ex);

                lo = y0 - e;
                hi = y0 + e;
            }

            ex = (double) (x - x1);

            if (ex * ex <= R * R)
            {
                const double e = sqrt(R * R - ex * ex);

                if (y1 - e < lo) lo = y1 - e;
                if (y1 + e > hi) hi = y1 + e;
            }

            // Body: the strip around the segment, clipped to its length.
            if (x >= x0 && x <= x1)
            {
                const double fx = (double) (x - x0);
                const double yc = y0 + fx * dy * invdx;
                const double hh = RL * invdx;

                double blo = yc - hh;
                double bhi = yc + hh;

                if (dy != 0.0)
                {
                    const double ta = y0 - fx * dx * invdy;
                    const double tb = y0 + (L2 - fx * dx) * invdy;

                    if (dy > 0.0)
                    {
                        if (ta > blo) blo = ta;
                        if (tb < bhi) bhi = tb;
                    }
                    else
                    {
                        if (tb > blo) blo = tb;
                        if (ta < bhi) bhi = ta;
                    }
                }

                if (bhi > blo)
                {
                    if (blo < lo) lo = blo;
                    if (bhi > hi) hi = bhi;
                }
            }
        }

        if (hi <= lo)
            continue;

        int row0 = (int) ceil(lo - 0.5);
        int row1 = (int) floor(hi + 0.5);

        if (row0 < 0) row0 = 0;
        if (row1 > fhm1) row1 = fhm1;
        if (row0 > row1)
            continue;

        const int flipx = drawing_minimap
                        ? (gp_flip_levels ? (f_x + (f_w - 1 - x)) : (x + f_x))
                        : flipscreenwidth[f_x + x];
        pixel_t *pix = fb + flipx * SCREENHEIGHT + (f_y + row0);

        int fade_x = 0;
        if (!mini_disable_edge_fade)
        {
            if (x < 32) fade_x = (32 - x) >> 2;
            else if (x > fwm1 - 32)
            {
                const int d = fwm1 - x;
                if (d < 32) fade_x = (32 - d) >> 2;
            }
        }

        for (int y = row0; y <= row1; y++, pix++)
        {
            const double cov_top = ((double) y + 0.5 < hi) ? ((double) y + 0.5) : hi;
            const double cov_bot = ((double) y - 0.5 > lo) ? ((double) y - 0.5) : lo;
            const double cov = cov_top - cov_bot;

            if (cov <= 0.0)
                continue;

            int a = (int) (cov * 255.0 + 0.5);

            if (a <= 0)
                continue;

            // [PN] On bright textured automap background, make AA fade stronger.
            if (a < 255 && !automap_overlay && automap_textured_bg)
            {
                a = (a * 200 + 127) >> 8;
                if (a == 0)
                    continue;
            }

            if (!mini_disable_edge_fade)
            {
                int fade_y = 0;

                if (y < 32) fade_y = (32 - y) >> 2;
                else if (y > fhm1 - 32)
                {
                    const int d = fhm1 - y;
                    if (d < 32) fade_y = (32 - d) >> 2;
                }

                int fade = fade_x + fade_y;
                if (fade > 6) fade = 6;

                a = (fade_alpha[fade] * a + 255) >> 8;
            }

            if (a >= 255)
                *pix = fg;
            else if (a > 0)
                *pix = I_BlendOver_32(*pix, fg, (unsigned char) a);
        }
    }
}


// -----------------------------------------------------------------------------
// DrawWuLine
// [PN] Optimized and simplified DrawWuLine:
// - Combined common operations and removed redundant code to reduce duplication.
// - Simplified direction handling and error accumulation for better readability.
// - Maintained the original functionality while making the code more compact.
// -----------------------------------------------------------------------------

static void DrawWuLine (fline_t *fl, byte BaseColor)
{
    const int thick_setting = drawing_minimap ? automap_mini_thick : automap_thick;

    // [PN] Trial: thick smooth lines are drawn as capsules (see below).
    if (thick_setting)
    {
        AM_drawFline_Thick(fl, BaseColor);
        return;
    }

    int X0 = fl->a.x, Y0 = fl->a.y, X1 = fl->b.x, Y1 = fl->b.y;

    unsigned short IntensityShift, ErrorAdj, ErrorAcc;
    unsigned short ErrorAccTemp, Weighting, WeightingComplementMask;
    short DeltaX, DeltaY, Temp, XDir;
    const pixel_t fg = pal_color[(int) BaseColor];
    static const unsigned char aa_alpha[NUMLEVELS] = {
        255, 240, 224, 208, 192, 176, 160, 144
    };

    /* Make sure the line runs top to bottom */
    if (Y0 > Y1)
    {
        Temp = Y0; Y0 = Y1; Y1 = Temp;
        Temp = X0; X0 = X1; X1 = Temp;
    }

    /* Draw the initial pixel, which is always exactly intersected by
       the line and so needs no weighting */
    PUTDOT_THICK(X0, Y0, &BaseColor);

    DeltaX = X1 - X0;
    DeltaY = Y1 - Y0;
    XDir = (DeltaX >= 0) ? 1 : -1;
    DeltaX = (DeltaX >= 0) ? DeltaX : -DeltaX;

    /* Special-case horizontal, vertical, and diagonal lines, which
       require no weighting because they go right through the center of
       every pixel */
    if (DeltaY == 0)
    {
        /* Horizontal line */
        while (DeltaX--)
        {
            X0 += XDir;
            PUTDOT_THICK(X0, Y0, &BaseColor);
        }
        return;
    }
    if (DeltaX == 0)
    {
        /* Vertical line */
        while (DeltaY--)
        {
            Y0++;
            PUTDOT_THICK(X0, Y0, &BaseColor);
        }
        return;
    }
    if (DeltaX == DeltaY)
    {
        /* Diagonal line */
        while (DeltaY--)
        {
            X0 += XDir;
            Y0++;
            PUTDOT_THICK(X0, Y0, &BaseColor);
        }
        return;
    }

    /* General case */
    ErrorAcc = 0;
    IntensityShift = 16 - INTENSITYBITS;
    WeightingComplementMask = NUMLEVELS - 1;

    if (DeltaY > DeltaX)
    {
        /* Y-major line */
        ErrorAdj = ((unsigned int) DeltaX << 16) / (unsigned int) DeltaY;
        while (--DeltaY)
        {
            ErrorAccTemp = ErrorAcc;
            ErrorAcc += ErrorAdj;
            if (ErrorAcc <= ErrorAccTemp)
            {
                X0 += XDir;
            }
            Y0++;
            Weighting = ErrorAcc >> IntensityShift;
            PUTDOT_THICK_BLEND(X0, Y0, BaseColor, fg, aa_alpha[Weighting]);
            PUTDOT_THICK_BLEND(X0 + XDir, Y0, BaseColor, fg, aa_alpha[Weighting ^ WeightingComplementMask]);
        }
    }
    else
    {
        /* X-major line */
        ErrorAdj = ((unsigned int) DeltaY << 16) / (unsigned int) DeltaX;
        while (--DeltaX)
        {
            ErrorAccTemp = ErrorAcc;
            ErrorAcc += ErrorAdj;
            if (ErrorAcc <= ErrorAccTemp)
            {
                Y0++;
            }
            X0 += XDir;
            Weighting = ErrorAcc >> IntensityShift;
            PUTDOT_THICK_BLEND(X0, Y0, BaseColor, fg, aa_alpha[Weighting]);
            PUTDOT_THICK_BLEND(X0, Y0 + 1, BaseColor, fg, aa_alpha[Weighting ^ WeightingComplementMask]);
        }
    }

    /* Draw the final pixel */
    PUTDOT_THICK(X1, Y1, &BaseColor);
}

// -----------------------------------------------------------------------------
// Threaded wall drawing
//  [PN] Wall segments are clipped on the main thread and recorded; the screen
//  is then split into column bands, each drawn by one worker. A band only
//  touches its own columns, so the result matches the single-threaded one.
// -----------------------------------------------------------------------------

#define AM_MAX_BANDS 48
#define AM_BAND_WIDTH 128

typedef struct
{
    int x0, y0, x1, y1;
    int color;
} am_seg_t;

static am_seg_t *am_segs;
static int      am_segs_count;
static int      am_segs_cap;
static boolean  am_recording;

typedef struct
{
    int  x0, x1;        // local viewport columns [x0, x1)
    int *segs;
    int  count;
    int  cap;
} am_band_t;

static am_band_t am_bands[AM_MAX_BANDS];
static int       am_num_bands;
static int       am_band_order[AM_MAX_BANDS];

static void AM_drawWallBand (void *userdata, const int b0, const int b1)
{
    (void)userdata;

    for (int k = b0; k < b1; k++)
    {
        const am_band_t *const band = &am_bands[am_band_order[k]];

        am_band_x0 = band->x0;
        am_band_x1 = band->x1;

        for (int i = 0; i < band->count; i++)
        {
            const am_seg_t *const seg = &am_segs[band->segs[i]];
            fline_t fl;

            fl.a.x = seg->x0;
            fl.a.y = seg->y0;
            fl.b.x = seg->x1;
            fl.b.y = seg->y1;

            AM_drawFline(&fl, seg->color);
        }
    }
}

static void AM_bandAdd (const int band, const int seg)
{
    am_band_t *const b = &am_bands[band];

    if (b->count == b->cap)
    {
        b->cap = b->cap ? b->cap * 2 : 256;
        b->segs = I_Realloc(b->segs, (size_t)b->cap * sizeof(*b->segs));
    }

    b->segs[b->count++] = seg;
}

static void AM_drawRecordedWalls (void)
{
    int bw = AM_BAND_WIDTH;

    if (bw < (f_w + AM_MAX_BANDS - 1) / AM_MAX_BANDS)
        bw = (f_w + AM_MAX_BANDS - 1) / AM_MAX_BANDS;

    am_num_bands = (f_w + bw - 1) / bw;

    for (int b = 0; b < am_num_bands; b++)
    {
        am_bands[b].x0 = b * bw;
        am_bands[b].x1 = MIN(f_w, (b + 1) * bw);
        am_bands[b].count = 0;
    }

    for (int i = 0; i < am_segs_count; i++)
    {
        const am_seg_t *const seg = &am_segs[i];
        int b0 = (seg->x0 < seg->x1 ? seg->x0 : seg->x1) / bw;
        int b1 = (seg->x0 < seg->x1 ? seg->x1 : seg->x0) / bw;

        if (b0 < 0)
            b0 = 0;
        if (b1 >= am_num_bands)
            b1 = am_num_bands - 1;

        for (int b = b0; b <= b1; b++)
            AM_bandAdd(b, i);
    }

    // Heaviest bands first: keeps the tail short for the last worker.
    for (int b = 0; b < am_num_bands; b++)
        am_band_order[b] = b;

    for (int i = 1; i < am_num_bands; i++)
    {
        const int key = am_band_order[i];
        int j = i - 1;

        while (j >= 0 && am_bands[am_band_order[j]].count < am_bands[key].count)
        {
            am_band_order[j + 1] = am_band_order[j];
            j--;
        }

        am_band_order[j + 1] = key;
    }

    I_ThreadsRunRange(am_num_bands, 1, AM_drawWallBand, NULL);

    // The main thread may have taken a band; restore the full range.
    am_band_x0 = 0;
    am_band_x1 = f_w;
}


// -----------------------------------------------------------------------------
// AM_drawMline
// Clip lines, draw visible parts of lines.
// -----------------------------------------------------------------------------

static void AM_drawMline (mline_t *ml, int color)
{
    static fline_t fl;

    if (AM_clipMline(ml, &fl))
    {
        // [PN] Draw routine expects local viewport coordinates.
        if (f_x || f_y)
        {
            fl.a.x -= f_x;
            fl.a.y -= f_y;
            fl.b.x -= f_x;
            fl.b.y -= f_y;
        }

        if (am_recording)
        {
            if (am_segs_count == am_segs_cap)
            {
                am_segs_cap = am_segs_cap ? am_segs_cap * 2 : 4096;
                am_segs = I_Realloc(am_segs, (size_t)am_segs_cap * sizeof(*am_segs));
            }

            am_segs[am_segs_count].x0 = fl.a.x;
            am_segs[am_segs_count].y0 = fl.a.y;
            am_segs[am_segs_count].x1 = fl.b.x;
            am_segs[am_segs_count].y1 = fl.b.y;
            am_segs[am_segs_count].color = color;
            am_segs_count++;
            return;
        }

        // draws it on frame buffer using fb coords
        AM_drawFline(&fl, color);
    }
}

// -----------------------------------------------------------------------------
// AM_drawGrid
// Draws flat (floor/ceiling tile) aligned grid lines.
// [PN] Optimized by reducing redundant calculations, consolidating boundary 
// adjustments, and minimizing conditionals in the loop.
// -----------------------------------------------------------------------------

static void AM_drawGrid (void)
{
    int64_t x, y;
    int64_t start, end;
    const fixed_t gridsize = MAPBLOCKUNITS << MAPBITS;
    mline_t ml;
    // [PN] Precomputed for boundary adjustments
    const int half_w = m_w / 2;
    const int half_h = m_h / 2;
    const boolean rotate_or_aspect = automap_rotate || ADJUST_ASPECT_RATIO;
    const int x_pad = automap_rotate ? half_h : 0;
    const int y_pad = rotate_or_aspect ? half_w : 0;

    // Determine starting position for vertical lines
    start = m_x - x_pad;
    start -= (start - (bmaporgx >> FRACTOMAPBITS)) % gridsize;

    end = m_x + m_w + x_pad;

    // Draw vertical grid lines
    for (x = start; x < end; x += gridsize)
    {
        ml.a.x = x;
        ml.b.x = x;
        // [PN] Adjust for rotation or aspect
        ml.a.y = m_y - y_pad;
        ml.b.y = m_y + m_h + y_pad;
        
        AM_transformPoint(&ml.a);
        AM_transformPoint(&ml.b);
        AM_drawMline(&ml, GRIDCOLORS);
    }

    // Determine starting position for horizontal lines
    // [PN] Adjust for rotation or aspect
    start = m_y - y_pad;
    start -= (start - (bmaporgy >> FRACTOMAPBITS)) % gridsize;

    // [PN] Adjust end for rotation or aspect
    end = m_y + m_h + y_pad;

    // Draw horizontal grid lines
    for (y = start; y < end; y += gridsize)
    {
        ml.a.y = y;
        ml.b.y = y;
        // [PN] Adjust for rotation
        ml.a.x = m_x - x_pad;
        ml.b.x = m_x + m_w + x_pad;
        
        AM_transformPoint(&ml.a);
        AM_transformPoint(&ml.b);
        AM_drawMline(&ml, GRIDCOLORS);
    }
}

// -----------------------------------------------------------------------------
// AM_drawWalls
// Determines visible lines, draws them. 
// This is LineDef based, not LineSeg based.
// [PN] Refactored by using a local linedef alias to reduce repeated dereferences.
// -----------------------------------------------------------------------------

#define LINESECRETSECTOR_1S automap_secrets > 1 && line->frontsector->special == 9
#define LINESECRETSECTOR_2S automap_secrets > 1 && (line->frontsector->special == 9 || line->backsector->special == 9)
#define LINEFOUNDSECRETSECTOR_1S automap_secrets && line->frontsector->oldspecial == 9
#define LINEFOUNDSECRETSECTOR_2S automap_secrets && (line->frontsector->oldspecial == 9 || line->backsector->oldspecial == 9)

static void AM_drawWalls (void)
{
    static mline_t l;

    for (int i = 0 ; i < numlines ; i++)
    {
        line_t *line = &lines[i];

        // [PN] Skip lines that cannot be drawn before transforming them.
        if (!(ravmap_cheating || (line->flags & ML_MAPPED) || plr->powers[pw_allmap]))
            continue;

        l.a.x = line->v1->x >> FRACTOMAPBITS;
        l.a.y = line->v1->y >> FRACTOMAPBITS;
        l.b.x = line->v2->x >> FRACTOMAPBITS;
        l.b.y = line->v2->y >> FRACTOMAPBITS;
        AM_transformPoint(&l.a);
        AM_transformPoint(&l.b);

        if (ravmap_cheating || (line->flags & ML_MAPPED))
        {
            if ((line->flags & ML_DONTDRAW) && !ravmap_cheating)
                continue;
            if (!line->backsector)
            {
                // [JN] Colorize 1-sided exits with azure.
                if (line->special == 11 || line->special == 51)
                {
                    array_push(lines_1S, ((am_line_t){l, EXITS}));
                }
                // [JN] Mark secret sectors.
                else
                if (LINESECRETSECTOR_1S)
                {
                    array_push(lines_1S, ((am_line_t){l, SECRETCOLORS}));
                }
                else
                if (LINEFOUNDSECRETSECTOR_1S)
                {
                    array_push(lines_1S, ((am_line_t){l, FSECRETCOLORS}));
                }
                else
                {
                    array_push(lines_1S, ((am_line_t){l, WALLCOLORS}));
                }
            }
            else
            {
                if (line->flags & ML_SECRET)    // secret door
                {
                     // [plums] secret sectors still get colored when option is on
                    if (LINESECRETSECTOR_2S)
                        AM_drawMline(&l, SECRETCOLORS);
                    else
                    if (LINEFOUNDSECRETSECTOR_2S)
                        AM_drawMline(&l, FSECRETCOLORS);
                    else
                    if (ravmap_cheating)
                        AM_drawMline(&l, 0);
                    else
                        AM_drawMline(&l, WALLCOLORS);
                }
                else
                {
                // [plums] check only colored door types, to not interfere
                // with secret sector marking of types 28-31.
                if ((line->special > 25 && line->special < 29)
                ||  (line->special > 31 && line->special < 35))
                {
                    switch (line->special)
                    {
                        case 26:
                        case 32:
                            AM_drawMline(&l, BLUEKEY);
                            break;
                        case 27:
                        case 34:
                            AM_drawMline(&l, YELLOWKEY);
                            break;
                        case 28:
                        case 33:
                            AM_drawMline(&l, GREENKEY);
                            break;
                        default:
                            break;
                    }
                }
                // [JN] Colorize teleporters with red.
                else
                if (line->special == 39
                ||  line->special == 97)
                {
                    AM_drawMline(&l, TELEPORTERS);
                }
                // [JN] Colorize 2-sided exits with azure.
                // Switches can still be 2-sided.
                else
                if (line->special == 52 || line->special == 105
                ||  line->special == 11 || line->special == 51)
                {
                    AM_drawMline(&l, EXITS);
                }
                // [JN] Mark secret sectors.
                else if (LINESECRETSECTOR_2S)
                {
                    AM_drawMline(&l, SECRETCOLORS);
                }
                else if (LINEFOUNDSECRETSECTOR_2S)
                {
                    AM_drawMline(&l, FSECRETCOLORS);
                }
                else if (line->backsector->floorheight
                         != line->frontsector->floorheight)
                {
                    AM_drawMline(&l, FDWALLCOLORS);  // floor level change
                }
                else if (line->backsector->ceilingheight
                         != line->frontsector->ceilingheight)
                {
                    AM_drawMline(&l, CDWALLCOLORS);  // ceiling level change
                }
                else if (ravmap_cheating)
                {
                    AM_drawMline(&l, MLDONTDRAW1);
                }
                }
            }
        }
        else if (plr->powers[pw_allmap])
        {
            if (!(line->flags & ML_DONTDRAW))
            {
                AM_drawMline(&l, MLDONTDRAW2);
            }
        }
    }

    for (int i = 0; i < array_size(lines_1S); ++i)
    {
        AM_drawMline(&lines_1S[i].l, lines_1S[i].color);
    }
    array_clear(lines_1S);
}

// -----------------------------------------------------------------------------
// AM_rotate
// Rotation in 2D. Used to rotate player arrow line character.
// -----------------------------------------------------------------------------

static void AM_rotate (int64_t *x, int64_t *y, angle_t a)
{
    const angle_t fineangle = a >> ANGLETOFINESHIFT;
    const fixed_t sin = finesine[fineangle];
    const fixed_t cos = finecosine[fineangle];
    const int64_t oldx = *x;
    const int64_t oldy = *y;
    const int64_t tmpx = FixedMul(oldx, cos) - FixedMul(oldy, sin);

    *y = FixedMul(oldx, sin) + FixedMul(oldy, cos);
    *x = tmpx;
}

// -----------------------------------------------------------------------------
// AM_transformPoint
// [crispy] rotate point around map center
// adapted from prboom-plus/src/am_map.c:898-920
// [Woof!] Also, scale y coordinate of point for square aspect ratio
// [PN] Optimized by consolidating rotation calculations and simplifying logic.
// -----------------------------------------------------------------------------

static void AM_transformPoint (mpoint_t *pt)
{
    if (automap_rotate)
    {
        int64_t tmpx, tmpy;
        angle_t angle = ((!mini_use_static_mapangle
                       && (am_followplayer || !automap_overlay))
                       ? ANG90 - viewangle : mapangle) >> ANGLETOFINESHIFT;

        pt->x -= mapcenter.x;
        pt->y -= mapcenter.y;

        tmpx = FixedMul(pt->x, finecosine[angle]) - FixedMul(pt->y, finesine[angle]);
        tmpy = FixedMul(pt->x, finesine[angle]) + FixedMul(pt->y, finecosine[angle]);

        pt->x = tmpx + mapcenter.x;
        pt->y = tmpy + mapcenter.y;
    }

    // [PN] Adjust y-coordinate for aspect ratio if needed
    if (ADJUST_ASPECT_RATIO)
    {
        pt->y = mapcenter.y + (5 * (pt->y - mapcenter.y) / 6);
    }
}

// -----------------------------------------------------------------------------
// AM_drawLineCharacter
// Draws a vector graphic according to numerous parameters.
// [PN] Optimized by consolidating scaling, rotation, and translation logic
// for points a and b.
// -----------------------------------------------------------------------------

static void AM_drawLineCharacter (mline_t *lineguy, int lineguylines,
                                  fixed_t scale, angle_t angle, int color,
                                  fixed_t x, fixed_t y)
{
    int     i;
    mline_t l;

    if (automap_rotate)
    {
        angle += mapangle;
    }

    for (i = 0; i < lineguylines; i++)
    {
        // [PN] Copy and transform both points a and b
        l.a = lineguy[i].a;
        l.b = lineguy[i].b;

        // [PN] Apply scaling if specified
        if (scale)
        {
            l.a.x = FixedMul(scale, l.a.x);
            l.a.y = FixedMul(scale, l.a.y);
            l.b.x = FixedMul(scale, l.b.x);
            l.b.y = FixedMul(scale, l.b.y);
        }

        // [PN] Apply rotation if angle is specified
        if (angle)
        {
            AM_rotate(&l.a.x, &l.a.y, angle);
            AM_rotate(&l.b.x, &l.b.y, angle);
        }

        // [PN] Adjust aspect ratio if needed
        if (ADJUST_ASPECT_RATIO)
        {
            l.a.y = 5 * l.a.y / 6;
            l.b.y = 5 * l.b.y / 6;
        }

        // [PN] Translate points to final position
        l.a.x += x;
        l.a.y += y;
        l.b.x += x;
        l.b.y += y;

        // [PN] Draw the line segment
        AM_drawMline(&l, color);
    }
}

// -----------------------------------------------------------------------------
// AM_drawPlayers
// Draws the player arrow in single-player or all player arrows in netgame.
// [PN] Optimized by consolidating interpolation and transformation logic.
// -----------------------------------------------------------------------------

static void AM_drawPlayers (void)
{
    int i;
    mpoint_t  pt;
    player_t *p;
    static int their_colors[] = { PL_GREEN, PL_YELLOW, PL_RED, PL_BLUE };
    int color;
    angle_t smoothangle;

    if (!netgame)
    {
        // [JN] Smooth player arrow rotation.
        // Keep arrow static in Spectator + rotate mode.
        smoothangle = (crl_spectating && automap_rotate) ? plr->mo->angle :
                       automap_rotate ? plr->mo->angle : viewangle;

        // [JN] Interpolate player arrow.
        if (am_followplayer)
        {
            // [PN] Use the centre the map lines are drawn from. Taken from
            // viewx/viewy, the arrow is re-quantised through a newer scale
            // than am_AM_doFollowPlayer used, and twitches while zooming.
            pt.x = m_x + m_w/2;
            pt.y = m_y + m_h/2;
        }
        else
        {
            // [PN] Free-pan mode: the arrow is a plain map-space point. The
            // old MTOF/FTOM round-trip re-quantised it to the current scale
            // grid, and while zooming that rounding error swings by a pixel.
            pt.x = viewx >> FRACTOMAPBITS;
            pt.y = viewy >> FRACTOMAPBITS;
        }

        AM_transformPoint(&pt);
        AM_drawLineCharacter(player_arrow, NUMPLYRLINES, 0, smoothangle,
                             crl_spectating ? arrow_color : PL_WHITE, pt.x, pt.y);
        return;
    }

    // [PN] Draw arrows for all players in netgame
    for (i = 0 ; i < MAXPLAYERS ; i++)
    {
        p = &players[i];
        if ((deathmatch && !singledemo && p != plr) || !playeringame[i])
            continue;

        color = p->powers[pw_invisibility] ? 102 : their_colors[i % 4];

        // [JN] Interpolate other player arrows.
        if (vid_uncapped_fps && realleveltime > oldleveltime)
        {
            pt.x = LerpFixed(p->mo->oldx, p->mo->x) >> FRACTOMAPBITS;
            pt.y = LerpFixed(p->mo->oldy, p->mo->y) >> FRACTOMAPBITS;
        }
        else
        {
            pt.x = p->mo->x >> FRACTOMAPBITS;
            pt.y = p->mo->y >> FRACTOMAPBITS;
        }

        AM_transformPoint(&pt);
        smoothangle = automap_rotate ? p->mo->angle : LerpAngle(p->mo->oldangle, p->mo->angle);

        AM_drawLineCharacter(player_arrow, NUMPLYRLINES, 0,
                             smoothangle, color, pt.x, pt.y);
    }
}

// -----------------------------------------------------------------------------
// AM_drawThings
// Draws the things on the automap in double IDDT cheat mode.
// [PN] Refactored by consolidating iteration and color selection.
// -----------------------------------------------------------------------------

static void AM_drawThings (void)
{
    mpoint_t  pt;
    angle_t   actualangle;

    for (int i = 0 ; i < numsectors ; i++)
    {
        for (mobj_t *t = sectors[i].thinglist; t; t = t->snext)
        {
            // [JN] Use actual radius for things drawing.
            const fixed_t actualradius = t->radius >> FRACTOMAPBITS;
            int color;
                 
            // [crispy] do not draw an extra triangle for the player
            if (t == plr->mo)
            {
                continue;
            }

            // [JN] Interpolate things if possible.
            if (vid_uncapped_fps && realleveltime > oldleveltime)
            {
                pt.x = LerpFixed(t->oldx, t->x) >> FRACTOMAPBITS;
                pt.y = LerpFixed(t->oldy, t->y) >> FRACTOMAPBITS;
                actualangle = LerpAngle(t->oldangle, t->angle);
            }
            else
            {
                pt.x = t->x >> FRACTOMAPBITS;
                pt.y = t->y >> FRACTOMAPBITS;
                actualangle = t->angle;
            }

            // [JN] Keep things static in Spectator + rotate mode.
            if (crl_spectating && automap_rotate)
            {
                actualangle = t->angle - mapangle - viewangle + ANG90;
            }

            AM_transformPoint(&pt);

            color =
                // Monsters
                // [JN] CRL - ReMooD-inspired monsters coloring.
                t->flags & MF_COUNTKILL ? (t->health > 0 ? iddt_reds : 15) :
                // Explosive pod (does not have a MF_COUNTKILL flag)
                t->type == MT_POD ? IDDT_YELLOW :
                // Countable items
                t->flags & MF_COUNTITEM ? IDDT_GREEN :
                // Everything else
                IDDT_GRAY;

            AM_drawLineCharacter(thintriangle_guy, NUMTHINTRIANGLEGUYLINES,
                                 actualradius, actualangle,
                                 color,
                                 pt.x, pt.y);
        }
    }
}

// -----------------------------------------------------------------------------
// AM_drawSpectator
// [JN] Draws player as wtite triangle while in spectator mode.
// [PN] Optimized by consolidating conditions and minimizing redundant checks.
// -----------------------------------------------------------------------------

static void AM_drawSpectator (void)
{
    int       i;
    mpoint_t  pt;
    mobj_t   *t;
    angle_t   actualangle;

    for (i = 0 ; i < numsectors ; i++)
    {
        for (t = sectors[i].thinglist; t; t = t->snext)
        {
            // [JN] Interpolate things if possible.
            if (vid_uncapped_fps && realleveltime > oldleveltime)
            {
                pt.x = LerpFixed(t->oldx, t->x) >> FRACTOMAPBITS;
                pt.y = LerpFixed(t->oldy, t->y) >> FRACTOMAPBITS;
                actualangle = LerpAngle(t->oldangle, t->angle);
            }
            else
            {
                pt.x = t->x >> FRACTOMAPBITS;
                pt.y = t->y >> FRACTOMAPBITS;
                actualangle = t->angle;
            }

            // [JN] Keep things static in Spectator + rotate mode.
            if (crl_spectating && automap_rotate)
            {
                actualangle = t->angle - mapangle - viewangle + ANG90;
            }

            AM_transformPoint(&pt);

            // [crispy] do not draw an extra triangle for the player
            if (t == plr->mo)
            {
                AM_drawLineCharacter(thintriangle_guy, arrlen(thintriangle_guy),
                                     t->radius >> FRACTOMAPBITS, actualangle,
                                     arrow_color, pt.x, pt.y);
            }
        }
    }
}

// -----------------------------------------------------------------------------
// AM_drawMarks
// Draw the marked locations on the automap.
// [PN] Simplified boundary checks, eliminated redundant variables, and
// minimized conditional nesting for improved readability and performance.
// -----------------------------------------------------------------------------

#define MARK_W      (5)
#define MARK_FLIP_1 (1)

static void AM_drawMarks (void)
{
    int i, fx, fy, j, d;
    int fx_flip; // [crispy] support for marks drawing in flipped levels
    int mapx;
    mpoint_t pt;
    const int f_x_res = f_x / vid_resolution;
    const int f_y_res = f_y / vid_resolution;
    const int f_w_res = f_w / vid_resolution;
    const int f_h_res = f_h / vid_resolution;

    // [JN] killough 2/22/98: remove automap mark limit
    for ( i = 0 ; i < markpointnum ; i++)
    {
        if (markpoints[i].x == -1) 
            continue;

        // [crispy] center marks around player
        pt.x = markpoints[i].x;
        pt.y = markpoints[i].y;
        AM_transformPoint(&pt);
        mapx = CXMTOF(pt.x);

        // [PN] ASAN: Avoid out-of-bounds access in flipscreenwidth[]
        // when a mark is completely outside the automap view.
        if ((unsigned int) (mapx - f_x) >= (unsigned int) f_w)
        {
            continue;
        }

        fx = (mapx / vid_resolution) - 1;
        fy = (CYMTOF(pt.y) / vid_resolution) - 2;
        fx_flip = ((drawing_minimap
            ? (gp_flip_levels ? (f_x + (f_w - 1 - (mapx - f_x))) : mapx)
            : flipscreenwidth[mapx]) / vid_resolution) - 1;
        j = i;

        do
        {
            d = j % 10;

            // killough 2/22/98: less spacing for '1'
            if (d == 1)
            {
                fx += (MARK_FLIP_1);
            }

            if (fx >= f_x_res && fx <= f_x_res + f_w_res - 5
            &&  fy >= f_y_res && fy <= f_y_res + f_h_res - 6)
            {
                dp_translation = cr[CR_GREEN];
                V_DrawPatch(fx_flip - WIDESCREENDELTA, fy, marknums[d]);
                dp_translation = NULL;
            }

            // killough 2/22/98: 1 space backwards
            fx_flip -= MARK_W - (MARK_FLIP_1);

            j /= 10;
        } while (j > 0);
    }
}

// -----------------------------------------------------------------------------
// AM_drawkeys
// [PN] Simplified:
// - Replaced repeated code with a loop to handle all key points.
// - Used an array to store colors for each key, making the code more compact.
// -----------------------------------------------------------------------------

static void AM_drawkeys (void)
{
    mpoint_t pt;
    int i;
    const int colors[3] = { YELLOWKEY, GREENKEY, BLUEKEY };

    for (i = 0; i < 3; i++)
    {
        if (KeyPoints[i].x != 0 || KeyPoints[i].y != 0)
        {
            pt.x = KeyPoints[i].x >> FRACTOMAPBITS;
            pt.y = KeyPoints[i].y >> FRACTOMAPBITS;
            AM_transformPoint(&pt);
            AM_drawLineCharacter(keysquare, NUMKEYSQUARELINES, 0, 0, colors[i], pt.x, pt.y);
        }
    }
}

// -----------------------------------------------------------------------------
// AM_drawCrosshair
// -----------------------------------------------------------------------------

static void AM_drawCrosshair (void)
{
    // [JN] Draw the crosshair as a graphical patch to keep it unaffected by
    // map line thickness, following the logic of mark drawing. Coloring via
    // dp_translation is still needed to ensure it won't be affected much
    // by possible custom PLAYPAL palette and modified color index.
    //
    // Patch drawing coordinates are the center of the screen:
    // x: 159 = (ORIGWIDTH  / 2) - 1
    // y:  78 = (ORIGHEIGHT / 2) - 22

    static const byte am_xhair[] =
    {
        3,0,3,0,0,0,0,0,20,0,0,0,26,0,0,0,
        34,0,0,0,1,1,32,32,32,255,0,3,32,32,32,32,
        32,255,1,1,32,32,32,255
    };

    dp_translation = cr[CR_WHITE];
    V_DrawPatch(159, 78, (patch_t*)&am_xhair);
    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// AM_DrawHighlights
// [PN] Draw the tag-highlight connectors (self-contained: AM_CRLMLine above
// is commented out in heretic).
// -----------------------------------------------------------------------------

static void AM_DrawHighlights (void)
{
    for (int i = 0; i < highlight.connection_count; ++i)
    {
        const hlconn_t *const c = &highlight.connections[i];
        mline_t ml = { { c->ax >> FRACTOMAPBITS, c->ay >> FRACTOMAPBITS },
                       { c->bx >> FRACTOMAPBITS, c->by >> FRACTOMAPBITS } };

        if (automap_rotate)
        {
            AM_transformPoint(&ml.a);
            AM_transformPoint(&ml.b);
        }

        AM_drawMline(&ml, SECRETCOLORS);
    }
}

// -----------------------------------------------------------------------------
// AM_LevelNameDrawer
// -----------------------------------------------------------------------------

void AM_LevelNameDrawer (void)
{
    int numepisodes;

    if (gamemode == retail)
    {
        numepisodes = 5;
    }
    else
    {
        numepisodes = 3;
    }

    if (gameepisode <= numepisodes && gamemap < 10)
    {
        int x, y;

        // [JN] Move widgets slightly down when using a fullscreen status bar.
        if (dp_screen_size > 10 && (!automapactive || automap_overlay))
        {
            x = (widget_alignment ==  0) ? -WIDESCREENDELTA :     // left
                (widget_alignment ==  1) ? 20 :                   // status bar
                (dp_screen_size   >= 12) ? -WIDESCREENDELTA : 0;  // auto
            y = 159;
        }
        else
        {
            x = 20;
            y = 146;
        }

        const char *const level_name = LevelNames[(gameepisode - 1) * 9 + gamemap - 1];
        MN_DrTextA(DEH_String(level_name), x, y,
                   // [JN] Woof and DSDA widget color scheme using yellow map name.
                   widget_scheme > 2 ? cr[CR_YELLOW] : NULL);
    }
}

// -----------------------------------------------------------------------------
// AM_Drawer
// -----------------------------------------------------------------------------

void AM_Drawer (void)
{
    if (!automapactive)
    {
        return;
    }
    
    // [JN] Moved from AM_Ticker for drawing interpolation.
    if (am_followplayer)
    {
        AM_doFollowPlayer();
    }

    // Change the zoom if necessary.
    // [JN] Moved from AM_Ticker for zooming interpolation.
    if (ftom_zoommul != FRACUNIT)
    {
        AM_changeWindowScale();
    }

    // Change X and Y location.
    // [JN] Moved from AM_Ticker for panning interpolation.
    if (m_paninc.x || m_paninc.y)
    {
        AM_changeWindowLoc();
    }

    // [PN] Moves the map window by using the mouse.
    if (mouse_pan_x != 0 || mouse_pan_y != 0)
    {
        AM_MousePanning();
    }

    // [crispy/Woof!] required for AM_transformPoint()
    if (automap_rotate || ADJUST_ASPECT_RATIO)
    {
        mapcenter.x = m_x + m_w / 2;
        mapcenter.y = m_y + m_h / 2;
        // [crispy] keep the map static in overlay mode
        // if not following the player
        if (!(!am_followplayer && automap_overlay))
        {
            mapangle = ANG90 - plr->mo->angle;
        }
    }

    if (!automap_overlay)
    {
        AM_drawBackground();
    }

    if (automap_shading && automap_overlay)
    {
        AM_shadeBackground();
    }

    am_band_x0 = 0;
    am_band_x1 = f_w;

    if (I_ThreadsNumThreads() > 1)
    {
        // [PN] Grid and walls are recorded together and drawn in bands.
        am_segs_count = 0;
        am_recording = true;
        if (am_grid)
            AM_drawGrid();
        AM_drawWalls();
        am_recording = false;
        AM_drawRecordedWalls();
    }
    else
    {
        if (am_grid)
            AM_drawGrid();
        AM_drawWalls();
    }

    // [PN] Tag highlight connectors, below the player arrow.
    AM_DrawHighlights();

    AM_drawPlayers();

    if (ravmap_cheating == 2)
    {
        AM_drawThings();
    }

    // [JN] CRL - draw pulsing triangle for player in Spectator mode.
    if (crl_spectating)
    {
        AM_drawSpectator();
    }

    // [JN] Do not draw in following mode.
    if (!am_followplayer)
    {
        AM_drawCrosshair();
    }

    AM_drawMarks();

    if (gameskill == sk_baby)
    {
        AM_drawkeys();
    }

    // [JN] Draw level name only if Level Name widget is set to "automap".
    if (!widget_levelname)
    {
        AM_LevelNameDrawer();
    }
}

// -----------------------------------------------------------------------------
// AM_MiniDrawer
//  [PN] Draws the mini-automap inside a darkened HUD panel, with proper
//  clipping/scaling and automap-consistent behavior: discovered lines, grid,
//  things, marks, blinking doors, plus follow/rotation state.
// -----------------------------------------------------------------------------

void AM_MiniDrawer (void)
{
    static int mini_lastlevel = -1;
    static int mini_lastepisode = -1;

    // [JN] Variable mini-map sizes (size is set by the automap_mini_size variable):
    static const int mini_size_presets[][2] = {
        {48, 36},  // 1 - smallest
        {56, 44},  // 2 - smaller
        {64, 52},  // 3 - small
        {72, 60},  // 4 - medium
        {80, 68},  // 5 - big
        {88, 76},  // 6 - bigger
        {96, 84},  // 7 - biggest
    };
    const int mini_size_h = mini_size_presets[automap_mini_size - 1][0] * vid_resolution;
    const int mini_size_v = mini_size_presets[automap_mini_size - 1][1] * vid_resolution;

    // [PN] HUD-aware top margin.
    const boolean show_demo_timer =
        (demoplayback && (demo_timer == 1 || demo_timer == 3)) ||
        (demorecording && (demo_timer == 2 || demo_timer == 3));
    const int mini_margin = (10 + (vid_showfps ? 10 : 0) + (msg_local_time ? 10 : 0) + (show_demo_timer ? 10 : 0)) * vid_resolution;

    const int mini_x = MAX(0, SCREENWIDTH - mini_size_h);
    const int mini_y = mini_margin;
    const int mini_w = MIN(mini_size_h, SCREENWIDTH - mini_x);
    const int mini_h = MIN(mini_size_v, SCREENHEIGHT - mini_y);
    const int shade = automap_mini_shading;
    const int truecolor_blend = vid_truecolor;
    int saved_f_x, saved_f_y, saved_f_w, saved_f_h;
    int64_t saved_m_x, saved_m_y, saved_m_x2, saved_m_y2, saved_m_w, saved_m_h;
    mpoint_t saved_mapcenter;
    angle_t saved_mapangle;
    fixed_t saved_scale_mtof, saved_scale_ftom;
    boolean saved_automap_overlay;
    byte (*saved_antialias)[NUMALIAS][NUMLEVELS];
    boolean saved_mini_use_static_mapangle;
    boolean saved_mini_disable_edge_fade;
    boolean saved_drawing_minimap;
    const boolean freeze_mini_angle = (!am_followplayer && automap_rotate);

    if (mini_w <= 0 || mini_h <= 0)
    {
        return;
    }

    // [JN] Draw background. 0 is no background, 13 is solid black.
    if (shade > 0)
    {
        for (int y = 0; y < mini_h; ++y)
        {
            pixel_t *const dest = I_VideoBuffer + (mini_x * SCREENHEIGHT) + mini_y + y;

            for (int x = 0; x < mini_w; ++x)
            {
                dest[x * SCREENHEIGHT] = shade == 13 ? 0 :
                    truecolor_blend ? I_BlendDark_32(dest[x * SCREENHEIGHT], I_ShadeFactor[shade]) :
                                      I_BlendDark_8(dest[x * SCREENHEIGHT], I_ShadeFactor[shade]);
            }
        }
    }

    // [PN] Ensure per-level automap state is initialized even when loading
    // directly from a save (scale_ftom can already be restored there).
    if (mini_lastlevel != gamemap || mini_lastepisode != gameepisode
     || scale_ftom == 0 || scale_mtof == 0)
    {
        AM_LevelInit(false);
        AM_RestoreLoadedScaleMtof();
        mini_lastlevel = gamemap;
        mini_lastepisode = gameepisode;
    }

    saved_f_x = f_x;
    saved_f_y = f_y;
    saved_f_w = f_w;
    saved_f_h = f_h;
    saved_m_x = m_x;
    saved_m_y = m_y;
    saved_m_x2 = m_x2;
    saved_m_y2 = m_y2;
    saved_m_w = m_w;
    saved_m_h = m_h;
    saved_mapcenter = mapcenter;
    saved_mapangle = mapangle;
    saved_scale_mtof = scale_mtof;
    saved_scale_ftom = scale_ftom;
    saved_automap_overlay = automap_overlay;
    saved_antialias = antialias;
    saved_mini_use_static_mapangle = mini_use_static_mapangle;
    saved_mini_disable_edge_fade = mini_disable_edge_fade;
    saved_drawing_minimap = drawing_minimap;

    // [PN] Mini-map lines are always rendered using overlay-style colors.
    automap_overlay = 1;
    antialias = &antialias_overlay;
    mini_use_static_mapangle = freeze_mini_angle;
    mini_disable_edge_fade = true;
    drawing_minimap = true;

    f_x = mini_x;
    f_y = mini_y;
    f_w = mini_w;
    f_h = mini_h;
    plr = &players[displayplayer];

    // [PN] Optional independent mini-map zoom mode:
    // 0 = linked to main automap, 1 = force level-start default zoom.
    if (automap_mini_zoom == 1)
    {
        scale_mtof = FixedDiv(min_scale_mtof, (int) (0.7 * FRACUNIT));
        if (scale_mtof > max_scale_mtof)
        {
            scale_mtof = min_scale_mtof;
        }

        scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    }

    m_w = FTOM(f_w);
    m_h = FTOM(f_h);

    if (am_followplayer)
    {
        m_x = (viewx >> FRACTOMAPBITS) - m_w / 2;
        m_y = (viewy >> FRACTOMAPBITS) - m_h / 2;
    }
    else
    {
        // [PN] Keep mini-map centered on the last manual automap position.
        const int64_t center_x = saved_m_x + saved_m_w / 2;
        const int64_t center_y = saved_m_y + saved_m_h / 2;
        m_x = center_x - m_w / 2;
        m_y = center_y - m_h / 2;
    }

    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;

    if (automap_rotate || ADJUST_ASPECT_RATIO)
    {
        mapcenter.x = m_x + m_w / 2;
        mapcenter.y = m_y + m_h / 2;
        if (automap_rotate && !freeze_mini_angle)
        {
            mapangle = ANG90 - plr->mo->angle;
        }
    }

    if (am_grid)
    {
        AM_drawGrid();
    }

    AM_drawWalls();
    AM_drawPlayers();

    if (ravmap_cheating == 2)
    {
        AM_drawThings();
    }

    AM_drawMarks();
    drawing_minimap = saved_drawing_minimap;

    f_x = saved_f_x;
    f_y = saved_f_y;
    f_w = saved_f_w;
    f_h = saved_f_h;
    m_x = saved_m_x;
    m_y = saved_m_y;
    m_x2 = saved_m_x2;
    m_y2 = saved_m_y2;
    m_w = saved_m_w;
    m_h = saved_m_h;
    mapcenter = saved_mapcenter;
    mapangle = saved_mapangle;
    scale_mtof = saved_scale_mtof;
    scale_ftom = saved_scale_ftom;
    automap_overlay = saved_automap_overlay;
    antialias = saved_antialias;
    mini_use_static_mapangle = saved_mini_use_static_mapangle;
    mini_disable_edge_fade = saved_mini_disable_edge_fade;
}
