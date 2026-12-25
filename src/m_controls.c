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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "doomtype.h"
#include "doomkeys.h"
#include "i_joystick.h"
#include "m_config.h"
#include "m_controls.h"
#include "m_misc.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>  // [JN] RegisterHotKey
#endif

//
// Fixed special keys.
//

const int key_menu_activate  = KEY_ESCAPE;
const int key_menu_up        = KEY_UPARROW;
const int key_menu_down      = KEY_DOWNARROW;
const int key_menu_left      = KEY_LEFTARROW;
const int key_menu_right     = KEY_RIGHTARROW;
const int key_menu_back      = KEY_BACKSPACE;
const int key_menu_forward   = KEY_ENTER;
const int key_menu_confirm   = 'y';
const int key_menu_abort     = 'n';
const int key_menu_incscreen = KEY_EQUALS;
const int key_menu_decscreen = KEY_MINUS;
const int key_menu_del       = KEY_DEL;

const int key_map_north      = KEY_UPARROW;
const int key_map_south      = KEY_DOWNARROW;
const int key_map_east       = KEY_RIGHTARROW;
const int key_map_west       = KEY_LEFTARROW;

//
// Settings.
//

int always_run        = 1;
int mouse_dclick_use  = 1;
int ctrl_noartiskip   = 0;


//
// Unified action bindings.
//

typedef struct
{
    int key;
    const char *name;
} input_key_name_t;

static const input_key_name_t input_key_names[] = KEY_NAMES_ARRAY;
static const input_key_name_t input_key_names_raven[] = KEY_NAMES_ARRAY_RAVEN;

#ifdef INTER_NETGAME
// [PN] The standalone netgame launcher links the config and controls modules,
// but has no game action table.  Keep the shared module self-contained there:
// an empty action list and inert physical-state probes.
const input_action_t input_actions[] =
{
    { 0, NULL, NULL, 0, INPUT_GROUP_GLOBAL, { { INPUT_TYPE_NONE, 0 } } }
};
const int input_action_count = 0;

boolean G_KeyHeld(int key)
{
    (void) key;
    return false;
}

boolean G_MouseHeld(int button)
{
    (void) button;
    return false;
}

boolean G_JoyHeld(int button)
{
    (void) button;
    return false;
}
#endif

static input_bind_t input_bindings[INPUT_MAX_ACTIONS][INPUT_MAX_BINDS];
static int input_num_binds[INPUT_MAX_ACTIONS];
static boolean input_consumed[INPUT_MAX_ACTIONS];

static int input_capture_action = -1;

static const event_t *input_event;
static unsigned int input_prev_mouse;
static unsigned int input_prev_joy;
static unsigned int input_mouse_pressed;
static unsigned int input_mouse_released;
static unsigned int input_joy_pressed;
static unsigned int input_joy_released;

static const input_action_t *I_Input_GetAction(int action)
{
    for (int i = 0; i < input_action_count; i++)
    {
        if (input_actions[i].id == action)
            return &input_actions[i];
    }
    return NULL;
}

static const char *I_Input_KeyName(int key, boolean raven)
{
    static char unknown[16];
    const input_key_name_t *names = raven ? input_key_names_raven : input_key_names;
    const size_t count = raven
        ? sizeof(input_key_names_raven) / sizeof(input_key_names_raven[0])
        : sizeof(input_key_names) / sizeof(input_key_names[0]);

    if (key == ',')
        return "COMMA";
    if (key == '\\')
        return "BACKSLASH";

    for (size_t i = 0; i < count; i++)
    {
        if (names[i].key == key)
            return names[i].name;
    }

    M_snprintf(unknown, sizeof(unknown), "KEY%d", key);
    return unknown;
}

static const char *I_Input_MouseName(int button, char *buf, size_t buflen)
{
    switch (button)
    {
        case 0: return "MBL";
        case 1: return "MBR";
        case 2: return "MBM";
        case 3: return "MWU";
        case 4: return "MWD";
        default:
            M_snprintf(buf, buflen, "MB%d", button + 1);
            return buf;
    }
}

