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

// MN_menu.c

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>

#include "deh_str.h"
#include "doomdef.h"
#include "doomkeys.h"
#include "gusconf.h"
#include "g_rewind.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_system.h"
#include "i_swap.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_config.h"
#include "m_controls.h"
#include "m_misc.h"
#include "p_local.h"
#include "r_local.h"
#include "s_sound.h"
#include "v_trans.h"
#include "v_video.h"
#include "am_map.h"
#include "ct_chat.h"

#include "id_vars.h"
#include "id_func.h"

// Macros

#define LEFT_DIR 0
#define RIGHT_DIR 1
#define ITEM_HEIGHT 20
#define SELECTOR_XOFFSET (-28)
#define SELECTOR_YOFFSET (-1)
#define SLOTTEXTLEN     22
#define ASCII_CURSOR '['

// [PN] Save/Load preview area (original 320x200 coordinate space).
#define SAVE_PREVIEW_X 236
#define SAVE_PREVIEW_Y 23

// Types

typedef enum
{
    ITT_EMPTY,
    ITT_EFUNC,
    ITT_LRFUNC1,    // Multichoice function: increase by wheel up, decrease by wheel down
    ITT_LRFUNC2,    // Multichoice function: decrease by wheel up, increase by wheel down
    ITT_SETMENU,
    ITT_SLDR,       // Slider line.
    ITT_INPT,       // Numeric value: wheel/arrows step, Enter/click types.
    ITT_INERT
} ItemType_t;

typedef enum
{
    MENU_MAIN,
    MENU_EPISODE,
    MENU_SKILL,
    MENU_OPTIONS,
    MENU_OPTIONS2,
    MENU_FILES,
    MENU_LOAD,
    MENU_SAVE,
    MENU_ID_MAIN,
    MENU_ID_VIDEO1,
    MENU_ID_VIDEO2,
    MENU_ID_DISPLAY,
    MENU_ID_SOUND,
    MENU_ID_CONTROLS,
    MENU_ID_KBDBINDS1,
    MENU_ID_KBDBINDS2,
    MENU_ID_KBDBINDS3,
    MENU_ID_KBDBINDS4,
    MENU_ID_KBDBINDS5,
    MENU_ID_KBDBINDS6,
    MENU_ID_KBDBINDS7,
    MENU_ID_KBDBINDS8,
    MENU_ID_GAMEPADSETTINGS1,
    MENU_ID_GAMEPADSETTINGS2,
    MENU_ID_WIDGETS,
    MENU_ID_AUTOMAP,
    MENU_ID_GAMEPLAY1,
    MENU_ID_GAMEPLAY2,
    MENU_ID_GAMEPLAY3,
    MENU_ID_GAMEPLAY4,
    MENU_ID_MISC1,
    MENU_ID_MISC2,
    MENU_ID_LEVEL1,
    MENU_ID_LEVEL2,
    MENU_ID_LEVEL3,
    MENU_NONE
} MenuType_t;

// [PN] Numeric value description for ITT_INPT menu items.
// Note: the item's routine must treat option -1 as "value was typed in",
// i.e. clamp/normalize *value and apply side effects without toggling anything.
typedef struct
{
    int *value;          // Variable edited by the text input.
    int  min;            // Lowest accepted value.
    int  max;            // Highest accepted value.
    const int *enabled;  // Optional: editing needs this to be non-zero.
} MenuInput_t;

typedef struct
{
    ItemType_t type;
    char *text;
    void (*func) (int option);
    int option;
    MenuType_t menu;
    short tics;  // [JN] Menu item timer for glowing effect.
    const MenuInput_t *input;  // [PN] Numeric input description, ITT_INPT only.
} MenuItem_t;

// [JN] Small cursor timer for glowing effect.
static short   cursor_tics = 0;
static boolean cursor_direction = false;

// [PN] Numeric text input state for ITT_INPT menu items.
static boolean numInputEnter;             // Editing is in progress.
static int     numInputItem = -1;         // Item being edited.
static int     numInputLength;            // Number of typed digits.
static int     numInputMaxLength;         // Digit limit, from MenuInput_t::max.
static char    numInputString[16];        // Typed digits.
static const MenuInput_t *numInputDesc;   // Value and limits of the edited item.

static const MenuInput_t M_ID_LimitFPS_Input = { &vid_fpslimit, 0, 500, &vid_uncapped_fps };
static const MenuInput_t M_ID_MenuBgShading_Input = { &dp_menu_shading, 0, 12, NULL };
static const MenuInput_t M_ID_SFXChannels_Input = { &snd_channels, 2, 16, NULL };
static const MenuInput_t M_ID_Controls_Acceleration_Input = { &mouse_xy_acceleration, 0, 100, NULL };
static const MenuInput_t M_ID_Controls_StrafeDivisor_Input = { &mouse_strafe_divisor, 1, 255, NULL };
static const MenuInput_t M_ID_Automap_Shading_Input = { &automap_shading, 0, 12, NULL };
static const MenuInput_t M_ID_FOV_Input = { &vid_fov, 70, 150, NULL };
static const MenuInput_t M_ID_Automap_MiniShading_Input = { &automap_mini_shading, 0, 13, NULL };
static const MenuInput_t M_ID_Misc_RewindInterwal_Input = { &rewind_interval, 1, 600, NULL };
static const MenuInput_t M_ID_Misc_RewindDepth_Input = { &rewind_depth, 10, 600, NULL };
static const MenuInput_t M_ID_Misc_RewindTimeout_Input = { &rewind_timeout, 0, 25, NULL };
static const MenuInput_t M_ID_Misc_ShotSetup_PNG_Input = { &screenshots_png_compression, 0, 10, NULL };
static const MenuInput_t M_ID_Misc_ShotSetup_JPG_Input = { &screenshots_jpg_quality, 1, 100, NULL };

