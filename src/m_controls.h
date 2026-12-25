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
// DESCRIPTION:
//  Controls: fixed keys, settings and unified action-based input bindings
//  (shared by Doom, Heretic and Hexen).
//

#pragma once

#include "doomtype.h"
#include "d_event.h"


//
// Fixed special keys, not available for rebinding.
//

extern const int key_menu_activate;
extern const int key_menu_up;
extern const int key_menu_down;
extern const int key_menu_left;
extern const int key_menu_right;
extern const int key_menu_back;
extern const int key_menu_forward;
extern const int key_menu_confirm;
extern const int key_menu_abort;
extern const int key_menu_incscreen;
extern const int key_menu_decscreen;
extern const int key_menu_del;

// Fixed automap pan keys.
extern const int key_map_north;
extern const int key_map_south;
extern const int key_map_east;
extern const int key_map_west;

//
// Settings.
//

extern int always_run;
extern int mouse_dclick_use;
extern int ctrl_noartiskip;

//
// Unified action-based input bindings (shared by Doom, Heretic and Hexen).
//

// Shared action identifiers.  Each game's input_actions[] table uses
// the subset relevant to that game.

typedef enum
{
    INPUT_180TURN = 1,
    INPUT_ARTI_ALL = 2,
    INPUT_ARTI_BLASTRADIUS = 3,
    INPUT_ARTI_BOMB = 4,
    INPUT_ARTI_BOOTS = 5,
    INPUT_ARTI_BRACERS = 6,
    INPUT_ARTI_CHAOSDEVICE = 7,
    INPUT_ARTI_EGG = 8,
    INPUT_ARTI_HEALTH = 9,
    INPUT_ARTI_INCANT = 10,
    INPUT_ARTI_INVULNERABILITY = 11,
    INPUT_ARTI_KRATER = 12,
    INPUT_ARTI_MORPH = 13,
    INPUT_ARTI_POISONBAG = 14,
    INPUT_ARTI_QUARTZ = 15,
    INPUT_ARTI_RING = 16,
    INPUT_ARTI_SERVANT = 17,
    INPUT_ARTI_SHADOWSPHERE = 18,
    INPUT_ARTI_TELEPORT = 19,
    INPUT_ARTI_TELEPORTOTHER = 20,
    INPUT_ARTI_TOME = 21,
    INPUT_ARTI_TORCH = 22,
    INPUT_ARTI_URN = 23,
    INPUT_ARTI_WINGS = 24,
    INPUT_AUTORUN = 25,
    INPUT_BUDDHA = 26,
    INPUT_DEMOSPEED = 27,
    INPUT_DEMO_QUIT = 28,
    INPUT_DOWN = 29,
    INPUT_FIRE = 30,
    INPUT_FLIP_LEVELS = 31,
    INPUT_FLYCENTER = 32,
    INPUT_FLYDOWN = 33,
    INPUT_FLYUP = 34,
    INPUT_FREEZE = 35,
    INPUT_INVLEFT = 36,
    INPUT_INVRIGHT = 37,
    INPUT_JUMP = 38,
    INPUT_LEFT = 39,
    INPUT_LOOKCENTER = 40,
    INPUT_LOOKDOWN = 41,
    INPUT_LOOKUP = 42,
    INPUT_MAP_CLEARMARK = 43,
    INPUT_MAP_FOLLOW = 44,
    INPUT_MAP_GRID = 45,
    INPUT_MAP_HIGHLIGHT = 46,
    INPUT_MAP_MARK = 47,
    INPUT_MAP_MAXZOOM = 48,
    INPUT_MAP_MINI = 49,
    INPUT_MAP_MOUSEPAN = 50,
    INPUT_MAP_OVERLAY = 51,
    INPUT_MAP_ROTATE = 52,
    INPUT_MAP_TOGGLE = 53,
    INPUT_MAP_ZOOMIN = 54,
    INPUT_MAP_ZOOMOUT = 55,
    INPUT_MENU_CLEANSHOT = 56,
    INPUT_MENU_DETAIL = 57,
    INPUT_MENU_ENDGAME = 58,
    INPUT_MENU_GAMMA = 59,
    INPUT_MENU_GAMMAD = 60,
    INPUT_MENU_HELP = 61,
    INPUT_MENU_LOAD = 62,
    INPUT_MENU_MESSAGES = 63,
    INPUT_MENU_QLOAD = 64,
    INPUT_MENU_QSAVE = 65,
    INPUT_MENU_QUIT = 66,
    INPUT_MENU_SAVE = 67,
    INPUT_MENU_SCREENSHOT = 68,
    INPUT_MENU_VOLUME = 69,
    INPUT_MESSAGE_REFRESH = 70,
    INPUT_MOUSE_LOOK = 71,
    INPUT_MULTI_MSG = 72,
    INPUT_MULTI_MSGPLAYER1 = 73,
    INPUT_MULTI_MSGPLAYER2 = 74,
    INPUT_MULTI_MSGPLAYER3 = 75,
    INPUT_MULTI_MSGPLAYER4 = 76,
    INPUT_MULTI_MSGPLAYER5 = 77,
    INPUT_MULTI_MSGPLAYER6 = 78,
    INPUT_MULTI_MSGPLAYER7 = 79,
    INPUT_MULTI_MSGPLAYER8 = 80,
    INPUT_NEXTLEVEL = 81,
    INPUT_NEXTWEAPON = 82,
    INPUT_NOTARGET = 83,
    INPUT_NOVERT = 84,
    INPUT_PAUSE = 85,
    INPUT_PREVLEVEL = 86,
    INPUT_PREVWEAPON = 87,
    INPUT_RELOADLEVEL = 88,
    INPUT_REWIND = 89,
    INPUT_RIGHT = 90,
    INPUT_SHORTTICS = 91,
    INPUT_SPECTATOR = 92,
    INPUT_SPEED = 93,
    INPUT_SPEED_DOWN = 94,
    INPUT_SPEED_RESET = 95,
    INPUT_SPEED_UP = 96,
    INPUT_SPY = 97,
    INPUT_STRAFE = 98,
    INPUT_STRAFELEFT = 99,
    INPUT_STRAFERIGHT = 100,
    INPUT_SWITCH_OST = 101,
    INPUT_UP = 102,
    INPUT_USE = 103,
    INPUT_USEARTIFACT = 104,
    INPUT_WEAPON1 = 105,
    INPUT_WEAPON2 = 106,
    INPUT_WEAPON3 = 107,
    INPUT_WEAPON4 = 108,
    INPUT_WEAPON5 = 109,
    INPUT_WEAPON6 = 110,
    INPUT_WEAPON7 = 111,
    INPUT_WEAPON8 = 112,
    INPUT_WIDGET_ENABLE = 113,
} input_action_id_t;