static const char *I_Input_GamepadName(int button, char *buf, size_t buflen)
{
    switch (button)
    {
        case SDL_CONTROLLER_BUTTON_A:         return "JOYA";
        case SDL_CONTROLLER_BUTTON_B:         return "JOYB";
        case SDL_CONTROLLER_BUTTON_X:         return "JOYX";
        case SDL_CONTROLLER_BUTTON_Y:         return "JOYY";
        case SDL_CONTROLLER_BUTTON_BACK:      return "JBACK";
        case SDL_CONTROLLER_BUTTON_GUIDE:     return "JGUIDE";
        case SDL_CONTROLLER_BUTTON_START:     return "JSTART";
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "JOYLS";
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:return "JOYRS";
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  return "JOYLB";
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "JOYRB";
        case SDL_CONTROLLER_BUTTON_DPAD_UP:   return "JOYUP";
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "JOYDN";
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "JOYLF";
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:return "JOYRG";
        case GAMEPAD_BUTTON_TRIGGERLEFT:      return "JOYLT";
        case GAMEPAD_BUTTON_TRIGGERRIGHT:     return "JOYRT";
        default:
            M_snprintf(buf, buflen, "JPAD%d", button + 1);
            return buf;
    }
}

static const char *I_Input_BindName(const input_bind_t *bind, char *buf, size_t buflen, boolean raven)
{
    if (bind->type == INPUT_TYPE_KEY)
        return I_Input_KeyName(bind->value, raven);
    if (bind->type == INPUT_TYPE_MOUSE)
        return I_Input_MouseName(bind->value, buf, buflen);
    if (bind->type == INPUT_TYPE_GAMEPAD)
        return I_Input_GamepadName(bind->value, buf, buflen);
    return "NONE";
}

static boolean I_Input_BindEqual(const input_bind_t *bind, int type, int value)
{
    return bind->type == type && bind->value == value;
}

static void I_Input_RemoveAt(int action, int index)
{
    for (int i = index; i < input_num_binds[action] - 1; i++)
    {
        input_bindings[action][i] = input_bindings[action][i + 1];
    }

    if (input_num_binds[action] > 0)
    {
        input_num_binds[action]--;
        input_bindings[action][input_num_binds[action]].type = INPUT_TYPE_NONE;
        input_bindings[action][input_num_binds[action]].value = 0;
    }
}

static boolean I_Input_RemoveFromOtherActions(int action, int type, int value)
{
    const input_action_t *target = I_Input_GetAction(action);
    boolean removed = false;

    if (target == NULL)
        return false;

    for (int a = 0; a < input_action_count; a++)
    {
        const input_action_t *other = &input_actions[a];

        if (other->id == action || other->group != target->group)
            continue;

        for (int i = 0; i < input_num_binds[other->id]; )
        {
            if (I_Input_BindEqual(&input_bindings[other->id][i], type, value))
            {
                I_Input_RemoveAt(other->id, i);
                removed = true;
            }
            else
            {
                i++;
            }
        }
    }

    return removed;
}

static void I_Input_AddRaw(int action, int type, int value)
{
    const input_action_t *desc = I_Input_GetAction(action);

    if (desc == NULL)
        return;

    for (int i = 0; i < input_num_binds[action]; i++)
    {
        if (I_Input_BindEqual(&input_bindings[action][i], type, value))
            return;
    }

    if (input_num_binds[action] >= INPUT_MAX_BINDS)
        return;

    input_bindings[action][input_num_binds[action]].type = type;
    input_bindings[action][input_num_binds[action]].value = value;
    input_num_binds[action]++;
}

static void I_Input_AddMenuBind(int action, int type, int value)
{
    const input_action_t *desc = I_Input_GetAction(action);

    if (desc == NULL)
        return;

    for (int i = 0; i < input_num_binds[action]; i++)
    {
        if (I_Input_BindEqual(&input_bindings[action][i], type, value))
        {
            I_Input_RemoveAt(action, i);
            return;
        }
    }

    I_Input_RemoveFromOtherActions(action, type, value);

    if (input_num_binds[action] >= INPUT_MAX_BINDS)
        I_Input_RemoveAt(action, INPUT_MAX_BINDS - 1);

    input_bindings[action][input_num_binds[action]].type = type;
    input_bindings[action][input_num_binds[action]].value = value;
    input_num_binds[action]++;
}