static int level_episode_enabled;
static const MenuInput_t M_ID_LevelEpisode_Input = { &level_select[1], 1, 5, &level_episode_enabled };
static const MenuInput_t M_ID_LevelMap_Input = { &level_select[2], 1, 9, NULL };
static const MenuInput_t M_ID_LevelHealth_Input = { &level_select[3], 1, 100, NULL };
static const MenuInput_t M_ID_LevelArmor_Input = { &level_select[4], 0, 200, NULL };
static const MenuInput_t M_ID_LevelArmorType_Input = { &level_select[5], 1, 2, NULL };
static const MenuInput_t M_ID_LevelAmmo_0_Input = { &level_select[13], 0, 200, NULL };
static const MenuInput_t M_ID_LevelAmmo_1_Input = { &level_select[14], 0, 100, NULL };
static const MenuInput_t M_ID_LevelAmmo_2_Input = { &level_select[15], 0, 400, NULL };
static const MenuInput_t M_ID_LevelAmmo_3_Input = { &level_select[16], 0, 400, NULL };
static const MenuInput_t M_ID_LevelAmmo_4_Input = { &level_select[17], 0, 40, NULL };
static const MenuInput_t M_ID_LevelAmmo_5_Input = { &level_select[18], 0, 300, NULL };
static const MenuInput_t M_ID_LevelArti_0_Input = { &level_select[24], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_1_Input = { &level_select[25], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_2_Input = { &level_select[26], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_3_Input = { &level_select[27], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_4_Input = { &level_select[28], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_5_Input = { &level_select[29], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_6_Input = { &level_select[30], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_7_Input = { &level_select[31], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_8_Input = { &level_select[32], 0, 16, NULL };
static const MenuInput_t M_ID_LevelArti_9_Input = { &level_select[33], 0, 16, NULL };

// [JN] Font enum's used by FontType in Menu_t below.
// NoFont is used only in Save/Load menu for allowing to 
// choose slot by pressing number key.
enum {
    NoFont,
    SmallFont,
    BigFont
} FontType_t;

typedef struct
{
    int x;
    int y;
    void (*drawFunc) (void);
    int itemCount;      // [PN] Automatic count via ITEMCOUNT() macro below
    MenuItem_t *items;
    int oldItPos;
    int FontType;       // [JN] 0 = no font, 1 = small font, 2 = big font
    boolean ScrollAR;   // [JN] Menu can be scrolled by arrow keys
    boolean ScrollPG;   // [JN] Menu can be scrolled by PGUP/PGDN keys
    MenuType_t prevMenu;
} Menu_t;

#define ITEMCOUNT(items) (sizeof(items) / sizeof((items)[0]))

// Private Functions

static void InitFonts(void);
static void SetMenu(MenuType_t menu);
static boolean SCNetCheck(int option);
static void SCNetCheck2(int option);
static void SCQuitGame(int option);
static void SCEpisode(int option);
static void SCSkill(int option);
static void SCMouseSensi(int option);
static void SCMouseSensi_y(int option);
static void SCSfxVolume(int option);
static void SCMusicVolume(int option);
static void SCChangeDetail(int option);
static void SCScreenSize(int option);
static void SCLoadGame(int option);
static void SCSaveCheck(int option);
static void SCSaveGame(int option);
static void SCEndGame(int option);
static void SCInfo(int option);
static void DrawMainMenu(void);
static void DrawEpisodeMenu(void);
static void DrawSkillMenu(void);
static void DrawOptionsMenu(void);
static void DrawOptions2Menu(void);
static void DrawFileSlots(Menu_t * menu);
static void DrawFilesMenu(void);
static void MN_DrawInfo(void);
static void DrawLoadMenu(void);
static void DrawSaveMenu(void);
static void DrawSavePreview(const Menu_t *menu);
static void DrawSavePreviewBorder(int x, int y, int w, int h);
static void DrawSlider(const Menu_t *const menu, int item, int width, int slot, boolean bigspacing, int itemPos);
static void DrawSliderFine(const Menu_t *const menu, int item, int width, int slot, int step, boolean bigspacing, int itemPos);
static void MN_DrTextAGlow (const char *text, int x, int y, byte *table1, byte *table2, int alpha);
static void MN_DeactivateMenu(void);
static void MN_LoadSlotText(void);
static void MN_ClearForceLoadPromptData(void);

inline static void M_ID_MenuMouseControl (void);
inline static void M_ID_HandleSliderMouseControl (int x, int y, int width, void *value, boolean is_float, float min, float max);

// [PN] Numeric text input for ITT_INPT menu items.
static void M_StartNumericInput (const int itemNum);
static void M_StopNumericInput (void);
static void M_DrawNumericItem (const int itemNum, const int y, const char *value,
                               byte *table1, byte *table2);

// Public Data

boolean MenuActive;
int InfoType;

// Private Data

static int FontABaseLump;
static int FontBBaseLump;
static int SkullBaseLump;
static Menu_t *CurrentMenu;
static int CurrentItPos;    // -1 = no selection
static int MenuEpisode;
static int MenuTime;

boolean askforquit;
static int typeofask;
static boolean FileMenuKeySteal;
static boolean slottextloaded;
static char SlotText[SAVES_PER_PAGE][SLOTTEXTLEN + 2];
static byte SlotPreview[SAVES_PER_PAGE][V_SAVEPREVIEW_SIZE];
static char oldSlotText[SLOTTEXTLEN + 2];
static int SlotStatus[SAVES_PER_PAGE];
static boolean SlotPreviewStatus[SAVES_PER_PAGE];

typedef struct
{
    byte skill;
    byte episode;
    byte map;
    int leveltime;
    boolean present;
} savegame_meta_t;

static savegame_meta_t SlotMeta[SAVES_PER_PAGE];
static const char *const SaveSkillShortName[5] = { "WN", "YB", "BR", "SM", "BP" };

static int slotptr;
static int currentSlot;
static int quicksave;
static int quickload;
static boolean MenuWasPaused;
static boolean force_load_available;
static char force_load_required_wad[SAVEGAME_WADNAMESIZE];
static char force_load_current_wad[SAVEGAME_WADNAMESIZE];
static char force_load_mapname[9];

// [JN] Show custom titles while performing quick save/load.
static boolean quicksaveTitle = false;
static boolean quickloadTitle = false;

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

static MenuItem_t MainItems[] = {
    {ITT_SETMENU, "NEW GAME", SCNetCheck2, 1, MENU_EPISODE},
    {ITT_SETMENU, "OPTIONS", NULL, 0, MENU_ID_MAIN},
    {ITT_SETMENU, "GAME FILES", NULL, 0, MENU_FILES},
    {ITT_EFUNC, "INFO", SCInfo, 0, MENU_NONE},
    {ITT_EFUNC, "QUIT GAME", SCQuitGame, 0, MENU_NONE}
};

static Menu_t MainMenu = {
    110, 56,
    DrawMainMenu,
    ITEMCOUNT(MainItems), MainItems,
    0,
    BigFont, false, false,
    MENU_NONE
};

static MenuItem_t EpisodeItems[] = {
    {ITT_EFUNC, "CITY OF THE DAMNED", SCEpisode, 1, MENU_NONE},
    {ITT_EFUNC, "HELL'S MAW", SCEpisode, 2, MENU_NONE},
    {ITT_EFUNC, "THE DOME OF D'SPARIL", SCEpisode, 3, MENU_NONE},
    {ITT_EFUNC, "THE OSSUARY", SCEpisode, 4, MENU_NONE},
    {ITT_EFUNC, "THE STAGNANT DEMESNE", SCEpisode, 5, MENU_NONE}
};

static Menu_t EpisodeMenu = {
    80, 50,
    DrawEpisodeMenu,
    3, EpisodeItems,
    0,
    BigFont, false, false,
    MENU_MAIN
};

static MenuItem_t FilesItems[] = {
    { ITT_SETMENU, "LOAD GAME", SCNetCheck2,  2, MENU_LOAD },
    { ITT_EFUNC, "SAVE GAME", SCSaveCheck, 0, MENU_SAVE },
};

static Menu_t FilesMenu = {
    110, 60,
    DrawFilesMenu,
    ITEMCOUNT(FilesItems), FilesItems,
    0,
    BigFont, false, false,
    MENU_MAIN
};

// [JN] Allow to chose slot by pressing number key.
// This behavior is same to Doom.
static MenuItem_t LoadItems[] = {
    {ITT_EFUNC, "1", SCLoadGame, 0, MENU_NONE},
    {ITT_EFUNC, "2", SCLoadGame, 1, MENU_NONE},
    {ITT_EFUNC, "3", SCLoadGame, 2, MENU_NONE},
    {ITT_EFUNC, "4", SCLoadGame, 3, MENU_NONE},
    {ITT_EFUNC, "5", SCLoadGame, 4, MENU_NONE},
    {ITT_EFUNC, "6", SCLoadGame, 5, MENU_NONE}
};

static Menu_t LoadMenu = {
    34, 18,
    DrawLoadMenu,
    SAVES_PER_PAGE, LoadItems,
    0,
    NoFont, true, true,
    MENU_FILES
};

// [JN] Allow to chose slot by pressing number key.
// This behavior is same to Doom.
static MenuItem_t SaveItems[] = {
    {ITT_EFUNC, "1", SCSaveGame, 0, MENU_NONE},
    {ITT_EFUNC, "2", SCSaveGame, 1, MENU_NONE},
    {ITT_EFUNC, "3", SCSaveGame, 2, MENU_NONE},
    {ITT_EFUNC, "4", SCSaveGame, 3, MENU_NONE},
    {ITT_EFUNC, "5", SCSaveGame, 4, MENU_NONE},
    {ITT_EFUNC, "6", SCSaveGame, 5, MENU_NONE}
};

static Menu_t SaveMenu = {
    34, 18,
    DrawSaveMenu,
    SAVES_PER_PAGE, SaveItems,
    0,
    NoFont, true, true,
    MENU_FILES
};

static MenuItem_t SkillItems[] = {
    {ITT_EFUNC, "THOU NEEDETH A WET-NURSE", SCSkill, sk_baby, MENU_NONE},
    {ITT_EFUNC, "YELLOWBELLIES-R-US", SCSkill, sk_easy, MENU_NONE},
    {ITT_EFUNC, "BRINGEST THEM ONETH", SCSkill, sk_medium, MENU_NONE},
    {ITT_EFUNC, "THOU ART A SMITE-MEISTER", SCSkill, sk_hard, MENU_NONE},
    {ITT_EFUNC, "BLACK PLAGUE POSSESSES THEE",
     SCSkill, sk_nightmare, MENU_NONE}
};

static Menu_t SkillMenu = {
    38, 30,
    DrawSkillMenu,
    ITEMCOUNT(SkillItems), SkillItems,
    2,
    BigFont, false, false,
    MENU_EPISODE
};

static MenuItem_t OptionsItems[] = {
    {ITT_EFUNC, "END GAME", SCEndGame, 0, MENU_NONE},
    {ITT_LRFUNC1, "MOUSE SENSITIVITY", SCMouseSensi, 0, MENU_NONE},
    {ITT_EMPTY, NULL, NULL, 0, MENU_NONE},
    {ITT_SETMENU, "MORE...", NULL, 0, MENU_OPTIONS2}
};

static Menu_t OptionsMenu = {
    88, 30,
    DrawOptionsMenu,
    ITEMCOUNT(OptionsItems), OptionsItems,
    0,
    BigFont, false, false,
    MENU_ID_MAIN
};

static MenuItem_t Options2Items[] = {
    { ITT_SLDR,  "SFX VOLUME",   SCSfxVolume,   0, MENU_NONE },
    { ITT_EMPTY, NULL,           NULL,          0, MENU_NONE },
    { ITT_SLDR,  "MUSIC VOLUME", SCMusicVolume, 0, MENU_NONE },
    { ITT_EMPTY, NULL,           NULL,          0, MENU_NONE },
    { ITT_SLDR,  "SCREEN SIZE",  SCScreenSize,  0, MENU_NONE },
    { ITT_EMPTY, NULL,           NULL,          0, MENU_NONE },
};

static Menu_t Options2Menu = {
    72, 20,
    DrawOptions2Menu,
    ITEMCOUNT(Options2Items), Options2Items,
    0,
    BigFont, false, false,
    MENU_ID_MAIN
};

// =============================================================================
// [JN] ID custom menu
// =============================================================================

#define ID_MENU_TOPOFFSET         (20)
#define ID_MENU_LEFTOFFSET        (48)
#define ID_MENU_LEFTOFFSET_SML    (90)
#define ID_MENU_LEFTOFFSET_MID    (64)
#define ID_MENU_LEFTOFFSET_BIG    (32)
#define ID_MENU_CTRLSOFFSET       (44)

#define ID_MENU_LINEHEIGHT_SMALL  (10)
#define ID_MENU_CURSOR_OFFSET     (10)

// Utility function to align menu item names by the right side.
static int M_ItemRightAlign (const char *text)
{
    return ORIGWIDTH - CurrentMenu->x - MN_TextAWidth(text);
}

static void M_Draw_ID_Main (void);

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

static void M_Draw_ID_Video_2 (void);
static void M_ID_GfxStartup (int choice);
static void M_ID_ScreenWipe (int choice);
static void M_ID_EndText (int choice);
static void M_ID_ShimmeringHOM (int choice);
static void M_ID_OverbrightGlow (int choice);
static void M_ID_SoftBloom (int choice);
static void M_ID_AnalogRGBDrift (int choice);
static void M_ID_VHSLineDistortion (int choice);
static void M_ID_ScreenVignette (int choice);
static void M_ID_FilmGrain (int choice);
static void M_ID_MotionBlur (int choice);

static void M_ScrollVideo (int choice);

static void M_Draw_ID_Display (void);
static void M_ID_FOV (int choice);
static void M_ID_MenuShading (int choice);
static void M_ID_LevelBrightness (int choice);
static void M_ID_Gamma (int choice);
static void M_ID_Contrast (int choice);
static void M_ID_Saturation (int choice);
static void M_ID_R_Intensity (int choice);
static void M_ID_G_Intensity (int choice);
static void M_ID_B_Intensity (int choice);
static void M_ID_Messages (int choice);
static void M_ID_TextShadows (int choice);
static void M_ID_TextFade (int choice);
static void M_ID_LocalTime (int choice);

static void M_Draw_ID_Sound (void);
static void M_ID_MusicSystem (int choice);
static void M_ID_SFXMode (int choice);
static void M_ID_PitchShift (int choice);
static void M_ID_SFXChannels (int choice);
static void M_ID_MuteInactive (int choice);

static void M_Draw_ID_Controls (void);
static void M_ID_Controls_Acceleration (int choice);
static void M_ID_Controls_StrafeDivisor (int choice);
static void M_ID_Controls_MLook (int choice);
static void M_ID_Controls_NoVert (int choice);
static void M_ID_Controls_InvertY (int choice);
static void M_ID_Controls_NoArtiSkip (int choice);

static void M_Draw_ID_Keybinds_1 (void);
static void M_Bind_MoveForward (int choice);
static void M_Bind_MoveBackward (int choice);
static void M_Bind_TurnLeft (int choice);
static void M_Bind_TurnRight (int choice);
static void M_Bind_StrafeLeft (int choice);
static void M_Bind_StrafeRight (int choice);
static void M_Bind_StrafeOn (int choice);
static void M_Bind_SpeedOn (int choice);
static void M_Bind_180Turn (int choice);
static void M_Bind_FireAttack (int choice);
static void M_Bind_Use (int choice);

static void M_Draw_ID_Keybinds_2 (void);
static void M_Bind_LookUp (int choice);
static void M_Bind_LookDown (int choice);
static void M_Bind_LookCenter (int choice);
static void M_Bind_FlyUp (int choice);
static void M_Bind_FlyDown (int choice);
static void M_Bind_FlyCenter (int choice);
static void M_Bind_InvLeft (int choice);
static void M_Bind_InvRight (int choice);
static void M_Bind_UseArti (int choice);

static void M_Draw_ID_Keybinds_3 (void);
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

static void M_Draw_ID_Keybinds_4 (void);
static void M_Bind_ShortTics (int choice);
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
static void M_Bind_PrevWeapon (int choice);
static void M_Bind_NextWeapon (int choice);

static void M_Draw_ID_Keybinds_5 (void);
static void M_Bind_Quartz (int choice);
static void M_Bind_Urn (int choice);
static void M_Bind_Bomb (int choice);
static void M_Bind_Tome (int choice);
static void M_Bind_Ring (int choice);
static void M_Bind_Chaosdevice (int choice);
static void M_Bind_Shadowsphere (int choice);
static void M_Bind_Wings (int choice);
static void M_Bind_Torch (int choice);
static void M_Bind_Morph (int choice);

static void M_Draw_ID_Keybinds_6 (void);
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

static void M_Draw_ID_Keybinds_7 (void);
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

static void M_Draw_ID_Keybinds_8 (void);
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

static void M_ID_Gamepad_Enable (int choice);

static void M_Draw_ID_GamepadSettings_1 (void);
static void M_ID_Gamepad_UseAnalog (int choice);
static void M_ID_Gamepad_TurnSensitivity (int choice);
static void M_ID_Gamepad_MoveSensitivity (int choice);
static void M_ID_Gamepad_LookSensitivity (int choice);
static void M_ID_Gamepad_AxisX (int choice);
static void M_ID_Gamepad_AxisY (int choice);
static void M_ID_Gamepad_AxisStrafe (int choice);
static void M_ID_Gamepad_AxisLook (int choice);

static void M_Draw_ID_GamepadSettings_2 (void);
static void M_ID_Gamepad_InvertX (int choice);
static void M_ID_Gamepad_InvertY (int choice);
static void M_ID_Gamepad_InvertStrafe (int choice);
static void M_ID_Gamepad_InvertLook (int choice);
static void M_ID_Gamepad_DeadZoneX (int choice);
static void M_ID_Gamepad_DeadZoneY (int choice);
static void M_ID_Gamepad_DeadZoneStrafe (int choice);
static void M_ID_Gamepad_DeadZoneLook (int choice);

static void M_Draw_ID_Widgets (void);
static void M_ID_Widget_Font (int choice);
static void M_ID_Widget_Colors (int choice);
static void M_ID_Widget_Placement (int choice);
static void M_ID_Widget_Alignment (int choice);
static void M_ID_Widget_KIS (int choice);
static void M_ID_Widget_KIS_Format (int choice);
static void M_ID_Widget_KIS_Items (int choice);
static void M_ID_Widget_Coords (int choice);
static void M_ID_Widget_Speed (int choice);
static void M_ID_Widget_Render (int choice);
static void M_ID_Widget_Time (int choice);
static void M_ID_Widget_TotalTime (int choice);
static void M_ID_Widget_LevelName (int choice);
static void M_ID_Widget_Health (int choice);

static void M_Draw_ID_Automap (void);
static void M_ID_Automap_Smooth (int choice);
static void M_ID_Automap_Thick (int choice);
static void M_ID_Automap_Square (int choice);
static void M_ID_Automap_TexturedBg (int choice);
static void M_ID_Automap_ScrollBg (int choice);
static void M_ID_Automap_Secrets (int choice);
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
static void M_ID_SwirlingLiquids (int choice);
static void M_ID_InvulSky (int choice);
static void M_ID_LinearSky (int choice);
static void M_ID_FlipCorpses (int choice);
static void M_ID_Crosshair (int choice);
static void M_ID_CrosshairColor (int choice);

static void M_Draw_ID_Gameplay_2 (void);
static void M_ID_Layout (int choice);
static void M_ID_ColoredSBar (int choice);
static void M_ID_AmmoWidget (int choice);
static void M_ID_AmmoWidgetTranslucent (int choice);
static void M_ID_AmmoWidgetColors (int choice);
static void M_ID_ZAxisSfx (int choice);
static void M_ID_Torque (int choice);
static void M_ID_WeaponAlignment (int choice);
static void M_ID_Breathing (int choice);

static void M_Draw_ID_Gameplay_3 (void);
static void M_ID_DefaulSkill (int choice);
static void M_ID_RevealedSecrets (int choice);
static void M_ID_FlipLevels (int choice);
static void M_ID_OnDeathAction (int choice);
static void M_ID_DemoTimer (int choice);
static void M_ID_TimerDirection (int choice);
static void M_ID_ProgressBar (int choice);
static void M_ID_InternalDemos (int choice);

static void M_Draw_ID_Gameplay_4 (void);
static void M_ID_PistolStart (int choice);
static void M_ID_BlockmapFix (int choice);
static void M_ID_AutomaticSR50 (int choice);

static void M_ScrollGameplay (int choice);

static void M_Draw_ID_Misc_1 (void);
static void M_ID_Misc_A11yInvul (int choice);
static void M_ID_Misc_A11yPalFlash (int choice);
static void M_ID_Misc_A11yMoveBob (int choice);
static void M_ID_Misc_A11yWeaponBob (int choice);
static void M_ID_Misc_A11yColorblind (int choice);
static void M_ID_Misc_AutoloadWAD (int choice);
static void M_ID_Misc_AutoloadHHE (int choice);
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

static void M_Draw_ID_Level_1 (void);
static void M_ID_LevelSkill (int choice);
static void M_ID_LevelEpisode (int choice);
static void M_ID_LevelMap (int choice);
static void M_ID_LevelHealth (int choice);
static void M_ID_LevelArmor (int choice);
static void M_ID_LevelArmorType (int choice);
static void M_ID_LevelGauntlets (int choice);
static void M_ID_LevelCrossbow (int choice);
static void M_ID_LevelDragonClaw (int choice);
static void M_ID_LevelHellStaff (int choice);
static void M_ID_LevelPhoenixRod (int choice);
static void M_ID_LevelFireMace (int choice);

static void M_Draw_ID_Level_2 (void);
static void M_ID_LevelBag (int choice);
static void M_ID_LevelAmmo_0 (int choice);
static void M_ID_LevelAmmo_1 (int choice);
static void M_ID_LevelAmmo_2 (int choice);
static void M_ID_LevelAmmo_3 (int choice);
static void M_ID_LevelAmmo_4 (int choice);
static void M_ID_LevelAmmo_5 (int choice);
static void M_ID_LevelKey_0 (int choice);
static void M_ID_LevelKey_1 (int choice);
static void M_ID_LevelKey_2 (int choice);
static void M_ID_LevelFast (int choice);
static void M_ID_LevelRespawn (int choice);
static void M_ID_LevelCoopSpawn (int choice);

static void M_Draw_ID_Level_3 (void);
static void M_ID_LevelArti_0 (int choice);
static void M_ID_LevelArti_1 (int choice);
static void M_ID_LevelArti_2 (int choice);
static void M_ID_LevelArti_3 (int choice);
static void M_ID_LevelArti_4 (int choice);
static void M_ID_LevelArti_5 (int choice);
static void M_ID_LevelArti_6 (int choice);
static void M_ID_LevelArti_7 (int choice);
static void M_ID_LevelArti_8 (int choice);
static void M_ID_LevelArti_9 (int choice);

static void M_ScrollLevel (int choice);

static void M_ID_SettingReset (int choice);
static void M_ID_ApplyReset (void);

// Unified binding prototypes
static void    M_StartBind (int action);
static void    M_ClearBind (int item_On);
static void    M_ResetBinds (void);
static void    M_DrawBindKey (int itemNum, int yPos, int key1, int key2);
static void    M_DrawBindFooter (char *pagenum, boolean drawPages);
static void    M_DrawGamepadPagesFooter (const char *pagenum);

// Forward declarations for scrolling and remembering last pages.
static Menu_t ID_Def_Video_1;
static Menu_t ID_Def_Video_2;
static Menu_t ID_Def_Keybinds_1;
static Menu_t ID_Def_Keybinds_2;
static Menu_t ID_Def_Keybinds_3;
static Menu_t ID_Def_Keybinds_4;
static Menu_t ID_Def_Keybinds_5;
static Menu_t ID_Def_Keybinds_6;
static Menu_t ID_Def_Keybinds_7;
static Menu_t ID_Def_Keybinds_8;
static Menu_t ID_Def_GamepadSettings_1;
static Menu_t ID_Def_GamepadSettings_2;
static Menu_t ID_Def_Gameplay_1;
static Menu_t ID_Def_Gameplay_2;
static Menu_t ID_Def_Gameplay_3;
static Menu_t ID_Def_Gameplay_4;
static Menu_t ID_Def_Misc_1;
static Menu_t ID_Def_Misc_2;
static Menu_t ID_Def_Level_1;
static Menu_t ID_Def_Level_2;
static Menu_t ID_Def_Level_3;

// Remember last keybindings page.
static int Keybinds_Cur;

static void M_Choose_ID_Keybinds (int choice)
{
    SetMenu(Keybinds_Cur);
}

// Remember last gameplay page.
static int Gameplay_Cur;

static void M_Choose_ID_Gameplay (int choice)
{
    SetMenu(Gameplay_Cur);
}

// Remember last misc settings page.
static int Misc_Cur;

static void M_Choose_ID_Misc (int choice)
{
    SetMenu(Misc_Cur);
}

// Remember last gamepad settings page.
static int GamepadBinds_Cur;

static void M_Choose_ID_GamepadSettings (int choice)
{
    SetMenu(GamepadBinds_Cur);
}

// [JN/PN] Utility function for scrolling pages by arrows / PG keys.
static void M_ScrollPages (boolean direction)
{
    // "sfx_switch" sound will be played only if menu will be changed.
    int nextMenu = 0;

    // Save/Load menu:
    if (CurrentMenu == &LoadMenu || CurrentMenu == &SaveMenu)
    {
        if (savepage > 0 && !direction)
        {
            savepage--;
            S_StartSound(NULL, sfx_switch);
        }
        else
        if (savepage < SAVEPAGE_MAX && direction)
        {
            savepage++;
            S_StartSound(NULL, sfx_switch);
        }
        quicksave = -1;
        MN_LoadSlotText();
        return;
    }

    // Video options:
    else if (CurrentMenu == &ID_Def_Video_1) nextMenu = (MENU_ID_VIDEO2);
    else if (CurrentMenu == &ID_Def_Video_2) nextMenu = (MENU_ID_VIDEO1);

    // Keyboard bindings:
    else if (CurrentMenu == &ID_Def_Keybinds_1) nextMenu = (direction ? MENU_ID_KBDBINDS2 : MENU_ID_KBDBINDS8);
    else if (CurrentMenu == &ID_Def_Keybinds_2) nextMenu = (direction ? MENU_ID_KBDBINDS3 : MENU_ID_KBDBINDS1);
    else if (CurrentMenu == &ID_Def_Keybinds_3) nextMenu = (direction ? MENU_ID_KBDBINDS4 : MENU_ID_KBDBINDS2);
    else if (CurrentMenu == &ID_Def_Keybinds_4) nextMenu = (direction ? MENU_ID_KBDBINDS5 : MENU_ID_KBDBINDS3);
    else if (CurrentMenu == &ID_Def_Keybinds_5) nextMenu = (direction ? MENU_ID_KBDBINDS6 : MENU_ID_KBDBINDS4);
    else if (CurrentMenu == &ID_Def_Keybinds_6) nextMenu = (direction ? MENU_ID_KBDBINDS7 : MENU_ID_KBDBINDS5);
    else if (CurrentMenu == &ID_Def_Keybinds_7) nextMenu = (direction ? MENU_ID_KBDBINDS8 : MENU_ID_KBDBINDS6);
    else if (CurrentMenu == &ID_Def_Keybinds_8) nextMenu = (direction ? MENU_ID_KBDBINDS1 : MENU_ID_KBDBINDS7);

    // Gamepad settings:
    else if (CurrentMenu == &ID_Def_GamepadSettings_1) nextMenu = MENU_ID_GAMEPADSETTINGS2;
    else if (CurrentMenu == &ID_Def_GamepadSettings_2) nextMenu = MENU_ID_GAMEPADSETTINGS1;

    // Gameplay features:
    else if (CurrentMenu == &ID_Def_Gameplay_1) nextMenu = (direction ? MENU_ID_GAMEPLAY2 : MENU_ID_GAMEPLAY4);
    else if (CurrentMenu == &ID_Def_Gameplay_2) nextMenu = (direction ? MENU_ID_GAMEPLAY3 : MENU_ID_GAMEPLAY1);
    else if (CurrentMenu == &ID_Def_Gameplay_3) nextMenu = (direction ? MENU_ID_GAMEPLAY4 : MENU_ID_GAMEPLAY2);
    else if (CurrentMenu == &ID_Def_Gameplay_4) nextMenu = (direction ? MENU_ID_GAMEPLAY1 : MENU_ID_GAMEPLAY3);

    // Misc features:
    else if (CurrentMenu == &ID_Def_Misc_1) nextMenu = MENU_ID_MISC2;
    else if (CurrentMenu == &ID_Def_Misc_2) nextMenu = MENU_ID_MISC1;

    // Level select:
    else if (CurrentMenu == &ID_Def_Level_1) nextMenu = (direction ? MENU_ID_LEVEL2 : MENU_ID_LEVEL3);
    else if (CurrentMenu == &ID_Def_Level_2) nextMenu = (direction ? MENU_ID_LEVEL3 : MENU_ID_LEVEL1);
    else if (CurrentMenu == &ID_Def_Level_3) nextMenu = (direction ? MENU_ID_LEVEL1 : MENU_ID_LEVEL2);

    // If a new menu was set up, play the navigation sound.
    if (nextMenu)
    {
        SetMenu(nextMenu);
        S_StartSound(NULL, sfx_switch);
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
    const byte *src = W_CacheLumpName("FLOOR16", PU_CACHE);
    pixel_t *dest = I_VideoBuffer;

    V_FillFlat(0, SCREENHEIGHT, 0, SCREENWIDTH, src, dest);
}

static int M_Line_Alpha (int tics)
{
    const int alpha_val[] = { 0, 50, 100, 150, 200, 255 };
    return alpha_val[tics];
}

#define LINE_ALPHA(i)   M_Line_Alpha(CurrentMenu->items[i].tics)

static void M_Reset_Line_Glow (void)
{
    for (int i = 0 ; i < CurrentMenu->itemCount ; i++)
    {
        CurrentMenu->items[i].tics = 0;
    }

    // [JN] If menu is controlled by mouse, reset "last on" position
    // so this item won't blink upon reentering to the current menu.
    if (menu_mouse_allow)
    {
        CurrentMenu->oldItPos = -1;
    }
}

// -----------------------------------------------------------------------------
// [PN] Numeric text input drawing for ITT_INPT menu items.
// -----------------------------------------------------------------------------

// Draws the typed digits with the save menu cursor, blinking on the menu timer.
static void M_DrawNumericInput (const int y)
{
    char str[16];
    int x;

    // [PN] Always reserve room for the cursor, so the digits do not jump when it blinks.
    M_snprintf(str, sizeof(str), "%s%c", numInputString, ASCII_CURSOR);
    x = M_ItemRightAlign(str);

    MN_DrTextAGlow(MenuTime & 8 ? numInputString : str, x, y,
                   NULL, cr[CR_MENU_BRIGHT5], LINE_ALPHA(numInputItem));
}

// Draws a menu item value, or replaces it with the input buffer while editing.
static void M_DrawNumericItem (const int itemNum, const int y,
                               const char *value, byte *table1, byte *table2)
{
    if (numInputEnter && numInputItem == itemNum)
    {
        M_DrawNumericInput(y);
        return;
    }

    MN_DrTextAGlow(value, M_ItemRightAlign(value), y,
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

    // [JN] Play sound only if value was really changed.
    // [PN] For line items (ITT_LRFUNC1/2), sound is handled in MN_Responder
    // to keep keyboard/mouse/wheel behavior consistent and avoid doubles.
    if (old_val != val)
    {
        if (!(MenuActive && CurrentMenu != NULL
        && CurrentItPos >= 0 && CurrentItPos < CurrentMenu->itemCount
        && (CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC1
        ||  CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC2)))
        {
            S_StartSound(NULL, sfx_keyup);
        }
    }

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

    // [JN] Play sound only if value was really changed.
    // [PN] For line items (ITT_LRFUNC1/2), sound is handled in MN_Responder
    // to keep keyboard/mouse/wheel behavior consistent and avoid doubles.
    if (old_val != val)
    {
        if (!(MenuActive && CurrentMenu != NULL
        && CurrentItPos >= 0 && CurrentItPos < CurrentMenu->itemCount
        && (CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC1
        ||  CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC2)))
        {
            S_StartSound(NULL, sfx_keyup);
        }
    }

    return val;
}

static void M_DrawScrollPages (int x, int y, int itemOnGlow, const char *pagenum)
{
    char str[32];

    MN_DrTextAGlow("SCROLL PAGES", x, y,
                        cr[CR_MENU_DARK4],
                            cr[CR_MENU_DARK1],
                                LINE_ALPHA(itemOnGlow));

    M_snprintf(str, 32, "%s", M_StringJoin("PAGE ", pagenum, NULL));
    MN_DrTextAGlow(str, M_ItemRightAlign(str), y,
                        cr[CR_MENU_DARK4],
                            cr[CR_MENU_DARK1],
                                LINE_ALPHA(itemOnGlow));
}

// -----------------------------------------------------------------------------
// Main ID Menu
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Main[] = {
    { ITT_SETMENU, "VIDEO OPTIONS",     NULL,                 0, MENU_ID_VIDEO1    },
    { ITT_SETMENU, "DISPLAY OPTIONS",   NULL,                 0, MENU_ID_DISPLAY   },
    { ITT_SETMENU, "SOUND OPTIONS",     NULL,                 0, MENU_ID_SOUND     },
    { ITT_SETMENU, "CONTROL SETTINGS",  NULL,                 0, MENU_ID_CONTROLS  },
    { ITT_SETMENU, "WIDGETS SETTINGS",  NULL,                 0, MENU_ID_WIDGETS   },
    { ITT_SETMENU, "AUTOMAP SETTINGS",  NULL,                 0, MENU_ID_AUTOMAP   },
    { ITT_EFUNC,   "GAMEPLAY FEATURES", M_Choose_ID_Gameplay, 0, MENU_NONE         },
    { ITT_EFUNC,   "MISC FEATURES",     M_Choose_ID_Misc,     0, MENU_ID_MISC1     },
    { ITT_SETMENU, "LEVEL SELECT",      NULL,                 0, MENU_ID_LEVEL1    },
    { ITT_EFUNC,   "END GAME",          SCEndGame,            0, MENU_NONE         },
    { ITT_EFUNC,   "RESET SETTINGS",    M_ID_SettingReset,    0, MENU_NONE         },
};

static Menu_t ID_Def_Main = {
    ID_MENU_LEFTOFFSET_SML, ID_MENU_TOPOFFSET,
    M_Draw_ID_Main,
    ITEMCOUNT(ID_Menu_Main), ID_Menu_Main,
    0,
    SmallFont, false, false,
    MENU_MAIN
};

static void M_Draw_ID_Main (void)
{
    MN_DrTextACentered("OPTIONS", 10, cr[CR_YELLOW]);
}

// -----------------------------------------------------------------------------
// Video options 1
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Video_1[] = {
    { ITT_LRFUNC2, "RENDERING MODE",       M_ID_TrueColor,    0, MENU_NONE },
    { ITT_LRFUNC1, "RENDERING RESOLUTION", M_ID_RenderingRes, 0, MENU_NONE },
    { ITT_LRFUNC1, "WIDESCREEN MODE",      M_ID_Widescreen,   0, MENU_NONE },
    { ITT_LRFUNC2, "EXCLUSIVE FULLSCREEN", M_ID_ExclusiveFS,  0, MENU_NONE },
    { ITT_LRFUNC1, "UNCAPPED FRAMERATE",   M_ID_UncappedFPS,  0, MENU_NONE },
    { ITT_INPT,    "FRAMERATE LIMIT",      M_ID_LimitFPS,     0, MENU_NONE, 0, &M_ID_LimitFPS_Input },
    { ITT_LRFUNC2, "ENABLE VSYNC",         M_ID_VSync,        0, MENU_NONE },
    { ITT_LRFUNC2, "SHOW FPS COUNTER",     M_ID_ShowFPS,      0, MENU_NONE },
    { ITT_LRFUNC2, "PIXEL SCALING",        M_ID_PixelScaling, 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                   NULL,              0, MENU_NONE },
    { ITT_EMPTY,   NULL,                   NULL,              0, MENU_NONE },
    { ITT_EMPTY,   NULL,                   NULL,              0, MENU_NONE },
    { ITT_EMPTY,   NULL,                   NULL,              0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */ M_ScrollVideo,     0, MENU_NONE },
};

static Menu_t ID_Def_Video_1 = {
    ID_MENU_LEFTOFFSET - 16, ID_MENU_TOPOFFSET,
    M_Draw_ID_Video_1,
    ITEMCOUNT(ID_Menu_Video_1), ID_Menu_Video_1,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Video_1 (void)
{
    char str[32];

    MN_DrTextACentered("VIDEO OPTIONS", 10, cr[CR_YELLOW]);

    // Rendering mode
    sprintf(str, vid_truecolor == 1 ? "INTERPOLATED" :
                 vid_truecolor == 2 ? "TRUECOLOR" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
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

    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        vid_resolution == 1 ? cr[CR_DARKRED] :
                        vid_resolution == 2 ||
                        vid_resolution == 3 ? cr[CR_GREEN] :
                        vid_resolution == 4 ||
                        vid_resolution == 5 ? cr[CR_YELLOW] :
                        vid_resolution == 6 || 
                        vid_resolution == 7 ? cr[CR_ORANGE_HR] : cr[CR_RED],
                            vid_resolution == 1 ? cr[CR_RED_BRIGHT] :
                            vid_resolution == 2 ||
                            vid_resolution == 3 ? cr[CR_GREEN_BRIGHT] :
                            vid_resolution == 4 ||
                            vid_resolution == 5 ? cr[CR_YELLOW_BRIGHT] :
                            vid_resolution == 6 ||
                            vid_resolution == 7 ? cr[CR_ORANGE_HR_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Widescreen mode
    sprintf(str, vid_widescreen == 1 ? "MATCH SCREEN" :
                 vid_widescreen == 2 ? "16:10" :
                 vid_widescreen == 3 ? "16:9" :
                 vid_widescreen == 4 ? "21:9" :
                 vid_widescreen == 5 ? "32:9" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        vid_widescreen ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            vid_widescreen ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(2));

    // Exclusive fullscreen
    sprintf(str, vid_fullscreen_exclusive ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        vid_fullscreen_exclusive ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_fullscreen_exclusive ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(3));

    // Uncapped framerate
    sprintf(str, vid_uncapped_fps ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        vid_uncapped_fps ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            vid_uncapped_fps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(4));


    // Framerate limit
    sprintf(str, !vid_uncapped_fps ? "35" :
                 vid_fpslimit ? "%d" : "NONE", vid_fpslimit);
    M_DrawNumericItem(5, 70, str,
                        !vid_uncapped_fps ? cr[CR_DARKRED] :
                        vid_fpslimit == 0 ? cr[CR_RED] :
                        vid_fpslimit >= 500 ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !vid_uncapped_fps ? cr[CR_RED_BRIGHT] :
                            vid_fpslimit == 0 ? cr[CR_RED_BRIGHT] :
                            vid_fpslimit >= 500 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Enable vsync
    const boolean vsync_na = (vid_force_software_renderer != 0);
    sprintf(str, vsync_na ? "N/A" : (vid_vsync ? "ON" : "OFF"));
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                    vsync_na ? cr[CR_DARKRED] : (vid_vsync ? cr[CR_DARKRED] : cr[CR_YELLOW]),
                            vsync_na ? cr[CR_RED] : (vid_vsync ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT]),
                                LINE_ALPHA(6));

    // Show FPS counter
    sprintf(str, vid_showfps ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                    vid_showfps ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_showfps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Pixel scaling
    sprintf(str, vid_smooth_scaling ? "SMOOTH" : "SHARP");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        vid_smooth_scaling ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_smooth_scaling ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // [JN] Print current resolution. Shamelessly taken from Nugget Doom!
    if (CurrentItPos == 1 || CurrentItPos == 2)
    {
        char  width[8];
        char  height[8];
        const char *resolution;

        M_snprintf(width, 8, "%d", (ORIGWIDTH + (WIDESCREENDELTA*2)) * vid_resolution);
        M_snprintf(height, 8, "%d", (ORIGHEIGHT * vid_resolution));
        resolution = M_StringJoin("CURRENT RESOLUTION: ", width, "X", height, NULL);

        MN_DrTextACentered(resolution, 125, cr[CR_LIGHTGRAY_DARK]);
    }

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET - 16, 150, 13, "1/2");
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
    // [JN] re-calculate sky texture scaling
    R_InitSkyMap();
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
    // [JN] re-calculate sky texture scaling
    R_InitSkyMap();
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

static void M_ID_VSync (int choice)
{
    if (vid_force_software_renderer)
    {
        return;
    }

    vid_vsync ^= 1;
    I_ToggleVsync();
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

static void M_ID_GfxStartup (int choice)
{
    vid_graphical_startup = M_INT_Slider(vid_graphical_startup, 0, 2, choice, false);
}

static void M_ID_ScreenWipe (int choice)
{
    vid_screenwipe_hr ^= 1;
}

static void M_ID_EndText (int choice)
{
    vid_endoom = M_INT_Slider(vid_endoom, 0, 2, choice, false);
}

// -----------------------------------------------------------------------------
// Video options 2
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Video_2[] = {
    { ITT_LRFUNC2, "GRAPHICAL STARTUP",      M_ID_GfxStartup,        0, MENU_NONE },
    { ITT_LRFUNC2, "SCREEN WIPE EFFECT",     M_ID_ScreenWipe,        0, MENU_NONE },
    { ITT_LRFUNC2, "SHOW ENDTEXT SCREEN",    M_ID_EndText,           0, MENU_NONE },
    { ITT_EMPTY,   NULL,                     NULL,                   0, MENU_NONE },
    { ITT_LRFUNC1, "SHIMMERING HOM EFFECT",  M_ID_ShimmeringHOM,     0, MENU_NONE },
    { ITT_LRFUNC2, "OVERBRIGHT GLOW",        M_ID_OverbrightGlow,    0, MENU_NONE },
    { ITT_LRFUNC2, "SOFT BLOOM",             M_ID_SoftBloom,         0, MENU_NONE },
    { ITT_LRFUNC1, "ANALOG RGB DRIFT",       M_ID_AnalogRGBDrift,    0, MENU_NONE },
    { ITT_LRFUNC2, "VHS LINE DISTORTION",    M_ID_VHSLineDistortion, 0, MENU_NONE },
    { ITT_LRFUNC1, "SCREEN VIGNETTE",        M_ID_ScreenVignette,    0, MENU_NONE },
    { ITT_LRFUNC1, "FILM GRAIN",             M_ID_FilmGrain,         0, MENU_NONE },
    { ITT_LRFUNC1, "MOTION BLUR",            M_ID_MotionBlur,        0, MENU_NONE },
    { ITT_EMPTY,   NULL,                     NULL,                   0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */   M_ScrollVideo,          0, MENU_NONE },
};

static Menu_t ID_Def_Video_2 = {
    ID_MENU_LEFTOFFSET - 16, ID_MENU_TOPOFFSET,
    M_Draw_ID_Video_2,
    ITEMCOUNT(ID_Menu_Video_2), ID_Menu_Video_2,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Video_2 (void)
{
    char str[32];

    MN_DrTextACentered("MISCELLANEOUS", 10, cr[CR_YELLOW]);

    // Graphical startup
    sprintf(str, vid_graphical_startup == 1 ? "FAST" :
                 vid_graphical_startup == 2 ? "SLOW" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        vid_graphical_startup == 1 ? cr[CR_GREEN] :
                        vid_graphical_startup == 2 ? cr[CR_YELLOW] : cr[CR_DARKRED],
                            vid_graphical_startup == 1 ? cr[CR_GREEN_BRIGHT] :
                            vid_graphical_startup == 2 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(0));

    // Screen wipe effect
    sprintf(str, vid_screenwipe_hr ? "CROSSFADE" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        vid_screenwipe_hr ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vid_screenwipe_hr ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Show ENDTEXT screen
    sprintf(str, vid_endoom == 1 ? "ALWAYS" :
                 vid_endoom == 2 ? "PWAD ONLY" : "NEVER");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        vid_endoom == 1 ? cr[CR_DARKRED] :
                        vid_endoom == 2 ? cr[CR_GREEN] : cr[CR_YELLOW],
                            vid_endoom == 1 ? cr[CR_RED_BRIGHT] :
                            vid_endoom == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(2));

    MN_DrTextACentered("POST-PROCESSING EFFECTS", 50, cr[CR_YELLOW]);

    // Shimmering HOM Effect
    sprintf(str, V_PProc_EffectsActive() ? "N/A" :
                 post_homshimmer ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        V_PProc_EffectsActive() ? cr[CR_DARKRED] :
                        post_homshimmer ? cr[CR_GREEN] : cr[CR_DARKRED],
                            V_PProc_EffectsActive() ? cr[CR_RED_BRIGHT] :
                            post_homshimmer ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));


    // Overbright glow
    sprintf(str, post_overglow ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        post_overglow ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_overglow ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Soft bloom
    sprintf(str, post_bloom ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        post_bloom ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_bloom ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Analog RGB drift
    sprintf(str, post_rgbdrift == 1 ? "SUBTLE" :
                 post_rgbdrift == 2 ? "STRONG" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        post_rgbdrift ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_rgbdrift ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // VHS line distortion
    sprintf(str, post_vhsdist ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        post_vhsdist ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_vhsdist ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Screen vignette
    sprintf(str, post_vignette == 1 ? "SUBTLE" :
                 post_vignette == 2 ? "SOFT"   : 
                 post_vignette == 3 ? "STRONG" : 
                 post_vignette == 4 ? "DARK"   : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        post_vignette ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_vignette ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Film grain
    sprintf(str, post_filmgrain == 1 ? "SOFT"      :
                 post_filmgrain == 2 ? "LIGHT"     : 
                 post_filmgrain == 3 ? "MEDIUM"    : 
                 post_filmgrain == 4 ? "HEAVY"     : 
                 post_filmgrain == 5 ? "NIGHTMARE" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 120,
                        post_filmgrain ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_filmgrain ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Motion blur
    sprintf(str, post_motionblur == 1 ? "SOFT"   :
                 post_motionblur == 2 ? "LIGHT"  : 
                 post_motionblur == 3 ? "MEDIUM" : 
                 post_motionblur == 4 ? "HEAVY"  : 
                 post_motionblur == 5 ? "GHOST"  : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        post_motionblur ? cr[CR_GREEN] : cr[CR_DARKRED],
                            post_motionblur ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET - 16, 150, 13, "2/2");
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
    SetMenu(CurrentMenu == &ID_Def_Video_1 ? MENU_ID_VIDEO2 : MENU_ID_VIDEO1);
    CurrentItPos = 13;
}

// -----------------------------------------------------------------------------
// Display options
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Display[] = {
    { ITT_INPT,    "FIELD OF VIEW",           M_ID_FOV,             0, MENU_NONE, 0, &M_ID_FOV_Input },
    { ITT_INPT,    "MENU BACKGROUND SHADING", M_ID_MenuShading,     0, MENU_NONE, 0, &M_ID_MenuBgShading_Input },
    { ITT_LRFUNC1, "EXTRA LEVEL BRIGHTNESS",  M_ID_LevelBrightness, 0, MENU_NONE },
    { ITT_EMPTY,  NULL,                      NULL,                 0, MENU_NONE },
    { ITT_LRFUNC1, "GAMMA-CORRECTION",        M_ID_Gamma,           0, MENU_NONE },
    { ITT_LRFUNC1, "SATURATION",              M_ID_Saturation,      0, MENU_NONE },
    { ITT_LRFUNC1, "CONTRAST",                M_ID_Contrast,        0, MENU_NONE },
    { ITT_LRFUNC1, "RED INTENSITY",           M_ID_R_Intensity,     0, MENU_NONE },
    { ITT_LRFUNC1, "GREEN INTENSITY",         M_ID_G_Intensity,     0, MENU_NONE },
    { ITT_LRFUNC1, "BLUE INTENSITY",          M_ID_B_Intensity,     0, MENU_NONE },
    { ITT_EMPTY,  NULL,                      NULL,                 0, MENU_NONE },
    { ITT_LRFUNC2, "MESSAGES ENABLED",        M_ID_Messages,        0, MENU_NONE },
    { ITT_LRFUNC2, "TEXT CASTS SHADOWS",      M_ID_TextShadows,     0, MENU_NONE },
    { ITT_LRFUNC1, "FADING EFFECT",           M_ID_TextFade,        0, MENU_NONE },
    { ITT_LRFUNC2, "LOCAL TIME",              M_ID_LocalTime,       0, MENU_NONE },
};

static Menu_t ID_Def_Display = {
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Display,
    ITEMCOUNT(ID_Menu_Display), ID_Menu_Display,
    0,
    SmallFont, false, false,
    MENU_ID_MAIN
};

static void M_Draw_ID_Display (void)
{
    char str[32];
    const char *fade_speed[] = { "OFF", "SLOW", "NORMAL", "FAST" };

    MN_DrTextACentered("DISPLAY OPTIONS", 10, cr[CR_YELLOW]);

    // Field of View
    sprintf(str, "%d", vid_fov);
    M_DrawNumericItem(0, 20, str,
                        vid_fov == 150 || vid_fov == 70 ? cr[CR_YELLOW] :
                        vid_fov == 90 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            vid_fov == 150 || vid_fov == 70 ? cr[CR_YELLOW_BRIGHT] :
                            vid_fov == 90 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Background shading
    sprintf(str, dp_menu_shading ? "%d" : "OFF", dp_menu_shading);
    M_DrawNumericItem(1, 30, str,
                        dp_menu_shading == 12 ? cr[CR_YELLOW] :
                        dp_menu_shading  > 0  ? cr[CR_GREEN] : cr[CR_DARKRED],
                            dp_menu_shading == 12 ? cr[CR_YELLOW_BRIGHT] :
                            dp_menu_shading  > 0  ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Extra level brightness
    sprintf(str, dp_level_brightness ? "%d" : "OFF", dp_level_brightness);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        dp_level_brightness == 8 ? cr[CR_YELLOW] :
                        dp_level_brightness  > 0  ? cr[CR_GREEN] : cr[CR_DARKRED],
                            dp_level_brightness == 8 ? cr[CR_YELLOW_BRIGHT] :
                            dp_level_brightness  > 0  ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    MN_DrTextACentered("COLOR SETTINGS", 50, cr[CR_YELLOW]);

    // Gamma-correction num
    sprintf(str, "%s", gammalvls[vid_gamma][1]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        cr[CR_LIGHTGRAY],
                            cr[CR_MENU_BRIGHT5],
                                LINE_ALPHA(4));

    // Saturation
    M_snprintf(str, 6, "%d%%", vid_saturation);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT],
                                LINE_ALPHA(5));

    // Contrast
    M_snprintf(str, 6, "%3f", vid_contrast);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        cr[CR_YELLOW],
                            cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(6));

    // RED intensity
    M_snprintf(str, 6, "%3f", vid_r_intensity);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        cr[CR_RED],
                            cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // GREEN intensity
    M_snprintf(str, 6, "%3f", vid_g_intensity);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        cr[CR_GREEN],
                            cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(8));

    // BLUE intensity
    M_snprintf(str, 6, "%3f", vid_b_intensity);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        cr[CR_BLUE2],
                            cr[CR_BLUE2_BRIGHT],
                                LINE_ALPHA(9));

    MN_DrTextACentered("MESSAGES SETTINGS", 120, cr[CR_YELLOW]);

    // Messages enabled
    sprintf(str, msg_show ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        msg_show ? cr[CR_DARKRED] : cr[CR_YELLOW],
                            msg_show ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(11));

    // Text casts shadows
    sprintf(str, msg_text_shadows ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        msg_text_shadows ? cr[CR_GREEN] : cr[CR_DARKRED],
                            msg_text_shadows ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(12));

    // Fading effect
    sprintf(str, "%s", fade_speed[msg_fade]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                        msg_fade == 1 ? cr[CR_GREEN]  :
                        msg_fade == 2 ? cr[CR_YELLOW] :
                        msg_fade == 3 ? cr[CR_ORANGE] : cr[CR_DARKRED],
                            msg_fade == 1 ? cr[CR_GREEN_BRIGHT]  :
                            msg_fade == 2 ? cr[CR_YELLOW_BRIGHT] :
                            msg_fade == 3 ? cr[CR_ORANGE_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(13));

    // Local time
    sprintf(str, msg_local_time == 1 ? "12-HOUR FORMAT" :
                 msg_local_time == 2 ? "24-HOUR FORMAT" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 160,
                        msg_local_time ? cr[CR_GREEN] : cr[CR_DARKRED],
                            msg_local_time ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(14));
}

static void M_ID_FOV (int choice)
{
    vid_fov = M_INT_Slider(vid_fov, 70, 150, choice, true);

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

    I_SetPalette(sb_palette);
    R_InitColormaps();
    I_InitPALTransMaps();
    R_FillBackScreen();
    SB_ForceRedraw();
}

static void M_ID_SaturationHook (void)
{
    R_InitColormaps();
    R_FillBackScreen();
    SB_ForceRedraw();
    I_SetColorPanes(false);
    I_SetPalette(sb_palette);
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
    SB_ForceRedraw();
    I_SetColorPanes(false);
    I_SetPalette(sb_palette);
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
    SB_ForceRedraw();
    I_SetColorPanes(false);
    I_SetPalette(sb_palette);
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
    SB_ForceRedraw();
    I_SetColorPanes(false);
    I_SetPalette(sb_palette);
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
    SB_ForceRedraw();
    I_SetColorPanes(false);
    I_SetPalette(sb_palette);
}

static void M_ID_B_Intensity (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    vid_b_intensity = M_FLOAT_Slider(vid_b_intensity, 0, 2.000000f, 0.025000f, choice, true);
    post_rendering_hook = M_ID_B_IntensityHook;
}

static void M_ID_Messages (int choice)
{
    msg_show ^= 1;
    CT_SetMessage(&players[consoleplayer],
                 DEH_String(msg_show ? "MESSAGES ON" : "MESSAGES OFF"), true, NULL);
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

static MenuItem_t ID_Menu_Sound[] = {
    { ITT_SLDR,   "SFX VOLUME",           SCSfxVolume,         MENU_NONE },
    { ITT_EMPTY,  NULL,                   NULL,             0, MENU_NONE },
    { ITT_EMPTY,  NULL,                   NULL,             0, MENU_NONE },
    { ITT_SLDR,   "MUSIC VOLUME",         SCMusicVolume,       MENU_NONE },
    { ITT_EMPTY,  NULL,                   NULL,             0, MENU_NONE },
    { ITT_EMPTY,  NULL,                   NULL,             0, MENU_NONE },
    { ITT_EMPTY,  NULL,                   NULL,             0, MENU_NONE },
    { ITT_LRFUNC2, "MUSIC PLAYBACK",       M_ID_MusicSystem, 0, MENU_NONE },
    { ITT_LRFUNC2, "SOUND EFFECTS MODE",   M_ID_SFXMode,     0, MENU_NONE },
    { ITT_LRFUNC2, "PITCH-SHIFTED SOUNDS", M_ID_PitchShift,  0, MENU_NONE },
    { ITT_INPT,    "NUMBER OF SFX TO MIX", M_ID_SFXChannels, 0, MENU_NONE, 0, &M_ID_SFXChannels_Input },
    { ITT_LRFUNC2, "MUTE INACTIVE WINDOW", M_ID_MuteInactive,0, MENU_NONE },
    { ITT_EMPTY,   NULL,                   NULL,             0, MENU_NONE },
    { ITT_LRFUNC2, "PREFFERED SOUNDTRACK", M_ID_RemasterOST, 0, MENU_NONE },
};

static Menu_t ID_Def_Sound = {
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Sound,
    ITEMCOUNT(ID_Menu_Sound), ID_Menu_Sound,
    0,
    SmallFont, false, false,
    MENU_ID_MAIN
};

static void M_Draw_ID_Sound (void)
{
    char str[32];

    MN_DrTextACentered("SOUND OPTIONS", 10, cr[CR_YELLOW]);

    DrawSlider(&ID_Def_Sound, 1, 16, snd_MaxVolume, false, 0);
    M_ID_HandleSliderMouseControl(76, 30, 120, &snd_MaxVolume, false, 0, 15);
    sprintf(str,"%d", snd_MaxVolume);
    MN_DrTextAGlow(str, 228, 35, cr[CR_MENU_DARK2], cr[CR_MENU_BRIGHT2], LINE_ALPHA(0));

    DrawSlider(&ID_Def_Sound, 4, 16, snd_MusicVolume, false, 3);
    M_ID_HandleSliderMouseControl(76, 60, 120, &snd_MusicVolume, false, 0, 15);
    sprintf(str,"%d", snd_MusicVolume);
    MN_DrTextAGlow(str, 228, 65, cr[CR_MENU_DARK2], cr[CR_MENU_BRIGHT2], LINE_ALPHA(3));

    MN_DrTextACentered("SOUND SYSTEM", 80, cr[CR_YELLOW]);

    // Music playback
    sprintf(str, snd_musicdevice == 0 ? "DISABLED" :
                (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "")) ? "OPL2 SYNTH" : 
                (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "-opl3")) ? "OPL3 SYNTH" : 
                 snd_musicdevice == 5 ?  "GUS (EMULATED)" :
                 snd_musicdevice == 8 ?  "NATIVE MIDI" :
                 snd_musicdevice == 11 ? "FLUIDSYNTH" :
                                         "UNKNOWN");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        snd_musicdevice ? cr[CR_GREEN] : cr[CR_RED],
                            snd_musicdevice ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Sound effects mode
    sprintf(str, snd_monosfx ? "MONO" : "STEREO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        snd_monosfx ? cr[CR_RED] : cr[CR_GREEN],
                            snd_monosfx ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(8));

    // Pitch-shifted sounds
    sprintf(str, snd_pitchshift ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        snd_pitchshift ? cr[CR_GREEN] : cr[CR_RED],
                            snd_pitchshift ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Number of SFX to mix
    sprintf(str, "%i", snd_channels);
    M_DrawNumericItem(10, 120, str,
                        snd_channels == 8 ? cr[CR_DARKRED] :
                        snd_channels  < 3 || snd_channels == 16 ? cr[CR_YELLOW] : cr[CR_GREEN],
                            snd_channels == 8 ? cr[CR_RED_BRIGHT] :
                            snd_channels  < 3 || snd_channels == 16 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mute inactive window
    sprintf(str, snd_mute_inactive ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        snd_mute_inactive ? cr[CR_GREEN] : cr[CR_RED],
                            snd_mute_inactive ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    MN_DrTextACentered("REMASTERED MUSIC", 140, cr[CR_YELLOW]);

    // Remastered music
    sprintf(str, (!remaster_ost_r && !remaster_ost_o) ? "N/A" :
                 snd_remaster_ost == 1 ? "REMIX" :
                 snd_remaster_ost == 2 ? "ORIGINAL" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                        remaster_ost_r && snd_remaster_ost == 1 ? cr[CR_GREEN] :
                        remaster_ost_o && snd_remaster_ost == 2 ? cr[CR_YELLOW] : cr[CR_RED],
                            remaster_ost_r && snd_remaster_ost == 1 ? cr[CR_GREEN_BRIGHT] :
                            remaster_ost_o && snd_remaster_ost == 2 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Inform that something is missing.
    if (CurrentItPos == 7)
    {
        if (snd_musicdevice == 5 && strcmp(gus_patch_path, "") == 0)
            MN_DrTextACentered("\"GUS[PATCH[PATH\" VARIABLE IS NOT SET", 170, cr[CR_RED_BRIGHT]);
#ifdef HAVE_FLUIDSYNTH
        if (snd_musicdevice == 11 && strcmp(fsynth_sf_path, "") == 0)
            MN_DrTextACentered("\"FSYNTH[SF[PATH\" VARIABLE IS NOT SET", 170, cr[CR_RED_BRIGHT]);
#endif // HAVE_FLUIDSYNTH
    }
    if (CurrentItPos == 13)
    {
        if (!remaster_ost_r && !remaster_ost_o)
        {
            MN_DrTextACentered(ID_OST_NA_1, 170, cr[CR_ORANGE_BRIGHT]);
            MN_DrTextACentered(ID_OST_NA_2, 180, cr[CR_ORANGE_BRIGHT]);
        }
    }
}

static void M_ID_MusicSystem (int choice)
{
    switch (choice)
    {
        case 0:
            if (snd_musicdevice == 0)
            {
                snd_musicdevice = 5;    // Set to GUS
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
                snd_musicdevice  = 5;   // Set to GUS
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

    // [PN] Hot-swap music system
    S_ShutDown();
    I_InitSound(heretic);
    I_InitMusic();
    S_SetMusicVolume();

    // [JN] Enforce music replay while changing music system.
    mus_force_replay = true;

    if (mus_song != -1)
    {
        S_StartSong(mus_song, true);
    }
    else if (idmusnum != -1)
    {
        S_StartSong(idmusnum, true);
    }
    else
    {
        S_StartSong((gameepisode - 1) * 9 + gamemap - 1, true);
    }

    mus_force_replay = false;
}

static void M_ID_SFXMode (int choice)
{
    snd_monosfx ^= 1;
}

static void M_ID_PitchShift (int choice)
{
    snd_pitchshift ^= 1;
}

static void M_ID_SFXChannels (int choice)
{
    // [JN] Note: cap minimum channels to 2, not 1.
    // Only one channel produces a strange effect, 
    // as if there were no channels at all.
    snd_channels = M_INT_Slider(snd_channels, 2, 16, choice, true);
}

static void M_ID_MuteInactive (int choice)
{
    snd_mute_inactive ^= 1;
}

void M_ID_RemasterOST (int choice)
{
    if (!remaster_ost_r && !remaster_ost_o)
        return;

    switch (choice)
    {
        case 0:
            if (snd_remaster_ost == 0 && remaster_ost_o)
                snd_remaster_ost = 2;
            else if ((snd_remaster_ost == 0) || (snd_remaster_ost == 2 && remaster_ost_r))
                snd_remaster_ost = 1;
            else
                snd_remaster_ost = 0;
            break;

        case 1:
            if (snd_remaster_ost == 0 && remaster_ost_r)
                snd_remaster_ost = 1;
            else if ((snd_remaster_ost == 0) || (snd_remaster_ost == 1 && remaster_ost_o))
                snd_remaster_ost = 2;
            else
                snd_remaster_ost = 0;
            break;
    }

    S_StopMusic();
    
    if (gamestate == GS_DEMOSCREEN)
    {
        S_StartSong(mus_titl, false);
    }
    else if (gamestate == GS_INTERMISSION)
    {
        S_StartSong(mus_intr, true);
    }
    else if (gamestate == GS_FINALE)
    {
        S_StartSong(mus_cptd, true);
    }
    else
    {
        S_StartSong((gameepisode - 1) * 9 + gamemap - 1, true);
    }
}

// -----------------------------------------------------------------------------
// Control settings
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Controls[] = {
    { ITT_EFUNC,   "CONFIGURE BINDINGS",      M_Choose_ID_Keybinds,            0, MENU_NONE },
    { ITT_EFUNC,   "GAMEPAD SETTINGS",        M_Choose_ID_GamepadSettings,     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                      NULL,                            0, MENU_NONE },
    { ITT_SLDR,    "HORIZONTAL SENSITIVITY",  SCMouseSensi,                    0, MENU_NONE },
    { ITT_EMPTY,   NULL,                      NULL,                            0, MENU_NONE },
    { ITT_EMPTY,   NULL,                      NULL,                            0, MENU_NONE },
    { ITT_SLDR,    "VERTICAL SENSITIVITY",    SCMouseSensi_y,                  0, MENU_NONE },
    { ITT_EMPTY,   NULL,                      NULL,                            0, MENU_NONE },
    { ITT_EMPTY,   NULL,                      NULL,                            0, MENU_NONE },
    { ITT_INPT,    "ACCELERATION",            M_ID_Controls_Acceleration,      0, MENU_NONE, 0, &M_ID_Controls_Acceleration_Input },
    { ITT_INPT,    "MOUSE STRAFE DIVISOR",    M_ID_Controls_StrafeDivisor,     0, MENU_NONE, 0, &M_ID_Controls_StrafeDivisor_Input },
    { ITT_LRFUNC2, "MOUSE LOOK",              M_ID_Controls_MLook,             0, MENU_NONE },
    { ITT_LRFUNC2, "VERTICAL MOUSE MOVEMENT", M_ID_Controls_NoVert,            0, MENU_NONE },
    { ITT_LRFUNC2, "INVERT VERTICAL AXIS",    M_ID_Controls_InvertY,           0, MENU_NONE },
    { ITT_EMPTY,   NULL,                      NULL,                            0, MENU_NONE },
    { ITT_LRFUNC2, "PERMANENT \"NOARTISKIP\" MODE", M_ID_Controls_NoArtiSkip,  0, MENU_NONE },
};

static Menu_t ID_Def_Controls = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Controls,
    ITEMCOUNT(ID_Menu_Controls), ID_Menu_Controls,
    0,
    SmallFont, false, false,
    MENU_ID_MAIN
};

static void M_Draw_ID_Controls (void)
{
    char str[32];

    M_FillBackground();

    MN_DrTextACentered("CONTROLS CONFIGURATION", 10, cr[CR_YELLOW]);

    MN_DrTextACentered("MOUSE CONFIGURATION", 40, cr[CR_YELLOW]);

    DrawSliderFine(&ID_Def_Controls, 4, 16, mouse_x_sensitivity, 4, false, 3);
    M_ID_HandleSliderMouseControl(72, 60, 112, &mouse_x_sensitivity, false, 0, 30);
    sprintf(str,"%d", mouse_x_sensitivity);
    MN_DrTextAGlow(str, 227, 65,
                        mouse_x_sensitivity > 30 ? cr[CR_GREEN] : cr[CR_MENU_DARK2],
                            mouse_x_sensitivity > 30 ? cr[CR_GREEN_BRIGHT] : cr[CR_MENU_BRIGHT2],
                                LINE_ALPHA(3));

    DrawSliderFine(&ID_Def_Controls, 7, 16, mouse_y_sensitivity, 4, false, 6);
    M_ID_HandleSliderMouseControl(72, 90, 112, &mouse_y_sensitivity, false, 0, 30);
    sprintf(str,"%d", mouse_y_sensitivity);
    MN_DrTextAGlow(str, 227, 95,
                        mouse_y_sensitivity > 30 ? cr[CR_GREEN] : cr[CR_MENU_DARK2],
                            mouse_y_sensitivity > 30 ? cr[CR_GREEN_BRIGHT] : cr[CR_MENU_BRIGHT2],
                                LINE_ALPHA(6));

    // Acceleration
    sprintf(str,"%d", mouse_xy_acceleration);
    M_DrawNumericItem(9, 110, str,
                        mouse_xy_acceleration == 0 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_xy_acceleration == 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mouse strafe divisor
    sprintf(str,"%d", mouse_strafe_divisor);
    M_DrawNumericItem(10, 120, str,
                        mouse_strafe_divisor == 4 ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_strafe_divisor == 4 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mouse look
    sprintf(str, mouse_look ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        mouse_look ? cr[CR_GREEN] : cr[CR_DARKRED],
                            mouse_look ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Vertical mouse movement
    sprintf(str, mouse_novert ? "OFF" : "ON");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        mouse_novert ? cr[CR_DARKRED] : cr[CR_GREEN],
                            mouse_novert ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(12));

    // Invert vertical axis
    sprintf(str, mouse_y_invert ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                        mouse_y_invert ? cr[CR_GREEN] : cr[CR_DARKRED],
                            mouse_y_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    MN_DrTextACentered("MISCELLANEOUS", 160, cr[CR_YELLOW]);

    // Permanent "noartiskip" mode
    sprintf(str, ctrl_noartiskip ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 170,
                        ctrl_noartiskip ? cr[CR_GREEN] : cr[CR_DARKRED],
                            ctrl_noartiskip ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(15));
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
        players[consoleplayer].centering = true;
    }
}

static void M_ID_Controls_NoVert (int choice)
{
    mouse_novert ^= 1;
}

static void M_ID_Controls_InvertY (int choice)
{
    mouse_y_invert ^= 1;
}

static void M_ID_Controls_NoArtiSkip (int choice)
{
    ctrl_noartiskip ^= 1;
}

// -----------------------------------------------------------------------------
// Keybinds 1
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_1[] = {
    { ITT_EFUNC, "MOVE FORWARD",    M_Bind_MoveForward,  0, MENU_NONE },
    { ITT_EFUNC, "MOVE BACKWARD",   M_Bind_MoveBackward, 0, MENU_NONE },
    { ITT_EFUNC, "TURN LEFT",       M_Bind_TurnLeft,     0, MENU_NONE },
    { ITT_EFUNC, "TURN RIGHT",      M_Bind_TurnRight,    0, MENU_NONE },
    { ITT_EFUNC, "STRAFE LEFT",     M_Bind_StrafeLeft,   0, MENU_NONE },
    { ITT_EFUNC, "STRAFE RIGHT",    M_Bind_StrafeRight,  0, MENU_NONE },
    { ITT_EFUNC, "STRAFE ON",       M_Bind_StrafeOn,     0, MENU_NONE },
    { ITT_EFUNC, "SPEED ON",        M_Bind_SpeedOn,      0, MENU_NONE },
    { ITT_EFUNC, "180 DEGREE TURN", M_Bind_180Turn,      0, MENU_NONE },
    { ITT_EMPTY, NULL,              NULL,                0, MENU_NONE },
    { ITT_EFUNC, "FIRE/ATTACK",     M_Bind_FireAttack,   0, MENU_NONE },
    { ITT_EFUNC, "USE",             M_Bind_Use,          0, MENU_NONE },
};

static Menu_t ID_Def_Keybinds_1 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_1,
    ITEMCOUNT(ID_Menu_Keybinds_1), ID_Menu_Keybinds_1,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_1 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS1;

    M_FillBackground();

    MN_DrTextACentered("MOVEMENT", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);
    M_DrawBindKey(3, 50, 0, 0);
    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);
    M_DrawBindKey(6, 80, 0, 0);
    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);

    MN_DrTextACentered("ACTION", 110, cr[CR_YELLOW]);

    M_DrawBindKey(10, 120, 0, 0);
    M_DrawBindKey(11, 130, 0, 0);

    M_DrawBindFooter("PAGE 1/8", true);
}

static void M_Bind_MoveForward (int choice)
{
    M_StartBind(INPUT_UP);
}

static void M_Bind_MoveBackward (int choice)
{
    M_StartBind(INPUT_DOWN);
}

static void M_Bind_TurnLeft (int choice)
{
    M_StartBind(INPUT_LEFT);
}

static void M_Bind_TurnRight (int choice)
{
    M_StartBind(INPUT_RIGHT);
}

static void M_Bind_StrafeLeft (int choice)
{
    M_StartBind(INPUT_STRAFELEFT);
}

static void M_Bind_StrafeRight (int choice)
{
    M_StartBind(INPUT_STRAFERIGHT);
}

static void M_Bind_StrafeOn (int choice)
{
    M_StartBind(INPUT_STRAFE);
}

static void M_Bind_SpeedOn (int choice)
{
    M_StartBind(INPUT_SPEED);
}

static void M_Bind_180Turn (int choice)
{
    M_StartBind(INPUT_180TURN);
}

static void M_Bind_FireAttack (int choice)
{
    M_StartBind(INPUT_FIRE);
}

static void M_Bind_Use (int choice)
{
    M_StartBind(INPUT_USE);
}

// -----------------------------------------------------------------------------
// Keybinds 2
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_2[] = {
    { ITT_EFUNC, "LOOK UP",         M_Bind_LookUp,     0, MENU_NONE },
    { ITT_EFUNC, "LOOK DOWN",       M_Bind_LookDown,   0, MENU_NONE },
    { ITT_EFUNC, "CENTER VIEW",     M_Bind_LookCenter, 0, MENU_NONE },
    { ITT_EMPTY, NULL,              NULL,              0, MENU_NONE },
    { ITT_EFUNC, "FLY UP",          M_Bind_FlyUp,      0, MENU_NONE },
    { ITT_EFUNC, "FLY DOWN",        M_Bind_FlyDown,    0, MENU_NONE },
    { ITT_EFUNC, "STOP FLYING",     M_Bind_FlyCenter,  0, MENU_NONE },
    { ITT_EMPTY, NULL,              NULL,              0, MENU_NONE },
    { ITT_EFUNC, "INVENTORY LEFT",  M_Bind_InvLeft,    0, MENU_NONE },
    { ITT_EFUNC, "INVENTORY RIGHT", M_Bind_InvRight,   0, MENU_NONE },
    { ITT_EFUNC, "USE ARTIFACT",    M_Bind_UseArti,    0, MENU_NONE },
};

static Menu_t ID_Def_Keybinds_2 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_2,
    ITEMCOUNT(ID_Menu_Keybinds_2), ID_Menu_Keybinds_2,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_2 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS2;

    M_FillBackground();

    MN_DrTextACentered("VIEW", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);

    MN_DrTextACentered("FLYING", 50, cr[CR_YELLOW]);

    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);
    M_DrawBindKey(6, 80, 0, 0);

    MN_DrTextACentered("INVENTORY", 90, cr[CR_YELLOW]);

    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);
    M_DrawBindKey(10, 120, 0, 0);

    M_DrawBindFooter("PAGE 2/8", true);
}

static void M_Bind_LookUp (int choice)
{
    M_StartBind(INPUT_LOOKUP);
}

static void M_Bind_LookDown (int choice)
{
    M_StartBind(INPUT_LOOKDOWN);
}

static void M_Bind_LookCenter (int choice)
{
    M_StartBind(INPUT_LOOKCENTER);
}

static void M_Bind_FlyUp (int choice)
{
    M_StartBind(INPUT_FLYUP);
}

static void M_Bind_FlyDown (int choice)
{
    M_StartBind(INPUT_FLYDOWN);
}

static void M_Bind_FlyCenter (int choice)
{
    M_StartBind(INPUT_FLYCENTER);
}

static void M_Bind_InvLeft (int choice)
{
    M_StartBind(INPUT_INVLEFT);
}

static void M_Bind_InvRight (int choice)
{
    M_StartBind(INPUT_INVRIGHT);
}

static void M_Bind_UseArti (int choice)
{
    M_StartBind(INPUT_USEARTIFACT);
}

// -----------------------------------------------------------------------------
// Keybinds 3
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_3[] = {
    { ITT_EFUNC, "ALWAYS RUN",              M_Bind_AlwaysRun,     0, MENU_NONE },
    { ITT_EFUNC, "MOUSE LOOK",              M_Bind_MouseLook,     0, MENU_NONE },
    { ITT_EFUNC, "VERTICAL MOUSE MOVEMENT", M_Bind_NoVert,        0, MENU_NONE },
    { ITT_EMPTY, NULL,                      NULL,                 0, MENU_NONE },
    { ITT_EFUNC, "GO TO PREVIOUS LEVEL",    M_Bind_PrevLevel,     0, MENU_NONE },
    { ITT_EFUNC, "RESTART LEVEL/DEMO",      M_Bind_RestartLevel,  0, MENU_NONE },
    { ITT_EFUNC, "GO TO NEXT LEVEL",        M_Bind_NextLevel,     0, MENU_NONE },
    { ITT_EFUNC, "DEMO FAST-FORWARD",       M_Bind_FastForward,   0, MENU_NONE },
    { ITT_EFUNC, "FLIP LEVEL HORIZONTALLY", M_Bind_FlipLevels,    0, MENU_NONE },
    { ITT_EFUNC, "TOGGLE EXTENDED HUD",     M_Bind_ExtendedHUD,   0, MENU_NONE },
    { ITT_EMPTY, NULL,                      NULL,                 0, MENU_NONE },
    { ITT_EFUNC, "SPECTATOR MODE",          M_Bind_SpectatorMode, 0, MENU_NONE },
    { ITT_EFUNC, "FREEZE MODE",             M_Bind_FreezeMode,    0, MENU_NONE },
    { ITT_EFUNC, "NOTARGET MODE",           M_Bind_NotargetMode,  0, MENU_NONE },
    { ITT_EFUNC, "BUDDHA MODE",             M_Bind_BuddhaMode,    0, MENU_NONE },
};

static Menu_t ID_Def_Keybinds_3 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_3,
    ITEMCOUNT(ID_Menu_Keybinds_3), ID_Menu_Keybinds_3,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_3 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS3;

    M_FillBackground();

    MN_DrTextACentered("ADVANCED MOVEMENT", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);

    MN_DrTextACentered("SPECIAL KEYS", 50, cr[CR_YELLOW]);

    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);
    M_DrawBindKey(6, 80, 0, 0);
    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);

    MN_DrTextACentered("SPECIAL MODES", 120, cr[CR_YELLOW]);

    M_DrawBindKey(11, 130, 0, 0);
    M_DrawBindKey(12, 140, 0, 0);
    M_DrawBindKey(13, 150, 0, 0);
    M_DrawBindKey(14, 160, 0, 0);

    M_DrawBindFooter("PAGE 3/8", true);
}

static void M_Bind_AlwaysRun (int choice)
{
    M_StartBind(INPUT_AUTORUN);
}

static void M_Bind_MouseLook (int choice)
{
    M_StartBind(INPUT_MOUSE_LOOK);
}

static void M_Bind_NoVert (int choice)
{
    M_StartBind(INPUT_NOVERT);
}

static void M_Bind_PrevLevel (int choice)
{
    M_StartBind(INPUT_PREVLEVEL);
}

static void M_Bind_RestartLevel (int choice)
{
    M_StartBind(INPUT_RELOADLEVEL);
}

static void M_Bind_NextLevel (int choice)
{
    M_StartBind(INPUT_NEXTLEVEL);
}

static void M_Bind_FastForward (int choice)
{
    M_StartBind(INPUT_DEMOSPEED);
}

static void M_Bind_FlipLevels (int choice)
{
    M_StartBind(INPUT_FLIP_LEVELS);
}

static void M_Bind_ExtendedHUD (int choice)
{
    M_StartBind(INPUT_WIDGET_ENABLE);
}

static void M_Bind_SpectatorMode (int choice)
{
    M_StartBind(INPUT_SPECTATOR);
}

static void M_Bind_FreezeMode (int choice)
{
    M_StartBind(INPUT_FREEZE);
}

static void M_Bind_NotargetMode (int choice)
{
    M_StartBind(INPUT_NOTARGET);
}

static void M_Bind_BuddhaMode (int choice)
{
    M_StartBind(INPUT_BUDDHA);
}

// -----------------------------------------------------------------------------
// Keybinds 4
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_4[] = {
    { ITT_EFUNC, "SHORT TICS MODE",     M_Bind_ShortTics,         0, MENU_NONE },
    { ITT_EFUNC, "INCREASE GAME SPEED", M_Bind_IncreaseGameSpeed, 0, MENU_NONE },
    { ITT_EFUNC, "DECREASE GAME SPEED", M_Bind_DecreaseGameSpeed, 0, MENU_NONE },
    { ITT_EFUNC, "RESET GAME SPEED",    M_Bind_ResetGameSpeed,    0, MENU_NONE },
    { ITT_EFUNC, "REWIND",              M_Bind_Rewind,            0, MENU_NONE },
    { ITT_EMPTY, NULL,                  NULL,                     0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 1",            M_Bind_Weapon1,           0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 2",            M_Bind_Weapon2,           0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 3",            M_Bind_Weapon3,           0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 4",            M_Bind_Weapon4,           0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 5",            M_Bind_Weapon5,           0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 6",            M_Bind_Weapon6,           0, MENU_NONE },
    { ITT_EFUNC, "WEAPON 7",            M_Bind_Weapon7,           0, MENU_NONE },
    { ITT_EFUNC, "PREVIOUS WEAPON",     M_Bind_PrevWeapon,        0, MENU_NONE },
    { ITT_EFUNC, "NEXT WEAPON",         M_Bind_NextWeapon,        0, MENU_NONE },
};

static Menu_t ID_Def_Keybinds_4 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_4,
    ITEMCOUNT(ID_Menu_Keybinds_4), ID_Menu_Keybinds_4,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_4 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS4;

    M_FillBackground();

    MN_DrTextACentered("SPECIAL MODES", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);
    M_DrawBindKey(3, 50, 0, 0);
    M_DrawBindKey(4, 60, 0, 0);

    MN_DrTextACentered("WEAPONS", 70, cr[CR_YELLOW]);

    M_DrawBindKey(6, 80, 0, 0);
    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);
    M_DrawBindKey(10, 120, 0, 0);
    M_DrawBindKey(11, 130, 0, 0);
    M_DrawBindKey(12, 140, 0, 0);
    M_DrawBindKey(13, 150, 0, 0);
    M_DrawBindKey(14, 160, 0, 0);

    M_DrawBindFooter("PAGE 4/8", true);
}

static void M_Bind_ShortTics (int choice)
{
    M_StartBind(INPUT_SHORTTICS);
}

static void M_Bind_IncreaseGameSpeed (int choice)
{
    M_StartBind(INPUT_SPEED_UP);
}

static void M_Bind_DecreaseGameSpeed (int choice)
{
    M_StartBind(INPUT_SPEED_DOWN);
}

static void M_Bind_ResetGameSpeed (int choice)
{
    M_StartBind(INPUT_SPEED_RESET);
}

static void M_Bind_Rewind (int choice)
{
    M_StartBind(INPUT_REWIND);
}

static void M_Bind_Weapon1 (int choice)
{
    M_StartBind(INPUT_WEAPON1);
}

static void M_Bind_Weapon2 (int choice)
{
    M_StartBind(INPUT_WEAPON2);
}

static void M_Bind_Weapon3 (int choice)
{
    M_StartBind(INPUT_WEAPON3);
}

static void M_Bind_Weapon4 (int choice)
{
    M_StartBind(INPUT_WEAPON4);
}

static void M_Bind_Weapon5 (int choice)
{
    M_StartBind(INPUT_WEAPON5);
}

static void M_Bind_Weapon6 (int choice)
{
    M_StartBind(INPUT_WEAPON6);
}

static void M_Bind_Weapon7 (int choice)
{
    M_StartBind(INPUT_WEAPON7);
}

static void M_Bind_PrevWeapon (int choice)
{
    M_StartBind(INPUT_PREVWEAPON);
}

static void M_Bind_NextWeapon (int choice)
{
    M_StartBind(INPUT_NEXTWEAPON);
}

// -----------------------------------------------------------------------------
// Keybinds 5
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_5[] = {
    { ITT_EFUNC, "QUARTZ FLASK",          M_Bind_Quartz,       0, MENU_NONE },
    { ITT_EFUNC, "MYSTIC URN",            M_Bind_Urn,          0, MENU_NONE },
    { ITT_EFUNC, "TIMEBOMB",              M_Bind_Bomb,         0, MENU_NONE },
    { ITT_EFUNC, "TOME OF POWER",         M_Bind_Tome,         0, MENU_NONE },
    { ITT_EFUNC, "RING OF INVINCIBILITY", M_Bind_Ring,         0, MENU_NONE },
    { ITT_EFUNC, "CHAOS DEVICE",          M_Bind_Chaosdevice,  0, MENU_NONE },
    { ITT_EFUNC, "SHADOWSPHERE",          M_Bind_Shadowsphere, 0, MENU_NONE },
    { ITT_EFUNC, "WINGS OF WRATH",        M_Bind_Wings,        0, MENU_NONE },
    { ITT_EFUNC, "TORCH",                 M_Bind_Torch,        0, MENU_NONE },
    { ITT_EFUNC, "MORPH OVUM",            M_Bind_Morph,        0, MENU_NONE },
};

static Menu_t ID_Def_Keybinds_5 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_5,
    ITEMCOUNT(ID_Menu_Keybinds_5), ID_Menu_Keybinds_5,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_5 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS5;

    M_FillBackground();

    MN_DrTextACentered("ARTIFACTS", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);
    M_DrawBindKey(3, 50, 0, 0);
    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);
    M_DrawBindKey(6, 80, 0, 0);
    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);

    M_DrawBindFooter("PAGE 5/8", true);
}

static void M_Bind_Quartz (int choice)
{
    M_StartBind(INPUT_ARTI_QUARTZ);
}

static void M_Bind_Urn (int choice)
{
    M_StartBind(INPUT_ARTI_URN);
}

static void M_Bind_Bomb (int choice)
{
    M_StartBind(INPUT_ARTI_BOMB);
}

static void M_Bind_Tome (int choice)
{
    M_StartBind(INPUT_ARTI_TOME);
}

static void M_Bind_Ring (int choice)
{
    M_StartBind(INPUT_ARTI_RING);
}

static void M_Bind_Chaosdevice (int choice)
{
    M_StartBind(INPUT_ARTI_CHAOSDEVICE);
}

static void M_Bind_Shadowsphere (int choice)
{
    M_StartBind(INPUT_ARTI_SHADOWSPHERE);
}

static void M_Bind_Wings (int choice)
{
    M_StartBind(INPUT_ARTI_WINGS);
}

static void M_Bind_Torch (int choice)
{
    M_StartBind(INPUT_ARTI_TORCH);
}

static void M_Bind_Morph (int choice)
{
    M_StartBind(INPUT_ARTI_MORPH);
}

// -----------------------------------------------------------------------------
// Keybinds 6
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_6[] = {
    { ITT_EFUNC, "TOGGLE MAP",         M_Bind_ToggleMap,    0, MENU_NONE },
    { ITT_EFUNC, "TOGGLE MINIMAP",     M_Bind_ToggleMini,   0, MENU_NONE },
    { ITT_EFUNC, "ZOOM IN",            M_Bind_ZoomIn,       0, MENU_NONE },
    { ITT_EFUNC, "ZOOM OUT",           M_Bind_ZoomOut,      0, MENU_NONE },
    { ITT_EFUNC, "MAXIMUM ZOOM OUT",   M_Bind_MaxZoom,      0, MENU_NONE },
    { ITT_EFUNC, "FOLLOW MODE",        M_Bind_FollowMode,   0, MENU_NONE },
    { ITT_EFUNC, "ROTATE MODE",        M_Bind_RotateMode,   0, MENU_NONE },
    { ITT_EFUNC, "OVERLAY MODE",       M_Bind_OverlayMode,  0, MENU_NONE },
    { ITT_EFUNC, "MOUSE PANNING MODE", M_Bind_PanMode,      0, MENU_NONE },
    { ITT_EFUNC, "HIGHLIGHT BY TAG",   M_Bind_AM_Highlight, 0, MENU_NONE },
    { ITT_EFUNC, "TOGGLE GRID",        M_Bind_ToggleGrid,   0, MENU_NONE },
    { ITT_EFUNC, "MARK LOCATION",      M_Bind_AddMark,      0, MENU_NONE },
    { ITT_EFUNC, "CLEAR LAST MARK",    M_Bind_ClearMark,    0, MENU_NONE },
};

static Menu_t ID_Def_Keybinds_6 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_6,
    ITEMCOUNT(ID_Menu_Keybinds_6), ID_Menu_Keybinds_6,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_6 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS6;

    M_FillBackground();

    MN_DrTextACentered("AUTOMAP", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);
    M_DrawBindKey(3, 50, 0, 0);
    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);
    M_DrawBindKey(6, 80, 0, 0);
    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);
    M_DrawBindKey(10, 120, 0, 0);
    M_DrawBindKey(11, 130, 0, 0);
    M_DrawBindKey(12, 140, 0, 0);

    M_DrawBindFooter("PAGE 6/8", true);
}

static void M_Bind_ToggleMap (int choice)
{
    M_StartBind(INPUT_MAP_TOGGLE);
}

static void M_Bind_ToggleMini (int choice)
{
    M_StartBind(INPUT_MAP_MINI);
}

static void M_Bind_ZoomIn (int choice)
{
    M_StartBind(INPUT_MAP_ZOOMIN);
}

static void M_Bind_ZoomOut (int choice)
{
    M_StartBind(INPUT_MAP_ZOOMOUT);
}

static void M_Bind_MaxZoom (int choice)
{
    M_StartBind(INPUT_MAP_MAXZOOM);
}

static void M_Bind_FollowMode (int choice)
{
    M_StartBind(INPUT_MAP_FOLLOW);
}

static void M_Bind_RotateMode (int choice)
{
    M_StartBind(INPUT_MAP_ROTATE);
}

static void M_Bind_OverlayMode (int choice)
{
    M_StartBind(INPUT_MAP_OVERLAY);
}

static void M_Bind_PanMode (int choice)
{
    M_StartBind(INPUT_MAP_MOUSEPAN);
}

static void M_Bind_AM_Highlight (int choice)
{
    M_StartBind(INPUT_MAP_HIGHLIGHT);
}

static void M_Bind_ToggleGrid (int choice)
{
    M_StartBind(INPUT_MAP_GRID);
}

static void M_Bind_AddMark (int choice)
{
    M_StartBind(INPUT_MAP_MARK);
}

static void M_Bind_ClearMark (int choice)
{
    M_StartBind(INPUT_MAP_CLEARMARK);
}

// -----------------------------------------------------------------------------
// Keybinds 7
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_7[] = {
    {ITT_EFUNC, "HELP SCREEN",     M_Bind_HelpScreen,     0, MENU_NONE},
    {ITT_EFUNC, "SAVE GAME",       M_Bind_SaveGame,       0, MENU_NONE},
    {ITT_EFUNC, "LOAD GAME",       M_Bind_LoadGame,       0, MENU_NONE},
    {ITT_EFUNC, "SOUND VOLUME",    M_Bind_SoundVolume,    0, MENU_NONE},
    {ITT_EFUNC, "TOGGLE DETAIL",   M_Bind_ToggleDetail,   0, MENU_NONE},
    {ITT_EFUNC, "QUICK SAVE",      M_Bind_QuickSave,      0, MENU_NONE},
    {ITT_EFUNC, "END GAME",        M_Bind_EndGame,        0, MENU_NONE},
    {ITT_EFUNC, "TOGGLE MESSAGES", M_Bind_ToggleMessages, 0, MENU_NONE},
    {ITT_EFUNC, "QUICK LOAD",      M_Bind_QuickLoad,      0, MENU_NONE},
    {ITT_EFUNC, "QUIT GAME",       M_Bind_QuitGame,       0, MENU_NONE},
    {ITT_EFUNC, "DECREASE GAMMA",  M_Bind_DecreaseGamma,  0, MENU_NONE},
    {ITT_EFUNC, "INCREASE GAMMA",  M_Bind_IncreaseGamma,  0, MENU_NONE},
    {ITT_EFUNC, "MULTIPLAYER SPY", M_Bind_MultiplayerSpy, 0, MENU_NONE}
};

static Menu_t ID_Def_Keybinds_7 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_7,
    ITEMCOUNT(ID_Menu_Keybinds_7), ID_Menu_Keybinds_7,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_7 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS7;

    M_FillBackground();

    MN_DrTextACentered("FUNCTION KEYS", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);
    M_DrawBindKey(3, 50, 0, 0);
    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);
    M_DrawBindKey(6, 80, 0, 0);
    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);
    M_DrawBindKey(10, 120, 0, 0);
    M_DrawBindKey(11, 130, 0, 0);
    M_DrawBindKey(12, 140, 0, 0);

    M_DrawBindFooter("PAGE 7/8", true);
}

static void M_Bind_HelpScreen (int choice)
{
    M_StartBind(INPUT_MENU_HELP);
}

static void M_Bind_SaveGame (int choice)
{
    M_StartBind(INPUT_MENU_SAVE);
}

static void M_Bind_LoadGame (int choice)
{
    M_StartBind(INPUT_MENU_LOAD);
}

static void M_Bind_SoundVolume (int choice)
{
    M_StartBind(INPUT_MENU_VOLUME);
}

static void M_Bind_ToggleDetail (int choice)
{
    M_StartBind(INPUT_MENU_DETAIL);
}

static void M_Bind_QuickSave (int choice)
{
    M_StartBind(INPUT_MENU_QSAVE);
}

static void M_Bind_EndGame (int choice)
{
    M_StartBind(INPUT_MENU_ENDGAME);
}

static void M_Bind_ToggleMessages (int choice)
{
    M_StartBind(INPUT_MENU_MESSAGES);
}

static void M_Bind_QuickLoad (int choice)
{
    M_StartBind(INPUT_MENU_QLOAD);
}

static void M_Bind_QuitGame (int choice)
{
    M_StartBind(INPUT_MENU_QUIT);
}

static void M_Bind_DecreaseGamma (int choice)
{
    M_StartBind(INPUT_MENU_GAMMAD);
}

static void M_Bind_IncreaseGamma (int choice)
{
    M_StartBind(INPUT_MENU_GAMMA);
}

static void M_Bind_MultiplayerSpy (int choice)
{
    M_StartBind(INPUT_SPY);
}

// -----------------------------------------------------------------------------
// Keybinds 8
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Keybinds_8[] = {
    {ITT_EFUNC, "PAUSE GAME",                M_Bind_Pause,          0, MENU_NONE},
    {ITT_EFUNC, "SCREENSHOT",                M_Bind_SaveScreenshot, 0, MENU_NONE},
    {ITT_EFUNC, "CLEAN SCREENSHOT",          M_Bind_SaveCleanshot,  0, MENU_NONE},
    {ITT_EFUNC, "LAST MESSAGE",              M_Bind_LastMessage,    0, MENU_NONE},
    {ITT_EFUNC, "FINISH DEMO RECORDING",     M_Bind_FinishDemo,     0, MENU_NONE},
    {ITT_EFUNC, "SWITCH SOUNDTRACK",         M_Bind_SwitchOST,      0, MENU_NONE},
    {ITT_EMPTY, NULL,                        NULL,                  0, MENU_NONE},
    {ITT_EFUNC, "SEND MESSAGE",              M_Bind_SendMessage,    0, MENU_NONE},
    {ITT_EFUNC, "- TO PLAYER 1",             M_Bind_ToPlayer1,      0, MENU_NONE},
    {ITT_EFUNC, "- TO PLAYER 2",             M_Bind_ToPlayer2,      0, MENU_NONE},
    {ITT_EFUNC, "- TO PLAYER 3",             M_Bind_ToPlayer3,      0, MENU_NONE},
    {ITT_EFUNC, "- TO PLAYER 4",             M_Bind_ToPlayer4,      0, MENU_NONE},
    {ITT_EMPTY, NULL,                        NULL,                  0, MENU_NONE},
    {ITT_EFUNC, "RESET BINDINGS TO DEFAULT", M_Bind_Reset,          0, MENU_NONE},
};

static Menu_t ID_Def_Keybinds_8 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Keybinds_8,
    ITEMCOUNT(ID_Menu_Keybinds_8), ID_Menu_Keybinds_8,
    0,
    SmallFont, true, true,
    MENU_ID_CONTROLS
};

static void M_Draw_ID_Keybinds_8 (void)
{
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS8;

    M_FillBackground();

    MN_DrTextACentered("SHORTCUT KEYS", 10, cr[CR_YELLOW]);

    M_DrawBindKey(0, 20, 0, 0);
    M_DrawBindKey(1, 30, 0, 0);
    M_DrawBindKey(2, 40, 0, 0);
    M_DrawBindKey(3, 50, 0, 0);
    M_DrawBindKey(4, 60, 0, 0);
    M_DrawBindKey(5, 70, 0, 0);

    MN_DrTextACentered("MULTIPLAYER", 80, cr[CR_YELLOW]);

    M_DrawBindKey(7, 90, 0, 0);
    M_DrawBindKey(8, 100, 0, 0);
    M_DrawBindKey(9, 110, 0, 0);
    M_DrawBindKey(10, 120, 0, 0);
    M_DrawBindKey(11, 130, 0, 0);

    MN_DrTextACentered("RESET", 140, cr[CR_YELLOW]);

    M_DrawBindFooter("PAGE 8/8", true);
}

static void M_Bind_Pause (int choice)
{
    M_StartBind(INPUT_PAUSE);
}

static void M_Bind_SaveScreenshot (int choice)
{
    M_StartBind(INPUT_MENU_SCREENSHOT);
}

static void M_Bind_SaveCleanshot (int choice)
{
    M_StartBind(INPUT_MENU_CLEANSHOT);
}

static void M_Bind_LastMessage (int choice)
{
    M_StartBind(INPUT_MESSAGE_REFRESH);
}

static void M_Bind_FinishDemo (int choice)
{
    M_StartBind(INPUT_DEMO_QUIT);
}

static void M_Bind_SwitchOST (int choice)
{
    M_StartBind(INPUT_SWITCH_OST);
}

static void M_Bind_SendMessage (int choice)
{
    M_StartBind(INPUT_MULTI_MSG);
}

static void M_Bind_ToPlayer1 (int choice)
{
    M_StartBind(INPUT_MULTI_MSGPLAYER1);  // key_multi_msgplayer[0]
}

static void M_Bind_ToPlayer2 (int choice)
{
    M_StartBind(INPUT_MULTI_MSGPLAYER2);  // key_multi_msgplayer[1]
}

static void M_Bind_ToPlayer3 (int choice)
{
    M_StartBind(INPUT_MULTI_MSGPLAYER3);  // key_multi_msgplayer[2]
}

static void M_Bind_ToPlayer4 (int choice)
{
    M_StartBind(INPUT_MULTI_MSGPLAYER4);  // key_multi_msgplayer[3]
}

static void M_Bind_Reset (int choice)
{
    MenuActive = false;
    askforquit = true;
    typeofask = 6;      // [PN] bindings reset
}

static void M_ID_Gamepad_Enable (int choice)
{
    gamepad_enable ^= 1;
}

static void M_DrawControllerName (void)
{
    const char *controller_name = gamepad_enable ? I_GetControllerName() : "GAMEPAD DISABLED";
    byte *controller_color = (gamepad_enable && I_HasController()) ? cr[CR_GREEN] : cr[CR_DARKRED];

    MN_DrTextACentered("DETECTED CONTROLLER:", 145, cr[CR_YELLOW]);
    MN_DrTextACentered(controller_name, 155, controller_color);
}

// -----------------------------------------------------------------------------
// Gamepad settings
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_GamepadSettings_1[] = {
    { ITT_LRFUNC2, "ANALOG MOVEMENT",  M_ID_Gamepad_UseAnalog,        0, MENU_NONE },
    { ITT_LRFUNC1, "TURN SENSITIVITY", M_ID_Gamepad_TurnSensitivity,  0, MENU_NONE },
    { ITT_LRFUNC1, "MOVE SENSITIVITY", M_ID_Gamepad_MoveSensitivity,  0, MENU_NONE },
    { ITT_LRFUNC1, "LOOK SENSITIVITY", M_ID_Gamepad_LookSensitivity,  0, MENU_NONE },
    { ITT_LRFUNC1, "X AXIS",           M_ID_Gamepad_AxisX,            0, MENU_NONE },
    { ITT_LRFUNC1, "Y AXIS",           M_ID_Gamepad_AxisY,            0, MENU_NONE },
    { ITT_LRFUNC1, "STRAFE AXIS",      M_ID_Gamepad_AxisStrafe,       0, MENU_NONE },
    { ITT_LRFUNC1, "LOOK AXIS",        M_ID_Gamepad_AxisLook,         0, MENU_NONE },
    { ITT_LRFUNC2, "GAMEPAD ENABLED",  M_ID_Gamepad_Enable,           0, MENU_NONE },
};

static Menu_t ID_Def_GamepadSettings_1 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_GamepadSettings_1,
    ITEMCOUNT(ID_Menu_GamepadSettings_1), ID_Menu_GamepadSettings_1,
    0,
    SmallFont, false, true,
    MENU_ID_CONTROLS
};

static MenuItem_t ID_Menu_GamepadSettings_2[] = {
    { ITT_LRFUNC2, "X AXIS INVERT",       M_ID_Gamepad_InvertX,          0, MENU_NONE },
    { ITT_LRFUNC2, "Y AXIS INVERT",       M_ID_Gamepad_InvertY,          0, MENU_NONE },
    { ITT_LRFUNC2, "STRAFE AXIS INVERT",  M_ID_Gamepad_InvertStrafe,     0, MENU_NONE },
    { ITT_LRFUNC2, "LOOK AXIS INVERT",    M_ID_Gamepad_InvertLook,       0, MENU_NONE },
    { ITT_LRFUNC1, "X DEAD ZONE",         M_ID_Gamepad_DeadZoneX,        0, MENU_NONE },
    { ITT_LRFUNC1, "Y DEAD ZONE",         M_ID_Gamepad_DeadZoneY,        0, MENU_NONE },
    { ITT_LRFUNC1, "STRAFE DEAD ZONE",    M_ID_Gamepad_DeadZoneStrafe,   0, MENU_NONE },
    { ITT_LRFUNC1, "LOOK DEAD ZONE",      M_ID_Gamepad_DeadZoneLook,     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                  NULL,                          0, MENU_NONE },
};

static Menu_t ID_Def_GamepadSettings_2 = {
    ID_MENU_CTRLSOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_GamepadSettings_2,
    ITEMCOUNT(ID_Menu_GamepadSettings_2), ID_Menu_GamepadSettings_2,
    0,
    SmallFont, false, true,
    MENU_ID_CONTROLS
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

    GamepadBinds_Cur = (MenuType_t)MENU_ID_GAMEPADSETTINGS1;
    M_FillBackground();

    MN_DrTextACentered("GAMEPAD SETTINGS", 10, cr[CR_YELLOW]);
    MN_DrTextACentered("PRESS ENTER/LEFT/RIGHT TO CHANGE", 170, cr[CR_GRAY]);

    MN_DrTextAGlow(use_analog ? "ON" : "OFF", M_ItemRightAlign(use_analog ? "ON" : "OFF"), 20,
                   use_analog ? cr[CR_GREEN] : cr[CR_RED],
                   use_analog ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(0));

    M_snprintf(str, sizeof(str), "%d", joystick_turn_sensitivity);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(1));

    M_snprintf(str, sizeof(str), "%d", joystick_move_sensitivity);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(2));

    M_snprintf(str, sizeof(str), "%d", joystick_look_sensitivity);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(3));

    MN_DrTextAGlow(M_GamepadAxisName(joystick_x_axis, str, sizeof(str)), M_ItemRightAlign(M_GamepadAxisName(joystick_x_axis, str, sizeof(str))), 60,
                   joystick_x_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                   joystick_x_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(4));

    MN_DrTextAGlow(M_GamepadAxisName(joystick_y_axis, str, sizeof(str)), M_ItemRightAlign(M_GamepadAxisName(joystick_y_axis, str, sizeof(str))), 70,
                   joystick_y_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                   joystick_y_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(5));

    MN_DrTextAGlow(M_GamepadAxisName(joystick_strafe_axis, str, sizeof(str)), M_ItemRightAlign(M_GamepadAxisName(joystick_strafe_axis, str, sizeof(str))), 80,
                   joystick_strafe_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                   joystick_strafe_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(6));

    MN_DrTextAGlow(M_GamepadAxisName(joystick_look_axis, str, sizeof(str)), M_ItemRightAlign(M_GamepadAxisName(joystick_look_axis, str, sizeof(str))), 90,
                   joystick_look_axis < 0 ? cr[CR_RED] : cr[CR_GREEN],
                   joystick_look_axis < 0 ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT], LINE_ALPHA(7));

    // Gamepad enabled
    sprintf(str, gamepad_enable ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                   gamepad_enable ? cr[CR_GREEN] : cr[CR_RED],
                   gamepad_enable ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(8));

    M_DrawControllerName();

    M_DrawGamepadPagesFooter("1");
}