#define INPUT_MAX_BINDS     5
#define INPUT_MAX_ACTIONS   1024

typedef enum
{
    INPUT_TYPE_NONE,
    INPUT_TYPE_KEY,
    INPUT_TYPE_MOUSE,
    INPUT_TYPE_GAMEPAD,
} input_type_t;

typedef enum
{
    INPUT_GROUP_GLOBAL,
    INPUT_GROUP_AUTOMAP,
    INPUT_GROUP_CHAT,
} input_group_t;

typedef struct
{
    unsigned char type;
    int value;
} input_bind_t;

typedef struct
{
    int id;
    const char *config_name;
    const void *menu;
    int menu_item;
    unsigned char group;
    input_bind_t defaults[INPUT_MAX_BINDS];
} input_action_t;

extern const input_action_t input_actions[];
extern const int input_action_count;

// Physical device state, supplied by each game's g_game.c.

boolean G_KeyHeld(int key);
boolean G_MouseHeld(int button);
boolean G_JoyHeld(int button);

// Lifecycle and configuration.

void M_BindControls (void);
void I_Input_Init(void);
void I_Input_BindVariables(void);
void I_Input_ResetDefaults(void);
void I_Input_ClearAction(int action);
void I_Input_ParseConfig(int action, const char *value);
void I_Input_FormatConfig(int action, char *buf, size_t buflen);

// Binding menu helpers.

boolean I_Input_IsCapturing(void);
boolean I_Input_IsCapturingAction(int action);
void I_Input_BeginCapture(int action);
void I_Input_CancelCapture(void);
boolean I_Input_CaptureEvent(const event_t *ev);
int I_Input_FindByMenuItem(const void *menu, int item);

boolean I_Input_ActionEmpty(int action);
boolean I_Input_ActionMouseActive(int action);
const char *I_Input_ActionDisplay(int action);
const char *I_Input_ActionDisplayRaven(int action);

// Runtime input state.

void I_Input_TrackEvent(const event_t *ev);
boolean I_Input_Active(int action);
boolean I_Input_Activated(int action);
boolean I_Input_Deactivated(int action);
void I_Input_Consume(int action);