void I_Input_Init(void)
{
    memset(input_bindings, 0, sizeof(input_bindings));
    memset(input_num_binds, 0, sizeof(input_num_binds));
    memset(input_consumed, 0, sizeof(input_consumed));

    input_capture_action = -1;
    input_event = NULL;
    input_prev_mouse = 0;
    input_prev_joy = 0;
    input_mouse_pressed = 0;
    input_mouse_released = 0;
    input_joy_pressed = 0;
    input_joy_released = 0;

    I_Input_ResetDefaults();
}

void I_Input_BindVariables(void)
{
    for (int i = 0; i < input_action_count; i++)
    {
        M_BindInputVariable(input_actions[i].config_name, input_actions[i].id);
    }
}

void I_Input_ResetDefaults(void)
{
    for (int a = 0; a < input_action_count; a++)
    {
        const input_action_t *desc = &input_actions[a];
        memset(input_bindings[desc->id], 0, sizeof(input_bindings[desc->id]));
        input_num_binds[desc->id] = 0;
        input_consumed[desc->id] = false;

        for (int i = 0; i < INPUT_MAX_BINDS; i++)
        {
            if (desc->defaults[i].type == INPUT_TYPE_NONE)
                break;

            input_bindings[desc->id][i] = desc->defaults[i];
            input_num_binds[desc->id]++;
        }
    }
}

void I_Input_ClearAction(int action)
{
    if (I_Input_GetAction(action) == NULL)
        return;

    memset(input_bindings[action], 0, sizeof(input_bindings[action]));
    input_num_binds[action] = 0;
    input_consumed[action] = false;
}

int I_Input_FindByMenuItem(const void *menu, int item)
{
    for (int i = 0; i < input_action_count; i++)
    {
        if (input_actions[i].menu == menu && input_actions[i].menu_item == item)
            return input_actions[i].id;
    }

    return -1;
}

boolean I_Input_ActionEmpty(int action)
{
    return I_Input_GetAction(action) != NULL && input_num_binds[action] == 0;
}

static boolean I_Input_AnyHeld(int action)
{
    for (int i = 0; i < input_num_binds[action]; i++)
    {
        const input_bind_t *b = &input_bindings[action][i];

        if (b->type == INPUT_TYPE_KEY && G_KeyHeld(b->value))
            return true;
        if (b->type == INPUT_TYPE_MOUSE && G_MouseHeld(b->value))
            return true;
        if (b->type == INPUT_TYPE_GAMEPAD && G_JoyHeld(b->value))
            return true;
    }

    return false;
}

boolean I_Input_ActionMouseActive(int action)
{
    for (int i = 0; i < input_num_binds[action]; i++)
    {
        const input_bind_t *b = &input_bindings[action][i];

        if (b->type == INPUT_TYPE_MOUSE && G_MouseHeld(b->value))
            return true;
    }

    return false;
}

boolean I_Input_Active(int action)
{
    if (I_Input_GetAction(action) == NULL)
        return false;

    if (input_consumed[action])
    {
        if (I_Input_AnyHeld(action))
            return false;
        input_consumed[action] = false;
    }

    return I_Input_AnyHeld(action);
}

void I_Input_Consume(int action)
{
    if (I_Input_GetAction(action) != NULL && I_Input_AnyHeld(action))
        input_consumed[action] = true;
}