static void M_Draw_ID_GamepadSettings_2 (void)
{
    char str[16];

    GamepadBinds_Cur = (MenuType_t)MENU_ID_GAMEPADSETTINGS2;
    M_FillBackground();

    MN_DrTextACentered("GAMEPAD SETTINGS", 10, cr[CR_YELLOW]);
    MN_DrTextACentered("PRESS ENTER/LEFT/RIGHT TO CHANGE", 170, cr[CR_GRAY]);

    MN_DrTextAGlow(joystick_x_invert ? "ON" : "OFF", M_ItemRightAlign(joystick_x_invert ? "ON" : "OFF"), 20,
                   joystick_x_invert ? cr[CR_GREEN] : cr[CR_RED],
                   joystick_x_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(0));
    MN_DrTextAGlow(joystick_y_invert ? "ON" : "OFF", M_ItemRightAlign(joystick_y_invert ? "ON" : "OFF"), 30,
                   joystick_y_invert ? cr[CR_GREEN] : cr[CR_RED],
                   joystick_y_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(1));
    MN_DrTextAGlow(joystick_strafe_invert ? "ON" : "OFF", M_ItemRightAlign(joystick_strafe_invert ? "ON" : "OFF"), 40,
                   joystick_strafe_invert ? cr[CR_GREEN] : cr[CR_RED],
                   joystick_strafe_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(2));
    MN_DrTextAGlow(joystick_look_invert ? "ON" : "OFF", M_ItemRightAlign(joystick_look_invert ? "ON" : "OFF"), 50,
                   joystick_look_invert ? cr[CR_GREEN] : cr[CR_RED],
                   joystick_look_invert ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], LINE_ALPHA(3));

    M_snprintf(str, sizeof(str), "%d", joystick_x_dead_zone);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(4));
    M_snprintf(str, sizeof(str), "%d", joystick_y_dead_zone);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(5));
    M_snprintf(str, sizeof(str), "%d", joystick_strafe_dead_zone);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(6));
    M_snprintf(str, sizeof(str), "%d", joystick_look_dead_zone);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90, cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(7));

    M_DrawControllerName();

    M_DrawGamepadPagesFooter("2");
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

