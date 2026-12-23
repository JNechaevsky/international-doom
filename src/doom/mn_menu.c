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
// DESCRIPTION:
//	DOOM selection menu, options, episode etc.
//	Sliders and icons. Kinda widget stuff.
//


#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>

#include "doomdef.h"
#include "doomkeys.h"
#include "dstrings.h"
#include "d_main.h"
#include "deh_main.h"
#include "gusconf.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_swap.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_config.h"
#include "m_controls.h"
#include "m_misc.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "r_local.h"
#include "g_game.h"
#include "g_rewind.h"
#include "m_argv.h"
#include "m_controls.h"
#include "s_sound.h"
#include "doomstat.h"
#include "sounds.h"
#include "mn_menu.h"
#include "p_local.h"
#include "ct_chat.h"
#include "v_diskicon.h"
#include "v_trans.h"
#include "am_map.h"
#include "st_bar.h"

#include "id_vars.h"
#include "id_func.h"


#define SKULLXOFF		-32
#define LINEHEIGHT       16


boolean menuactive;

// -1 = no quicksave slot picked!
static int quickSaveSlot;

 // 1 = message to be printed
static int messageToPrint;
// ...and here is the message string!
static const char *messageString;
// [JN] Certain messages needs background filling.
static boolean messageFillBG;

// message x & y
static int messageLastMenuActive;

// timed message = no input from user
static boolean messageNeedsInput;

static void (*messageRoutine)(int response);

static char *gammalvls[MAXGAMMA][2] =
{
    { GAMMALVL_050, "0.50" },
    { GAMMALVL_055, "0.55" },
    { GAMMALVL_060, "0.60" },
    { GAMMALVL_065, "0.65" },
    { GAMMALVL_070, "0.70" },
    { GAMMALVL_075, "0.75" },
    { GAMMALVL_080, "0.80" },
    { GAMMALVL_085, "0.85" },
    { GAMMALVL_090, "0.90" },
    { GAMMALVL_095, "0.95" },
    { GAMMALVL_OFF, "OFF"  },
    { GAMMALVL_110, "1.1"  },
    { GAMMALVL_120, "1.2"  },
    { GAMMALVL_130, "1.3"  },
    { GAMMALVL_140, "1.4"  },
    { GAMMALVL_150, "1.5"  },
    { GAMMALVL_160, "1.6"  },
    { GAMMALVL_170, "1.7"  },
    { GAMMALVL_180, "1.8"  },
    { GAMMALVL_190, "1.9"  },
    { GAMMALVL_200, "2.0"  },
    { GAMMALVL_210, "2.1"  },
    { GAMMALVL_220, "2.2"  },
    { GAMMALVL_230, "2.3"  },
    { GAMMALVL_240, "2.4"  },
    { GAMMALVL_250, "2.5"  },
    { GAMMALVL_260, "2.6"  },
    { GAMMALVL_270, "2.7"  },
    { GAMMALVL_280, "2.8"  },
    { GAMMALVL_290, "2.9"  },
    { GAMMALVL_300, "3.0"  },
    { GAMMALVL_320, "3.2"  },
    { GAMMALVL_340, "3.4"  },
    { GAMMALVL_360, "3.6"  },
    { GAMMALVL_380, "3.8"  },
    { GAMMALVL_400, "4.0"  },
    { GAMMALVL_420, "4.2"  },
    { GAMMALVL_440, "4.4"  },
    { GAMMALVL_460, "4.6"  },
    { GAMMALVL_480, "4.8"  },
    { GAMMALVL_500, "5.0"  },
};

// we are going to be entering a savegame string
static int saveStringEnter;              
static int saveSlot;	   // which slot to save in
static int saveCharIndex;  // which char we're editing
static boolean joypadSave = false; // was the save action initiated by joypad?

// old save description before edit
static char saveOldString[SAVESTRINGSIZE];  

// [FG] support up to 16 pages of savegames
int savepage = 0;
static const int savepage_max = 15;

static char savegamestrings[10][SAVESTRINGSIZE];
static byte savegamepreviews[10][V_SAVEPREVIEW_SIZE];
static boolean savegamepreview_present[10];

typedef struct
{
    byte skill;
    byte episode;
    byte map;
    int leveltime;
    boolean present;
} savegame_meta_t;

static savegame_meta_t savegame_meta[10];

const char *const DefSkillName[5] = { "TYTD", "HNTR", "HMP", "UV" , "NM" };

static char endstring[160];

// [PN] Save/Load preview area (original 320x200 coordinate space).
#define SAVE_PREVIEW_X 234
#define SAVE_PREVIEW_Y 26


//
// MENU TYPEDEFS
//

// [PN] Numeric value description for M_INPT menu items.
// Note: the item's routine must treat choice -1 as "value was typed in",
// i.e. clamp/normalize *value and apply side effects without toggling anything.
typedef struct
{
    int *value;          // Variable edited by the text input.
    int  min;            // Lowest accepted value.
    int  max;            // Highest accepted value.
    const int *enabled;  // Optional: editing needs this to be non-zero.
} menu_input_t;

typedef struct
{
    // 0 = no cursor here, 1 = ok, 2 = arrows ok
    short	status;

    // [JN] Menu item timer for glowing effect.
    short   tics;
    
    char	name[32];
    
    // choice = menu item #.
    // if status = 2,
    //   choice=0:leftarrow,1:rightarrow
    void	(*routine)(int choice);
    
    // hotkey in menu
    char	alphaKey;			

    // [PN] Numeric input description, used by M_INPT items only.
    const menu_input_t *input;
} menuitem_t;

typedef struct menu_s
{
    short		numitems;	// # of menu items ([PN] Automatic count via ITEMCOUNT() macro below)
    struct menu_s*	prevMenu;	// previous menu
    menuitem_t*		menuitems;	// menu items
    void		(*routine)(void);	// draw routine
    short		x;
    short		y;		// x,y of menu
    short		lastOn;		// last item user was on in menu
    boolean		smallFont;	// [JN] Menu is using small font
    boolean		ScrollAR;	// [JN] Menu can be scrolled by arrow keys
    boolean		ScrollPG;	// [JN] Menu can be scrolled by PGUP/PGDN keys
} menu_t;

#define ITEMCOUNT(items) (sizeof(items) / sizeof((items)[0]))

// [JN] For currentMenu->menuitems[itemOn].statuses:
#define STS_SKIP -1
#define STS_NONE  0
#define STS_SWTC  1
#define STS_MUL1  2
#define STS_MUL2  3
#define STS_SLDR  4
#define STS_INPT  5

// [JN] Macro definitions for first two items of menuitem_t.
// Trailing zero initializes "tics" field.
#define M_SKIP    STS_SKIP,0  // Skippable, cursor can't get here.
#define M_SWTC    STS_SWTC,0  // On/off type or entering function.
#define M_MUL1    STS_MUL1,0  // Multichoice function: increase by wheel up, decrease by wheel down
#define M_MUL2    STS_MUL2,0  // Multichoice function: decrease by wheel up, increase by wheel down
#define M_SLDR    STS_SLDR,0  // Slider line.
#define M_INPT    STS_INPT,0  // Numeric value: wheel/arrows step, Enter/click types.

// [JN] Small cursor timer for glowing effect.
static short   cursor_tics = 0;
static boolean cursor_direction = false;

static short itemOn;            // menu item skull is on (-1 = no selection)
static short skullAnimCounter;  // skull animation counter
static short whichSkull;        // which skull to draw

// graphic name of skulls
// warning: initializer-string for array of chars is too long
static char *skullName[2] = {"M_SKULL1","M_SKULL2"};

// current menudef
static menu_t *currentMenu;

// [PN] Numeric text input state for M_INPT menu items.
static boolean numInputEnter;             // Editing is in progress.
static int     numInputItem = -1;         // Item being edited.
static int     numInputLength;            // Number of typed digits.
static int     numInputMaxLength;         // Digit limit, from menu_input_t::max.
static char    numInputString[16];        // Typed digits.
static const menu_input_t *numInputDesc;  // Value and limits of the edited item.

static const menu_input_t M_ID_LimitFPS_Input = { &vid_fpslimit, 0, 500, &vid_uncapped_fps };
static const menu_input_t M_ID_MenuBgShading_Input = { &dp_menu_shading, 0, 12, NULL };
static const menu_input_t M_ID_SFXChannels_Input = { &snd_channels, 1, 16, NULL };
static const menu_input_t M_ID_Controls_Acceleration_Input = { &mouse_xy_acceleration, 0, 100, NULL };
static const menu_input_t M_ID_Controls_StrafeDivisor_Input = { &mouse_strafe_divisor, 1, 255, NULL };
static const menu_input_t M_ID_Automap_Shading_Input = { &automap_shading, 0, 12, NULL };
static const menu_input_t M_ID_FOV_Input = { &vid_fov, 45, 150, NULL };
static const menu_input_t M_ID_Automap_MiniShading_Input = { &automap_mini_shading, 0, 13, NULL };
static const menu_input_t M_ID_Misc_RewindInterwal_Input = { &rewind_interval, 1, 600, NULL };
static const menu_input_t M_ID_Misc_RewindDepth_Input = { &rewind_depth, 10, 600, NULL };
static const menu_input_t M_ID_Misc_RewindTimeout_Input = { &rewind_timeout, 0, 25, NULL };
static const menu_input_t M_ID_Misc_ShotSetup_PNG_Input = { &screenshots_png_compression, 0, 10, NULL };
static const menu_input_t M_ID_Misc_ShotSetup_JPG_Input = { &screenshots_jpg_quality, 1, 100, NULL };

static int level_episode_enabled;
static const menu_input_t M_ID_LevelEpisode_Input = { &level_select[1], 1, 5, &level_episode_enabled };
static const menu_input_t M_ID_LevelMap_Input = { &level_select[2], 1, 32, NULL };
static const menu_input_t M_ID_LevelHealth_Input = { &level_select[3], 1, 200, NULL };
static const menu_input_t M_ID_LevelArmor_Input = { &level_select[4], 0, 200, NULL };
static const menu_input_t M_ID_LevelArmorType_Input = { &level_select[5], 1, 2, NULL };
static const menu_input_t M_ID_LevelBullets_Input = { &level_select[14], 0, 400, NULL };
static const menu_input_t M_ID_LevelShells_Input = { &level_select[15], 0, 100, NULL };
static const menu_input_t M_ID_LevelRockets_Input = { &level_select[16], 0, 100, NULL };
static const menu_input_t M_ID_LevelCells_Input = { &level_select[17], 0, 600, NULL };

// =============================================================================
// PROTOTYPES
// =============================================================================

static void M_NewGame(int choice);
static void M_Episode(int choice);
static void M_ChooseSkill(int choice);
static void M_LoadGame(int choice);
static void M_SaveGame(int choice);
static void M_EndGame(int choice);
static void M_ReadThis(int choice);
static void M_ReadThis2(int choice);
static void M_QuitDOOM(int choice);

static void M_Choose_ID_Main (int choice);
static menu_t ID_Def_Main;

static void M_ChangeMessages(int choice);
static void M_SfxVol(int choice);
static void M_MusicVol(int choice);
static void M_ChangeDetail(int choice);
static void M_SizeDisplay(int choice);

static void M_FinishReadThis(int choice);
static void M_LoadSelect(int choice);
static void M_SaveSelect(int choice);
static void M_ReadSaveStrings(void);
static void M_QuickSave(void);
static void M_QuickLoad(void);

static void M_DrawMainMenu(void);
static void M_DrawReadThis1(void);
static void M_DrawReadThis2(void);
static void M_DrawNewGame(void);
static void M_DrawEpisode(void);
static void M_DrawSound(void);
static void M_DrawLoad(void);
static void M_DrawSave(void);
static void M_DrawSavePreview(void);
static void M_DrawSavePreviewBorder(int x, int y, int w, int h);

static void M_DrawSaveLoadBorder(int x,int y);
static void M_SetupNextMenu(menu_t *menudef);
static void M_DrawThermo(int x,int y,int thermWidth,int thermDot,int itemPos);
static void M_DrawThermoFine(int x,int y,int thermWidth,int thermDot,int step,int itemPos);
static int  M_StringHeight(const char *string);
static void M_StartMessage(const char *string, void (*routine)(int), boolean input);
static void M_ClearMenus (void);

inline static void M_ID_MenuMouseControl (void);
inline static void M_ID_HandleSliderMouseControl (int x, int y, int width, void *value, boolean is_float, float min, float max);

// [PN] Numeric text input for M_INPT menu items.
static void M_StartNumericInput (const int itemNum);
static void M_StopNumericInput (void);
static void M_DrawNumericItem (const int itemNum, const int y, const char *value,
                               byte *table1, byte *table2);

// =============================================================================
// DOOM MENU
// =============================================================================

enum
{
    newgame = 0,
    options,
    loadgame,
    savegame,
    readthis,
    quitdoom,
    main_end
} main_e;

static menuitem_t MainMenu[]=
{
    { M_SWTC, "M_NGAME",   M_NewGame,        'n' },
    { M_SWTC, "M_OPTION",  M_Choose_ID_Main, 'o' },
    { M_SWTC, "M_LOADG",   M_LoadGame,       'l' },
    { M_SWTC, "M_SAVEG",   M_SaveGame,       's' },
    // Another hickup with Special edition.
    { M_SWTC, "M_RDTHIS",  M_ReadThis,       'r' },
    { M_SWTC, "M_QUITG",   M_QuitDOOM,       'q' }
};

static menu_t MainDef =
{
    ITEMCOUNT(MainMenu),
    NULL,
    MainMenu,
    M_DrawMainMenu,
    97,64,
    0,
    false, false, false,
};

//
// EPISODE SELECT
//

enum
{
    ep1,
    ep2,
    ep3,
    ep4,
    ep5, // [crispy] Sigil
    ep6, // [crispy] Sigil II
    ep_end
} episodes_e;

static menuitem_t EpisodeMenu[]=
{
    { M_SWTC, "M_EPI1",  M_Episode,  'k' },
    { M_SWTC, "M_EPI2",  M_Episode,  't' },
    { M_SWTC, "M_EPI3",  M_Episode,  'i' },
    { M_SWTC, "M_EPI4",  M_Episode,  't' },
    { M_SWTC, "M_EPI5",  M_Episode,  's' }, // [crispy] Sigil
    { M_SWTC, "M_EPI6",  M_Episode,  's' }, // [crispy] Sigil II
};

// [crispy] have Sigil II but not Sigil
static menuitem_t EpisodeMenuSII[]=
{
    { M_SWTC, "M_EPI1", M_Episode, 'k' },
    { M_SWTC, "M_EPI2", M_Episode, 't' },
    { M_SWTC, "M_EPI3", M_Episode, 'i' },
    { M_SWTC, "M_EPI4", M_Episode, 't' }, 
    { M_SWTC, "M_EPI6", M_Episode, 's' },  // [crispy] Sigil II
};

static menu_t EpiDef =
{
    ep_end,         // # of menu items
    &MainDef,       // previous menu
    EpisodeMenu,    // menuitem_t ->
    M_DrawEpisode,  // drawing routine ->
    48,63,          // x,y
    ep1,            // lastOn
    false, false, false,
};

//
// NEW GAME
//

enum
{
    killthings,
    toorough,
    hurtme,
    violence,
    nightmare,
    newg_end
} newgame_e;

static menuitem_t NewGameMenu[]=
{
    { M_SWTC, "M_JKILL",  M_ChooseSkill,  'i' },
    { M_SWTC, "M_ROUGH",  M_ChooseSkill,  'h' },
    { M_SWTC, "M_HURT",   M_ChooseSkill,  'h' },
    { M_SWTC, "M_ULTRA",  M_ChooseSkill,  'u' },
    { M_SWTC, "M_NMARE",  M_ChooseSkill,  'n' }
};

static menu_t NewDef =
{
    ITEMCOUNT(NewGameMenu),       // # of menu items
    &EpiDef,        // previous menu
    NewGameMenu,    // menuitem_t ->
    M_DrawNewGame,  // drawing routine ->
    48,63,          // x,y
    hurtme,         // lastOn
    false, false, false,
};

//
// Read This! MENU 1 & 2
//

enum
{
    rdthsempty1,
    read1_end
} read_e;

static menuitem_t ReadMenu1[] =
{
    { M_SWTC, "",  M_ReadThis2,  0 }
};

static menu_t ReadDef1 =
{
    ITEMCOUNT(ReadMenu1),
    &MainDef,
    ReadMenu1,
    M_DrawReadThis1,
    280,185,
    0,
    false, false, false,
};

static menuitem_t ReadMenu2[]=
{
    { M_SWTC, "",  M_FinishReadThis,  0 }
};

static menu_t ReadDef2 =
{
    ITEMCOUNT(ReadMenu2),
    &ReadDef1,
    ReadMenu2,
    M_DrawReadThis2,
    330,175,
    0,
    false, false, false,
};

//
// SOUND VOLUME MENU
//

enum
{
    sfx_vol,
    sfx_empty1,
    music_vol,
    sfx_empty2,
    sound_end
} sound_e;

static menuitem_t SoundMenu[]=
{
    { M_SLDR, "M_SFXVOL",  M_SfxVol,    's'  },
    { M_SKIP, "",          0,           '\0' },
    { M_SLDR, "M_MUSVOL",  M_MusicVol,  'm'  },
    { M_SKIP, "",          0,           '\0' }
};

static menu_t SoundDef =
{
    ITEMCOUNT(SoundMenu),
    &ID_Def_Main,
    SoundMenu,
    M_DrawSound,
    80,64,
    0,
    false, false, false,
};

//
// LOAD GAME MENU
//

enum
{
    load1,
    load2,
    load3,
    load4,
    load5,
    load6,
    load7,
    load8,
    load_end
} load_e;

static menuitem_t LoadMenu[]=
{
    { M_SWTC, "",  M_LoadSelect,  '1' },
    { M_SWTC, "",  M_LoadSelect,  '2' },
    { M_SWTC, "",  M_LoadSelect,  '3' },
    { M_SWTC, "",  M_LoadSelect,  '4' },
    { M_SWTC, "",  M_LoadSelect,  '5' },
    { M_SWTC, "",  M_LoadSelect,  '6' },
    { M_SWTC, "",  M_LoadSelect,  '7' },
    { M_SWTC, "",  M_LoadSelect,  '8' }
};

static menu_t LoadDef =
{
    ITEMCOUNT(LoadMenu),
    &MainDef,
    LoadMenu,
    M_DrawLoad,
    39,27,
    0,
    false, true, true,
};

//
// SAVE GAME MENU
//

static menuitem_t SaveMenu[]=
{
    { M_SWTC, "",  M_SaveSelect,  '1' },
    { M_SWTC, "",  M_SaveSelect,  '2' },
    { M_SWTC, "",  M_SaveSelect,  '3' },
    { M_SWTC, "",  M_SaveSelect,  '4' },
    { M_SWTC, "",  M_SaveSelect,  '5' },
    { M_SWTC, "",  M_SaveSelect,  '6' },
    { M_SWTC, "",  M_SaveSelect,  '7' },
    { M_SWTC, "",  M_SaveSelect,  '8' }
};

static menu_t SaveDef =
{
    ITEMCOUNT(SaveMenu),
    &MainDef,
    SaveMenu,
    M_DrawSave,
    39,27,
    0,
    false, true, true,
};

// =============================================================================
// [JN] Custom ID menu
// =============================================================================

#define ID_MENU_TOPOFFSET         (18)
#define ID_MENU_LEFTOFFSET        (48)
#define ID_MENU_LEFTOFFSET_SML    (93)
#define ID_MENU_LEFTOFFSET_MID    (64)
#define ID_MENU_LEFTOFFSET_BIG    (32)

#define ID_MENU_LINEHEIGHT_SMALL  (9)
#define ID_MENU_CURSOR_OFFSET     (10)

// Utility function to align menu item names by the right side.
static int M_ItemRightAlign (const char *text)
{
    return ORIGWIDTH - currentMenu->x - M_StringWidth(text);
}

static void M_Draw_ID_Main (void);

static void M_Choose_ID_Video (int choice);
static void M_Draw_ID_Video_1 (void);
static void M_ID_TrueColor (int choice);
static void M_ID_RenderingRes (int choice);
static void M_ID_Widescreen (int choice);
static void M_ID_ExclusiveFS (int choice);

static void M_ID_UncappedFPS (int choice);
static void M_ID_LimitFPS (int choice);
static void M_ID_VSync (int choice);
static void M_ID_ShowFPS (int choice);
static void M_ID_PixelScaling (int choice);
static void M_ID_ScreenWipe (int choice);
static void M_ID_DiskIcon (int choice);
static void M_ID_ShowENDOOM (int choice);

static void M_Draw_ID_Video_2 (void);
static void M_ID_ShimmeringHOM (int choice);
static void M_ID_OverbrightGlow (int choice);
static void M_ID_SoftBloom (int choice);
static void M_ID_AnalogRGBDrift (int choice);
static void M_ID_VHSLineDistortion (int choice);
static void M_ID_ScreenVignette (int choice);
static void M_ID_FilmGrain (int choice);
static void M_ID_MotionBlur (int choice);

static void M_ScrollVideo (int choice);

static void M_Choose_ID_Display (int choice);
static void M_Draw_ID_Display (void);
static void M_ID_FOV (int choice);
static void M_ID_MenuShading (int choice);
static void M_ID_LevelBrightness (int choice);
static void M_ID_Gamma (int choice);
static void M_ID_Saturation (int choice);
static void M_ID_Contrast (int choice);
static void M_ID_R_Intensity (int choice);
static void M_ID_G_Intensity (int choice);
static void M_ID_B_Intensity (int choice);
static void M_ID_MessagesAlignment (int choice);
static void M_ID_TextShadows (int choice);
static void M_ID_TextFade (int choice);
static void M_ID_LocalTime (int choice);

static void M_Choose_ID_Sound (int choice);
static void M_Draw_ID_Sound (void);
static void M_ID_SFXSystem (int choice);
static void M_ID_MusicSystem (int choice);
static void M_ID_SFXMode (int choice);
static void M_ID_SFXChannels (int choice);
static void M_ID_MuteInactive (int choice);
static void M_ID_PitchShift (int choice);

static void M_Choose_ID_Controls (int choice);
static void M_Draw_ID_Controls (void);
static void M_ID_Controls_Sensivity (int choice);
static void M_ID_Controls_Sensivity_y (int choice);
static void M_ID_Controls_Acceleration (int choice);
static void M_ID_Controls_StrafeDivisor (int choice);
static void M_ID_Controls_MLook (int choice);
static void M_ID_Controls_NoVert (int choice);
static void M_ID_Controls_DblClck (int choice);
static void M_ID_Controls_InvertY (int choice);

static void M_Draw_ID_Keybinds_1 (void);
static void M_Bind_MoveForward (int choice);
static void M_Bind_MoveBackward (int choice);
static void M_Bind_TurnLeft (int choice);
static void M_Bind_TurnRight (int choice);
static void M_Bind_StrafeLeft (int choice);
static void M_Bind_StrafeRight (int choice);
static void M_Bind_SpeedOn (int choice);
static void M_Bind_StrafeOn (int choice);
static void M_Bind_180Turn (int choice);
static void M_Bind_FireAttack (int choice);
static void M_Bind_Use (int choice);

static void M_Draw_ID_Keybinds_2 (void);
static void M_Bind_AlwaysRun (int choice);
static void M_Bind_MouseLook (int choice);
static void M_Bind_NoVert (int choice);
static void M_Bind_PrevLevel (int choice);
static void M_Bind_RestartLevel (int choice);
static void M_Bind_NextLevel (int choice);
static void M_Bind_FastForward (int choice);
static void M_Bind_FlipLevels (int choice);
static void M_Bind_ExtendedHUD (int choice);
static void M_Bind_SpectatorMode (int choice);
static void M_Bind_FreezeMode (int choice);
static void M_Bind_NotargetMode (int choice);
static void M_Bind_BuddhaMode (int choice);
static void M_Bind_ShortTics (int choice);

static void M_Draw_ID_Keybinds_3 (void);
static void M_Bind_IncreaseGameSpeed (int choice);
static void M_Bind_DecreaseGameSpeed (int choice);
static void M_Bind_ResetGameSpeed (int choice);
static void M_Bind_Rewind (int choice);
static void M_Bind_Weapon1 (int choice);
static void M_Bind_Weapon2 (int choice);
static void M_Bind_Weapon3 (int choice);
static void M_Bind_Weapon4 (int choice);
static void M_Bind_Weapon5 (int choice);
static void M_Bind_Weapon6 (int choice);
static void M_Bind_Weapon7 (int choice);
static void M_Bind_Weapon8 (int choice);
static void M_Bind_PrevWeapon (int choice);
static void M_Bind_NextWeapon (int choice);

static void M_Draw_ID_Keybinds_4 (void);
static void M_Bind_ToggleMap (int choice);
static void M_Bind_ToggleMini (int choice);
static void M_Bind_ZoomIn (int choice);
static void M_Bind_ZoomOut (int choice);
static void M_Bind_MaxZoom (int choice);
static void M_Bind_FollowMode (int choice);
static void M_Bind_RotateMode (int choice);
static void M_Bind_OverlayMode (int choice);
static void M_Bind_PanMode (int choice);
static void M_Bind_AM_Highlight (int choice);
static void M_Bind_ToggleGrid (int choice);
static void M_Bind_AddMark (int choice);
static void M_Bind_ClearMark (int choice);

static void M_Draw_ID_Keybinds_5 (void);
static void M_Bind_HelpScreen (int choice);
static void M_Bind_SaveGame (int choice);
static void M_Bind_LoadGame (int choice);
static void M_Bind_SoundVolume (int choice);
static void M_Bind_ToggleDetail (int choice);
static void M_Bind_QuickSave (int choice);
static void M_Bind_EndGame (int choice);
static void M_Bind_ToggleMessages (int choice);
static void M_Bind_QuickLoad (int choice);
static void M_Bind_QuitGame (int choice);
static void M_Bind_DecreaseGamma (int choice);
static void M_Bind_IncreaseGamma (int choice);
static void M_Bind_MultiplayerSpy (int choice);

static void M_Draw_ID_Keybinds_6 (void);
static void M_Bind_Pause (int choice);
static void M_Bind_SaveScreenshot (int choice);
static void M_Bind_SaveCleanshot (int choice);
static void M_Bind_LastMessage (int choice);
static void M_Bind_FinishDemo (int choice);
static void M_Bind_SwitchOST (int choice);
static void M_Bind_SendMessage (int choice);
static void M_Bind_ToPlayer1 (int choice);
static void M_Bind_ToPlayer2 (int choice);
static void M_Bind_ToPlayer3 (int choice);
static void M_Bind_ToPlayer4 (int choice);
static void M_Bind_Reset (int choice);

static void M_Choose_ID_MouseBinds (int choice);
static void M_Draw_ID_MouseBinds (void);
static void M_Bind_M_FireAttack (int choice);
static void M_Bind_M_MoveForward (int choice);
static void M_Bind_M_MoveBackward (int choice);
static void M_Bind_M_Use (int choice);
static void M_Bind_M_SpeedOn (int choice);
static void M_Bind_M_StrafeOn (int choice);
static void M_Bind_M_StrafeLeft (int choice);
static void M_Bind_M_StrafeRight (int choice);
static void M_Bind_M_PrevWeapon (int choice);
static void M_Bind_M_NextWeapon (int choice);
static void M_Bind_M_Reset (int choice);

static void M_Choose_ID_GamepadBinds (int choice);
static void M_Draw_ID_GamepadBinds (void);
static void M_Draw_ID_GamepadSettings_1 (void);
static void M_Draw_ID_GamepadSettings_2 (void);
static void M_ID_Gamepad_Enable (int choice);
static void M_Bind_G_FireAttack (int choice);
static void M_Bind_G_StrafeOn (int choice);
static void M_Bind_G_Use (int choice);
static void M_Bind_G_SpeedOn (int choice);
static void M_Bind_G_StrafeLeft (int choice);
static void M_Bind_G_StrafeRight (int choice);
static void M_Bind_G_PrevWeapon (int choice);
static void M_Bind_G_NextWeapon (int choice);
static void M_Bind_G_Menu (int choice);
static void M_Bind_G_Automap (int choice);
static void M_Bind_G_Reset (int choice);
static void M_ID_Gamepad_UseAnalog (int choice);
static void M_ID_Gamepad_TurnSensitivity (int choice);
static void M_ID_Gamepad_MoveSensitivity (int choice);
static void M_ID_Gamepad_LookSensitivity (int choice);
static void M_ID_Gamepad_AxisX (int choice);
static void M_ID_Gamepad_AxisY (int choice);
static void M_ID_Gamepad_AxisStrafe (int choice);
static void M_ID_Gamepad_AxisLook (int choice);
static void M_ID_Gamepad_InvertX (int choice);
static void M_ID_Gamepad_InvertY (int choice);
static void M_ID_Gamepad_InvertStrafe (int choice);
static void M_ID_Gamepad_InvertLook (int choice);
static void M_ID_Gamepad_DeadZoneX (int choice);
static void M_ID_Gamepad_DeadZoneY (int choice);
static void M_ID_Gamepad_DeadZoneStrafe (int choice);
static void M_ID_Gamepad_DeadZoneLook (int choice);

static void M_Choose_ID_Widgets (int choice);
static void M_Draw_ID_Widgets (void);
static void M_ID_Widget_Font (int choice);
static void M_ID_Widget_Colors (int choice);
static void M_ID_Widget_Placement (int choice);
static void M_ID_Widget_Alignment (int choice);
static void M_ID_Widget_KIS (int choice);
static void M_ID_Widget_KIS_Format (int choice);
static void M_ID_Widget_KIS_Items (int choice);
static void M_ID_Widget_Time (int choice);
static void M_ID_Widget_TotalTime (int choice);
static void M_ID_Widget_LevelName (int choice);
static void M_ID_Widget_Coords (int choice);
static void M_ID_Widget_Speed (int choice);
static void M_ID_Widget_Render (int choice);
static void M_ID_Widget_Health (int choice);

static void M_Choose_ID_Automap (int choice);
static void M_Draw_ID_Automap (void);
static void M_ID_Automap_Colors (int choice);
static void M_ID_Automap_Smooth (int choice);
static void M_ID_Automap_Thick (int choice);
static void M_ID_Automap_Square (int choice);
static void M_ID_Automap_Secrets (int choice);
static void M_ID_Automap_Blink (int choice);
static void M_ID_Automap_Rotate (int choice);
static void M_ID_Automap_Overlay (int choice);
static void M_ID_Automap_Shading (int choice);
static void M_ID_Automap_Pan (int choice);
static void M_ID_Automap_MiniShow (int choice);
static void M_ID_Automap_MiniSize (int choice);
static void M_ID_Automap_MiniThick (int choice);
static void M_ID_Automap_MiniShading (int choice);
static void M_ID_Automap_MiniZoom (int choice);

static void M_Draw_ID_Gameplay_1 (void);
static void M_ID_Brightmaps (int choice);
static void M_ID_Translucency (int choice);
static void M_ID_FakeContrast (int choice);
static void M_ID_SpriteLighting (int choice);
static void M_ID_SpriteShadows (int choice);
static void M_ID_SmoothPalette (int choice);
static void M_ID_ImprovedFuzz (int choice);
static void M_ID_ColoredBlood (int choice);
static void M_ID_SwirlingLiquids (int choice);
static void M_ID_InvulSky (int choice);
static void M_ID_LinearSky (int choice);
static void M_ID_FlipCorpses (int choice);
static void M_ID_Crosshair (int choice);
static void M_ID_CrosshairColor (int choice);

static void M_Draw_ID_Gameplay_2 (void);
static void M_ID_Layout (int choice);
static void M_ID_ColoredSTBar (int choice);
static void M_ID_NegativeHealth (int choice);
static void M_ID_BlinkingKeys (int choice);
static void M_ID_ZAxisSfx (int choice);
static void M_ID_FullSounds (int choice);
static void M_ID_SndOfCrushedCorpse (int choice);
static void M_ID_Torque (int choice);
static void M_ID_SSGTearMonsters (int choice);
static void M_ID_TossDrop (int choice);
static void M_ID_FloatingPowerups (int choice);
static void M_ID_WeaponAlignment (int choice);
static void M_ID_Breathing (int choice);

static void M_Draw_ID_Gameplay_3 (void);
static void M_ID_DefaulSkill (int choice);
static void M_ID_PistolStart (int choice);
static void M_ID_RevealedSecrets (int choice);
static void M_ID_FlipLevels (int choice);
static void M_ID_OnDeathAction (int choice);
static void M_ID_DemoTimer (int choice);
static void M_ID_TimerDirection (int choice);
static void M_ID_ProgressBar (int choice);
static void M_ID_InternalDemos (int choice);
static void M_ID_BlockmapFix (int choice);
static void M_ID_VerticalAiming (int choice);
static void M_ID_AutomaticSR50 (int choice);
static void M_ID_InterceptsOverflow (int choice);

static void M_ScrollGameplay (int choice);

static void M_Draw_ID_Misc_1 (void);
static void M_ID_Misc_A11yInvul (int choice);
static void M_ID_Misc_A11yPalFlash (int choice);
static void M_ID_Misc_A11yMoveBob (int choice);
static void M_ID_Misc_A11yWeaponBob (int choice);
static void M_ID_Misc_A11yColorblind (int choice);
static void M_ID_Misc_AutoloadWAD (int choice);
static void M_ID_Misc_AutoloadDEH (int choice);
static void M_ID_OrganizeSaves (int choice);
static void M_ID_OrganizeShots (int choice);
static void M_ID_Misc_Hightlight (int choice);
static void M_ID_Misc_MenuEscKey (int choice);
static void M_ID_Misc_MenuCapFps (int choice);

static void M_Draw_ID_Misc_2 (void);
static void M_ID_Misc_RewindEnable (int choice);
static void M_ID_Misc_RewindInterwal (int choice);
static void M_ID_Misc_RewindDepth (int choice);
static void M_ID_Misc_RewindTimeout (int choice);
static void M_ID_Misc_ShotFormat (int choice);
static void M_ID_Misc_ShotSetup (int choice);
#if defined(_WIN32) && !defined(_WIN32_WCE)
static void M_ID_Misc_Launcher (int choice);
#endif

static void M_ScrollMisc (int choice);

static void M_Choose_ID_Level (int choice);
static void M_Draw_ID_Level_1 (void);
static void M_ID_LevelSkill (int choice);
static void M_ID_LevelEpisode (int choice);
static void M_ID_LevelMap (int choice);
static void M_ID_LevelHealth (int choice);
static void M_ID_LevelArmor (int choice);
static void M_ID_LevelArmorType (int choice);
static void M_ID_LevelChainsaw (int choice);
static void M_ID_LevelShotgun (int choice);
static void M_ID_LevelSSG (int choice);
static void M_ID_LevelChaingun (int choice);
static void M_ID_LevelRLauncher (int choice);
static void M_ID_LevelPlasmagun (int choice);
static void M_ID_LevelBFG9000 (int choice);

static void M_Draw_ID_Level_2 (void);
static void M_ID_LevelBackpack (int choice);
static void M_ID_LevelBullets (int choice);
static void M_ID_LevelShells (int choice);
static void M_ID_LevelRockets (int choice);
static void M_ID_LevelCells (int choice);
static void M_ID_LevelBlueKeycard (int choice);
static void M_ID_LevelYellowKeycard (int choice);
static void M_ID_LevelRedKeycard (int choice);
static void M_ID_LevelBlueSkull (int choice);
static void M_ID_LevelYellowSkull (int choice);
static void M_ID_LevelRedSkull (int choice);
static void M_ID_LevelFastMonsters (int choice);
static void M_ID_LevelRespMonsters (int choice);
static void M_ID_LevelCoopSpawn (int choice);

static void M_ScrollLevel (int choice);

static void M_Choose_ID_Reset (int choice);

// Keyboard binding prototypes
static boolean KbdIsBinding;
static int     keyToBind;

static void    M_StartBind (int keynum);
static void    M_CheckBind (int key);
static void    M_DoBind (int keynum, int key);
static void    M_ClearBind (int itemOn);
static void    M_ResetBinds (void);
static void    M_DrawBindKey (int itemNum, int yPos, int key1, int key2);
static void    M_DrawBindFooter (char *pagenum, boolean drawPages);

// Mouse binding prototypes
static boolean MouseIsBinding;
static int     btnToBind;

static void    M_StartMouseBind (int btn);
static void    M_CheckMouseBind (int btn);
static void    M_DoMouseBind (int btnnum, int btn);
static void    M_ClearMouseBind (int itemOn);
static void    M_DrawBindButton (int itemNum, int yPos, int btn1, int btn2);
static void    M_ResetMouseBinds (void);

// Gamepad binding prototypes
static boolean GamepadIsBinding;
static int     joyToBind;

static void    M_StartGamepadBind (int btn);
static void    M_CheckGamepadBind (int btn);
static void    M_DoGamepadBind (int btnnum, int btn);
static void    M_ClearGamepadBind (int itemOn);
static void    M_DrawBindGamepad (int itemNum, int yPos, int btn);
static void    M_ResetGamepadBinds (void);
static void    M_DrawGamepadPagesFooter (const char *pagenum);

// Forward declarations for scrolling and remembering last pages.
static menu_t ID_Def_Video_1;
static menu_t ID_Def_Video_2;
static menu_t ID_Def_Keybinds_1;
static menu_t ID_Def_Keybinds_2;
static menu_t ID_Def_Keybinds_3;
static menu_t ID_Def_Keybinds_4;
static menu_t ID_Def_Keybinds_5;
static menu_t ID_Def_Keybinds_6;
static menu_t ID_Def_Gameplay_1;
static menu_t ID_Def_Gameplay_2;
static menu_t ID_Def_Gameplay_3;
static menu_t ID_Def_Misc_1;
static menu_t ID_Def_Misc_2;
static menu_t ID_Def_Level_1;
static menu_t ID_Def_Level_2;
static menu_t ID_Def_GamepadBinds;
static menu_t ID_Def_GamepadSettings_1;
static menu_t ID_Def_GamepadSettings_2;

// Remember last keybindings page.
static int Keybinds_Cur;

static menu_t *KeybindsMenus[] =
{
    &ID_Def_Keybinds_1,
    &ID_Def_Keybinds_2,
    &ID_Def_Keybinds_3,
    &ID_Def_Keybinds_4,
    &ID_Def_Keybinds_5,
    &ID_Def_Keybinds_6,
};

static void M_Choose_ID_Keybinds (int choice)
{
    M_SetupNextMenu(KeybindsMenus[Keybinds_Cur]);
}

// Remember last gameplay page.
static int Gameplay_Cur;

static menu_t *GameplayMenus[] =
{
    &ID_Def_Gameplay_1,
    &ID_Def_Gameplay_2,
    &ID_Def_Gameplay_3,
};

static void M_Choose_ID_Gameplay (int choice)
{
    M_SetupNextMenu(GameplayMenus[Gameplay_Cur]);
}

// Remember last misc settings page.
static int Misc_Cur;

static menu_t *MiscMenus[] =
{
    &ID_Def_Misc_1,
    &ID_Def_Misc_2,
};

static void M_Choose_ID_Misc (int choice)
{
    M_SetupNextMenu(MiscMenus[Misc_Cur]);
}

// Remember last gamepad bindings page.
static int GamepadBinds_Cur;

// [JN/PN] Utility function for scrolling pages by arrows / PG keys.
static void M_ScrollPages (boolean direction)
{
    // "sfx_pstop" sound will be played only if menu will be changed.
    menu_t *nextMenu = NULL;

    // Remember cursor position.
    currentMenu->lastOn = itemOn;

    // Save/Load menu:
    if (currentMenu == &LoadDef || currentMenu == &SaveDef)
    {
        if (direction)
        {
            if (savepage < savepage_max)
            {
                savepage++;
                S_StartSound(NULL, sfx_pstop);
            }
        }
        else
        {
            if (savepage > 0)
            {
                savepage--;
                S_StartSound(NULL, sfx_pstop);
            }
        }
        quickSaveSlot = -1;
        M_ReadSaveStrings();
        return;
    }

    // Video options:
    else if (currentMenu == &ID_Def_Video_1) nextMenu = &ID_Def_Video_2;
    else if (currentMenu == &ID_Def_Video_2) nextMenu = &ID_Def_Video_1;

    // Keyboard bindings:
    else if (currentMenu == &ID_Def_Keybinds_1) nextMenu = (direction ? &ID_Def_Keybinds_2 : &ID_Def_Keybinds_6);
    else if (currentMenu == &ID_Def_Keybinds_2) nextMenu = (direction ? &ID_Def_Keybinds_3 : &ID_Def_Keybinds_1);
    else if (currentMenu == &ID_Def_Keybinds_3) nextMenu = (direction ? &ID_Def_Keybinds_4 : &ID_Def_Keybinds_2);
    else if (currentMenu == &ID_Def_Keybinds_4) nextMenu = (direction ? &ID_Def_Keybinds_5 : &ID_Def_Keybinds_3);
    else if (currentMenu == &ID_Def_Keybinds_5) nextMenu = (direction ? &ID_Def_Keybinds_6 : &ID_Def_Keybinds_4);
    else if (currentMenu == &ID_Def_Keybinds_6) nextMenu = (direction ? &ID_Def_Keybinds_1 : &ID_Def_Keybinds_5);

    // Gamepad bindings:
    else if (currentMenu == &ID_Def_GamepadBinds) nextMenu = (direction ? &ID_Def_GamepadSettings_1 : &ID_Def_GamepadSettings_2);
    else if (currentMenu == &ID_Def_GamepadSettings_1) nextMenu = (direction ? &ID_Def_GamepadSettings_2 : &ID_Def_GamepadBinds);
    else if (currentMenu == &ID_Def_GamepadSettings_2) nextMenu = (direction ? &ID_Def_GamepadBinds : &ID_Def_GamepadSettings_1);

    // Gameplay features:
    else if (currentMenu == &ID_Def_Gameplay_1) nextMenu = (direction ? &ID_Def_Gameplay_2 : &ID_Def_Gameplay_3);
    else if (currentMenu == &ID_Def_Gameplay_2) nextMenu = (direction ? &ID_Def_Gameplay_3 : &ID_Def_Gameplay_1);
    else if (currentMenu == &ID_Def_Gameplay_3) nextMenu = (direction ? &ID_Def_Gameplay_1 : &ID_Def_Gameplay_2);

    // Misc features:
    else if (currentMenu == &ID_Def_Misc_1) nextMenu = &ID_Def_Misc_2;
    else if (currentMenu == &ID_Def_Misc_2) nextMenu = &ID_Def_Misc_1;

    // Level select:
    else if (currentMenu == &ID_Def_Level_1) nextMenu = &ID_Def_Level_2;
    else if (currentMenu == &ID_Def_Level_2) nextMenu = &ID_Def_Level_1;

    // If a new menu was set up, play the navigation sound.
    if (nextMenu)
    {
        M_SetupNextMenu(nextMenu);
        S_StartSound(NULL, sfx_pstop);
    }
}

// -----------------------------------------------------------------------------

// [JN] Delay before shading.
static int shade_wait;

// [JN] Shade background while in active menu.
static void M_ShadeBackground (void)
{
    if (dp_menu_shading)
    {
        pixel_t *dest = I_VideoBuffer;
        const int shade = dp_menu_shading;
        const int scr = SCREENAREA;
        
        if (vid_truecolor)
        {
            for (int i = 0; i < scr; i++, dest++)
                *dest = I_BlendDark_32(*dest, I_ShadeFactor[shade]);
        }
        else
        {
            for (int i = 0; i < scr; i++, dest++)
                *dest = I_BlendDark_8(*dest, I_ShadeFactor[shade]);
        }
    }
}

static void M_FillBackground (void)
{
    const byte *src = W_CacheLumpName("FLOOR4_8", PU_CACHE);
    pixel_t *dest = I_VideoBuffer;

    V_FillFlat(0, SCREENHEIGHT, 0, SCREENWIDTH, src, dest);
}

static int M_Line_Alpha (int tics)
{
    const int alpha_val[] = { 0, 50, 100, 150, 200, 255 };
    return alpha_val[tics];
}

#define LINE_ALPHA(i)   M_Line_Alpha(currentMenu->menuitems[(i)].tics)

static void M_Reset_Line_Glow (void)
{
    for (int i = 0 ; i < currentMenu->numitems ; i++)
    {
        currentMenu->menuitems[i].tics = 0;
    }

    // [JN] If menu is controlled by mouse, reset "last on" position
    // so this item won't blink upon reentering to the current menu.
    if (menu_mouse_allow)
    {
        currentMenu->lastOn = -1;
    }
}

// -----------------------------------------------------------------------------
// [PN] Numeric text input drawing for M_INPT menu items.
// -----------------------------------------------------------------------------

// Returns true while the numeric input is editing this menu item.
static boolean M_NumericInputActive (const int itemNum)
{
    return numInputEnter && numInputItem == itemNum;
}

// Draws the typed digits, with the cursor blinking in sync with the skull.
static void M_DrawNumericInput (const int y)
{
    char str[16];
    int x;

    // [PN] Always reserve room for the cursor: right-align the text as if
    // the "_" is drawn, so the digits do not jump when the cursor blinks.
    M_snprintf(str, sizeof(str), "%s_", numInputString);
    x = M_ItemRightAlign(str);

    M_WriteTextGlow(x, y, whichSkull ? numInputString : str,
                    NULL, cr[CR_MENU_BRIGHT5], LINE_ALPHA(numInputItem));
}

// Draws a menu item value, or replaces it with the input buffer while editing.
static void M_DrawNumericItem (const int itemNum, const int y,
                               const char *value, byte *table1, byte *table2)
{
    if (M_NumericInputActive(itemNum))
    {
        M_DrawNumericInput(y);
        return;
    }

    M_WriteTextGlow(M_ItemRightAlign(value), y, value,
                    table1, table2, LINE_ALPHA(itemNum));
}

static int M_INT_Slider (int val, int min, int max, int direction, boolean capped)
{
    const int old_val = val;

    // [PN] Adjust the slider value based on direction and handle min/max limits
    val += (direction == -1) ?  0 :     // [JN] Routine "-1" just reintializes value.
           (direction ==  0) ? -1 : 1;  // Otherwise, move either left "0" or right "1".

    if (val < min)
        val = capped ? min : max;
    else
    if (val > max)
        val = capped ? max : min;

    // [JN] Play sound only if value was really changed
    if (old_val != val)
        S_StartSound(NULL, sfx_stnmov);

    return val;
}

static float M_FLOAT_Slider (float val, float min, float max, float step,
                             int direction, boolean capped)
{
    const float old_val = val;

    // [PN] Adjust value based on direction
    val += (direction == -1) ? 0 :            // [JN] Routine "-1" just reintializes value.
           (direction ==  0) ? -step : step;  // Otherwise, move either left "0" or right "1".

    // [PN] Handle min/max limits
    if (val < min)
        val = capped ? min : max;
    else
    if (val > max)
        val = capped ? max : min;

    // [PN/JN] Do a float correction to get x.xxx000 values
    val = roundf(val * 1000.0f) / 1000.0f;

    // [JN] Play sound only if value was really changed
    if (old_val != val)
        S_StartSound(NULL, sfx_stnmov);

    return val;
}

static void M_DrawScrollPages (int x, int y, int itemOnGlow, const char *pagenum)
{
    char str[32];
    
    M_WriteTextGlow(x, y, "< SCROLL PAGES >",
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT],
                                LINE_ALPHA(itemOnGlow));

    M_snprintf(str, 32, "PAGE %s", pagenum);
    M_WriteTextGlow(M_ItemRightAlign(str), y, str,
                        cr[CR_GRAY],
                            cr[CR_GRAY_BRIGHT],
                                LINE_ALPHA(itemOnGlow));
}


// -----------------------------------------------------------------------------
// Main ID Menu
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Main[]=
{
    { M_SWTC, "VIDEO OPTIONS",     M_Choose_ID_Video,    'v' },
    { M_SWTC, "DISPLAY OPTIONS",   M_Choose_ID_Display,  'd' },
    { M_SWTC, "SOUND OPTIONS",     M_Choose_ID_Sound,    's' },
    { M_SWTC, "CONTROL SETTINGS",  M_Choose_ID_Controls, 'c' },
    { M_SWTC, "WIDGETS SETTINGS",  M_Choose_ID_Widgets,  'w' },
    { M_SWTC, "AUTOMAP SETTINGS",  M_Choose_ID_Automap,  'a' },
    { M_SWTC, "GAMEPLAY FEATURES", M_Choose_ID_Gameplay, 'g' },
    { M_SWTC, "MISC FEATURES",     M_Choose_ID_Misc,     'm' },
    { M_SWTC, "LEVEL SELECT",      M_Choose_ID_Level,    'l' },
    { M_SWTC, "END GAME",          M_EndGame,            'e' },
    { M_SWTC, "RESET SETTINGS",    M_Choose_ID_Reset,    'r' },
};

static menu_t ID_Def_Main =
{
    ITEMCOUNT(ID_Menu_Main),
    &MainDef,
    ID_Menu_Main,
    M_Draw_ID_Main,
    ID_MENU_LEFTOFFSET_SML, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_Main (int choice)
{
    M_SetupNextMenu (&ID_Def_Main);
}

static void M_Draw_ID_Main (void)
{
    M_WriteTextCentered(9, "OPTIONS", cr[CR_YELLOW]);
}

// -----------------------------------------------------------------------------
// Video options 1
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Video_1[]=
{
    { M_MUL2, "RENDERING MODE",  M_ID_TrueColor,    't' },
    { M_MUL1, "RENDERING RESOLUTION", M_ID_RenderingRes, 'r' },
    { M_MUL1, "WIDESCREEN MODE",      M_ID_Widescreen,   'w' },
    { M_MUL2, "EXCLUSIVE FULLSCREEN", M_ID_ExclusiveFS,  'e' },
    { M_MUL2, "UNCAPPED FRAMERATE",   M_ID_UncappedFPS,  'u' },
    { M_INPT, "FRAMERATE LIMIT",      M_ID_LimitFPS,     'f', &M_ID_LimitFPS_Input },
    { M_MUL2, "ENABLE VSYNC",         M_ID_VSync,        'e' },
    { M_MUL2, "SHOW FPS COUNTER",     M_ID_ShowFPS,      's' },
    { M_MUL2, "PIXEL SCALING",        M_ID_PixelScaling, 'p' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "SCREEN WIPE EFFECT",   M_ID_ScreenWipe,   's' },
    { M_MUL2, "SHOW DISK ICON",       M_ID_DiskIcon,     's' },
    { M_MUL2, "SHOW ENDOOM SCREEN",   M_ID_ShowENDOOM,   's' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "", /* NEXT PAGE > */   M_ScrollVideo,     'n' },
};

static menu_t ID_Def_Video_1 =
{
    ITEMCOUNT(ID_Menu_Video_1),
    &ID_Def_Main,
    ID_Menu_Video_1,
    M_Draw_ID_Video_1,
    ID_MENU_LEFTOFFSET - 16, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Choose_ID_Video (int choice)
{
    M_SetupNextMenu (&ID_Def_Video_1);
}

static void M_Draw_ID_Video_1 (void)
{
    char str[32];

    M_WriteTextCentered(9, "VIDEO OPTIONS", cr[CR_YELLOW]);

    // Rendering mode
    sprintf(str, vid_truecolor == 1 ? "INTERPOLATED" :
                 vid_truecolor == 2 ? "TRUECOLOR" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        vid_truecolor == 1 ? cr[CR_YELLOW] : 
                        vid_truecolor == 2 ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            vid_truecolor == 1 ? cr[CR_YELLOW_BRIGHT] : 
                            vid_truecolor == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(0));

    // Rendering resolution
    sprintf(str, vid_resolution == 1 ? "1X (200P)"  :
                 vid_resolution == 2 ? "2X (400P)"  :
                 vid_resolution == 3 ? "3X (600P)"  :
                 vid_resolution == 4 ? "4X (800P)"  :
                 vid_resolution == 5 ? "5X (1000P)" :
                 vid_resolution == 6 ? "6X (1200P)" :
                 vid_resolution == 7 ? "7X (1400P)" :
                 vid_resolution == 8 ? "8X (1600P)" :
                 vid_resolution == 9 ? "9X (1800P)" :
                 vid_resolution == 10 ? "10X (2000P)" :
                                       "CUSTOM");

    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        vid_resolution == 1 ? cr[CR_DARKRED] :
                        vid_resolution == 2 ||
                        vid_resolution == 3 ? cr[CR_GREEN] :
                        vid_resolution == 4 ||
                        vid_resolution == 5 ? cr[CR_YELLOW] :
                        vid_resolution == 6 || 
                        vid_resolution == 7 ? cr[CR_ORANGE] : cr[CR_RED],
                            vid_resolution == 1 ? cr[CR_RED_BRIGHT] :
                            vid_resolution == 2 ||
                            vid_resolution == 3 ? cr[CR_GREEN_BRIGHT] :
                            vid_resolution == 4 ||
                            vid_resolution == 5 ? cr[CR_YELLOW_BRIGHT] :
                            vid_resolution == 6 ||
                            vid_resolution == 7 ? cr[CR_ORANGE_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Widescreen rendering
    sprintf(str, vid_widescreen == 1 ? "MATCH SCREEN" :
                 vid_widescreen == 2 ? "16:10" :
                 vid_widescreen == 3 ? "16:9" :
                 vid_widescreen == 4 ? "21:9" :
                 vid_widescreen == 5 ? "32:9" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str, 
                        vid_widescreen ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            vid_widescreen ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(2));

    // Exclusive fullscreen
    sprintf(str, vid_fullscreen_exclusive ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str, 
                        vid_fullscreen_exclusive ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_fullscreen_exclusive ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(3));

    // Uncapped framerate
    sprintf(str, vid_uncapped_fps ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        vid_uncapped_fps ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            vid_uncapped_fps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(4));

    // Framerate limit
    sprintf(str, !vid_uncapped_fps ? "35" :
                 vid_fpslimit ? "%d" : "NONE", vid_fpslimit);
    M_DrawNumericItem(5, 63, str,
                        !vid_uncapped_fps ? cr[CR_DARKRED] :
                        vid_fpslimit == 0 ? cr[CR_RED] :
                        vid_fpslimit >= 500 ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !vid_uncapped_fps ? cr[CR_RED_BRIGHT] :
                            vid_fpslimit == 0 ? cr[CR_RED_BRIGHT] :
                            vid_fpslimit >= 500 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Enable vsync
    const boolean vsync_na = (vid_force_software_renderer != 0);
    sprintf(str, vsync_na ? "N/A" : (vid_vsync ? "ON" : "OFF"));
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str, 
                    vsync_na ? cr[CR_DARKRED] : (vid_vsync ? cr[CR_DARKRED] : cr[CR_YELLOW]),
                            vsync_na ? cr[CR_RED] : (vid_vsync ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT]),
                                LINE_ALPHA(6));

    // Show FPS counter
    sprintf(str, vid_showfps ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str, 
                    vid_showfps ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_showfps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));


    // Pixel scaling
    sprintf(str, vid_smooth_scaling ? "SMOOTH" : "SHARP");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str, 
                        vid_smooth_scaling ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_smooth_scaling ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    M_WriteTextCentered(99, "MISCELLANEOUS", cr[CR_YELLOW]);

    // Screen wipe effect
    sprintf(str, vid_screenwipe == 1 ? "ORIGINAL" :
                 vid_screenwipe == 2 ? "FAST" :
                 vid_screenwipe == 3 ? "CROSSFADE" :
                 vid_screenwipe == 4 ? "FIZZLE" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        vid_screenwipe == 1 ? cr[CR_DARKRED] :
                        vid_screenwipe == 0 ? cr[CR_YELLOW]  : cr[CR_GREEN],
                            vid_screenwipe == 1 ? cr[CR_RED_BRIGHT] :
                            vid_screenwipe == 0 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(10));

    // Show disk icon
    sprintf(str, vid_diskicon == 1 ? "BOTTOM" :
                 vid_diskicon == 2 ? "TOP" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        vid_diskicon == 1 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            vid_diskicon == 1 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(11));

    // Show ENDOOM screen
    sprintf(str, vid_endoom == 1 ? "ALWAYS" :
                 vid_endoom == 2 ? "PWAD ONLY" : "NEVER");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str, 
                        vid_endoom == 1 ? cr[CR_DARKRED] :
                        vid_endoom == 2 ? cr[CR_GREEN] : cr[CR_YELLOW],
                            vid_endoom == 1 ? cr[CR_RED_BRIGHT] :
                            vid_endoom == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(12));

    // [JN] Print current resolution. Shamelessly taken from Nugget Doom!
    if (itemOn == 1 || itemOn == 2)
    {
        char  width[8];
        char  height[8];
        char *resolution;

        M_snprintf(width, 8, "%d", (ORIGWIDTH + (WIDESCREENDELTA*2)) * vid_resolution);
        M_snprintf(height, 8, "%d", (ORIGHEIGHT * vid_resolution));
        resolution = M_StringJoin("CURRENT RESOLUTION: ", width, "x", height, NULL);

        M_WriteTextCentered(139, resolution, cr[CR_LIGHTGRAY_DARK]);
        free(resolution);
    }

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET - 16, 153, 15, "1/2");
}

static void M_ID_TrueColorHook (void)
{
    // [crispy] re-calculate amount of colormaps and light tables
    R_InitColormaps();
    // [crispy] re-calculate the zlight[][] array
    R_InitLightTables();
    // [crispy] re-calculate the scalelight[][] array
    R_ExecuteSetViewSize();
    // [crispy] re-calculate fake contrast
    P_SegLengths(true);
}

static void M_ID_TrueColor (int choice)
{
    vid_truecolor = M_INT_Slider(vid_truecolor, 0, 2, choice, false);
    post_rendering_hook = M_ID_TrueColorHook;
}

static void M_ID_RenderingResHook (void)
{
    // [crispy] re-initialize framebuffers, textures and renderer
    I_ReInitGraphics(REINIT_FRAMEBUFFERS | REINIT_TEXTURES | REINIT_ASPECTRATIO);
    // [crispy] re-calculate framebuffer coordinates
    R_ExecuteSetViewSize();
    // [crispy] re-draw bezel
    R_FillBackScreen();
    // [crispy] re-calculate disk icon coordinates
    V_EnableLoadingDisk();
    // [JN] re-calculate status bar elements background buffers
    ST_InitElementsBackground();
    // [crispy] re-calculate automap coordinates
    AM_LevelInit(true);
    if (automapactive)
    {
        AM_Start();
    }
    // [JN] re-initialize mouse cursor position
    I_ReInitCursorPosition();
}

static void M_ID_RenderingRes (int choice)
{
    const int old_resolution = vid_resolution;
    vid_resolution = M_INT_Slider(vid_resolution, 1, MAXHIRES, choice, false);

    // [PN] Keep menu hover position stable across resolution multiplier changes.
    if (old_resolution != vid_resolution)
    {
        menu_mouse_x = menu_mouse_x * vid_resolution / old_resolution;
        menu_mouse_y = menu_mouse_y * vid_resolution / old_resolution;
    }

    post_rendering_hook = M_ID_RenderingResHook;
}

static void M_ID_WidescreenHook (void)
{
    // [crispy] re-initialize framebuffers, textures and renderer
    I_ReInitGraphics(REINIT_FRAMEBUFFERS | REINIT_TEXTURES | REINIT_ASPECTRATIO);
    // [crispy] re-calculate framebuffer coordinates
    R_ExecuteSetViewSize();
    // [crispy] re-draw bezel
    R_FillBackScreen();
    // [crispy] re-calculate disk icon coordinates
    V_EnableLoadingDisk();
    // [JN] re-calculate status bar elements background buffers
    ST_InitElementsBackground();
    // [crispy] re-calculate automap coordinates
    AM_LevelInit(true);
    if (automapactive)
    {
        AM_Start();
    }
}

static void M_ID_Widescreen (int choice)
{
    vid_widescreen = M_INT_Slider(vid_widescreen, 0, 5, choice, false);
    post_rendering_hook = M_ID_WidescreenHook;
}

static void M_ID_ExclusiveFSHook (void)
{
    vid_fullscreen_exclusive ^= 1;

    // [JN] Force to update, if running in fullscreen mode.
    if (vid_fullscreen)
    {
        I_UpdateExclusiveFullScreen();
    }
}

static void M_ID_ExclusiveFS (int choice)
{
    post_rendering_hook = M_ID_ExclusiveFSHook;
}

static void M_ID_UncappedFPS (int choice)
{
    vid_uncapped_fps ^= 1;
}

static void M_ID_LimitFPS (int choice)
{
    if (!vid_uncapped_fps)
    {
        return;  // Do not allow change value in capped framerate.
    }

    // [PN] Adjust vid_fpslimit based on choice and speedkeydown
    if (choice == 0 && vid_fpslimit)
    {
        vid_fpslimit -= speedkeydown() ? 10 : 1;

        if (vid_fpslimit < TICRATE)
            vid_fpslimit = 0;
    }
    else if (choice == 1 && vid_fpslimit < 500)
    {
        vid_fpslimit += speedkeydown() ? 10 : 1;

        if (vid_fpslimit < TICRATE)
            vid_fpslimit = TICRATE;
        if (vid_fpslimit > 500)
            vid_fpslimit = 500;
    }

    // [PN] Direct numeric input: 0 disables the limit, anything
    // below the tic rate is raised to it.
    if (choice == -1 && vid_fpslimit > 0 && vid_fpslimit < TICRATE)
        vid_fpslimit = TICRATE;
}

static void M_ID_VSyncHook (void)
{
    I_ToggleVsync();
}

static void M_ID_VSync (int choice)
{
    if (vid_force_software_renderer)
    {
        return;
    }

    vid_vsync ^= 1;
    post_rendering_hook = M_ID_VSyncHook;    
}

static void M_ID_ShowFPS (int choice)
{
    vid_showfps ^= 1;
}

static void M_ID_PixelScaling (int choice)
{
    vid_smooth_scaling ^= 1;

    // [crispy] re-calculate the zlight[][] array
    R_InitLightTables();
    // [crispy] re-calculate the scalelight[][] array
    R_ExecuteSetViewSize();
}

static void M_ID_ScreenWipe (int choice)
{
    vid_screenwipe = M_INT_Slider(vid_screenwipe, 0, 4, choice, false);
}

static void M_ID_DiskIcon (int choice)
{
    vid_diskicon = M_INT_Slider(vid_diskicon, 0, 2, choice, false);
    V_EnableLoadingDisk();
}

static void M_ID_ShowENDOOM (int choice)
{
    vid_endoom = M_INT_Slider(vid_endoom, 0, 2, choice, false);
}

// -----------------------------------------------------------------------------
// Video options 2
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Video_2[]=
{
    { M_MUL1, "SHIMMERING HOM EFFECT",  M_ID_ShimmeringHOM,     's' },
    { M_MUL2, "OVERBRIGHT GLOW",        M_ID_OverbrightGlow,    't' },
    { M_MUL2, "SOFT BLOOM",             M_ID_SoftBloom,         's' },
    { M_MUL1, "ANALOG RGB DRIFT",       M_ID_AnalogRGBDrift,    'a' },
    { M_MUL2, "VHS LINE DISTORTION",    M_ID_VHSLineDistortion, 'v' },
    { M_MUL1, "SCREEN VIGNETTE",        M_ID_ScreenVignette,    's' },
    { M_MUL1, "FILM GRAIN",             M_ID_FilmGrain,         'f' },
    { M_MUL1, "MOTION BLUR",            M_ID_MotionBlur,        'm' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "", /* PREV PAGE > */     M_ScrollVideo,          'p' },
};

static menu_t ID_Def_Video_2 =
{
    ITEMCOUNT(ID_Menu_Video_2),
    &ID_Def_Main,
    ID_Menu_Video_2,
    M_Draw_ID_Video_2,
    ID_MENU_LEFTOFFSET - 16, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Video_2 (void)
{
    char str[32];

    M_WriteTextCentered(9, "POST-PROCESSING EFFECTS", cr[CR_YELLOW]);

    // Shimmering HOM Effect
    sprintf(str, V_PProc_EffectsActive() ? "N/A" :
                 post_homshimmer ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        V_PProc_EffectsActive() ? cr[CR_DARKRED] :
                        post_homshimmer ? cr[CR_GREEN] : cr[CR_DARKRED],
                            V_PProc_EffectsActive() ? cr[CR_RED_BRIGHT] :
                            post_homshimmer ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));


    // Overbright glow
    sprintf(str, post_overglow ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        post_overglow ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_overglow ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Soft bloom
    sprintf(str, post_bloom ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        post_bloom ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_bloom ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // Analog RGB drift
    sprintf(str, post_rgbdrift == 1 ? "SUBTLE" :
                 post_rgbdrift == 2 ? "STRONG" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        post_rgbdrift ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_rgbdrift ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    // VHS line distortion
    sprintf(str, post_vhsdist ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        post_vhsdist ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_vhsdist ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));

    // Screen vignette
    sprintf(str, post_vignette == 1 ? "SUBTLE" :
                 post_vignette == 2 ? "SOFT"   : 
                 post_vignette == 3 ? "STRONG" : 
                 post_vignette == 4 ? "DARK"   : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        post_vignette ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_vignette ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Film grain
    sprintf(str, post_filmgrain == 1 ? "SOFT"      :
                 post_filmgrain == 2 ? "LIGHT"     : 
                 post_filmgrain == 3 ? "MEDIUM"    : 
                 post_filmgrain == 4 ? "HEAVY"     : 
                 post_filmgrain == 5 ? "NIGHTMARE" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        post_filmgrain ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_filmgrain ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Motion blur
    sprintf(str, post_motionblur == 1 ? "SOFT"      :
                 post_motionblur == 2 ? "LIGHT"     : 
                 post_motionblur == 3 ? "MEDIUM"    : 
                 post_motionblur == 4 ? "HEAVY"     : 
                 post_motionblur == 5 ? "NIGHTMARE" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        post_motionblur ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_motionblur ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET - 16, 153, 15, "2/2");
}

static void M_ID_ShimmeringHOM (int choice)
{
    if (V_PProc_EffectsActive())
        return;

    post_homshimmer ^= 1;
}

static void M_ID_OverbrightGlow (int choice)
{
    post_overglow ^= 1;
}

static void M_ID_SoftBloom (int choice)
{
    post_bloom ^= 1;
}

static void M_ID_AnalogRGBDrift (int choice)
{
    post_rgbdrift = M_INT_Slider(post_rgbdrift, 0, 2, choice, false);
}

static void M_ID_VHSLineDistortion (int choice)
{
    post_vhsdist ^= 1;
}

static void M_ID_ScreenVignette (int choice)
{
    post_vignette = M_INT_Slider(post_vignette, 0, 4, choice, false);
}

static void M_ID_FilmGrain (int choice)
{
    post_filmgrain = M_INT_Slider(post_filmgrain, 0, 5, choice, false);
}

static void M_ID_MotionBlur (int choice)
{
    post_motionblur = M_INT_Slider(post_motionblur, 0, 5, choice, false);
}

static void M_ScrollVideo (int choice)
{
         if (currentMenu == &ID_Def_Video_1) { M_SetupNextMenu(&ID_Def_Video_2); }
    else if (currentMenu == &ID_Def_Video_2) { M_SetupNextMenu(&ID_Def_Video_1); }
    itemOn = 15;
}

// -----------------------------------------------------------------------------
// Display options
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Display[]=
{
    { M_INPT, "FIELD OF VIEW",           M_ID_FOV,               'f', &M_ID_FOV_Input },
    { M_INPT, "MENU BACKGROUND SHADING", M_ID_MenuShading,       'm', &M_ID_MenuBgShading_Input },
    { M_MUL1, "EXTRA LEVEL BRIGHTNESS",  M_ID_LevelBrightness,   'e' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "GAMMA-CORRECTION",        M_ID_Gamma,             'g' },
    { M_MUL1, "SATURATION",              M_ID_Saturation,        's' },
    { M_MUL1, "CONTRAST",                M_ID_Contrast,          'c' },
    { M_MUL1, "RED INTENSITY",           M_ID_R_Intensity,       'r' },
    { M_MUL1, "GREEN INTENSITY",         M_ID_G_Intensity,       'g' },
    { M_MUL1, "BLUE INTENSITY",          M_ID_B_Intensity,       'b' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "MESSAGES ENABLED",        M_ChangeMessages,       'm' },
    { M_MUL2, "MESSAGES ALIGNMENT",      M_ID_MessagesAlignment, 'm' },
    { M_MUL2, "TEXT CASTS SHADOWS",      M_ID_TextShadows,       't' },
    { M_MUL1, "FADING EFFECT",           M_ID_TextFade,          'f' },
    { M_MUL2, "LOCAL TIME",              M_ID_LocalTime,         'l' },
};

static menu_t ID_Def_Display =
{
    ITEMCOUNT(ID_Menu_Display),
    &ID_Def_Main,
    ID_Menu_Display,
    M_Draw_ID_Display,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_Display (int choice)
{
    M_SetupNextMenu (&ID_Def_Display);
}

static void M_Draw_ID_Display (void)
{
    char str[32];
    const char *fade_speed[] = { "OFF", "SLOW", "NORMAL", "FAST" };

    M_WriteTextCentered(9, "DISPLAY OPTIONS", cr[CR_YELLOW]);

    // Field of View
    sprintf(str, "%d", vid_fov);
    M_DrawNumericItem(0, 18, str,
                        vid_fov == 150 || vid_fov == 45 ? cr[CR_YELLOW] :
                        vid_fov == 90 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            vid_fov == 150 || vid_fov == 45 ? cr[CR_YELLOW_BRIGHT] :
                            vid_fov == 90 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Background shading
    sprintf(str, dp_menu_shading ? "%d" : "OFF", dp_menu_shading);
    M_DrawNumericItem(1, 27, str,
                        dp_menu_shading == 12 ? cr[CR_YELLOW] :
                        dp_menu_shading  > 0  ? cr[CR_GREEN] : cr[CR_DARKRED],
                            dp_menu_shading == 12 ? cr[CR_YELLOW_BRIGHT] :
                            dp_menu_shading  > 0  ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Extra level brightness
    sprintf(str, dp_level_brightness ? "%d" : "OFF", dp_level_brightness);
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        dp_level_brightness == 8 ? cr[CR_YELLOW] :
                        dp_level_brightness  > 0  ? cr[CR_GREEN] : cr[CR_DARKRED],
                            dp_level_brightness == 8 ? cr[CR_YELLOW_BRIGHT] :
                            dp_level_brightness  > 0  ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    M_WriteTextCentered(45, "COLOR SETTINGS", cr[CR_YELLOW]);

    // Gamma-correction
    sprintf(str, "%s", gammalvls[vid_gamma][1]);
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        NULL,
                            cr[CR_MENU_BRIGHT5],
                                LINE_ALPHA(4));

    // Saturation
    M_snprintf(str, 6, "%d%%", vid_saturation);
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT],
                                LINE_ALPHA(5));

    // Contrast
    M_snprintf(str, 6, "%3f", vid_contrast);
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        cr[CR_YELLOW],
                            cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(6));

    // RED intensity
    M_snprintf(str, 6, "%3f", vid_r_intensity);
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        cr[CR_RED],
                            cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // GREEN intensity
    M_snprintf(str, 6, "%3f", vid_g_intensity);
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        cr[CR_GREEN],
                            cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(8));

    // BLUE intensity
    M_snprintf(str, 6, "%3f", vid_b_intensity);
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        cr[CR_BLUE2],
                            cr[CR_BLUE2_BRIGHT],
                                LINE_ALPHA(9));


    M_WriteTextCentered(108, "MESSAGES SETTINGS", cr[CR_YELLOW]);

    // Messages enabled
    sprintf(str, msg_show ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        msg_show ? cr[CR_DARKRED] : cr[CR_YELLOW],
                            msg_show ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(11));

    // Messages alignment
    sprintf(str, msg_alignment == 1 ? "STATUS BAR" :
                 msg_alignment == 2 ? "CENTERED" : "LEFT");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        msg_alignment ? cr[CR_GREEN] : cr[CR_DARKRED],
                            msg_alignment ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(12));

    // Text casts shadows
    sprintf(str, msg_text_shadows ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        msg_text_shadows ? cr[CR_GREEN] : cr[CR_DARKRED],
                            msg_text_shadows ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(13));

    // Fading effect
    sprintf(str, "%s", fade_speed[msg_fade]);
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        msg_fade == 1 ? cr[CR_GREEN]  :
                        msg_fade == 2 ? cr[CR_YELLOW] :
                        msg_fade == 3 ? cr[CR_ORANGE] : cr[CR_DARKRED],
                            msg_fade == 1 ? cr[CR_GREEN_BRIGHT]  :
                            msg_fade == 2 ? cr[CR_YELLOW_BRIGHT] :
                            msg_fade == 3 ? cr[CR_ORANGE_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(14));

    // Local time
    sprintf(str, msg_local_time == 1 ? "12-HOUR FORMAT" :
                 msg_local_time == 2 ? "24-HOUR FORMAT" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 153, str,
                        msg_local_time ? cr[CR_GREEN] : cr[CR_DARKRED],
                            msg_local_time ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(15));
}

static void M_ID_FOV (int choice)
{
    vid_fov = M_INT_Slider(vid_fov, 45, 150, choice, true);

    // [crispy] re-calculate the zlight[][] array
    R_InitLightTables();
    // [crispy] re-calculate the scalelight[][] array
    R_ExecuteSetViewSize();
}

static void M_ID_MenuShading (int choice)
{
    dp_menu_shading = M_INT_Slider(dp_menu_shading, 0, 12, choice, true);
}

static void M_ID_LevelBrightness (int choice)
{
    dp_level_brightness = M_INT_Slider(dp_level_brightness, 0, 8, choice, true);
}

static void M_ID_Gamma (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_gamma = M_INT_Slider(vid_gamma, 0, MAXGAMMA-1, choice, true);

    I_SetPalette (st_palette);
    R_InitColormaps();
    I_InitPALTransMaps();
    R_FillBackScreen();
    st_fullupdate = true;
}

static void M_ID_SaturationHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    AM_Init();
    st_fullupdate = true;
    I_SetColorPanes(false);
    I_SetPalette(st_palette);
}

static void M_ID_Saturation (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_saturation = M_INT_Slider(vid_saturation, 0, 200, choice, true);
    post_rendering_hook = M_ID_SaturationHook;
}

static void M_ID_ContrastHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    AM_Init();
    st_fullupdate = true;
    I_SetColorPanes(false);
    I_SetPalette(st_palette);
}

static void M_ID_Contrast (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_contrast = M_FLOAT_Slider(vid_contrast, 0.100000f, 2.000000f, 0.025000f, choice, true);
    post_rendering_hook = M_ID_ContrastHook;
}

static void M_ID_R_IntensityHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    AM_Init();
    st_fullupdate = true;
    I_SetColorPanes(false);
    I_SetPalette(st_palette);
}

static void M_ID_R_Intensity (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_r_intensity = M_FLOAT_Slider(vid_r_intensity, 0, 2.000000f, 0.025000f, choice, true);
    post_rendering_hook = M_ID_R_IntensityHook;
}

static void M_ID_G_IntensityHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    AM_Init();
    st_fullupdate = true;
    I_SetColorPanes(false);
    I_SetPalette(st_palette);
}

static void M_ID_G_Intensity (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_g_intensity = M_FLOAT_Slider(vid_g_intensity, 0, 2.000000f, 0.025000f, choice, true);
    post_rendering_hook = M_ID_G_IntensityHook;
}

static void M_ID_B_IntensityHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    AM_Init();
    st_fullupdate = true;
    I_SetColorPanes(false);
    I_SetPalette(st_palette);
}

static void M_ID_B_Intensity (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_b_intensity = M_FLOAT_Slider(vid_b_intensity, 0, 2.000000f, 0.025000f, choice, true);
    post_rendering_hook = M_ID_B_IntensityHook;
}

static void M_ID_MessagesAlignment (int choice)
{
    msg_alignment = M_INT_Slider(msg_alignment, 0, 2, choice, false);
}

static void M_ID_TextShadows (int choice)
{
    msg_text_shadows ^= 1;
}

static void M_ID_TextFade (int choice)
{
    msg_fade = M_INT_Slider(msg_fade, 0, 3, choice, false);
}

static void M_ID_LocalTime (int choice)
{
    msg_local_time = M_INT_Slider(msg_local_time, 0, 2, choice, false);
}

// -----------------------------------------------------------------------------
// Sound options
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Sound[]=
{
    { M_SLDR, "SFX VOLUME",           M_SfxVol,          's' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SLDR, "MUSIC VOLUME",         M_MusicVol,        'm' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "SFX PLAYBACK",         M_ID_SFXSystem,    's' },
    { M_MUL2, "MUSIC PLAYBACK",       M_ID_MusicSystem,  'm' },
    { M_MUL1, "SOUND EFFECTS MODE",   M_ID_SFXMode,      's' },
    { M_MUL2, "PITCH-SHIFTED SOUNDS", M_ID_PitchShift,   'p' },
    { M_INPT, "NUMBER OF SFX TO MIX", M_ID_SFXChannels,  'n', &M_ID_SFXChannels_Input },
    { M_MUL2, "MUTE INACTIVE WINDOW", M_ID_MuteInactive, 'm' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "",                     M_ID_RemasterOST,  'p' }, // PREFFERED SOUNDTRACK
};

static menu_t ID_Def_Sound =
{
    ITEMCOUNT(ID_Menu_Sound),
    &ID_Def_Main,
    ID_Menu_Sound,
    M_Draw_ID_Sound,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_Sound (int choice)
{
    M_SetupNextMenu (&ID_Def_Sound);
}

static void M_Draw_ID_Sound (void)
{
    char str[16];

    M_WriteTextCentered(9, "VOLUME", cr[CR_YELLOW]);

    M_DrawThermo(46, 27, 16, sfxVolume, 0);
    M_ID_HandleSliderMouseControl(54, 27, 120, &sfxVolume, false, 0, 15);
    sprintf(str,"%d", sfxVolume);
    M_WriteTextGlow(192, 30, str, NULL, cr[CR_MENU_BRIGHT5], LINE_ALPHA(0));

    M_DrawThermo(46, 54, 16, musicVolume, 3);
    M_ID_HandleSliderMouseControl(54, 54, 120, &musicVolume, false, 0, 15);
    sprintf(str,"%d", musicVolume);
    M_WriteTextGlow(192, 57, str, NULL, cr[CR_MENU_BRIGHT5], LINE_ALPHA(3));

    M_WriteTextCentered(72, "SOUND SYSTEM", cr[CR_YELLOW]);

    // SFX playback
    sprintf(str, snd_sfxdevice == 0 ? "DISABLED"    :
                 snd_sfxdevice == 1 ? "PC SPEAKER"  :
                 snd_sfxdevice == 3 ? "DIGITAL SFX" :
                                      "UNKNOWN");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        snd_sfxdevice ? cr[CR_GREEN] : cr[CR_RED],
                            snd_sfxdevice ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Music playback
    sprintf(str, snd_musicdevice == 0 ? "DISABLED" :
                (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "")) ? "OPL2 SYNTH" : 
                (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "-opl3")) ? "OPL3 SYNTH" : 
                 snd_musicdevice == 5 ? "GUS (EMULATED)" :
                 snd_musicdevice == 8 ? "NATIVE MIDI" :
                 snd_musicdevice == 11 ? "FLUIDSYNTH" :
                                        "UNKNOWN");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        snd_musicdevice ? cr[CR_GREEN] : cr[CR_RED],
                            snd_musicdevice ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Sound effects mode
    sprintf(str, snd_monosfx ? "MONO" : "STEREO");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        snd_monosfx ? cr[CR_RED] : cr[CR_GREEN],
                            snd_monosfx ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(9));

    // Pitch-shifted sounds
    sprintf(str, snd_pitchshift ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        snd_pitchshift ? cr[CR_GREEN] : cr[CR_RED],
                            snd_pitchshift ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Number of SFX to mix
    sprintf(str, "%i", snd_channels);
    M_DrawNumericItem(11, 117, str,
                        snd_channels == 8 ? cr[CR_DARKRED] :
                        snd_channels == 1 || snd_channels == 16 ? cr[CR_YELLOW] : cr[CR_GREEN],
                            snd_channels == 8 ? cr[CR_RED_BRIGHT] :
                            snd_channels == 1 || snd_channels == 16 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mute inactive window
    sprintf(str, snd_mute_inactive ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        snd_mute_inactive ? cr[CR_GREEN] : cr[CR_RED],
                            snd_mute_inactive ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    M_WriteTextCentered(135, "REMASTERED MUSIC", cr[CR_YELLOW]);

    M_WriteTextGlow(ID_MENU_LEFTOFFSET, 144, "PREFERRED SOUNDTRACK",
                        remaster_ost ? NULL : cr[CR_DARKRED],
                            remaster_ost ? cr[CR_MENU_BRIGHT5] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // Remastered music
    sprintf(str, !remaster_ost ? "N/A" :
                 snd_remaster_ost == 1 ? "REMIX" :
                 snd_remaster_ost == 2 ? "ORIGINAL" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        !remaster_ost ? cr[CR_DARKRED] :
                        snd_remaster_ost == 1 ? cr[CR_GREEN] :
                        snd_remaster_ost == 2 ? cr[CR_YELLOW] : cr[CR_RED],
                            !remaster_ost ? cr[CR_DARKRED] :
                            snd_remaster_ost == 1 ? cr[CR_GREEN_BRIGHT] :
                            snd_remaster_ost == 2 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT],                            
                                LINE_ALPHA(14));

    // Inform if FSYNTH/GUS paths anen't set.
    if (itemOn == 8)
    {
        if (snd_musicdevice == 5 && strcmp(gus_patch_path, "") == 0)
        {
            M_WriteTextCentered(153, "\"GUS_PATCH_PATH\" VARIABLE IS NOT SET", cr[CR_GRAY]);
        }
#ifdef HAVE_FLUIDSYNTH
        if (snd_musicdevice == 11 && strcmp(fsynth_sf_path, "") == 0)
        {
            M_WriteTextCentered(153, "\"FSYNTH_SF_PATH\" VARIABLE IS NOT SET", cr[CR_GRAY]);
        }
#endif // HAVE_FLUIDSYNTH
    }
    // Inform if remaster soundtrack is not loaded
    if (itemOn == 14 && !remaster_ost)
    {
        M_WriteTextCentered(153, ID_OST_NA, cr[CR_GRAY]);
    }
}

static void M_ID_SFXSystem (int choice)
{
    // [PN] Adjust snd_sfxdevice based on choice
    if (choice == 0)
    {
        snd_sfxdevice = (snd_sfxdevice == 0) ? 1 :
                        (snd_sfxdevice == 1) ? 3 : 0;
    }
    else if (choice == 1)
    {
        snd_sfxdevice = (snd_sfxdevice == 0) ? 3 :
                        (snd_sfxdevice == 3) ? 1 : 0;
    }

    // Shut down current music
    S_StopMusic();

    // Free all sound channels/usefulness
    S_ChangeSFXSystem();

    // Shut down sound/music system
    I_ShutdownSound();

    // Start sound/music system
    I_InitSound(doom);

    // Re-generate SFX cache
    I_PrecacheSounds(S_sfx, NUMSFX);

    // Reinitialize sound volume
    S_SetSfxVolume(sfxVolume * 8);

    // Reinitialize music volume
    S_SetMusicVolume(musicVolume * 8);

    // Restart current music
    S_ChangeMusic(current_mus_num, usergame);
}

static void M_ID_MusicSystem (int choice)
{
    switch (choice)
    {
        case 0:
            if (snd_musicdevice == 0)
            {
                snd_musicdevice = 5;    // Set to SDL Mixer
            }
            else if (snd_musicdevice == 5)
#ifdef HAVE_FLUIDSYNTH
            {
                snd_musicdevice = 11;    // Set to FluidSynth
            }
            else if (snd_musicdevice == 11)
#endif // HAVE_FLUIDSYNTH
            {
                snd_musicdevice = 8;    // Set to Native MIDI
            }
            else if (snd_musicdevice == 8)
            {
                snd_musicdevice = 3;    // Set to OPL3
                snd_dmxoption = "-opl3";
            }
            else if (snd_musicdevice == 3  && !strcmp(snd_dmxoption, "-opl3"))
            {
                snd_musicdevice = 3;    // Set to OPL2
                snd_dmxoption = "";
            }
            else if (snd_musicdevice == 3 && !strcmp(snd_dmxoption, ""))
            {
                snd_musicdevice = 0;    // Disable
            }
            break;
        case 1:
            if (snd_musicdevice == 0)
            {
                snd_musicdevice  = 3;   // Set to OPL2
                snd_dmxoption = "";
            }
            else if (snd_musicdevice == 3 && !strcmp(snd_dmxoption, ""))
            {
                snd_musicdevice  = 3;   // Set to OPL3
                snd_dmxoption = "-opl3";
            }
            else if (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "-opl3"))
            {
                snd_musicdevice  = 8;   // Set to Native MIDI
            }
            else if (snd_musicdevice == 8)
#ifdef HAVE_FLUIDSYNTH
            {
                snd_musicdevice  = 11;   // Set to FluidSynth
            }
            else if (snd_musicdevice == 11)
#endif // HAVE_FLUIDSYNTH
            {
                snd_musicdevice  = 5;   // Set to SDL Mixer
            }
            else if (snd_musicdevice == 5)
            {
                snd_musicdevice  = 0;   // Disable
            }
            break;
        default:
            {
                break;
            }
    }

    // Shut down current music
    S_StopMusic();

    // Shut down music system
    S_Shutdown();
    
    // Start music system
    I_InitSound(doom);

    // Reinitialize music volume
    S_SetMusicVolume(musicVolume * 8);

    // Restart current music
    S_ChangeMusic(current_mus_num, usergame);
}

static void M_ID_SFXMode (int choice)
{
    snd_monosfx ^= 1;

    // Update stereo separation
    S_UpdateStereoSeparation();
}

static void M_ID_PitchShift (int choice)
{
    snd_pitchshift ^= 1;
}

static void M_ID_SFXChannels (int choice)
{
    snd_channels = M_INT_Slider(snd_channels, 1, 16, choice, true);
}

static void M_ID_MuteInactive (int choice)
{
    snd_mute_inactive ^= 1;
}

void M_ID_RemasterOST (int choice)
{
    if (!remaster_ost)
        return;

    snd_remaster_ost = M_INT_Slider(snd_remaster_ost, 0, 2, choice, false);

    // [PN] Replay the current musical context.
    S_ID_RestartMusic();
}

// -----------------------------------------------------------------------------
// Control settings
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Controls[]=
{
    { M_SWTC, "KEYBOARD BINDINGS",            M_Choose_ID_Keybinds,       'k' },
    { M_SWTC, "MOUSE BINDINGS",               M_Choose_ID_MouseBinds,     'm' },
    { M_SWTC, "GAMEPAD SETTINGS",             M_Choose_ID_GamepadBinds,   'g' },
    { M_SKIP, "", 0, '\0' },
    { M_SLDR, "HORIZONTAL SENSITIVITY",       M_ID_Controls_Sensivity,    'h' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SLDR, "VERTICAL SENSITIVITY",         M_ID_Controls_Sensivity_y,  'v' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_INPT, "ACCELERATION",                 M_ID_Controls_Acceleration, 'a', &M_ID_Controls_Acceleration_Input },
    { M_INPT, "MOUSE STRAFE DIVISOR",         M_ID_Controls_StrafeDivisor, 'm', &M_ID_Controls_StrafeDivisor_Input },
    { M_MUL2, "MOUSE LOOK",                   M_ID_Controls_MLook,        'm' },
    { M_MUL2, "VERTICAL MOUSE MOVEMENT",      M_ID_Controls_NoVert,       'v' },
    { M_MUL2, "INVERT VERTICAL AXIS",         M_ID_Controls_InvertY,      'v' },
    { M_MUL2, "DOUBLE CLICK ACTS AS \"USE\"", M_ID_Controls_DblClck,      'd' },
};

static menu_t ID_Def_Controls =
{
    ITEMCOUNT(ID_Menu_Controls),
    &ID_Def_Main,
    ID_Menu_Controls,
    M_Draw_ID_Controls,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_Controls (int choice)
{
    M_SetupNextMenu (&ID_Def_Controls);
}

static void M_Draw_ID_Controls (void)
{
    char str[32];

    M_WriteTextCentered(9, "CONTROLS CONFIGURATION", cr[CR_YELLOW]);
    
    M_WriteTextCentered(45, "MOUSE CONFIGURATION", cr[CR_YELLOW]);

    M_DrawThermoFine(46, 63, 15, mouse_x_sensitivity, 4, 4);
    M_ID_HandleSliderMouseControl(54, 63, 112, &mouse_x_sensitivity, false, 0, 28);
    sprintf(str,"%d", mouse_x_sensitivity);
    M_WriteTextGlow(184, 66, str,
                        mouse_x_sensitivity > 28 ? cr[CR_GREEN] : NULL,
                            mouse_x_sensitivity > 28 ? cr[CR_GREEN_BRIGHT] : cr[CR_MENU_BRIGHT5],
                                LINE_ALPHA(4));

    M_DrawThermoFine(46, 90, 15, mouse_y_sensitivity, 4, 7);
    M_ID_HandleSliderMouseControl(54, 90, 112, &mouse_y_sensitivity, false, 0, 28);
    sprintf(str,"%d", mouse_y_sensitivity);
    M_WriteTextGlow(184, 93, str,
                        mouse_y_sensitivity > 28 ? cr[CR_GREEN] : NULL,
                            mouse_y_sensitivity > 28 ? cr[CR_GREEN_BRIGHT] : cr[CR_MENU_BRIGHT5],
                                LINE_ALPHA(7));

    // Acceleration
    sprintf(str,"%d", mouse_xy_acceleration);
    M_DrawNumericItem(10, 108, str,
                        mouse_xy_acceleration == 0 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_xy_acceleration == 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mouse strafe divisor
    sprintf(str,"%d", mouse_strafe_divisor);
    M_DrawNumericItem(11, 117, str,
                        mouse_strafe_divisor == 4 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_strafe_divisor == 4 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mouse look
    sprintf(str, mouse_look ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        mouse_look ? cr[CR_GREEN] : cr[CR_DARKRED],
                            mouse_look ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Vertical mouse movement
    sprintf(str, mouse_novert ? "OFF" : "ON");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        mouse_novert ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_novert ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(13));
    
    // Invert vertical axis
    sprintf(str, mouse_y_invert ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        mouse_y_invert ? cr[CR_GREEN] : cr[CR_DARKRED],
                            mouse_y_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // Double click acts as "use"
    sprintf(str, mouse_dclick_use ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 153, str,
                        mouse_dclick_use ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_dclick_use ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(15));
}

static void M_ID_Controls_Sensivity (int choice)
{
    // [crispy] extended range
    mouse_x_sensitivity = M_INT_Slider(mouse_x_sensitivity, 0, 255, choice, true);
}

static void M_ID_Controls_Sensivity_y (int choice)
{
    // [crispy] extended range
    mouse_y_sensitivity = M_INT_Slider(mouse_y_sensitivity, 0, 255, choice, true);
}

static void M_ID_Controls_Acceleration (int choice)
{
    mouse_xy_acceleration = M_INT_Slider(mouse_xy_acceleration, 0, 100, choice, true);
}

static void M_ID_Controls_StrafeDivisor (int choice)
{
    mouse_strafe_divisor = M_INT_Slider(mouse_strafe_divisor, 1, 255, choice, true);
}

static void M_ID_Controls_MLook (int choice)
{
    mouse_look ^= 1;
    if (!mouse_look)
    {
        players[consoleplayer].lookdir = 0;
    }
    R_InitSkyMap();
}

static void M_ID_Controls_NoVert (int choice)
{
    mouse_novert ^= 1;
}

static void M_ID_Controls_DblClck (int choice)
{
    mouse_dclick_use ^= 1;
}

static void M_ID_Controls_InvertY (int choice)
{
    mouse_y_invert ^= 1;
}

// -----------------------------------------------------------------------------
// Keybinds 1
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Keybinds_1[]=
{
    { M_SWTC, "MOVE FORWARD",    M_Bind_MoveForward,  'm' },
    { M_SWTC, "MOVE BACKWARD",   M_Bind_MoveBackward, 'm' },
    { M_SWTC, "TURN LEFT",       M_Bind_TurnLeft,     't' },
    { M_SWTC, "TURN RIGHT",      M_Bind_TurnRight,    't' },
    { M_SWTC, "STRAFE LEFT",     M_Bind_StrafeLeft,   's' },
    { M_SWTC, "STRAFE RIGHT",    M_Bind_StrafeRight,  's' },
    { M_SWTC, "SPEED ON",        M_Bind_SpeedOn,      's' },
    { M_SWTC, "STRAFE ON",       M_Bind_StrafeOn,     's' },
    { M_SWTC, "180 DEGREE TURN", M_Bind_180Turn,      '1' },
    { M_SKIP, "", 0, '\0'},
    { M_SWTC, "FIRE/ATTACK",     M_Bind_FireAttack,   'f' },
    { M_SWTC, "USE",             M_Bind_Use,          'u' },
};

static menu_t ID_Def_Keybinds_1 =
{
    ITEMCOUNT(ID_Menu_Keybinds_1),
    &ID_Def_Controls,
    ID_Menu_Keybinds_1,
    M_Draw_ID_Keybinds_1,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, true, true,
};

static void M_Bind_MoveForward (int choice)
{
    M_StartBind(100);  // key_up
}

static void M_Bind_MoveBackward (int choice)
{
    M_StartBind(101);  // key_down
}

static void M_Bind_TurnLeft (int choice)
{
    M_StartBind(102);  // key_left
}

static void M_Bind_TurnRight (int choice)
{
    M_StartBind(103);  // key_right
}

static void M_Bind_StrafeLeft (int choice)
{
    M_StartBind(104);  // key_strafeleft
}

static void M_Bind_StrafeRight (int choice)
{
    M_StartBind(105);  // key_straferight
}

static void M_Bind_SpeedOn (int choice)
{
    M_StartBind(106);  // key_speed
}

static void M_Bind_StrafeOn (int choice)
{
    M_StartBind(107);  // key_strafe
}

static void M_Bind_180Turn (int choice)
{
    M_StartBind(108);  // key_180turn
}

static void M_Bind_FireAttack (int choice)
{
    M_StartBind(109);  // key_fire
}

static void M_Bind_Use (int choice)
{
    M_StartBind(110);  // key_use
}

static void M_Draw_ID_Keybinds_1 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 0;

    M_FillBackground();

    M_WriteTextCentered(9, "MOVEMENT", cr[CR_YELLOW]);

    M_DrawBindKey(0, 18, key_up, key_up2);
    M_DrawBindKey(1, 27, key_down, key_down2);
    M_DrawBindKey(2, 36, key_left, key_left2);
    M_DrawBindKey(3, 45, key_right, key_right2);
    M_DrawBindKey(4, 54, key_strafeleft, key_strafeleft2);
    M_DrawBindKey(5, 63, key_straferight, key_straferight2);
    M_DrawBindKey(6, 72, key_speed, key_speed2);
    M_DrawBindKey(7, 81, key_strafe, key_strafe2);
    M_DrawBindKey(8, 90, key_180turn, key_180turn2);

    M_WriteTextCentered(99, "ACTION", cr[CR_YELLOW]);

    M_DrawBindKey(10, 108, key_fire, key_fire2);
    M_DrawBindKey(11, 117, key_use, key_use2);

    M_DrawBindFooter("1", true);
}

// -----------------------------------------------------------------------------
// Keybinds 2
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Keybinds_2[]=
{
    { M_SWTC, "ALWAYS RUN",              M_Bind_AlwaysRun,      'a' },
    { M_SWTC, "MOUSE LOOK",              M_Bind_MouseLook,      'm' },
    { M_SWTC, "VERTICAL MOUSE MOVEMENT", M_Bind_NoVert,         'v' },
    { M_SKIP, "", 0, '\0'},
    { M_SWTC, "GO TO PREVIOUS LEVEL",    M_Bind_PrevLevel,      'g' },
    { M_SWTC, "RESTART LEVEL/DEMO",      M_Bind_RestartLevel,   'g' },
    { M_SWTC, "GO TO NEXT LEVEL",        M_Bind_NextLevel,      'd' },
    { M_SWTC, "DEMO FAST-FORWARD",       M_Bind_FastForward,    'd' },
    { M_SWTC, "FLIP LEVEL HORIZONTALLY", M_Bind_FlipLevels,     'f' },
    { M_SWTC, "TOGGLE EXTENDED HUD",     M_Bind_ExtendedHUD,    't' },
    { M_SKIP, "", 0, '\0'},
    { M_SWTC, "SPECTATOR MODE",           M_Bind_SpectatorMode, 's' },
    { M_SWTC, "FREEZE MODE",              M_Bind_FreezeMode,    'f' },
    { M_SWTC, "NOTARGET MODE",            M_Bind_NotargetMode,  'n' },
    { M_SWTC, "BUDDHA MODE",              M_Bind_BuddhaMode,    'b' },
    { M_SWTC, "SHORT TICS MODE",          M_Bind_ShortTics,     's' },
};

static menu_t ID_Def_Keybinds_2 =
{
    ITEMCOUNT(ID_Menu_Keybinds_2),
    &ID_Def_Controls,
    ID_Menu_Keybinds_2,
    M_Draw_ID_Keybinds_2,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, true, true,
};

static void M_Bind_AlwaysRun (int choice)
{
    M_StartBind(200);  // key_autorun
}

static void M_Bind_MouseLook (int choice)
{
    M_StartBind(201);  // key_mouse_look
}

static void M_Bind_NoVert (int choice)
{
    M_StartBind(202);  // key_novert
}

static void M_Bind_PrevLevel (int choice)
{
    M_StartBind(203);  // key_prevlevel
}

static void M_Bind_RestartLevel (int choice)
{
    M_StartBind(204);  // key_reloadlevel
}

static void M_Bind_NextLevel (int choice)
{
    M_StartBind(205);  // key_nextlevel
}

static void M_Bind_FastForward (int choice)
{
    M_StartBind(206);  // key_demospeed
}

static void M_Bind_FlipLevels (int choice)
{
    M_StartBind(207);  // key_flip_levels
}

static void M_Bind_ExtendedHUD (int choice)
{
    M_StartBind(208);  // key_widget_enable
}

static void M_Bind_SpectatorMode (int choice)
{
    M_StartBind(209);  // key_spectator
}

static void M_Bind_FreezeMode (int choice)
{
    M_StartBind(210);  // key_freeze
}

static void M_Bind_NotargetMode (int choice)
{
    M_StartBind(211);  // key_notarget
}

static void M_Bind_BuddhaMode (int choice)
{
    M_StartBind(212);  // key_buddha
}

static void M_Bind_ShortTics (int choice)
{
    M_StartBind(213);  // key_shorttics
}

static void M_Draw_ID_Keybinds_2 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 1;

    M_FillBackground();

    M_WriteTextCentered(9, "ADVANCED MOVEMENT", cr[CR_YELLOW]);

    M_DrawBindKey(0, 18, key_autorun, key_autorun2);
    M_DrawBindKey(1, 27, key_mouse_look, key_mouse_look2);
    M_DrawBindKey(2, 36, key_novert, key_novert2);


    M_WriteTextCentered(45, "SPECIAL KEYS", cr[CR_YELLOW]);

    M_DrawBindKey(4, 54, key_prevlevel, key_prevlevel2);
    M_DrawBindKey(5, 63, key_reloadlevel, key_reloadlevel2);
    M_DrawBindKey(6, 72, key_nextlevel, key_nextlevel2);
    M_DrawBindKey(7, 81, key_demospeed, key_demospeed2);
    M_DrawBindKey(8, 90, key_flip_levels, key_flip_levels2);
    M_DrawBindKey(9, 99, key_widget_enable, key_widget_enable2);

    M_WriteTextCentered(108, "SPECIAL MODES", cr[CR_YELLOW]);

    M_DrawBindKey(11, 117, key_spectator, key_spectator2);
    M_DrawBindKey(12, 126, key_freeze, key_freeze2);
    M_DrawBindKey(13, 135, key_notarget, key_notarget2);
    M_DrawBindKey(14, 144, key_buddha, key_buddha2);
    M_DrawBindKey(15, 153, key_shorttics, key_shorttics2);

    M_DrawBindFooter("2", true);
}

// -----------------------------------------------------------------------------
// Keybinds 3
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Keybinds_3[]=
{
    { M_SWTC, "INCREASE GAME SPEED", M_Bind_IncreaseGameSpeed, 'i' },
    { M_SWTC, "DECREASE GAME SPEED", M_Bind_DecreaseGameSpeed, 'd' },
    { M_SWTC, "RESET GAME SPEED",    M_Bind_ResetGameSpeed,    'r' },
    { M_SWTC, "REWIND",              M_Bind_Rewind,            'r' },
    { M_SKIP, "", 0, '\0'},    
    { M_SWTC, "WEAPON 1",            M_Bind_Weapon1,           'w' },
    { M_SWTC, "WEAPON 2",            M_Bind_Weapon2,           'w' },
    { M_SWTC, "WEAPON 3",            M_Bind_Weapon3,           'w' },
    { M_SWTC, "WEAPON 4",            M_Bind_Weapon4,           'w' },
    { M_SWTC, "WEAPON 5",            M_Bind_Weapon5,           'w' },
    { M_SWTC, "WEAPON 6",            M_Bind_Weapon6,           'w' },
    { M_SWTC, "WEAPON 7",            M_Bind_Weapon7,           'w' },
    { M_SWTC, "WEAPON 8",            M_Bind_Weapon8,           'w' },
    { M_SWTC, "PREVIOUS WEAPON",     M_Bind_PrevWeapon,        'p' },
    { M_SWTC, "NEXT WEAPON",         M_Bind_NextWeapon,        'n' },
};

static menu_t ID_Def_Keybinds_3 =
{
    ITEMCOUNT(ID_Menu_Keybinds_3),
    &ID_Def_Controls,
    ID_Menu_Keybinds_3,
    M_Draw_ID_Keybinds_3,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, true, true,
};

static void M_Bind_IncreaseGameSpeed (int choice)
{
    M_StartBind(300);  // key_speed_up
}

static void M_Bind_DecreaseGameSpeed (int choice)
{
    M_StartBind(301);  // key_speed_down
}

static void M_Bind_ResetGameSpeed (int choice)
{
    M_StartBind(302);  // key_speed_reset
}

static void M_Bind_Rewind (int choice)
{
    M_StartBind(303);  // key_rewind
}

static void M_Bind_Weapon1 (int choice)
{
    M_StartBind(304);  // key_weapon1
}

static void M_Bind_Weapon2 (int choice)
{
    M_StartBind(305);  // key_weapon2
}

static void M_Bind_Weapon3 (int choice)
{
    M_StartBind(306);  // key_weapon3
}

static void M_Bind_Weapon4 (int choice)
{
    M_StartBind(307);  // key_weapon4
}

static void M_Bind_Weapon5 (int choice)
{
    M_StartBind(308);  // key_weapon5
}

static void M_Bind_Weapon6 (int choice)
{
    M_StartBind(309);  // key_weapon6
}

static void M_Bind_Weapon7 (int choice)
{
    M_StartBind(310);  // key_weapon7
}

static void M_Bind_Weapon8 (int choice)
{
    M_StartBind(311);  // key_weapon8
}

static void M_Bind_PrevWeapon (int choice)
{
    M_StartBind(312);  // key_prevweapon
}

static void M_Bind_NextWeapon (int choice)
{
    M_StartBind(313);  // key_nextweapon
}

static void M_Draw_ID_Keybinds_3 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 2;

    M_FillBackground();

    M_WriteTextCentered(9, "SPECIAL MODES", cr[CR_YELLOW]);

    M_DrawBindKey(0, 18, key_speed_up, key_speed_up2);
    M_DrawBindKey(1, 27, key_speed_down, key_speed_down2);
    M_DrawBindKey(2, 36, key_speed_reset, key_speed_reset2);
    M_DrawBindKey(3, 45, key_rewind, key_rewind2);

    M_WriteTextCentered(54, "WEAPONS", cr[CR_YELLOW]);

    M_DrawBindKey(5, 63, key_weapon1, key_weapon1_2);
    M_DrawBindKey(6, 72, key_weapon2, key_weapon2_2);
    M_DrawBindKey(7, 81, key_weapon3, key_weapon3_2);
    M_DrawBindKey(8, 90, key_weapon4, key_weapon4_2);
    M_DrawBindKey(9, 99, key_weapon5, key_weapon5_2);
    M_DrawBindKey(10, 108, key_weapon6, key_weapon6_2);
    M_DrawBindKey(11, 117, key_weapon7, key_weapon7_2);
    M_DrawBindKey(12, 126, key_weapon8, key_weapon8_2);
    M_DrawBindKey(13, 135, key_prevweapon, key_prevweapon2);
    M_DrawBindKey(14, 144, key_nextweapon, key_nextweapon2);
    
    M_DrawBindFooter("3", true);
}

// -----------------------------------------------------------------------------
// Keybinds 4
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Keybinds_4[]=
{
    { M_SWTC, "TOGGLE MAP",         M_Bind_ToggleMap,    't' },
    { M_SWTC, "TOGGLE MINIMAP",     M_Bind_ToggleMini,   't' },
    { M_SWTC, "ZOOM IN",            M_Bind_ZoomIn,       'z' },
    { M_SWTC, "ZOOM OUT",           M_Bind_ZoomOut,      'z' },
    { M_SWTC, "MAXIMUM ZOOM OUT",   M_Bind_MaxZoom,      'm' },
    { M_SWTC, "FOLLOW MODE",        M_Bind_FollowMode,   'f' },
    { M_SWTC, "ROTATE MODE",        M_Bind_RotateMode,   'r' },
    { M_SWTC, "OVERLAY MODE",       M_Bind_OverlayMode,  'o' },
    { M_SWTC, "MOUSE PANNING MODE", M_Bind_PanMode,      'm' },
    { M_SWTC, "HIGHLIGHT BY TAG",   M_Bind_AM_Highlight, 'h' },
    { M_SWTC, "TOGGLE GRID",        M_Bind_ToggleGrid,   't' },
    { M_SWTC, "MARK LOCATION",      M_Bind_AddMark,      'm' },
    { M_SWTC, "CLEAR LAST MARK",    M_Bind_ClearMark,    'c' },
};

static menu_t ID_Def_Keybinds_4 =
{
    ITEMCOUNT(ID_Menu_Keybinds_4),
    &ID_Def_Controls,
    ID_Menu_Keybinds_4,
    M_Draw_ID_Keybinds_4,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, true, true,
};

static void M_Bind_ToggleMap (int choice)
{
    M_StartBind(400);  // key_map_toggle
}

static void M_Bind_ToggleMini (int choice)
{
    M_StartBind(401);  // key_map_mini
}

static void M_Bind_ZoomIn (int choice)
{
    M_StartBind(402);  // key_map_zoomin
}

static void M_Bind_ZoomOut (int choice)
{
    M_StartBind(403);  // key_map_zoomout
}

static void M_Bind_MaxZoom (int choice)
{
    M_StartBind(404);  // key_map_maxzoom
}

static void M_Bind_FollowMode (int choice)
{
    M_StartBind(405);  // key_map_follow
}

static void M_Bind_RotateMode (int choice)
{
    M_StartBind(406);  // key_map_rotate
}

static void M_Bind_OverlayMode (int choice)
{
    M_StartBind(407);  // key_map_overlay
}

static void M_Bind_PanMode (int choice)
{
    M_StartBind(408);  // key_map_mousepan
}

static void M_Bind_AM_Highlight (int choice)
{
    M_StartBind(409);  // key_map_highlight
}

static void M_Bind_ToggleGrid (int choice)
{
    M_StartBind(410);  // key_map_grid
}

static void M_Bind_AddMark (int choice)
{
    M_StartBind(411);  // key_map_mark
}

static void M_Bind_ClearMark (int choice)
{
    M_StartBind(412);  // key_map_clearmark
}

static void M_Draw_ID_Keybinds_4 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 3;

    M_FillBackground();

    M_WriteTextCentered(9, "AUTOMAP", cr[CR_YELLOW]);

    M_DrawBindKey(0, 18, key_map_toggle, key_map_toggle2);
    M_DrawBindKey(1, 27, key_map_mini, key_map_mini2);
    M_DrawBindKey(2, 36, key_map_zoomin, key_map_zoomin2);
    M_DrawBindKey(3, 45, key_map_zoomout, key_map_zoomout2);
    M_DrawBindKey(4, 54, key_map_maxzoom, key_map_maxzoom2);
    M_DrawBindKey(5, 63, key_map_follow, key_map_follow2);
    M_DrawBindKey(6, 72, key_map_rotate, key_map_rotate2);
    M_DrawBindKey(7, 81, key_map_overlay, key_map_overlay2);
    M_DrawBindKey(8, 90, key_map_mousepan, key_map_mousepan2);
    M_DrawBindKey(9, 99, key_map_highlight, key_map_highlight2);
    M_DrawBindKey(10, 108, key_map_grid, key_map_grid2);
    M_DrawBindKey(11, 117, key_map_mark, key_map_mark2);
    M_DrawBindKey(12, 126, key_map_clearmark, key_map_clearmark2);

    M_DrawBindFooter("4", true);
}

// -----------------------------------------------------------------------------
// Keybinds 5
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Keybinds_5[]=
{
    { M_SWTC, "HELP SCREEN",     M_Bind_HelpScreen,     'h' },
    { M_SWTC, "SAVE GAME",       M_Bind_SaveGame,       's' },
    { M_SWTC, "LOAD GAME",       M_Bind_LoadGame,       'l' },
    { M_SWTC, "SOUND VOLUME",    M_Bind_SoundVolume,    's' },
    { M_SWTC, "TOGGLE DETAIL",   M_Bind_ToggleDetail,   't' },
    { M_SWTC, "QUICK SAVE",      M_Bind_QuickSave,      'q' },
    { M_SWTC, "END GAME",        M_Bind_EndGame,        'e' },
    { M_SWTC, "TOGGLE MESSAGES", M_Bind_ToggleMessages, 't' },
    { M_SWTC, "QUICK LOAD",      M_Bind_QuickLoad,      'q' },
    { M_SWTC, "QUIT GAME",       M_Bind_QuitGame,       'q' },
    { M_SWTC, "DECREASE GAMMA",  M_Bind_DecreaseGamma,  'd' },
    { M_SWTC, "INCREASE GAMMA",  M_Bind_IncreaseGamma,  'i' },
    { M_SWTC, "MULTIPLAYER SPY", M_Bind_MultiplayerSpy, 'm' },
};

static menu_t ID_Def_Keybinds_5 =
{
    ITEMCOUNT(ID_Menu_Keybinds_5),
    &ID_Def_Controls,
    ID_Menu_Keybinds_5,
    M_Draw_ID_Keybinds_5,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, true, true,
};

static void M_Bind_HelpScreen (int choice)
{
    M_StartBind(500);  // key_menu_help
}

static void M_Bind_SaveGame (int choice)
{
    M_StartBind(501);  // key_menu_save
}

static void M_Bind_LoadGame (int choice)
{
    M_StartBind(502);  // key_menu_load
}

static void M_Bind_SoundVolume (int choice)
{
    M_StartBind(503);  // key_menu_volume
}

static void M_Bind_ToggleDetail (int choice)
{
    M_StartBind(504);  // key_menu_detail
}

static void M_Bind_QuickSave (int choice)
{
    M_StartBind(505);  // key_menu_qsave
}

static void M_Bind_EndGame (int choice)
{
    M_StartBind(506);  // key_menu_endgame
}

static void M_Bind_ToggleMessages (int choice)
{
    M_StartBind(507);  // key_menu_messages
}

static void M_Bind_QuickLoad (int choice)
{
    M_StartBind(508);  // key_menu_qload
}

static void M_Bind_QuitGame (int choice)
{
    M_StartBind(509);  // key_menu_quit
}

static void M_Bind_DecreaseGamma (int choice)
{
    M_StartBind(510);  // key_menu_gammad
}

static void M_Bind_IncreaseGamma (int choice)
{
    M_StartBind(511);  // key_menu_gamma
}

static void M_Bind_MultiplayerSpy (int choice)
{
    M_StartBind(512);  // key_spy
}
static void M_Draw_ID_Keybinds_5 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 4;

    M_FillBackground();

    M_WriteTextCentered(9, "FUNCTION KEYS", cr[CR_YELLOW]);

    M_DrawBindKey(0, 18, key_menu_help, key_menu_help2);
    M_DrawBindKey(1, 27, key_menu_save, key_menu_save2);
    M_DrawBindKey(2, 36, key_menu_load, key_menu_load2);
    M_DrawBindKey(3, 45, key_menu_volume, key_menu_volume2);
    M_DrawBindKey(4, 54, key_menu_detail, key_menu_detail2);
    M_DrawBindKey(5, 63, key_menu_qsave, key_menu_qsave2);
    M_DrawBindKey(6, 72, key_menu_endgame, key_menu_endgame2);
    M_DrawBindKey(7, 81, key_menu_messages, key_menu_messages2);
    M_DrawBindKey(8, 90, key_menu_qload, key_menu_qload2);
    M_DrawBindKey(9, 99, key_menu_quit, key_menu_quit2);
    M_DrawBindKey(10, 108, key_menu_gammad, key_menu_gammad2);
    M_DrawBindKey(11, 117, key_menu_gamma, key_menu_gamma2);
    M_DrawBindKey(12, 126, key_spy, key_spy2);

    M_DrawBindFooter("5", true);
}

// -----------------------------------------------------------------------------
// Keybinds 6
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Keybinds_6[]=
{
    { M_SWTC, "PAUSE GAME",                M_Bind_Pause,          'p' },
    { M_SWTC, "SAVE A SCREENSHOT",         M_Bind_SaveScreenshot, 's' },
    { M_SWTC, "SAVE A CLEAN SCREENSHOT",   M_Bind_SaveCleanshot,  's' },
    { M_SWTC, "DISPLAY LAST MESSAGE",      M_Bind_LastMessage,    'd' },
    { M_SWTC, "FINISH DEMO RECORDING",     M_Bind_FinishDemo,     'f' },
    { M_SWTC, "SWITCH SOUNDTRACK",         M_Bind_SwitchOST,      's' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "SEND MESSAGE",              M_Bind_SendMessage,    's' },
    { M_SWTC, "- TO PLAYER 1",             M_Bind_ToPlayer1,      '1' },
    { M_SWTC, "- TO PLAYER 2",             M_Bind_ToPlayer2,      '2' },
    { M_SWTC, "- TO PLAYER 3",             M_Bind_ToPlayer3,      '3' },
    { M_SWTC, "- TO PLAYER 4",             M_Bind_ToPlayer4,      '4' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "RESET BINDINGS TO DEFAULT", M_Bind_Reset,          'r' },
};

static menu_t ID_Def_Keybinds_6 =
{
    ITEMCOUNT(ID_Menu_Keybinds_6),
    &ID_Def_Controls,
    ID_Menu_Keybinds_6,
    M_Draw_ID_Keybinds_6,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, true, true,
};

static void M_Bind_Pause (int choice)
{
    M_StartBind(600);  // key_pause
}

static void M_Bind_SaveScreenshot (int choice)
{
    M_StartBind(601);  // key_menu_screenshot
}

static void M_Bind_SaveCleanshot (int choice)
{
    M_StartBind(602);  // key_menu_cleanshot
}

static void M_Bind_LastMessage (int choice)
{
    M_StartBind(603);  // key_message_refresh
}

static void M_Bind_FinishDemo (int choice)
{
    M_StartBind(604);  // key_demo_quit
}

static void M_Bind_SwitchOST (int choice)
{
    M_StartBind(605);  // key_switch_ost
}

static void M_Bind_SendMessage (int choice)
{
    M_StartBind(606);  // key_multi_msg
}

static void M_Bind_ToPlayer1 (int choice)
{
    M_StartBind(607);  // key_multi_msgplayer1
}

static void M_Bind_ToPlayer2 (int choice)
{
    M_StartBind(608);  // key_multi_msgplayer2
}

static void M_Bind_ToPlayer3 (int choice)
{
    M_StartBind(609);  // key_multi_msgplayer3
}

static void M_Bind_ToPlayer4 (int choice)
{
    M_StartBind(610);  // key_multi_msgplayer4
}

static void M_Bind_ResetResponse (int key)
{
    if (key != key_menu_confirm)
    {
        return;
    }
    
    M_ResetBinds();
}

static void M_Bind_Reset (int choice)
{
    const char *resetwarning =
	    M_StringJoin("RESET KEYBOARD BINDINGS TO DEFAULT VALUES?",
                     "\n\n", PRESSYN, NULL);

    messageFillBG = true;
    M_StartMessage(resetwarning, M_Bind_ResetResponse, true);
}

static void M_Draw_ID_Keybinds_6 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 5;

    M_FillBackground();

    M_WriteTextCentered(9, "SHORTCUT KEYS", cr[CR_YELLOW]);

    M_DrawBindKey(0, 18, key_pause, key_pause2);
    M_DrawBindKey(1, 27, key_menu_screenshot, key_menu_screenshot2);
    M_DrawBindKey(2, 36, key_menu_cleanshot, key_menu_cleanshot2);
    M_DrawBindKey(3, 45, key_message_refresh, key_message_refresh2);
    M_DrawBindKey(4, 54, key_demo_quit, key_demo_quit2);
    M_DrawBindKey(5, 63, key_switch_ost, key_switch_ost2);

    M_WriteTextCentered(72, "MULTIPLAYER", cr[CR_YELLOW]);

    M_DrawBindKey(7, 81, key_multi_msg, key_multi_msg2);
    M_DrawBindKey(8, 90, key_multi_msgplayer[0], key_multi_msgplayer2[0]);
    M_DrawBindKey(9, 99, key_multi_msgplayer[1], key_multi_msgplayer2[1]);
    M_DrawBindKey(10, 108, key_multi_msgplayer[2], key_multi_msgplayer2[2]);
    M_DrawBindKey(11, 117, key_multi_msgplayer[3], key_multi_msgplayer2[3]);

    M_WriteTextCentered(126, "RESET", cr[CR_YELLOW]);

    M_DrawBindFooter("6", true);
}

// -----------------------------------------------------------------------------
// Mouse bindings
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_MouseBinds[]=
{
    { M_SWTC, "FIRE/ATTACK",               M_Bind_M_FireAttack,   'f' },
    { M_SWTC, "MOVE FORWARD",              M_Bind_M_MoveForward,  'm' },
    { M_SWTC, "MOVE BACKWARD",             M_Bind_M_MoveBackward, 'm' },
    { M_SWTC, "USE",                       M_Bind_M_Use,          'u' },
    { M_SWTC, "SPEED ON",                  M_Bind_M_SpeedOn,      's' },
    { M_SWTC, "STRAFE ON",                 M_Bind_M_StrafeOn,     's' },
    { M_SWTC, "STRAFE LEFT",               M_Bind_M_StrafeLeft,   's' },
    { M_SWTC, "STRAFE RIGHT",              M_Bind_M_StrafeRight,  's' },
    { M_SWTC, "PREV WEAPON",               M_Bind_M_PrevWeapon,   'p' },
    { M_SWTC, "NEXT WEAPON",               M_Bind_M_NextWeapon,   'n' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "RESET BINDINGS TO DEFAULT", M_Bind_M_Reset,        'r' },
};

static menu_t ID_Def_MouseBinds =
{
    ITEMCOUNT(ID_Menu_MouseBinds),
    &ID_Def_Controls,
    ID_Menu_MouseBinds,
    M_Draw_ID_MouseBinds,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_MouseBinds (int choice)
{
    M_SetupNextMenu (&ID_Def_MouseBinds);
}

static void M_Bind_M_FireAttack (int choice)
{
    M_StartMouseBind(1000);  // mousebfire
}

static void M_Bind_M_MoveForward (int choice)
{
    M_StartMouseBind(1001);  // mousebforward
}

static void M_Bind_M_MoveBackward (int choice)
{
    M_StartMouseBind(1002);  // mousebbackward
}

static void M_Bind_M_Use (int choice)
{
    M_StartMouseBind(1003);  // mousebuse
}

static void M_Bind_M_SpeedOn (int choice)
{
    M_StartMouseBind(1004);  // mousebspeed
}

static void M_Bind_M_StrafeOn (int choice)
{
    M_StartMouseBind(1005);  // mousebstrafe
}

static void M_Bind_M_StrafeLeft (int choice)
{
    M_StartMouseBind(1006);  // mousebstrafeleft
}

static void M_Bind_M_StrafeRight (int choice)
{
    M_StartMouseBind(1007);  // mousebstraferight
}

static void M_Bind_M_PrevWeapon (int choice)
{
    M_StartMouseBind(1008);  // mousebprevweapon
}

static void M_Bind_M_NextWeapon (int choice)
{
    M_StartMouseBind(1009);  // mousebnextweapon
}

static void M_Bind_M_ResetResponse (int key)
{
    if (key != key_menu_confirm)
    {
        return;
    }

    M_ResetMouseBinds();
}

static void M_Bind_M_Reset (int choice)
{
    const char *resetwarning =
	    M_StringJoin("RESET MOUSE BINDINGS TO DEFAULT VALUES?",
                     "\n\n", PRESSYN, NULL);

    messageFillBG = true;
    M_StartMessage(resetwarning, M_Bind_M_ResetResponse, true);
}

static void M_Draw_ID_MouseBinds (void)
{
    st_fullupdate = true;

    M_FillBackground();

    M_WriteTextCentered(9, "MOUSE BINDINGS", cr[CR_YELLOW]);

    M_DrawBindButton(0, 18, mousebfire, mousebfire2);
    M_DrawBindButton(1, 27, mousebforward, mousebforward2);
    M_DrawBindButton(2, 36, mousebbackward, mousebbackward2);
    M_DrawBindButton(3, 45, mousebuse, mousebuse2);
    M_DrawBindButton(4, 54, mousebspeed, mousebspeed2);
    M_DrawBindButton(5, 63, mousebstrafe, mousebstrafe2);
    M_DrawBindButton(6, 72, mousebstrafeleft, mousebstrafeleft2);
    M_DrawBindButton(7, 81, mousebstraferight, mousebstraferight2);
    M_DrawBindButton(8, 90, mousebprevweapon, mousebprevweapon2);
    M_DrawBindButton(9, 99, mousebnextweapon, mousebnextweapon2);

    M_WriteTextCentered(108, "RESET", cr[CR_YELLOW]);

    M_DrawBindFooter(NULL, false);
}

// -----------------------------------------------------------------------------
// Gamepad bindings
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_GamepadBinds[]=
{
    { M_SWTC, "GAMEPAD ENABLED",           M_ID_Gamepad_Enable,  'g' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "FIRE/ATTACK",               M_Bind_G_FireAttack,  'f' },
    { M_SWTC, "STRAFE ON",                 M_Bind_G_StrafeOn,    's' },
    { M_SWTC, "USE",                       M_Bind_G_Use,         'u' },
    { M_SWTC, "SPEED ON",                  M_Bind_G_SpeedOn,     's' },
    { M_SWTC, "STRAFE LEFT",               M_Bind_G_StrafeLeft,  's' },
    { M_SWTC, "STRAFE RIGHT",              M_Bind_G_StrafeRight, 's' },
    { M_SWTC, "PREV WEAPON",               M_Bind_G_PrevWeapon,  'p' },
    { M_SWTC, "NEXT WEAPON",               M_Bind_G_NextWeapon,  'n' },
    { M_SWTC, "ACTIVATE MENU",             M_Bind_G_Menu,        'a' },
    { M_SWTC, "TOGGLE AUTOMAP",            M_Bind_G_Automap,     't' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "RESET BINDINGS TO DEFAULT", M_Bind_G_Reset,       'r' },
};

static menu_t ID_Def_GamepadBinds =
{
    ITEMCOUNT(ID_Menu_GamepadBinds),
    &ID_Def_Controls,
    ID_Menu_GamepadBinds,
    M_Draw_ID_GamepadBinds,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Choose_ID_GamepadBinds (int choice)
{
    if (GamepadBinds_Cur == 1)
    {
        M_SetupNextMenu(&ID_Def_GamepadSettings_1);
    }
    else if (GamepadBinds_Cur == 2)
    {
        M_SetupNextMenu(&ID_Def_GamepadSettings_2);
    }
    else
    {
        M_SetupNextMenu(&ID_Def_GamepadBinds);
    }
}

static void M_ID_Gamepad_Enable (int choice)
{
	gamepad_enable ^= 1;
}

static void M_Bind_G_FireAttack (int choice)
{
    M_StartGamepadBind(2000);  // joybfire
}

static void M_Bind_G_StrafeOn (int choice)
{
    M_StartGamepadBind(2001);  // joybstrafe
}

static void M_Bind_G_Use (int choice)
{
    M_StartGamepadBind(2002);  // joybuse
}

static void M_Bind_G_SpeedOn (int choice)
{
    M_StartGamepadBind(2003);  // joybspeed
}

static void M_Bind_G_StrafeLeft (int choice)
{
    M_StartGamepadBind(2004);  // joybstrafeleft
}

static void M_Bind_G_StrafeRight (int choice)
{
    M_StartGamepadBind(2005);  // joybstraferight
}

static void M_Bind_G_PrevWeapon (int choice)
{
    M_StartGamepadBind(2006);  // joybprevweapon
}

static void M_Bind_G_NextWeapon (int choice)
{
    M_StartGamepadBind(2007);  // joybnextweapon
}

static void M_Bind_G_Menu (int choice)
{
    M_StartGamepadBind(2008);  // joybmenu
}

static void M_Bind_G_Automap (int choice)
{
    M_StartGamepadBind(2009);  // joybautomap
}

static void M_Bind_G_ResetResponse (int key)
{
    if (key != key_menu_confirm)
    {
        return;
    }

    M_ResetGamepadBinds();
}

static void M_Bind_G_Reset (int choice)
{
    const char *resetwarning =
        M_StringJoin("RESET GAMEPAD BINDINGS TO DEFAULT VALUES?",
                     "\n\n", PRESSYN, NULL);

    messageFillBG = true;
    M_StartMessage(resetwarning, M_Bind_G_ResetResponse, true);
}

static void M_DrawControllerName (void)
{
    const char *controller_name = gamepad_enable ? I_GetControllerName() : "GAMEPAD DISABLED";
    byte *controller_color = (gamepad_enable && I_HasController()) ? cr[CR_GREEN] : cr[CR_DARKRED];

    M_WriteTextCentered(148, "DETECTED CONTROLLER:", cr[CR_YELLOW]);
    M_WriteTextCentered(157, controller_name, controller_color);
}

static void M_Draw_ID_GamepadBinds (void)
{
    char str[16];

    GamepadBinds_Cur = 0;

    st_fullupdate = true;

    M_FillBackground();

    M_WriteTextCentered(9, "ENABLE GAMEPAD", cr[CR_YELLOW]);

    sprintf(str, gamepad_enable ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        gamepad_enable ? cr[CR_GREEN] : cr[CR_RED],
                            gamepad_enable ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    M_WriteTextCentered(27, "GAMEPAD BINDINGS", cr[CR_YELLOW]);

    M_DrawBindGamepad(2, 36, joybfire);
    M_DrawBindGamepad(3, 45, joybstrafe);
    M_DrawBindGamepad(4, 54, joybuse);
    M_DrawBindGamepad(5, 63, joybspeed);
    M_DrawBindGamepad(6, 72, joybstrafeleft);
    M_DrawBindGamepad(7, 81, joybstraferight);
    M_DrawBindGamepad(8, 90, joybprevweapon);
    M_DrawBindGamepad(9, 99, joybnextweapon);
    M_DrawBindGamepad(10, 108, joybmenu);
    M_DrawBindGamepad(11, 117, joybautomap);
    M_WriteTextCentered(126, "RESET", cr[CR_YELLOW]);

    M_DrawControllerName();
    M_WriteTextCentered(171, "PRESS ENTER TO BIND, DEL TO CLEAR", cr[CR_MENU_DARK1]);

    M_DrawGamepadPagesFooter("1");
}

// -----------------------------------------------------------------------------
// Gamepad settings
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_GamepadSettings_1[]=
{
    { M_MUL2, "ANALOG MOVEMENT", M_ID_Gamepad_UseAnalog,       'a' },
    { M_MUL1, "TURN SENSITIVITY", M_ID_Gamepad_TurnSensitivity, 't' },
    { M_MUL1, "MOVE SENSITIVITY", M_ID_Gamepad_MoveSensitivity, 'm' },
    { M_MUL1, "LOOK SENSITIVITY", M_ID_Gamepad_LookSensitivity, 'l' },
    { M_MUL1, "TURN AXIS", M_ID_Gamepad_AxisX,                 't' },
    { M_MUL1, "MOVE AXIS", M_ID_Gamepad_AxisY,                 'm' },
    { M_MUL1, "STRAFE AXIS", M_ID_Gamepad_AxisStrafe,          's' },
    { M_MUL1, "LOOK AXIS", M_ID_Gamepad_AxisLook,              'l' },
};

static menu_t ID_Def_GamepadSettings_1 =
{
    ITEMCOUNT(ID_Menu_GamepadSettings_1),
    &ID_Def_Controls,
    ID_Menu_GamepadSettings_1,
    M_Draw_ID_GamepadSettings_1,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static menuitem_t ID_Menu_GamepadSettings_2[]=
{
    { M_MUL2, "TURN AXIS INVERT", M_ID_Gamepad_InvertX,           't' },
    { M_MUL2, "MOVE AXIS INVERT", M_ID_Gamepad_InvertY,           'm' },
    { M_MUL2, "STRAFE AXIS INVERT", M_ID_Gamepad_InvertStrafe,    's' },
    { M_MUL2, "LOOK AXIS INVERT", M_ID_Gamepad_InvertLook,        'l' },
    { M_MUL1, "TURN DEAD ZONE", M_ID_Gamepad_DeadZoneX,           't' },
    { M_MUL1, "MOVE DEAD ZONE", M_ID_Gamepad_DeadZoneY,           'm' },
    { M_MUL1, "STRAFE DEAD ZONE", M_ID_Gamepad_DeadZoneStrafe,    's' },
    { M_MUL1, "LOOK DEAD ZONE", M_ID_Gamepad_DeadZoneLook,        'l' },
};

static menu_t ID_Def_GamepadSettings_2 =
{
    ITEMCOUNT(ID_Menu_GamepadSettings_2),
    &ID_Def_Controls,
    ID_Menu_GamepadSettings_2,
    M_Draw_ID_GamepadSettings_2,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static const char *M_GamepadAxisName (int axis, char *buf, size_t buflen)
{
    if (axis < 0)
    {
        return "OFF";
    }

    switch (axis)
    {
        case 0: return "LEFT X";
        case 1: return "LEFT Y";
        case 2: return "RIGHT X";
        case 3: return "RIGHT Y";
        case 4: return "L TRIGGER";
        case 5: return "R TRIGGER";
        default:
            break;
    }

    M_snprintf(buf, buflen, "%d", axis);
    return buf;
}

static void M_Draw_ID_GamepadSettings_1 (void)
{
    char str[16];
    const char *axis_name;

    GamepadBinds_Cur = 1;
    st_fullupdate = true;
    M_FillBackground();

    M_WriteTextCentered(9, "GAMEPAD SETTINGS", cr[CR_YELLOW]);
    M_WriteTextCentered(171, "PRESS ENTER/LEFT/RIGHT TO CHANGE", cr[CR_MENU_DARK1]);

    M_WriteTextGlow(M_ItemRightAlign(use_analog ? "ON" : "OFF"), 18, use_analog ? "ON" : "OFF",
                    use_analog ? cr[CR_GREEN] : cr[CR_RED],
                    use_analog ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(0));

    M_snprintf(str, sizeof(str), "%d", joystick_turn_sensitivity);
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(1));
    M_snprintf(str, sizeof(str), "%d", joystick_move_sensitivity);
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(2));
    M_snprintf(str, sizeof(str), "%d", joystick_look_sensitivity);
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(3));

    axis_name = M_GamepadAxisName(joystick_x_axis, str, sizeof(str));
    M_WriteTextGlow(M_ItemRightAlign(axis_name), 54, axis_name,
                    joystick_x_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                    joystick_x_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(4));
    axis_name = M_GamepadAxisName(joystick_y_axis, str, sizeof(str));
    M_WriteTextGlow(M_ItemRightAlign(axis_name), 63, axis_name,
                    joystick_y_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                    joystick_y_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(5));
    axis_name = M_GamepadAxisName(joystick_strafe_axis, str, sizeof(str));
    M_WriteTextGlow(M_ItemRightAlign(axis_name), 72, axis_name,
                    joystick_strafe_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                    joystick_strafe_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(6));
    axis_name = M_GamepadAxisName(joystick_look_axis, str, sizeof(str));
    M_WriteTextGlow(M_ItemRightAlign(axis_name), 81, axis_name,
                    joystick_look_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                    joystick_look_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(7));

    M_DrawControllerName();
    M_DrawGamepadPagesFooter("2");
}

static void M_Draw_ID_GamepadSettings_2 (void)
{
    char str[16];

    GamepadBinds_Cur = 2;
    st_fullupdate = true;
    M_FillBackground();

    M_WriteTextCentered(9, "GAMEPAD SETTINGS", cr[CR_YELLOW]);
    M_WriteTextCentered(171, "PRESS ENTER/LEFT/RIGHT TO CHANGE", cr[CR_MENU_DARK1]);

    M_WriteTextGlow(M_ItemRightAlign(joystick_x_invert ? "ON" : "OFF"), 18, joystick_x_invert ? "ON" : "OFF",
                    joystick_x_invert ? cr[CR_GREEN] : cr[CR_RED],
                    joystick_x_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(0));
    M_WriteTextGlow(M_ItemRightAlign(joystick_y_invert ? "ON" : "OFF"), 27, joystick_y_invert ? "ON" : "OFF",
                    joystick_y_invert ? cr[CR_GREEN] : cr[CR_RED],
                    joystick_y_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(1));
    M_WriteTextGlow(M_ItemRightAlign(joystick_strafe_invert ? "ON" : "OFF"), 36, joystick_strafe_invert ? "ON" : "OFF",
                    joystick_strafe_invert ? cr[CR_GREEN] : cr[CR_RED],
                    joystick_strafe_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(2));
    M_WriteTextGlow(M_ItemRightAlign(joystick_look_invert ? "ON" : "OFF"), 45, joystick_look_invert ? "ON" : "OFF",
                    joystick_look_invert ? cr[CR_GREEN] : cr[CR_RED],
                    joystick_look_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(3));

    M_snprintf(str, sizeof(str), "%d", joystick_x_dead_zone);
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(4));
    M_snprintf(str, sizeof(str), "%d", joystick_y_dead_zone);
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(5));
    M_snprintf(str, sizeof(str), "%d", joystick_strafe_dead_zone);
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(6));
    M_snprintf(str, sizeof(str), "%d", joystick_look_dead_zone);
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(7));

    M_DrawControllerName();
    M_DrawGamepadPagesFooter("3");
}

static void M_ID_Gamepad_UseAnalog (int choice)       { use_analog ^= 1; }
static void M_ID_Gamepad_TurnSensitivity (int choice) { joystick_turn_sensitivity = M_INT_Slider(joystick_turn_sensitivity, 0, 20, choice, true); }
static void M_ID_Gamepad_MoveSensitivity (int choice) { joystick_move_sensitivity = M_INT_Slider(joystick_move_sensitivity, 0, 20, choice, true); }
static void M_ID_Gamepad_LookSensitivity (int choice) { joystick_look_sensitivity = M_INT_Slider(joystick_look_sensitivity, 0, 20, choice, true); }
static void M_ID_Gamepad_AxisX (int choice)           { joystick_x_axis = M_INT_Slider(joystick_x_axis, -1, 7, choice, true); }
static void M_ID_Gamepad_AxisY (int choice)           { joystick_y_axis = M_INT_Slider(joystick_y_axis, -1, 7, choice, true); }
static void M_ID_Gamepad_AxisStrafe (int choice)      { joystick_strafe_axis = M_INT_Slider(joystick_strafe_axis, -1, 7, choice, true); }
static void M_ID_Gamepad_AxisLook (int choice)        { joystick_look_axis = M_INT_Slider(joystick_look_axis, -1, 7, choice, true); }
static void M_ID_Gamepad_InvertX (int choice)         { joystick_x_invert ^= 1; }
static void M_ID_Gamepad_InvertY (int choice)         { joystick_y_invert ^= 1; }
static void M_ID_Gamepad_InvertStrafe (int choice)    { joystick_strafe_invert ^= 1; }
static void M_ID_Gamepad_InvertLook (int choice)      { joystick_look_invert ^= 1; }
static void M_ID_Gamepad_DeadZoneX (int choice)       { joystick_x_dead_zone = M_INT_Slider(joystick_x_dead_zone, 0, 100, choice, true); }
static void M_ID_Gamepad_DeadZoneY (int choice)       { joystick_y_dead_zone = M_INT_Slider(joystick_y_dead_zone, 0, 100, choice, true); }
static void M_ID_Gamepad_DeadZoneStrafe (int choice)  { joystick_strafe_dead_zone = M_INT_Slider(joystick_strafe_dead_zone, 0, 100, choice, true); }
static void M_ID_Gamepad_DeadZoneLook (int choice)    { joystick_look_dead_zone = M_INT_Slider(joystick_look_dead_zone, 0, 100, choice, true); }

// -----------------------------------------------------------------------------
// Widget settings
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Widgets[]=
{
    { M_MUL2, "WIDGETS FONT",          M_ID_Widget_Font,      'w' },
    { M_MUL2, "COLOR SCHEME",          M_ID_Widget_Colors,    'c' },
    { M_MUL2, "PLACEMENT",             M_ID_Widget_Placement, 'p' },
    { M_MUL2, "ALIGNMENT",             M_ID_Widget_Alignment, 'a' },
    { M_MUL2, "KIS STATS/FRAGS",       M_ID_Widget_KIS,       'k' },
    { M_MUL2, "- STATS FORMAT",        M_ID_Widget_KIS_Format,'s' },
    { M_MUL2, "- SHOW ITEMS",          M_ID_Widget_KIS_Items, 'i' },
    { M_MUL2, "LEVEL/DM TIMER",        M_ID_Widget_Time,      'l' },
    { M_MUL2, "TOTAL TIME",            M_ID_Widget_TotalTime, 't' },
    { M_MUL2, "LEVEL NAME",            M_ID_Widget_LevelName, 'l' },
    { M_MUL2, "PLAYER COORDS",         M_ID_Widget_Coords,    'p' },
    { M_MUL2, "PLAYER SPEED",          M_ID_Widget_Speed,     's' },
    { M_MUL2, "RENDER COUNTERS",       M_ID_Widget_Render,    'r' },
    { M_MUL2, "TARGET'S HEALTH",       M_ID_Widget_Health,    't' },
};

static menu_t ID_Def_Widgets =
{
    ITEMCOUNT(ID_Menu_Widgets),
    &ID_Def_Main,
    ID_Menu_Widgets,
    M_Draw_ID_Widgets,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_Widgets (int choice)
{
    M_SetupNextMenu (&ID_Def_Widgets);
}

static void M_Draw_ID_Widgets (void)
{
    char str[32];

    M_WriteTextCentered(9, "WIDGETS", cr[CR_YELLOW]);

    // Widgets font
    sprintf(str, widget_font ? "DSDA" : "DEFAULT");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        widget_font ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_font ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Color scheme
    sprintf(str, widget_scheme == 1 ? "INTER"  :
                 widget_scheme == 2 ? "CRISPY" :
                 widget_scheme == 3 ? "WOOF"   :
                 widget_scheme == 4 ? "DSDA"   : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        widget_scheme ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_scheme ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(1));

    // Placement
    sprintf(str, widget_location ? "TOP" : "BOTTOM");
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        cr[CR_GREEN],
                            cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(2));

    // Alignment
    sprintf(str, widget_alignment == 1 ? "STATUS BAR" :
                 widget_alignment == 2 ? "AUTO" : "LEFT");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        widget_alignment ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_alignment ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(3));

    // K/I/S stats
    sprintf(str, widget_kis == 1 ? "ALWAYS"  :
                 widget_kis == 2 ? "AUTOMAP" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        widget_kis ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_kis ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(4));

    // Stats format
    sprintf(str, widget_kis_format == 1 ? "REMAINING" :
                 widget_kis_format == 2 ? "PERCENT" : 
                 widget_kis_format == 3 ? "COUNT" : "RATIO");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        widget_kis_format ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_kis_format ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Show items
    sprintf(str, widget_kis_items == 1 ? "ON" :
                 widget_kis_items == 2 ? "AUTOMAP" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        widget_kis_items ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_kis_items ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Level/DM timer
    sprintf(str, widget_time == 1 ? "ALWAYS / NO CS"  :
                 widget_time == 2 ? "AUTOMAP / NO CS" :
                 widget_time == 3 ? "ALWAYS / CS"     :
                 widget_time == 4 ? "AUTOMAP / CS"    : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        widget_time ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_time ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Total time
    sprintf(str, widget_totaltime == 1 ? "ALWAYS / NO CS"  :
                 widget_totaltime == 2 ? "AUTOMAP / NO CS" :
                 widget_totaltime == 3 ? "ALWAYS / CS"     :
                 widget_totaltime == 4 ? "AUTOMAP / CS"    : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        widget_totaltime ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_totaltime ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));
    // Level name
    sprintf(str, widget_levelname ? "ALWAYS" : "AUTOMAP");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        widget_levelname ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_levelname ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));
    // Player coords
    sprintf(str, widget_coords == 1 ? "ALWAYS"  :
                 widget_coords == 2 ? "AUTOMAP" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        widget_coords ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_coords ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Player speed
    sprintf(str, widget_speed ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        widget_speed ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_speed ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Rendering counters
    sprintf(str, widget_render ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        widget_render ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_render ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Target's health
    sprintf(str, widget_health == 1 ? "TOP" :
                 widget_health == 2 ? "TOP+NAME" :
                 widget_health == 3 ? "BOTTOM" :
                 widget_health == 4 ? "BOTTOM+NAME" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        widget_health ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_health ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));
}

static void M_ID_Widget_Font (int choice)
{
    widget_font ^= 1;
    CT_InitWidgetDrawingFuncs();
}

static void M_ID_Widget_Colors (int choice)
{
    widget_scheme = M_INT_Slider(widget_scheme, 0, 4, choice, false);
}

static void M_ID_Widget_Placement (int choice)
{
    widget_location ^= 1;
}

static void M_ID_Widget_Alignment (int choice)
{
    widget_alignment = M_INT_Slider(widget_alignment, 0, 2, choice, false);
}

static void M_ID_Widget_KIS (int choice)
{
    widget_kis = M_INT_Slider(widget_kis, 0, 2, choice, false);
}

static void M_ID_Widget_KIS_Format (int choice)
{
    widget_kis_format = M_INT_Slider(widget_kis_format, 0, 3, choice, false);
}

static void M_ID_Widget_KIS_Items (int choice)
{
    widget_kis_items = M_INT_Slider(widget_kis_items, 0, 2, choice, false);
}

static void M_ID_Widget_Time (int choice)
{
    widget_time = M_INT_Slider(widget_time, 0, 4, choice, false);
}

static void M_ID_Widget_TotalTime (int choice)
{
    widget_totaltime = M_INT_Slider(widget_totaltime, 0, 4, choice, false);
}

static void M_ID_Widget_LevelName (int choice)
{
    widget_levelname ^= 1;
}

static void M_ID_Widget_Coords (int choice)
{
    widget_coords = M_INT_Slider(widget_coords, 0, 2, choice, false);
}

static void M_ID_Widget_Speed (int choice)
{
    widget_speed ^= 1;
}

static void M_ID_Widget_Render (int choice)
{
    widget_render ^= 1;
}

static void M_ID_Widget_Health (int choice)
{
    widget_health = M_INT_Slider(widget_health, 0, 4, choice, false);
}

static void M_ID_Automap_Colors (int choice)
{
    automap_scheme = M_INT_Slider(automap_scheme, 0, 3, choice, false);
}

// -----------------------------------------------------------------------------
// Automap settings
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Automap[]=
{
    { M_MUL2, "COLOR SCHEME",          M_ID_Automap_Colors,   'c' },
    { M_MUL2, "LINE SMOOTHING",        M_ID_Automap_Smooth,   'l' },
    { M_MUL1, "LINE THICKNESS",        M_ID_Automap_Thick,    'l' },
    { M_MUL2, "SQUARE ASPECT RATIO",   M_ID_Automap_Square,   's' },
    { M_MUL2, "MARK SECRET SECTORS",   M_ID_Automap_Secrets,  'm' },
    { M_MUL2, "BLINKING LOCKED DOORS", M_ID_Automap_Blink,    'b' },
    { M_MUL2, "ROTATE MODE",           M_ID_Automap_Rotate,   'r' },
    { M_MUL2, "OVERLAY MODE",          M_ID_Automap_Overlay,  'o' },
    { M_INPT, "OVERLAY SHADING LEVEL", M_ID_Automap_Shading,  'o', &M_ID_Automap_Shading_Input },
    { M_MUL2, "MOUSE PANNING MODE",    M_ID_Automap_Pan,      'm' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "SHOW MINIMAP",          M_ID_Automap_MiniShow,    's' },
    { M_MUL1, "MINIMAP SIZE",          M_ID_Automap_MiniSize,    'm' },
    { M_MUL1, "LINE THICKNESS",        M_ID_Automap_MiniThick,   'l' },
    { M_INPT, "SHADING LEVEL",         M_ID_Automap_MiniShading, 'b', &M_ID_Automap_MiniShading_Input },
    { M_MUL1, "ZOOM LEVEL",            M_ID_Automap_MiniZoom,    'z' },
};

static menu_t ID_Def_Automap =
{
    ITEMCOUNT(ID_Menu_Automap),
    &ID_Def_Main,
    ID_Menu_Automap,
    M_Draw_ID_Automap,
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_Choose_ID_Automap (int choice)
{
    M_SetupNextMenu (&ID_Def_Automap);
}

static void M_Draw_ID_Automap (void)
{
    char str[32];
    const char *thickness[] = {
        "DEFAULT","2X","3X","4X","5X","6X","AUTO"
    };
    const char *size[] = {
        "UNKNOWN","SMALLEST","SMALLER","SMALL","MEDIUM","BIG","BIGGER","BIGGEST"
    };

    M_WriteTextCentered(9, "AUTOMAP", cr[CR_YELLOW]);

    // Color scheme
    sprintf(str, automap_scheme == 1 ? "BOOM" :
                 automap_scheme == 2 ? "REMASTER" :
                 automap_scheme == 3 ? "JAGUAR" :
                                       "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        automap_scheme ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_scheme ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Line smoothing
    sprintf(str, automap_smooth ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        automap_smooth ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_smooth ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Line thickness
    sprintf(str, "%s", thickness[automap_thick]);
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        automap_thick ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_thick ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // Square aspect ratio
    sprintf(str, automap_square ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        automap_square ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_square ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    // Mark secret sectors
    sprintf(str, automap_secrets == 1 ? "REVEALED" :
                 automap_secrets == 2 ? "ALWAYS" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        automap_secrets ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_secrets ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));

    // Blinking locked doors
    sprintf(str, automap_blink ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        automap_blink ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_blink ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Rotate mode
    sprintf(str, automap_rotate ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        automap_rotate ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_rotate ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Overlay mode
    sprintf(str, automap_overlay ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        automap_overlay ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_overlay ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Overlay shading level
    sprintf(str,"%d", automap_shading);
    M_DrawNumericItem(8, 90, str,
                        !automap_overlay ? cr[CR_DARKRED] :
                         automap_shading ==  0 ? cr[CR_RED] :
                         automap_shading == 12 ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !automap_overlay ? cr[CR_RED_BRIGHT] :
                             automap_shading ==  0 ? cr[CR_RED_BRIGHT] :
                             automap_shading == 12 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mouse panning mode
    sprintf(str, automap_mouse_pan ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        automap_mouse_pan ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_mouse_pan ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    M_WriteTextCentered(108, "MINIMAP", cr[CR_YELLOW]);

    // Show minimap
    sprintf(str, automap_mini ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        automap_mini ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_mini ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Minimap size
    sprintf(str,"%s", size[automap_mini_size]);
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        !automap_mini ? cr[CR_DARKRED] :
                         (automap_mini_size == 1 || automap_mini_size == 7) ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !automap_mini ? cr[CR_RED_BRIGHT] :
                             (automap_mini_size == 1 || automap_mini_size == 7) ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(12));

    // Line thickness
    sprintf(str, "%s", thickness[automap_mini_thick]);
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                       !automap_mini ? cr[CR_DARKRED] :
                        automap_mini_thick ? cr[CR_GREEN] : cr[CR_DARKRED],
                           !automap_mini ? cr[CR_RED_BRIGHT] :
                            automap_mini_thick ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Shading level
    sprintf(str,"%d", automap_mini_shading);
    M_DrawNumericItem(14, 144, str,
                        !automap_mini ? cr[CR_DARKRED] :
                         automap_mini_shading == 0 ? cr[CR_RED] :
                         (automap_mini_shading == 1 || automap_mini_shading == 13) ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !automap_mini ? cr[CR_RED_BRIGHT] :
                             automap_mini_shading == 0 ? cr[CR_RED_BRIGHT] :
                             (automap_mini_shading == 1 || automap_mini_shading == 13) ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Zoom level
    sprintf(str, automap_mini_zoom ? "FIXED" : "TRACKING");
    M_WriteTextGlow(M_ItemRightAlign(str), 153, str,
                        !automap_mini ? cr[CR_DARKRED] : cr[CR_GREEN],
                            !automap_mini ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(15));
}

static void M_ID_Automap_Smooth (int choice)
{
    automap_smooth ^= 1;
    AM_SetdrawFline();
}

static void M_ID_Automap_Thick (int choice)
{
    automap_thick = M_INT_Slider(automap_thick, 0, 6, choice, false);
}

static void M_ID_Automap_Square (int choice)
{
    automap_square ^= 1;
}

static void M_ID_Automap_Secrets (int choice)
{
    automap_secrets = M_INT_Slider(automap_secrets, 0, 2, choice, false);
}

static void M_ID_Automap_Blink (int choice)
{
    automap_blink ^= 1;
}

static void M_ID_Automap_Rotate (int choice)
{
    automap_rotate ^= 1;
}

static void M_ID_Automap_Overlay (int choice)
{
    automap_overlay ^= 1;
}

static void M_ID_Automap_Shading (int choice)
{
    automap_shading = M_INT_Slider(automap_shading, 0, 12, choice, true);
}

static void M_ID_Automap_Pan (int choice)
{
    automap_mouse_pan ^= 1;
}

static void M_ID_Automap_MiniShow (int choice)
{
    automap_mini ^= 1;
}

static void M_ID_Automap_MiniSize (int choice)
{
    automap_mini_size = M_INT_Slider(automap_mini_size, 1, 7, choice, true);
}

static void M_ID_Automap_MiniThick (int choice)
{
    automap_mini_thick = M_INT_Slider(automap_mini_thick, 0, 6, choice, false);
}

static void M_ID_Automap_MiniShading (int choice)
{
    automap_mini_shading = M_INT_Slider(automap_mini_shading, 0, 13, choice, true);
}

static void M_ID_Automap_MiniZoom (int choice)
{
    automap_mini_zoom ^= 1;
}

// -----------------------------------------------------------------------------
// Gameplay features 1
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Gameplay_1[]=
{
    { M_MUL1, "BRIGHTMAPS",                  M_ID_Brightmaps,        'b' },
    { M_MUL2, "TRANSLUCENCY",                M_ID_Translucency,      't' },
    { M_MUL1, "FAKE CONTRAST",               M_ID_FakeContrast,      'f' },
    { M_MUL1, "SPRITE LIGHTING",             M_ID_SpriteLighting,    's' },
    { M_MUL1, "SPRITE SHADOWS",              M_ID_SpriteShadows,     's' },
    { M_MUL1, "PALETTE FADING EFFECT",       M_ID_SmoothPalette,     'p' },
    { M_MUL2, "FUZZ EFFECT",                 M_ID_ImprovedFuzz,      'f' },
    { M_MUL1, "COLORED BLOOD",               M_ID_ColoredBlood,      'c' },
    { M_MUL1, "LIQUIDS ANIMATION",           M_ID_SwirlingLiquids,   'l' },
    { M_MUL1, "INVULNERABILITY AFFECTS SKY", M_ID_InvulSky,          'i' },
    { M_MUL1, "SKY DRAWING MODE",            M_ID_LinearSky,         's' },
    { M_MUL1, "RANDOMLY MIRRORED CORPSES",   M_ID_FlipCorpses,       'r' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "SHAPE",                       M_ID_Crosshair,         's' },
    { M_MUL2, "INDICATION",                  M_ID_CrosshairColor,    'i' },
    { M_MUL2, "", /* < SCROLL PAGES >*/      M_ScrollGameplay,       's' },
};

static menu_t ID_Def_Gameplay_1 =
{
    ITEMCOUNT(ID_Menu_Gameplay_1),
    &ID_Def_Main,
    ID_Menu_Gameplay_1,
    M_Draw_ID_Gameplay_1,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Gameplay_1 (void)
{
    char str[32];
    Gameplay_Cur = 0;

    M_WriteTextCentered(9, "VISUAL", cr[CR_YELLOW]);

    // Brightmaps
    sprintf(str, vis_brightmaps ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        vis_brightmaps ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_brightmaps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Translucency
    sprintf(str, vis_translucency == 1 ? "ADDITIVE" :
                 vis_translucency == 2 ? "BLENDING" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        vis_translucency ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_translucency ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Fake contrast
    sprintf(str, vis_fake_contrast ? "ORIGINAL" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        vis_fake_contrast ? cr[CR_DARKRED] : cr[CR_GREEN],
                            vis_fake_contrast ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(2));

    // Sprite lighting
    sprintf(str, vis_sprite_light ? "PER-COLUMN" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        vis_sprite_light ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_sprite_light ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    // Sprite shadows
    sprintf(str, vis_sprite_shadows ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        vis_sprite_shadows ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_sprite_shadows ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));

    // Palette fading effect
    sprintf(str, vis_smooth_palette ? "SMOOTH" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        vis_smooth_palette ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_smooth_palette ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Fuzz effect
    sprintf(str, vis_improved_fuzz == 1 ? "IMPROVED" :
                 vis_improved_fuzz == 2 ? "TRANSLUCENT" :
                 vis_improved_fuzz == 3 ? "GRAYSCALED" :
                 vis_improved_fuzz == 4 ? "UNSCALED" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        vis_improved_fuzz ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_improved_fuzz ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Colored blood and corpses
    sprintf(str, vis_colored_blood == 1 ? "GREEN/BLUE ONLY" :
                 vis_colored_blood == 2 ? "ALL" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        vis_colored_blood ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_colored_blood ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Liquids animation
    sprintf(str, vis_swirling_liquids ? "IMPROVED" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        vis_swirling_liquids ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_swirling_liquids ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Invulnerability affects sky
    sprintf(str, vis_invul_sky ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        vis_invul_sky ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_invul_sky ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Sky drawing mode
    sprintf(str, vis_linear_sky == 1 ? "LINEAR" :
                 vis_linear_sky == 2 ? "CYLINDRICAL" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        vis_linear_sky ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_linear_sky ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Randomly mirrored corpses
    sprintf(str, vis_flip_corpses ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        vis_flip_corpses ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_flip_corpses ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    M_WriteTextCentered(126, "CROSSHAIR", cr[CR_YELLOW]);

    // Crosshair shape
    sprintf(str, xhair_draw == 1 ? "CROSS 1" :
                 xhair_draw == 2 ? "CROSS 2" :
                 xhair_draw == 3 ? "X" :
                 xhair_draw == 4 ? "CIRCLE" :
                 xhair_draw == 5 ? "ANGLE" :
                 xhair_draw == 6 ? "TRIANGLE" :
                 xhair_draw == 7 ? "DOT" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        xhair_draw ? cr[CR_GREEN] : cr[CR_DARKRED],
                            xhair_draw ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Crosshair indication
    sprintf(str, xhair_color == 1 ? "HEALTH" :
                 xhair_color == 2 ? "TARGET HIGHLIGHT" :
                 xhair_color == 3 ? "TARGET HIGHLIGHT+HEALTH" : "STATIC");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        xhair_color ? cr[CR_GREEN] : cr[CR_DARKRED],
                            xhair_color ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 153, 15, "1/3");
}

static void M_ID_Brightmaps (int choice)
{
    vis_brightmaps ^= 1;
}

static void M_ID_Translucency (int choice)
{
    vis_translucency = M_INT_Slider(vis_translucency, 0, 2, choice, false);
}

static void M_ID_FakeContrast (int choice)
{
    vis_fake_contrast ^= 1;
    // [crispy] re-calculate fake contrast
    P_SegLengths(true);
}

static void M_ID_SpriteLighting (int choice)
{
    vis_sprite_light ^= 1;
}

static void M_ID_SpriteShadows (int choice)
{
    vis_sprite_shadows ^= 1;
}

static void M_ID_SmoothPalette (int choice)
{
    vis_smooth_palette ^= 1;
}

static void M_ID_ImprovedFuzz (int choice)
{
    vis_improved_fuzz = M_INT_Slider(vis_improved_fuzz, 0, 4, choice, false);
}

static void M_ID_ColoredBlood (int choice)
{
    vis_colored_blood = M_INT_Slider(vis_colored_blood, 0, 2, choice, false);
}

static void M_ID_SwirlingLiquids (int choice)
{
    vis_swirling_liquids ^= 1;
    // [JN] Re-init animation sequences.
    P_InitPicAnims();
}

static void M_ID_InvulSky (int choice)
{
    vis_invul_sky ^= 1;
}

static void M_ID_LinearSky (int choice)
{
    vis_linear_sky = M_INT_Slider(vis_linear_sky, 0, 2, choice, false);
}

static void M_ID_FlipCorpses (int choice)
{
    vis_flip_corpses ^= 1;
}

static void M_ID_Crosshair (int choice)
{
    xhair_draw = M_INT_Slider(xhair_draw, 0, 7, choice, false);
}

static void M_ID_CrosshairColor (int choice)
{
    xhair_color = M_INT_Slider(xhair_color, 0, 3, choice, false);
}

// -----------------------------------------------------------------------------
// Gameplay features 2
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Gameplay_2[]=
{
    { M_MUL1, "FULL SCREEN LAYOUT",            M_ID_Layout,            'l' },
    { M_MUL1, "COLORED ELEMENTS",              M_ID_ColoredSTBar,      'c' },
    { M_MUL1, "SHOW NEGATIVE HEALTH",          M_ID_NegativeHealth,    's' },
    { M_MUL1, "BLINK MISSING KEYS",            M_ID_BlinkingKeys,      'b' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "SFX ATTENUATION AXISES",        M_ID_ZAxisSfx,          's' },
    { M_MUL1, "PLAY SOUNDS IN FULL LENGTH",    M_ID_FullSounds,        'p' },
    { M_MUL1, "SOUND OF CRUSHED CORPSE",       M_ID_SndOfCrushedCorpse,'s' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "CORPSES SLIDING FROM LEDGES",   M_ID_Torque,            'c' },
    { M_MUL1, "POINT-BLANK SSG TEAR MONSTERS", M_ID_SSGTearMonsters,   'p' },
    { M_MUL1, "ITEMS ARE TOSSED WHEN DROPPED", M_ID_TossDrop,          'i' },
    { M_MUL2, "FLOATING POWERUPS AMPLITUDE",   M_ID_FloatingPowerups,  'f' },
    { M_MUL2, "WEAPON BOBBING",                M_ID_WeaponAlignment,   'w' },
    { M_MUL1, "IMITATE PLAYER'S BREATHING",    M_ID_Breathing,         'i' },
    { M_MUL2, "", /* < SCROLL PAGES >*/        M_ScrollGameplay,       's' },
};

static menu_t ID_Def_Gameplay_2 =
{
    ITEMCOUNT(ID_Menu_Gameplay_2),
    &ID_Def_Main,
    ID_Menu_Gameplay_2,
    M_Draw_ID_Gameplay_2,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Gameplay_2 (void)
{
    char str[32];
    Gameplay_Cur = 1;

    M_WriteTextCentered(9, "STATUS BAR", cr[CR_YELLOW]);

    // Full screen layout
    sprintf(str, st_fullscreen_layout == 1 ? "REMASTER" :
                 st_fullscreen_layout == 2 ? "D64"  : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        st_fullscreen_layout ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_fullscreen_layout ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Colored elements
    sprintf(str, st_colored_stbar ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        st_colored_stbar ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_colored_stbar ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Show negative health
    sprintf(str, st_negative_health ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        st_negative_health ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_negative_health ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // Blink missing keys
    sprintf(str, st_blinking_keys ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        st_blinking_keys ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_blinking_keys ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    M_WriteTextCentered(54, "AUDIBLE", cr[CR_YELLOW]);

    // Sfx attenuation axises
    sprintf(str, aud_z_axis_sfx ? "X/Y/Z" : "X/Y");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        aud_z_axis_sfx ? cr[CR_GREEN] : cr[CR_DARKRED],
                            aud_z_axis_sfx ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Play sounds in full length
    sprintf(str, aud_full_sounds ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        aud_full_sounds ? cr[CR_GREEN] : cr[CR_DARKRED],
                            aud_full_sounds ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Sound of crushed corpse
    sprintf(str, aud_crushed_corpse ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        aud_crushed_corpse ? cr[CR_GREEN] : cr[CR_DARKRED],
                            aud_crushed_corpse ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    M_WriteTextCentered(90, "PHYSICAL", cr[CR_YELLOW]);

    // Corpses sliding from ledges
    sprintf(str, phys_torque ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        phys_torque ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_torque ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Point-blank SSG tear monsters
    sprintf(str, phys_ssg_tear_monsters ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        phys_ssg_tear_monsters ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_ssg_tear_monsters ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Items are tossed when dropped
    sprintf(str, phys_toss_drop ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        phys_toss_drop ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_toss_drop ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Floating powerups amplitude
    sprintf(str, phys_floating_powerups == 1 ? "LOW" :
                 phys_floating_powerups == 2 ? "MIDDLE" :
                 phys_floating_powerups == 3 ? "HIGH" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        phys_floating_powerups ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_floating_powerups ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Weapon bobbing
    sprintf(str, phys_weapon_alignment == 1 ? "BOBBING" :
                 phys_weapon_alignment == 2 ? "CENTERED" :
                 phys_weapon_alignment == 3 ? "IMPROVED" :
                 phys_weapon_alignment == 4 ? "IMPROVED BOBBING" :
                 phys_weapon_alignment == 5 ? "IMPROVED CENTERED" : "ORIGINAL");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        phys_weapon_alignment ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_weapon_alignment ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Imitate player's breathing
    sprintf(str, phys_breathing ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        phys_breathing ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_breathing ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 153, 15, "2/3");
}

static void M_ID_Layout (int choice)
{
    st_fullscreen_layout = M_INT_Slider(st_fullscreen_layout, 0, 2, choice, false);
}

static void M_ID_ColoredSTBar (int choice)
{
    st_colored_stbar ^= 1;
}

static void M_ID_NegativeHealth (int choice)
{
    st_negative_health ^= 1;
}

static void M_ID_BlinkingKeys (int choice)
{
    st_blinking_keys ^= 1;
}

static void M_ID_ZAxisSfx (int choice)
{
    aud_z_axis_sfx ^= 1;
}

static void M_ID_FullSounds (int choice)
{
    aud_full_sounds ^= 1;

    // [crispy] weapon sound sources
    for (int i = 0 ; i < MAXPLAYERS ; i++)
    {
        if (playeringame[i])
        {
            players[i].so = Crispy_PlayerSO(i);
        }
    }
}

static void M_ID_SndOfCrushedCorpse (int choice)
{
    aud_crushed_corpse ^= 1;
}

static void M_ID_Torque (int choice)
{
    phys_torque ^= 1;
}

static void M_ID_SSGTearMonsters(int choice)
{
    phys_ssg_tear_monsters ^= 1;
}

static void M_ID_TossDrop(int choice)
{
    phys_toss_drop ^= 1;
}

static void M_ID_FloatingPowerups(int choice)
{
    phys_floating_powerups = M_INT_Slider(phys_floating_powerups, 0, 3, choice, false);
}

static void M_ID_WeaponAlignment (int choice)
{
    phys_weapon_alignment = M_INT_Slider(phys_weapon_alignment, 0, 5, choice, false);
}

static void M_ID_Breathing (int choice)
{
    phys_breathing ^= 1;
}

// -----------------------------------------------------------------------------
// Gameplay features 3
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Gameplay_3[]=
{
    { M_MUL2, "DEFAULT SKILL LEVEL",      M_ID_DefaulSkill,       'd' },
    { M_MUL2, "REPORT REVEALED SECRETS",  M_ID_RevealedSecrets,   'r' },
    { M_MUL1, "FLIP LEVELS HORIZONTALLY", M_ID_FlipLevels,        'f' },
    { M_MUL2, "ON DEATH ACTION",          M_ID_OnDeathAction,     'o' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "SHOW DEMO TIMER",          M_ID_DemoTimer,         's' },
    { M_MUL1, "TIMER DIRECTION",          M_ID_TimerDirection,    't' },
    { M_MUL1, "SHOW PROGRESS BAR",        M_ID_ProgressBar,       's' },
    { M_MUL1, "PLAY INTERNAL DEMOS",      M_ID_InternalDemos,     'p' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "PISTOL START GAME MODE",   M_ID_PistolStart,       'p' },
    { M_MUL1, "IMPROVED HIT DETECTION",   M_ID_BlockmapFix,       'i' },
    { M_MUL2, "VERTICAL AIMING",          M_ID_VerticalAiming,    'v' },
    { M_MUL2, "AUTOMATIC STRAFE 50",      M_ID_AutomaticSR50,     'a' },
    { M_MUL2, "INTERCEPTS OVERFLOW",      M_ID_InterceptsOverflow,'i' },
    { M_MUL2, "", /* < SCROLL PAGES >*/   M_ScrollGameplay,       's' },
};

static menu_t ID_Def_Gameplay_3 =
{
    ITEMCOUNT(ID_Menu_Gameplay_3),
    &ID_Def_Main,
    ID_Menu_Gameplay_3,
    M_Draw_ID_Gameplay_3,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Gameplay_3 (void)
{
    char str[32];
    Gameplay_Cur = 2;

    M_WriteTextCentered(9, "GAMEPLAY", cr[CR_YELLOW]);

    // Default skill level
    DEH_snprintf(str, sizeof(str), "%s", DefSkillName[gp_default_skill]);
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        gp_default_skill == 0 ? cr[CR_OLIVE] :
                        gp_default_skill == 1 ? cr[CR_DARKGREEN] :
                        gp_default_skill == 2 ? cr[CR_GREEN] :
                        gp_default_skill == 3 ? cr[CR_YELLOW] :
                        gp_default_skill == 4 ? cr[CR_ORANGE] : cr[CR_RED],
                            gp_default_skill == 0 ? cr[CR_OLIVE_BRIGHT] :
                            gp_default_skill == 1 ? cr[CR_DARKGREEN_BRIGHT] :
                            gp_default_skill == 2 ? cr[CR_GREEN_BRIGHT] :
                            gp_default_skill == 3 ? cr[CR_YELLOW_BRIGHT] :
                            gp_default_skill == 4 ? cr[CR_ORANGE_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Report revealed secrets
    sprintf(str, gp_revealed_secrets == 1 ? "TOP" :
                 gp_revealed_secrets == 2 ? "CENTERED" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        gp_revealed_secrets ? cr[CR_GREEN] : cr[CR_DARKRED],
                            gp_revealed_secrets ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Flip levels horizontally
    sprintf(str, gp_flip_levels ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        gp_flip_levels ? cr[CR_GREEN] : cr[CR_DARKRED],
                            gp_flip_levels ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // On death action
    sprintf(str, gp_death_use_action == 1 ? "LAST SAVE" :
                 gp_death_use_action == 2 ? "NOTHING" : "DEFAULT");
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        gp_death_use_action ? cr[CR_GREEN] : cr[CR_DARKRED],
                            gp_death_use_action ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    M_WriteTextCentered(54, "DEMOS", cr[CR_YELLOW]);

    // Demo timer
    sprintf(str, demo_timer == 1 ? "PLAYBACK" : 
                 demo_timer == 2 ? "RECORDING" : 
                 demo_timer == 3 ? "ALWAYS" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        demo_timer ? cr[CR_GREEN] : cr[CR_DARKRED],
                            demo_timer ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Timer direction
    sprintf(str, demo_timerdir ? "BACKWARD" : "FORWARD");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        demo_timer ? cr[CR_GREEN] : cr[CR_DARKRED],
                            demo_timer ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Progress bar
    sprintf(str, demo_bar ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        demo_bar ? cr[CR_GREEN] : cr[CR_DARKRED],
                            demo_bar ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Play internal demos
    sprintf(str, demo_internal ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        demo_internal ? cr[CR_DARKRED] : cr[CR_GREEN],
                            demo_internal ?  cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(8));

    M_WriteTextCentered(99, "COMPATIBILITY-BREAKING", cr[CR_YELLOW]);

    // Pistol start game mode
    sprintf(str, compat_pistol_start ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        compat_pistol_start ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_pistol_start ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Improved hit detection
    sprintf(str, compat_blockmap_fix ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        compat_blockmap_fix ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_blockmap_fix ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Vertical aiming
    sprintf(str, compat_vertical_aiming == 1 ? "DIRECT" :
                 compat_vertical_aiming == 2 ? "BOTH" : "AUTOAIM");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        compat_vertical_aiming ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_vertical_aiming ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Automatic strafe 50
    sprintf(str, compat_auto_sr50 ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        compat_auto_sr50 ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_auto_sr50 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Intercepts overflow
    sprintf(str, compat_intercepts ? "DISABLED" : "ENABLED");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        compat_intercepts ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_intercepts ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 153, 15, "3/3");
}

static void M_ID_DefaulSkill (int choice)
{
    gp_default_skill = M_INT_Slider(gp_default_skill, 0, 4, choice, false);
    // [JN] Set new skill in skill level menu.
    NewDef.lastOn = gp_default_skill;
}

static void M_ID_PistolStart (int choice)
{
    compat_pistol_start ^= 1;
}

static void M_ID_RevealedSecrets (int choice)
{
    gp_revealed_secrets = M_INT_Slider(gp_revealed_secrets, 0, 2, choice, false);
}

static void M_ID_FlipLevels (int choice)
{
    gp_flip_levels ^= 1;

    // Redraw game screen
    R_ExecuteSetViewSize();

    // Update stereo separation
    S_UpdateStereoSeparation();
}

static void M_ID_OnDeathAction (int choice)
{
    gp_death_use_action = M_INT_Slider(gp_death_use_action, 0, 2, choice, false);
}

static void M_ID_DemoTimer (int choice)
{
    demo_timer = M_INT_Slider(demo_timer, 0, 3, choice, false);
}

static void M_ID_TimerDirection (int choice)
{
    demo_timerdir ^= 1;
}

static void M_ID_ProgressBar (int choice)
{
    demo_bar ^= 1;

    // [JN] Redraw status bar to possibly 
    // clean up remainings of progress bar.
    st_fullupdate = true;
}

static void M_ID_InternalDemos (int choice)
{
    demo_internal ^= 1;
}

static void M_ID_BlockmapFix (int choice)
{
    compat_blockmap_fix ^= 1;
}

static void M_ID_VerticalAiming (int choice)
{
    compat_vertical_aiming = M_INT_Slider(compat_vertical_aiming, 0, 2, choice, false);
}

static void M_ID_AutomaticSR50 (int choice)
{
    compat_auto_sr50 ^= 1;
    G_SetSideMove();
}

static void M_ID_InterceptsOverflow (int choice)
{
    compat_intercepts ^= 1;
}

static void M_ScrollGameplay (int choice)
{
    if (choice) // Scroll right
    {
             if (currentMenu == &ID_Def_Gameplay_1) { M_SetupNextMenu(&ID_Def_Gameplay_2); }
        else if (currentMenu == &ID_Def_Gameplay_2) { M_SetupNextMenu(&ID_Def_Gameplay_3); }
        else if (currentMenu == &ID_Def_Gameplay_3) { M_SetupNextMenu(&ID_Def_Gameplay_1); }
    }
    else
    {           // Scroll left
             if (currentMenu == &ID_Def_Gameplay_1) { M_SetupNextMenu(&ID_Def_Gameplay_3); }
        else if (currentMenu == &ID_Def_Gameplay_2) { M_SetupNextMenu(&ID_Def_Gameplay_1); }
        else if (currentMenu == &ID_Def_Gameplay_3) { M_SetupNextMenu(&ID_Def_Gameplay_2); }
    }
    itemOn = 15;
}

// -----------------------------------------------------------------------------
// Miscellaneous features
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Misc_1[]=
{
    { M_MUL1, "INVULNERABILITY EFFECT",     M_ID_Misc_A11yInvul,      'i' },
    { M_MUL2, "PALETTE FLASH EFFECTS",      M_ID_Misc_A11yPalFlash,   'p' },
    { M_MUL1, "MOVEMENT BOBBING",           M_ID_Misc_A11yMoveBob,    'm' },
    { M_MUL1, "WEAPON BOBBING",             M_ID_Misc_A11yWeaponBob,  'w' },
    { M_MUL2, "COLORBLIND FILTER",          M_ID_Misc_A11yColorblind, 'c' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "AUTOLOAD WAD FILES",         M_ID_Misc_AutoloadWAD,    'a' },
    { M_MUL2, "AUTOLOAD DEH FILES",         M_ID_Misc_AutoloadDEH,    'a' },
    { M_MUL2, "ORGANIZE SAVE FILES",        M_ID_OrganizeSaves,       'o' },
    { M_MUL2, "ORGANIZE SCREENSHOTS",       M_ID_OrganizeShots,       'o' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "HIGHLIGHTING EFFECT",        M_ID_Misc_Hightlight,     'h' },
    { M_MUL1, "ESC KEY BEHAVIOUR",          M_ID_Misc_MenuEscKey,     'e' },
    { M_MUL1, "CAP FRAMERATE IN THE MENU",  M_ID_Misc_MenuCapFps,     'c' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "", /* < SCROLL PAGES >*/     M_ScrollMisc,             's' },
};

static menu_t ID_Def_Misc_1 =
{
    ITEMCOUNT(ID_Menu_Misc_1),
    &ID_Def_Main,
    ID_Menu_Misc_1,
    M_Draw_ID_Misc_1,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Misc_1 (void)
{
    char str[32];
    const char *bobpercent[] = {
        "OFF","5%","10%","15%","20%","25%","30%","35%","40%","45%","50%",
        "55%","60%","65%","70%","75%","80%","85%","90%","95%","100%"
    };
    const char *colorblind_name[] = {
        "NONE","PROTANOPIA","PROTANOMALY","DEUTERANOPIA","DEUTERANOMALY",
        "TRITANOPIA","TRITANOMALY","ACHROMATOPSIA","ACHROMATOMALY"
    };

    Misc_Cur = 0;

    M_WriteTextCentered(9, "ACCESSIBILITY", cr[CR_YELLOW]);

    // Invulnerability effect
    sprintf(str, a11y_invul ? "GRAYSCALE" : "DEFAULT");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        a11y_invul ? cr[CR_GREEN] : cr[CR_DARKRED],
                            a11y_invul ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Palette flash effects
    sprintf(str, a11y_pal_flash == 1 ? "HALVED" :
                 a11y_pal_flash == 2 ? "QUARTERED" :
                 a11y_pal_flash == 3 ? "OFF" : "DEFAULT");
    M_WriteTextGlow(M_ItemRightAlign(str), 27, str,
                        a11y_pal_flash == 1 ? cr[CR_YELLOW] :
                        a11y_pal_flash == 2 ? cr[CR_ORANGE] :
                        a11y_pal_flash == 3 ? cr[CR_RED] : cr[CR_DARKRED],
                            a11y_pal_flash == 1 ? cr[CR_YELLOW_BRIGHT] :
                            a11y_pal_flash == 2 ? cr[CR_ORANGE_BRIGHT] :
                            a11y_pal_flash == 3 ? cr[CR_RED_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Movement bobbing
    sprintf(str, "%s", bobpercent[a11y_move_bob]);
    M_WriteTextGlow(M_ItemRightAlign(str), 36, str,
                        a11y_move_bob == 20 ? cr[CR_DARKRED] :
                        a11y_move_bob ==  0 ? cr[CR_RED] : cr[CR_YELLOW],
                            a11y_move_bob == 20 ? cr[CR_RED_BRIGHT] :
                            a11y_move_bob ==  0 ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(2));

    // Weapon bobbing
    sprintf(str, "%s", bobpercent[a11y_weapon_bob]);
    M_WriteTextGlow(M_ItemRightAlign(str), 45, str,
                        a11y_weapon_bob == 20 ? cr[CR_DARKRED] :
                        a11y_weapon_bob ==  0 ? cr[CR_RED] : cr[CR_YELLOW],
                            a11y_weapon_bob == 20 ? cr[CR_RED_BRIGHT] :
                            a11y_weapon_bob ==  0 ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(3));

    // Colorblind filter
    sprintf(str, "%s", colorblind_name[a11y_colorblind]);
    M_WriteTextGlow(M_ItemRightAlign(str), 54, str,
                        a11y_colorblind ? cr[CR_GREEN] : cr[CR_DARKRED],
                            a11y_colorblind ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));

    M_WriteTextCentered(63, "FILES AND FOLDERS", cr[CR_YELLOW]);

    // Autoload WAD files
    sprintf(str, autoload_wad == 1 ? "IWAD ONLY" :
                 autoload_wad == 2 ? "IWAD AND PWAD" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        autoload_wad == 1 ? cr[CR_YELLOW] :
                        autoload_wad == 2 ? cr[CR_GREEN] : cr[CR_DARKRED],
                            autoload_wad == 1 ? cr[CR_YELLOW_BRIGHT] :
                            autoload_wad == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Autoload DEH patches
    sprintf(str, autoload_deh == 1 ? "IWAD ONLY" :
                 autoload_deh == 2 ? "IWAD AND PWAD" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        autoload_deh == 1 ? cr[CR_YELLOW] :
                        autoload_deh == 2 ? cr[CR_GREEN] : cr[CR_DARKRED],
                            autoload_deh == 1 ? cr[CR_YELLOW_BRIGHT] :
                            autoload_deh == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Organize save files
    sprintf(str, organize_savefiles ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        organize_savefiles ? cr[CR_GREEN] : cr[CR_DARKRED],
                            organize_savefiles ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Organize save files
    sprintf(str, organize_screenshots ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        organize_screenshots ? cr[CR_GREEN] : cr[CR_DARKRED],
                            organize_screenshots ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    M_WriteTextCentered(108, "MENU SETTINGS", cr[CR_YELLOW]);

    // Highlighting effect
    sprintf(str, menu_highlight == 1 ? "ANIMATED" :
                 menu_highlight == 2 ? "STATIC" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        menu_highlight == 1 ? cr[CR_GREEN] :
                        menu_highlight == 2 ? cr[CR_YELLOW] : cr[CR_DARKRED],
                            menu_highlight == 1 ? cr[CR_GREEN_BRIGHT] :
                            menu_highlight == 2 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // ESC key behaviour
    sprintf(str, menu_esc_key ? "GO BACK" : "CLOSE MENU" );
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        menu_esc_key ? cr[CR_GREEN] : cr[CR_DARKRED],
                            menu_esc_key ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Cap framerate in the menu
    sprintf(str, menu_cap_fps ? "ON" : "OFF" );
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        menu_cap_fps ? cr[CR_GREEN] : cr[CR_DARKRED],
                            menu_cap_fps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // [PN] Added explanations for colorblind filters
    if (itemOn == 4)
    {
        const char *colorblind_hint[] = {
            "","RED-BLIND","RED-WEAK","GREEN-BLIND","GREEN-WEAK",
            "BLUE-BLIND","BLUE-WEAK","MONOCHROMACY","BLUE CONE MONOCHROMACY"
        };

        M_WriteTextCentered(144, colorblind_hint[a11y_colorblind], cr[CR_LIGHTGRAY_DARK]);
    }
    // [PN] Added explanations for autoload variables
    if (itemOn == 6 || itemOn == 7)
    {
        const char *off = "AUTOLOAD IS DISABLED";
        const char *first_line = "AUTOLOAD AND FOLDER CREATION";
        const char *second_line1 = "ONLY ALLOWED FOR IWAD FILES";
        const char *second_line2 = "ALLOWED FOR BOTH IWAD AND PWAD FILES";
        const int   autoload_option = (itemOn == 6) ? autoload_wad : autoload_deh;

        switch (autoload_option)
        {
            case 1:
                M_WriteTextCentered(144, first_line, cr[CR_LIGHTGRAY_DARK]);
                M_WriteTextCentered(153, second_line1, cr[CR_LIGHTGRAY_DARK]);
                break;

            case 2:
                M_WriteTextCentered(144, first_line, cr[CR_LIGHTGRAY_DARK]);
                M_WriteTextCentered(153, second_line2, cr[CR_LIGHTGRAY_DARK]);
                break;

            default:
                M_WriteTextCentered(144, off, cr[CR_LIGHTGRAY_DARK]);
                break;            
        }
    }
    else
    if (itemOn == 8 || itemOn == 9)
    {
        const boolean shots = (itemOn == 9);
        const char *const what = shots ? "SCREENSHOTS" : "SAVE FILES";
        char first_line[48];
        char second_line[48];

        if (shots ? organize_screenshots : organize_savefiles)
        {
            M_snprintf(first_line, sizeof(first_line), "%s GO TO A FOLDER NAMED AFTER", what);
            M_StringCopy(second_line, "THE WAD THE MAPS LOAD FROM", sizeof(second_line));
        }
        else
        {
            M_snprintf(first_line, sizeof(first_line), "%s SHARE ONE FOLDER", what);
            M_snprintf(second_line, sizeof(second_line), "TURN ON TO SORT %s BY WAD", what);
        }

        M_WriteTextCentered(144, first_line, cr[CR_GRAY]);
        M_WriteTextCentered(153, second_line, cr[CR_GRAY]);
    }
    else
    {
        // < Scroll pages >
        M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 153, 15, "1/2");
    }
}

static void M_ID_Misc_A11yInvul (int choice)
{
    a11y_invul ^= 1;
    // [JN] Recalculate colormaps to apply the appropriate invulnerability effect.
    R_InitColormaps();
}

static void M_ID_Misc_A11yPalFlash (int choice)
{
    a11y_pal_flash = M_INT_Slider(a11y_pal_flash, 0, 3, choice, false);
    I_SetPalette (st_palette);
}

static void M_ID_Misc_A11yMoveBob (int choice)
{
    a11y_move_bob = M_INT_Slider(a11y_move_bob, 0, 20, choice, true);
}

static void M_ID_Misc_A11yWeaponBob (int choice)
{
    a11y_weapon_bob = M_INT_Slider(a11y_weapon_bob, 0, 20, choice, true);
}

static void M_ID_Misc_A11yColorblindHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    AM_Init();
    st_fullupdate = true;
    I_SetColorPanes(false);
    I_SetPalette(st_palette);
}

static void M_ID_Misc_A11yColorblind (int choice)
{
    a11y_colorblind = M_INT_Slider(a11y_colorblind, 0, 8, choice, false);
    post_rendering_hook = M_ID_Misc_A11yColorblindHook;
}

static void M_ID_Misc_AutoloadWAD (int choice)
{
    autoload_wad = M_INT_Slider(autoload_wad, 0, 2, choice, false);
}

static void M_ID_Misc_AutoloadDEH (int choice)
{
    autoload_deh = M_INT_Slider(autoload_deh, 0, 2, choice, false);
}

static void M_ID_OrganizeSaves (int choice)
{
    organize_savefiles ^= 1;
    D_SetSavegameDirectory();
}

static void M_ID_OrganizeShots (int choice)
{
    organize_screenshots ^= 1;
    D_SetScreenshotDirectory();
}

static void M_ID_Misc_Hightlight (int choice)
{
    menu_highlight = M_INT_Slider(menu_highlight, 0, 2, choice, false);
}

static void M_ID_Misc_MenuEscKey (int choice)
{
    menu_esc_key ^= 1;
}

static void M_ID_Misc_MenuCapFps (int choice)
{
    menu_cap_fps ^= 1;
}

static menuitem_t ID_Menu_Misc_2[]=
{
    { M_MUL1, "ENABLE REWIND",               M_ID_Misc_RewindEnable,   'e' },
    { M_INPT, "REWIND INTERWAL (S)",         M_ID_Misc_RewindInterwal, 'r', &M_ID_Misc_RewindInterwal_Input },
    { M_INPT, "REWIND DEPTH (KEY FRAMES)",   M_ID_Misc_RewindDepth,    'r', &M_ID_Misc_RewindDepth_Input },
    { M_INPT, "FULL KEY FRAME TIMEOUT (MS)", M_ID_Misc_RewindTimeout,  'f', &M_ID_Misc_RewindTimeout_Input },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "SCREENSHOT FORMAT",           M_ID_Misc_ShotFormat,     's' },
    { M_INPT, "", /* Dynamic string */       M_ID_Misc_ShotSetup,      's', &M_ID_Misc_ShotSetup_PNG_Input },
    { M_SKIP, "", 0, '\0' },
#if defined(_WIN32) && !defined(_WIN32_WCE)
    { M_MUL1, "SHOW LAUNCHER AT STARTUP",    M_ID_Misc_Launcher,       's' },
#else
    { M_SKIP, "", 0, '\0' },
#endif
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "", /* < SCROLL PAGES >*/      M_ScrollMisc,             's' },
};

static menu_t ID_Def_Misc_2 =
{
    ITEMCOUNT(ID_Menu_Misc_2),
    &ID_Def_Main,
    ID_Menu_Misc_2,
    M_Draw_ID_Misc_2,
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Misc_2 (void)
{
    char str[32];

    Misc_Cur = 1;

    M_WriteTextCentered(9, "REWIND", cr[CR_YELLOW]);

    // Enable rewind
    sprintf(str, rewind_enable ? "ON" : "OFF");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        rewind_enable ? cr[CR_GREEN] : cr[CR_DARKRED],
                            rewind_enable ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Rewind interwal (s)
    sprintf(str, "%d", rewind_interval);
    M_DrawNumericItem(1, 27, str,
                       !rewind_enable ? cr[CR_DARKRED] :
                        rewind_interval == 600 ? cr[CR_YELLOW] : cr[CR_GREEN],
                           !rewind_enable ? cr[CR_RED_BRIGHT] : 
                            rewind_interval == 600 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Rewind depth (key frames)
    sprintf(str, "%d", rewind_depth);
    M_DrawNumericItem(2, 36, str,
                       !rewind_enable ? cr[CR_DARKRED] :
                        rewind_depth == 600 ? cr[CR_YELLOW] : cr[CR_GREEN],
                           !rewind_enable ? cr[CR_RED_BRIGHT] :
                            rewind_depth == 600 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Full keyframe timeout (ms)
    sprintf(str, rewind_timeout == 0 ? "NO LIMIT" : "%d", rewind_timeout);
    M_DrawNumericItem(3, 45, str,
                       !rewind_enable ? cr[CR_DARKRED] :
                        rewind_timeout == 25 ? cr[CR_YELLOW] : cr[CR_GREEN],
                           !rewind_enable ? cr[CR_RED_BRIGHT] :
                            rewind_timeout == 25 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    M_WriteTextCentered(54, "SCREENSHOTS", cr[CR_YELLOW]);

    // Screenshot format
    sprintf(str, !strcmp(screenshots_format, "png") ? "PNG" : "JPEG");
    M_WriteTextGlow(M_ItemRightAlign(str), 63, str,
                        cr[CR_GREEN],
                            cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(5));

    // Dynamic string: compression level for PNG, quality for JPG
    const char *const label = !strcmp(screenshots_format, "png") ? "COMPRESSION LEVEL" : "QUALITY LEVEL";
    int value = !strcmp(screenshots_format, "png") ? screenshots_png_compression : screenshots_jpg_quality;

    M_WriteTextGlow(ID_MENU_LEFTOFFSET_BIG, 72, label,
                        NULL, cr[CR_MENU_BRIGHT5], LINE_ALPHA(6));

    M_snprintf(str, 4, "%d", value);
    M_DrawNumericItem(6, 72, str,
                        cr[CR_GREEN], cr[CR_GREEN_BRIGHT]);

    // Dynamic hints for screenshot settings.
    if (itemOn == 5)
    {
        M_WriteTextCentered(99,  "\"PNG\" PROVIDES LOSSLESS QUALITY,", cr[CR_LIGHTGRAY_DARK]);
        M_WriteTextCentered(108, "\"JPEG\" OFFERS FASTER SAVING",      cr[CR_LIGHTGRAY_DARK]);
    }
    if (itemOn == 6)
    {
        if (!strcmp(screenshots_format, "png"))
        {
            M_WriteTextCentered(99,  "HIGHER = SLOWER SAVE, SMALLER FILE", cr[CR_LIGHTGRAY_DARK]);
            M_WriteTextCentered(108, "LOWER = FASTER SAVE, LARGER FILE",   cr[CR_LIGHTGRAY_DARK]);
            M_WriteTextCentered(117, "DEFAULT LEVEL IS 6",                 cr[CR_LIGHTGRAY_DARK]);
        }
        else
        {
            M_WriteTextCentered(99,  "HIGHER = BETTER QUALITY, LARGER FILE", cr[CR_LIGHTGRAY_DARK]);
            M_WriteTextCentered(108, "LOWER = WORSE QUALITY, SMALLER FILE",  cr[CR_LIGHTGRAY_DARK]);
            M_WriteTextCentered(117, "DEFAULT LEVEL IS 90",                  cr[CR_LIGHTGRAY_DARK]);
        }
    }

#if defined(_WIN32) && !defined(_WIN32_WCE)
    M_WriteTextCentered(81, "LAUNCHER", cr[CR_YELLOW]);

    // Show launcher at startup
    sprintf(str, show_startup_launcher ? "ON" : "OFF" );
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        show_startup_launcher ? cr[CR_GREEN] : cr[CR_DARKRED],
                            show_startup_launcher ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));
#endif

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 153, 15, "2/2");
}

static void M_ID_Misc_RewindEnable (int choice)
{
    rewind_enable ^= 1;

    // Clear key frames after disabling.
    if (!rewind_enable)
    {
        G_ResetRewind(true);
    }
}

static void M_ID_Misc_RewindInterwal (int choice)
{
    rewind_interval = M_INT_Slider(rewind_interval, 1, 600, choice, false);
}

static void M_ID_Misc_RewindDepth (int choice)
{
    rewind_depth = M_INT_Slider(rewind_depth, 10, 600, choice, false);
}

static void M_ID_Misc_RewindTimeout (int choice)
{
    rewind_timeout = M_INT_Slider(rewind_timeout, 0, 25, choice, false);
}

// [PN] The setup item edits PNG compression or JPEG quality, depending on
// the current screenshot format, so its input description is swapped.
static void M_ID_Misc_ShotSetup_SyncInput (void)
{
    const menu_input_t *const input = !strcmp(screenshots_format, "png")
        ? &M_ID_Misc_ShotSetup_PNG_Input
        : &M_ID_Misc_ShotSetup_JPG_Input;

    for (int i = 0 ; i < ITEMCOUNT(ID_Menu_Misc_2) ; i++)
    {
        if (ID_Menu_Misc_2[i].routine == M_ID_Misc_ShotSetup)
        {
            ID_Menu_Misc_2[i].input = input;
            break;
        }
    }
}

static void M_ID_Misc_ShotFormat (int choice)
{
    screenshots_format = strcmp(screenshots_format, "png") ? "png" : "jpg";
    M_ID_Misc_ShotSetup_SyncInput();
}

static void M_ID_Misc_ShotSetup (int choice)
{
    if (!strcmp(screenshots_format, "png"))
    {
        screenshots_png_compression = M_INT_Slider(screenshots_png_compression, 0, 10, choice, false);
    }
    else
    {
        screenshots_jpg_quality = M_INT_Slider(screenshots_jpg_quality, 1, 100, choice, false);
    }
}

#if defined(_WIN32) && !defined(_WIN32_WCE)
static void M_ID_Misc_Launcher (int choice)
{
    show_startup_launcher ^= 1;
}
#endif

static void M_ScrollMisc (int choice)
{
         if (currentMenu == &ID_Def_Misc_1) { M_SetupNextMenu(&ID_Def_Misc_2); }
    else if (currentMenu == &ID_Def_Misc_2) { M_SetupNextMenu(&ID_Def_Misc_1); }

    itemOn = 15;
}

// -----------------------------------------------------------------------------
// Level select 1
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Level_1[]=
{
    { M_MUL2, "SKILL LEVEL",        M_ID_LevelSkill,     's' },
    { M_INPT, "EPISODE",            M_ID_LevelEpisode,   'e', &M_ID_LevelEpisode_Input },
    { M_INPT, "MAP",                M_ID_LevelMap,       'm', &M_ID_LevelMap_Input },
    { M_SKIP, "", 0, '\0' },  // PLAYER
    { M_INPT, "HEALTH",             M_ID_LevelHealth,    'h', &M_ID_LevelHealth_Input },
    { M_INPT, "ARMOR",              M_ID_LevelArmor,     'a', &M_ID_LevelArmor_Input },
    { M_INPT, "ARMOR TYPE",         M_ID_LevelArmorType, 'a', &M_ID_LevelArmorType_Input },
    { M_SKIP, "", 0, '\0' },  // WEAPONS
    { M_MUL1, "CHAINSAW",           M_ID_LevelChainsaw,  'c' },
    { M_MUL1, "SHOTGUN",            M_ID_LevelShotgun,   's' },
    { M_MUL1, "SUPER SHOTGUN",      M_ID_LevelSSG,       's' },
    { M_MUL1, "CHAINGUN",           M_ID_LevelChaingun,  'c' },
    { M_MUL1, "ROCKET LAUNCHER",    M_ID_LevelRLauncher, 'r' },
    { M_MUL1, "PLASMA RIFLE",       M_ID_LevelPlasmagun, 'p' },
    { M_MUL1, "BFG 9000",           M_ID_LevelBFG9000,   'b' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "", /* SCROLL PGS  */ M_ScrollLevel,       'n' },
    { M_SWTC, "", /* START GAME  */ G_DoSelectiveGame,   's' }
};


static menu_t ID_Def_Level_1 =
{
    ITEMCOUNT(ID_Menu_Level_1),
    &ID_Def_Main,
    ID_Menu_Level_1,
    M_Draw_ID_Level_1,
    ID_MENU_LEFTOFFSET_MID, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Choose_ID_Level (int choice)
{
    M_SetupNextMenu(&ID_Def_Level_1);
}

static void M_Draw_ID_Level_1 (void)
{
    char str[32];

    st_fullupdate = true;

    level_episode_enabled = (gamemode != shareware && gamemode != commercial);

    M_FillBackground();
    
    M_WriteTextCentered(9, "LEVEL SELECT", cr[CR_YELLOW]);

    // Skill level
    sprintf(str, "%s", DefSkillName[level_select[0]]);
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        level_select[0] == 0 ? cr[CR_OLIVE] :
                        level_select[0] == 1 ? cr[CR_DARKGREEN] :
                        level_select[0] == 2 ? cr[CR_GREEN] :
                        level_select[0] == 3 ? cr[CR_YELLOW] :
                        level_select[0] == 4 ? cr[CR_ORANGE] : cr[CR_RED],
                            level_select[0] == 0 ? cr[CR_OLIVE_BRIGHT] :
                            level_select[0] == 1 ? cr[CR_DARKGREEN_BRIGHT] :
                            level_select[0] == 2 ? cr[CR_GREEN_BRIGHT] :
                            level_select[0] == 3 ? cr[CR_YELLOW_BRIGHT] :
                            level_select[0] == 4 ? cr[CR_ORANGE_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Episode
    sprintf(str, gamemode == shareware ? "1" :
                 gamemode == commercial ? "N/A" : "%d",
                 level_select[1]);
    M_DrawNumericItem(1, 27, str,
                        gamemode == shareware || gamemode == commercial ? cr[CR_DARKRED] : cr[CR_RED],
                            cr[CR_RED_BRIGHT]);

    // Map
    sprintf(str, "%d", level_select[2]);
    M_DrawNumericItem(2, 36, str,
                        cr[CR_RED],
                            cr[CR_RED_BRIGHT]);

    M_WriteTextCentered(45, "PLAYER", cr[CR_YELLOW]);

    // Health
    sprintf(str, "%d", level_select[3]);
    M_DrawNumericItem(4, 54, str,
                        level_select[3] >  100 ? cr[CR_BLUE2] :
                        level_select[3] >=  67 ? cr[CR_GREEN] :
                        level_select[3] >=  34 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[3] >  100 ? cr[CR_BLUE2_BRIGHT] :
                            level_select[3] >=  67 ? cr[CR_GREEN_BRIGHT] :
                            level_select[3] >=  34 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Armor
    sprintf(str, "%d", level_select[4]);
    M_DrawNumericItem(5, 63, str,
                        level_select[4] == 0 ? cr[CR_RED] :
                        level_select[5] == 1 ? cr[CR_GREEN] : cr[CR_BLUE2],
                            level_select[4] == 0 ? cr[CR_RED_BRIGHT] :
                            level_select[5] == 1 ? cr[CR_GREEN_BRIGHT] : cr[CR_BLUE2_BRIGHT]);

    // Armor type
    sprintf(str, "%d", level_select[5]);
    M_DrawNumericItem(6, 72, str,
                        level_select[5] == 1 ? cr[CR_GREEN] : cr[CR_BLUE2],
                            level_select[5] == 1 ? cr[CR_GREEN_BRIGHT] : cr[CR_BLUE2_BRIGHT]);

    M_WriteTextCentered(81, "WEAPONS", cr[CR_YELLOW]);

    // Chainsaw
    sprintf(str, level_select[6] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        level_select[6] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[6] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Shotgun
    sprintf(str, level_select[7] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        level_select[7] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[7] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Super Shotgun
    sprintf(str, gamemode != commercial ? "N/A" : 
                 level_select[8] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        gamemode != commercial ? cr[CR_DARKRED] :
                        level_select[8] ? cr[CR_GREEN] : cr[CR_RED],
                            gamemode != commercial ? cr[CR_RED_BRIGHT] :
                            level_select[8] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(10));

    // Chaingun
    sprintf(str, level_select[9] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        level_select[9] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[9] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Rocket Launcher
    sprintf(str, level_select[10] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 126, str,
                        level_select[10] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[10] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Plasma Rifle
    sprintf(str, gamemode == shareware ? "N/A" :
                 level_select[11] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        gamemode == shareware ? cr[CR_DARKRED] :
                        level_select[11] ? cr[CR_GREEN] : cr[CR_RED],
                            gamemode == shareware ? cr[CR_RED_BRIGHT] :
                            level_select[11] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(13));

    // BFG 9000
    sprintf(str, gamemode == shareware ? "N/A" :
                 level_select[12] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        gamemode == shareware ? cr[CR_DARKRED] :
                        level_select[12] ? cr[CR_GREEN] : cr[CR_RED],
                            gamemode == shareware ? cr[CR_RED_BRIGHT] :
                            level_select[12] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(14));

    M_DrawScrollPages(currentMenu->x, 171, 17, "1/2");
    
    M_WriteTextGlow(currentMenu->x, 180, "START GAME",
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT],
                                LINE_ALPHA(18));
}

static void M_ID_LevelSkill (int choice)
{
    level_select[0] = M_INT_Slider(level_select[0], 0, 4, choice, false);
}

static void M_ID_LevelEpisode (int choice)
{
    if (gamemode == shareware || gamemode == commercial)
    {
        return;
    }

    const int max = sigil ? 5 : gamemode == retail ? 4 : 3;

    if (choice == -1 && level_select[1] > max)
        level_select[1] = max;

    level_select[1] = M_INT_Slider(level_select[1], 1, max, choice, false);
}

static void M_ID_LevelMap (int choice)
{
    const int max = gamemode == commercial ? 32 : 9;

    if (choice == -1 && level_select[2] > max)
        level_select[2] = max;

    level_select[2] = M_INT_Slider(level_select[2], 1, max, choice, false);
}

static void M_ID_LevelHealth (int choice)
{
    level_select[3] = M_INT_Slider(level_select[3], 1, 200, choice, false);
}

static void M_ID_LevelArmor (int choice)
{
    level_select[4] = M_INT_Slider(level_select[4], 0, 200, choice, false);
}

static void M_ID_LevelArmorType (int choice)
{
    level_select[5] = M_INT_Slider(level_select[5], 1, 2, choice, false);
}

static void M_ID_LevelChainsaw (int choice)
{
    level_select[6] ^= 1;
}

static void M_ID_LevelShotgun (int choice)
{
    level_select[7] ^= 1;
}

static void M_ID_LevelSSG (int choice)
{
    if (gamemode != commercial)
    {
        return;
    }
    level_select[8] ^= 1;
}

static void M_ID_LevelChaingun (int choice)
{
    level_select[9] ^= 1;
}

static void M_ID_LevelRLauncher (int choice)
{
    level_select[10] ^= 1;
}

static void M_ID_LevelPlasmagun (int choice)
{
    level_select[11] ^= 1;
}

static void M_ID_LevelBFG9000 (int choice)
{
    level_select[12] ^= 1;
}

// -----------------------------------------------------------------------------
// Level select 2
// -----------------------------------------------------------------------------

static menuitem_t ID_Menu_Level_2[]=
{
    { M_MUL1, "BACKPACK",            M_ID_LevelBackpack,      'b' },
    { M_INPT, "BULLETS",             M_ID_LevelBullets,       'b', &M_ID_LevelBullets_Input },
    { M_INPT, "SHELLS",              M_ID_LevelShells,        's', &M_ID_LevelShells_Input },
    { M_INPT, "ROCKETS",             M_ID_LevelRockets,       'r', &M_ID_LevelRockets_Input },
    { M_INPT, "CELLS",               M_ID_LevelCells,         'c', &M_ID_LevelCells_Input },
    { M_SKIP, "", 0, '\0' },  // KEYS
    { M_MUL1, "BLUE KEYCARD",        M_ID_LevelBlueKeycard,   'b' },
    { M_MUL1, "YELLOW KEYCARD",      M_ID_LevelYellowKeycard, 'y' },
    { M_MUL1, "RED KEYCARD",         M_ID_LevelRedKeycard,    'r' },
    { M_MUL1, "BLUE SKULL KEY",      M_ID_LevelBlueSkull,     'b' },
    { M_MUL1, "YELLOW SKULL KEY",    M_ID_LevelYellowSkull,   'y' },
    { M_MUL1, "RED SKULL KEY",       M_ID_LevelRedSkull,      'r' },
    { M_SKIP, "", 0, '\0' },  // EXTRA
    { M_MUL1, "FAST MONSTERS",       M_ID_LevelFastMonsters,  'f' },
    { M_MUL1, "RESPAWNING MONSTERS", M_ID_LevelRespMonsters,  'r' },
    { M_MUL1, "CO-OP SPAWNS",        M_ID_LevelCoopSpawn,     'c' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "", /* SCROLL PGS  */  M_ScrollLevel,           'p' },
    { M_SWTC, "", /* START GAME  */  G_DoSelectiveGame,       's' }
};


static menu_t ID_Def_Level_2 =
{
    ITEMCOUNT(ID_Menu_Level_2),
    &ID_Def_Main,
    ID_Menu_Level_2,
    M_Draw_ID_Level_2,
    ID_MENU_LEFTOFFSET_MID, ID_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_Draw_ID_Level_2 (void)
{
    char str[32];

    st_fullupdate = true;

    M_FillBackground();
    
    M_WriteTextCentered(9, "AMMO", cr[CR_YELLOW]);

    // Backpack
    sprintf(str, level_select[13] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 18, str,
                        level_select[13] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[13] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Bullets
    sprintf(str, "%d", level_select[14]);
    M_DrawNumericItem(1, 27, str,
                        level_select[14]  < 200 / 4 ? cr[CR_RED] :
                        level_select[14]  < 200 / 2 ? cr[CR_YELLOW] :
                        level_select[14] <= 200     ? cr[CR_GREEN] : cr[CR_BLUE2],
                            level_select[14]  < 200 / 4 ? cr[CR_RED_BRIGHT] :
                            level_select[14]  < 200 / 2 ? cr[CR_YELLOW_BRIGHT] :
                            level_select[14] <= 200     ? cr[CR_GREEN_BRIGHT] : cr[CR_BLUE2_BRIGHT]);

    // Shells
    sprintf(str, "%d", level_select[15]);
    M_DrawNumericItem(2, 36, str,
                        level_select[15]  < 50 / 4 ? cr[CR_RED] :
                        level_select[15]  < 50 / 2 ? cr[CR_YELLOW] :
                        level_select[15] <= 50     ? cr[CR_GREEN] : cr[CR_BLUE2],
                            level_select[15]  < 50 / 4 ? cr[CR_RED_BRIGHT] :
                            level_select[15]  < 50 / 2 ? cr[CR_YELLOW_BRIGHT] :
                            level_select[15] <= 50     ? cr[CR_GREEN_BRIGHT] : cr[CR_BLUE2_BRIGHT]);

    // Rockets
    sprintf(str, "%d", level_select[16]);
    M_DrawNumericItem(3, 45, str,
                        level_select[16]  < 50 / 4 ? cr[CR_RED] :
                        level_select[16]  < 50 / 2 ? cr[CR_YELLOW] :
                        level_select[16] <= 50     ? cr[CR_GREEN] : cr[CR_BLUE2],
                            level_select[16]  < 50 / 4 ? cr[CR_RED_BRIGHT] :
                            level_select[16]  < 50 / 2 ? cr[CR_YELLOW_BRIGHT] :
                            level_select[16] <= 50     ? cr[CR_GREEN_BRIGHT] : cr[CR_BLUE2_BRIGHT]);

    // Cells
    sprintf(str, "%d", level_select[17]);
    M_DrawNumericItem(4, 54, str,
                        level_select[17]  < 300 / 4 ? cr[CR_RED] :
                        level_select[17]  < 300 / 2 ? cr[CR_YELLOW] :
                        level_select[17] <= 300     ? cr[CR_GREEN] : cr[CR_BLUE2],
                            level_select[17]  < 300 / 4 ? cr[CR_RED_BRIGHT] :
                            level_select[17]  < 300 / 2 ? cr[CR_YELLOW_BRIGHT] :
                            level_select[17] <= 300     ? cr[CR_GREEN_BRIGHT] : cr[CR_BLUE2_BRIGHT]);

    M_WriteTextCentered(63, "KEYS", cr[CR_YELLOW]);

    // Blue keycard
    sprintf(str, level_select[18] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 72, str,
                        level_select[18] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[18] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Yellow keycard
    sprintf(str, level_select[19] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 81, str,
                        level_select[19] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[19] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Red keycard
    sprintf(str, level_select[20] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 90, str,
                        level_select[20] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[20] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Blue skull key
    sprintf(str, level_select[21] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 99, str,
                        level_select[21] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[21] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Yellow skull key
    sprintf(str, level_select[22] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 108, str,
                        level_select[22] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[22] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Red skull key
    sprintf(str, level_select[23] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 117, str,
                        level_select[23] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[23] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    M_WriteTextCentered(126, "EXTRA", cr[CR_YELLOW]);

    // Fast monsters
    sprintf(str, level_select[24] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 135, str,
                        level_select[24] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[24] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Respawning monsters
    sprintf(str, level_select[25] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 144, str,
                        level_select[25] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[25] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // Co-op spawns
    sprintf(str, level_select[26] ? "YES" : "NO");
    M_WriteTextGlow(M_ItemRightAlign(str), 153, str,
                        level_select[26] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[26] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(15));

    M_DrawScrollPages(currentMenu->x, 171, 17, "2/2");
    
    M_WriteTextGlow(currentMenu->x, 180, "START GAME",
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT],
                                LINE_ALPHA(18));
}

static void M_ID_LevelBackpack (int choice)
{
    level_select[13] ^= 1;

    // Possibly reduce ammo if no backpack is given.
    if (level_select[13] == 0)
    {
        if (level_select[14] > 200) level_select[14] = 200;
        if (level_select[15] > 50) level_select[15] = 50;
        if (level_select[16] > 50) level_select[16] = 50;
        if (level_select[17] > 300) level_select[17] = 300;
    }

}

static void M_ID_LevelBullets (int choice)
{
    const int max = level_select[13] ? 400 : 200;

    if (choice == -1 && level_select[14] > max)
        level_select[14] = max;

    level_select[14] = M_INT_Slider(level_select[14], 0, max, choice, false);
}

static void M_ID_LevelShells (int choice)
{
    const int max = level_select[13] ? 100 : 50;

    if (choice == -1 && level_select[15] > max)
        level_select[15] = max;

    level_select[15] = M_INT_Slider(level_select[15], 0, max, choice, false);
}

static void M_ID_LevelRockets (int choice)
{
    const int max = level_select[13] ? 100 : 50;

    if (choice == -1 && level_select[16] > max)
        level_select[16] = max;

    level_select[16] = M_INT_Slider(level_select[16], 0, max, choice, false);
}

static void M_ID_LevelCells (int choice)
{
    const int max = level_select[13] ? 600 : 300;

    if (choice == -1 && level_select[17] > max)
        level_select[17] = max;

    level_select[17] = M_INT_Slider(level_select[17], 0, max, choice, false);
}

static void M_ID_LevelBlueKeycard (int choice)
{
    level_select[18] ^= 1;
}

static void M_ID_LevelYellowKeycard (int choice)
{
    level_select[19] ^= 1;
}

static void M_ID_LevelRedKeycard (int choice)
{
    level_select[20] ^= 1;
}

static void M_ID_LevelBlueSkull (int choice)
{
    level_select[21] ^= 1;
}

static void M_ID_LevelYellowSkull (int choice)
{
    level_select[22] ^= 1;
}

static void M_ID_LevelRedSkull (int choice)
{
    level_select[23] ^= 1;
}

static void M_ID_LevelFastMonsters (int choice)
{
    level_select[24] ^= 1;
}

static void M_ID_LevelRespMonsters (int choice)
{
    level_select[25] ^= 1;
}

static void M_ID_LevelCoopSpawn (int choice)
{
    level_select[26] ^= 1;
}

static void M_ScrollLevel (int choice)
{
         if (currentMenu == &ID_Def_Level_1) { ID_Def_Level_2.lastOn = 17; M_SetupNextMenu(&ID_Def_Level_2); }
    else if (currentMenu == &ID_Def_Level_2) { ID_Def_Level_1.lastOn = 17; M_SetupNextMenu(&ID_Def_Level_1); }
}

// -----------------------------------------------------------------------------
// Reset settings
// -----------------------------------------------------------------------------

static void M_ID_ApplyResetHook (void)
{
    //
    // Video options
    //

    vid_truecolor = 0;
    vid_resolution = 2;
    vid_widescreen = 0;
    vid_fullscreen_exclusive = 0;
    vid_uncapped_fps = 0;
    vid_fpslimit = 0;
    vid_vsync = 1;
    vid_showfps = 0;
    vid_smooth_scaling = 0;
    // Miscellaneous
    vid_screenwipe = 1;
    vid_diskicon = 1;
    vid_endoom = 0;
    // Post-processing effects
    post_homshimmer = 0;
    post_overglow = 0;
    post_bloom = 0;
    post_rgbdrift = 0;
    post_vhsdist = 0;
    post_vignette = 0;
    post_filmgrain = 0;
    post_motionblur = 0;

    //
    // Display options
    //

    dp_screen_size = 10;
    dp_detail_level = 0;
    vid_gamma = 10;
    vid_fov = 90;
    dp_menu_shading = 0;
    dp_level_brightness = 0;
    // Color settings
    vid_saturation = 100;
    vid_contrast = 1.000000;
    vid_r_intensity = 1.000000;
    vid_g_intensity = 1.000000;
    vid_b_intensity = 1.000000;
    // Messages settings
    msg_show = 1;
    msg_alignment = 0;
    msg_text_shadows = 0;
    msg_fade = 0;
    msg_local_time = 0;

    //
    // Sound options
    //

    sfxVolume = 8;
    musicVolume = 8;
    snd_sfxdevice = 3;
    snd_musicdevice = 3;
    snd_dmxoption = "-opl3";
    snd_monosfx = 0;
    snd_pitchshift = 0;
    snd_channels = 8;
    snd_mute_inactive = 0;
    snd_remaster_ost = 0;

    //
    // Widgets and automap
    //

    widget_font = 1; CT_InitWidgetDrawingFuncs();
    widget_scheme = 1;
    widget_location = 0;
    widget_alignment = 0;
    widget_kis = 0;
    widget_kis_format = 0;
    widget_kis_items = 1;
    widget_time = 0;
    widget_totaltime = 0;
    widget_levelname = 0;
    widget_coords = 0;
    widget_speed = 0;
    widget_render = 0;
    widget_health = 0;
    // Automap
    automap_scheme = 0;
    automap_smooth = 0;
    automap_thick = 0;
    automap_square = 0;
    automap_secrets = 0;
    automap_blink = 0;
    automap_rotate = 0;
    automap_overlay = 0;
    automap_shading = 0;
    automap_mouse_pan = 0;
    automap_mini = 0;
    automap_mini_size = 4;
    automap_mini_thick = 0;
    automap_mini_shading = 7;
    automap_mini_zoom = 0;

    //
    // Gameplay features
    //

    // Visual
    vis_brightmaps = 0;
    vis_translucency = 0;
    vis_fake_contrast = 1;
    vis_sprite_light = 0;
    vis_sprite_shadows = 0;
    vis_smooth_palette = 0;
    vis_improved_fuzz = 0;
    vis_colored_blood = 0;
    vis_swirling_liquids = 0;
    vis_invul_sky = 0;
    vis_linear_sky = 0;
    vis_flip_corpses = 0;

    // Crosshair
    xhair_draw = 0;
    xhair_color = 0;

    // Status bar
    st_fullscreen_layout = 0;
    st_colored_stbar = 0;
    st_negative_health = 0;
    st_blinking_keys = 0;

    // Audible
    aud_z_axis_sfx = 0;
    aud_full_sounds = 0;
    aud_crushed_corpse = 0;
    aud_exit_sounds = 0;

    // Physical
    phys_torque = 0;
    phys_ssg_tear_monsters = 0;
    phys_toss_drop = 0;
    phys_floating_powerups = 0;
    phys_weapon_alignment = 0;
    phys_breathing = 0;

    // Gameplay
    gp_default_skill = 2;
    gp_revealed_secrets = 0;
    gp_flip_levels = 0;
    gp_death_use_action = 0;

    // Demos
    demo_timer = 0;
    demo_timerdir = 0;
    demo_bar = 0;
    demo_internal = 1;

    // Compatibility-breaking
    compat_pistol_start = 0;
    compat_blockmap_fix = 0;
    compat_vertical_aiming = 0;
    compat_auto_sr50 = 0;
    G_SetSideMove();
    compat_intercepts = 0;
    if (singleplayer)
    {
        lowres_turn = false;
    }

    // Restart graphical systems
    I_ReInitGraphics(REINIT_FRAMEBUFFERS | REINIT_TEXTURES | REINIT_ASPECTRATIO);
    R_InitColormaps();
    R_InitLightTables();
    R_SetViewSize(dp_screen_size, dp_detail_level);
    R_ExecuteSetViewSize();
    P_SegLengths(true);
    P_InitPicAnims();
    I_ToggleVsync();
    I_SetPalette(st_palette);
    R_FillBackScreen();
    V_EnableLoadingDisk();
    ST_InitElementsBackground();
    AM_LevelInit(true);
    if (automapactive)
    {
        AM_Start();
    }
    if (vid_fullscreen)
    {
        I_UpdateExclusiveFullScreen();
    }

    // Restart audio systems
    S_StopMusic();
    S_ChangeSFXSystem();
    I_ShutdownSound();
    I_InitSound(doom);
    I_PrecacheSounds(S_sfx, NUMSFX);
    S_SetSfxVolume(sfxVolume * 8);
    S_SetMusicVolume(musicVolume * 8);
    S_ChangeMusic(current_mus_num, usergame);
    S_UpdateStereoSeparation();

    // [crispy] weapon sound sources
    for (int i = 0 ; i < MAXPLAYERS ; i++)
    {
        if (playeringame[i])
        {
            players[i].so = Crispy_PlayerSO(i);
        }
    }    
}

static void M_ID_ApplyReset (int key)
{
    if (key != key_menu_confirm)
    {
        return;
    }

    post_rendering_hook = M_ID_ApplyResetHook;
}

static void M_Choose_ID_Reset (int choice)
{
	M_StartMessage(DEH_String(ID_RESET), M_ID_ApplyReset, true);
}


// =============================================================================

// [PN] Read basic map/skill/time metadata from Doom save header.
static boolean M_ReadSaveMeta(FILE *handle, byte *skill, byte *episode,
                              byte *map, int *save_leveltime)
{
    if (handle == NULL || skill == NULL || episode == NULL
     || map == NULL || save_leveltime == NULL)
    {
        return false;
    }

    if (fseek(handle, SAVESTRINGSIZE + VERSIONSIZE, SEEK_SET) != 0)
    {
        return false;
    }

    const int s = fgetc(handle);
    const int e = fgetc(handle);
    const int m = fgetc(handle);
    const int idmus = fgetc(handle);

    if (s == EOF || e == EOF || m == EOF || idmus == EOF)
    {
        return false;
    }

    if (fseek(handle, MAXPLAYERS, SEEK_CUR) != 0)
    {
        return false;
    }

    const int a = fgetc(handle);
    const int b = fgetc(handle);
    const int c = fgetc(handle);

    if (a == EOF || b == EOF || c == EOF)
    {
        return false;
    }

    *skill = (byte)s;
    *episode = (byte)e;
    *map = (byte)m;
    *save_leveltime = (a << 16) | (b << 8) | c;

    return true;
}

// [PN] Format map identifier from save metadata.
static void M_FormatSaveMap(char *buf, size_t buflen, byte episode, byte map)
{
    if (gamemode == commercial || episode == 0)
    {
        M_snprintf(buf, buflen, "MAP%02d", map);
    }
    else
    {
        M_snprintf(buf, buflen, "E%dM%d", episode, map);
    }
}

// [PN] Format level time from tics as MM:SS or H:MM:SS.
static void M_FormatSaveTime(char *buf, size_t buflen, int tics)
{
    int total_seconds = (tics >= 0) ? (tics / TICRATE) : 0;
    const int hours = total_seconds / 3600;
    const int minutes = (total_seconds % 3600) / 60;
    const int seconds = total_seconds % 60;

    if (hours > 0)
    {
        M_snprintf(buf, buflen, "%d:%02d:%02d", hours, minutes, seconds);
    }
    else
    {
        M_snprintf(buf, buflen, "%d:%02d", minutes, seconds);
    }
}


//
// M_ReadSaveStrings
//  read the strings from the savegame files
//

static void M_ReadSaveStrings(void)
{
    FILE   *handle;
    int     i;
    char    name[256];

    for (i = 0;i < load_end;i++)
    {
        int retval;
        M_StringCopy(name, P_SaveGameFile(i), sizeof(name));

	handle = M_fopen(name, "rb");
        if (handle == NULL)
        {
            M_StringCopy(savegamestrings[i], EMPTYSTRING, SAVESTRINGSIZE);
            LoadMenu[i].status = 0;
            savegamepreview_present[i] = false;
            savegame_meta[i].present = false;
            continue;
        }

        retval = fread(&savegamestrings[i], 1, SAVESTRINGSIZE, handle);
        LoadMenu[i].status = retval == SAVESTRINGSIZE;

        if (LoadMenu[i].status)
        {
            byte skill, episode, map;
            int slot_leveltime;

            savegame_meta[i].present = M_ReadSaveMeta(handle, &skill, &episode,
                                                      &map, &slot_leveltime);
            if (savegame_meta[i].present)
            {
                savegame_meta[i].skill = skill;
                savegame_meta[i].episode = episode;
                savegame_meta[i].map = map;
                savegame_meta[i].leveltime = slot_leveltime;
            }
        }
        else
        {
            savegame_meta[i].present = false;
        }

        savegamepreview_present[i] = LoadMenu[i].status
                                  && V_SavePreview_ReadFromFile(handle, savegamepreviews[i]);
        fclose(handle);
    }
}

// [PN] Draw decorative bezel around save preview area using classic BRDR patches.
static void M_DrawSavePreviewBorder(int x, int y, int w, int h)
{
    patch_t *const patch_top = W_CacheLumpName(DEH_String("brdr_t"), PU_CACHE);
    patch_t *const patch_bottom = W_CacheLumpName(DEH_String("brdr_b"), PU_CACHE);
    patch_t *const patch_left = W_CacheLumpName(DEH_String("brdr_l"), PU_CACHE);
    patch_t *const patch_right = W_CacheLumpName(DEH_String("brdr_r"), PU_CACHE);
    patch_t *const patch_tl = W_CacheLumpName(DEH_String("brdr_tl"), PU_CACHE);
    patch_t *const patch_tr = W_CacheLumpName(DEH_String("brdr_tr"), PU_CACHE);
    patch_t *const patch_bl = W_CacheLumpName(DEH_String("brdr_bl"), PU_CACHE);
    patch_t *const patch_br = W_CacheLumpName(DEH_String("brdr_br"), PU_CACHE);

    for (int i = 0; i < w; i += 8)
    {
        V_DrawPatch(x + i, y - 8, patch_top);
        V_DrawPatch(x + i, y + h, patch_bottom);
    }

    for (int i = 0; i < h; i += 8)
    {
        V_DrawPatch(x - 8, y + i, patch_left);
        V_DrawPatch(x + w, y + i, patch_right);
    }

    V_DrawPatch(x - 8, y - 8, patch_tl);
    V_DrawPatch(x + w, y - 8, patch_tr);
    V_DrawPatch(x - 8, y + h, patch_bl);
    V_DrawPatch(x + w, y + h, patch_br);
}

// [PN] Draw selected slot thumbnail or black fallback, then frame it with BRDR patches.
static void M_DrawSavePreview(void)
{
    const int slot = (itemOn >= 0 && itemOn < load_end) ? itemOn : 0;
    const boolean has_slot = (itemOn >= 0 && itemOn < load_end);

    if (has_slot && savegamepreview_present[slot])
    {
        V_DrawScaledBlock(SAVE_PREVIEW_X, SAVE_PREVIEW_Y,
                          V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT,
                          savegamepreviews[slot]);
    }
    else
    {
        const int x = (SAVE_PREVIEW_X + WIDESCREENDELTA) * vid_resolution;
        const int y = SAVE_PREVIEW_Y * vid_resolution;
        const int w = V_SAVEPREVIEW_WIDTH * vid_resolution;
        const int h = V_SAVEPREVIEW_HEIGHT * vid_resolution;

        V_DrawFilledBox(x, y, w, h, I_MapRGB(0x00, 0x00, 0x00));
    }

    M_DrawSavePreviewBorder(SAVE_PREVIEW_X, SAVE_PREVIEW_Y,
                            V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT);
}


// [FG] support up to 8 pages of savegames
static void M_DrawSaveLoadBottomLine (void)
{
    char pagestr[16];

    if (savepage > 0)
    {
        M_WriteText(LoadDef.x, 151, "< PGUP", cr[CR_MENU_DARK2]);
    }
    if (savepage < savepage_max)
    {
        M_WriteText(LoadDef.x+(SAVESTRINGSIZE-8)*8, 151, "PGDN >", cr[CR_MENU_DARK2]);
    }

    M_snprintf(pagestr, sizeof(pagestr), "PAGE %d/%d", savepage + 1, savepage_max + 1);

    // [PN] Keep PAGE label aligned with Save/Load list shift (base x was 67).
    M_WriteText(ORIGWIDTH / 2 + (LoadDef.x - 76) - M_StringWidth(pagestr) / 2,
                151, pagestr, cr[CR_MENU_DARK1]);

    // [JN] Print "modified" (or created initially) time of savegame file.
    if (itemOn >= 0 && itemOn < load_end && LoadMenu[itemOn].status)
    {
        struct stat filestat;
        char filedate[32];
        char filetime[32];

        if (M_stat(P_SaveGameFile(itemOn), &filestat) == 0)
        {
// [FG] suppress the most useless compiler warning ever
#if defined(__GNUC__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wformat-y2k"
#endif
        strftime(filedate, sizeof(filedate), "%x", localtime(&filestat.st_mtime));
        strftime(filetime, sizeof(filetime), "%X", localtime(&filestat.st_mtime));
#if defined(__GNUC__)
#  pragma GCC diagnostic pop
#endif
        // [PN] Date/time under preview block: first line date, second line time.
        M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(filedate)) / 2,
                    SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 5,
                    filedate, cr[CR_MENU_DARK1]);
        M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(filetime)) / 2,
                    SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 14,
                    filetime, cr[CR_MENU_DARK1]);

        if (savegame_meta[itemOn].present)
        {
            char mapid[16];
            char mapline[32];
            char skillline[32];
            char timestr[16];
            char timeline[32];
            const char *skillname = "?";
            const byte skill = savegame_meta[itemOn].skill;

            M_FormatSaveMap(mapid, sizeof(mapid),
                            savegame_meta[itemOn].episode,
                            savegame_meta[itemOn].map);
            M_snprintf(mapline, sizeof(mapline), "MAP: %s", mapid);

            if (skill < 5)
            {
                skillname = DefSkillName[skill];
            }

            M_snprintf(skillline, sizeof(skillline), "SKILL: %s", skillname);
            M_FormatSaveTime(timestr, sizeof(timestr), savegame_meta[itemOn].leveltime);
            M_snprintf(timeline, sizeof(timeline), "TIME: %s", timestr);

            M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(mapline)) / 2,
                        SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 32,
                        mapline, cr[CR_MENU_DARK1]);
            M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(skillline)) / 2,
                        SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 41,
                        skillline, cr[CR_MENU_DARK1]);
            M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(timeline)) / 2,
                        SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 50,
                        timeline, cr[CR_MENU_DARK1]);
        }
        }
    }
}


//
// M_LoadGame & Cie.
//
static void M_DrawLoad(void)
{
    V_DrawShadowedPatchOptional(63, 7, 0, W_CacheLumpName(DEH_String("M_LOADG"), PU_CACHE));

    for (int i = 0;i < load_end; i++)
    {
        // [JN] Highlight selected item (itemOn == i) or apply fading effect.
        dp_translation = (itemOn == i && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;
        M_DrawSaveLoadBorder(LoadDef.x,LoadDef.y+LINEHEIGHT*i+7);
        dp_translation = NULL;

        // [PN] For save/load entries, use per-line glow state (tics),
        // not only the current cursor line, so animated/static highlight works too.
        M_WriteTextGlow(LoadDef.x,LoadDef.y+LINEHEIGHT*i,savegamestrings[i],
                            NULL,
                                currentMenu->menuitems[i].tics > 0 ? cr[CR_MENU_BRIGHT5] : NULL,
                                    LINE_ALPHA(i));
    }

    M_DrawSavePreview();
    M_DrawSaveLoadBottomLine();
}



//
// Draw border for the savegame description
//
static void M_DrawSaveLoadBorder(int x,int y)
{
    int             i;
	
    V_DrawShadowedPatchOptional(x - 8, y, 0, W_CacheLumpName(DEH_String("M_LSLEFT"), PU_CACHE));
	
    for (i = 0;i < 22;i++)
    {
	V_DrawShadowedPatchOptional(x, y, 0, W_CacheLumpName(DEH_String("M_LSCNTR"), PU_CACHE));
	x += 8;
    }

    V_DrawShadowedPatchOptional(x, y, 0, W_CacheLumpName(DEH_String("M_LSRGHT"), PU_CACHE));
}



//
// User wants to load this game
//
static void M_LoadSelect(int choice)
{
    char    name[256];
	
    M_StringCopy(name, P_SaveGameFile(choice), sizeof(name));

    G_LoadGame (name);
    M_ClearMenus ();

    // [crispy] allow quickload before quicksave
    if (quickSaveSlot == -2)
	quickSaveSlot = choice;
}

//
// Selected from DOOM menu
//
static void M_LoadGame (int choice)
{
    // [crispy] allow loading game while multiplayer demo playback
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(LOADNET),NULL,false);
	return;
    }
	
    M_SetupNextMenu(&LoadDef);
    M_ReadSaveStrings();
}


//
//  M_SaveGame & Cie.
//
static void M_DrawSave(void)
{
    int i;

    V_DrawShadowedPatchOptional(63, 7, 0, W_CacheLumpName(DEH_String("M_SAVEG"), PU_CACHE));

    for (i = 0; i < load_end; i++)
    {
        // [JN] Highlight selected item (itemOn == i) or apply fading effect.
        dp_translation = (itemOn == i && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;
        M_DrawSaveLoadBorder(LoadDef.x,LoadDef.y+LINEHEIGHT*i+7);
        dp_translation = NULL;

        // [PN] For save/load entries, use per-line glow state (tics),
        // not only the current cursor line, so animated/static highlight works too.
        M_WriteTextGlow(LoadDef.x,LoadDef.y+LINEHEIGHT*i,savegamestrings[i],
                            NULL,
                                currentMenu->menuitems[i].tics > 0 ? cr[CR_MENU_BRIGHT5] : NULL,
                                    LINE_ALPHA(i));
    }

    if (saveStringEnter)
    {
	i = M_StringWidth(savegamestrings[saveSlot]);
	// [PN] Highlight "_" cursor only if menu highlighting is enabled.
	M_WriteText(LoadDef.x + i,LoadDef.y+LINEHEIGHT*saveSlot,"_",
	            menu_highlight ? cr[CR_MENU_BRIGHT5] : NULL);
	// [JN] Forcefully hide the mouse cursor while typing.
	menu_mouse_allow = false;
    }

    M_DrawSavePreview();
    M_DrawSaveLoadBottomLine();
}

//
// M_Responder calls this when user is finished
//
static void M_DoSave(int slot)
{
    G_SaveGame (slot,savegamestrings[slot]);
    M_ClearMenus ();

    // PICK QUICKSAVE SLOT YET?
    if (quickSaveSlot == -2)
	quickSaveSlot = slot;
}

//
// Generate a default save slot name when the user saves to
// an empty slot via the joypad.
//
static void SetDefaultSaveName(int slot)
{
    // [JN] Generate save name. ExMx for Doom 1, MAPxx for Doom 2.
    if (gamemode == commercial)
    {
        M_snprintf(savegamestrings[itemOn], SAVESTRINGSIZE - 1,
                   "MAP%02d", gamemap);
    }
    else
    {
        M_snprintf(savegamestrings[itemOn], SAVESTRINGSIZE - 1,
                   "E%dM%d", gameepisode, gamemap);
    }
    M_ForceUppercase(savegamestrings[itemOn]);
    joypadSave = false;
}

// [crispy] override savegame name if it already starts with a map identifier
static boolean StartsWithMapIdentifier (char *str)
{
    M_ForceUppercase(str);

    if (strlen(str) >= 4 &&
        str[0] == 'E' && isdigit(str[1]) &&
        str[2] == 'M' && isdigit(str[3]))
    {
        return true;
    }

    if (strlen(str) >= 5 &&
        str[0] == 'M' && str[1] == 'A' && str[2] == 'P' &&
        isdigit(str[3]) && isdigit(str[4]))
    {
        return true;
    }

    return false;
}

//
// User wants to save. Start string input for M_Responder
//
static void M_SaveSelect(int choice)
{
    int x, y;

    // we are going to be intercepting all chars
    saveStringEnter = 1;

    // [crispy] load the last game you saved
    LoadDef.lastOn = choice;

    // We need to turn on text input:
    x = LoadDef.x - 11;
    y = LoadDef.y + choice * LINEHEIGHT - 4;
    I_StartTextInput(x, y, x + 8 + 24 * 8 + 8, y + LINEHEIGHT - 2);

    saveSlot = choice;
    M_StringCopy(saveOldString,savegamestrings[choice], SAVESTRINGSIZE);
    if (!strcmp(savegamestrings[choice], EMPTYSTRING) ||
        // [crispy] override savegame name if it already starts with a map identifier
        StartsWithMapIdentifier(savegamestrings[choice]))
    {
        savegamestrings[choice][0] = 0;

        if (joypadSave || true) // [crispy] always prefill empty savegame slot names
        {
            SetDefaultSaveName(choice);
        }
    }
    saveCharIndex = strlen(savegamestrings[choice]);
}

//
// Selected from DOOM menu
//
static void M_SaveGame (int choice)
{
    if (!usergame)
    {
	M_StartMessage(DEH_String(SAVEDEAD),NULL,false);
	return;
    }
	
    if (gamestate != GS_LEVEL)
	return;
	
    M_SetupNextMenu(&SaveDef);
    M_ReadSaveStrings();
}



//
//      M_QuickSave
//
static void M_QuickSave(void)
{
    if (!usergame)
    {
	S_StartSound(NULL,sfx_oof);
	return;
    }

    if (gamestate != GS_LEVEL)
	return;
	
    if (quickSaveSlot < 0)
    {
	M_StartControlPanel();
	M_ReadSaveStrings();
	M_SetupNextMenu(&SaveDef);
	quickSaveSlot = -2;	// means to pick a slot now
	return;
    }

	// [JN] Do not show confirmation dialog,
	// do a quick save immediately.
	M_DoSave(quickSaveSlot);
}



//
// M_QuickLoad
//
static void M_QuickLoad(void)
{
    // [crispy] allow quickloading game while multiplayer demo playback
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(QLOADNET),NULL,false);
	return;
    }
	
    if (quickSaveSlot < 0)
    {
	// [crispy] allow quickload before quicksave
	M_StartControlPanel();
	M_ReadSaveStrings();
	M_SetupNextMenu(&LoadDef);
	quickSaveSlot = -2;
	return;
    }

	// [JN] Do not show confirmation dialog,
	// do a quick load immediately.
	M_LoadSelect(quickSaveSlot);
}




//
// Read This Menus
// Had a "quick hack to fix romero bug"
//
static void M_DrawReadThis1(void)
{
    st_fullupdate = true;

    V_DrawPatchFullScreen(W_CacheLumpName(DEH_String("HELP2"), PU_CACHE), false);
}



//
// Read This Menus - optional second page.
//
static void M_DrawReadThis2(void)
{
    st_fullupdate = true;

    // We only ever draw the second page if this is 
    // gameversion == exe_doom_1_9 and gamemode == registered

    V_DrawPatchFullScreen(W_CacheLumpName(DEH_String("HELP1"), PU_CACHE), false);
}

static void M_DrawReadThisCommercial(void)
{
    st_fullupdate = true;

    V_DrawPatchFullScreen(W_CacheLumpName(DEH_String("HELP"), PU_CACHE), false);
}


//
// Change Sfx & Music volumes
//
static void M_DrawSound(void)
{
    char str[8];

    V_DrawShadowedPatchOptional(60, 38, 0, W_CacheLumpName(DEH_String("M_SVOL"), PU_CACHE));

    M_DrawThermo(SoundDef.x, SoundDef.y + LINEHEIGHT * (sfx_vol + 1), 16, sfxVolume, 0);
    M_ID_HandleSliderMouseControl(88, 80, 120, &sfxVolume, false, 0, 15);
    sprintf(str,"%d", sfxVolume);
    M_WriteTextGlow(226, 83, str,
                        sfxVolume ? NULL : cr[CR_DARKRED],
                            sfxVolume ? cr[CR_MENU_BRIGHT5] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    M_DrawThermo(SoundDef.x, SoundDef.y + LINEHEIGHT * (music_vol + 1), 16, musicVolume, 2);
    M_ID_HandleSliderMouseControl(88, 112, 120, &musicVolume, false, 0, 15);
    sprintf(str,"%d", musicVolume);
    M_WriteTextGlow(226, 115, str,
                        musicVolume ? NULL : cr[CR_DARKRED],
                            musicVolume ? cr[CR_MENU_BRIGHT5] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));
}

static void M_SfxVol (int choice)
{
    sfxVolume = M_INT_Slider(sfxVolume, 0, 15, choice, true);
    S_SetSfxVolume(sfxVolume * 8);
}

static void M_MusicVol (int choice)
{
    musicVolume = M_INT_Slider(musicVolume, 0, 15, choice, true);
    S_SetMusicVolume(musicVolume * 8);
}




//
// M_DrawMainMenu
//
static void M_DrawMainMenu(void)
{
    V_DrawPatch(94, 2, W_CacheLumpName(DEH_String("M_DOOM"), PU_CACHE));
}




//
// M_NewGame
//
static void M_DrawNewGame(void)
{
    V_DrawShadowedPatchOptional(96, 14, 0, W_CacheLumpName(DEH_String("M_NEWG"), PU_CACHE));
    V_DrawShadowedPatchOptional(54, 38, 0, W_CacheLumpName(DEH_String("M_SKILL"), PU_CACHE));
}

static void M_NewGame(int choice)
{
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(NEWGAME),NULL,false);
	return;
    }
	
    // Chex Quest disabled the episode select screen, as did Doom II.

    if (gamemode == commercial || gameversion == exe_chex)
	M_SetupNextMenu(&NewDef);
    else
	M_SetupNextMenu(&EpiDef);
}


//
//      M_Episode
//
static int epi;

static void M_DrawEpisode(void)
{
    V_DrawShadowedPatchOptional(54, 38, 0, W_CacheLumpName(DEH_String("M_EPISOD"), PU_CACHE));
}

static void M_VerifyNightmare(int key)
{
    if (key != key_menu_confirm && key != key_menu_forward)
	return;
		
    G_DeferedInitNew((skill_t)nightmare,epi+1,1);
    M_ClearMenus ();
}

static void M_ChooseSkill(int choice)
{
    if (choice == nightmare)
    {
	M_StartMessage(DEH_String(NIGHTMARE),M_VerifyNightmare,true);
	return;
    }
	
    G_DeferedInitNew(choice,epi+1,1);
    M_ClearMenus ();
}

static void M_Episode(int choice)
{
    if ( (gamemode == shareware)
	 && choice)
    {
	M_StartMessage(DEH_String(SWSTRING),NULL,false);
	M_SetupNextMenu(&ReadDef1);
	return;
    }

    epi = choice;
    // [crispy] have Sigil II loaded but not Sigil
    if (epi == 4 && sigil2 && !sigil)
        epi = 5;
    M_SetupNextMenu(&NewDef);
}


//
//      Toggle messages on/off
//
static void M_ChangeMessages(int choice)
{
    msg_show ^= 1;
	
	CT_SetMessage(&players[consoleplayer],
                   DEH_String(msg_show ? MSGON : MSGOFF), true, NULL);
}


//
// M_EndGame
//
static void M_EndGameResponse(int key)
{
    if (key != key_menu_confirm && key != key_menu_forward)
	return;
		
    currentMenu->lastOn = itemOn;
    M_ClearMenus ();
    players[consoleplayer].messageTics = 1;
    players[consoleplayer].message = NULL;
    players[consoleplayer].messageCenteredTics = 1;
    players[consoleplayer].messageCentered = NULL;
    coop_spawns = false;
    st_palette = 0;
    D_StartTitle ();
}

static void M_EndGame(int choice)
{
    if (!usergame)
    {
	S_StartSound(NULL,sfx_oof);
	return;
    }
	
    if (netgame)
    {
	M_StartMessage(DEH_String(NETEND),NULL,false);
	return;
    }
	
    M_StartMessage(DEH_String(ENDGAME),M_EndGameResponse,true);
}




//
// M_ReadThis
//
static void M_ReadThis(int choice)
{
    M_SetupNextMenu(&ReadDef1);
}

static void M_ReadThis2(int choice)
{
    M_SetupNextMenu(&ReadDef2);
}

static void M_FinishReadThis(int choice)
{
    M_SetupNextMenu(&MainDef);
}




//
// M_QuitDOOM
//

static void M_QuitResponse(int key)
{
    if (key != key_menu_confirm && key != key_menu_forward)
    {
        return;
    }
    else
    {
        // [PN] Define quit sounds arrays locally
        static const int quitsounds[8] = {
            sfx_pldeth, sfx_dmpain, sfx_popain, sfx_slop,
            sfx_telept, sfx_posit1, sfx_posit3, sfx_sgtatk
        };
        static const int quitsounds2[8] = {
            sfx_vilact, sfx_getpow, sfx_boscub, sfx_slop,
            sfx_skeswg, sfx_kntdth, sfx_bspact, sfx_sgtatk
        };

        // [JN] Play exit sound optionally.
        if (!netgame && aud_exit_sounds)
        {
            const int *sound_array = (gamemode == commercial) ? quitsounds2 : quitsounds;
            S_StartSound(NULL, sound_array[(gametic >> 2) & 7]);
            I_WaitVBL(105);
        }

        I_Quit ();
    }
}

static const char *M_SelectEndMessage(void)
{
    // [PN] Choose the message array based on the game version
    const char **endmsg = (logical_gamemission == doom) ?
                           doom1_endmsg : doom2_endmsg;

    return endmsg[gametic % NUM_QUITMESSAGES];
}

static void M_QuitDOOM(int choice)
{
    DEH_snprintf(endstring, sizeof(endstring), "%s\n\n" DOSY,
                 DEH_String(M_SelectEndMessage()));

    M_StartMessage(endstring,M_QuitResponse,true);
}

static void M_ChangeDetail(int choice)
{
    dp_detail_level ^= 1;

    R_SetViewSize (dp_screen_size, dp_detail_level);
    CT_SetMessage(&players[consoleplayer],
                   DEH_String(dp_detail_level ? DETAILLO : DETAILHI), false, NULL);
}

static void M_SizeDisplay (int choice)
{
    // [PN] Simplified logic for adjusting screen size
    if (choice == 0 && dp_screen_size > 3)
    {
        dp_screen_size--;
        // [JN] Skip wide status bar in non-wide screen mode
        if (!vid_widescreen)
        {
            if (dp_screen_size == 15)
            {
                dp_screen_size -= 3;
            }
            else
            if (dp_screen_size == 13 || dp_screen_size == 12)
            {
                dp_screen_size -= 2;
            }
        }
    }
    else
    if (choice == 1 && dp_screen_size < 15)
    {
        dp_screen_size++;
        // [JN] Skip wide status bar in non-wide screen mode
        if (!vid_widescreen && dp_screen_size == 13)
        {
            dp_screen_size += 2;
        }
    }
    else
    if (choice == -1)
    {
        // Handled by mouse, just update the screen.
        R_SetViewSize(dp_screen_size, dp_detail_level);
        return;
    }
    else
    {
        // [JN] No size change, no need to do anything
        return;
    }

    // [PN] Update view size after adjustment and play sound
    R_SetViewSize(dp_screen_size, dp_detail_level);
    S_StartSound(NULL, sfx_stnmov);
}




//
//      Menu Functions
//
static void
M_DrawThermo
( int	x,
  int	y,
  int	thermWidth,
  int	thermDot,
  int	itemPos )
{
    int		xx;
    int		i;

    // [JN] Highlight active slider and gem.
    dp_translation = (itemPos == itemOn && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;

    xx = x;
    V_DrawShadowedPatchOptional(xx, y, 0, W_CacheLumpName(DEH_String("M_THERML"), PU_CACHE));
    xx += 8;
    for (i=0;i<thermWidth;i++)
    {
	V_DrawShadowedPatchOptional(xx, y, 0, W_CacheLumpName(DEH_String("M_THERMM"), PU_CACHE));
	xx += 8;
    }
    V_DrawShadowedPatchOptional(xx, y, 0, W_CacheLumpName(DEH_String("M_THERMR"), PU_CACHE));

    // [crispy] do not crash anymore if value exceeds thermometer range
    if (thermDot >= thermWidth)
    {
        thermDot = thermWidth - 1;
    }

    V_DrawPatch((x + 8) + thermDot * 8, y, W_CacheLumpName(DEH_String("M_THERMO"), PU_CACHE));
    dp_translation = NULL;
}

// [PN] Same thermometer, but the dot advances in smaller steps, so a 15 cell
// widget can offer more positions than it has cells.
static void
M_DrawThermoFine
( int	x,
  int	y,
  int	thermWidth,
  int	thermDot,
  int	step,
  int	itemPos )
{
    int		xx;
    int		i;

    // [JN] Highlight active slider and gem.
    dp_translation = (itemPos == itemOn && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;

    xx = x;
    V_DrawShadowedPatchOptional(xx, y, 0, W_CacheLumpName(DEH_String("M_THERML"), PU_CACHE));
    xx += 8;
    for (i=0;i<thermWidth;i++)
    {
	V_DrawShadowedPatchOptional(xx, y, 0, W_CacheLumpName(DEH_String("M_THERMM"), PU_CACHE));
	xx += 8;
    }
    V_DrawShadowedPatchOptional(xx, y, 0, W_CacheLumpName(DEH_String("M_THERMR"), PU_CACHE));

    // [PN] Clamp to the range the widget can show.
    const int maxdot = (thermWidth * 8) / step - 2;

    if (thermDot > maxdot)
    {
        thermDot = maxdot;
    }

    V_DrawPatch((x + 8) + thermDot * step, y, W_CacheLumpName(DEH_String("M_THERMO"), PU_CACHE));
    dp_translation = NULL;
}

static void
M_StartMessage
( const char*	string,
  void		(*routine)(int),
  boolean	input )
{
    // [PN] A message needs all keys, so stop typing the value.
    M_StopNumericInput();

    messageLastMenuActive = menuactive;
    messageToPrint = 1;
    messageString = string;
    messageRoutine = routine;
    messageNeedsInput = input;
    menuactive = true;
    return;
}

// -----------------------------------------------------------------------------
// M_StringWidth
// [PN] Calculate the total width of a string based on the hu_font characters.
// Adds spacing for characters not found in the font or outside the valid range.
// -----------------------------------------------------------------------------

int M_StringWidth(const char *const string)
{
    int w = 0;
    int c;
    const char* ch = string;

    while (*ch)
    {
        c = toupper(*ch++) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            // Add default spacing for invalid characters
            w += 4;
        }
        else
        {
            // Add character width
            w += SHORT(hu_font[c]->width);
        }
    }

    return w;
}

// -----------------------------------------------------------------------------
// M_StringHeight
// [PN] Calculate the total height of a string based on the number of lines
// (accounts for newline characters) and the height of the hu_font characters.
// -----------------------------------------------------------------------------

static int M_StringHeight (const char *string)
{
    const int height = SHORT(hu_font[0]->height);  // Base height of a single line
    int m_lines = 1;  // At least one line by default

    // Count the number of newline characters
    for (const char *ch = string; *ch != '\0'; ++ch)
    {
        if (*ch == '\n')
            ++m_lines;
    }

    return height * m_lines;
}

// -----------------------------------------------------------------------------
// M_WriteText
// Write a string using the hu_font.
// -----------------------------------------------------------------------------

void M_WriteText (int x, int y, const char *string, byte *table)
{
    const char*	ch;
    int w, c, cx, cy;

    ch = string;
    cx = x;
    cy = y;

    dp_translation = table;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        if (c == '\n')
        {
            cx = x;
            cy += 12;
            continue;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx + w > SCREENWIDTH)
        {
            break;
        }

        V_DrawShadowedPatchOptional(cx, cy, 0, hu_font[c]);
        cx+=w;
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// M_WriteTextFade
//  [PN] Write a string using hu_font with custom alpha fade.
// -----------------------------------------------------------------------------

void M_WriteTextFade (int x, int y, const char *string, byte *table, int alpha)
{
    if (alpha <= 0)
    {
        return;
    }

    const char* ch;
    int w, c, cx, cy;

    ch = string;
    cx = x;
    cy = y;

    dp_translation = table;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        if (c == '\n')
        {
            cx = x;
            cy += 12;
            continue;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx + w > SCREENWIDTH)
        {
            break;
        }

        if (alpha >= 255)
        {
            V_DrawShadowedPatchOptional(cx, cy, 0, hu_font[c]);
        }
        else
        {
            V_DrawShadowedPatchOptionalFade(cx, cy, 0, hu_font[c], alpha);
        }

        cx += w;
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// M_WriteTextNoShadow
// Write a string using the hu_font, with forcefully disabled shadow.
// -----------------------------------------------------------------------------

void M_WriteTextNoShadow (int x, int y, const char *string, byte *table)
{
    const char*	ch;
    int w, c, cx, cy;

    ch = string;
    cx = x;
    cy = y;

    dp_translation = table;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        if (c == '\n')
        {
            cx = x;
            cy += 12;
            continue;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx + w > SCREENWIDTH)
        {
            break;
        }

        V_DrawPatch(cx, cy, hu_font[c]);
        cx+=w;
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// M_WriteTextCentered
// [JN] Write a centered string using the hu_font.
// -----------------------------------------------------------------------------

void M_WriteTextCentered (const int y, const char *string, byte *table)
{
    const char *ch;
    const int width = M_StringWidth(string);
    int w, c, cx, cy;

    ch = string;
    cx = ORIGWIDTH/2-width/2;
    cy = y;

    dp_translation = table;

    // find width
    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        c = c - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            continue;
        }

        w = SHORT (hu_font[c]->width);
    }

    // draw it
    cx = ORIGWIDTH/2-width/2;
    ch = string;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx+w > ORIGWIDTH)
        {
            break;
        }
        
        V_DrawShadowedPatchOptional(cx, cy, 0, hu_font[c]);
        cx += w;
    }
    
    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// M_WriteTextCenteredFade
// [PN] Write a centered string using the hu_font with custom alpha fade.
// -----------------------------------------------------------------------------

void M_WriteTextCenteredFade (const int y, const char *string, byte *table, int alpha)
{
    const int width = M_StringWidth(string);

    M_WriteTextFade(ORIGWIDTH / 2 - width / 2, y, string, table, alpha);
}

// -----------------------------------------------------------------------------
// M_WriteTextGlow
// Write a string using the hu_font, with glowing effect.
// -----------------------------------------------------------------------------

void M_WriteTextGlow (int x, int y, const char *string, byte *table1, byte *table2, int alpha)
{
    const char*	ch;
    int w, c, cx, cy;

    ch = string;
    cx = x;
    cy = y;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        if (c == '\n')
        {
            cx = x;
            cy += 12;
            continue;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx + w > SCREENWIDTH)
        {
            break;
        }

        // Base patch
        dp_translation = table1;
        V_DrawShadowedPatchOptional(cx, cy, 0, hu_font[c]);

        // Glowing overlay
        dp_translation = table2;
        if (alpha == 255)
            V_DrawPatch(cx, cy, hu_font[c]);
        else if (alpha > 0)
            V_DrawFadePatch(cx, cy, hu_font[c], alpha);

        cx+=w;
    }

    dp_translation = NULL;
}

// These keys evaluate to a "null" key in Vanilla Doom that allows weird
// jumping in the menus. Preserve this behavior for accuracy.

static boolean IsNullKey(int key)
{
    return key == KEY_PAUSE || key == KEY_CAPSLOCK
        || key == KEY_SCRLCK || key == KEY_NUMLOCK;
}

// -----------------------------------------------------------------------------
// G_ReloadLevel
// [crispy] reload current level / go to next level
// adapted from prboom-plus/src/e6y.c:369-449
// -----------------------------------------------------------------------------

static int G_ReloadLevel (void)
{
    int result = false;

    if (gamestate == GS_LEVEL || gamestate == GS_INTERMISSION)
    {
        // [crispy] restart demos from the map they were started
        if (demorecording)
        {
            gamemap = startmap;
        }
        G_DeferedInitNew(gameskill, gameepisode, gamemap);
        result = true;
    }

    return result;
}

static byte doom_next[6][9] = {
    {12, 13, 19, 15, 16, 17, 18, 21, 14},
    {22, 23, 24, 25, 29, 27, 28, 31, 26},
    {32, 33, 34, 35, 36, 39, 38, 41, 37},
    {42, 49, 44, 45, 46, 47, 48, 51, 43},
    {52, 53, 54, 55, 56, 59, 58, 11, 57},
    {62, 63, 69, 65, 66, 67, 68, 11, 64},
};

static byte doom2_next[33] = {
     2,  3,  4,  5,  6,  7,  8,  9, 10, 11,
    12, 13, 14, 15, 31, 17, 18, 19, 20, 21,
    22, 23, 24, 25, 26, 27, 28, 29, 30, 1,
    32, 16, 3
};

// -----------------------------------------------------------------------------
// G_GotoPrevLevel
//  [PN] Mirror of G_GotoNextLevel: warp to the level that would have led here.
//  Works for both Doom 1 (episode-based) and Doom II (map-based).
//  Keeps the same adjustments for shareware/registered/Sigil/Chex/Hacx.
// -----------------------------------------------------------------------------
static int G_GotoPrevLevel (void)
{
    int changed = false;

    if (gamestate == GS_LEVEL || gamestate == GS_INTERMISSION)
    {
        // Commercial (Doom II / Final Doom / HACX) uses a flat MAP01..MAP32 layout.
        if (gamemode == commercial)
        {
            // Apply the same runtime tweaks as in G_GotoNextLevel.
            if (W_CheckNumForName("map31") < 0)
            {
                doom2_next[14] = 16;   // MAP15 secret → MAP16 if MAP31 missing
            }
            if (gamemission == pack_hacx)
            {
                doom2_next[30] = 16;   // HACX MAP31 forced → MAP16
                doom2_next[20] = 1;    // HACX MAP21 forced → MAP01
            }

            // Find the index i such that doom2_next[i] == current map.
            // That i+1 is the map we came from.
            int prev = gamemap;
            for (int i = 0; i < 33; ++i)
            {
                if (doom2_next[i] == gamemap)
                {
                    prev = i + 1;      // tables are 0-based, maps are 1-based
                    break;
                }
            }

            G_DeferedInitNew(gameskill, gameepisode, prev);
        }
        else
        {
            // Non-commercial (Doom 1 style with episodes)
            if (gamemode == shareware)
            {
                doom_next[0][7] = 11;  // E1M8 secret → E1M1 in shareware
            }
            if (gamemode == registered)
            {
                doom_next[2][7] = 11;  // E3M8 secret → E1M1 in registered
            }

            // Handle Sigil episode presence/absence.
            if (!sigil && !sigil2)
            {
                doom_next[3][7] = 11;  // no Sigil → E4M8 secret → E1M1
            }
            else if (!sigil && sigil2)
            {
                doom_next[3][7] = 61;  // Sigil2 only → E4M8 secret → E6M1
            }
            else if (sigil && !sigil2)
            {
                doom_next[4][7] = 11;  // Sigil only → E5M8 secret → E1M1
            }

            // Chex Quest adjustments.
            if (gameversion == exe_chex)
            {
                doom_next[0][2] = 14;  // E1M3 → E1M4
                doom_next[0][4] = 11;  // E1M5 → E1M1
            }

            // Encode current map as E*10+M (e.g. E2M3 → 23).
            const int cur  = gameepisode * 10 + gamemap;
            int       prev = cur;

            // Search doom_next[e][m] == cur, then (e,m) is the predecessor.
            for (int e = 0; e < 6; ++e)
            {
                for (int m = 0; m < 9; ++m)
                {
                    if (doom_next[e][m] == cur)
                    {
                        prev = (e + 1) * 10 + (m + 1);
                        e = 6;          // break both loops
                        break;
                    }
                }
            }

            const int prev_ep  = prev / 10;
            const int prev_map = prev % 10;
            G_DeferedInitNew(gameskill, prev_ep, prev_map);
        }

        changed = true;
    }

    return changed;
}

// [PN] The level G_GotoNextLevel would warp to, without leaving the current
// one: the status bar asks for it while "idclev" is being typed. False when
// there is no "next" at all, i.e. neither a level nor an intermission is up.
int G_NextLevel (int *epsd, int *map)
{
    if (gamemode == commercial)
    {
        if (W_CheckNumForName("map31") < 0)
        {
            doom2_next[14] = 16;
        }

        if (gamemission == pack_hacx)
        {
            doom2_next[30] = 16;
            doom2_next[20] = 1;
        }

    }
    else
    {
        if (gamemode == shareware)
        {
            doom_next[0][7] = 11;
        }

        if (gamemode == registered)
        {
            doom_next[2][7] = 11;
        }
        
        if (!sigil && !sigil2)
        {
            doom_next[3][7] = 11;
        }
        else if (!sigil && sigil2)
        {
            doom_next[3][7] = 61;
        }
        else if (sigil && !sigil2)
        {
            doom_next[4][7] = 11;
        }

        if (gameversion == exe_chex)
        {
            doom_next[0][2] = 14;
            doom_next[0][4] = 11;
        }
    }

    if (gamestate != GS_LEVEL && gamestate != GS_INTERMISSION)
    {
        return false;
    }

    if (gamemode == commercial)
    {
        *epsd = gameepisode;
        *map = doom2_next[gamemap-1];
    }
    else
    {
        const int level = doom_next[gameepisode - 1][gamemap - 1];

        *epsd = level / 10;
        *map = level % 10;
    }

    return true;
}

// [PN] Same as G_NextLevel, but actually goes there.
static int G_GotoNextLevel (void)
{
    int epsd, map;

    if (!G_NextLevel(&epsd, &map))
    {
        return false;
    }

    G_DeferedInitNew(gameskill, epsd, map);
    return true;
}

// -----------------------------------------------------------------------------
// [PN] Numeric text input for M_INPT menu items
// -----------------------------------------------------------------------------

static void M_StopNumericInput (void)
{
    numInputEnter = false;
    numInputItem = -1;
    numInputLength = 0;
    numInputString[0] = '\0';
    numInputDesc = NULL;
}

static void M_StartNumericInput (const int itemNum)
{
    const menuitem_t *const item = &currentMenu->menuitems[itemNum];

    // Do not start editing a value the item refuses to change right now,
    // e.g. the framerate limit while the framerate is capped.
    if (item->input == NULL
    || (item->input->enabled && !*item->input->enabled))
    {
        S_StartSound(NULL, sfx_oof);
        return;
    }

    numInputEnter = true;
    numInputItem = itemNum;
    numInputDesc = item->input;
    numInputLength = 0;
    numInputString[0] = '\0';

    // Allow as many digits as the largest value has.
    numInputMaxLength = 1;
    for (int max = numInputDesc->max ; max >= 10 ; max /= 10)
    {
        numInputMaxLength++;
    }

    // Keep the cursor on the item and hide the mouse pointer while typing.
    menu_mouse_allow = false;

    S_StartSound(NULL, sfx_swtchn);
}

static void M_CommitNumericInput (void)
{
    if (numInputString[0] != '\0')
    {
        int value = atoi(numInputString);

        value = BETWEEN(numInputDesc->min, numInputDesc->max, value);
        *numInputDesc->value = value;

        // Let the menu routine normalize the value and apply any side effects.
        currentMenu->menuitems[numInputItem].routine(-1);

        S_StartSound(NULL, sfx_stnmov);
    }

    M_StopNumericInput();
}

// Returns the digit of a key press, or -1 if the key is not a digit.
static int M_NumericKeyToDigit (const int key, const int ch)
{
    if (key >= '0' && key <= '9')
    {
        return key - '0';
    }

    if (key >= KEYN_0 && key <= KEYN_9)
    {
        return key - KEYN_0;
    }

    if (ch >= '0' && ch <= '9')
    {
        return ch - '0';
    }

    return -1;
}

static void M_NumericInputResponder (const event_t *const ev)
{
    if (ev->type == ev_mouse)
    {
        // Right mouse button cancels editing, like Escape.
        if (ev->data1 & 2)
        {
            M_StopNumericInput();
            S_StartSound(NULL, sfx_swtchx);
        }

        return;
    }

    if (ev->type != ev_keydown)
    {
        return;
    }

    const int key = ev->data1;
    const int ch  = ev->data2;

    if (key == KEY_ESCAPE || key == key_menu_abort)
    {
        M_StopNumericInput();
        S_StartSound(NULL, sfx_swtchx);
        return;
    }

    if (key == KEY_ENTER || key == key_menu_forward)
    {
        M_CommitNumericInput();
        return;
    }

    if (key == KEY_BACKSPACE)
    {
        if (numInputLength > 0)
        {
            numInputString[--numInputLength] = '\0';
        }

        return;
    }

    const int digit = M_NumericKeyToDigit(key, ch);

    if (digit >= 0 && numInputLength < numInputMaxLength)
    {
        numInputString[numInputLength++] = '0' + digit;
        numInputString[numInputLength] = '\0';
    }
}


//
// CONTROL PANEL
//


//
// M_Responder
//
boolean M_Responder (event_t* ev)
{
    int             ch;
    int             key;
    int             i;
    static unsigned int joybuttons_prev = 0;
    static unsigned int joybuttons_blocked = 0;
    static  int     mousewait = 0;
    static  int     mousey = 0;
    static  int     lasty = 0;
    // [JN] Disable menu left/right controls by mouse movement.
    /*
    static  int     mousex = 0;
    static  int     lastx = 0;
    */

    // In testcontrols mode, none of the function keys should do anything
    // - the only key is escape to quit.

    if (testcontrols)
    {
        if (ev->type == ev_quit
        || (ev->type == ev_keydown
        && (ev->data1 == key_menu_activate || ev->data1 == key_menu_quit)))
        {
            I_Quit();
            return true;
        }

        return false;
    }

    // "close" button pressed on window?
    if (ev->type == ev_quit)
    {
        // First click on close button = bring up quit confirm message.
        // Second click on close button = confirm quit

        if (menuactive && messageToPrint && messageRoutine == M_QuitResponse)
        {
            M_QuitResponse(key_menu_confirm);
        }
        else
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuitDOOM(0);
        }

        return true;
    }

    // [PN] Numeric input consumes every event until committed or canceled.
    if (numInputEnter)
    {
        M_NumericInputResponder(ev);
        return true;
    }

    // key is the key pressed, ch is the actual character typed

    ch = 0;
    key = -1;

    if (ev->type == ev_joystick)
    {
        const unsigned int pressed = (unsigned int) ev->data1;

        // [PN] Keep ignoring blocked buttons while they are still held.
        joybuttons_blocked &= pressed;

        if (GamepadIsBinding)
        {
            // [PN] Bind only on fresh button press, ignoring already-held buttons.
            const unsigned int newly_pressed = pressed & ~joybuttons_prev;

            joybuttons_prev = pressed;

            if (newly_pressed != 0)
            {
                for (int btn = 0; btn < MAX_VIRTUAL_BUTTONS; ++btn)
                {
                    if ((newly_pressed & (1u << btn)) != 0)
                    {
                        M_DoGamepadBind(joyToBind, btn);
                        joyToBind = 0;
                        GamepadIsBinding = false;
                        // [PN] Prevent immediate re-trigger by the same held button.
                        joybuttons_blocked |= (1u << btn);
                        joywait = I_GetTime() + 5;
                        return true;
                    }
                }
            }

            return false;
        }

        // Simulate key presses from joystick events to interact with the menu.

        if (ev->data3 < 0)
        {
            key = key_menu_up;
            joywait = I_GetTime() + 5;
        }
        else if (ev->data3 > 0)
        {
            key = key_menu_down;
            joywait = I_GetTime() + 5;
        }

        if (ev->data2 < 0)
        {
            key = key_menu_left;
            joywait = I_GetTime() + 2;
        }
        else if (ev->data2 > 0)
        {
            key = key_menu_right;
            joywait = I_GetTime() + 2;
        }

#define JOY_BUTTON_MAPPED(x) ((x) >= 0)
#define JOY_BUTTON_PRESSED(x) (JOY_BUTTON_MAPPED(x) && (pressed & ~joybuttons_blocked & (1u << (x))) != 0)

        if (JOY_BUTTON_PRESSED(joybfire))
        {
            // Simulate a 'Y' keypress when Doom show a Y/N dialog with Fire button.
            if (messageToPrint && messageNeedsInput)
            {
                key = key_menu_confirm;
            }
            // Simulate pressing "Enter" when we are supplying a save slot name
            else if (saveStringEnter)
            {
                key = KEY_ENTER;
            }
            else
            {
                // if selecting a save slot via joypad, set a flag
                if (currentMenu == &SaveDef)
                {
                    joypadSave = true;
                }
                key = key_menu_forward;
            }
            joywait = I_GetTime() + 5;
        }
        if (JOY_BUTTON_PRESSED(joybuse))
        {
            // Simulate a 'N' keypress when Doom show a Y/N dialog with Use button.
            if (messageToPrint && messageNeedsInput)
            {
                key = key_menu_abort;
            }
            // If user was entering a save name, back out
            else if (saveStringEnter)
            {
                key = KEY_ESCAPE;
            }
            else
            {
                key = key_menu_back;
            }
            joywait = I_GetTime() + 5;
        }
        if (JOY_BUTTON_PRESSED(joybmenu))
        {
            key = key_menu_activate;
            joywait = I_GetTime() + 5;
        }

        joybuttons_prev = pressed;
    }
    else
    {
        // [JN] Shows the mouse cursor when moved.
        if (ev->data2 || ev->data3)
        {
            menu_mouse_allow = true;
            menu_mouse_allow_click = false;
        }

        if (ev->type == ev_mouse && mousewait < I_GetTime())
        {
            // [crispy] mouse_novert disables controlling the menus with the mouse
            // [JN] Not needed, as menu is fully controllable by mouse wheel and buttons.
            /*
            if (!mouse_novert)
            {
                mousey += ev->data3;
            }
            */
            if (mousey < lasty - 30)
            {
                key = key_menu_down;
                mousewait = I_GetTime() + 5;
                mousey = lasty -= 30;
            }
            else if (mousey > lasty + 30)
            {
                key = key_menu_up;
                mousewait = I_GetTime() + 5;
                mousey = lasty += 30;
            }

            // [JN] Disable menu left/right controls by mouse movement.
            /*
            mousex += ev->data2;
            if (mousex < lastx-30)
            {
                key = key_menu_left;
                mousewait = I_GetTime() + 5;
                mousex = lastx -= 30;
            }
            else if (mousex > lastx+30)
            {
                key = key_menu_right;
                mousewait = I_GetTime() + 5;
                mousex = lastx += 30;
            }
            */

            // [JN] Handle mouse bindings before going any farther.
            // Catch only button pressing events, i.e. ev->data1.
            if (MouseIsBinding && ev->data1 && !ev->data2 && !ev->data3)
            {
                M_DoMouseBind(btnToBind, SDL_mouseButton);
                btnToBind = 0;
                MouseIsBinding = false;
                mousewait = I_GetTime() + 5;
                return true;
            }

            if (ev->data1 & 1)
            {
                // [JN] ASAN: do not proceed with menu routine
                // for -1 position, just open up a game menu.
                if (itemOn == -1)
                {
                    return false;
                }

                if (menuactive && currentMenu->menuitems[itemOn].status == STS_SLDR)
                {
                    // [JN] Allow repetitive on sliders to move it while mouse movement.
                    menu_mouse_allow_click = true;
                }
                else
                if (!ev->data2 && !ev->data3)   // [JN] Do not consider movement as pressing.
                {
                    if (!menuactive && !usergame && !demorecording)
                    {
                        M_StartControlPanel();  // [JN] Open the main menu if the game is not active.
                    }
                    else
                    if (messageToPrint && messageNeedsInput)
                    {
                        key = key_menu_confirm; // [JN] Confirm by left mouse button.
                    }
                    else
                    {
                        key = key_menu_forward;
                    }
                    mousewait = I_GetTime() + 1;
                }
            }

            if (ev->data1 & 2
            && !ev->data2 && !ev->data3)    // [JN] Do not consider movement as pressing.
            {
                if (!menuactive && !usergame && !demorecording)
                {
                    M_StartControlPanel();  // [JN] Open the main menu if the game is not active.
                }
                else
                if (messageToPrint && messageNeedsInput)
                {
                    key = key_menu_abort;   // [JN] Cancel by right mouse button.
                }
                else
                if (saveStringEnter)
                {
                    key = key_menu_abort;
                    saveStringEnter = 0;
                    M_ReadSaveStrings();    // [JN] Reread save strings after cancelation.
                }
                else
                {
                    key = key_menu_back;
                }
                mousewait = I_GetTime() + 1;
            }

            // [JN] Scrolls through menu item values or navigates between pages.
            if (ev->data1 & (1 << 4) && menuactive)  // Wheel down
            {
                if (itemOn == -1
                || (currentMenu->ScrollAR && !saveStringEnter && !KbdIsBinding))
                {
                    M_ScrollPages(1);
                }
                else
                if (currentMenu->menuitems[itemOn].status > 1)
                {
                    // Scroll menu item backward normally, or forward for STS_MUL2
                    currentMenu->menuitems[itemOn].routine(currentMenu->menuitems[itemOn].status != STS_MUL2 ? 0 : 1);
                    S_StartSound(NULL, sfx_stnmov);
                }
                mousewait = I_GetTime();
            }
            else
            if (ev->data1 & (1 << 3) && menuactive)  // Wheel up
            {
                if (itemOn == -1
                || (currentMenu->ScrollAR && !saveStringEnter && !KbdIsBinding))
                {
                    M_ScrollPages(0);
                }
                else
                if (currentMenu->menuitems[itemOn].status > 1)
                {
                    // Scroll menu item forward normally, or backward for STS_MUL2
                    currentMenu->menuitems[itemOn].routine(currentMenu->menuitems[itemOn].status != STS_MUL2 ? 1 : 0);
                    S_StartSound(NULL, sfx_stnmov);
                }
                mousewait = I_GetTime();
            }
        }
        else
        {
            if (ev->type == ev_keydown)
            {
                key = ev->data1;
                ch = ev->data2;
                // [JN] Hide mouse cursor by pressing a key.
                menu_mouse_allow = false;
            }
        }
    }

    if (key == -1)
        return false;

    // Save Game string input
    if (saveStringEnter)
    {
        switch(key)
        {
            case KEY_BACKSPACE:
                if (saveCharIndex > 0)
                {
                    saveCharIndex--;
                    savegamestrings[saveSlot][saveCharIndex] = 0;
                }
                break;

            case KEY_ESCAPE:
                saveStringEnter = 0;
                I_StopTextInput();
                M_StringCopy(savegamestrings[saveSlot], saveOldString, SAVESTRINGSIZE);
                break;

            case KEY_ENTER:
                saveStringEnter = 0;
                I_StopTextInput();
                if (savegamestrings[saveSlot][0])
                    M_DoSave(saveSlot);
                break;

            default:
                // Savegame name entry. This is complicated.
                // Vanilla has a bug where the shift key is ignored when entering
                // a savegame name. If vanilla_keyboard_mapping is on, we want
                // to emulate this bug by using ev->data1. But if it's turned off,
                // it implies the user doesn't care about Vanilla emulation:
                // instead, use ev->data3 which gives the fully-translated and
                // modified key input.

                if (ev->type != ev_keydown)
                {
                    break;
                }
                if (vanilla_keyboard_mapping)
                {
                    ch = ev->data1;
                }
                else
                {
                    ch = ev->data3;
                }

                ch = toupper(ch);

                if (ch != ' '
                && (ch - HU_FONTSTART < 0 || ch - HU_FONTSTART >= HU_FONTSIZE))
                {
                    break;
                }

                if (ch >= 32 && ch <= 127
                && saveCharIndex < SAVESTRINGSIZE - 1
                && M_StringWidth(savegamestrings[saveSlot]) < (SAVESTRINGSIZE - 4) * 8)
                {
                    savegamestrings[saveSlot][saveCharIndex++] = ch;
                    savegamestrings[saveSlot][saveCharIndex] = 0;
                }
                break;
        }
        return true;
    }

    // Take care of any messages that need input
    if (messageToPrint)
    {
        if (messageNeedsInput)
        {
            // [JN] Allow to exclusevely confirm quit game by pressing F10 again.
            if (key == key_menu_quit && messageRoutine == M_QuitResponse)
            {
                I_Quit ();
                return true;
            }

            if (key != ' ' && key != KEY_ESCAPE
            &&  key != key_menu_confirm && key != key_menu_abort
            // [JN] Allow to confirm nightmare, end game and quit by pressing Enter.
            &&  key != key_menu_forward)
            {
                return false;
            }
        }

        menuactive = messageLastMenuActive;
        messageFillBG = false;
        messageToPrint = 0;
        if (messageRoutine)
            messageRoutine(key);

        // [JN] Do not close Save/Load menu after deleting a savegame.
        if (currentMenu != &SaveDef && currentMenu != &LoadDef
        // [JN] Do not close Options menu after pressing "N" in End Game.
        &&  currentMenu != &ID_Def_Main
        // [JN] Do not close bindings menu after keyboard/mouse/gamepad binds reset.
        &&  currentMenu != &ID_Def_Keybinds_6
        &&  currentMenu != &ID_Def_MouseBinds
        &&  currentMenu != &ID_Def_GamepadBinds)
            menuactive = false;
        S_StartSound(NULL, sfx_swtchx);
        return true;
    }

    // [JN] Handle keyboard bindings:
    if (KbdIsBinding)
    {
        if (ev->type == ev_mouse)
        {
            // Reject mouse buttons, but keep binding active.
            return false;
        }

        if (key == KEY_ESCAPE)
        {
            // Pressing ESC will cancel binding and leave key unchanged.
            keyToBind = 0;
            KbdIsBinding = false;
            return false;
        }
        else
        {
            M_DoBind(keyToBind, key);
            keyToBind = 0;
            KbdIsBinding = false;
            return true;
        }
    }

    // [JN] Disallow keyboard pressing and stop binding
    // while mouse binding is active.
    if (MouseIsBinding)
    {
        if (ev->type != ev_mouse)
        {
            btnToBind = 0;
            MouseIsBinding = false;
            return false;
        }
    }

    // [PN] Disallow non-joystick input while gamepad binding is active.
    if (GamepadIsBinding)
    {
        if (key == KEY_ESCAPE)
        {
            joyToBind = 0;
            GamepadIsBinding = false;
            return false;
        }

        return false;
    }

    if ((devparm && (key == key_menu_help || key == key_menu_help2))
    || (key != 0 && (key == key_menu_screenshot || key == key_menu_screenshot2)))
    {
        S_StartSound(NULL, sfx_tink);       // [JN] Add audible feedback
        G_ScreenShot ();
        return true;
    }

    // [PN] Clean screenshot.
    if (key != 0 && (key == key_menu_cleanshot || key == key_menu_cleanshot2))
    {
        R_SetViewSize(15, dp_detail_level);
        S_StartSound(NULL, sfx_tink);
        cleanshot_pending = true;
        return true;
    }

    // F-Keys
    if (!menuactive && !chatmodeon)
    {
        if (key == key_menu_decscreen)      // Screen size down
        {
            if (automapactive)
                return false;
            M_SizeDisplay(0);
            return true;
        }
        else if (key == key_menu_incscreen) // Screen size up
        {
            if (automapactive)
                return false;
            M_SizeDisplay(1);
            return true;
        }
        else if (key == key_menu_help || key == key_menu_help2)     // Help key
        {
            M_StartControlPanel ();

            if (gameversion >= exe_ultimate)
              currentMenu = &ReadDef2;
            else
              currentMenu = &ReadDef1;

            itemOn = 0;
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_save || key == key_menu_save2)     // Save
        {
            M_StartControlPanel();
            S_StartSound(NULL, sfx_swtchn);
            M_SaveGame(0);
            return true;
        }
        else if (key == key_menu_load || key == key_menu_load2)     // Load
        {
            M_StartControlPanel();
            S_StartSound(NULL, sfx_swtchn);
            M_LoadGame(0);
            return true;
        }
        else if (key == key_menu_volume || key == key_menu_volume2)   // Sound Volume
        {
            M_StartControlPanel();
            currentMenu = &SoundDef;
            itemOn = currentMenu->lastOn;
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_detail || key == key_menu_detail2)   // Detail toggle
        {
            M_ChangeDetail(0);
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_qsave || key == key_menu_qsave2)    // Quicksave
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuickSave();
            return true;
        }
        else if (key == key_menu_endgame || key == key_menu_endgame2)  // End game
        {
            S_StartSound(NULL, sfx_swtchn);
            M_EndGame(0);
            return true;
        }
        else if (key == key_menu_messages || key == key_menu_messages2) // Toggle messages
        {
            M_ChangeMessages(0);
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_qload || key == key_menu_qload2)    // Quickload
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuickLoad();
            return true;
        }
        else if (key == key_menu_quit || key == key_menu_quit2)     // Quit DOOM
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuitDOOM(0);
            return true;
        }
        // [PN] Go to previous level.
        else if ((singleplayer) && key != 0 && (key == key_prevlevel || key == key_prevlevel2))
        {
            if (G_GotoPrevLevel())
            return true;
        }
        // [crispy] those two can be considered as shortcuts for the IDCLEV cheat
        // and should be treated as such, i.e. add "if (!netgame)"
        // [JN] Hovewer, allow while multiplayer demos.
        else if ((!netgame || netdemo) && key != 0 && (key == key_reloadlevel || key == key_reloadlevel2))
        {
            if (demoplayback)
            {
                if (demowarp)
                {
                    // [JN] Enable screen render back before replaying.
                    nodrawers = false;
                    singletics = false;
                }
                // [JN] Replay demo lump or file.
                G_DoPlayDemo();
                return true;
            }
            else
            if (G_ReloadLevel())
            return true;
        }
        else if ((!netgame || netdemo) && key != 0 && (key == key_nextlevel || key == key_nextlevel2))
        {
            if (demoplayback)
            {
                // [JN] Go to next level.
                demo_gotonextlvl = true;
                G_DemoGoToNextLevel(true);
                return true;
            }
            else
            if (G_GotoNextLevel())
            return true;
        }
    }

    // [JN] Allow to change gamma while active menu.
    if (key == key_menu_gammad || key == key_menu_gammad2
    ||  key == key_menu_gamma  || key == key_menu_gamma2)
    {
        const int dir = (key == key_menu_gamma || key == key_menu_gamma2) ? 1 /*right*/ : 0 /*left*/;

        vid_gamma = M_INT_Slider(vid_gamma, 0, MAXGAMMA - 1, dir, false);
        CT_SetMessage(&players[consoleplayer], DEH_String(gammalvls[vid_gamma][0]), false, NULL);
        I_SetPalette(st_palette);
        R_InitColormaps();
        I_InitPALTransMaps();
        R_FillBackScreen();
        st_fullupdate = true;

        return true;
    }

    // Pop-up menu?
    if (!menuactive)
    {
        if (key == key_menu_activate)
        {
            M_StartControlPanel();
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        return false;
    }

    //
    // Keys usable within menu
    //

    if (key == key_menu_down)
    {
        // [PN] Move down to the next available item
        do
        {
            itemOn = (itemOn + 1) % currentMenu->numitems;
        } while (currentMenu->menuitems[itemOn].status == STS_SKIP);

        S_StartSound(NULL, sfx_pstop);
        return true;
    }
    else if (key == key_menu_up)
    {
        // [JN] Current menu item was hidden while mouse controls,
        // so move cursor to last one menu item by pressing "up" key.
        if (itemOn == -1)
        {
            itemOn = currentMenu->numitems;
        }

        // [PN] Move back up to the previous available item
        do
        {
            itemOn = (itemOn == 0) ? currentMenu->numitems - 1 : itemOn - 1;
        } while (currentMenu->menuitems[itemOn].status == STS_SKIP);

        S_StartSound(NULL, sfx_pstop);
        return true;
    }
    else if (key == key_menu_activate)
    {
        // [JN] If ESC key behaviour is set to "go back":
        if (menu_esc_key)
        {
            if (currentMenu == &MainDef || currentMenu == &SoundDef
            ||  currentMenu == &LoadDef || currentMenu == &SaveDef)
            {
                goto id_close_menu;  // [JN] Close menu imideatelly.
            }
            else
            {
                goto id_prev_menu;   // [JN] Go to previous menu.
            }
        }
        else
        {
            id_close_menu:
            // Deactivate menu
            currentMenu->lastOn = itemOn;
            M_ClearMenus();
            S_StartSound(NULL, sfx_swtchx);
        }
        return true;
    }
    else if (key == key_menu_back)
    {
        id_prev_menu:
        // Go back to previous menu
        currentMenu->lastOn = itemOn;

        if (currentMenu->prevMenu)
        {
            currentMenu = currentMenu->prevMenu;
            M_Reset_Line_Glow();
            itemOn = currentMenu->lastOn;
            S_StartSound(NULL, sfx_swtchn);
            // [JN] Update mouse cursor position.
            M_ID_MenuMouseControl();
        }
        // [JN] Close menu if pressed "back" in Doom main or ID main menu.
        else if (currentMenu == &MainDef || currentMenu == &ID_Def_Main)
        {
            S_StartSound(NULL, sfx_swtchx);
            M_ClearMenus();
        }
        return true;
    }
    else if (key == key_menu_left)
    {
        // [JN] Go to previous-left menu by pressing Left Arrow.
        if (currentMenu->ScrollAR || itemOn == -1)
        {
            M_ScrollPages(false);
            return true;
        }

        // Slide slider left
        if (currentMenu->menuitems[itemOn].routine
        &&  currentMenu->menuitems[itemOn].status > STS_SWTC)
        {
            currentMenu->menuitems[itemOn].routine(0);
        }
        return true;
    }
    else if (key == key_menu_right)
    {
        // [JN] Go to next-right menu by pressing Right Arrow.
        if (currentMenu->ScrollAR || itemOn == -1)
        {
            M_ScrollPages(true);
            return true;
        }

        // Slide slider right
        if (currentMenu->menuitems[itemOn].routine
        &&  currentMenu->menuitems[itemOn].status > STS_SWTC)
        {
            currentMenu->menuitems[itemOn].routine(1);
        }
        return true;
    }
    else if (key == key_menu_forward && itemOn != -1)
    {
        // Activate menu item
        if (currentMenu->menuitems[itemOn].routine
        &&  currentMenu->menuitems[itemOn].status)
        {
            currentMenu->lastOn = itemOn;

            if (currentMenu->menuitems[itemOn].status == STS_INPT)
            {
                // [PN] Enter or left click starts typing the value.
                M_StartNumericInput(itemOn);
            }
            else
            if (currentMenu->menuitems[itemOn].status == STS_MUL1
            ||  currentMenu->menuitems[itemOn].status == STS_MUL2)
            {
                currentMenu->menuitems[itemOn].routine(1); // right arrow
                S_StartSound(NULL, sfx_stnmov);
            }
            else
            {
                currentMenu->menuitems[itemOn].routine(itemOn);
                S_StartSound(NULL, sfx_pistol);
            }
        }
        return true;
    }
    else if (key == key_menu_del)
    {
        // [crispy] delete a savegame
        if (currentMenu == &LoadDef || currentMenu == &SaveDef)
        {
            if (LoadMenu[itemOn].status)
            {
                currentMenu->lastOn = itemOn;
                M_ConfirmDeleteGame();
                return true;
            }
            else
            {
                return true;
            }
        }
        // [JN] ...or clear key bind.
        else
        if (currentMenu == &ID_Def_Keybinds_1 || currentMenu == &ID_Def_Keybinds_2
        ||  currentMenu == &ID_Def_Keybinds_3 || currentMenu == &ID_Def_Keybinds_4
        ||  currentMenu == &ID_Def_Keybinds_5 || currentMenu == &ID_Def_Keybinds_6)
        {
            M_ClearBind(itemOn);
            return true;
        }
        // [JN] ...or clear mouse bind.
        else
        if (currentMenu == &ID_Def_MouseBinds)
        {
            M_ClearMouseBind(itemOn);
            return true;
        }
        // [PN] ...or clear gamepad bind.
        else
        if (currentMenu == &ID_Def_GamepadBinds)
        {
            M_ClearGamepadBind(itemOn);
            return true;
        }
    }
    else if (key == KEY_PGUP)
    {
        // [JN] Go to previous-left menu by pressing Page Up key.
        if (currentMenu->ScrollPG)
        {
            M_ScrollPages(false);
        }
    }
    else if (key == KEY_PGDN)
    {
        // [JN] Go to next-right menu by pressing Page Down key.
        if (currentMenu->ScrollPG)
        {
            M_ScrollPages(true);
        }
    }
    // Jump to menu item based on first letter:
    else if (ch != 0 || IsNullKey(key))
    {
        // [PN] Combined loops using a cyclic index to traverse the array twice,
        // avoiding code duplication.
        for (i = itemOn + 1; i < currentMenu->numitems + itemOn + 1; i++)
        {
            const int index = i % currentMenu->numitems;

            if (currentMenu->menuitems[index].alphaKey == ch)
            {
                itemOn = index;
                S_StartSound(NULL, sfx_pstop);
                return true;
            }
        }
    }

    return false;
}



//
// M_StartControlPanel
//
void M_StartControlPanel (void)
{
    // intro might call this repeatedly
    if (menuactive)
	return;
    
    menuactive = 1;
    currentMenu = &MainDef;         // JDC
    M_Reset_Line_Glow();
    itemOn = currentMenu->lastOn;   // JDC
    // [JN] Disallow menu items highlighting initially to prevent
    // cursor jumping. It will be allowed by mouse movement.
    menu_mouse_allow = false;
}

// -----------------------------------------------------------------------------
// M_ID_MenuMouseControl
//  [PN/JN] Set menu cursor position under the mouse cursor.
// -----------------------------------------------------------------------------

static void M_ID_MenuMouseControl (void)
{
    // Skip if mouse control disabled or any binding is active
    if (!menu_mouse_allow || KbdIsBinding || MouseIsBinding || GamepadIsBinding)
        return;

    // Precompute scaled horizontal boundaries for the entire menu
    const int left = (currentMenu->x + WIDESCREENDELTA) * vid_resolution;
    const int right = (ORIGWIDTH + WIDESCREENDELTA - currentMenu->x) * vid_resolution;

    // Determine line height based on font size
    const int line_height = currentMenu->smallFont ? ID_MENU_LINEHEIGHT_SMALL : LINEHEIGHT;
    const int slider_height = currentMenu->smallFont ? 3 : 2;
    const int scaled_line_height = line_height * vid_resolution;
    const int base_y = currentMenu->y * vid_resolution;

    // Quick reject: mouse outside horizontal bounds or above menu
    if (menu_mouse_x < left || menu_mouse_x > right || menu_mouse_y < base_y)
    {
        itemOn = -1;
        return;
    }

    // Approximate bottom boundary – if mouse is far below, reject early
    const int max_bottom_estimate = base_y + currentMenu->numitems * scaled_line_height;
    if (menu_mouse_y > max_bottom_estimate)
    {
        itemOn = -1;
        return;
    }

    // Reset selection; will be set if cursor is over an item
    itemOn = -1;

    // Scan menu items from top to bottom
    for (int i = 0; i < currentMenu->numitems; ++i)
    {
        // Skip items that cannot be selected (STS_SKIP = -1)
        if (currentMenu->menuitems[i].status == -1)
            continue;

        // Sliders occupy three lines, normal items one line
        const int mn_lines = (currentMenu->menuitems[i].status == STS_SLDR) ? slider_height : 1;
        const int mn_top = base_y + i * scaled_line_height;
        const int mn_bottom = mn_top + mn_lines * scaled_line_height;

        // If mouse is above current item, further items are even lower - stop scan
        if (menu_mouse_y < mn_top)
            break;

        // Check vertical overlap
        if (menu_mouse_y <= mn_bottom)
        {
            itemOn = i;
            break; // Found the topmost item under cursor (items don't overlap vertically)
        }
    }
}

// -----------------------------------------------------------------------------
// M_ID_HandleSliderMouseControl
//  [PN/JN] Handle slider position setting under the mouse cursor.
// -----------------------------------------------------------------------------

inline static void M_ID_HandleSliderMouseControl (int x, int y, int width, void *value, boolean is_float, float min, float max)
{
    // Ignore if mouse clicks are not allowed (prevents multiple adjustments)
    if (!menu_mouse_allow_click)
        return;

    if (itemOn < 0 || itemOn >= currentMenu->numitems)
        return;

    // Adjust slider boundaries to account for screen resolution and widescreen offset
    const int adj_x = (x + WIDESCREENDELTA) * vid_resolution;
    const int adj_y = y * vid_resolution;
    const int adj_width = width * vid_resolution;
    const int adj_height = LINEHEIGHT * vid_resolution;

    // Verify mouse is within slider boundaries and current item is actually a slider
    const menuitem_t *const item = &currentMenu->menuitems[itemOn];
    if (menu_mouse_x < adj_x - 8 || menu_mouse_x > adj_x + adj_width + 8
    ||  menu_mouse_y < adj_y || menu_mouse_y > adj_y + adj_height
    ||  item->status != STS_SLDR)
        return;

    // [PN] Map the cursor onto the span of the slider gem, not onto the whole
    // widget: the gem for value v sits at x + 8 * v, cells are 8 pixels each.
    const float normalized = (float)(menu_mouse_x - adj_x) / (float)adj_width;
    const float range = max - min;
    boolean value_changed = false;

    // Update the actual value based on cursor position and data type
    if (is_float)
    {
        float *v = (float *)value;
        const float old_value = *v;
        *v = min + normalized * range;
        if (*v < min) *v = min;
        if (*v > max) *v = max;
        value_changed = (old_value != *v);
    }
    else
    {
        int *v = (int *)value;
        const int old_value = *v;
        *v = (int)(min + normalized * range);
        if (*v < (int) min) *v = (int) min;
        if (*v > (int) max) *v = (int) max;
        value_changed = (old_value != *v);
    }

    // Execute the item's routine to handle any side effects
    // and prevent multiple clicks from processing in the same frame
    item->routine(-1);
    menu_mouse_allow_click = false;

    // Provide audio feedback only if the value actually changed
    if (value_changed)
        S_StartSound(NULL, sfx_stnmov);
}

//
// M_Drawer
// Called after the view has been rendered,
// but before it has been blitted.
//
void M_Drawer (void)
{
    static short	x;
    static short	y;
    unsigned int	i;
    unsigned int	max;
    char		string[80];
    const char *name;
    int			start;

    // [JN] Shade background while active menu.
    if (menuactive)
    {
        // Temporary unshade while changing certain settings.
        if (shade_wait < I_GetTime())
        {
            M_ShadeBackground();
        }
        // Always redraw status bar background.
        st_fullupdate = true;
    }

    // [JN] Certain messages (binds reset) needs background filling.
    if (messageFillBG)
    {
        M_FillBackground();
    }

    // Horiz. & Vertically center string and print it.
    if (messageToPrint)
    {
	start = 0;
	y = ORIGHEIGHT/2 - M_StringHeight(messageString) / 2;
	while (messageString[start] != '\0')
	{
	    int foundnewline = 0;

            for (i = 0; i < strlen(messageString + start); i++)
            {
                if (messageString[start + i] == '\n')
                {
                    M_StringCopy(string, messageString + start,
                                 sizeof(string));
                    if (i < sizeof(string))
                    {
                        string[i] = '\0';
                    }

                    foundnewline = 1;
                    start += i + 1;
                    break;
                }
            }

            if (!foundnewline)
            {
                M_StringCopy(string, messageString + start, sizeof(string));
                start += strlen(string);
            }

	    x = ORIGWIDTH/2 - M_StringWidth(string) / 2;
	    M_WriteText(x, y, string, NULL);
	    y += SHORT(hu_font[0]->height);
	}

	return;
    }

    if (!menuactive)
    {
	menu_mouse_allow = false;  // [JN] Disallow cursor if menu is not active.
	return;
    }

    // [PN] Update menu mouse position every frame, not only at tic rate.
    if (vid_uncapped_fps && !numInputEnter)
    {
        I_PollMenuMouse();
        M_ID_MenuMouseControl();
    }

    if (currentMenu->routine)
	currentMenu->routine();         // call Draw routine
    
    // DRAW MENU
    x = currentMenu->x;
    y = currentMenu->y;
    max = currentMenu->numitems;

    if (currentMenu->smallFont)
    {
        // [JN] Draw glowing * symbol.
        if (itemOn != -1)
        M_WriteTextGlow(x - ID_MENU_CURSOR_OFFSET, y + itemOn * ID_MENU_LINEHEIGHT_SMALL, "*",
                            cr[CR_MENU_DARK4], cr[CR_MENU_BRIGHT5],
                            menu_highlight == 1 ? (cursor_tics * 17)        :  // Animated
                            menu_highlight == 0 ? (whichSkull ?  50 : 200)  :  // Off
                                                  (whichSkull ? 100 : 200)) ;  // Static

        for (i = 0 ; i < max ; i++)
        {
            M_WriteTextGlow(x, y, currentMenu->menuitems[i].name, NULL, cr[CR_MENU_BRIGHT5], LINE_ALPHA(i));
            y += ID_MENU_LINEHEIGHT_SMALL;
        }
    }
    else
    {
        // DRAW SKULL
        if (itemOn != -1)
        V_DrawShadowedPatchOptional(x + SKULLXOFF, y - 5 + itemOn * LINEHEIGHT, 0,
                                    W_CacheLumpName(DEH_String(skullName[whichSkull]), PU_CACHE));

        for (i = 0 ; i < max ; i++)
        {
            name = DEH_String(currentMenu->menuitems[i].name);

            if (name[0])
            {
                // Base patch
                V_DrawShadowedPatchOptional(x, y, 0, W_CacheLumpName(name, PU_CACHE));

                // Glowing overlay
                dp_translation = currentMenu->menuitems[i].tics > 0 ? cr[CR_MENU_BRIGHT5] : NULL;
                V_DrawFadePatch(x, y, W_CacheLumpName(name, PU_CACHE), LINE_ALPHA(i));
                dp_translation = NULL;                
            }
            y += LINEHEIGHT;
        }
    }
}


//
// M_ClearMenus
//
static void M_ClearMenus (void)
{
    M_StopNumericInput();
    menuactive = 0;
    menu_mouse_allow = false;  // [JN] Hide cursor on closing menu.
}




//
// M_SetupNextMenu
//
static void M_SetupNextMenu(menu_t *menudef)
{
    M_StopNumericInput();
    currentMenu = menudef;
    M_Reset_Line_Glow();
    itemOn = currentMenu->lastOn;
    // [JN] Update mouse cursor position.
    M_ID_MenuMouseControl();
}


//
// M_Ticker
//
void M_Ticker (void)
{
    if (menuactive == false)
    {
        return;
    }
    
    // [JN] Call the menu control routine for mouse input.
    // [PN] Not while typing: the selection must stay on the edited item.
    if (!numInputEnter)
    {
        M_ID_MenuMouseControl();
    }
    
    if (--skullAnimCounter <= 0)
    {
        whichSkull ^= 1;
        skullAnimCounter = 8;
    }

    // [JN] Cursor glowing animation:
    if (!numInputEnter)
    {
        cursor_tics += cursor_direction ? -1 : 1;
        if (cursor_tics == 0 || cursor_tics == 15)
        {
            cursor_direction = !cursor_direction;
        }
    }

    // [JN] Menu item fading effect:
    // Keep menu item bright or decrease tics for fading effect.
    for (int i = 0 ; i < currentMenu->numitems ; i++)
    {
        if (menu_highlight == 1)
        {
            currentMenu->menuitems[i].tics = (itemOn == i) ? 5 :
                (currentMenu->menuitems[i].tics > 0 ? currentMenu->menuitems[i].tics - 1 : 0);
        }
        else
        if (menu_highlight == 2)
        {
            currentMenu->menuitems[i].tics =
                (itemOn == i) ? 5 : 0;
        }
        else
        {
            currentMenu->menuitems[i].tics = 0;
        }
    }
}


//
// M_Init
//
void M_Init (void)
{
    currentMenu = &MainDef;
    menuactive = 0;
    itemOn = currentMenu->lastOn;
    whichSkull = 0;
    skullAnimCounter = 10;
    messageToPrint = 0;
    messageString = NULL;
    messageLastMenuActive = menuactive;
    quickSaveSlot = -1;

    // [PN] Initialize numeric input functions.
    M_StopNumericInput();
    M_ID_Misc_ShotSetup_SyncInput();

    // [JN] Set cursor position in skill menu to default skill level.
    NewDef.lastOn = level_select[0] = gp_default_skill;

    // [PN] Migrate legacy one-stick defaults to Crispy-like twin-stick layout:
    // Left Y = move, Right X = turn, Left X = strafe, Right Y = look.
    if (use_analog == 0
     && joystick_x_axis == 0
     && joystick_y_axis == 1
     && joystick_strafe_axis == -1
     && joystick_look_axis == -1)
    {
        use_analog = 1;
        joystick_x_axis = 2;
        joystick_y_axis = 1;
        joystick_strafe_axis = 0;
        joystick_look_axis = 3;
    }

    // Here we could catch other version dependencies,
    //  like HELP1/2, and four episodes.

    // The same hacks were used in the original Doom EXEs.

    if (gameversion >= exe_ultimate)
    {
        MainMenu[readthis].routine = M_ReadThis2;
        ReadDef2.prevMenu = NULL;
    }

    if (gameversion >= exe_final && gameversion <= exe_final2)
    {
        ReadDef2.routine = M_DrawReadThisCommercial;
    }

    if (gamemode == commercial)
    {
        MainMenu[readthis] = MainMenu[quitdoom];
        MainDef.numitems--;
        MainDef.y += 8;
        NewDef.prevMenu = &MainDef;
        ReadDef1.routine = M_DrawReadThisCommercial;
        ReadDef1.x = 330;
        ReadDef1.y = 165;
        ReadMenu1[rdthsempty1].routine = M_FinishReadThis;
    }

    // [crispy] Sigil
    if (!sigil && !sigil2)
    {
        EpiDef.numitems = 4;
    }
    else if (sigil != sigil2)
    {
        EpiDef.numitems = 5;
        if (sigil2)
        {
            EpiDef.menuitems = EpisodeMenuSII;
        }
    }

    // Versions of doom.exe before the Ultimate Doom release only had
    // three episodes; if we're emulating one of those then don't try
    // to show episode four. If we are, then do show episode four
    // (should crash if missing).
    if (gameversion < exe_ultimate)
    {
        EpiDef.numitems--;
    }
    // chex.exe shows only one episode.
    else if (gameversion == exe_chex)
    {
        EpiDef.numitems = 1;
    }

    // [JN] Older verions of Doom Shareware does not have M_NMARE patch,
    // so Nightmare is not available (at least in game menu).
    if (W_CheckNumForName(DEH_String("M_NMARE")) < 0)
    {
        NewDef.numitems--;
    }
}

// [crispy] delete a savegame
static char *savegwarning;
static char *save_required_wad;
static char *save_current_wad;
static char save_mapname[9];

// [PN] Release temporary strings used by the savegame WAD mismatch prompt.
static void M_FreeForceLoadData(void)
{
    free(save_required_wad);
    free(save_current_wad);
    save_required_wad = NULL;
    save_current_wad = NULL;
    save_mapname[0] = '\0';
}

// [PN] Handle user choice for WAD mismatch prompt and continue/cancel loading.
static void M_ForceLoadGameResponse(int key)
{
    free(savegwarning);
    savegwarning = NULL;

    if (key == key_menu_confirm && save_current_wad != NULL)
    {
        G_ForceLoadGame();
    }
    else
    {
        M_StartControlPanel();
        M_LoadGame(0);
    }

    M_FreeForceLoadData();
}

// [PN] Build and show savegame WAD mismatch warning before loading.
void M_ForceLoadGame(const char *required_wad, const char *current_wad,
                     const char *mapname)
{
    free(savegwarning);
    savegwarning = NULL;
    M_FreeForceLoadData();

    save_required_wad = M_StringDuplicate(required_wad != NULL ? required_wad : "UNKNOWN");
    save_current_wad = (current_wad != NULL) ? M_StringDuplicate(current_wad) : NULL;
    M_StringCopy(save_mapname, mapname != NULL ? mapname : "", sizeof(save_mapname));

    if (save_current_wad != NULL)
    {
        savegwarning =
        M_StringJoin("this savegame requires the file\n",
                     save_required_wad, "\n",
                     "to restore ", save_mapname, ".\n\n",
                     "continue to restore from\n",
                     save_current_wad, "?\n\n",
                     PRESSYN, NULL);
    }
    else
    {
        savegwarning =
        M_StringJoin("this savegame requires the file\n",
                     save_required_wad, "\n",
                     "to restore a map that is\n",
                     "currently not available!\n\n",
                     PRESSKEY, NULL);
    }

    M_StartMessage(savegwarning, M_ForceLoadGameResponse, save_current_wad != NULL);
    messageToPrint = 2;
    S_StartSound(NULL,sfx_swtchn);
}

static void M_ConfirmDeleteGameResponse (int key)
{
	free(savegwarning);
	savegwarning = NULL;

	if (key == key_menu_confirm)
	{
		char name[256];

		M_StringCopy(name, P_SaveGameFile(itemOn), sizeof(name));
		remove(name);

		if (itemOn == quickSaveSlot)
			quickSaveSlot = -1;

		M_ReadSaveStrings();
	}
}

void M_ConfirmDeleteGame (void)
{
	free(savegwarning);
	savegwarning = NULL;

	savegwarning =
	M_StringJoin("delete savegame\n\n", "\"", savegamestrings[itemOn], "\"", " ?\n\n",
	             PRESSYN, NULL);

	M_StartMessage(savegwarning, M_ConfirmDeleteGameResponse, true);
	messageToPrint = 2;
	S_StartSound(NULL,sfx_swtchn);
}


// =============================================================================
//
//            [JN/PN] Keyboard, mouse and gamepad binding routines.
//                   Drawing, coloring, checking and binding.
//
// =============================================================================

enum {
    keyboard,
    mouse,
    gamepad,
};

static struct {
    int key;
    char *name;
} key_names[] = KEY_NAMES_ARRAY;

static char *M_MakeBindName (int itemSetOn, int key, int type)
{
    if (itemOn == itemSetOn && (KbdIsBinding || MouseIsBinding || GamepadIsBinding))
    {
        return "?";  // Means binding now
    }
    else
    {
        if (type == keyboard)
        {
            for (int i = 0; (size_t)i < arrlen(key_names); ++i)
            {
                if (key_names[i].key == key)
                    return key_names[i].name;
            }
            return "---";  // Means empty
        }
        else if (type == mouse)
        {
            char  num[8]; 

            M_snprintf(num, 8, "%d", key + 1);
            char *other_button = M_StringJoin("BTN", num, NULL);

            switch (key)
            {
                case -1:  return  "---";         break;  // Means empty
                case  0:  return  "LEFT";        break;
                case  1:  return  "RIGHT";       break;
                case  2:  return  "MIDDLE";      break;
                case  3:  return  "WHLUP";       break;
                case  4:  return  "WHLDN";       break;
                default:  return  other_button;  break;
            }
        }
        else
        {
            char num[8];

            M_snprintf(num, 8, "%d", key + 1);
            char *other_button = M_StringJoin("PAD", num, NULL);

            switch (key)
            {
                case -1:                              return "---";
                case SDL_CONTROLLER_BUTTON_A:         return "A";
                case SDL_CONTROLLER_BUTTON_B:         return "B";
                case SDL_CONTROLLER_BUTTON_X:         return "X";
                case SDL_CONTROLLER_BUTTON_Y:         return "Y";
                case SDL_CONTROLLER_BUTTON_BACK:      return "BACK";
                case SDL_CONTROLLER_BUTTON_GUIDE:     return "GUIDE";
                case SDL_CONTROLLER_BUTTON_START:     return "START";
                case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "LSTICK";
                case SDL_CONTROLLER_BUTTON_RIGHTSTICK:return "RSTICK";
                case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  return "LSHOULDR";
                case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "RSHOULDR";
                case SDL_CONTROLLER_BUTTON_DPAD_UP:   return "DPAD_UP";
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "DPAD_DN";
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "DPAD_LT";
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:return "DPAD_RT";
                case GAMEPAD_BUTTON_TRIGGERLEFT:      return "LTRIGGER";
                case GAMEPAD_BUTTON_TRIGGERRIGHT:     return "RTRIGGER";
                default:                              return other_button;
            }
        }
    }
}

static char *M_NameBind (int itemSetOn, int key1, int key2, int type)
{
    static char buf[32];
    const int empty_val = (type == keyboard ? 0 : -1);

    // Binding right now
    if (itemOn == itemSetOn && (KbdIsBinding || MouseIsBinding || GamepadIsBinding))
        return "?";

    // Both empty
    if (key1 == empty_val && key2 == empty_val)
        return "---";

    // Only one bind
    if (key2 == empty_val) return M_MakeBindName(itemSetOn, key1, type);
    if (key1 == empty_val) return M_MakeBindName(itemSetOn, key2, type);

    // Both binds
    const char *a = M_MakeBindName(itemSetOn, key1, type);
    const char *b = M_MakeBindName(itemSetOn, key2, type);
    M_snprintf(buf, sizeof(buf), "%s OR %s", a, b);
    return buf;
}

static void M_DoBindAction (int *slot1, int *slot2, int key, int type)
{
    const int empty_val = (type == keyboard ? 0 : -1);

    // [PN] 0) Ignore "empty" keys just in case
    if (key == empty_val)
    {
        return;
    }

    // [PN] 1) Toggle: re-binding the same key removes it
    if (*slot1 == key)
    {
        // clear primary slot and compact in-place: move alt -> primary
        *slot1 = empty_val;
        if (*slot2 != empty_val)
        {
            *slot1 = *slot2;
            *slot2 = empty_val;
        }
        return;
    }
    if (*slot2 == key)
    {
        // clear only the alt slot
        *slot2 = empty_val;
        return;
    }

    // [PN] 2) Global de-dup: remove this key from all other actions (both slots)
    if (type == keyboard)
    {
        M_CheckBind(key);
    }
    else if (type == mouse)
    {
        M_CheckMouseBind(key);
    }
    else
    {
        M_CheckGamepadBind(key);
    }

    // [PN] 3) Assign: to first empty; if both occupied, overwrite alt
    if (*slot1 == empty_val)      *slot1 = key;
    else if (*slot2 == empty_val) *slot2 = key;
    else                          *slot2 = key;
}

// -----------------------------------------------------------------------------
// M_DrawBindFooter
//  Draw footer in key binding pages with numeration.
// -----------------------------------------------------------------------------

static void M_DrawBindFooter (char *pagenum, boolean drawPages)
{
    const char *string = "PRESS ENTER TO BIND, DEL TO CLEAR";

    if (drawPages)
    {
        M_WriteTextCentered(171, string, cr[CR_MENU_DARK1]);
        M_WriteText(ID_MENU_LEFTOFFSET, 180, "< PGUP", cr[CR_MENU_DARK3]);
        M_WriteTextCentered(180, M_StringJoin("PAGE ", pagenum, "/6", NULL), cr[CR_MENU_DARK2]);
        M_WriteText(ORIGWIDTH - ID_MENU_LEFTOFFSET - M_StringWidth("PGDN >"), 180, "PGDN >", cr[CR_MENU_DARK3]);
    }
    else
    {
        M_WriteTextCentered(180, string, cr[CR_MENU_DARK1]);
    }
}

// -----------------------------------------------------------------------------
// M_DrawGamepadPagesFooter
//  Draw footer for gamepad bindings pages with 3-page numeration.
// -----------------------------------------------------------------------------

static void M_DrawGamepadPagesFooter (const char *pagenum)
{
    M_WriteText(ID_MENU_LEFTOFFSET, 180, "< PGUP", cr[CR_MENU_DARK3]);
    M_WriteTextCentered(180, M_StringJoin("PAGE ", pagenum, "/3", NULL), cr[CR_MENU_DARK2]);
    M_WriteText(ORIGWIDTH - ID_MENU_LEFTOFFSET - M_StringWidth("PGDN >"), 180, "PGDN >", cr[CR_MENU_DARK3]);
}


// =============================================================================
//
//                            Keyboard binding routines
//
// =============================================================================

typedef enum
{
    KBS_GLOBAL,
    KBS_AUTOMAP_ONLY,
    KBS_SENDTO_ONLY,
} keybind_scope_t;

typedef struct
{
    int bindnum;
    const menu_t *menu;
    int item;
    int *slot1;
    int *slot2;
    int default1;
    int default2;
    keybind_scope_t scope;
} KeyBindEntry_t;

#define KEYBIND_ENTRY(bindnum, menu_ptr, item_idx, key1, key2, def1, def2, scope_mode) \
    { bindnum, menu_ptr, item_idx, &(key1), &(key2), def1, def2, scope_mode }

static const KeyBindEntry_t keybinds[] =
{
    // Page 1
    KEYBIND_ENTRY(100, &ID_Def_Keybinds_1, 0,  key_up,          key_up2,          'w',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(101, &ID_Def_Keybinds_1, 1,  key_down,        key_down2,        's',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(102, &ID_Def_Keybinds_1, 2,  key_left,        key_left2,        KEY_LEFTARROW,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(103, &ID_Def_Keybinds_1, 3,  key_right,       key_right2,       KEY_RIGHTARROW, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(104, &ID_Def_Keybinds_1, 4,  key_strafeleft,  key_strafeleft2,  'a',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(105, &ID_Def_Keybinds_1, 5,  key_straferight, key_straferight2, 'd',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(106, &ID_Def_Keybinds_1, 6,  key_speed,       key_speed2,       KEY_RSHIFT,     0, KBS_GLOBAL),
    KEYBIND_ENTRY(107, &ID_Def_Keybinds_1, 7,  key_strafe,      key_strafe2,      KEY_RALT,       0, KBS_GLOBAL),
    KEYBIND_ENTRY(108, &ID_Def_Keybinds_1, 8,  key_180turn,     key_180turn2,     0,              0, KBS_GLOBAL),
    KEYBIND_ENTRY(109, &ID_Def_Keybinds_1, 10, key_fire,        key_fire2,        KEY_RCTRL,      0, KBS_GLOBAL),
    KEYBIND_ENTRY(110, &ID_Def_Keybinds_1, 11, key_use,         key_use2,         ' ',            0, KBS_GLOBAL),

    // Page 2
    KEYBIND_ENTRY(200, &ID_Def_Keybinds_2, 0,  key_autorun,       key_autorun2,       KEY_CAPSLOCK, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(201, &ID_Def_Keybinds_2, 1,  key_mouse_look,    key_mouse_look2,    0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(202, &ID_Def_Keybinds_2, 2,  key_novert,        key_novert2,        0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(203, &ID_Def_Keybinds_2, 4,  key_prevlevel,     key_prevlevel2,     0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(204, &ID_Def_Keybinds_2, 5,  key_reloadlevel,   key_reloadlevel2,   0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(205, &ID_Def_Keybinds_2, 6,  key_nextlevel,     key_nextlevel2,     0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(206, &ID_Def_Keybinds_2, 7,  key_demospeed,     key_demospeed2,     0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(207, &ID_Def_Keybinds_2, 8,  key_flip_levels,   key_flip_levels2,   0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(208, &ID_Def_Keybinds_2, 9,  key_widget_enable, key_widget_enable2, 0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(209, &ID_Def_Keybinds_2, 11, key_spectator,     key_spectator2,     0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(210, &ID_Def_Keybinds_2, 12, key_freeze,        key_freeze2,        0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(211, &ID_Def_Keybinds_2, 13, key_notarget,      key_notarget2,      0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(212, &ID_Def_Keybinds_2, 14, key_buddha,        key_buddha2,        0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(213, &ID_Def_Keybinds_2, 15, key_shorttics,     key_shorttics2,     0,            0, KBS_GLOBAL),

    // Page 3
    KEYBIND_ENTRY(300, &ID_Def_Keybinds_3, 0,  key_speed_up,    key_speed_up2,    0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(301, &ID_Def_Keybinds_3, 1,  key_speed_down,  key_speed_down2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(302, &ID_Def_Keybinds_3, 2,  key_speed_reset, key_speed_reset2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(303, &ID_Def_Keybinds_3, 3,  key_rewind,      key_rewind2,      0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(304, &ID_Def_Keybinds_3, 5,  key_weapon1,     key_weapon1_2,    '1', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(305, &ID_Def_Keybinds_3, 6,  key_weapon2,     key_weapon2_2,    '2', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(306, &ID_Def_Keybinds_3, 7,  key_weapon3,     key_weapon3_2,    '3', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(307, &ID_Def_Keybinds_3, 8,  key_weapon4,     key_weapon4_2,    '4', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(308, &ID_Def_Keybinds_3, 9,  key_weapon5,     key_weapon5_2,    '5', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(309, &ID_Def_Keybinds_3, 10, key_weapon6,     key_weapon6_2,    '6', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(310, &ID_Def_Keybinds_3, 11, key_weapon7,     key_weapon7_2,    '7', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(311, &ID_Def_Keybinds_3, 12, key_weapon8,     key_weapon8_2,    '8', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(312, &ID_Def_Keybinds_3, 13, key_prevweapon,  key_prevweapon2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(313, &ID_Def_Keybinds_3, 14, key_nextweapon,  key_nextweapon2,  0,   0, KBS_GLOBAL),

    // Page 4
    KEYBIND_ENTRY(400, &ID_Def_Keybinds_4, 0,  key_map_toggle,    key_map_toggle2,    KEY_TAB,      0, KBS_GLOBAL),
    KEYBIND_ENTRY(401, &ID_Def_Keybinds_4, 1,  key_map_mini,      key_map_mini2,      0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(402, &ID_Def_Keybinds_4, 2,  key_map_zoomin,    key_map_zoomin2,    '=',  KEYP_PLUS, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(403, &ID_Def_Keybinds_4, 3,  key_map_zoomout,   key_map_zoomout2,   '-', KEYP_MINUS, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(404, &ID_Def_Keybinds_4, 4,  key_map_maxzoom,   key_map_maxzoom2,   '0',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(405, &ID_Def_Keybinds_4, 5,  key_map_follow,    key_map_follow2,    'f',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(406, &ID_Def_Keybinds_4, 6,  key_map_rotate,    key_map_rotate2,    'r',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(407, &ID_Def_Keybinds_4, 7,  key_map_overlay,   key_map_overlay2,   'o',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(408, &ID_Def_Keybinds_4, 8,  key_map_mousepan,  key_map_mousepan2,  0,            0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(409, &ID_Def_Keybinds_4, 9,  key_map_highlight, key_map_highlight2, 'h',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(410, &ID_Def_Keybinds_4, 10, key_map_grid,      key_map_grid2,      'g',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(411, &ID_Def_Keybinds_4, 11, key_map_mark,      key_map_mark2,      'm',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(412, &ID_Def_Keybinds_4, 12, key_map_clearmark, key_map_clearmark2, 'c',          0, KBS_AUTOMAP_ONLY),

    // Page 5
    KEYBIND_ENTRY(500, &ID_Def_Keybinds_5, 0,  key_menu_help,     key_menu_help2,     KEY_F1,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(501, &ID_Def_Keybinds_5, 1,  key_menu_save,     key_menu_save2,     KEY_F2,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(502, &ID_Def_Keybinds_5, 2,  key_menu_load,     key_menu_load2,     KEY_F3,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(503, &ID_Def_Keybinds_5, 3,  key_menu_volume,   key_menu_volume2,   KEY_F4,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(504, &ID_Def_Keybinds_5, 4,  key_menu_detail,   key_menu_detail2,   KEY_F5,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(505, &ID_Def_Keybinds_5, 5,  key_menu_qsave,    key_menu_qsave2,    KEY_F6,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(506, &ID_Def_Keybinds_5, 6,  key_menu_endgame,  key_menu_endgame2,  KEY_F7,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(507, &ID_Def_Keybinds_5, 7,  key_menu_messages, key_menu_messages2, KEY_F8,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(508, &ID_Def_Keybinds_5, 8,  key_menu_qload,    key_menu_qload2,    KEY_F9,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(509, &ID_Def_Keybinds_5, 9,  key_menu_quit,     key_menu_quit2,     KEY_F10, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(510, &ID_Def_Keybinds_5, 10, key_menu_gammad,   key_menu_gammad2,   0,       0, KBS_GLOBAL),
    KEYBIND_ENTRY(511, &ID_Def_Keybinds_5, 11, key_menu_gamma,    key_menu_gamma2,    KEY_F11, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(512, &ID_Def_Keybinds_5, 12, key_spy,           key_spy2,           KEY_F12, 0, KBS_GLOBAL),

    // Page 6
    KEYBIND_ENTRY(600, &ID_Def_Keybinds_6, 0,  key_pause,              key_pause2,              KEY_PAUSE,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(601, &ID_Def_Keybinds_6, 1,  key_menu_screenshot,    key_menu_screenshot2,    KEY_PRTSCR, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(602, &ID_Def_Keybinds_6, 2,  key_menu_cleanshot,     key_menu_cleanshot2,     0,          0, KBS_GLOBAL),
    KEYBIND_ENTRY(603, &ID_Def_Keybinds_6, 3,  key_message_refresh,    key_message_refresh2,    KEY_ENTER,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(604, &ID_Def_Keybinds_6, 4,  key_demo_quit,          key_demo_quit2,          'q',        0, KBS_GLOBAL),
    KEYBIND_ENTRY(605, &ID_Def_Keybinds_6, 5,  key_switch_ost,         key_switch_ost2,         0,          0, KBS_GLOBAL),
    KEYBIND_ENTRY(606, &ID_Def_Keybinds_6, 7,  key_multi_msg,          key_multi_msg2,          't',        0, KBS_GLOBAL),
    KEYBIND_ENTRY(607, &ID_Def_Keybinds_6, 8,  key_multi_msgplayer[0], key_multi_msgplayer2[0], 'g',        0, KBS_SENDTO_ONLY),
    KEYBIND_ENTRY(608, &ID_Def_Keybinds_6, 9,  key_multi_msgplayer[1], key_multi_msgplayer2[1], 'i',        0, KBS_SENDTO_ONLY),
    KEYBIND_ENTRY(609, &ID_Def_Keybinds_6, 10, key_multi_msgplayer[2], key_multi_msgplayer2[2], 'b',        0, KBS_SENDTO_ONLY),
    KEYBIND_ENTRY(610, &ID_Def_Keybinds_6, 11, key_multi_msgplayer[3], key_multi_msgplayer2[3], 'r',        0, KBS_SENDTO_ONLY),
};

#undef KEYBIND_ENTRY

// -----------------------------------------------------------------------------
// M_KeybindScopeAllowsCheck
//  Automap binds clash only with each other, the rest share one space.
//  The action being bound is looked up in the table, not in currentMenu.
// -----------------------------------------------------------------------------

static boolean M_KeybindScopeAllowsCheck (const KeyBindEntry_t *const entry)
{
    keybind_scope_t binding = KBS_GLOBAL;

    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (keybinds[i].bindnum == keyToBind)
        {
            binding = keybinds[i].scope;
            break;
        }
    }

    return (binding == KBS_AUTOMAP_ONLY) == (entry->scope == KBS_AUTOMAP_ONLY);
}

// -----------------------------------------------------------------------------
// M_StartBind
//  Indicate that key binding is started (KbdIsBinding), and
//  pass internal number (keyToBind) for binding a new key.
// -----------------------------------------------------------------------------

static void M_StartBind (int keynum)
{
    KbdIsBinding = true;
    keyToBind = keynum;
}

// -----------------------------------------------------------------------------
// M_CheckBind
//  Check if pressed key is already binded, clear previous bind if found.
//  The unbind scope is controlled by keybind metadata table.
// -----------------------------------------------------------------------------

static void M_CheckBind (int key)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (!M_KeybindScopeAllowsCheck(&keybinds[i]))
        {
            continue;
        }

        if (*keybinds[i].slot1 == key)
        {
            *keybinds[i].slot1 = 0;
        }
        if (*keybinds[i].slot2 == key)
        {
            *keybinds[i].slot2 = 0;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DoBind
//  By catching internal bind number (keynum), do actual binding
//  of pressed key (key) to real keybind.
// -----------------------------------------------------------------------------

static void M_DoBind (int keynum, int key)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (keybinds[i].bindnum == keynum)
        {
            M_DoBindAction(keybinds[i].slot1, keybinds[i].slot2, key, keyboard);
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ClearBind
//  Clear key bind on the line where cursor is placed (itemOn).
// -----------------------------------------------------------------------------

static void M_ClearBind (int item_On)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (keybinds[i].menu == currentMenu && keybinds[i].item == item_On)
        {
            *keybinds[i].slot1 = 0;
            *keybinds[i].slot2 = 0;
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ResetBinds
//  Reset all keyboard binding to it's defaults.
// -----------------------------------------------------------------------------

static void M_ResetBinds (void)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        *keybinds[i].slot1 = keybinds[i].default1;
        *keybinds[i].slot2 = keybinds[i].default2;
    }
}

// -----------------------------------------------------------------------------
// M_DrawBindKey
//  Do double keyboard bind drawing.
// -----------------------------------------------------------------------------

static void M_DrawBindKey (int itemNum, int yPos, int key1, int key2)
{
    const boolean empty = (key1 == 0 && key2 == 0);
    char *text = M_NameBind(itemNum, key1, key2, keyboard);

    M_WriteTextGlow(M_ItemRightAlign(text), yPos, text,
        itemOn == itemNum && KbdIsBinding ? cr[CR_YELLOW] : (empty ? cr[CR_RED] : cr[CR_GREEN]),
        itemOn == itemNum && KbdIsBinding ? cr[CR_YELLOW_BRIGHT] : (empty ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]),
        LINE_ALPHA(itemNum));
}


// =============================================================================
//
//                            Mouse binding routines
//
// =============================================================================

typedef struct
{
    int bindnum;
    int item;
    int *slot1;
    int *slot2;
    int default1;
    int default2;
} MouseBindEntry_t;

#define MOUSEBIND_ENTRY(bindnum, item_idx, btn1, btn2, def1, def2) \
    { bindnum, item_idx, &(btn1), &(btn2), def1, def2 }

static const MouseBindEntry_t mousebinds[] =
{
    MOUSEBIND_ENTRY(1000, 0, mousebfire,        mousebfire2,        0,  -1),
    MOUSEBIND_ENTRY(1001, 1, mousebforward,     mousebforward2,     2,  -1),
    MOUSEBIND_ENTRY(1002, 2, mousebbackward,    mousebbackward2,   -1,  -1),
    MOUSEBIND_ENTRY(1003, 3, mousebuse,         mousebuse2,        -1,  -1),
    MOUSEBIND_ENTRY(1004, 4, mousebspeed,       mousebspeed2,      -1,  -1),
    MOUSEBIND_ENTRY(1005, 5, mousebstrafe,      mousebstrafe2,      1,  -1),
    MOUSEBIND_ENTRY(1006, 6, mousebstrafeleft,  mousebstrafeleft2, -1,  -1),
    MOUSEBIND_ENTRY(1007, 7, mousebstraferight, mousebstraferight2,-1,  -1),
    MOUSEBIND_ENTRY(1008, 8, mousebprevweapon,  mousebprevweapon2,  4,  -1),
    MOUSEBIND_ENTRY(1009, 9, mousebnextweapon,  mousebnextweapon2,  3,  -1),
};

#undef MOUSEBIND_ENTRY


// -----------------------------------------------------------------------------
// M_StartMouseBind
//  Indicate that mouse button binding is started (MouseIsBinding),
//  and pass internal number (btnToBind) for binding a new button.
// -----------------------------------------------------------------------------

static void M_StartMouseBind (int btn)
{
    MouseIsBinding = true;
    btnToBind = btn;
}

// -----------------------------------------------------------------------------
// M_CheckMouseBind
//  Check if pressed button is already binded, clear previous bind if found.
// -----------------------------------------------------------------------------

static void M_CheckMouseBind (int btn)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        if (*mousebinds[i].slot1 == btn)
        {
            *mousebinds[i].slot1 = -1;
        }
        if (*mousebinds[i].slot2 == btn)
        {
            *mousebinds[i].slot2 = -1;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DoMouseBind
//  By catching internal bind number (btnnum), do actual binding
//  of pressed button (btn) to real mouse bind.
// -----------------------------------------------------------------------------

static void M_DoMouseBind (int btnnum, int btn)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        if (mousebinds[i].bindnum == btnnum)
        {
            M_DoBindAction(mousebinds[i].slot1, mousebinds[i].slot2, btn, mouse);
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ClearMouseBind
//  Clear mouse bind on the line where cursor is placed (itemOn).
// -----------------------------------------------------------------------------

static void M_ClearMouseBind (int item_On)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        if (mousebinds[i].item == item_On)
        {
            *mousebinds[i].slot1 = -1;
            *mousebinds[i].slot2 = -1;
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DrawBindButton
//  Do mouse button bind drawing.
// -----------------------------------------------------------------------------

static void M_DrawBindButton (int itemNum, int yPos, int btn1, int btn2)
{
    const boolean empty = (btn1 == -1 && btn2 == -1);
    char *text = M_NameBind(itemNum, btn1, btn2, mouse);

    M_WriteTextGlow(M_ItemRightAlign(text), yPos, text,
        itemOn == itemNum && MouseIsBinding ? cr[CR_YELLOW] : (empty ? cr[CR_RED] : cr[CR_GREEN]),
        itemOn == itemNum && MouseIsBinding ? cr[CR_YELLOW_BRIGHT] : (empty ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]),
        LINE_ALPHA(itemNum));
}

// -----------------------------------------------------------------------------
// M_ResetBinds
//  Reset all mouse binding to it's defaults.
// -----------------------------------------------------------------------------

static void M_ResetMouseBinds (void)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        *mousebinds[i].slot1 = mousebinds[i].default1;
        *mousebinds[i].slot2 = mousebinds[i].default2;
    }
}


// =============================================================================
//
//                            Gamepad binding routines
//
// =============================================================================

typedef struct
{
    int bindnum;
    int item;
    int *slot;
    int default_value;
} GamepadBindEntry_t;

#define GAMEPADBIND_ENTRY(bindnum, item_idx, slot_ref, def) \
    { bindnum, item_idx, &(slot_ref), def }

static const GamepadBindEntry_t gamepadbinds[] =
{
    GAMEPADBIND_ENTRY(2000, 2,  joybfire,        0),
    GAMEPADBIND_ENTRY(2001, 3,  joybstrafe,      1),
    GAMEPADBIND_ENTRY(2002, 4,  joybuse,         2),
    GAMEPADBIND_ENTRY(2003, 5,  joybspeed,      -1),
    GAMEPADBIND_ENTRY(2004, 6,  joybstrafeleft, -1),
    GAMEPADBIND_ENTRY(2005, 7,  joybstraferight,-1),
    GAMEPADBIND_ENTRY(2006, 8,  joybprevweapon,  9),
    GAMEPADBIND_ENTRY(2007, 9,  joybnextweapon, 10),
    GAMEPADBIND_ENTRY(2008, 10, joybmenu,        6),
    GAMEPADBIND_ENTRY(2009, 11, joybautomap,     3),
};

#undef GAMEPADBIND_ENTRY

// -----------------------------------------------------------------------------
// M_StartGamepadBind
//  Indicate that gamepad button binding is started (GamepadIsBinding),
//  and pass internal number (joyToBind) for binding a new gamepad button.
// -----------------------------------------------------------------------------

static void M_StartGamepadBind (int btn)
{
    if (gamepad_enable && I_HasController())
    {
        GamepadIsBinding = true;
        joyToBind = btn;
    }
}

// -----------------------------------------------------------------------------
// M_CheckGamepadBind
//  Check if pressed button is already binded, clear previous bind if found.
// -----------------------------------------------------------------------------

static void M_CheckGamepadBind (int btn)
{
    for (size_t i = 0; i < sizeof(gamepadbinds) / sizeof(gamepadbinds[0]); i++)
    {
        if (*gamepadbinds[i].slot == btn)
        {
            *gamepadbinds[i].slot = -1;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DoGamepadBind
//  By catching internal bind number (btnnum), do actual binding
//  of pressed gamepad button (btn) to real gamepad bind.
// -----------------------------------------------------------------------------

static void M_DoGamepadBind (int btnnum, int btn)
{
    for (size_t i = 0; i < sizeof(gamepadbinds) / sizeof(gamepadbinds[0]); i++)
    {
        if (gamepadbinds[i].bindnum == btnnum)
        {
            if (*gamepadbinds[i].slot == btn)
            {
                *gamepadbinds[i].slot = -1;
            }
            else
            {
                M_CheckGamepadBind(btn);
                *gamepadbinds[i].slot = btn;
            }
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ClearGamepadBind
//  Clear gamepad bind on the line where cursor is placed (itemOn).
// -----------------------------------------------------------------------------

static void M_ClearGamepadBind (int item_On)
{
    if (gamepad_enable && I_HasController())
    {
        for (size_t i = 0; i < sizeof(gamepadbinds) / sizeof(gamepadbinds[0]); i++)
        {
            if (gamepadbinds[i].item == item_On)
            {
                *gamepadbinds[i].slot = -1;
                return;
            }
        }
    }
}

// -----------------------------------------------------------------------------
// M_DrawBindGamepad
//  Draw single gamepad button bind.
// -----------------------------------------------------------------------------

static void M_DrawBindGamepad (int itemNum, int yPos, int btn)
{
    const boolean empty = (btn == -1);
    char *text = M_NameBind(itemNum, btn, -1, gamepad);

    M_WriteTextGlow(M_ItemRightAlign(text), yPos, text,
        itemOn == itemNum && GamepadIsBinding ? cr[CR_YELLOW] : (empty ? cr[CR_RED] : cr[CR_GREEN]),
        itemOn == itemNum && GamepadIsBinding ? cr[CR_YELLOW_BRIGHT] : (empty ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]),
        LINE_ALPHA(itemNum));
}

// -----------------------------------------------------------------------------
// M_ResetGamepadBinds
//  Reset all gamepad bindings to defaults.
// -----------------------------------------------------------------------------

static void M_ResetGamepadBinds (void)
{
    for (size_t i = 0; i < sizeof(gamepadbinds) / sizeof(gamepadbinds[0]); i++)
    {
        *gamepadbinds[i].slot = gamepadbinds[i].default_value;
    }

    // [PN] Reset advanced gamepad settings shown on pages 2/3 and 3/3.
    use_analog = 1;
    joystick_turn_sensitivity = 10;
    joystick_move_sensitivity = 10;
    joystick_look_sensitivity = 10;

    joystick_x_axis = 2;
    joystick_y_axis = 1;
    joystick_strafe_axis = 0;
    joystick_look_axis = 3;

    joystick_x_invert = 0;
    joystick_y_invert = 0;
    joystick_strafe_invert = 0;
    joystick_look_invert = 0;

    joystick_x_dead_zone = 33;
    joystick_y_dead_zone = 33;
    joystick_strafe_dead_zone = 33;
    joystick_look_dead_zone = 33;
}