void I_Input_TrackEvent(const event_t *ev)
{
    input_event = ev;
    input_mouse_pressed = 0;
    input_mouse_released = 0;
    input_joy_pressed = 0;
    input_joy_released = 0;

    if (ev == NULL)
        return;

    if (ev->type == ev_mouse)
    {
        const unsigned int state = (unsigned int) ev->data1;
        input_mouse_pressed = state & ~input_prev_mouse;
        input_mouse_released = input_prev_mouse & ~state;
        input_prev_mouse = state;
    }
    else if (ev->type == ev_joystick)
    {
        const unsigned int state = (unsigned int) ev->data1;
        input_joy_pressed = state & ~input_prev_joy;
        input_joy_released = input_prev_joy & ~state;
        input_prev_joy = state;
    }
}

static boolean I_Input_MatchesEvent(const input_bind_t *b, boolean release)
{
    if (input_event == NULL)
        return false;

    if (b->type == INPUT_TYPE_KEY)
    {
        return input_event->type == (release ? ev_keyup : ev_keydown)
            && input_event->data1 == b->value;
    }
    if (b->type == INPUT_TYPE_MOUSE)
    {
        if (input_event->type != ev_mouse)
            return false;

        const unsigned int mask = release ? input_mouse_released : input_mouse_pressed;
        return b->value >= 0 && b->value < 32 && (mask & (1u << b->value)) != 0;
    }
    if (b->type == INPUT_TYPE_GAMEPAD)
    {
        if (input_event->type != ev_joystick)
            return false;

        const unsigned int mask = release ? input_joy_released : input_joy_pressed;
        return b->value >= 0 && b->value < 32 && (mask & (1u << b->value)) != 0;
    }

    return false;
}

boolean I_Input_Activated(int action)
{
    for (int i = 0; i < input_num_binds[action]; i++)
    {
        if (I_Input_MatchesEvent(&input_bindings[action][i], false))
            return true;
    }

    return false;
}

boolean I_Input_Deactivated(int action)
{
    for (int i = 0; i < input_num_binds[action]; i++)
    {
        if (I_Input_MatchesEvent(&input_bindings[action][i], true))
            return true;
    }

    return false;
}

static boolean I_Input_IsNamedKey(const char *token, int *value)
{
    for (size_t i = 0; i < sizeof(input_key_names) / sizeof(input_key_names[0]); i++)
    {
        if (!strcasecmp(token, input_key_names[i].name))
        {
            *value = input_key_names[i].key;
            return true;
        }
    }

    return false;
}