static MenuItem_t ID_Menu_Widgets[] = {
    { ITT_LRFUNC2, "WIDGETS FONT",     M_ID_Widget_Font,       0, MENU_NONE },
    { ITT_LRFUNC2, "COLOR SCHEME",     M_ID_Widget_Colors,     0, MENU_NONE },
    { ITT_LRFUNC2, "PLACEMENT",        M_ID_Widget_Placement,  0, MENU_NONE },
    { ITT_LRFUNC2, "ALIGNMENT",        M_ID_Widget_Alignment,  0, MENU_NONE },
    { ITT_LRFUNC2, "KIS STATS",        M_ID_Widget_KIS,        0, MENU_NONE },
    { ITT_LRFUNC2, "- STATS FORMAT",   M_ID_Widget_KIS_Format, 0, MENU_NONE },
    { ITT_LRFUNC2, "- SHOW ITEMS",     M_ID_Widget_KIS_Items,  0, MENU_NONE },
    { ITT_LRFUNC2, "LEVEL/DM TIMER",   M_ID_Widget_Time,       0, MENU_NONE },
    { ITT_LRFUNC2, "TOTAL TIME",       M_ID_Widget_TotalTime,  0, MENU_NONE },
    { ITT_LRFUNC2, "LEVEL NAME",       M_ID_Widget_LevelName,  0, MENU_NONE },
    { ITT_LRFUNC2, "PLAYER COORDS",    M_ID_Widget_Coords,     0, MENU_NONE },
    { ITT_LRFUNC2, "PLAYER SPEED",     M_ID_Widget_Speed,      0, MENU_NONE },
    { ITT_LRFUNC2, "RENDER COUNTERS",  M_ID_Widget_Render,     0, MENU_NONE },
    { ITT_LRFUNC2, "TARGET'S HEALTH",  M_ID_Widget_Health,     0, MENU_NONE },
};

static Menu_t ID_Def_Widgets = {
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Widgets,
    ITEMCOUNT(ID_Menu_Widgets), ID_Menu_Widgets,
    0,
    SmallFont, false, false,
    MENU_ID_MAIN
};