static boolean I_Input_ParseToken(const char *token, input_bind_t *bind)
{
    char name[32];
    size_t i;

    for (i = 0; token[i] != '\0' && i + 1 < sizeof(name); i++)
        name[i] = (char) tolower((unsigned char) token[i]);
    name[i] = '\0';

    if (name[0] == '\0' || strcmp(name, "none") == 0)
        return false;

    // Keyboard keys, including the two names that collide with config syntax.
    if (strcmp(name, "comma") == 0)
    {
        bind->type = INPUT_TYPE_KEY;
        bind->value = ',';
        return true;
    }
    if (strcmp(name, "backslash") == 0)
    {
        bind->type = INPUT_TYPE_KEY;
        bind->value = '\\';
        return true;
    }
    // [PN] Raven games display [ and ] as ( and ); accept both spellings
    // in the config so a hand-edited value matches what the menu shows.
    if (strcmp(name, "(") == 0)
    {
        bind->type = INPUT_TYPE_KEY;
        bind->value = '[';
        return true;
    }
    if (strcmp(name, ")") == 0)
    {
        bind->type = INPUT_TYPE_KEY;
        bind->value = ']';
        return true;
    }
    if (strlen(name) == 1)
    {
        bind->type = INPUT_TYPE_KEY;
        bind->value = name[0];
        return true;
    }
    if (I_Input_IsNamedKey(token, &bind->value))
    {
        bind->type = INPUT_TYPE_KEY;
        return true;
    }

    // Mouse buttons and wheel.
    if (strcmp(name, "mbl") == 0 || strcmp(name, "lmb") == 0 || strcmp(name, "mouse1") == 0)
    {
        bind->type = INPUT_TYPE_MOUSE; bind->value = 0; return true;
    }
    if (strcmp(name, "mbr") == 0 || strcmp(name, "rmb") == 0 || strcmp(name, "mouse2") == 0)
    {
        bind->type = INPUT_TYPE_MOUSE; bind->value = 1; return true;
    }
    if (strcmp(name, "mbm") == 0 || strcmp(name, "mmb") == 0 || strcmp(name, "mouse3") == 0)
    {
        bind->type = INPUT_TYPE_MOUSE; bind->value = 2; return true;
    }
    if (strcmp(name, "mwu") == 0 || strcmp(name, "wheelup") == 0 || strcmp(name, "mouse4") == 0)
    {
        bind->type = INPUT_TYPE_MOUSE; bind->value = 3; return true;
    }
    if (strcmp(name, "mwd") == 0 || strcmp(name, "wheeldown") == 0 || strcmp(name, "mouse5") == 0)
    {
        bind->type = INPUT_TYPE_MOUSE; bind->value = 4; return true;
    }
    if (strncmp(name, "mb", 2) == 0 && isdigit((unsigned char) name[2]))
    {
        const int num = atoi(name + 2);
        if (num >= 4)
        {
            bind->type = INPUT_TYPE_MOUSE; bind->value = num - 1; return true;
        }
    }

    // Gamepad buttons.
    if (strcmp(name, "joya") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_A; return true; }
    if (strcmp(name, "joyb") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_B; return true; }
    if (strcmp(name, "joyx") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_X; return true; }
    if (strcmp(name, "joyy") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_Y; return true; }
    if (strcmp(name, "jback") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_BACK; return true; }
    if (strcmp(name, "jguide") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_GUIDE; return true; }
    if (strcmp(name, "jstart") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_START; return true; }
    if (strcmp(name, "joyls") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_LEFTSTICK; return true; }
    if (strcmp(name, "joyrs") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_RIGHTSTICK; return true; }
    if (strcmp(name, "joylb") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_LEFTSHOULDER; return true; }
    if (strcmp(name, "joyrb") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER; return true; }
    if (strcmp(name, "joyup") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_DPAD_UP; return true; }
    if (strcmp(name, "joydn") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_DPAD_DOWN; return true; }
    if (strcmp(name, "joylf") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_DPAD_LEFT; return true; }
    if (strcmp(name, "joyrg") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; return true; }
    if (strcmp(name, "joylt") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = GAMEPAD_BUTTON_TRIGGERLEFT; return true; }
    if (strcmp(name, "joyrt") == 0) { bind->type = INPUT_TYPE_GAMEPAD; bind->value = GAMEPAD_BUTTON_TRIGGERRIGHT; return true; }
    if (strncmp(name, "jpad", 4) == 0 && isdigit((unsigned char) name[4]))
    {
        const int num = atoi(name + 4);
        if (num >= 1)
        {
            bind->type = INPUT_TYPE_GAMEPAD; bind->value = num - 1; return true;
        }
    }

    return false;
}

void I_Input_ParseConfig(int action, const char *value)
{
    char *copy;
    char *token;

    if (I_Input_GetAction(action) == NULL)
        return;

    I_Input_ClearAction(action);

    if (value == NULL || value[0] == '\0')
        return;

    copy = M_StringDuplicate(value);

    for (token = strtok(copy, ","); token != NULL; token = strtok(NULL, ","))
    {
        input_bind_t bind;

        while (*token != '\0' && isspace((unsigned char) *token))
            token++;
        {
            char *end = token + strlen(token);
            while (end > token && isspace((unsigned char) end[-1]))
                *--end = '\0';
        }

        if (I_Input_ParseToken(token, &bind))
            I_Input_AddRaw(action, bind.type, bind.value);
    }

    free(copy);
}

void I_Input_FormatConfig(int action, char *buf, size_t buflen)
{
    char namebuf[32];
    size_t len = 0;

    if (buf == NULL || buflen == 0)
        return;

    buf[0] = '\0';

    for (int i = 0; i < input_num_binds[action]; i++)
    {
        const char *name = I_Input_BindName(&input_bindings[action][i],
                                          namebuf, sizeof(namebuf), false);

        if (len > 0 && len + 2 < buflen)
        {
            buf[len++] = ',';
            buf[len++] = ' ';
            buf[len] = '\0';
        }
        if (len < buflen - 1)
        {
            M_snprintf(buf + len, buflen - len, "%s", name);
            len = strlen(buf);
        }
    }

    if (len == 0)
        M_snprintf(buf, buflen, "NONE");
}

static const char *I_Input_FormatDisplay(int action, boolean raven)
{
    static char buf[128];
    char namebuf[32];
    size_t len = 0;

    if (I_Input_GetAction(action) == NULL)
        return "---";

    if (input_capture_action == action)
        return "?";

    buf[0] = '\0';

    for (int i = 0; i < input_num_binds[action]; i++)
    {
        const char *name = I_Input_BindName(&input_bindings[action][i],
                                          namebuf, sizeof(namebuf), raven);

        if (len > 0 && len + 2 < sizeof(buf))
        {
            buf[len++] = ',';
            buf[len++] = ' ';
            buf[len] = '\0';
        }
        if (len < sizeof(buf) - 1)
        {
            M_snprintf(buf + len, sizeof(buf) - len, "%s", name);
            len = strlen(buf);
        }
    }

    if (len == 0)
        return "---";

    return buf;
}

const char *I_Input_ActionDisplay(int action)
{
    return I_Input_FormatDisplay(action, false);
}

const char *I_Input_ActionDisplayRaven(int action)
{
    return I_Input_FormatDisplay(action, true);
}

void I_Input_BeginCapture(int action)
{
    if (I_Input_GetAction(action) != NULL)
        input_capture_action = action;
}

void I_Input_CancelCapture(void)
{
    input_capture_action = -1;
}

boolean I_Input_IsCapturing(void)
{
    return input_capture_action != -1;
}

boolean I_Input_IsCapturingAction(int action)
{
    return input_capture_action == action;
}

boolean I_Input_CaptureEvent(const event_t *ev)
{
    if (input_capture_action == -1 || ev == NULL)
        return false;

    if (ev->type == ev_keydown)
    {
        if (ev->data1 == KEY_ESCAPE)
        {
            I_Input_CancelCapture();
            return true;
        }

        if (ev->data1 != 0)
        {
            I_Input_AddMenuBind(input_capture_action, INPUT_TYPE_KEY, ev->data1);
            I_Input_CancelCapture();
        }
        return true;
    }

    if (ev->type == ev_mouse && input_mouse_pressed != 0)
    {
        for (int b = 0; b < 32; b++)
        {
            if (input_mouse_pressed & (1u << b))
            {
                I_Input_AddMenuBind(input_capture_action, INPUT_TYPE_MOUSE, b);
                I_Input_CancelCapture();
                break;
            }
        }
        return true;
    }

    if (ev->type == ev_joystick && input_joy_pressed != 0)
    {
        for (int b = 0; b < 32; b++)
        {
            if (input_joy_pressed & (1u << b))
            {
                I_Input_AddMenuBind(input_capture_action, INPUT_TYPE_GAMEPAD, b);
                I_Input_CancelCapture();
                break;
            }
        }
        return true;
    }

    return true;
}


//
// Initialize unified action bindings and bind settings.
//

void M_BindControls (void)
{
    // [PN] Initialize unified action bindings before loading the config.
    I_Input_Init();
    I_Input_BindVariables();

    M_BindIntVariable("always_run",       &always_run);
    M_BindIntVariable("mouse_dclick_use", &mouse_dclick_use);
    M_BindIntVariable("ctrl_noartiskip",  &ctrl_noartiskip);

#ifdef _WIN32
    // [JN] Pressing PrintScreen on Windows 11 opens the Snipping Tool.
    // Re-register PrintScreen key pressing for port needs to avoid this.
    // Taken from DOOM Retro.
    RegisterHotKey(NULL, 1, MOD_ALT, VK_SNAPSHOT);
    RegisterHotKey(NULL, 2, 0, VK_SNAPSHOT);
#endif
}