static void M_Draw_ID_Widgets (void)
{
    char str[32];

    MN_DrTextACentered("WIDGETS", 10, cr[CR_YELLOW]);

    // Widgets font
    sprintf(str, widget_font ? "DSDA" : "DEFAULT");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        widget_font ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_font ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(0));

    // Color scheme
    sprintf(str, widget_scheme == 1 ? "INTER"  :
                 widget_scheme == 2 ? "CRISPY" :
                 widget_scheme == 3 ? "WOOF"   :
                 widget_scheme == 4 ? "DSDA"   : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        widget_scheme ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_scheme ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(1));

    // Placement
    sprintf(str, widget_location ? "TOP" : "BOTTOM");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        cr[CR_GREEN],
                            cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(2));

    // Alignment
    sprintf(str, widget_alignment == 1 ? "STATUS BAR" :
                 widget_alignment == 2 ? "AUTO" : "LEFT");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        widget_alignment ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_alignment ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(3));

    // K/I/S stats
    sprintf(str, widget_kis == 1 ? "ALWAYS"  :
                 widget_kis == 2 ? "AUTOMAP" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        widget_kis ? cr[CR_GREEN] : cr[CR_DARKRED], 
                            widget_kis ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT], 
                                LINE_ALPHA(4));

    // Stats format
    sprintf(str, widget_kis_format == 1 ? "REMAINING" :
                 widget_kis_format == 2 ? "PERCENT" :
                 widget_kis_format == 3 ? "COUNT" : "RATIO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        widget_kis_format ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_kis_format ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Show items
    sprintf(str, widget_kis_items == 1 ? "ON" :
                 widget_kis_items == 2 ? "AUTOMAP" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        widget_kis_items ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_kis_items ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Level/DM timer
    sprintf(str, widget_time == 1 ? "ALWAYS / NO CS"  :
                 widget_time == 2 ? "AUTOMAP / NO CS" :
                 widget_time == 3 ? "ALWAYS / CS"     :
                 widget_time == 4 ? "AUTOMAP / CS"    : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        widget_time ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_time ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Total time
    sprintf(str, widget_totaltime == 1 ? "ALWAYS / NO CS"  :
                 widget_totaltime == 2 ? "AUTOMAP / NO CS" :
                 widget_totaltime == 3 ? "ALWAYS / CS"     :
                 widget_totaltime == 4 ? "AUTOMAP / CS"    : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        widget_totaltime ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_totaltime ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Level name
    sprintf(str, widget_levelname ? "ALWAYS" : "AUTOMAP");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        widget_levelname ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_levelname ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Player coords
    sprintf(str, widget_coords == 1 ? "ALWAYS"  :
                 widget_coords == 2 ? "AUTOMAP" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 120,
                        widget_coords ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_coords ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Player speed
    sprintf(str, widget_speed ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        widget_speed ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_speed ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Render counters
    sprintf(str, widget_render ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        widget_render ? cr[CR_GREEN] : cr[CR_DARKRED],
                            widget_render ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Target's health
    sprintf(str, widget_health == 1 ? "TOP" :
                 widget_health == 2 ? "TOP+NAME" :
                 widget_health == 3 ? "BOTTOM" :
                 widget_health == 4 ? "BOTTOM+NAME" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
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

// -----------------------------------------------------------------------------
// Automap settings
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Automap[] = {
    { ITT_LRFUNC2, "LINE SMOOTHING",        M_ID_Automap_Smooth,   0, MENU_NONE },
    { ITT_LRFUNC1, "LINE THICKNESS",        M_ID_Automap_Thick,    0, MENU_NONE },
    { ITT_LRFUNC2, "SQUARE ASPECT RATIO",   M_ID_Automap_Square,   0, MENU_NONE },
    { ITT_LRFUNC2, "BACKGROUND STYLE",      M_ID_Automap_TexturedBg, 0, MENU_NONE },
    { ITT_LRFUNC2, "SCROLL BACKGROUND"  ,   M_ID_Automap_ScrollBg, 0, MENU_NONE },
    { ITT_LRFUNC2, "MARK SECRET SECTORS",   M_ID_Automap_Secrets,  0, MENU_NONE },
    { ITT_LRFUNC2, "ROTATE MODE",           M_ID_Automap_Rotate,   0, MENU_NONE },
    { ITT_LRFUNC2, "OVERLAY MODE",          M_ID_Automap_Overlay,  0, MENU_NONE },
    { ITT_INPT,    "OVERLAY SHADING LEVEL", M_ID_Automap_Shading,  0, MENU_NONE, 0, &M_ID_Automap_Shading_Input },
    { ITT_LRFUNC2, "MOUSE PANNING MODE",    M_ID_Automap_Pan,      0, MENU_NONE },
    { ITT_EMPTY,   NULL,                    NULL,                  0, MENU_NONE },
    { ITT_LRFUNC2, "SHOW MINIMAP",          M_ID_Automap_MiniShow,    0, MENU_NONE },
    { ITT_LRFUNC1, "MINIMAP SIZE",          M_ID_Automap_MiniSize,    0, MENU_NONE },
    { ITT_LRFUNC1, "LINE THICKNESS",        M_ID_Automap_MiniThick,   0, MENU_NONE },
    { ITT_INPT,    "SHADING LEVEL",         M_ID_Automap_MiniShading, 0, MENU_NONE, 0, &M_ID_Automap_MiniShading_Input },
    { ITT_LRFUNC1, "ZOOM LEVEL",            M_ID_Automap_MiniZoom,    0, MENU_NONE },
};

static Menu_t ID_Def_Automap = {
    ID_MENU_LEFTOFFSET, ID_MENU_TOPOFFSET,
    M_Draw_ID_Automap,
    ITEMCOUNT(ID_Menu_Automap), ID_Menu_Automap,
    0,
    SmallFont, false, false,
    MENU_ID_MAIN
};

static void M_Draw_ID_Automap (void)
{
    char str[32];
    const char *thickness[] = {
        "DEFAULT","2X","3X","4X","5X","6X","AUTO"
    };
    const char *size[] = {
        "UNKNOWN","SMALLEST","SMALLER","SMALL","MEDIUM","BIG","BIGGER","BIGGEST"
    };

    MN_DrTextACentered("AUTOMAP", 10, cr[CR_YELLOW]);

    // Line smoothing
    sprintf(str, automap_smooth_hr ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        automap_smooth_hr ? cr[CR_DARKRED] : cr[CR_YELLOW],
                            automap_smooth_hr ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(0));

    // Line thickness
    sprintf(str, "%s", thickness[automap_thick]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        automap_thick ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_thick ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Square aspect ratio
    sprintf(str, automap_square ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        automap_square ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_square ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // Background style
    sprintf(str, automap_textured_bg ? "TEXTURED" : "BLACK");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        !automap_textured_bg ? cr[CR_GREEN] : cr[CR_DARKRED],
                            !automap_textured_bg ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    // Scroll background
    sprintf(str, automap_scroll_bg ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        automap_scroll_bg ? cr[CR_DARKRED] : cr[CR_YELLOW],
                            automap_scroll_bg ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(4));

    // Mark secret sectors
    sprintf(str, automap_secrets == 1 ? "REVEALED" :
                 automap_secrets == 2 ? "ALWAYS" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        automap_secrets ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_secrets ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Rotate mode
    sprintf(str, automap_rotate ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        automap_rotate ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_rotate ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Overlay mode
    sprintf(str, automap_overlay ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        automap_overlay ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_overlay ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Overlay shading level
    sprintf(str,"%d", automap_shading);
    M_DrawNumericItem(8, 100, str,
                        !automap_overlay ? cr[CR_DARKRED] :
                         automap_shading ==  0 ? cr[CR_RED] :
                         automap_shading == 12 ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !automap_overlay ? cr[CR_RED_BRIGHT] :
                             automap_shading ==  0 ? cr[CR_RED_BRIGHT] :
                             automap_shading == 12 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Mouse panning mode
    sprintf(str, automap_mouse_pan ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        automap_mouse_pan ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_mouse_pan ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    MN_DrTextACentered("MINIMAP", 120, cr[CR_YELLOW]);

    // Show minimap
    sprintf(str, automap_mini ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        automap_mini ? cr[CR_GREEN] : cr[CR_DARKRED],
                            automap_mini ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Minimap size
    sprintf(str,"%s", size[automap_mini_size]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        !automap_mini ? cr[CR_DARKRED] :
                         (automap_mini_size == 1 || automap_mini_size == 7) ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !automap_mini ? cr[CR_RED_BRIGHT] :
                             (automap_mini_size == 1 || automap_mini_size == 7) ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(12));

    // Line thickness
    sprintf(str, "%s", thickness[automap_mini_thick]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                       !automap_mini ? cr[CR_DARKRED] :
                        automap_mini_thick ? cr[CR_GREEN] : cr[CR_DARKRED],
                           !automap_mini ? cr[CR_RED_BRIGHT] :
                            automap_mini_thick ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));


    // Shading level
    sprintf(str,"%d", automap_mini_shading);
    M_DrawNumericItem(14, 160, str,
                        !automap_mini ? cr[CR_DARKRED] :
                         automap_mini_shading ==  0 ? cr[CR_RED] :
                         (automap_mini_shading == 1 || automap_mini_shading == 13)  ? cr[CR_YELLOW] : cr[CR_GREEN],
                            !automap_mini ? cr[CR_RED_BRIGHT] :
                             automap_mini_shading ==  0 ? cr[CR_RED_BRIGHT] :
                             (automap_mini_shading == 1 || automap_mini_shading == 13)  ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Zoom level
    sprintf(str, automap_mini_zoom ? "FIXED" : "TRACKING");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 170,
                        !automap_mini ? cr[CR_DARKRED] : cr[CR_GREEN],
                            !automap_mini ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(15));
}

static void M_ID_Automap_Smooth (int choice)
{
    automap_smooth_hr ^= 1;
}

static void M_ID_Automap_Thick (int choice)
{
    automap_thick = M_INT_Slider(automap_thick, 0, 6, choice, false);
}

static void M_ID_Automap_Square (int choice)
{
    automap_square ^= 1;
}

static void M_ID_Automap_TexturedBg (int choice)
{
    automap_textured_bg ^= 1;
    // [JN] Reinitialize pointer to antialiased tables for line drawing.
    AM_initOverlayMode();
}

static void M_ID_Automap_ScrollBg (int choice)
{
    automap_scroll_bg ^= 1;
}

static void M_ID_Automap_Secrets (int choice)
{
    automap_secrets = M_INT_Slider(automap_secrets, 0, 2, choice, false);
}

static void M_ID_Automap_Rotate (int choice)
{
    automap_rotate ^= 1;
}

static void M_ID_Automap_Overlay (int choice)
{
    automap_overlay ^= 1;
    // [JN] Reinitialize pointer to antialiased tables for line drawing.
    AM_initOverlayMode();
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

static MenuItem_t ID_Menu_Gameplay_1[] = {
    { ITT_LRFUNC1, "BRIGHTMAPS",                  M_ID_Brightmaps,      0, MENU_NONE },
    { ITT_LRFUNC2, "EXTRA TRANSLUCENCY",          M_ID_Translucency,    0, MENU_NONE },
    { ITT_LRFUNC1, "FAKE CONTRAST",               M_ID_FakeContrast,    0, MENU_NONE },
    { ITT_LRFUNC1, "SPRITE LIGHTING",             M_ID_SpriteLighting,  0, MENU_NONE },
    { ITT_LRFUNC1, "SPRITE SHADOWS",              M_ID_SpriteShadows,   0, MENU_NONE },
    { ITT_LRFUNC1, "PALETTE FADING EFFECT",       M_ID_SmoothPalette,   0, MENU_NONE },
    { ITT_LRFUNC1, "LIQUIDS ANIMATION",           M_ID_SwirlingLiquids, 0, MENU_NONE },
    { ITT_LRFUNC1, "INVULNERABILITY AFFECTS SKY", M_ID_InvulSky,        0, MENU_NONE },
    { ITT_LRFUNC1, "SKY DRAWING MODE",            M_ID_LinearSky,       0, MENU_NONE },
    { ITT_LRFUNC1, "RANDOMLY MIRRORED CORPSES",   M_ID_FlipCorpses,     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                          NULL,                 0, MENU_NONE },
    { ITT_LRFUNC2, "SHAPE",                       M_ID_Crosshair,       0, MENU_NONE },
    { ITT_LRFUNC2, "INDICATION",                  M_ID_CrosshairColor,  0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */        M_ScrollGameplay,     0, MENU_NONE },
};

static Menu_t ID_Def_Gameplay_1 = {
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    M_Draw_ID_Gameplay_1,
    ITEMCOUNT(ID_Menu_Gameplay_1), ID_Menu_Gameplay_1,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Gameplay_1 (void)
{
    char str[32];
    Gameplay_Cur = (MenuType_t)MENU_ID_GAMEPLAY1;

    MN_DrTextACentered("VISUAL", 10, cr[CR_YELLOW]);

    // Brightmaps
    sprintf(str, vis_brightmaps == 1 ? "STANDARD" :
                 vis_brightmaps == 2 ? "FULL" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        vis_brightmaps ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_brightmaps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Translucency
    sprintf(str, vis_translucency == 1 ? "ADDITIVE" :
                 vis_translucency == 2 ? "BLENDING" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        vis_translucency ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_translucency ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Fake contrast
    sprintf(str, vis_fake_contrast ? "ORIGINAL" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        vis_fake_contrast ? cr[CR_DARKRED] : cr[CR_GREEN],
                            vis_fake_contrast ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(2));

    // Sprite lighting
    sprintf(str, vis_sprite_light ? "PER-COLUMN" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        vis_sprite_light ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_sprite_light ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    // Sprite shadows
    sprintf(str, vis_sprite_shadows ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        vis_sprite_shadows ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_sprite_shadows ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));

    // Palette fading effect
    sprintf(str, vis_smooth_palette ? "SMOOTH" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        vis_smooth_palette ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_smooth_palette ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Liquids animation
    sprintf(str, vis_swirling_liquids ? "IMPROVED" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        vis_swirling_liquids ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_swirling_liquids ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Invulnerability affects sky
    sprintf(str, vis_invul_sky ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        vis_invul_sky ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_invul_sky ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Sky drawing mode
    sprintf(str, vis_linear_sky == 1 ? "LINEAR" :
                 vis_linear_sky == 2 ? "CYLINDRICAL" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        vis_linear_sky ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_linear_sky ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Randomly mirrored corpses
    sprintf(str, vis_flip_corpses ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        vis_flip_corpses ? cr[CR_GREEN] : cr[CR_DARKRED],
                            vis_flip_corpses ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    MN_DrTextACentered("CROSSHAIR", 120, cr[CR_YELLOW]);

    // Crosshair shape
    sprintf(str, xhair_draw == 1 ? "CROSS 1" :
                 xhair_draw == 2 ? "CROSS 2" :
                 xhair_draw == 3 ? "X" :
                 xhair_draw == 4 ? "CIRCLE" :
                 xhair_draw == 5 ? "ANGLE" :
                 xhair_draw == 6 ? "TRIANGLE" :
                 xhair_draw == 7 ? "DOT" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        xhair_draw ? cr[CR_GREEN] : cr[CR_DARKRED],
                            xhair_draw ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // Crosshair indication
    sprintf(str, xhair_color == 1 ? "HEALTH" :
                 xhair_color == 2 ? "TARGET HIGHLIGHT" :
                 xhair_color == 3 ? "TARGET HIGHLIGHT+HEALTH" : "STATIC");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        xhair_color ? cr[CR_GREEN] : cr[CR_DARKRED],
                            xhair_color ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 150, 13, "1/4");
}

static void M_ID_Brightmaps (int choice)
{
    vis_brightmaps = M_INT_Slider(vis_brightmaps, 0, 2, choice, false);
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

static MenuItem_t ID_Menu_Gameplay_2[] = {
    { ITT_LRFUNC1, "FULL SCREEN LAYOUT",          M_ID_Layout,          0, MENU_NONE       },
    { ITT_LRFUNC1, "COLORED ELEMENTS",            M_ID_ColoredSBar,     0, MENU_NONE       },
    { ITT_LRFUNC2, "SHOW AMMO WIDGET",            M_ID_AmmoWidget,      0, MENU_NONE       },
    { ITT_LRFUNC1, "AMMO WIDGET TRANSLUCENCY",    M_ID_AmmoWidgetTranslucent, 0, MENU_NONE },
    { ITT_LRFUNC2, "AMMO WIDGET COLORING",        M_ID_AmmoWidgetColors,0, MENU_NONE       },
    { ITT_EMPTY,   NULL,                          NULL,                 0, MENU_NONE       },
    { ITT_LRFUNC1, "SFX ATTENUATION AXISES",      M_ID_ZAxisSfx,        0, MENU_NONE       },
    { ITT_EMPTY,   NULL,                          NULL,                 0, MENU_NONE       },
    { ITT_LRFUNC1, "CORPSES SLIDING FROM LEDGES", M_ID_Torque,          0, MENU_NONE       },
    { ITT_LRFUNC2, "WEAPON BOBBING",              M_ID_WeaponAlignment, 0, MENU_NONE       },
    { ITT_LRFUNC1, "IMITATE PLAYER'S BREATHING",  M_ID_Breathing,       0, MENU_NONE       },
    { ITT_EMPTY,   NULL,                          NULL,                 0, MENU_NONE       },
    { ITT_EMPTY,   NULL,                          NULL,                 0, MENU_NONE       },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */        M_ScrollGameplay,     0, MENU_NONE       },
};

static Menu_t ID_Def_Gameplay_2 = {
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    M_Draw_ID_Gameplay_2,
    ITEMCOUNT(ID_Menu_Gameplay_2), ID_Menu_Gameplay_2,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Gameplay_2 (void)
{
    char str[32];
    Gameplay_Cur = (MenuType_t)MENU_ID_GAMEPLAY2;

    MN_DrTextACentered("STATUS BAR", 10, cr[CR_YELLOW]);

    // Full screen layout
    sprintf(str, st_fullscreen_layout == 1 ? "REMASTER" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        st_fullscreen_layout ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_fullscreen_layout ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Colored elements
    sprintf(str, st_colored_stbar ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        st_colored_stbar ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_colored_stbar ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Ammo widget
    sprintf(str, st_ammo_widget == 1 ? "BRIEF" :
                 st_ammo_widget == 2 ? "FULL" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        st_ammo_widget ? cr[CR_GREEN] : cr[CR_DARKRED],
                            st_ammo_widget ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // Ammo widget translucency
    sprintf(str, st_ammo_widget_translucent ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        !st_ammo_widget ? cr[CR_DARKRED] :
                        st_ammo_widget_translucent ? cr[CR_GREEN] : cr[CR_DARKRED],
                            !st_ammo_widget ? cr[CR_RED_BRIGHT] :
                            st_ammo_widget_translucent ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    // Ammo widget colors
    sprintf(str, st_ammo_widget_colors == 1 ? "AMMO+WEAPONS" :
                 st_ammo_widget_colors == 2 ? "AMMO ONLY" :
                 st_ammo_widget_colors == 3 ? "WEAPONS ONLY" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        !st_ammo_widget ? cr[CR_DARKRED] :
                        st_ammo_widget_colors ? cr[CR_GREEN] : cr[CR_DARKRED],
                            !st_ammo_widget ? cr[CR_RED_BRIGHT] :
                            st_ammo_widget_colors ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                            LINE_ALPHA(4));

    MN_DrTextACentered("AUDIBLE", 70, cr[CR_YELLOW]);

    // Sfx attenuation axises
    sprintf(str, aud_z_axis_sfx ? "X/Y/Z" : "X/Y");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        aud_z_axis_sfx ? cr[CR_GREEN] : cr[CR_DARKRED],
                            aud_z_axis_sfx ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    MN_DrTextACentered("PHYSICAL", 90, cr[CR_YELLOW]);

    // Corpses sliding from ledges
    sprintf(str, phys_torque ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        phys_torque ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_torque ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Weapon bobbing
    sprintf(str, phys_weapon_alignment == 1 ? "BOBBING" :
                 phys_weapon_alignment == 2 ? "CENTERED" :
                 phys_weapon_alignment == 3 ? "IMPROVED" :
                 phys_weapon_alignment == 4 ? "IMPROVED BOBBING" :
                 phys_weapon_alignment == 5 ? "IMPROVED CENTERED" : "ORIGINAL");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        phys_weapon_alignment ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_weapon_alignment ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Imitate player's breathing
    sprintf(str, phys_breathing ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 120,
                        phys_breathing ? cr[CR_GREEN] : cr[CR_DARKRED],
                            phys_breathing ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 150, 13, "2/4");
}

static void M_ID_Layout (int choice)
{
    st_fullscreen_layout ^= 1;
}

static void M_ID_ColoredSBar (int choice)
{
    st_colored_stbar ^= 1;
}

static void M_ID_AmmoWidget (int choice)
{
    st_ammo_widget = M_INT_Slider(st_ammo_widget, 0, 2, choice, false);
}

static void M_ID_AmmoWidgetTranslucent (int choice)
{
    st_ammo_widget_translucent = M_INT_Slider(st_ammo_widget_translucent, 0, 1, choice, false);
}

static void M_ID_AmmoWidgetColors (int choice)
{
    st_ammo_widget_colors = M_INT_Slider(st_ammo_widget_colors, 0, 3, choice, false);
}

static void M_ID_ZAxisSfx (int choice)
{
    aud_z_axis_sfx ^= 1;
}

static void M_ID_Torque (int choice)
{
    phys_torque ^= 1;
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

static MenuItem_t ID_Menu_Gameplay_3[] = {
    { ITT_LRFUNC2, "DEFAULT SKILL LEVEL",          M_ID_DefaulSkill,     0, MENU_NONE },
    { ITT_LRFUNC2, "REPORT REVEALED SECRETS",      M_ID_RevealedSecrets, 0, MENU_NONE },
    { ITT_LRFUNC1, "FLIP LEVELS HORIZONTALLY",     M_ID_FlipLevels,      0, MENU_NONE },
    { ITT_LRFUNC2, "ON DEATH ACTION",              M_ID_OnDeathAction,   0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_LRFUNC2, "SHOW DEMO TIMER",              M_ID_DemoTimer,       0, MENU_NONE },
    { ITT_LRFUNC1, "TIMER DIRECTION",              M_ID_TimerDirection,  0, MENU_NONE },
    { ITT_LRFUNC1, "SHOW PROGRESS BAR",            M_ID_ProgressBar,     0, MENU_NONE },
    { ITT_LRFUNC1, "PLAY INTERNAL DEMOS",          M_ID_InternalDemos,   0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */         M_ScrollGameplay,     0, MENU_NONE },
};

static Menu_t ID_Def_Gameplay_3 = {
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    M_Draw_ID_Gameplay_3,
    ITEMCOUNT(ID_Menu_Gameplay_3), ID_Menu_Gameplay_3,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Gameplay_3 (void)
{
    char str[32];
    const char *const DefSkillName[5] = { "WET-NURSE", "YELLOWBELLIES", "BRINGEST", "SMITE-MEISTER", "BLACK PLAGUE" };

    Gameplay_Cur = (MenuType_t)MENU_ID_GAMEPLAY3;

    MN_DrTextACentered("GAMEPLAY", 10, cr[CR_YELLOW]);

    // Default skill level
    M_snprintf(str, sizeof(str), "%s", DefSkillName[gp_default_skill]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        gp_default_skill == 0 ? cr[CR_OLIVE] :
                        gp_default_skill == 1 ? cr[CR_DARKGREEN] :
                        gp_default_skill == 2 ? cr[CR_GREEN] :
                        gp_default_skill == 3 ? cr[CR_YELLOW] :
                        gp_default_skill == 4 ? cr[CR_ORANGE_HR] : cr[CR_RED],
                            gp_default_skill == 0 ? cr[CR_OLIVE_BRIGHT] :
                            gp_default_skill == 1 ? cr[CR_DARKGREEN_BRIGHT] :
                            gp_default_skill == 2 ? cr[CR_GREEN_BRIGHT] :
                            gp_default_skill == 3 ? cr[CR_YELLOW_BRIGHT] :
                            gp_default_skill == 4 ? cr[CR_ORANGE_HR_BRIGHT] : cr[CR_RED_BRIGHT],    
                                LINE_ALPHA(0));

    // Report revealed secrets
    sprintf(str, gp_revealed_secrets == 1 ? "TOP" :
                 gp_revealed_secrets == 2 ? "CENTERED" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        gp_revealed_secrets ? cr[CR_GREEN] : cr[CR_DARKRED],
                            gp_revealed_secrets ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Flip levels horizontally
    sprintf(str, gp_flip_levels ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        gp_flip_levels ? cr[CR_GREEN] : cr[CR_DARKRED],
                            gp_flip_levels ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // On death action
    sprintf(str, gp_death_use_action == 1 ? "LAST SAVE" :
                 gp_death_use_action == 2 ? "NOTHING" : "DEFAULT");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        gp_death_use_action ? cr[CR_GREEN] : cr[CR_DARKRED],
                            gp_death_use_action ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(3));

    MN_DrTextACentered("DEMOS", 60, cr[CR_YELLOW]);

    // Show Demo timer
    sprintf(str, demo_timer == 1 ? "PLAYBACK" : 
                 demo_timer == 2 ? "RECORDING" : 
                 demo_timer == 3 ? "ALWAYS" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        demo_timer ? cr[CR_GREEN] : cr[CR_DARKRED],
                            demo_timer ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(5));

    // Timer direction
    sprintf(str, demo_timerdir ? "BACKWARD" : "FORWARD");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        demo_timer ? cr[CR_GREEN] : cr[CR_DARKRED],
                            demo_timer ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Show progress bar
    sprintf(str, demo_bar ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        demo_bar ? cr[CR_GREEN] : cr[CR_DARKRED],
                            demo_bar ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Play internal demos
    sprintf(str, demo_internal ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        demo_internal ? cr[CR_DARKRED] : cr[CR_GREEN],
                            demo_internal ?  cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT],
                                LINE_ALPHA(8));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 150, 13, "3/4");
}

static void M_ID_DefaulSkill (int choice)
{
    gp_default_skill = M_INT_Slider(gp_default_skill, 0, 4, choice, false);
    SkillMenu.oldItPos = gp_default_skill;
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
}

static void M_ID_OnDeathAction (int choice)
{
    gp_death_use_action = M_INT_Slider(gp_death_use_action, 0, 2, choice, false);
}

static void M_ID_DemoTimer (int choice)
{
    demo_timer = M_INT_Slider(demo_timer, 0, 3, choice, false);
}

static void M_ID_ProgressBar (int choice)
{
    demo_bar ^= 1;
}

static void M_ID_InternalDemos (int choice)
{
    demo_internal ^= 1;
}

static void M_ID_TimerDirection (int choice)
{
    demo_timerdir ^= 1;
}

// -----------------------------------------------------------------------------
// Gameplay features 4
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Gameplay_4[] = {
    { ITT_LRFUNC1, "WAND START GAME MODE",         M_ID_PistolStart,     0, MENU_NONE },
    { ITT_LRFUNC1, "IMPROVED HIT DETECTION",       M_ID_BlockmapFix,     0, MENU_NONE },
    { ITT_LRFUNC1, "AUTOMATIC STRAFE 50",          M_ID_AutomaticSR50,   0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                           NULL,                 0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */         M_ScrollGameplay,     0, MENU_NONE },
};

static Menu_t ID_Def_Gameplay_4 = {
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    M_Draw_ID_Gameplay_4,
    ITEMCOUNT(ID_Menu_Gameplay_4), ID_Menu_Gameplay_4,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Gameplay_4 (void)
{
    char str[32];

    Gameplay_Cur = (MenuType_t)MENU_ID_GAMEPLAY4;

    MN_DrTextACentered("COMPATIBILITY-BREAKING", 10, cr[CR_YELLOW]);

    // Wand start game mode
    sprintf(str, compat_pistol_start ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        compat_pistol_start ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_pistol_start ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Improved hit detection
    sprintf(str, compat_blockmap_fix ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        compat_blockmap_fix ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_blockmap_fix ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Automatic strafe 50
    sprintf(str, compat_auto_sr50 ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        compat_auto_sr50 ? cr[CR_GREEN] : cr[CR_DARKRED],
                            compat_auto_sr50 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(2));

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 150, 13, "4/4");
}

static void M_ID_PistolStart (int choice)
{
    compat_pistol_start ^= 1;
}

static void M_ID_BlockmapFix (int choice)
{
    compat_blockmap_fix ^= 1;
}

static void M_ID_AutomaticSR50 (int choice)
{
    compat_auto_sr50 ^= 1;
    G_SetSideMove();
}

static void M_ScrollGameplay (int choice)
{
    if (choice) // Scroll right
    {
             if (CurrentMenu == &ID_Def_Gameplay_1) { SetMenu(MENU_ID_GAMEPLAY2); }
        else if (CurrentMenu == &ID_Def_Gameplay_2) { SetMenu(MENU_ID_GAMEPLAY3); }
        else if (CurrentMenu == &ID_Def_Gameplay_3) { SetMenu(MENU_ID_GAMEPLAY4); }
        else if (CurrentMenu == &ID_Def_Gameplay_4) { SetMenu(MENU_ID_GAMEPLAY1); }
    }
    else
    {           // Scroll left
             if (CurrentMenu == &ID_Def_Gameplay_1) { SetMenu(MENU_ID_GAMEPLAY4); }
        else if (CurrentMenu == &ID_Def_Gameplay_2) { SetMenu(MENU_ID_GAMEPLAY1); }
        else if (CurrentMenu == &ID_Def_Gameplay_3) { SetMenu(MENU_ID_GAMEPLAY2); }
        else if (CurrentMenu == &ID_Def_Gameplay_4) { SetMenu(MENU_ID_GAMEPLAY3); }
        
    }
    CurrentItPos = 13;
}

// -----------------------------------------------------------------------------
// Miscellaneous settings
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Misc_1[] = {
    { ITT_LRFUNC1, "INVULNERABILITY EFFECT",    M_ID_Misc_A11yInvul,      0, MENU_NONE },
    { ITT_LRFUNC2, "PALETTE FLASH EFFECTS",     M_ID_Misc_A11yPalFlash,   0, MENU_NONE },
    { ITT_LRFUNC1, "MOVEMENT BOBBING",          M_ID_Misc_A11yMoveBob,    0, MENU_NONE },
    { ITT_LRFUNC1, "WEAPON BOBBING",            M_ID_Misc_A11yWeaponBob,  0, MENU_NONE },
    { ITT_LRFUNC2, "COLORBLIND FILTER",         M_ID_Misc_A11yColorblind, 0, MENU_NONE },
    { ITT_EMPTY,   NULL,                        NULL,                     0, MENU_NONE },
    { ITT_LRFUNC2, "AUTOLOAD WAD FILES",        M_ID_Misc_AutoloadWAD,    0, MENU_NONE },
    { ITT_LRFUNC2, "AUTOLOAD HHE FILES",        M_ID_Misc_AutoloadHHE,    0, MENU_NONE },
    { ITT_LRFUNC2, "ORGANIZE SAVE FILES",       M_ID_OrganizeSaves,       0, MENU_NONE },
    { ITT_LRFUNC2, "ORGANIZE SCREENSHOTS",      M_ID_OrganizeShots,       0, MENU_NONE },
    { ITT_EMPTY,   NULL,                        NULL,                     0, MENU_NONE },
    { ITT_LRFUNC2, "HIGHLIGHTING EFFECT",       M_ID_Misc_Hightlight,     0, MENU_NONE },
    { ITT_LRFUNC1, "ESC KEY BEHAVIOUR",         M_ID_Misc_MenuEscKey,     0, MENU_NONE },
    { ITT_LRFUNC1, "CAP FRAMERATE IN THE MENU", M_ID_Misc_MenuCapFps,     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                        NULL,                     0, MENU_NONE },

    { ITT_LRFUNC2, "", /* SCROLLS PAGES */      M_ScrollMisc,             0, MENU_NONE },
};

static Menu_t ID_Def_Misc_1 = {
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    M_Draw_ID_Misc_1,
    ITEMCOUNT(ID_Menu_Misc_1), ID_Menu_Misc_1,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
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
    Misc_Cur = (MenuType_t)MENU_ID_MISC1;

    MN_DrTextACentered("ACCESSIBILITY", 10, cr[CR_YELLOW]);

    // Invulnerability effect
    sprintf(str, a11y_invul ? "GRAYSCALE" : "DEFAULT");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        a11y_invul ? cr[CR_GREEN] : cr[CR_DARKRED],
                            a11y_invul ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Palette flash effects
    sprintf(str, a11y_pal_flash == 1 ? "HALVED" :
                 a11y_pal_flash == 2 ? "QUARTERED" :
                 a11y_pal_flash == 3 ? "OFF" : "DEFAULT");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 30,
                        a11y_pal_flash == 1 ? cr[CR_YELLOW] :
                        a11y_pal_flash == 2 ? cr[CR_ORANGE_HR] :
                        a11y_pal_flash == 3 ? cr[CR_RED] : cr[CR_DARKRED],
                            a11y_pal_flash == 1 ? cr[CR_YELLOW_BRIGHT] :
                            a11y_pal_flash == 2 ? cr[CR_ORANGE_HR_BRIGHT] :
                            a11y_pal_flash == 3 ? cr[CR_RED_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(1));

    // Movement bobbing
    sprintf(str, "%s", bobpercent[a11y_move_bob]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 40,
                        a11y_move_bob == 20 ? cr[CR_DARKRED] :
                        a11y_move_bob ==  0 ? cr[CR_RED] : cr[CR_YELLOW],
                            a11y_move_bob == 20 ? cr[CR_RED_BRIGHT] :
                            a11y_move_bob ==  0 ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(2));

    // Weapon bobbing
    sprintf(str, "%s", bobpercent[a11y_weapon_bob]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 50,
                        a11y_weapon_bob == 20 ? cr[CR_DARKRED] :
                        a11y_weapon_bob ==  0 ? cr[CR_RED] : cr[CR_YELLOW],
                            a11y_weapon_bob == 20 ? cr[CR_RED_BRIGHT] :
                            a11y_weapon_bob ==  0 ? cr[CR_RED_BRIGHT] : cr[CR_YELLOW_BRIGHT],
                                LINE_ALPHA(3));

    // Colorblind filter
    sprintf(str, "%s", colorblind_name[a11y_colorblind]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 60,
                        a11y_colorblind ? cr[CR_GREEN] : cr[CR_DARKRED],
                            a11y_colorblind ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(4));

    MN_DrTextACentered("FILES AND FOLDERS", 70, cr[CR_YELLOW]);

    // Autoload WAD files
    sprintf(str, autoload_wad == 1 ? "IWAD ONLY" :
                 autoload_wad == 2 ? "IWAD AND PWAD" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 80,
                        autoload_wad == 1 ? cr[CR_YELLOW] :
                        autoload_wad == 2 ? cr[CR_GREEN] : cr[CR_DARKRED],
                            autoload_wad == 1 ? cr[CR_YELLOW_BRIGHT] :
                            autoload_wad == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(6));

    // Autoload DEH patches
    sprintf(str, autoload_hhe == 1 ? "IWAD ONLY" :
                 autoload_hhe == 2 ? "IWAD AND PWAD" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 90,
                        autoload_hhe == 1 ? cr[CR_YELLOW] :
                        autoload_hhe == 2 ? cr[CR_GREEN] : cr[CR_DARKRED],
                            autoload_hhe == 1 ? cr[CR_YELLOW_BRIGHT] :
                            autoload_hhe == 2 ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(7));

    // Organize save files
    sprintf(str, organize_savefiles ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        organize_savefiles ? cr[CR_GREEN] : cr[CR_DARKRED],
                            organize_savefiles ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Organize save files
    sprintf(str, organize_screenshots ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        organize_screenshots ? cr[CR_GREEN] : cr[CR_DARKRED],
                            organize_screenshots ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    MN_DrTextACentered("MENU SETTINGS", 120, cr[CR_YELLOW]);

    // Highlighting effect
    sprintf(str, menu_highlight == 1 ? "ANIMATED" :
                 menu_highlight == 2 ? "STATIC" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        menu_highlight == 1 ? cr[CR_GREEN] :
                        menu_highlight == 2 ? cr[CR_YELLOW] : cr[CR_DARKRED],
                            menu_highlight == 1 ? cr[CR_GREEN_BRIGHT] :
                            menu_highlight == 2 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(11));

    // ESC key behaviour
    sprintf(str, menu_esc_key ? "GO BACK" : "CLOSE MENU");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        menu_esc_key ? cr[CR_GREEN] : cr[CR_DARKRED],
                            menu_esc_key ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Cap framerate in the menu
    sprintf(str, menu_cap_fps ? "ON" : "OFF" );
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                        menu_cap_fps ? cr[CR_GREEN] : cr[CR_DARKRED],
                            menu_cap_fps ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // [PN] Added explanations for colorblind filters
    if (CurrentItPos == 4)
    {
        const char *colorblind_hint[] = {
            "","RED-BLIND","RED-WEAK","GREEN-BLIND","GREEN-WEAK",
            "BLUE-BLIND","BLUE-WEAK","MONOCHROMACY","BLUE CONE MONOCHROMACY"
        };

        MN_DrTextACentered(colorblind_hint[a11y_colorblind], 160, cr[CR_LIGHTGRAY_DARK]);
    }

    // [PN] Added explanations for autoload variables
    if (CurrentItPos == 6 || CurrentItPos == 7)
    {
        const char *off = "AUTOLOAD IS DISABLED";
        const char *first_line = "AUTOLOAD AND FOLDER CREATION";
        const char *second_line1 = "ONLY ALLOWED FOR IWAD FILES";
        const char *second_line2 = "ALLOWED FOR BOTH IWAD AND PWAD FILES";
        const int   autoload_option = (CurrentItPos == 6) ? autoload_wad : autoload_hhe;

        switch (autoload_option)
        {
            case 1:
                MN_DrTextACentered(first_line, 160, cr[CR_LIGHTGRAY_DARK]);
                MN_DrTextACentered(second_line1, 170, cr[CR_LIGHTGRAY_DARK]);
                break;

            case 2:
                MN_DrTextACentered(first_line, 160, cr[CR_LIGHTGRAY_DARK]);
                MN_DrTextACentered(second_line2, 170, cr[CR_LIGHTGRAY_DARK]);
                break;

            default:
                MN_DrTextACentered(off, 160, cr[CR_LIGHTGRAY_DARK]);
                break;            
        }
    }
    else
    if (CurrentItPos == 8 || CurrentItPos == 9)
    {
        const boolean shots = (CurrentItPos == 9);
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

        MN_DrTextACentered(first_line, 160, cr[CR_LIGHTGRAY_DARK]);
        MN_DrTextACentered(second_line, 170, cr[CR_LIGHTGRAY_DARK]);
    }
    else
    {
        // < Scroll pages >
        M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 170, 15, "1/2");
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
    I_SetPalette (sb_palette);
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
    SB_ForceRedraw();
    I_SetColorPanes(false);
    I_SetPalette(sb_palette);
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

static void M_ID_Misc_AutoloadHHE (int choice)
{
    autoload_hhe = M_INT_Slider(autoload_hhe, 0, 2, choice, false);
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

#if defined(_WIN32) && !defined(_WIN32_WCE)
static void M_ID_Misc_Launcher (int choice)
{
    show_startup_launcher ^= 1;
}
#endif

static MenuItem_t ID_Menu_Misc_2[] = {
    { ITT_LRFUNC1, "ENABLE REWIND",               M_ID_Misc_RewindEnable,   0, MENU_NONE },
    { ITT_INPT,    "REWIND INTERWAL (S)",         M_ID_Misc_RewindInterwal, 0, MENU_NONE, 0, &M_ID_Misc_RewindInterwal_Input },
    { ITT_INPT,    "REWIND DEPTH (KEY FRAMES)",   M_ID_Misc_RewindDepth,    0, MENU_NONE, 0, &M_ID_Misc_RewindDepth_Input },
    { ITT_INPT,    "FULL KEY FRAME TIMEOUT (MS)", M_ID_Misc_RewindTimeout,  0, MENU_NONE, 0, &M_ID_Misc_RewindTimeout_Input },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_LRFUNC1, "SCREENSHOT FORMAT",           M_ID_Misc_ShotFormat,     0, MENU_NONE },
    { ITT_INPT,    "", /* Dynamic string */       M_ID_Misc_ShotSetup,      0, MENU_NONE, 0, &M_ID_Misc_ShotSetup_PNG_Input },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
#if defined(_WIN32) && !defined(_WIN32_WCE)
    { ITT_LRFUNC1, "SHOW LAUNCHER AT STARTUP",    M_ID_Misc_Launcher,       0, MENU_NONE },
#else
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
#endif
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_EMPTY,   NULL,                          NULL,                     0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLLS PAGES */        M_ScrollMisc,             0, MENU_NONE },
};

static Menu_t ID_Def_Misc_2 = {
    ID_MENU_LEFTOFFSET_BIG, ID_MENU_TOPOFFSET,
    M_Draw_ID_Misc_2,
    ITEMCOUNT(ID_Menu_Misc_2), ID_Menu_Misc_2,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Misc_2 (void)
{
    char str[32];

    Misc_Cur = (MenuType_t)MENU_ID_MISC2;

    MN_DrTextACentered("REWIND", 10, cr[CR_YELLOW]);

    // Enable rewind
    sprintf(str, rewind_enable ? "ON" : "OFF");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        rewind_enable ? cr[CR_GREEN] : cr[CR_DARKRED],
                            rewind_enable ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Rewind interwal (s)
    sprintf(str, "%d", rewind_interval);
    M_DrawNumericItem(1, 30, str,
                       !rewind_enable ? cr[CR_DARKRED] :
                        rewind_interval == 600 ? cr[CR_YELLOW] : cr[CR_GREEN],
                           !rewind_enable ? cr[CR_RED_BRIGHT] : 
                            rewind_interval == 600 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Rewind depth (key frames)
    sprintf(str, "%d", rewind_depth);
    M_DrawNumericItem(2, 40, str,
                       !rewind_enable ? cr[CR_DARKRED] :
                        rewind_depth == 600 ? cr[CR_YELLOW] : cr[CR_GREEN],
                           !rewind_enable ? cr[CR_RED_BRIGHT] :
                            rewind_depth == 600 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    // Full keyframe timeout (ms)
    sprintf(str, rewind_timeout == 0 ? "NO LIMIT" : "%d", rewind_timeout);
    M_DrawNumericItem(3, 50, str,
                       !rewind_enable ? cr[CR_DARKRED] :
                        rewind_timeout == 25 ? cr[CR_YELLOW] : cr[CR_GREEN],
                           !rewind_enable ? cr[CR_RED_BRIGHT] :
                            rewind_timeout == 25 ? cr[CR_YELLOW_BRIGHT] : cr[CR_GREEN_BRIGHT]);

    MN_DrTextACentered("SCREENSHOTS", 60, cr[CR_YELLOW]);

    // Screenshot format
    sprintf(str, !strcmp(screenshots_format, "png") ? "PNG" : "JPEG");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 70,
                        cr[CR_GREEN], cr[CR_GREEN_BRIGHT], LINE_ALPHA(5));

    // Dynamic string: compression level for PNG, quality for JPG
    const char *const label = !strcmp(screenshots_format, "png") ? "COMPRESSION LEVEL" : "QUALITY LEVEL";
    int value = !strcmp(screenshots_format, "png") ? screenshots_png_compression : screenshots_jpg_quality;

    MN_DrTextAGlow(label, ID_MENU_LEFTOFFSET_BIG, 80,
                        cr[CR_MENU_DARK2], cr[CR_MENU_BRIGHT2], LINE_ALPHA(6));

    M_snprintf(str, 4, "%d", value);
    M_DrawNumericItem(6, 80, str,
                        cr[CR_GREEN], cr[CR_GREEN_BRIGHT]);

    // Dynamic hints for screenshot settings.
    if (CurrentItPos == 5)
    {
        MN_DrTextACentered("\"PNG\" PROVIDES LOSSLESS QUALITY,", 110, cr[CR_LIGHTGRAY_DARK]);
        MN_DrTextACentered("\"JPEG\" OFFERS FASTER SAVING",      120, cr[CR_LIGHTGRAY_DARK]);
    }
    if (CurrentItPos == 6)
    {
        if (!strcmp(screenshots_format, "png"))
        {
            MN_DrTextACentered("HIGHER = SLOWER SAVE, SMALLER FILE", 110, cr[CR_LIGHTGRAY_DARK]);
            MN_DrTextACentered("LOWER = FASTER SAVE, LARGER FILE",   120, cr[CR_LIGHTGRAY_DARK]);
            MN_DrTextACentered("DEFAULT LEVEL IS 6",                 130, cr[CR_LIGHTGRAY_DARK]);
        }
        else
        {
            MN_DrTextACentered("HIGHER = BETTER QUALITY, LARGER FILE", 110, cr[CR_LIGHTGRAY_DARK]);
            MN_DrTextACentered("LOWER = WORSE QUALITY, SMALLER FILE",  120, cr[CR_LIGHTGRAY_DARK]);
            MN_DrTextACentered("DEFAULT LEVEL IS 90",                  130, cr[CR_LIGHTGRAY_DARK]);
        }
    }

#if defined(_WIN32) && !defined(_WIN32_WCE)
    MN_DrTextACentered("LAUNCHER", 90, cr[CR_YELLOW]);

    // Cap framerate in the menu
    sprintf(str, show_startup_launcher ? "ON" : "OFF" );
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        show_startup_launcher ? cr[CR_GREEN] : cr[CR_DARKRED],
                            show_startup_launcher ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));
#endif

    // < Scroll pages >
    M_DrawScrollPages(ID_MENU_LEFTOFFSET_BIG, 170, 15, "2/2");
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
    const MenuInput_t *const input = !strcmp(screenshots_format, "png")
        ? &M_ID_Misc_ShotSetup_PNG_Input
        : &M_ID_Misc_ShotSetup_JPG_Input;

    for (int i = 0 ; i < ITEMCOUNT(ID_Menu_Misc_2) ; i++)
    {
        if (ID_Menu_Misc_2[i].func == M_ID_Misc_ShotSetup)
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

static void M_ScrollMisc (int choice)
{
         if (CurrentMenu == &ID_Def_Misc_1) { SetMenu(MENU_ID_MISC2); }
    else if (CurrentMenu == &ID_Def_Misc_2) { SetMenu(MENU_ID_MISC1); }

    CurrentItPos = 15;
}

// -----------------------------------------------------------------------------
// Level select 1
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Level_1[] = {
    { ITT_LRFUNC2, "SKILL LEVEL",       M_ID_LevelSkill,      0, MENU_NONE },
    { ITT_INPT,    "EPISODE",           M_ID_LevelEpisode,    0, MENU_NONE, 0, &M_ID_LevelEpisode_Input },
    { ITT_INPT,    "MAP",               M_ID_LevelMap,        0, MENU_NONE, 0, &M_ID_LevelMap_Input },
    { ITT_EMPTY,   NULL,                NULL,                 0, MENU_NONE },
    { ITT_INPT,    "HEALTH",            M_ID_LevelHealth,     0, MENU_NONE, 0, &M_ID_LevelHealth_Input },
    { ITT_INPT,    "ARMOR",             M_ID_LevelArmor,      0, MENU_NONE, 0, &M_ID_LevelArmor_Input },
    { ITT_INPT,    "ARMOR TYPE",        M_ID_LevelArmorType,  0, MENU_NONE, 0, &M_ID_LevelArmorType_Input },
    { ITT_EMPTY,   NULL,                NULL,                 0, MENU_NONE },
    { ITT_LRFUNC1, "GAUNTLETS",         M_ID_LevelGauntlets,  0, MENU_NONE },
    { ITT_LRFUNC1, "ETHEREAL CROSSBOW", M_ID_LevelCrossbow,   0, MENU_NONE },
    { ITT_LRFUNC1, "DRAGON CLAW",       M_ID_LevelDragonClaw, 0, MENU_NONE },
    { ITT_LRFUNC1, "HELLSTAFF",         M_ID_LevelHellStaff,  0, MENU_NONE },
    { ITT_LRFUNC1, "PHOENIX ROD",       M_ID_LevelPhoenixRod, 0, MENU_NONE },
    { ITT_LRFUNC1, "FIREMACE",          M_ID_LevelFireMace,   0, MENU_NONE },
    { ITT_EMPTY,   NULL,                NULL,                 0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLL PGS */ M_ScrollLevel,        0, MENU_NONE },
    { ITT_EFUNC,   "START GAME",        G_DoSelectiveGame,    0, MENU_NONE },
};

static Menu_t ID_Def_Level_1 = {
    ID_MENU_LEFTOFFSET_MID, ID_MENU_TOPOFFSET,
    M_Draw_ID_Level_1,
    ITEMCOUNT(ID_Menu_Level_1), ID_Menu_Level_1,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Level_1 (void)
{
    char str[32];
    const char *const DefSkillName[5] = { "WET-NURSE", "YELLOWBELLIES", "BRINGEST", "SMITE-MEISTER", "BLACK PLAGUE" };

    level_episode_enabled = (gamemode != shareware);

    M_FillBackground();

    MN_DrTextACentered("LEVEL SELECT", 10, cr[CR_YELLOW]);

    // Skill level
    sprintf(str, "%s", DefSkillName[level_select[0]]);
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        level_select[0] == 0 ? cr[CR_OLIVE] :
                        level_select[0] == 1 ? cr[CR_DARKGREEN] :
                        level_select[0] == 2 ? cr[CR_GREEN] :
                        level_select[0] == 3 ? cr[CR_YELLOW] :
                        level_select[0] == 4 ? cr[CR_ORANGE_HR] : cr[CR_RED],
                            level_select[0] == 0 ? cr[CR_OLIVE_BRIGHT] :
                            level_select[0] == 1 ? cr[CR_DARKGREEN_BRIGHT] :
                            level_select[0] == 2 ? cr[CR_GREEN_BRIGHT] :
                            level_select[0] == 3 ? cr[CR_YELLOW_BRIGHT] :
                            level_select[0] == 4 ? cr[CR_ORANGE_HR_BRIGHT] : cr[CR_RED_BRIGHT],    
                                LINE_ALPHA(0));

    // Episode
    sprintf(str, gamemode == shareware ? "1" : "%d", level_select[1]);
    M_DrawNumericItem(1, 30, str,
                        gamemode == shareware ? cr[CR_DARKRED] : cr[CR_LIGHTGRAY],
                            gamemode == shareware ? cr[CR_RED_BRIGHT] : cr[CR_LIGHTGRAY_BRIGHT]);

    // Map
    sprintf(str, "%d", level_select[2]);
    M_DrawNumericItem(2, 40, str,
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT]);

    MN_DrTextACentered("PLAYER", 50, cr[CR_YELLOW]);

    // Health
    sprintf(str, "%d", level_select[3]);
    M_DrawNumericItem(4, 60, str,
                        level_select[3] >=  67 ? cr[CR_GREEN] :
                        level_select[3] >=  34 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[3] >=  67 ? cr[CR_GREEN_BRIGHT] :
                            level_select[3] >=  34 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Armor
    sprintf(str, "%d", level_select[4]);
    M_DrawNumericItem(5, 70, str,
                        level_select[4] == 0 ? cr[CR_RED] :
                        level_select[5] == 1 ? cr[CR_LIGHTGRAY] : cr[CR_YELLOW],
                            level_select[4] == 0 ? cr[CR_RED_BRIGHT] :
                            level_select[5] == 1 ? cr[CR_LIGHTGRAY_BRIGHT] : cr[CR_YELLOW_BRIGHT]);

    // Armor type
    sprintf(str, "%d", level_select[5]);
    M_DrawNumericItem(6, 80, str,
                        level_select[5] == 1 ? cr[CR_LIGHTGRAY] : cr[CR_YELLOW],
                            level_select[5] == 1 ? cr[CR_LIGHTGRAY_BRIGHT] : cr[CR_YELLOW_BRIGHT]);

    MN_DrTextACentered("WEAPONS", 90, cr[CR_YELLOW]);

    // Gauntlets
    sprintf(str, level_select[6] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        level_select[6] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[6] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Ethereal Crossbow
    sprintf(str, level_select[7] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        level_select[7] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[7] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Dragon Claw
    sprintf(str, level_select[8] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 120,
                        level_select[8] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[8] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    // Hellstaff
    sprintf(str, gamemode == shareware ? "N/A" :
                 level_select[9] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 130,
                        gamemode == shareware ? cr[CR_DARKRED] :
                        level_select[9] ? cr[CR_GREEN] : cr[CR_RED],
                            gamemode == shareware ? cr[CR_RED_BRIGHT] :
                            level_select[9] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(11));

    // Phoenix Rod
    sprintf(str, gamemode == shareware ? "N/A" :
                 level_select[10] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        gamemode == shareware ? cr[CR_DARKRED] :
                        level_select[10] ? cr[CR_GREEN] : cr[CR_RED],
                            gamemode == shareware ? cr[CR_RED_BRIGHT] :
                            level_select[10] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(12));

    // Firemace
    sprintf(str, gamemode == shareware ? "N/A" :
                 level_select[11] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                        gamemode == shareware ? cr[CR_DARKRED] :
                        level_select[11] ? cr[CR_GREEN] : cr[CR_RED],
                            gamemode == shareware ? cr[CR_RED_BRIGHT] :
                            level_select[11] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],                        
                                LINE_ALPHA(13));

    // < Scroll pages >
    M_DrawScrollPages(CurrentMenu->x, 170, 15, "1/3");
}

static void M_ID_LevelSkill (int choice)
{
    level_select[0] = M_INT_Slider(level_select[0], 0, 4, choice, false);
}

static void M_ID_LevelEpisode (int choice)
{
    if (gamemode == shareware)
    {
        return;
    }

    const int max = gamemode == retail ? 5 : 3;

    if (choice == -1 && level_select[1] > max)
        level_select[1] = max;

    level_select[1] = M_INT_Slider(level_select[1], 1, max, choice, false);
}

static void M_ID_LevelMap (int choice)
{
    level_select[2] = M_INT_Slider(level_select[2], 1, 9, choice, false);
}

static void M_ID_LevelHealth (int choice)
{
    level_select[3] = M_INT_Slider(level_select[3], 1, 100, choice, false);
}

static void M_ID_LevelArmor (int choice)
{
    const int max = level_select[5] == 1 ? 100 : 200;

    if (choice == -1 && level_select[4] > max)
        level_select[4] = max;

    level_select[4] = M_INT_Slider(level_select[4], 0, max, choice, false);
}

static void M_ID_LevelArmorType (int choice)
{
    level_select[5] = M_INT_Slider(level_select[5], 1, 2, choice, false);

    // [JN] Silver Shield armor can't go above 100.
    if (level_select[5] == 1 && level_select[4] > 100)
    {
        level_select[4] = 100;
    }
}

static void M_ID_LevelGauntlets (int choice)
{
    level_select[6] ^= 1;
}

static void M_ID_LevelCrossbow (int choice)
{
    level_select[7] ^= 1;
}

static void M_ID_LevelDragonClaw (int choice)
{
    level_select[8] ^= 1;
}

static void M_ID_LevelHellStaff (int choice)
{
    if (gamemode == shareware)
    {
        return;
    }

    level_select[9] ^= 1;
}

static void M_ID_LevelPhoenixRod (int choice)
{
    if (gamemode == shareware)
    {
        return;
    }

    level_select[10] ^= 1;
}

static void M_ID_LevelFireMace (int choice)
{
    if (gamemode == shareware)
    {
        return;
    }
    
    level_select[11] ^= 1;
}

// -----------------------------------------------------------------------------
// Level select 2
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Level_2[] = {
    { ITT_LRFUNC1, "BAG OF HOLDING",  M_ID_LevelBag,     0, MENU_NONE },
    { ITT_INPT,    "WAND CRYSTALS",   M_ID_LevelAmmo_0,  0, MENU_NONE, 0, &M_ID_LevelAmmo_0_Input },
    { ITT_INPT,    "ETHEREAL ARROWS", M_ID_LevelAmmo_1,  0, MENU_NONE, 0, &M_ID_LevelAmmo_1_Input },
    { ITT_INPT,    "CLAW ORBS",       M_ID_LevelAmmo_2,  0, MENU_NONE, 0, &M_ID_LevelAmmo_2_Input },
    { ITT_INPT,    "HELLSTAFF RUNES", M_ID_LevelAmmo_3,  0, MENU_NONE, 0, &M_ID_LevelAmmo_3_Input },
    { ITT_INPT,    "FLAME ORBS",      M_ID_LevelAmmo_4,  0, MENU_NONE, 0, &M_ID_LevelAmmo_4_Input },
    { ITT_INPT,    "MACE SPHERES",    M_ID_LevelAmmo_5,  0, MENU_NONE, 0, &M_ID_LevelAmmo_5_Input },
    { ITT_EMPTY,   NULL,              NULL,              0, MENU_NONE },
    { ITT_LRFUNC1, "YELLOW KEY",      M_ID_LevelKey_0,   0, MENU_NONE },
    { ITT_LRFUNC1, "GREEN KEY",       M_ID_LevelKey_1,   0, MENU_NONE },
    { ITT_LRFUNC1, "BLUE KEY",        M_ID_LevelKey_2,   0, MENU_NONE },
    { ITT_EMPTY,   NULL,              NULL,              0, MENU_NONE },
    { ITT_LRFUNC1, "FAST MONSTERS",   M_ID_LevelFast,    0, MENU_NONE },
    { ITT_LRFUNC1, "RESPAWNING MONSTERS", M_ID_LevelRespawn, 0, MENU_NONE },
    { ITT_LRFUNC1, "CO-OP SPAWNS",    M_ID_LevelCoopSpawn, 0, MENU_NONE },
    { ITT_LRFUNC2, "",/* SCROLL PGS */M_ScrollLevel,     0, MENU_NONE },
    { ITT_EFUNC,   "START GAME",      G_DoSelectiveGame, 0, MENU_NONE },
};

static Menu_t ID_Def_Level_2 = {
    ID_MENU_LEFTOFFSET_MID, ID_MENU_TOPOFFSET,
    M_Draw_ID_Level_2,
    ITEMCOUNT(ID_Menu_Level_2), ID_Menu_Level_2,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Level_2 (void)
{
    char str[32];

    M_FillBackground();

    MN_DrTextACentered("AMMO", 10, cr[CR_YELLOW]);

    // Bag of Holding
    sprintf(str, level_select[12] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 20,
                        level_select[12] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[12] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(0));

    // Wand crystals
    sprintf(str, "%d", level_select[13]);
    M_DrawNumericItem(1, 30, str,
                        level_select[13] >= 50 ? cr[CR_GREEN] :
                        level_select[13] >= 25 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[13] >= 50 ? cr[CR_GREEN_BRIGHT] :
                            level_select[13] >= 25 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Ethereal arrows
    sprintf(str, "%d", level_select[14]);
    M_DrawNumericItem(2, 40, str,
                        level_select[14] >= 25 ? cr[CR_GREEN] :
                        level_select[14] >= 12 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[14] >= 25 ? cr[CR_GREEN_BRIGHT] :
                            level_select[14] >= 12 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Claw orbs
    sprintf(str, "%d", level_select[15]);
    M_DrawNumericItem(3, 50, str,
                        level_select[15] >= 100 ? cr[CR_GREEN] :
                        level_select[15] >=  50 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[15] >= 100 ? cr[CR_GREEN_BRIGHT] :
                            level_select[15] >=  50 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Hellstaff runes
    sprintf(str, "%d", level_select[16]);
    M_DrawNumericItem(4, 60, str,
                        level_select[16] >= 100 ? cr[CR_GREEN] :
                        level_select[16] >=  50 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[16] >= 100 ? cr[CR_GREEN_BRIGHT] :
                            level_select[16] >=  50 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Flame orbs
    sprintf(str, "%d", level_select[17]);
    M_DrawNumericItem(5, 70, str,
                        level_select[17] >= 10 ? cr[CR_GREEN] :
                        level_select[17] >=  5 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[17] >= 10 ? cr[CR_GREEN_BRIGHT] :
                            level_select[17] >=  5 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Mace spheres
    sprintf(str, "%d", level_select[18]);
    M_DrawNumericItem(6, 80, str,
                        level_select[18] >= 75 ? cr[CR_GREEN] :
                        level_select[18] >= 35 ? cr[CR_YELLOW] : cr[CR_RED],
                            level_select[18] >= 75 ? cr[CR_GREEN_BRIGHT] :
                            level_select[18] >= 35 ? cr[CR_YELLOW_BRIGHT] : cr[CR_RED_BRIGHT]);

    MN_DrTextACentered("KEYS", 90, cr[CR_YELLOW]);

    // Yellow key
    sprintf(str, level_select[19] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 100,
                        level_select[19] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[19] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(8));

    // Green key
    sprintf(str, level_select[20] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 110,
                        level_select[20] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[20] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(9));

    // Blue key
    sprintf(str, level_select[21] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 120,
                        level_select[21] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[21] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(10));

    MN_DrTextACentered("EXTRA", 130, cr[CR_YELLOW]);

    // Fast monsters
    sprintf(str, level_select[22] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 140,
                        level_select[22] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[22] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(12));

    // Respawning monsters
    sprintf(str, level_select[23] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 150,
                        level_select[23] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[23] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(13));

    // Co-op spawns
    sprintf(str, level_select[34] ? "YES" : "NO");
    MN_DrTextAGlow(str, M_ItemRightAlign(str), 160,
                        level_select[34] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[34] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT],
                                LINE_ALPHA(14));

    // < Scroll pages >
    M_DrawScrollPages(CurrentMenu->x, 170, 15, "2/3");
}

static void M_ID_LevelBag (int choice)
{
    level_select[12] ^= 1;

    if (!level_select[12])
    {
        if (level_select[13] > 100) // Wand crystals
            level_select[13] = 100;
        if (level_select[14] > 50)  // Ethereal arrows
            level_select[14] = 50;
        if (level_select[15] > 200) // Claw orbs
            level_select[15] = 200;
        if (level_select[16] > 200) // Hellstaff runes
            level_select[16] = 200;
        if (level_select[17] > 20)  // Flame orbs
            level_select[17] = 20;
        if (level_select[18] > 150) // Mace spheres
            level_select[18] = 150;
    }
}

static void M_ID_LevelAmmo_0 (int choice)
{
    const int max = level_select[12] ? 200 : 100;
    if (choice == -1 && level_select[13] > max)
        level_select[13] = max;
    level_select[13] = M_INT_Slider(level_select[13], 0, max, choice, false);
}

static void M_ID_LevelAmmo_1 (int choice)
{
    const int max = level_select[12] ? 100 : 50;
    if (choice == -1 && level_select[14] > max)
        level_select[14] = max;
    level_select[14] = M_INT_Slider(level_select[14], 0, max, choice, false);
}

static void M_ID_LevelAmmo_2 (int choice)
{
    const int max = level_select[12] ? 400 : 200;
    if (choice == -1 && level_select[15] > max)
        level_select[15] = max;
    level_select[15] = M_INT_Slider(level_select[15], 0, max, choice, false);
}

static void M_ID_LevelAmmo_3 (int choice)
{
    const int max = level_select[12] ? 400 : 200;
    if (choice == -1 && level_select[16] > max)
        level_select[16] = max;
    level_select[16] = M_INT_Slider(level_select[16], 0, max, choice, false);
}

static void M_ID_LevelAmmo_4 (int choice)
{
    const int max = level_select[12] ? 40 : 20;
    if (choice == -1 && level_select[17] > max)
        level_select[17] = max;
    level_select[17] = M_INT_Slider(level_select[17], 0, max, choice, false);
}

static void M_ID_LevelAmmo_5 (int choice)
{
    const int max = level_select[12] ? 300 : 150;
    if (choice == -1 && level_select[18] > max)
        level_select[18] = max;
    level_select[18] = M_INT_Slider(level_select[18], 0, max, choice, false);
}

static void M_ID_LevelKey_0 (int choice)
{
    level_select[19] ^= 1;
}

static void M_ID_LevelKey_1 (int choice)
{
    level_select[20] ^= 1;
}

static void M_ID_LevelKey_2 (int choice)
{
    level_select[21] ^= 1;
}

static void M_ID_LevelFast (int choice)
{
    level_select[22] ^= 1;
}

static void M_ID_LevelRespawn (int choice)
{
    level_select[23] ^= 1;
}

static void M_ID_LevelCoopSpawn (int choice)
{
    level_select[34] ^= 1;
}

// -----------------------------------------------------------------------------
// Level select 3
// -----------------------------------------------------------------------------

static MenuItem_t ID_Menu_Level_3[] = {
    { ITT_INPT,    "QUARTZ FLASK",          M_ID_LevelArti_0,  0, MENU_NONE, 0, &M_ID_LevelArti_0_Input },
    { ITT_INPT,    "MYSTIC URN",            M_ID_LevelArti_1,  0, MENU_NONE, 0, &M_ID_LevelArti_1_Input },
    { ITT_INPT,    "TIME BOMB",             M_ID_LevelArti_2,  0, MENU_NONE, 0, &M_ID_LevelArti_2_Input },
    { ITT_INPT,    "TOME OF POWER",         M_ID_LevelArti_3,  0, MENU_NONE, 0, &M_ID_LevelArti_3_Input },
    { ITT_INPT,    "RING OF INVINCIBILITY", M_ID_LevelArti_4,  0, MENU_NONE, 0, &M_ID_LevelArti_4_Input },
    { ITT_INPT,    "MORPH OVUM",            M_ID_LevelArti_5,  0, MENU_NONE, 0, &M_ID_LevelArti_5_Input },
    { ITT_INPT,    "CHAOS DEVICE",          M_ID_LevelArti_6,  0, MENU_NONE, 0, &M_ID_LevelArti_6_Input },
    { ITT_INPT,    "SHADOWSPHERE",          M_ID_LevelArti_7,  0, MENU_NONE, 0, &M_ID_LevelArti_7_Input },
    { ITT_INPT,    "WINGS OF WRATH",        M_ID_LevelArti_8,  0, MENU_NONE, 0, &M_ID_LevelArti_8_Input },
    { ITT_INPT,    "TORCH",                 M_ID_LevelArti_9,  0, MENU_NONE, 0, &M_ID_LevelArti_9_Input },
    { ITT_EMPTY,  NULL,                    NULL,              0, MENU_NONE },
    { ITT_EMPTY,  NULL,                    NULL,              0, MENU_NONE },
    { ITT_EMPTY,  NULL,                    NULL,              0, MENU_NONE },
    { ITT_EMPTY,  NULL,                    NULL,              0, MENU_NONE },
    { ITT_EMPTY,  NULL,                    NULL,              0, MENU_NONE },
    { ITT_LRFUNC2, "", /* SCROLL PGS */    M_ScrollLevel,     0, MENU_NONE },
    { ITT_EFUNC,  "START GAME",            G_DoSelectiveGame, 0, MENU_NONE },
};

static Menu_t ID_Def_Level_3 = {
    ID_MENU_LEFTOFFSET_MID, ID_MENU_TOPOFFSET,
    M_Draw_ID_Level_3,
    ITEMCOUNT(ID_Menu_Level_3), ID_Menu_Level_3,
    0,
    SmallFont, false, true,
    MENU_ID_MAIN
};

static void M_Draw_ID_Level_3 (void)
{
    char str[32];

    M_FillBackground();

    MN_DrTextACentered("ARTIFACTS", 10, cr[CR_YELLOW]);

    // Quartz flask
    sprintf(str, "%d", level_select[24]);
    M_DrawNumericItem(0, 20, str,
                        level_select[24] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[24] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Mystic urn
    sprintf(str, "%d", level_select[25]);
    M_DrawNumericItem(1, 30, str,
                        level_select[25] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[25] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Time bomb
    sprintf(str, "%d", level_select[26]);
    M_DrawNumericItem(2, 40, str,
                        level_select[26] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[26] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Tome of power
    sprintf(str, "%d", level_select[27]);
    M_DrawNumericItem(3, 50, str,
                        level_select[27] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[27] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Ring of invincibility
    sprintf(str, "%d", level_select[28]);
    M_DrawNumericItem(4, 60, str,
                        level_select[28] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[28] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Morph ovum
    sprintf(str, "%d", level_select[29]);
    M_DrawNumericItem(5, 70, str,
                        level_select[29] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[29] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Chaos device
    sprintf(str, "%d", level_select[30]);
    M_DrawNumericItem(6, 80, str,
                        level_select[30] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[30] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Shadowsphere
    sprintf(str, "%d", level_select[31]);
    M_DrawNumericItem(7, 90, str,
                        level_select[31] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[31] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Wings of wrath
    sprintf(str, "%d", level_select[32]);
    M_DrawNumericItem(8, 100, str,
                        level_select[32] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[32] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // Torch
    sprintf(str, "%d", level_select[33]);
    M_DrawNumericItem(9, 110, str,
                        level_select[33] ? cr[CR_GREEN] : cr[CR_RED],
                            level_select[33] ? cr[CR_GREEN_BRIGHT] : cr[CR_RED_BRIGHT]);

    // < Scroll pages >
    M_DrawScrollPages(CurrentMenu->x, 170, 15, "3/3");
}

static void M_ID_LevelArti_0 (int choice)
{
    level_select[24] = M_INT_Slider(level_select[24], 0, 16, choice, false);
}

static void M_ID_LevelArti_1 (int choice)
{
    level_select[25] = M_INT_Slider(level_select[25], 0, 16, choice, false);
}

static void M_ID_LevelArti_2 (int choice)
{
    level_select[26] = M_INT_Slider(level_select[26], 0, 16, choice, false);
}

static void M_ID_LevelArti_3 (int choice)
{
    level_select[27] = M_INT_Slider(level_select[27], 0, 16, choice, false);
}

static void M_ID_LevelArti_4 (int choice)
{
    level_select[28] = M_INT_Slider(level_select[28], 0, 16, choice, false);
}

static void M_ID_LevelArti_5 (int choice)
{
    level_select[29] = M_INT_Slider(level_select[29], 0, 16, choice, false);
}

static void M_ID_LevelArti_6 (int choice)
{
    level_select[30] = M_INT_Slider(level_select[30], 0, 16, choice, false);
}

static void M_ID_LevelArti_7 (int choice)
{
    level_select[31] = M_INT_Slider(level_select[31], 0, 16, choice, false);
}

static void M_ID_LevelArti_8 (int choice)
{
    level_select[32] = M_INT_Slider(level_select[32], 0, 16, choice, false);
}

static void M_ID_LevelArti_9 (int choice)
{
    level_select[33] = M_INT_Slider(level_select[33], 0, 16, choice, false);
}

static void M_ScrollLevel (int choice)
{
    if (choice) // Scroll right
    {
             if (CurrentMenu == &ID_Def_Level_1) { SetMenu(MENU_ID_LEVEL2); }
        else if (CurrentMenu == &ID_Def_Level_2) { SetMenu(MENU_ID_LEVEL3); }
        else if (CurrentMenu == &ID_Def_Level_3) { SetMenu(MENU_ID_LEVEL1); }

    }
    else
    {           // Scroll left
             if (CurrentMenu == &ID_Def_Level_1) { SetMenu(MENU_ID_LEVEL3); }
        else if (CurrentMenu == &ID_Def_Level_2) { SetMenu(MENU_ID_LEVEL1); }
        else if (CurrentMenu == &ID_Def_Level_3) { SetMenu(MENU_ID_LEVEL2); }
        
    }
    CurrentItPos = 15;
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
    vid_graphical_startup = 0;
    vid_screenwipe_hr = 0;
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
    // Messages Settings
    msg_show = 1;
    msg_text_shadows = 0;
    msg_fade = 0;
    msg_local_time = 0;

    //
    // Sound options
    //

    snd_MaxVolume = 10;
    snd_MusicVolume = 10;
    snd_monosfx = 0;
    snd_pitchshift = 1;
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
    automap_smooth_hr = 1;
    automap_thick = 0;
    automap_square = 0;
    automap_textured_bg = 1;
    automap_scroll_bg = 1;
    automap_secrets = 0;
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
    st_ammo_widget = 0;
    st_ammo_widget_translucent = 0;
    st_ammo_widget_colors = 0;

    // Audible
    aud_z_axis_sfx = 0;

    // Physical
    phys_torque = 0;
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
    compat_auto_sr50 = 0;
    G_SetSideMove();

    // Restart graphical systems
    I_ReInitGraphics(REINIT_FRAMEBUFFERS | REINIT_TEXTURES | REINIT_ASPECTRATIO);
    R_InitColormaps();
    R_InitLightTables();
    R_InitSkyMap();
    R_SetViewSize(dp_screen_size, dp_detail_level);
    R_ExecuteSetViewSize();
    P_SegLengths(true);
    P_InitPicAnims();
    I_ToggleVsync();
    I_SetPalette(sb_palette);
    R_FillBackScreen();
    AM_initOverlayMode();
    AM_LevelInit(true);
    if (automapactive)
    {
        AM_Start();
    }
    if (vid_fullscreen)
    {
        I_UpdateExclusiveFullScreen();
    }

    // Restart audio systems (sort of...)
    S_SetMaxVolume();
    S_SetMusicVolume();
}

static void M_ID_ApplyReset (void)
{
    post_rendering_hook = M_ID_ApplyResetHook;
}

static void M_ID_SettingReset (int choice)
{
    MenuActive = false;
    askforquit = true;
    typeofask = 8;      // [JN] Settings reset

    if (!netgame && !demoplayback)
    {
        paused = true;
    }
}

static Menu_t *Menus[] = {
    &MainMenu,
    &EpisodeMenu,
    &SkillMenu,
    &OptionsMenu,
    &Options2Menu,
    &FilesMenu,
    &LoadMenu,
    &SaveMenu,
    // [JN] ID menu items
    &ID_Def_Main,
    &ID_Def_Video_1,
    &ID_Def_Video_2,
    &ID_Def_Display,
    &ID_Def_Sound,
    &ID_Def_Controls,
    &ID_Def_Keybinds_1,
    &ID_Def_Keybinds_2,
    &ID_Def_Keybinds_3,
    &ID_Def_Keybinds_4,
    &ID_Def_Keybinds_5,
    &ID_Def_Keybinds_6,
    &ID_Def_Keybinds_7,
    &ID_Def_Keybinds_8,
    &ID_Def_GamepadSettings_1,
    &ID_Def_GamepadSettings_2,
    &ID_Def_Widgets,
    &ID_Def_Automap,
    &ID_Def_Gameplay_1,
    &ID_Def_Gameplay_2,
    &ID_Def_Gameplay_3,
    &ID_Def_Gameplay_4,
    &ID_Def_Misc_1,
    &ID_Def_Misc_2,
    &ID_Def_Level_1,
    &ID_Def_Level_2,
    &ID_Def_Level_3,
};

//---------------------------------------------------------------------------
//
// PROC MN_Init
//
//---------------------------------------------------------------------------

void MN_Init(void)
{
    InitFonts();
    // [JN] Initialize to prevent crashing on pressing "back".
    CurrentMenu = &MainMenu;
    MenuActive = false;
    SkullBaseLump = W_GetNumForName(DEH_String("M_SKL00"));

    // [PN] Initialize numeric input functions.
    M_StopNumericInput();
    M_ID_Misc_ShotSetup_SyncInput();

    if (gamemode == retail)
    {                           // Add episodes 4 and 5 to the menu
        EpisodeMenu.itemCount = 5;
        EpisodeMenu.y -= ITEM_HEIGHT;
    }

    // [crispy] apply default difficulty
    SkillMenu.oldItPos = gp_default_skill;
    
    // [JN] Apply default first page of Keybinds, Gameplay and Gamepad menus.
    Keybinds_Cur = (MenuType_t)MENU_ID_KBDBINDS1;
    Gameplay_Cur = (MenuType_t)MENU_ID_GAMEPLAY1;
    Misc_Cur = (MenuType_t)MENU_ID_MISC1;
    GamepadBinds_Cur = (MenuType_t)MENU_ID_GAMEPADSETTINGS1;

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
    
    // [JN] Initialize cursor position with hidden, will be set on menu opening.
    CurrentItPos = -1;
}

//---------------------------------------------------------------------------
//
// PROC InitFonts
//
//---------------------------------------------------------------------------

static void InitFonts(void)
{
    FontABaseLump = W_GetNumForName(DEH_String("FONTA_S")) + 1;
    FontBBaseLump = W_GetNumForName(DEH_String("FONTB_S")) + 1;
}

// [crispy] Check if printable character is existing in FONTA/FONTB sets
// and do a replacement or case correction if needed.

enum {
    big_font, small_font
} fontsize_t;

static const char MN_CheckValidChar (char ascii_index, int have_cursor)
{
    if ((ascii_index > 'Z' + have_cursor && ascii_index < 'a') || ascii_index > 'z')
    {
        // Replace "\]^_`" and "{|}~" with spaces,
        // allow "[" (cursor symbol) only in small fonts.
        return ' ';
    }
    else if (ascii_index >= 'a' && ascii_index <= 'z')
    {
        // Force lowercase "a...z" characters to uppercase "A...Z".
        return ascii_index + 'A' - 'a';
    }
    else
    {
        // Valid char, do not modify it's ASCII index.
        return ascii_index;
    }
}

//---------------------------------------------------------------------------
//
// PROC MN_DrTextA
//
// Draw text using font A.
//
//---------------------------------------------------------------------------

void MN_DrTextA (const char *text, int x, int y, byte *table)
{
    char c;
    patch_t *p;

    dp_translation = table;

    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, small_font); // [crispy] check for valid characters

        if (c < 33)
        {
            x += 5;
        }
        else
        {
            p = W_CacheLumpNum(FontABaseLump + c - 33, PU_CACHE);
            V_DrawShadowedPatchOptional(x, y, 1, p);
            x += SHORT(p->width) - 1;
        }
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// MN_DrTextAFade
//  [PN] Write a string using FontA with custom alpha fade.
// -----------------------------------------------------------------------------

void MN_DrTextAFade (const char *text, int x, int y, byte *table, int alpha)
{
    if (alpha <= 0)
    {
        return;
    }

    char c;
    patch_t *p;

    dp_translation = table;

    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, small_font); // [crispy] check for valid characters

        if (c < 33)
        {
            x += 5;
        }
        else
        {
            p = W_CacheLumpNum(FontABaseLump + c - 33, PU_CACHE);
            if (alpha >= 255)
            {
                V_DrawShadowedPatchOptional(x, y, 1, p);
            }
            else
            {
                V_DrawShadowedPatchOptionalFade(x, y, 1, p, alpha);
            }                
            x += SHORT(p->width) - 1;
        }
    }

    dp_translation = NULL;
}

//---------------------------------------------------------------------------
//
// FUNC MN_TextAWidth
//
// Returns the pixel width of a string using font A.
//
//---------------------------------------------------------------------------

int MN_TextAWidth(const char *text)
{
    char c;
    int width;
    patch_t *p;

    width = 0;
    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, small_font); // [crispy] check for valid characters

        if (c < 33)
        {
            width += 5;
        }
        else
        {
            p = W_CacheLumpNum(FontABaseLump + c - 33, PU_CACHE);
            width += SHORT(p->width) - 1;
        }
    }
    return (width);
}

void MN_DrTextACentered (const char *text, int y, byte *table)
{
    char c;
    int cx;
    patch_t *p;

    cx = 160 - MN_TextAWidth(text) / 2;
    
    dp_translation = table;

    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, small_font); // [crispy] check for valid characters

        if (c < 33)
        {
            cx += 5;
        }
        else
        {
            p = W_CacheLumpNum(FontABaseLump + c - 33, PU_CACHE);
            V_DrawShadowedPatchOptional(cx, y, 1, p);
            cx += SHORT(p->width) - 1;
        }
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// MN_DrTextACenteredFade
// [PN] Write a centered string using the FontA with custom alpha fade.
// -----------------------------------------------------------------------------

void MN_DrTextACenteredFade (const char *string, int y, byte *table, int alpha)
{
    const int width = MN_TextAWidth(string);

    MN_DrTextAFade(string, 160 - width / 2, y, table, alpha);
}

//---------------------------------------------------------------------------
//
// PROC MN_DrTextB
//
// Draw text using font B.
//
//---------------------------------------------------------------------------

static void MN_DrTextB(const char *text, int x, int y, byte *table)
{
    char c;
    patch_t *p;

    dp_translation = table;

    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, big_font); // [crispy] check for valid characters

        if (c < 33)
        {
            x += 8;
        }
        else
        {
            p = W_CacheLumpNum(FontBBaseLump + c - 33, PU_CACHE);
            V_DrawShadowedPatchOptional(x, y, 1, p);
            x += SHORT(p->width) - 1;
        }
    }

    dp_translation = NULL;
}

//---------------------------------------------------------------------------
//
// FUNC MN_TextBWidth
//
// Returns the pixel width of a string using font B.
//
//---------------------------------------------------------------------------

int MN_TextBWidth(const char *text)
{
    char c;
    int width;
    patch_t *p;

    width = 0;
    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, big_font); // [crispy] check for valid characters

        if (c < 33)
        {
            width += 5;
        }
        else
        {
            p = W_CacheLumpNum(FontBBaseLump + c - 33, PU_CACHE);
            width += SHORT(p->width) - 1;
        }
    }
    return (width);
}

// -----------------------------------------------------------------------------
// MN_DrTextAGlow
// [JN] Write a centered string using the hu_font.
// -----------------------------------------------------------------------------

static void MN_DrTextAGlow (const char *text, int x, int y, byte *table1, byte *table2, int alpha)
{
    char c;
    patch_t *p;

    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, small_font); // [crispy] check for valid characters

        if (c < 33)
        {
            x += 5;
        }
        else
        {
            p = W_CacheLumpNum(FontABaseLump + c - 33, PU_CACHE);

            // Base patch
            dp_translation = table1;
            V_DrawShadowedPatchOptional(x, y, 1, p);

            // Glowing overlay
            dp_translation = table2;
            if (alpha == 255)
                V_DrawPatch(x, y, p);
            else if (alpha > 0)
                V_DrawFadePatch(x, y, p, alpha);

            x += SHORT(p->width) - 1;
        }
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// MN_DrTextBGlow
// [JN] 
// -----------------------------------------------------------------------------

static void MN_DrTextBGlow (const char *text, int x, int y, byte *table1, byte *table2, int alpha)
{
    char c;
    patch_t *p;

    while ((c = *text++) != 0)
    {
        c = MN_CheckValidChar(c, big_font); // [crispy] check for valid characters

        if (c < 33)
        {
            x += 8;
        }
        else
        {
            p = W_CacheLumpNum(FontBBaseLump + c - 33, PU_CACHE);

            // Base patch
            dp_translation = table1;
            V_DrawShadowedPatchOptional(x, y, 1, p);

            // Glowing overlay
            dp_translation = table2;
            if (alpha == 255)
                V_DrawPatch(x, y, p);
            else if (alpha > 0)
                V_DrawFadePatch(x, y, p, alpha);

            x += SHORT(p->width) - 1;
        }
    }

    dp_translation = NULL;
}

//---------------------------------------------------------------------------
//
// PROC MN_Ticker
//
//---------------------------------------------------------------------------

void MN_Ticker(void)
{
    if (MenuActive == false)
    {
        return;
    }
    MenuTime++;

    // [JN] Don't go any farther with effects while active info screens.
    if (InfoType)
    {
        return;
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
    for (int i = 0 ; i < CurrentMenu->itemCount ; i++)
    {
        if (menu_highlight == 1)
        {
            CurrentMenu->items[i].tics = (CurrentItPos == i) ? 5 :
                (CurrentMenu->items[i].tics > 0 ? CurrentMenu->items[i].tics - 1 : 0);
        }
        else
        if (menu_highlight == 2)
        {
            CurrentMenu->items[i].tics =
                (CurrentItPos == i) ? 5 : 0;
        }
        else
        {
            CurrentMenu->items[i].tics = 0;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ID_MenuMouseControl
//  [PN/JN] Set menu cursor position under the mouse cursor.
// -----------------------------------------------------------------------------

inline static void M_ID_MenuMouseControl (void)
{
    // Skip if mouse control disabled or binding capture is active
    if (!menu_mouse_allow || I_Input_IsCapturing())
        return;

    // Precompute scaled horizontal boundaries for the entire menu
    const int left = (CurrentMenu->x + WIDESCREENDELTA) * vid_resolution;
    const int right = (ORIGWIDTH + WIDESCREENDELTA - CurrentMenu->x) * vid_resolution;

    // Determine line height based on font type
    const int line_height = (CurrentMenu->FontType == SmallFont) ? ID_MENU_LINEHEIGHT_SMALL : ITEM_HEIGHT;
    const int slider_height = (CurrentMenu->FontType == SmallFont) ? 3 : 2;
    const int scaled_line_height = line_height * vid_resolution;
    const int base_y = CurrentMenu->y * vid_resolution;

    // Quick reject: mouse outside horizontal bounds or above menu
    if (menu_mouse_x < left || menu_mouse_x > right || menu_mouse_y < base_y)
    {
        CurrentItPos = -1;
        return;
    }

    // Approximate bottom boundary – if mouse is far below, reject early
    const int max_bottom_estimate = base_y + CurrentMenu->itemCount * scaled_line_height;
    if (menu_mouse_y > max_bottom_estimate)
    {
        CurrentItPos = -1;
        return;
    }

    // Reset selection; will be set if cursor is over an item
    CurrentItPos = -1;

    // Scan menu items from top to bottom
    for (int i = 0; i < CurrentMenu->itemCount; ++i)
    {
        // Skip empty items (ITT_EMPTY)
        if (CurrentMenu->items[i].type == ITT_EMPTY)
            continue;

        // Sliders occupy three lines, normal items one line
        const int mn_lines = (CurrentMenu->items[i].type == ITT_SLDR) ? slider_height : 1;
        const int mn_top = base_y + i * scaled_line_height;
        const int mn_bottom = mn_top + mn_lines * scaled_line_height;

        // If mouse is above current item, further items are even lower - stop scan
        if (menu_mouse_y < mn_top)
            break;

        // Check vertical overlap
        if (menu_mouse_y <= mn_bottom)
        {
            CurrentItPos = i;
            break; // Found the topmost item under cursor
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

    if (CurrentItPos < 0 || CurrentItPos >= CurrentMenu->itemCount)
        return;

    // Adjust slider boundaries to account for screen resolution and widescreen offset
    const int adj_x = (x + WIDESCREENDELTA) * vid_resolution;
    const int adj_y = y * vid_resolution;
    const int adj_width = width * vid_resolution;
    const int adj_height = ITEM_HEIGHT * vid_resolution;

    // Verify mouse is within slider boundaries and current item is actually a slider
    const MenuItem_t *const item = &CurrentMenu->items[CurrentItPos];
    if (menu_mouse_x < adj_x - 8 || menu_mouse_x > adj_x + adj_width + 8
    ||  menu_mouse_y < adj_y || menu_mouse_y > adj_y + adj_height
    ||  item->type != ITT_SLDR)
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
    item->func(-1);
    menu_mouse_allow_click = false;

    // Provide audio feedback only if the value actually changed
    if (value_changed)
        S_StartSound(NULL, sfx_keyup);
}

//---------------------------------------------------------------------------
//
// PROC MN_Drawer
//
//---------------------------------------------------------------------------

static const char *const QuitEndMsg[] = {
    "ARE YOU SURE YOU WANT TO QUIT?",
    "ARE YOU SURE YOU WANT TO END THE GAME?",
    "DO YOU WANT TO QUICKSAVE THE GAME NAMED",
    "DO YOU WANT TO QUICKLOAD THE GAME NAMED",
    "DO YOU WANT TO DELETE THE GAME NAMED",        // [crispy] typeofask 5 (delete a savegame)
    "RESET BINDINGS TO DEFAULT VALUES?",           // [PN] typeofask 6 (reset bindings)
    "",                                            // unused
    "",                                            // [JN] typeofask 8 (setting reset), full text in drawer below
    "",                                            // [PN] typeofask 9 (savegame WAD mismatch), full text in drawer below
    "",                                            // unused
};

void MN_Drawer(void)
{
    int i;
    int x;
    int y;
    MenuItem_t *item;
    const char *message;
    const char *selName;

    if (MenuActive || typeofask)
    {
        // Temporary unshade while changing certain settings.
        if (shade_wait < I_GetTime())
        {
            M_ShadeBackground();
        }
        // Always redraw status bar background.
        SB_ForceRedraw();
    }

    if (MenuActive == false)
    {
        // [JN] Disallow cursor if menu is not active.
        menu_mouse_allow = false;

        if (askforquit)
        {
            message = DEH_String(QuitEndMsg[typeofask - 1]);
            // [JN] Allow cursor while active type of asking.
            menu_mouse_allow = true;

            // [JN] Keep backgound filling while asking for 
            // reset and inform about Y or N pressing.
            if (typeofask == 6)
            {
                M_FillBackground();
                MN_DrTextACentered("PRESS Y OR N.", 100, NULL);
            }

            MN_DrTextA(message, 160 - MN_TextAWidth(message) / 2, 80, NULL);
            if (typeofask == 3)
            {
                MN_DrTextA(SlotText[quicksave - 1], 160 -
                           MN_TextAWidth(SlotText[quicksave - 1]) / 2, 90, NULL);
                MN_DrTextA(DEH_String("?"), 160 +
                           MN_TextAWidth(SlotText[quicksave - 1]) / 2, 90, NULL);
            }
            if (typeofask == 4)
            {
                MN_DrTextA(SlotText[quickload - 1], 160 -
                           MN_TextAWidth(SlotText[quickload - 1]) / 2, 90, NULL);
                MN_DrTextA(DEH_String("?"), 160 +
                           MN_TextAWidth(SlotText[quickload - 1]) / 2, 90, NULL);
            }
            if (typeofask == 5)
            {
                MN_DrTextA(SlotText[CurrentItPos], 160 -
                           MN_TextAWidth(SlotText[CurrentItPos]) / 2, 90, NULL);
                MN_DrTextA(DEH_String("?"), 160 +
                           MN_TextAWidth(SlotText[CurrentItPos]) / 2, 90, NULL);
            }
            if (typeofask == 8)
            {
                MN_DrTextACentered("GRAPHICAL, AUDIO AND GAMEPLAY SETTINGS", 70, NULL);
                MN_DrTextACentered("WILL BE RESET TO DEFAULT VALUES.", 80, NULL);
                MN_DrTextACentered("ARE YOU SURE WANT TO CONTINUE?", 100, NULL);
                MN_DrTextACentered("PRESS Y OR N.", 120, NULL);
            }
            if (typeofask == 9)
            {
                MN_DrTextACentered("THIS SAVEGAME REQUIRES THE FILE", 62, NULL);
                MN_DrTextACentered(force_load_required_wad, 72, NULL);
                MN_DrTextACentered("TO RESTORE", 82, NULL);
                MN_DrTextACentered(force_load_mapname, 92, NULL);

                if (force_load_available)
                {
                    MN_DrTextACentered("CONTINUE TO RESTORE FROM", 110, NULL);
                    MN_DrTextACentered(force_load_current_wad, 120, NULL);
                    MN_DrTextACentered("PRESS Y OR N.", 138, NULL);
                }
                else
                {
                    MN_DrTextACentered("MAP IS CURRENTLY NOT AVAILABLE!", 115, NULL);
                    MN_DrTextACentered("PRESS A KEY.", 138, NULL);
                }
            }
        }
        return;
    }
    else
    {
        if (InfoType)
        {
            MN_DrawInfo();
            return;
        }

        // [JN] Call the menu control routine for mouse input.
        // [PN] Not while typing: the selection must stay on the edited item.
        if (!numInputEnter)
        {
            I_PollMenuMouse();
            M_ID_MenuMouseControl();
        }

        if (CurrentMenu->drawFunc != NULL)
        {
            CurrentMenu->drawFunc();
        }
        x = CurrentMenu->x;
        y = CurrentMenu->y;
        item = CurrentMenu->items;
        for (i = 0; i < CurrentMenu->itemCount; i++)
        {
            if (item->type != ITT_EMPTY && item->text)
            {
                if (CurrentMenu->FontType == SmallFont)
                {
                    MN_DrTextAGlow(DEH_String(item->text), x, y, cr[CR_MENU_DARK2], cr[CR_MENU_BRIGHT2], LINE_ALPHA(i));
                }
                else
                if (CurrentMenu->FontType == BigFont)
                {
                    MN_DrTextBGlow(DEH_String(item->text), x, y, NULL, cr[CR_MENU_BRIGHT4], LINE_ALPHA(i));
                }
                // [JN] Else, don't draw file slot names (1, 2, 3, ...) in Save/Load menus.
            }
            y += CurrentMenu->FontType == SmallFont ? ID_MENU_LINEHEIGHT_SMALL : ITEM_HEIGHT;
            item++;
        }
        
        if (CurrentItPos != -1)
        {
            if (CurrentMenu->FontType == SmallFont)
            {
                y = CurrentMenu->y + (CurrentItPos * ID_MENU_LINEHEIGHT_SMALL);
                MN_DrTextAGlow("*", x - ID_MENU_CURSOR_OFFSET, y, cr[CR_MENU_DARK4], cr[CR_MENU_BRIGHT5],
                                    menu_highlight == 1 ? (cursor_tics * 17)           :  // Animated
                                    menu_highlight == 0 ? (MenuTime & 16 ?  50 : 150)  :  // Off
                                                          (MenuTime & 16 ? 100 : 200)) ;  // Static
            }
            else
            {
                y = CurrentMenu->y + (CurrentItPos * ITEM_HEIGHT) + SELECTOR_YOFFSET;
                selName = DEH_String(MenuTime & 16 ? "M_SLCTR1" : "M_SLCTR2");
                V_DrawShadowedPatchOptional(x + SELECTOR_XOFFSET, y, 1, W_CacheLumpName(selName, PU_CACHE));
            }
        }
    }

    // [JN] Always refresh statbar while menu is active.
    SB_ForceRedraw();
}

//---------------------------------------------------------------------------
//
// PROC DrawMainMenu
//
//---------------------------------------------------------------------------

static void DrawMainMenu(void)
{
    int frame;

    frame = (MenuTime / 3) % 18;
    V_DrawPatch(88, 0, W_CacheLumpName(DEH_String("M_HTIC"), PU_CACHE));
    V_DrawPatch(40, 10, W_CacheLumpNum(SkullBaseLump + (17 - frame),
                                       PU_CACHE));
    V_DrawPatch(232, 10, W_CacheLumpNum(SkullBaseLump + frame, PU_CACHE));
}

//---------------------------------------------------------------------------
//
// PROC DrawEpisodeMenu
//
//---------------------------------------------------------------------------

static void DrawEpisodeMenu(void)
{
}

//---------------------------------------------------------------------------
//
// PROC DrawSkillMenu
//
//---------------------------------------------------------------------------

static void DrawSkillMenu(void)
{
}

//---------------------------------------------------------------------------
//
// PROC DrawFilesMenu
//
//---------------------------------------------------------------------------

static void DrawFilesMenu(void)
{
// clear out the quicksave/quickload stuff
    quicksave = 0;
    quickload = 0;
}

// [PN] Read basic map/skill/time metadata from Heretic save header.
static boolean MN_ReadSaveMeta(FILE *fp, byte *skill, byte *episode,
                               byte *map, int *save_leveltime)
{
    const int save_version_size = 16;

    if (fp == NULL || skill == NULL || episode == NULL
     || map == NULL || save_leveltime == NULL)
    {
        return false;
    }

    if (fseek(fp, SAVESTRINGSIZE + save_version_size, SEEK_SET) != 0)
    {
        return false;
    }

    const int s = fgetc(fp);
    const int e = fgetc(fp);
    const int m = fgetc(fp);
    const int idmus = fgetc(fp);

    if (s == EOF || e == EOF || m == EOF || idmus == EOF)
    {
        return false;
    }

    if (fseek(fp, MAXPLAYERS + 4 + SAVEGAME_WADNAMESIZE, SEEK_CUR) != 0)
    {
        return false;
    }

    const int a = fgetc(fp);
    const int b = fgetc(fp);
    const int c = fgetc(fp);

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

// [PN] Format Heretic map identifier from save metadata.
static void MN_FormatSaveMap(char *buf, size_t buflen, byte episode, byte map)
{
    M_snprintf(buf, buflen, "E%dM%d", episode, map);
}

// [PN] Format level time from tics as MM:SS or H:MM:SS.
static void MN_FormatSaveTime(char *buf, size_t buflen, int tics)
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

// [crispy] support additional pages of savegames
static void DrawSaveLoadBottomLine(const Menu_t *menu)
{
    char pagestr[16];
    static short width;
    const int y = menu->y + ITEM_HEIGHT * SAVES_PER_PAGE;

    if (!width)
    {
        const patch_t *const p = W_CacheLumpName(DEH_String("M_FSLOT"), PU_CACHE);
        width = SHORT(p->width);
    }
    if (savepage > 0)
        MN_DrTextA("PGUP", menu->x + 1, y, cr[CR_MENU_DARK4]);
    if (savepage < SAVEPAGE_MAX)
        MN_DrTextA("PGDN", menu->x + width - MN_TextAWidth("PGDN"), y, cr[CR_MENU_DARK4]);

    M_snprintf(pagestr, sizeof(pagestr), "PAGE %d/%d", savepage + 1, SAVEPAGE_MAX + 1);
    // [PN] Keep PAGE label aligned with Save/Load list shift (base x was 70).
    MN_DrTextA(pagestr, ORIGWIDTH / 2 + (menu->x - 65) - MN_TextAWidth(pagestr) / 2,
               y, cr[CR_MENU_DARK4]);

    // [JN] Print "modified" (or created initially) time of savegame file.
    if (CurrentItPos != -1 && SlotStatus[CurrentItPos] && !FileMenuKeySteal)
    {
        struct stat filestat;
        char filedate[32];
        char filetime[32];
        char *filename = SV_Filename(CurrentItPos);

        if (M_stat(filename, &filestat) == 0)
        {
        int date_x, time_x;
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
        date_x = SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - MN_TextAWidth(filedate)) / 2;
        time_x = SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - MN_TextAWidth(filetime)) / 2;
        MN_DrTextA(filedate, date_x, SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 6, cr[CR_MENU_DARK4]);
        MN_DrTextA(filetime, time_x, SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 16, cr[CR_MENU_DARK4]);

        if (SlotMeta[CurrentItPos].present)
        {
            char mapid[16];
            char mapline[32];
            char skillline[32];
            char timestr[16];
            char timeline[32];
            const byte skill = SlotMeta[CurrentItPos].skill;
            const char *skillname = "?";
            int map_x, skill_x, time2_x;

            MN_FormatSaveMap(mapid, sizeof(mapid),
                             SlotMeta[CurrentItPos].episode,
                             SlotMeta[CurrentItPos].map);
            M_snprintf(mapline, sizeof(mapline), "MAP: %s", mapid);

            if (skill < 5)
            {
                skillname = SaveSkillShortName[skill];
            }

            M_snprintf(skillline, sizeof(skillline), "SKILL: %s", skillname);
            MN_FormatSaveTime(timestr, sizeof(timestr), SlotMeta[CurrentItPos].leveltime);
            M_snprintf(timeline, sizeof(timeline), "TIME: %s", timestr);

            map_x = SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - MN_TextAWidth(mapline)) / 2;
            skill_x = SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - MN_TextAWidth(skillline)) / 2;
            time2_x = SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - MN_TextAWidth(timeline)) / 2;

            MN_DrTextA(mapline, map_x, SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 36, cr[CR_MENU_DARK4]);
            MN_DrTextA(skillline, skill_x, SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 46, cr[CR_MENU_DARK4]);
            MN_DrTextA(timeline, time2_x, SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 56, cr[CR_MENU_DARK4]);
        }
        }
        free(filename);
    }
}

//---------------------------------------------------------------------------
//
// PROC DrawLoadMenu
//
//---------------------------------------------------------------------------

static void DrawLoadMenu(void)
{
    const char *title;

    title = DEH_String(quickloadTitle ? "QUICK LOAD GAME" : "LOAD GAME");

    if (!slottextloaded)
    {
        MN_LoadSlotText();
    }
    DrawFileSlots(&LoadMenu);
    DrawSavePreview(&LoadMenu);
    MN_DrTextB(title, 160 - MN_TextBWidth(title) / 2, 1, NULL);
    DrawSaveLoadBottomLine(&LoadMenu);
}

//---------------------------------------------------------------------------
//
// PROC DrawSaveMenu
//
//---------------------------------------------------------------------------

static void DrawSaveMenu(void)
{
    const char *title;

    title = DEH_String(quicksaveTitle ? "QUICK SAVE GAME" : "SAVE GAME");

    if (!slottextloaded)
    {
        MN_LoadSlotText();
    }
    DrawFileSlots(&SaveMenu);
    DrawSavePreview(&SaveMenu);
    MN_DrTextB(title, 160 - MN_TextBWidth(title) / 2, 1, NULL);
    DrawSaveLoadBottomLine(&SaveMenu);
}

// [PN] Draw decorative preview frame using Heretic beveled border patches.
static void DrawSavePreviewBorder(int x, int y, int w, int h)
{
    patch_t *const patch_top = W_CacheLumpName(DEH_String("bordt"), PU_CACHE);
    patch_t *const patch_bottom = W_CacheLumpName(DEH_String("bordb"), PU_CACHE);
    patch_t *const patch_left = W_CacheLumpName(DEH_String("bordl"), PU_CACHE);
    patch_t *const patch_right = W_CacheLumpName(DEH_String("bordr"), PU_CACHE);
    patch_t *const patch_tl = W_CacheLumpName(DEH_String("bordtl"), PU_CACHE);
    patch_t *const patch_tr = W_CacheLumpName(DEH_String("bordtr"), PU_CACHE);
    patch_t *const patch_bl = W_CacheLumpName(DEH_String("bordbl"), PU_CACHE);
    patch_t *const patch_br = W_CacheLumpName(DEH_String("bordbr"), PU_CACHE);

    // [PN] Tile top/bottom without overshooting when w is not divisible by 16.
    for (int i = 0; i + 16 < w; i += 16)
    {
        V_DrawPatch(x + i, y - 4, patch_top);
        V_DrawPatch(x + i, y + h, patch_bottom);
    }
    V_DrawPatch(x + ((w > 16) ? (w - 16) : 0), y - 4, patch_top);
    V_DrawPatch(x + ((w > 16) ? (w - 16) : 0), y + h, patch_bottom);

    // [PN] Tile left/right without overshooting when h is not divisible by 16.
    for (int i = 0; i + 16 < h; i += 16)
    {
        V_DrawPatch(x - 4, y + i, patch_left);
        V_DrawPatch(x + w, y + i, patch_right);
    }
    V_DrawPatch(x - 4, y + ((h > 16) ? (h - 16) : 0), patch_left);
    V_DrawPatch(x + w, y + ((h > 16) ? (h - 16) : 0), patch_right);

    V_DrawPatch(x - 4, y - 4, patch_tl);
    V_DrawPatch(x + w, y - 4, patch_tr);
    V_DrawPatch(x - 4, y + h, patch_bl);
    V_DrawPatch(x + w, y + h, patch_br);
}

// [PN] Draw selected slot thumbnail or black fallback, then frame it.
static void DrawSavePreview(const Menu_t *menu)
{
    const int slot = (CurrentItPos >= 0 && CurrentItPos < SAVES_PER_PAGE) ? CurrentItPos : 0;
    const boolean has_slot = (CurrentItPos >= 0 && CurrentItPos < SAVES_PER_PAGE);
    const int x = SAVE_PREVIEW_X;
    const int y = SAVE_PREVIEW_Y;
    (void)menu;

    if (has_slot && SlotPreviewStatus[slot])
    {
        V_DrawScaledBlock(x, y, V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT,
                          SlotPreview[slot]);
    }
    else
    {
        const int rx = (x + WIDESCREENDELTA) * vid_resolution;
        const int ry = y * vid_resolution;
        const int rw = V_SAVEPREVIEW_WIDTH * vid_resolution;
        const int rh = V_SAVEPREVIEW_HEIGHT * vid_resolution;

        V_DrawFilledBox(rx, ry, rw, rh, I_MapRGB(0x00, 0x00, 0x00));
    }

    DrawSavePreviewBorder(x, y, V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT);
}

//===========================================================================
//
// MN_LoadSlotText
//
//              Loads in the text message for each slot
//===========================================================================

static void MN_LoadSlotText(void)
{
    FILE *fp;
    int i;
    char *filename;

    for (i = 0; i < SAVES_PER_PAGE; i++)
    {
        int retval;
        filename = SV_Filename(i);
        fp = M_fopen(filename, "rb");
	free(filename);

        if (!fp)
        {
            SlotText[i][0] = 0; // empty the string
            SlotStatus[i] = 0;
            SlotPreviewStatus[i] = false;
            SlotMeta[i].present = false;
            continue;
        }
        retval = fread(&SlotText[i], 1, SLOTTEXTLEN, fp);
        SlotStatus[i] = retval == SLOTTEXTLEN;
        if (SlotStatus[i])
        {
            byte skill, episode, map;
            int slot_leveltime;

            SlotMeta[i].present = MN_ReadSaveMeta(fp, &skill, &episode, &map,
                                                  &slot_leveltime);
            if (SlotMeta[i].present)
            {
                SlotMeta[i].skill = skill;
                SlotMeta[i].episode = episode;
                SlotMeta[i].map = map;
                SlotMeta[i].leveltime = slot_leveltime;
            }
        }
        else
        {
            SlotMeta[i].present = false;
        }
        SlotPreviewStatus[i] = SlotStatus[i] && V_SavePreview_ReadFromFile(fp, SlotPreview[i]);
        fclose(fp);
    }
    slottextloaded = true;
}

//---------------------------------------------------------------------------
//
// PROC DrawFileSlots
//
//---------------------------------------------------------------------------

static void DrawFileSlots(Menu_t * menu)
{
    int i;
    int x;
    int y;

    x = menu->x;
    y = menu->y;
    for (i = 0; i < SAVES_PER_PAGE; i++)
    {
        // [JN] Highlight selected item (CurrentItPos == i) or apply fading effect.
        dp_translation = (CurrentItPos == i && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;
        V_DrawShadowedPatchOptional(x, y, 1, W_CacheLumpName(DEH_String("M_FSLOT"), PU_CACHE));
        dp_translation = NULL;

        if (SlotStatus[i])
        {
            // [PN] Use per-line glow state (tics) for save/load text,
            // so animated/static highlight works beyond only current cursor row.
            MN_DrTextAGlow(SlotText[i], x + 5, y + 5,
                                cr[CR_MENU_DARK2],
                                    CurrentMenu->items[i].tics > 0 ? cr[CR_MENU_BRIGHT2] : cr[CR_MENU_DARK2],
                                        LINE_ALPHA(i));
        }
        y += ITEM_HEIGHT;
    }

    // [JN] Forcefully hide the mouse cursor while typing.
    if (FileMenuKeySteal)
    {
        menu_mouse_allow = false;
    }
}

//---------------------------------------------------------------------------
//
// PROC DrawOptionsMenu
//
//---------------------------------------------------------------------------

static void DrawOptionsMenu(void)
{
    char str[32];
    if (msg_show)
    {
        MN_DrTextB(DEH_String("ON"), 196, 50, NULL);
    }
    else
    {
        MN_DrTextB(DEH_String("OFF"), 196, 50, NULL);
    }
    // [PN] Sensitivity no longer uses a slider: the range does not fit in 10 cells.
    sprintf(str, "%d", mouse_x_sensitivity);
    MN_DrTextB(str, 196, 70, NULL);
}

//---------------------------------------------------------------------------
//
// PROC DrawOptions2Menu
//
//---------------------------------------------------------------------------

static void DrawOptions2Menu(void)
{
    char str[32];

    // SFX Volume
    sprintf(str, "%d", snd_MaxVolume);
    DrawSlider(&Options2Menu, 1, 16, snd_MaxVolume, true, 0);
    M_ID_HandleSliderMouseControl(100, 40, 120, &snd_MaxVolume, false, 0, 15);
    MN_DrTextAGlow(str, 252, 45,
                        snd_MaxVolume ? cr[CR_LIGHTGRAY] : cr[CR_MENU_DARK4],
                        snd_MaxVolume ? cr[CR_LIGHTGRAY_BRIGHT] : cr[CR_MENU_DARK1],
                        LINE_ALPHA(0));

    // Music Volume
    sprintf(str, "%d", snd_MusicVolume);
    DrawSlider(&Options2Menu, 3, 16, snd_MusicVolume, true, 2);
    M_ID_HandleSliderMouseControl(100, 80, 120, &snd_MusicVolume, false, 0, 15);
    MN_DrTextAGlow(str, 252, 85,
                        snd_MusicVolume ? cr[CR_LIGHTGRAY] : cr[CR_MENU_DARK4],
                        snd_MaxVolume ? cr[CR_LIGHTGRAY_BRIGHT] : cr[CR_MENU_DARK1],
                        LINE_ALPHA(2));

    // Screen Size
    sprintf(str, "%d", dp_screen_size);
    DrawSlider(&Options2Menu, 5,  11, dp_screen_size - 3, true, 4);
    M_ID_HandleSliderMouseControl(100, 120, 80, &dp_screen_size, false, 3, 13);
    MN_DrTextAGlow(str, 212, 125,
                        cr[CR_LIGHTGRAY],
                            cr[CR_LIGHTGRAY_BRIGHT],
                                LINE_ALPHA(4));
}

//---------------------------------------------------------------------------
//
// PROC SCNetCheck
//
//---------------------------------------------------------------------------

static boolean SCNetCheck(int option)
{
    if (!netgame)
    {                           // okay to go into the menu
        return true;
    }
    switch (option)
    {
        case 1:
            CT_SetMessage(&players[consoleplayer],
                         "YOU CAN'T START A NEW GAME IN NETPLAY!", true, NULL);
            break;
        case 2:
            CT_SetMessage(&players[consoleplayer],
                         "YOU CAN'T LOAD A GAME IN NETPLAY!", true, NULL);
            break;
        case 3:                // end game
            CT_SetMessage(&players[consoleplayer],
                         "YOU CAN'T END A GAME IN NETPLAY!", true, NULL);
            break;
    }
    MenuActive = false;
    return false;
}

static void SCNetCheck2(int option)
{
    SCNetCheck(option);
}

//---------------------------------------------------------------------------
//
// PROC SCQuitGame
//
//---------------------------------------------------------------------------

static void SCQuitGame(int option)
{
    MenuWasPaused = paused;
    MenuActive = false;
    askforquit = true;
    typeofask = 1;              //quit game
    if (!netgame && !demoplayback)
    {
        paused = true;
    }
}

//---------------------------------------------------------------------------
//
// PROC SCEndGame
//
//---------------------------------------------------------------------------

static void SCEndGame(int option)
{
    if (demoplayback || netgame)
    {
        return;
    }
    if (SCNetCheck(3))
    {
        MenuWasPaused = paused;
        MenuActive = false;
        askforquit = true;
        typeofask = 2;              //endgame
        if (!netgame && !demoplayback)
        {
            paused = true;
        }
    }
}

//---------------------------------------------------------------------------
//
// PROC SCLoadGame
//
//---------------------------------------------------------------------------

static void SCLoadGame(int option)
{
    char *filename;

    if (!SlotStatus[option])
    {                           // slot's empty...don't try and load
        return;
    }

    filename = SV_Filename(option);
    G_LoadGame(filename);
    free(filename);

    MN_DeactivateMenu();
    if (quickload == -1)
    {
        quickload = option + 1;
        players[consoleplayer].message = NULL;
        players[consoleplayer].messageTics = 1;
    }
}

// [PN] Clear temporary data used by the savegame WAD mismatch prompt.
static void MN_ClearForceLoadPromptData(void)
{
    force_load_available = false;
    force_load_required_wad[0] = '\0';
    force_load_current_wad[0] = '\0';
    force_load_mapname[0] = '\0';
}

// [PN] Show mismatch warning and ask whether to continue loading anyway.
void MN_ForceLoadGame(const char *required_wad, const char *current_wad,
                      const char *mapname)
{
    MN_ClearForceLoadPromptData();

    M_StringCopy(force_load_required_wad,
                 required_wad != NULL ? required_wad : "UNKNOWN",
                 sizeof(force_load_required_wad));
    M_StringCopy(force_load_mapname,
                 mapname != NULL ? mapname : "",
                 sizeof(force_load_mapname));

    if (current_wad != NULL && current_wad[0] != '\0')
    {
        force_load_available = true;
        M_StringCopy(force_load_current_wad, current_wad,
                     sizeof(force_load_current_wad));
    }

    MenuWasPaused = paused;
    askforquit = true;
    typeofask = 9;
    MenuActive = false;

    if (!netgame && !demoplayback)
    {
        paused = true;
    }
}

static void SCDeleteGame(int option)
{
    char *filename;

    if (!SlotStatus[option])
    {
        return;
    }

    filename = SV_Filename(option);
    remove(filename);
    free(filename);

    CurrentMenu->oldItPos = CurrentItPos;  // [JN] Do not reset cursor position.
    MN_LoadSlotText();
}

//---------------------------------------------------------------------------
//
// PROC SCSaveGame
//
//---------------------------------------------------------------------------

// [crispy] override savegame name if it already starts with a map identifier
static boolean StartsWithMapIdentifier (const char *str)
{
    if (strlen(str) >= 4 &&
        toupper(str[0]) == 'E' && isdigit(str[1]) &&
        toupper(str[2]) == 'M' && isdigit(str[3]))
    {
        return true;
    }

    return false;
}

// [JN] Check if Save Game menu should be accessable.
static void SCSaveCheck(int option)
{
    if (!usergame)
    {
        CT_SetMessage(&players[consoleplayer],
                     "YOU CAN'T SAVE IF YOU AREN'T PLAYING", true, NULL);
    }
    else
    {
        SetMenu(MENU_SAVE);
    }
}

static void SCSaveGame(int option)
{
    char *ptr;

    if (!FileMenuKeySteal)
    {
        int x, y;

        FileMenuKeySteal = true;
        // We need to activate the text input interface to type the save
        // game name:
        x = SaveMenu.x + 1;
        y = SaveMenu.y + 1 + option * ITEM_HEIGHT;
        I_StartTextInput(x, y, x + 190, y + ITEM_HEIGHT - 2);

        M_StringCopy(oldSlotText, SlotText[option], sizeof(oldSlotText));
        ptr = SlotText[option];
        // [crispy] generate a default save slot name when the user saves to an empty slot
        if (!oldSlotText[0] || StartsWithMapIdentifier(oldSlotText))
          M_snprintf(ptr, sizeof(oldSlotText), "E%dM%d", gameepisode, gamemap);
        while (*ptr)
        {
            ptr++;
        }
        *ptr = '[';
        *(ptr + 1) = 0;
        SlotStatus[option]++;
        currentSlot = option;
        slotptr = ptr - SlotText[option];
        return;
    }
    else
    {
        G_SaveGame(option, SlotText[option]);
        FileMenuKeySteal = false;
        I_StopTextInput();
        MN_DeactivateMenu();
    }
    if (quicksave == -1)
    {
        quicksave = option + 1;
        players[consoleplayer].message = NULL;
        players[consoleplayer].messageTics = 1;
    }
}

//---------------------------------------------------------------------------
//
// PROC SCEpisode
//
//---------------------------------------------------------------------------

static void SCEpisode(int option)
{
    if (gamemode == shareware && option > 1)
    {
        CT_SetMessage(&players[consoleplayer],
                     "ONLY AVAILABLE IN THE REGISTERED VERSION", true, NULL);
    }
    else
    {
        MenuEpisode = option;
        SetMenu(MENU_SKILL);
    }
}

//---------------------------------------------------------------------------
//
// PROC SCSkill
//
//---------------------------------------------------------------------------

static void SCSkill(int option)
{
    G_DeferedInitNew(option, MenuEpisode, 1);
    MN_DeactivateMenu();
}

//---------------------------------------------------------------------------
//
// PROC SCMouseSensi
//
//---------------------------------------------------------------------------

static void SCMouseSensi(int option)
{
    // [crispy] extended range
    mouse_x_sensitivity = M_INT_Slider(mouse_x_sensitivity, 0, 255, option, true);
}

static void SCMouseSensi_y(int option)
{
    // [crispy] extended range
    mouse_y_sensitivity = M_INT_Slider(mouse_y_sensitivity, 0, 255, option, true);
}

//---------------------------------------------------------------------------
//
// PROC SCSfxVolume
//
//---------------------------------------------------------------------------

static void SCSfxVolume(int option)
{
    snd_MaxVolume = M_INT_Slider(snd_MaxVolume, 0, 15, option, true);
    // [JN] Always do a full recalc of the sound curve imideatelly.
    // Needed for proper volume update of ambient sounds
    // while active menu and in demo playback mode.
    S_SetMaxVolume();
}

//---------------------------------------------------------------------------
//
// PROC SCMusicVolume
//
//---------------------------------------------------------------------------

static void SCMusicVolume(int option)
{
    snd_MusicVolume = M_INT_Slider(snd_MusicVolume, 0, 15, option, true);
    S_SetMusicVolume();
}

static void SCChangeDetail (int option)
{
    dp_detail_level ^= 1;
    R_SetViewSize (dp_screen_size, dp_detail_level);
    CT_SetMessage(&players[consoleplayer], DEH_String(!dp_detail_level ? 
                                           DETAILHI : DETAILLO), false, NULL);
}

//---------------------------------------------------------------------------
//
// PROC SCScreenSize
//
//---------------------------------------------------------------------------

static void SCScreenSize (int option)
{
    // [PN] Simplified logic for adjusting screen size
    if (option == LEFT_DIR && dp_screen_size > 3)
    {
        dp_screen_size--;
        // [JN] Skip wide status bar in non-wide screen mode.
        if (!vid_widescreen && dp_screen_size == 11)
        {
            dp_screen_size = 10;
        }
    }
    else
    if (option == RIGHT_DIR && dp_screen_size < 13)
    {
        dp_screen_size++;
        // [JN] Skip wide status bar in non-wide screen mode.
        if (!vid_widescreen && dp_screen_size == 11)
        {
            dp_screen_size = 12;
        }
    }
    else
    if (option == -1)
    {
        // Handled by mouse, just update the screen.
        R_SetViewSize(dp_screen_size, dp_detail_level);
        return;
    }
    else
    {
        // [JN] No size change, no need to do anything.
        return;
    }

    // [PN] Update view size after adjustment and play sound.
    R_SetViewSize(dp_screen_size, dp_detail_level);
    S_StartSound(NULL, sfx_keyup);
}

//---------------------------------------------------------------------------
//
// PROC SCInfo
//
//---------------------------------------------------------------------------

static void SCInfo(int option)
{
    InfoType = 1;
    S_StartSound(NULL, sfx_dorcls);
    if (!netgame && !demoplayback)
    {
        paused = true;
    }
}

//---------------------------------------------------------------------------
// [crispy] reload current level / go to next level
// adapted from prboom-plus/src/e6y.c:369-449
//---------------------------------------------------------------------------

static int G_ReloadLevel (void)
{
    int result = false;

    if (gamestate == GS_LEVEL)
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

static byte heretic_next[6][9] = {
    {12, 13, 14, 15, 16, 19, 18, 21, 17},
    {22, 23, 24, 29, 26, 27, 28, 31, 25},
    {32, 33, 34, 39, 36, 37, 38, 41, 35},
    {42, 43, 44, 49, 46, 47, 48, 51, 45},
    {52, 53, 59, 55, 56, 57, 58, 61, 54},
    {62, 63, 11, 11, 11, 11, 11, 11, 11}, // E6M4-E6M9 shouldn't be accessible
};

// -----------------------------------------------------------------------------
// G_GotoPrevLevel
//  [PN] Mirror of G_GotoNextLevel: warp to the level that would have led here.
//  Keeps the same episode/secret flow and the same shareware/registered guards.
//  IMPORTANT: E6M4–E6M9 are intentionally excluded (they map to E1M1 forward).
// -----------------------------------------------------------------------------
static int G_GotoPrevLevel (void)
{
    int changed = false;

    // Apply the same runtime tweaks as G_GotoNextLevel.
    if (gamemode == shareware)
        heretic_next[0][7] = 11;  // E1M8 secret → E1M1 in shareware

    if (gamemode == registered)
        heretic_next[2][7] = 11;  // E3M8 secret → E1M1 in registered

    if (gamestate == GS_LEVEL)
    {
        // Current level in E*10+M encoding (e.g., E2M3 → 23).
        const int cur  = gameepisode * 10 + gamemap;
        int       prev = cur; // Fallback: stay if no predecessor is found.

        // Find (e,m) such that heretic_next[e][m] == cur and use that (E=M prev).
        // Skip E6M4–E6M9 to avoid back-warping into disallowed maps.
        for (int e = 0; e < 6; ++e)
        {
            for (int m = 0; m < 9; ++m)
            {
                if (e == 5 && m >= 3)         // E6 indexes: m=3..8 are M4..M9
                    continue;

                if (heretic_next[e][m] == cur)
                {
                    prev = (e + 1) * 10 + (m + 1);
                    e = 6;                    // break both loops
                    break;
                }
            }
        }

        const int epsd = prev / 10;
        const int map  = prev % 10;

        // Defer the actual change, just like the original.
        G_DeferedInitNew(gameskill, epsd, map);
        changed = true;
    }

    return changed;
}


// [PN] The level G_GotoNextLevel would warp to, without leaving the current
// one: the status bar asks for it while "idclev" is being typed. False when
// there is no "next" at all, i.e. when not on a level.
int G_NextLevel(int *epsd, int *map)
{
    if (gamemode == shareware)
        heretic_next[0][7] = 11;

    if (gamemode == registered)
        heretic_next[2][7] = 11;

    if (gamestate != GS_LEVEL)
    {
        return false;
    }

    *epsd = heretic_next[gameepisode-1][gamemap-1] / 10;
    *map = heretic_next[gameepisode-1][gamemap-1] % 10;

    return true;
}

// [PN] Same as G_NextLevel, but actually goes there.
static int G_GotoNextLevel(void)
{
    int epsd, map;

    if (!G_NextLevel(&epsd, &map))
    {
        return false;
    }

    G_DeferedInitNew(gameskill, epsd, map);
    return true;
}

static void MN_ReturnToMenu (void)
{
	Menu_t *cur = CurrentMenu;
	MN_ActivateMenu();
	CurrentMenu = cur;
	CurrentItPos = CurrentMenu->oldItPos;
}

//---------------------------------------------------------------------------
//
// FUNC MN_Responder
//
//---------------------------------------------------------------------------

static boolean MN_ID_TypeOfAsk (void)
{
    switch (typeofask)
    {
        case 1:
            G_CheckDemoStatus();
            I_Quit();
            break;

        case 2:
            players[consoleplayer].messageTics = 0;
            //set the msg to be cleared
            players[consoleplayer].message = NULL;
            paused = false;
            coop_spawns = false;
            I_SetPalette(0);
            D_StartTitle();     // go to intro/demo mode.
            break;

        case 3:
            CT_SetMessage(&players[consoleplayer],
                         "QUICKSAVING....", false, NULL);
            FileMenuKeySteal = true;
            SCSaveGame(quicksave - 1);
            break;

        case 4:
            CT_SetMessage(&players[consoleplayer],
                         "QUICKLOADING....", false, NULL);
            SCLoadGame(quickload - 1);
            break;

        case 5:
            SCDeleteGame(CurrentItPos);
            MN_ReturnToMenu();
            break;

        case 6: // [PN] Reset bindings.
            M_ResetBinds();
            if (!netgame && !demoplayback)
            {
                paused = true;
            }
            MN_ReturnToMenu();
            break;

        case 8: // [JN] Setting reset.
            M_ID_ApplyReset();
            if (!netgame && !demoplayback)
            {
                paused = true;
            }
            MN_ReturnToMenu();
            break;

        case 9: // [PN] Savegame WAD mismatch.
            if (force_load_available)
            {
                if (!netgame && !demoplayback)
                {
                    paused = MenuWasPaused;
                }
                G_ForceLoadGame();
            }
            else
            {
                MN_ReturnToMenu();
            }
            MN_ClearForceLoadPromptData();
            break;

        default:
            break;
    }

    askforquit = false;
    typeofask = 0;
    return true;
}

// -----------------------------------------------------------------------------
// [PN] Numeric text input for ITT_INPT menu items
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
    const MenuItem_t *const item = &CurrentMenu->items[itemNum];

    // Do not start editing a value the item refuses to change right now,
    // e.g. the framerate limit while the framerate is capped.
    if (item->input == NULL
    || (item->input->enabled && !*item->input->enabled))
    {
        S_StartSound(NULL, sfx_chat);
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

    S_StartSound(NULL, sfx_switch);
}

static void M_CommitNumericInput (void)
{
    if (numInputString[0] != '\0')
    {
        int value = atoi(numInputString);

        value = BETWEEN(numInputDesc->min, numInputDesc->max, value);
        *numInputDesc->value = value;

        // Let the menu routine normalize the value and apply any side effects.
        CurrentMenu->items[numInputItem].func(-1);

        S_StartSound(NULL, sfx_switch);
    }

    M_StopNumericInput();
}

// Returns the digit of a key press, or -1 if the key is not a digit.
static int M_NumericKeyToDigit (const int key, const int ch)
{
    if (ch >= '0' && ch <= '9')
    {
        return ch - '0';
    }

    if (key >= KEYN_0 && key <= KEYN_9)
    {
        return key - KEYN_0;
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
            S_StartSound(NULL, sfx_switch);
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
        S_StartSound(NULL, sfx_switch);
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

boolean MN_Responder(event_t * event)
{
    int charTyped;
    int key;
    int i;
    MenuItem_t *item;
    char *textBuffer;
    static unsigned int joybuttons_prev = 0;
    static unsigned int joybuttons_blocked = 0;
    static int mousewait = 0;
    static int mousey = 0;
    static int lasty = 0;

    // In testcontrols mode, none of the function keys should do anything
    // - the only key is escape to quit.

    if (testcontrols)
    {
        if (event->type == ev_quit
         || (event->type == ev_keydown
          && event->data1 == key_menu_activate)
         || I_Input_Activated(INPUT_MENU_QUIT))
        {
            I_Quit();
            return true;
        }

        return false;
    }

    // "close" button pressed on window?
    if (event->type == ev_quit)
    {
        // First click on close = bring up quit confirm message.
        // Second click = confirm quit.

        if (!MenuActive && askforquit && typeofask == 1)
        {
            G_CheckDemoStatus();
            I_Quit();
        }
        else
        {
            SCQuitGame(0);
            S_StartSound(NULL, sfx_chat);
        }
        return true;
    }

    // [PN] Numeric input consumes every event until committed or canceled.
    if (numInputEnter)
    {
        M_NumericInputResponder(event);
        return true;
    }

    // key is the key pressed, ch is the actual character typed
  
    charTyped = 0;
    key = -1;

    // [PN] Unified binding capture: first keyboard key, mouse button/wheel
    // or gamepad button goes to the selected action.
    if (I_Input_IsCapturing())
    {
        I_Input_CaptureEvent(event);
        if (event->type == ev_joystick)
        {
            joybuttons_blocked |= (unsigned int) event->data1;
            joybuttons_prev = (unsigned int) event->data1;
            joywait = I_GetTime() + 5;
        }
        else if (event->type == ev_mouse)
        {
            mousewait = I_GetTime() + 5;
        }
        else if (event->type == ev_keydown)
        {
            menu_mouse_allow = false;
        }
        return true;
    }

    if (event->type == ev_joystick)
    {
        const unsigned int pressed = (unsigned int) event->data1;
        joybuttons_blocked &= pressed;

        if (event->data3 < 0)
        {
            key = key_menu_up;
            joywait = I_GetTime() + 5;
        }
        else if (event->data3 > 0)
        {
            key = key_menu_down;
            joywait = I_GetTime() + 5;
        }

        if (event->data2 < 0)
        {
            key = key_menu_left;
            joywait = I_GetTime() + 2;
        }
        else if (event->data2 > 0)
        {
            key = key_menu_right;
            joywait = I_GetTime() + 2;
        }

        const unsigned int newly_pressed = pressed & ~joybuttons_prev;

#define JOY_BUTTON_MAPPED(x) ((x) >= 0)
#define JOY_BUTTON_PRESSED(x) (JOY_BUTTON_MAPPED(x) && (newly_pressed & ~joybuttons_blocked & (1u << (x))) != 0)

        if (JOY_BUTTON_PRESSED(SDL_CONTROLLER_BUTTON_A))
        {
            key = askforquit ? key_menu_confirm : key_menu_forward;
            joywait = I_GetTime() + 5;
        }

        if (JOY_BUTTON_PRESSED(SDL_CONTROLLER_BUTTON_X))
        {
            key = askforquit ? key_menu_abort : key_menu_back;
            joywait = I_GetTime() + 5;
        }

        if (JOY_BUTTON_PRESSED(SDL_CONTROLLER_BUTTON_START))
        {
            key = key_menu_activate;
            joywait = I_GetTime() + 5;
        }

#undef JOY_BUTTON_PRESSED
#undef JOY_BUTTON_MAPPED

        joybuttons_prev = pressed;
    }
    else
    {
        // [JN] Shows the mouse cursor when moved.
        if (event->data2 || event->data3)
        {
        menu_mouse_allow = true;
        menu_mouse_allow_click = false;
        }

        // [JN] Allow menu control by mouse.
        if (event->type == ev_mouse && mousewait < I_GetTime())
        {
            // [crispy] mouse_novert disables controlling the menus with the mouse
            // [JN] Not needed, as menu is fully controllable by mouse wheel and buttons.
            /*
            if (!mouse_novert)
            {
                mousey += event->data3;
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

            if (event->data1 & 1)
            {
                // [JN] ASAN: do not proceed with menu routine
                // for -1 position, just open up a game menu.
                if (CurrentItPos == -1)
                {
                    return false;
                }
                
                if (MenuActive && CurrentMenu->items[CurrentItPos].type == ITT_SLDR)
                {
                    // [JN] Allow repetitive on sliders to move it while mouse movement.
                    menu_mouse_allow_click = true;      
                }
                else
                if (!event->data2 && !event->data3) // [JN] Do not consider movement as pressing.
                {
                if (!MenuActive && !usergame && !demorecording)
                {
                    // [JN] Open the main menu if the game is not active.
                    MN_ActivateMenu();
                }
                else
                {
                key = key_menu_forward;
                mousewait = I_GetTime() + 1;
                }
                }

                if (typeofask
                && !event->data2 && !event->data3) // [JN] Do not consider movement as pressing.
                {
                    MN_ID_TypeOfAsk();
                }
            }

            if (event->data1 & 2
            && !event->data2 && !event->data3) // [JN] Do not consider movement as pressing.
            {
                if (!MenuActive && !usergame && !demorecording)
                {
                    // [JN] Open the main menu if the game is not active.
                    MN_ActivateMenu();
                }
                else
                if (FileMenuKeySteal)
                {
                    key = KEY_ESCAPE;
                    FileMenuKeySteal = false;
                }
                else
                {
                    key = key_menu_back;
                }

                // [JN] Properly return to active menu.
                if (askforquit)
                {
                    askforquit = false;
                    typeofask = 0;
                    MenuActive = true;
                    if (!netgame && !demoplayback)
                    {
                        paused = true;
                    }
                }
                mousewait = I_GetTime() + 1;
            }

            // [JN] Scrolls through menu item values or navigates between pages.
            if (event->data1 & (1 << 4) && MenuActive)  // Wheel down
            {
                if (CurrentItPos == -1
                || (CurrentMenu->ScrollAR && !FileMenuKeySteal && !I_Input_IsCapturing()))
                {
                    M_ScrollPages(1);
                }
                else
                if (CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC1
                ||  CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC2
                ||  CurrentMenu->items[CurrentItPos].type == ITT_SLDR
                ||  CurrentMenu->items[CurrentItPos].type == ITT_INPT)
                {
                    // Scroll menu item backward normally, or forward for ITT_LRFUNC2
                    CurrentMenu->items[CurrentItPos].func(CurrentMenu->items[CurrentItPos].type != ITT_LRFUNC2 ? LEFT_DIR : RIGHT_DIR);
                    if (CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC1
                    ||  CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC2)
                    {
                        S_StartSound(NULL, sfx_switch);
                    }
                }
                mousewait = I_GetTime();
            }
            else
            if (event->data1 & (1 << 3) && MenuActive)  // Wheel up
            {
                if (CurrentItPos == -1
                || (CurrentMenu->ScrollAR && !FileMenuKeySteal && !I_Input_IsCapturing()))
                {
                    M_ScrollPages(0);
                }
                else
                if (CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC1
                ||  CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC2
                ||  CurrentMenu->items[CurrentItPos].type == ITT_SLDR
                ||  CurrentMenu->items[CurrentItPos].type == ITT_INPT)
                {
                    // Scroll menu item forward normally, or backward for ITT_LRFUNC2
                    CurrentMenu->items[CurrentItPos].func(CurrentMenu->items[CurrentItPos].type != ITT_LRFUNC2 ? RIGHT_DIR : LEFT_DIR);
                    if (CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC1
                    ||  CurrentMenu->items[CurrentItPos].type == ITT_LRFUNC2)
                    {
                        S_StartSound(NULL, sfx_switch);
                    }
                }
                mousewait = I_GetTime();
            }
        }
        else
        {
            if (event->type == ev_keydown)
            {
                key = event->data1;
                charTyped = event->data2;
                // [JN] Hide mouse cursor by pressing a key.
                menu_mouse_allow = false;
            }
        }
    }

    // [PN] Mouse/gamepad events without a fixed menu key may still activate
    // bound shortcut actions below.
    if (key == -1 && (event == NULL
    || (event->type != ev_mouse && event->type != ev_joystick)))
    {
        return false;
    }

    if (InfoType)
    {
        if (key == -1)
        {
            return false;
        }

        if (gamemode == shareware)
        {
            InfoType = (InfoType + 1) % 5;
        }
        else
        {
            InfoType = (InfoType + 1) % 4;
        }
        if (key == KEY_ESCAPE)
        {
            InfoType = 0;
        }
        if (!InfoType)
        {
            paused = MenuWasPaused;
            MN_DeactivateMenu();
            SB_state = -1;      //refresh the statbar
        }
        S_StartSound(NULL, sfx_dorcls);
        return (true);          //make the info screen eat the keypress
    }

    if ((ravpic && key == KEY_F1) ||
        I_Input_Activated(INPUT_MENU_SCREENSHOT))
    {
        G_ScreenShot();
        // [JN] Audible feedback.
        S_StartSound(NULL, sfx_itemup);
        return (true);
    }

    // [PN] Clean screenshot.
    if (I_Input_Activated(INPUT_MENU_CLEANSHOT))
    {
        R_SetViewSize(13, dp_detail_level);
        S_StartSound(NULL, sfx_itemup);
        cleanshot_pending = true;
        return (true);
    }

    if (askforquit)
    {
        if (typeofask == 9 && !force_load_available)
        {
            if (event->type == ev_keydown
             || (event->type == ev_mouse && (event->data1 & (1 | 2))))
            {
                MN_ID_TypeOfAsk();
                return true;
            }

            return false;
        }

        if (key == key_menu_confirm
        // [JN] Allow to confirm quit (1) and end game (2) by pressing Enter.
        || (key == key_menu_forward
         && (typeofask == 1 || typeofask == 2 || typeofask == 9))
        // [JN] Confirm by left mouse button.
        || (event->type == ev_mouse && event->data1 & 1)
        // [JN] Allow to exclusevely confirm quit game by pressing F10 again.
        || (I_Input_Activated(INPUT_MENU_QUIT) && typeofask == 1))
        {
            MN_ID_TypeOfAsk();
        }
        else
        if (key == key_menu_abort || key == KEY_ESCAPE
        || (event->type == ev_mouse && event->data1 & 2))  // [JN] Cancel by right mouse button.
        {
            // [JN] Do not close reset menus after canceling.
            if (typeofask == 6 || typeofask == 8 || typeofask == 9)
            {
                if (!netgame && !demoplayback)
                {
                    paused = true;
                }
                MenuActive = true;
                if (typeofask == 9)
                {
                    MN_ClearForceLoadPromptData();
                }
                askforquit = false;
                typeofask = 0;
                return true;
            }
            else
            {
                players[consoleplayer].messageTics = 1;  //set the msg to be cleared
                askforquit = false;
                typeofask = 0;
                paused = MenuWasPaused;
                return true;
            }
        }

        return false;           // don't let the keys filter thru
    }

    if (!MenuActive && !chatmodeon)
    {
        if (key == key_menu_decscreen)
        {
            if (automapactive)
            {               // Don't screen size in automap
                return (false);
            }
            SCScreenSize(LEFT_DIR);
            return (true);
        }
        else if (key == key_menu_incscreen)
        {
            if (automapactive)
            {               // Don't screen size in automap
                return (false);
            }
            SCScreenSize(RIGHT_DIR);
            return (true);
        }
        else if (I_Input_Activated(INPUT_MENU_HELP))           // F1
        {
            MenuWasPaused = paused;
            SCInfo(0);      // start up info screens
            MenuActive = true;
            return (true);
        }
        else if (I_Input_Activated(INPUT_MENU_SAVE))           // F2 (save game)
        {
            if (gamestate == GS_LEVEL && !demoplayback)
            {
                MenuWasPaused = paused;
                MenuActive = true;
                FileMenuKeySteal = false;
                MenuTime = 0;
                CurrentMenu = &SaveMenu;
                CurrentItPos = CurrentMenu->oldItPos;
                if (!netgame && !demoplayback)
                {
                    paused = true;
                }
                S_StartSound(NULL, sfx_dorcls);
                slottextloaded = false;     //reload the slot text, when needed
                quicksaveTitle = false;  // [JN] "Save game" title.
            }
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_LOAD))           // F3 (load game)
        {
            if (SCNetCheck(2))
            {
                MenuWasPaused = paused;
                MenuActive = true;
                FileMenuKeySteal = false;
                MenuTime = 0;
                CurrentMenu = &LoadMenu;
                CurrentItPos = CurrentMenu->oldItPos;
                if (!netgame && !demoplayback)
                {
                    paused = true;
                }
                S_StartSound(NULL, sfx_dorcls);
                slottextloaded = false;     //reload the slot text, when needed
                quickloadTitle = false;  // [JN] "Load game" title.
            }
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_VOLUME))         // F4 (volume)
        {
            MenuWasPaused = paused;
            MenuActive = true;
            FileMenuKeySteal = false;
            MenuTime = 0;
            CurrentMenu = &Options2Menu;
            CurrentItPos = CurrentMenu->oldItPos;
            if (!netgame && !demoplayback)
            {
                paused = true;
            }
            S_StartSound(NULL, sfx_dorcls);
            slottextloaded = false; //reload the slot text, when needed
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_DETAIL))          // F5 (detail)
        {
            SCChangeDetail(0);
            S_StartSound(NULL, sfx_switch);
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_QSAVE))           // F6 (quicksave)
        {
            if (gamestate == GS_LEVEL && !demoplayback)
            {
                if (!quicksave || quicksave == -1)
                {
                    MenuWasPaused = paused;
                    MenuActive = true;
                    FileMenuKeySteal = false;
                    MenuTime = 0;
                    CurrentMenu = &SaveMenu;
                    CurrentItPos = CurrentMenu->oldItPos;
                    if (!netgame && !demoplayback)
                    {
                        paused = true;
                    }
                    S_StartSound(NULL, sfx_dorcls);
                    slottextloaded = false; //reload the slot text, when needed
                    quicksave = -1;
                    // [JN] "Quick save game" title instead of message.
                    quicksaveTitle = true;
                }
                else
                {
                    // [JN] Do not ask for quick save confirmation.
                    S_StartSound(NULL, sfx_dorcls);
                    FileMenuKeySteal = true;
                    SCSaveGame(quicksave - 1);
                }
            }
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_ENDGAME))         // F7 (end game)
        {
            if (SCNetCheck(3))
            {
                if (gamestate == GS_LEVEL && !demoplayback)
                {
                    S_StartSound(NULL, sfx_chat);
                    SCEndGame(0);
                }
            }
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_MESSAGES))        // F8 (toggle messages)
        {
            M_ID_Messages(0);
            S_StartSound(NULL, sfx_switch);
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_QLOAD))           // F9 (quickload)
        {
            if (SCNetCheck(2))
            {
                if (!quickload || quickload == -1)
                {
                    MenuWasPaused = paused;
                    MenuActive = true;
                    FileMenuKeySteal = false;
                    MenuTime = 0;
                    CurrentMenu = &LoadMenu;
                    CurrentItPos = CurrentMenu->oldItPos;
                    if (!netgame && !demoplayback)
                    {
                        paused = true;
                    }
                    S_StartSound(NULL, sfx_dorcls);
                    slottextloaded = false;     //reload the slot text, when needed
                    quickload = -1;
                    // [JN] "Quick load game" title instead of message.
                    quickloadTitle = true;
                }
                else
                {
                    // [JN] Do not ask for quick load confirmation.
                    SCLoadGame(quickload - 1);
                }
            }
            return true;
        }
        else if (I_Input_Activated(INPUT_MENU_QUIT))            // F10 (quit)
        {
            // [JN] Allow to invoke quit in any game state.
            //if (gamestate == GS_LEVEL)
            {
                SCQuitGame(0);
                S_StartSound(NULL, sfx_chat);
            }
            return true;
        }
        // [PN] Go to previous level.
        else if ((singleplayer) && I_Input_Activated(INPUT_PREVLEVEL))
        {
            if (G_GotoPrevLevel())
            return true;
        }
        // [crispy] those two can be considered as shortcuts for the IDCLEV cheat
        // and should be treated as such, i.e. add "if (!netgame)"
        // [JN] Hovewer, allow while multiplayer demos.
        else if ((!netgame || netdemo) && I_Input_Activated(INPUT_RELOADLEVEL))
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
        else if ((!netgame || netdemo) && I_Input_Activated(INPUT_NEXTLEVEL))
        {
            if (demoplayback)
            {
                // [JN] TODO - trying to go to next level while paused state
                // is restarting current level with demo desync. But why?
                if (paused)
                {
                    return true;
                }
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
    if (I_Input_Activated(INPUT_MENU_GAMMAD) || I_Input_Activated(INPUT_MENU_GAMMA))         // F11 (gamma correction)
    {
        const int dir = I_Input_Activated(INPUT_MENU_GAMMA) ? 1 /*right*/ : 0 /*left*/;

        vid_gamma = M_INT_Slider(vid_gamma, 0, MAXGAMMA - 1, dir, false);
        CT_SetMessage(&players[consoleplayer], gammalvls[vid_gamma][0], false, NULL);
        I_SetPalette(0);
        R_InitColormaps();
        I_InitPALTransMaps();
        R_FillBackScreen();
        SB_state = -1;
        return true;
    }

    // [PN] Anything below works with a fixed menu key.
    if (key == -1)
    {
        return false;
    }

    if (!MenuActive)
    {
        // [JN] Open Heretic/CRL menu only by pressing it's keys to allow 
        // certain CRL features to be toggled. This behavior is same to Doom.
        if (key == key_menu_activate)
        {
            MN_ActivateMenu();

            return (true);
        }
        return (false);
    }

    if (!FileMenuKeySteal)
    {
        item = &CurrentMenu->items[CurrentItPos];

        if (key == key_menu_down)            // Next menu item
        {
            do
            {
                if (CurrentItPos + 1 > CurrentMenu->itemCount - 1)
                {
                    CurrentItPos = 0;
                }
                else
                {
                    CurrentItPos++;
                }
            }
            while (CurrentMenu->items[CurrentItPos].type == ITT_EMPTY);
            S_StartSound(NULL, sfx_switch);
            return (true);
        }
        else if (key == key_menu_up)         // Previous menu item
        {
            // [JN] Current menu item was hidden while mouse controls,
            // so move cursor to last one menu item by pressing "up" key.
            if (CurrentItPos == -1)
            {
                CurrentItPos = CurrentMenu->itemCount;
            }

            do
            {
                if (CurrentItPos == 0)
                {
                    CurrentItPos = CurrentMenu->itemCount - 1;
                }
                else
                {
                    CurrentItPos--;
                }
            }
            while (CurrentMenu->items[CurrentItPos].type == ITT_EMPTY);
            S_StartSound(NULL, sfx_switch);
            return (true);
        }
        else if (key == key_menu_activate)     // Toggle menu
        {
            // [JN] If ESC key behaviour is set to "go back":
            if (menu_esc_key)
            {
                if (CurrentMenu == &MainMenu || CurrentMenu == &Options2Menu
                ||  CurrentMenu == &LoadMenu || CurrentMenu == &SaveMenu)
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
            MN_DeactivateMenu();
            }
            return (true);
        }
        else if (key == key_menu_back)         // Go back to previous menu
        {
            id_prev_menu:
            if (CurrentMenu->prevMenu == MENU_NONE)
            {
                MN_DeactivateMenu();
            }
            else
            {
                S_StartSound(NULL, sfx_switch);
                SetMenu(CurrentMenu->prevMenu);
            }
            return (true);
        }
        else if (key == key_menu_left)       // Slider left
        {
            if (CurrentItPos != -1 && (item->type == ITT_LRFUNC1 || item->type == ITT_LRFUNC2 || item->type == ITT_SLDR || item->type == ITT_INPT) && item->func != NULL)
            {
                item->func(LEFT_DIR);
                if (item->type == ITT_LRFUNC1 || item->type == ITT_LRFUNC2)
                {
                    S_StartSound(NULL, sfx_switch);
                }
            }
            // [JN] Go to previous-left menu by pressing Left Arrow.
            if (CurrentMenu->ScrollAR || CurrentItPos == -1)
            {
                M_ScrollPages(false);
            }
            return (true);
        }
        else if (key == key_menu_right)      // Slider right
        {
            if (CurrentItPos != -1 && (item->type == ITT_LRFUNC1 || item->type == ITT_LRFUNC2 || item->type == ITT_SLDR || item->type == ITT_INPT) && item->func != NULL)
            {
                item->func(RIGHT_DIR);
                if (item->type == ITT_LRFUNC1 || item->type == ITT_LRFUNC2)
                {
                    S_StartSound(NULL, sfx_switch);
                }
            }
            // [JN] Go to next-right menu by pressing Right Arrow.
            if (CurrentMenu->ScrollAR || CurrentItPos == -1)
            {
                M_ScrollPages(true);
            }
            return (true);
        }
        // [JN] Go to previous-left menu by pressing Page Up key.
        else if (key == KEY_PGUP)
        {
            if (CurrentMenu->ScrollPG)
            {
                M_ScrollPages(false);
            }
            return (true);
        }
        // [JN] Go to next-right menu by pressing Page Down key.
        else if (key == KEY_PGDN)
        {
            if (CurrentMenu->ScrollPG)
            {
                M_ScrollPages(true);
            }
            return (true);
        }
        else if (key == key_menu_forward && CurrentItPos != -1)    // Activate item (enter)
        {
            boolean line_action = false;

            if (item->type == ITT_SETMENU)
            {
                if (item->func != NULL)
                {
                    item->func(item->option);
                }
                SetMenu(item->menu);
            }
            else if (item->func != NULL)
            {
                CurrentMenu->oldItPos = CurrentItPos;
                if (item->type == ITT_INPT)
                {
                    // [PN] Enter or left click starts typing the value.
                    M_StartNumericInput(CurrentItPos);
                    return (true);
                }
                else if (item->type == ITT_LRFUNC1 || item->type == ITT_LRFUNC2)
                {
                    item->func(RIGHT_DIR);
                    line_action = true;
                }
                else if (item->type == ITT_EFUNC)
                {
                    item->func(item->option);
                }
            }
            S_StartSound(NULL, line_action ? sfx_switch : sfx_dorcls);
            return (true);
        }
        // [crispy] delete a savegame
        else if (key == key_menu_del)
        {
            if (CurrentMenu == &LoadMenu || CurrentMenu == &SaveMenu)
            {
                if (SlotStatus[CurrentItPos])
                {
                    MenuActive = false;
                    askforquit = true;
                    if (!netgame && !demoplayback)
                    {
                        paused = true;
                    }
                    typeofask = 5;
                    S_StartSound(NULL, sfx_chat);
                }
            }
            // [PN] ...or clear bind.
            else
            if (CurrentMenu == &ID_Def_Keybinds_1 || CurrentMenu == &ID_Def_Keybinds_2
            ||  CurrentMenu == &ID_Def_Keybinds_3 || CurrentMenu == &ID_Def_Keybinds_4
            ||  CurrentMenu == &ID_Def_Keybinds_5 || CurrentMenu == &ID_Def_Keybinds_6
            ||  CurrentMenu == &ID_Def_Keybinds_7 || CurrentMenu == &ID_Def_Keybinds_8)
            {
                M_ClearBind(CurrentItPos);
            }
            return (true);
        }
        // Jump to menu item based on first letter:
        // [JN] Allow multiple jumps over menu items with
        // same first letters. This behavior is same to Doom.
        // [PN] Combined loops using a cyclic index to traverse
        // the array twice, avoiding code duplication.
        else if (charTyped != 0)
        {
            for (i = CurrentItPos + 1; i < CurrentMenu->itemCount + CurrentItPos + 1; i++)
            {
                const int index = i % CurrentMenu->itemCount;

                if (CurrentMenu->items[index].text)
                {
                    if (toupper(charTyped) == toupper(DEH_String(CurrentMenu->items[index].text)[0]))
                    {
                        CurrentItPos = index;
                        S_StartSound(NULL, sfx_switch);
                        return (true);
                    }
                }
            }
        }

        return (false);
    }
    else
    {
        // Editing file names
        // When typing a savegame name, we use the fully shifted and
        // translated input value from event->data3.
        charTyped = event->data3;

        textBuffer = &SlotText[currentSlot][slotptr];
        if (key == KEY_BACKSPACE)
        {
            if (slotptr)
            {
                *textBuffer-- = 0;
                *textBuffer = ASCII_CURSOR;
                slotptr--;
            }
            return (true);
        }
        if (key == KEY_ESCAPE)
        {
            memset(SlotText[currentSlot], 0, SLOTTEXTLEN + 2);
            M_StringCopy(SlotText[currentSlot], oldSlotText,
                         sizeof(SlotText[currentSlot]));
            SlotStatus[currentSlot]--;
            MN_DeactivateMenu();
            return (true);
        }
        if (key == KEY_ENTER)
        {
            SlotText[currentSlot][slotptr] = 0; // clear the cursor
            item = &CurrentMenu->items[CurrentItPos];
            CurrentMenu->oldItPos = CurrentItPos;
            if (item->type == ITT_EFUNC)
            {
                item->func(item->option);
                if (item->menu != MENU_NONE)
                {
                    SetMenu(item->menu);
                }
            }
            return (true);
        }
        if (slotptr < SLOTTEXTLEN && key != KEY_BACKSPACE)
        {
            if (isalpha(charTyped))
            {
                *textBuffer++ = toupper(charTyped);
                *textBuffer = ASCII_CURSOR;
                slotptr++;
                return (true);
            }
            if (isdigit(charTyped) || charTyped == ' '
              || charTyped == ',' || charTyped == '.' || charTyped == '-'
              || charTyped == '!')
            {
                *textBuffer++ = charTyped;
                *textBuffer = ASCII_CURSOR;
                slotptr++;
                return (true);
            }
        }
        return (true);
    }
    return (false);
}

//---------------------------------------------------------------------------
//
// PROC MN_ActivateMenu
//
//---------------------------------------------------------------------------

void MN_ActivateMenu(void)
{
    if (MenuActive)
    {
        return;
    }

    // [PN] Preserve pause state from before opening menu.
    // Do not overwrite while returning from confirmation prompts.
    // This behavior is same to Doom.
    if (!askforquit)
    {
        MenuWasPaused = paused;
    }
    MenuActive = true;
    FileMenuKeySteal = false;
    MenuTime = 0;
    CurrentMenu = &MainMenu;
    M_Reset_Line_Glow();
    CurrentItPos = CurrentMenu->oldItPos;
    // [JN] Update mouse cursor position.
    M_ID_MenuMouseControl();
    if (!netgame && !demoplayback)
    {
        paused = true;
    }
    S_StartSound(NULL, sfx_dorcls);
    slottextloaded = false;     //reload the slot text, when needed
    // [JN] Disallow menu items highlighting initially to prevent
    // cursor jumping. It will be allowed by mouse movement.
    menu_mouse_allow = false;
}

//---------------------------------------------------------------------------
//
// PROC MN_DeactivateMenu
//
//---------------------------------------------------------------------------

static void MN_DeactivateMenu(void)
{
    M_StopNumericInput();

    const boolean wasMenuActive = MenuActive;

    if (CurrentMenu != NULL)
    {
        M_Reset_Line_Glow();
        CurrentMenu->oldItPos = CurrentItPos;
    }
    MenuActive = false;
    if (FileMenuKeySteal)
    {
        I_StopTextInput();
    }
    if (wasMenuActive && !netgame && !demoplayback)
    {
        paused = MenuWasPaused;
    }
    // [JN] Do not play closing menu sound on quick save/loading actions.
    // Quick save playing it separatelly, quick load doesn't need it at all.
    if (!quicksave && !quickload)
    {
        S_StartSound(NULL, sfx_dorcls);
    }
    // [JN] Hide cursor on closing menu.
    menu_mouse_allow = false;
}

//---------------------------------------------------------------------------
//
// PROC MN_DrawInfo
//
//---------------------------------------------------------------------------

void MN_DrawInfo(void)
{
    lumpindex_t lumpindex; // [crispy]

    I_SetPalette(0);

    // [crispy] Refactor to allow for use of V_DrawFullscreenRawOrPatch

    switch (InfoType)
    {
        case 1:
            lumpindex = W_GetNumForName("HELP1");
            break;

        case 2:
            lumpindex = W_GetNumForName("HELP2");
            break;

        case 3:
            lumpindex = W_GetNumForName("CREDIT");
            break;

        default:
            lumpindex = W_GetNumForName("TITLE");
            break;
    }

    V_DrawFullscreenRawOrPatch(lumpindex);

    // [JN] Always refresh statbar while drawing full screen graphics.
    SB_ForceRedraw();

//      V_DrawPatch(0, 0, W_CacheLumpNum(W_GetNumForName("TITLE")+InfoType,
//              PU_CACHE));
}


//---------------------------------------------------------------------------
//
// PROC SetMenu
//
//---------------------------------------------------------------------------

static void SetMenu(MenuType_t menu)
{
    M_StopNumericInput();

    CurrentMenu->oldItPos = CurrentItPos;
    CurrentMenu = Menus[menu];
    M_Reset_Line_Glow();
    CurrentItPos = CurrentMenu->oldItPos;
    // [JN] Update mouse cursor position.
    M_ID_MenuMouseControl();
}

//---------------------------------------------------------------------------
//
// PROC DrawSlider
//
//---------------------------------------------------------------------------

static void DrawSlider(const Menu_t *const menu, int item, int width, int slot, boolean bigspacing, int itemPos)
{
    int x;
    int y;
    int x2;
    int count;

    x = menu->x + 24;
    y = menu->y + 2 + (item * (bigspacing ? ITEM_HEIGHT : ID_MENU_LINEHEIGHT_SMALL));

    // [JN] Highlight active slider and gem.
    dp_translation = (itemPos == CurrentItPos && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;

    V_DrawShadowedPatchOptional(x - 32, y, 1, W_CacheLumpName(DEH_String("M_SLDLT"), PU_CACHE));
    for (x2 = x, count = width; count--; x2 += 8)
    {
        V_DrawShadowedPatchOptional(x2, y, 1, W_CacheLumpName(DEH_String(count & 1 ? "M_SLDMD1" : "M_SLDMD2"), PU_CACHE));
    }
    V_DrawShadowedPatchOptional(x2, y, 1, W_CacheLumpName(DEH_String("M_SLDRT"), PU_CACHE));

    // [JN] Prevent gem go out of slider bounds.
    if (slot > width - 1)
    {
        slot = width - 1;
    }

    V_DrawPatch(x + 4 + slot * 8, y + 7,
                W_CacheLumpName(DEH_String("M_SLDKB"), PU_CACHE));

    dp_translation = NULL;
}

// [PN] Same slider, but the gem advances in smaller steps, so the widget can
// offer more positions than it has cells.
static void DrawSliderFine(const Menu_t *const menu, int item, int width, int slot, int step, boolean bigspacing, int itemPos)
{
    int x;
    int y;
    int x2;
    int count;

    x = menu->x + 24;
    y = menu->y + 2 + (item * (bigspacing ? ITEM_HEIGHT : ID_MENU_LINEHEIGHT_SMALL));

    // [JN] Highlight active slider and gem.
    dp_translation = (itemPos == CurrentItPos && menu_highlight) ? cr[CR_MENU_BRIGHT2] : NULL;

    V_DrawShadowedPatchOptional(x - 32, y, 1, W_CacheLumpName(DEH_String("M_SLDLT"), PU_CACHE));
    for (x2 = x, count = width; count--; x2 += 8)
    {
        V_DrawShadowedPatchOptional(x2, y, 1, W_CacheLumpName(DEH_String(count & 1 ? "M_SLDMD1" : "M_SLDMD2"), PU_CACHE));
    }
    V_DrawShadowedPatchOptional(x2, y, 1, W_CacheLumpName(DEH_String("M_SLDRT"), PU_CACHE));

    // [PN] Prevent gem go out of slider bounds.
    const int maxslot = (width * 8) / step - 1;

    if (slot < 0)
    {
        slot = 0;
    }
    if (slot > maxslot)
    {
        slot = maxslot;
    }

    V_DrawPatch(x + 4 + slot * step, y + 7,
                W_CacheLumpName(DEH_String("M_SLDKB"), PU_CACHE));

    dp_translation = NULL;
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
        MN_DrTextACentered(string, 170, cr[CR_GRAY]);
        MN_DrTextA("PGUP", ID_MENU_LEFTOFFSET, 180, cr[CR_GRAY]);
        MN_DrTextACentered(M_StringJoin(pagenum, NULL), 180, cr[CR_GRAY]);
        MN_DrTextA("PGDN", M_ItemRightAlign("PGDN"), 180, cr[CR_GRAY]);
    }
    else
    {
        MN_DrTextACentered(string, 180, cr[CR_GRAY]);
    }
}

// -----------------------------------------------------------------------------
// M_DrawGamepadPagesFooter
//  Draw footer for gamepad settings pages with 2-page numeration.
// -----------------------------------------------------------------------------

static void M_DrawGamepadPagesFooter (const char *pagenum)
{
    MN_DrTextA("PGUP", ID_MENU_LEFTOFFSET, 180, cr[CR_GRAY]);
    MN_DrTextACentered(M_StringJoin("PAGE ", pagenum, "/2", NULL), 180, cr[CR_GRAY]);
    MN_DrTextA("PGDN", M_ItemRightAlign("PGDN"), 180, cr[CR_GRAY]);
}


const input_action_t input_actions[] =
{
    // Page 1
    { INPUT_UP,          "input_up",          &ID_Def_Keybinds_1, 0,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 'w'            }, { INPUT_TYPE_MOUSE,   2 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_DOWN,        "input_down",        &ID_Def_Keybinds_1, 1,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 's'            }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_LEFT,        "input_left",        &ID_Def_Keybinds_1, 2,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_LEFTARROW  }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_RIGHT,       "input_right",       &ID_Def_Keybinds_1, 3,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_RIGHTARROW }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_STRAFELEFT,  "input_strafeleft",  &ID_Def_Keybinds_1, 4,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 'a'            }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_STRAFERIGHT, "input_straferight", &ID_Def_Keybinds_1, 5,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 'd'            }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_STRAFE,      "input_strafe",      &ID_Def_Keybinds_1, 6,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_RALT       }, { INPUT_TYPE_MOUSE,   1 }, { INPUT_TYPE_GAMEPAD, 1 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SPEED,       "input_speed",       &ID_Def_Keybinds_1, 7,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_RSHIFT     }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_180TURN,     "input_180turn",     &ID_Def_Keybinds_1, 8,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0             }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_FIRE,        "input_fire",        &ID_Def_Keybinds_1, 10, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_RCTRL      }, { INPUT_TYPE_MOUSE,   0 }, { INPUT_TYPE_GAMEPAD, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_USE,         "input_use",         &ID_Def_Keybinds_1, 11, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, ' '            }, { INPUT_TYPE_GAMEPAD, 2 }, { INPUT_TYPE_NONE,    0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 2
    { INPUT_LOOKUP,      "input_lookup",      &ID_Def_Keybinds_2, 0,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_PGDN  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_LOOKDOWN,    "input_lookdown",    &ID_Def_Keybinds_2, 1,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_DEL   }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_LOOKCENTER,  "input_lookcenter",  &ID_Def_Keybinds_2, 2,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_END   }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_FLYUP,       "input_flyup",       &ID_Def_Keybinds_2, 4,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_PGUP  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_FLYDOWN,     "input_flydown",     &ID_Def_Keybinds_2, 5,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_INS   }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_FLYCENTER,   "input_flycenter",   &ID_Def_Keybinds_2, 6,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_HOME  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_INVLEFT,     "input_invleft",     &ID_Def_Keybinds_2, 8,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '['       }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_INVRIGHT,    "input_invright",    &ID_Def_Keybinds_2, 9,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, ']'       }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_USEARTIFACT, "input_useartifact", &ID_Def_Keybinds_2, 10, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_ENTER }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 3
    { INPUT_AUTORUN,       "input_autorun",       &ID_Def_Keybinds_3, 0,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_CAPSLOCK }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MOUSE_LOOK,    "input_mouse_look",    &ID_Def_Keybinds_3, 1,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_NOVERT,        "input_novert",        &ID_Def_Keybinds_3, 2,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_PREVLEVEL,     "input_prevlevel",     &ID_Def_Keybinds_3, 4,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_RELOADLEVEL,   "input_reloadlevel",   &ID_Def_Keybinds_3, 5,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_NEXTLEVEL,     "input_nextlevel",     &ID_Def_Keybinds_3, 6,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_DEMOSPEED,     "input_demospeed",     &ID_Def_Keybinds_3, 7,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_FLIP_LEVELS,   "input_flip_levels",   &ID_Def_Keybinds_3, 8,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WIDGET_ENABLE, "input_widget_enable", &ID_Def_Keybinds_3, 9,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SPECTATOR,     "input_spectator",     &ID_Def_Keybinds_3, 11, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_FREEZE,        "input_freeze",        &ID_Def_Keybinds_3, 12, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_NOTARGET,      "input_notarget",      &ID_Def_Keybinds_3, 13, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_BUDDHA,        "input_buddha",        &ID_Def_Keybinds_3, 14, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0           }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 4
    { INPUT_SHORTTICS,   "input_shorttics",   &ID_Def_Keybinds_4, 0,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SPEED_UP,    "input_speed_up",    &ID_Def_Keybinds_4, 1,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SPEED_DOWN,  "input_speed_down",  &ID_Def_Keybinds_4, 2,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SPEED_RESET, "input_speed_reset", &ID_Def_Keybinds_4, 3,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_REWIND,      "input_rewind",      &ID_Def_Keybinds_4, 4,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON1,     "input_weapon1",     &ID_Def_Keybinds_4, 6,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '1' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON2,     "input_weapon2",     &ID_Def_Keybinds_4, 7,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '2' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON3,     "input_weapon3",     &ID_Def_Keybinds_4, 8,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '3' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON4,     "input_weapon4",     &ID_Def_Keybinds_4, 9,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '4' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON5,     "input_weapon5",     &ID_Def_Keybinds_4, 10, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '5' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON6,     "input_weapon6",     &ID_Def_Keybinds_4, 11, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '6' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_WEAPON7,     "input_weapon7",     &ID_Def_Keybinds_4, 12, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, '7' }, { INPUT_TYPE_NONE,     0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_PREVWEAPON,  "input_prevweapon",  &ID_Def_Keybinds_4, 13, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_MOUSE, 4 }, { INPUT_TYPE_GAMEPAD,  9 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_NEXTWEAPON,  "input_nextweapon",  &ID_Def_Keybinds_4, 14, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_MOUSE, 3 }, { INPUT_TYPE_GAMEPAD, 10 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 5
    { INPUT_ARTI_QUARTZ,       "input_arti_quartz",       &ID_Def_Keybinds_5, 0, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_URN,          "input_arti_urn",          &ID_Def_Keybinds_5, 1, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_BOMB,         "input_arti_bomb",         &ID_Def_Keybinds_5, 2, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_TOME,         "input_arti_tome",         &ID_Def_Keybinds_5, 3, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 127 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_RING,         "input_arti_ring",         &ID_Def_Keybinds_5, 4, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_CHAOSDEVICE,  "input_arti_chaosdevice",  &ID_Def_Keybinds_5, 5, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_SHADOWSPHERE, "input_arti_shadowsphere", &ID_Def_Keybinds_5, 6, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_WINGS,        "input_arti_wings",        &ID_Def_Keybinds_5, 7, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_TORCH,        "input_arti_torch",        &ID_Def_Keybinds_5, 8, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_ARTI_MORPH,        "input_arti_morph",        &ID_Def_Keybinds_5, 9, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 6
    { INPUT_MAP_TOGGLE,    "input_map_toggle",    &ID_Def_Keybinds_6, 0,  INPUT_GROUP_GLOBAL,  { { INPUT_TYPE_KEY, KEY_TAB }, { INPUT_TYPE_GAMEPAD,      3 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_MINI,      "input_map_mini",      &ID_Def_Keybinds_6, 1,  INPUT_GROUP_GLOBAL,  { { INPUT_TYPE_NONE, 0      }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_ZOOMIN,    "input_map_zoomin",    &ID_Def_Keybinds_6, 2,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, '='     }, { INPUT_TYPE_KEY,  KEYP_PLUS }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_ZOOMOUT,   "input_map_zoomout",   &ID_Def_Keybinds_6, 3,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, '-'     }, { INPUT_TYPE_KEY, KEYP_MINUS }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_MAXZOOM,   "input_map_maxzoom",   &ID_Def_Keybinds_6, 4,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, '0'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_FOLLOW,    "input_map_follow",    &ID_Def_Keybinds_6, 5,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'f'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_ROTATE,    "input_map_rotate",    &ID_Def_Keybinds_6, 6,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'r'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_OVERLAY,   "input_map_overlay",   &ID_Def_Keybinds_6, 7,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'o'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_MOUSEPAN,  "input_map_mousepan",  &ID_Def_Keybinds_6, 8,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_NONE, 0      }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_HIGHLIGHT, "input_map_highlight", &ID_Def_Keybinds_6, 9,  INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'h'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_GRID,      "input_map_grid",      &ID_Def_Keybinds_6, 10, INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'g'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_MARK,      "input_map_mark",      &ID_Def_Keybinds_6, 11, INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'm'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MAP_CLEARMARK, "input_map_clearmark", &ID_Def_Keybinds_6, 12, INPUT_GROUP_AUTOMAP, { { INPUT_TYPE_KEY, 'c'     }, { INPUT_TYPE_NONE,         0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 7
    { INPUT_MENU_HELP,     "input_menu_help",     &ID_Def_Keybinds_7, 0,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F1  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_SAVE,     "input_menu_save",     &ID_Def_Keybinds_7, 1,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F2  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_LOAD,     "input_menu_load",     &ID_Def_Keybinds_7, 2,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F3  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_VOLUME,   "input_menu_volume",   &ID_Def_Keybinds_7, 3,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F4  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_DETAIL,   "input_menu_detail",   &ID_Def_Keybinds_7, 4,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F5  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_QSAVE,    "input_menu_qsave",    &ID_Def_Keybinds_7, 5,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F6  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_ENDGAME,  "input_menu_endgame",  &ID_Def_Keybinds_7, 6,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F7  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_MESSAGES, "input_menu_messages", &ID_Def_Keybinds_7, 7,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F8  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_QLOAD,    "input_menu_qload",    &ID_Def_Keybinds_7, 8,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F9  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_QUIT,     "input_menu_quit",     &ID_Def_Keybinds_7, 9,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F10 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_GAMMAD,   "input_menu_gammad",   &ID_Def_Keybinds_7, 10, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0      }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_GAMMA,    "input_menu_gamma",    &ID_Def_Keybinds_7, 11, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F11 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SPY,           "input_spy",           &ID_Def_Keybinds_7, 12, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_F12 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    // Page 8
    { INPUT_PAUSE,            "input_pause",            &ID_Def_Keybinds_8, 0,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_PAUSE  }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_SCREENSHOT,  "input_menu_screenshot",  &ID_Def_Keybinds_8, 1,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, KEY_PRTSCR }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MENU_CLEANSHOT,   "input_menu_cleanshot",   &ID_Def_Keybinds_8, 2,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0         }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MESSAGE_REFRESH,  "input_message_refresh",  &ID_Def_Keybinds_8, 3,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0         }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_DEMO_QUIT,        "input_demo_quit",        &ID_Def_Keybinds_8, 4,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 'q'        }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_SWITCH_OST,       "input_switch_ost",       &ID_Def_Keybinds_8, 5,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0         }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MULTI_MSG,        "input_multi_msg",        &ID_Def_Keybinds_8, 7,  INPUT_GROUP_GLOBAL, { { INPUT_TYPE_KEY, 't'        }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MULTI_MSGPLAYER1, "input_multi_msgplayer1", &ID_Def_Keybinds_8, 8,  INPUT_GROUP_CHAT,   { { INPUT_TYPE_KEY, 'g'        }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MULTI_MSGPLAYER2, "input_multi_msgplayer2", &ID_Def_Keybinds_8, 9,  INPUT_GROUP_CHAT,   { { INPUT_TYPE_KEY, 'y'        }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MULTI_MSGPLAYER3, "input_multi_msgplayer3", &ID_Def_Keybinds_8, 10, INPUT_GROUP_CHAT,   { { INPUT_TYPE_KEY, 'r'        }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
    { INPUT_MULTI_MSGPLAYER4, "input_multi_msgplayer4", &ID_Def_Keybinds_8, 11, INPUT_GROUP_CHAT,   { { INPUT_TYPE_KEY, 'b'        }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 }, { INPUT_TYPE_NONE, 0 } } },
};

const int input_action_count = sizeof(input_actions) / sizeof(input_actions[0]);

// -----------------------------------------------------------------------------
// M_StartBind
//  Start capturing input for the selected action.
// -----------------------------------------------------------------------------

static void M_StartBind (int action)
{
    I_Input_BeginCapture(action);
}

// -----------------------------------------------------------------------------
// M_ClearBind
//  Clear all bindings of the action on the line where cursor is placed.
// -----------------------------------------------------------------------------

static void M_ClearBind (int item_On)
{
    const int action = I_Input_FindByMenuItem(CurrentMenu, item_On);

    if (action != -1)
        I_Input_ClearAction(action);
}

// -----------------------------------------------------------------------------
// M_ResetBinds
//  Reset all keyboard, mouse and gamepad bindings to defaults.
// -----------------------------------------------------------------------------

static void M_ResetBinds (void)
{
    I_Input_ResetDefaults();
}

// -----------------------------------------------------------------------------
// M_DrawBindKey
//  Draw all bindings of an action as a comma-separated list.
// -----------------------------------------------------------------------------

static void M_DrawBindKey (int itemNum, int yPos, int key1, int key2)
{
    const int action = I_Input_FindByMenuItem(CurrentMenu, itemNum);
    const char *text = (action != -1) ? I_Input_ActionDisplayRaven(action) : "---";
    const boolean empty = (action == -1) || I_Input_ActionEmpty(action);
    const boolean capturing = (action != -1) && I_Input_IsCapturingAction(action);

    (void) key1;
    (void) key2;

    MN_DrTextAGlow(text, M_ItemRightAlign(text), yPos,
        CurrentItPos == itemNum && capturing ? cr[CR_YELLOW] : (empty ? cr[CR_RED] : cr[CR_GREEN]),
        CurrentItPos == itemNum && capturing ? cr[CR_YELLOW_BRIGHT] : (empty ? cr[CR_RED_BRIGHT] : cr[CR_GREEN_BRIGHT]),
        LINE_ALPHA(itemNum));
}
