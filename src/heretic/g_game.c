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

// G_game.c

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>   // [JN] Local time.
#include "doomdef.h"
#include "doomkeys.h"
#include "deh_str.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_timer.h"
#include "i_system.h"
#include "i_swap.h"
#include "m_argv.h"
#include "m_controls.h"
#include "m_misc.h"
#include "m_random.h"
#include "p_local.h"
#include "g_rewind.h"
#include "s_sound.h"
#include "v_video.h"

#include "deh_main.h" // [crispy] for demo footer
#include "memio.h"

#include "am_map.h"
#include "ct_chat.h"

#include "id_vars.h"
#include "id_func.h"


// Functions

static void G_ReadDemoTiccmd(ticcmd_t *const cmd);
static void G_WriteDemoTiccmd(ticcmd_t *const cmd);
static void G_DoReborn(int playernum);
static void G_DoLoadLevel(void);
static void G_DoNewGame(void);
static void G_DoCompleted(void);
static void G_DoWorldDone(void);
static void G_DoSaveGame(void);
static void G_ApplyGameplaySettings(skill_t skill);

struct
{
    int type;   // mobjtype_t
    int speed[2];
} MonsterMissileInfo[] = {
    { MT_IMPBALL, { 10, 20 } },
    { MT_MUMMYFX1, { 9, 18 } },
    { MT_KNIGHTAXE, { 9, 18 } },
    { MT_REDAXE, { 9, 18 } },
    { MT_BEASTBALL, { 12, 20 } },
    { MT_WIZFX1, { 18, 24 } },
    { MT_SNAKEPRO_A, { 14, 20 } },
    { MT_SNAKEPRO_B, { 14, 20 } },
    { MT_HEADFX1, { 13, 20 } },
    { MT_HEADFX3, { 10, 18 } },
    { MT_MNTRFX1, { 20, 26 } },
    { MT_MNTRFX2, { 14, 20 } },
    { MT_SRCRFX1, { 20, 28 } },
    { MT_SOR2FX1, { 20, 28 } },
    { -1, { -1, -1 } }                 // Terminator
};

gameaction_t gameaction;
gamestate_t gamestate;
skill_t gameskill;
boolean respawnmonsters;
int gameepisode;
int gamemap;
int prevmap;

boolean paused;
boolean sendpause;              // send a pause event next tic
boolean sendsave;               // send a save event next tic
boolean usergame;               // ok to save / end game

boolean timingdemo;             // if true, exit with report on completion
boolean nodrawers = false; // [crispy] for the demowarp feature
int starttime;                  // for comparative timing purposes

boolean deathmatch;             // only if started as net death
boolean netgame;                // only true if packets are broadcast
boolean playeringame[MAXPLAYERS];
player_t players[MAXPLAYERS];

int consoleplayer;              // player taking events and displaying
int displayplayer;              // view being displayed
int levelstarttic;              // gametic at level start
int totalkills, totalitems, totalsecret;        // for intermission
int totalkilled;                 // [JN] Kills counter for KIS widget with DSDA rules.
int totaltimes, totalleveltimes; // [crispy] CPhipps - total time for all completed levels

boolean finalintermission; // [crispy] track intermission at end of episode

char *demoname;
static const char *orig_demoname = NULL; // [crispy] the name originally chosen for the demo, i.e. without "-00000"
boolean demorecording;
boolean longtics;               // specify high resolution turning in demos
boolean lowres_turn;
boolean shortticfix;            // calculate lowres turning like doom
boolean demoplayback;
boolean netdemo;
boolean solonet;                // [JN] Boolean for Auto SR50 check
boolean demoextend;
byte *demobuffer, *demo_p, *demoend;
boolean singledemo;             // quit after playing a demo from cmdline

boolean precache = true;        // if true, load all graphics at start

// TODO: Heretic uses 16-bit shorts for consistency?
byte consistancy[MAXPLAYERS][BACKUPTICS];
char *savegamedir;
char  savename[256];
static boolean force_loadgame;

boolean testcontrols = false;
int testcontrols_mousespeed;


//
// controls (have defaults)
//



#define MAXPLMOVE       0x32

fixed_t forwardmove[2] = { 0x19, 0x32 };
fixed_t sidemove_original[2] = { 0x18, 0x28 };
fixed_t *sidemove = sidemove_original;
fixed_t angleturn[3] = { 640, 1280, 320 };      // + slow turn

static const int game_speed_steps[] =
{
    3, 4, 5, 6, 7, 8, 9, 10,
    15, 20, 25, 30, 35, 40, 45, 50,
    60, 70, 80, 90, 100,
    150, 200, 250, 300, 350, 400, 450, 500,
    600, 700, 800, 900, 1000,
    1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000,
    6000, 7000, 8000, 9000, 10000
};

static int G_CRL_NextGameSpeed (int direction)
{
    int i;

    if (direction == 0)
    {
        return 100;
    }

    if (direction > 0)
    {
        for (i = 0 ; i < arrlen(game_speed_steps) ; i++)
        {
            if (game_speed < game_speed_steps[i])
            {
                return game_speed_steps[i];
            }
        }

        return game_speed_steps[arrlen(game_speed_steps) - 1];
    }

    for (i = arrlen(game_speed_steps) - 1 ; i >= 0 ; i--)
    {
        if (game_speed > game_speed_steps[i])
        {
            return game_speed_steps[i];
        }
    }

    return game_speed_steps[0];
}

// [PN] Clamp and apply the current game speed to the local game clock.
void G_CRL_SetGameSpeed (int speed)
{
    game_speed = BETWEEN(3, 10000, speed);
    I_SetTimeScale(netgame ? 100 : game_speed);
}

// [PN] Step game speed up/down or reset it and report the new value to the player.
void G_CRL_ChangeGameSpeed (int direction, boolean show_message)
{
    static char msg[32];

    if (netgame)
    {
        CT_SetMessage(&players[consoleplayer], ID_GAME_SPEED_NA_N, false, NULL);
        return;
    }

    G_CRL_SetGameSpeed(G_CRL_NextGameSpeed(direction));

    M_snprintf(msg, sizeof(msg), "GAME SPEED: %d%%", game_speed);
    CT_SetMessage(&players[consoleplayer], msg, false, NULL);
}

static const int weapon_keys[] = {
    INPUT_WEAPON1,
    INPUT_WEAPON2,
    INPUT_WEAPON3,
    INPUT_WEAPON4,
    INPUT_WEAPON5,
    INPUT_WEAPON6,
    INPUT_WEAPON7,
};

// Set to -1 or +1 to switch to the previous or next weapon.

static int next_weapon = 0;

// Used for prev/next weapon keys.

static const struct
{
    weapontype_t weapon;
    weapontype_t weapon_num;
} weapon_order_table[] = {
    { wp_staff,       wp_staff },
    { wp_gauntlets,   wp_staff },
    { wp_goldwand,    wp_goldwand },
    { wp_crossbow,    wp_crossbow },
    { wp_blaster,     wp_blaster },
    { wp_skullrod,    wp_skullrod },
    { wp_phoenixrod,  wp_phoenixrod },
    { wp_mace,        wp_mace },
    { wp_beak,        wp_beak },
};

#define SLOWTURNTICS    6

#define NUMKEYS 256
boolean gamekeydown[NUMKEYS];
int turnheld;                   // for accelerative turning
int lookheld;


boolean mousearray[MAX_MOUSE_BUTTONS + 1];
boolean *mousebuttons = &mousearray[1];
        // allow [-1]
int mousex, mousey;             // mouse values are used once
int dclicktime, dclickstate, dclicks;
int dclicktime2, dclickstate2, dclicks2;
// [PN] Latch array for impulse mouse buttons (e.g. mouse wheel).
// When a button press/release arrives within a single tic, the state
// would otherwise be lost before G_BuildTiccmd reads it. This latch
// guarantees the press is visible for at least one ticcmd.
static boolean mousebutton_latch_array[MAX_MOUSE_BUTTONS + 1];
static boolean *mousebutton_latch = &mousebutton_latch_array[1]; // allow [-1]

// [crispy] for rounding error
typedef struct carry_s
{
    double angle;
    double pitch;
    double side;
    double vert;
} carry_t;

static carry_t prevcarry;
static carry_t carry;

#define MAX_JOY_BUTTONS 22

int joyxmove, joyymove;         // joystick values are repeated
int joystrafemove;
int joylook;
boolean joyarray[MAX_JOY_BUTTONS + 1];
boolean *joybuttons = &joyarray[1];     // allow [-1]

boolean G_KeyHeld(int key)
{
    return key >= 0 && key < NUMKEYS && gamekeydown[key];
}

boolean G_MouseHeld(int button)
{
    return button >= 0 && button < MAX_MOUSE_BUTTONS
        && (mousebuttons[button] || mousebutton_latch[button]);
}

boolean G_JoyHeld(int button)
{
    return button >= 0 && button < MAX_JOY_BUTTONS && joybuttons[button];
}

// [JN] Determinates speed of camera Z-axis movement in spectator mode.
static int crl_camzspeed;

int savegameslot;
char savedescription[32];

static ticcmd_t basecmd; // [crispy]

int inventoryTics; // [PN] shared with rewind keyframes
static boolean InventoryMoveLeft(void);
static boolean InventoryMoveRight(void);

// haleyjd: removed WATCOMC

//=============================================================================
// Not used - ripped out for Heretic
/*
int G_CmdChecksum(ticcmd_t *cmd)
{
	int     i;
	int sum;

	sum = 0;
	for(i = 0; i < sizeof(*cmd)/4-1; i++)
	{
		sum += ((int *)cmd)[i];
	}
	return(sum);
}
*/

static boolean WeaponSelectable(weapontype_t weapon)
{
    if (weapon == wp_beak)
    {
        return false;
    }

    return players[consoleplayer].weaponowned[weapon];
}

static int G_NextWeapon(int direction)
{
    weapontype_t weapon;
    int start_i, i;

    // Find index in the table.

    if (players[consoleplayer].pendingweapon == wp_nochange)
    {
        weapon = players[consoleplayer].readyweapon;
    }
    else
    {
        weapon = players[consoleplayer].pendingweapon;
    }

    for (i=0; i<arrlen(weapon_order_table); ++i)
    {
        if (weapon_order_table[i].weapon == weapon)
        {
            break;
        }
    }

    // [PN] Cppcheck - if weapon not found in table,
    // return current weapon without changing.
    if ((size_t)i >= arrlen(weapon_order_table))
    {
        return weapon;
    }

    // Switch weapon. Don't loop forever.
    start_i = i;
    do
    {
        i += direction;
        i = (i + arrlen(weapon_order_table)) % arrlen(weapon_order_table);
    } while (i != start_i && !WeaponSelectable(weapon_order_table[i].weapon));

    return weapon_order_table[i].weapon_num;
}

// -----------------------------------------------------------------------------
// [crispy] holding down the "Run" key may trigger special behavior,
// e.g. quick exit, clean screenshots, resurrection from savegames
// -----------------------------------------------------------------------------

boolean usearti = true;

boolean speedkeydown (void)
{
    return I_Input_Active(INPUT_SPEED);
}

// [crispy] for carrying rounding error
static int CarryError(double value, const double *prev_carry, double *cur_carry)
{
    const double desired = value + *prev_carry;
    // [PN] Round half up rather than lround()'s half away from zero: a carry of
    // exactly +-0.5 would otherwise flip its own sign and keep adding one
    // unit to the view every tic, even with the mouse perfectly still.
    const int actual = (int)floor(desired + 0.5);
    *cur_carry = desired - actual;

    return actual;
}

static short CarryAngle(double angle)
{
    if (lowres_turn && fabs(angle + prevcarry.angle) < 128)
    {
        carry.angle = angle + prevcarry.angle;
        return 0;
    }
    else
    {
        return CarryError(angle, &prevcarry.angle, &carry.angle);
    }
}

static short CarryPitch(double pitch)
{
    return CarryError(pitch, &prevcarry.pitch, &carry.pitch);
}

static int CarryMouseVert(double vert)
{
    return CarryError(vert, &prevcarry.vert, &carry.vert);
}

static int CarryMouseSide(double side)
{
    const double desired = side + prevcarry.side;
    const int actual = lround(side * 0.5) * 2; // Even values only.
    carry.side = desired - actual;
    return actual;
}

static double CalcMouseAngle(int mouse_x)
{
    if (!mouse_x_sensitivity)
        return 0.0;

    return (I_AccelerateMouse(mouse_x) * mouse_x_sensitivity);
}

static double CalcMouseVert(int mouse_y)
{
    if (!mouse_y_sensitivity)
        return 0.0;

    return (I_AccelerateMouse(mouse_y) * mouse_y_sensitivity);
}

// -----------------------------------------------------------------------------
// G_SetSideMove
//  [JN] Enable automatic automatic straferunning 50 (SR50).
// -----------------------------------------------------------------------------

void G_SetSideMove (void)
{
    if ((singleplayer || (netgame && solonet)) && compat_auto_sr50)
    {
        sidemove = forwardmove;
    }
    else
    {
        sidemove = sidemove_original;
    }
}

/*
====================
=
= G_BuildTiccmd
=
= Builds a ticcmd from all of the available inputs or reads it from the
= demo buffer.
= If recording a demo, write it out
====================
*/


void G_BuildTiccmd(ticcmd_t *cmd, int maketic)
{
    int i;
    boolean strafe, bstrafe;
    int speed, tspeed, lspeed;
    int angle = 0; // [crispy]
    short mousex_angleturn; // [crispy]
    int forward, side;
    int look, arti;
    int fly_height;
    ticcmd_t spect;
    int spect_angle = 0; // [PN] Spectator camera-only, do not copy to cmd

    // haleyjd: removed externdriver crap

    // [crispy] For fast polling.
    G_PrepTiccmd();

    if (!crl_spectating)
    {
        memcpy(cmd, &basecmd, sizeof(*cmd));
        memset(&basecmd, 0, sizeof(ticcmd_t));
    }
    else
    {
        // [PN] spect_angle is used for the spectator camera only.
        // Do not copy it into cmd to avoid rotating the actual player
        // or desynchronizing demo/network state.
        memset(cmd, 0, sizeof(ticcmd_t));
        spect_angle = basecmd.angleturn;
        // [JN] CRL - reset basecmd.angleturn for exact
        // position of jumping to the camera position.
        basecmd.angleturn = 0;
    }
    //cmd->consistancy =
    //      consistancy[consoleplayer][(maketic*ticdup)%BACKUPTICS];
    cmd->consistancy = consistancy[consoleplayer][maketic % BACKUPTICS];

	// [JN] Deny all player control events while active menu 
	// in multiplayer to eliminate movement and camera rotation.
 	if (netgame && (MenuActive || askforquit))
 	return;

 	// RestlessRodent -- If spectating then the player loses all input
 	memmove(&spect, cmd, sizeof(spect));
 	// [JN] Allow saving and pausing while spectating.
 	if (crl_spectating && !sendsave && !sendpause)
 		cmd = &spect;

    strafe = I_Input_Active(INPUT_STRAFE);

    // [crispy] when "always run" is active,
    // pressing the "run" key will result in walking
    speed = always_run;
    speed ^= speedkeydown();
    crl_camzspeed = speed;

    // haleyjd: removed externdriver crap
    
    forward = side = look = arti = fly_height = 0;

//
// use two stage accelerative turning on the keyboard and joystick
//
    if (joyxmove < 0 || joyxmove > 0
        || I_Input_Active(INPUT_RIGHT) || I_Input_Active(INPUT_LEFT))
        turnheld += ticdup;
    else
        turnheld = 0;
    if (turnheld < SLOWTURNTICS)
        tspeed = 2;             // slow turn
    else
        tspeed = speed;

    // [crispy] add quick 180° reverse
    if (I_Input_Active(INPUT_180TURN))
    {
        angle += ANG180 >> FRACBITS;
        I_Input_Consume(INPUT_180TURN);
    }

    // [crispy] toggle "always run"
    if (I_Input_Active(INPUT_AUTORUN))
    {
        always_run ^= 1;
        CT_SetMessage(&players[consoleplayer], always_run ?
                      ID_AUTORUN_ON : ID_AUTORUN_OFF, false, NULL);
        S_StartSound(NULL, sfx_switch);
        I_Input_Consume(INPUT_AUTORUN);
    }

    // [JN] Toggle mouse look.
    if (I_Input_Active(INPUT_MOUSE_LOOK))
    {
        mouse_look ^= 1;
        if (!mouse_look)
        {
            look = TOCENTER;
            // [PN] Reset spectator lookdir as well.
            CRL_ReportLookdir(TOCENTER);
        }
        CT_SetMessage(&players[consoleplayer], mouse_look ?
                     ID_MLOOK_ON : ID_MLOOK_OFF, false, NULL);
        S_StartSound(NULL, sfx_switch);
        I_Input_Consume(INPUT_MOUSE_LOOK);
    }

    // [JN] Toggle vertical mouse movement.
    if (I_Input_Active(INPUT_NOVERT))
    {
        mouse_novert ^= 1;
        CT_SetMessage(&players[consoleplayer], mouse_novert ?
                      ID_NOVERT_ON : ID_NOVERT_OFF, false, NULL);
        S_StartSound(NULL, sfx_switch);
        I_Input_Consume(INPUT_NOVERT);
    }

    if (I_Input_Active(INPUT_LOOKDOWN) || I_Input_Active(INPUT_LOOKUP))
    {
        lookheld += ticdup;
    }
    else
    {
        lookheld = 0;
    }
    if (lookheld < SLOWTURNTICS)
    {
        lspeed = 1;
    }
    else
    {
        lspeed = 2;
    }

//
// let movement keys cancel each other out
//
    if (strafe)
    {
        if (!cmd->angleturn)
        {
            if (I_Input_Active(INPUT_RIGHT))
                side += sidemove[speed];
            if (I_Input_Active(INPUT_LEFT))
                side -= sidemove[speed];
            if (use_analog && joyxmove)
            {
                joyxmove = joyxmove * joystick_move_sensitivity / 10;
                joyxmove = (joyxmove > FRACUNIT) ? FRACUNIT : joyxmove;
                joyxmove = (joyxmove < -FRACUNIT) ? -FRACUNIT : joyxmove;
                side += FixedMul(sidemove[speed], joyxmove);
            }
            else if (joystick_move_sensitivity)
            {
                if (joyxmove > 0)
                    side += sidemove[speed];
                if (joyxmove < 0)
                    side -= sidemove[speed];
            }
        }
    }
    else
    {
        if (I_Input_Active(INPUT_RIGHT))
            angle -= angleturn[tspeed];
        if (I_Input_Active(INPUT_LEFT))
            angle += angleturn[tspeed];
        if (use_analog && joyxmove)
        {
            // Cubic response curve allows for finer control when stick
            // deflection is small.
            joyxmove = FixedMul(FixedMul(joyxmove, joyxmove), joyxmove);
            joyxmove = joyxmove * joystick_turn_sensitivity / 10;
            angle -= FixedMul(angleturn[1], joyxmove);
        }
        else if (joystick_turn_sensitivity)
        {
            if (joyxmove > 0)
                angle -= angleturn[tspeed];
            if (joyxmove < 0)
                angle += angleturn[tspeed];
        }
    }

    if (I_Input_Active(INPUT_UP))
        forward += forwardmove[speed];
    if (I_Input_Active(INPUT_DOWN))
        forward -= forwardmove[speed];
    if (use_analog && joyymove)
    {
        joyymove = joyymove * joystick_move_sensitivity / 10;
        joyymove = (joyymove > FRACUNIT) ? FRACUNIT : joyymove;
        joyymove = (joyymove < -FRACUNIT) ? -FRACUNIT : joyymove;
        forward -= FixedMul(forwardmove[speed], joyymove);
    }
    else if (joystick_move_sensitivity)
    {
        if (joyymove < 0)
            forward += forwardmove[speed];
        if (joyymove > 0)
            forward -= forwardmove[speed];
    }
    if (I_Input_Active(INPUT_STRAFERIGHT))
        side += sidemove[speed];
    if (I_Input_Active(INPUT_STRAFELEFT))
        side -= sidemove[speed];

    if (use_analog && joystrafemove)
    {
        joystrafemove = joystrafemove * joystick_move_sensitivity / 10;
        joystrafemove = (joystrafemove > FRACUNIT) ? FRACUNIT : joystrafemove;
        joystrafemove = (joystrafemove < -FRACUNIT) ? -FRACUNIT : joystrafemove;
        side += FixedMul(sidemove[speed], joystrafemove);
    }
    else if (joystick_move_sensitivity)
    {
        if (joystrafemove < 0)
            side -= sidemove[speed];
        if (joystrafemove > 0)
            side += sidemove[speed];
    }
    // Look up/down/center keys
    if (I_Input_Active(INPUT_LOOKUP))
    {
        look = lspeed;
    }
    if (I_Input_Active(INPUT_LOOKDOWN))
    {
        look = -lspeed;
    }
    
    if (use_analog && joylook)
    {
        joylook = joylook * joystick_look_sensitivity / 10;
        joylook = (joylook > FRACUNIT) ? FRACUNIT : joylook;
        joylook = (joylook < -FRACUNIT) ? -FRACUNIT : joylook;
        look = -FixedMul(2, joylook);
    }
    else if (joystick_look_sensitivity)
    {
        if (joylook < 0)
        {
            look = lspeed;
        }

        if (joylook > 0)
        {
            look = -lspeed;
        }
    }

    // haleyjd: removed externdriver crap
    if (I_Input_Active(INPUT_LOOKCENTER))
    {
        look = TOCENTER;
    }

    // haleyjd: removed externdriver crap
    
    // Fly up/down/drop keys
    if (I_Input_Active(INPUT_FLYUP))
    {
        fly_height = 5;          // note that the actual fly_height will be twice this
    }
    if (I_Input_Active(INPUT_FLYDOWN))
    {
        fly_height = -5;
    }
    if (I_Input_Active(INPUT_FLYCENTER))
    {
        fly_height = TOCENTER;
        // haleyjd: removed externdriver crap
        look = TOCENTER;
    }

    // Use artifact key
    if (I_Input_Active(INPUT_USEARTIFACT))
    {
        if (speedkeydown() && !ctrl_noartiskip)
        {
            if (players[consoleplayer].inventory[inv_ptr].type != arti_none)
            {
                I_Input_Consume(INPUT_USEARTIFACT);
                cmd->arti = 0xff;       // skip artifact code
            }
        }
        else
        {
            if (inventory)
            {
                players[consoleplayer].readyArtifact =
                    players[consoleplayer].inventory[inv_ptr].type;
                inventory = false;
                cmd->arti = 0;
                usearti = false;
            }
            else if (usearti)
            {
                cmd->arti = players[consoleplayer].inventory[inv_ptr].type;
                usearti = false;
            }
        }
    }
    if (I_Input_Active(INPUT_ARTI_TOME) && !cmd->arti
        && !players[consoleplayer].powers[pw_weaponlevel2])
    {
        I_Input_Consume(INPUT_ARTI_TOME);
        cmd->arti = arti_tomeofpower;
    }
    else if (I_Input_Active(INPUT_ARTI_QUARTZ) && !cmd->arti
        && (players[consoleplayer].mo->health < MAXHEALTH))
    {
        I_Input_Consume(INPUT_ARTI_QUARTZ);
        cmd->arti = arti_health;
    }
    else if (I_Input_Active(INPUT_ARTI_URN) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_URN);
        cmd->arti = arti_superhealth;
    }
    else if (I_Input_Active(INPUT_ARTI_BOMB) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_BOMB);
        cmd->arti = arti_firebomb;
    }
    else if (I_Input_Active(INPUT_ARTI_RING) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_RING);
        cmd->arti = arti_invulnerability;
    }
    else if (I_Input_Active(INPUT_ARTI_CHAOSDEVICE) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_CHAOSDEVICE);
        cmd->arti = arti_teleport;
    }
    else if (I_Input_Active(INPUT_ARTI_SHADOWSPHERE) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_SHADOWSPHERE);
        cmd->arti = arti_invisibility;
    }
    else if (I_Input_Active(INPUT_ARTI_WINGS) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_WINGS);
        cmd->arti = arti_fly;
    }
    else if (I_Input_Active(INPUT_ARTI_TORCH) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_TORCH);
        cmd->arti = arti_torch;
    }
    else if (I_Input_Active(INPUT_ARTI_MORPH) && !cmd->arti)
    {
        I_Input_Consume(INPUT_ARTI_MORPH);
        cmd->arti = arti_egg;
    }

//
// buttons
//
    cmd->chatchar = CT_dequeueChatChar();

    if (I_Input_Active(INPUT_FIRE))
        cmd->buttons |= BT_ATTACK;

    if (I_Input_Active(INPUT_USE))
    {
        cmd->buttons |= BT_USE;
        dclicks = 0;            // clear double clicks if hit use button
    }

    // If the previous or next weapon button is pressed, the
    // next_weapon variable is set to change weapons when
    // we generate a ticcmd.  Choose a new weapon.
    // (Can't weapon cycle when the player is a chicken)

    if (gamestate == GS_LEVEL
     && players[consoleplayer].chickenTics == 0 && next_weapon != 0)
    {
        i = G_NextWeapon(next_weapon);
        cmd->buttons |= BT_CHANGE;
        cmd->buttons |= i << BT_WEAPONSHIFT;
    }
    else
    {
        for (i=0; (size_t)i<arrlen(weapon_keys); ++i)
        {
            if (I_Input_Active(weapon_keys[i]))
            {
                cmd->buttons |= BT_CHANGE; 
                cmd->buttons |= i<<BT_WEAPONSHIFT; 
                break; 
            }
        }
    }

    next_weapon = 0;

    // [JN] Show last message.
    if (I_Input_Active(INPUT_MESSAGE_REFRESH))
    {
        players[consoleplayer].messageTics = MESSAGETICS;
    }

    // Double click to use can be disabled 
   
    if (mouse_dclick_use)
    {
	//
	// forward double click (combined)
	//
    const boolean bforward = I_Input_ActionMouseActive(INPUT_UP);

    if (bforward != dclickstate && dclicktime > 1)
    {
        dclickstate = bforward;

        if (dclickstate)
            dclicks++;

        if (dclicks == 2)
        {
            cmd->buttons |= BT_USE;
            dclicks = 0;
        }
        else
            dclicktime = 0;
    }
    else
    {
        dclicktime += ticdup;
        if (dclicktime > 20)
        {
            dclicks = 0;
            dclickstate = 0;
        }
    }

	//
	// strafe double click
	//

	bstrafe = I_Input_ActionMouseActive(INPUT_STRAFE);
	if (bstrafe != dclickstate2 && dclicktime2 > 1)
	{
	    dclickstate2 = bstrafe;
	    if (dclickstate2)
		dclicks2++;
	    if (dclicks2 == 2)
	    {
		cmd->buttons |= BT_USE;
		dclicks2 = 0;
	    }
	    else
		dclicktime2 = 0;
	}
	else
	{
	    dclicktime2 += ticdup;
	    if (dclicktime2 > 20)
	    {
		dclicks2 = 0;
		dclickstate2 = 0;
	    }
	}
    }

    if (strafe)
    {
        side += CarryMouseSide(I_AccelerateMouse(mousex) * mouse_x_sensitivity / I_MouseStrafeDivisor());
    }
    else
    {
        cmd->angleturn += CarryMouseSide(mousex);
    }

    // No mouse movement in previous frame?

    mousex_angleturn = cmd->angleturn;

    if (mousex_angleturn == 0)
    {
        testcontrols_mousespeed = 0;
    }

    if (angle)
    {
        if (!crl_spectating)
        {
        cmd->angleturn = CarryAngle(cmd->angleturn + angle);
        localview.ticangleturn = gp_flip_levels ?
            (mousex_angleturn - cmd->angleturn) :
            (cmd->angleturn - mousex_angleturn);
        }
        else
        {
        const short old_angleturn = cmd->angleturn;
        cmd->angleturn = spect_angle = CarryAngle(localview.rawangle + angle);
        localview.ticangleturn = gp_flip_levels ?
            (old_angleturn - cmd->angleturn) :
            (cmd->angleturn - old_angleturn);
        }
    }

    if (cmd->lookdir)
    {
        if (demorecording || lowres_turn)
        {
            // [Dasperal] Skip mouse look if it is TOCENTER cmd
            if (look != TOCENTER)
            {
                // [crispy] Map mouse movement to look variable when recording
                look += cmd->lookdir / MLOOKUNITLOWRES;

                // [crispy] Limit to max speed of keyboard look up/down
                if (look > 2)
                    look = 2;
                else if (look < -2)
                    look = -2;
            }
            cmd->lookdir = 0;
        }
        else
        {
            // [Dasperal] Allow precise vertical look with near 0 mouse movement
            if (cmd->lookdir > 0)
                cmd->lookdir = (cmd->lookdir + MLOOKUNIT - 1) / MLOOKUNIT;
            else
                cmd->lookdir = (cmd->lookdir - MLOOKUNIT + 1) / MLOOKUNIT;
        }
    }
    else if (!mouse_novert)
    {
        forward += CarryMouseVert(CalcMouseVert(mousey) / MLOOKUNIT);
    }

    mousex = mousey = 0;

    if (forward > MAXPLMOVE)
        forward = MAXPLMOVE;
    else if (forward < -MAXPLMOVE)
        forward = -MAXPLMOVE;
    if (side > MAXPLMOVE)
        side = MAXPLMOVE;
    else if (side < -MAXPLMOVE)
        side = -MAXPLMOVE;

    cmd->forwardmove += forward;
    cmd->sidemove += side;

    // [crispy]
    localview.angle = 0;
    localview.rawangle = 0.0;
    prevcarry = carry;

    // [PN] Clear the mouse button latch array after the ticcmd has been built.
    // This ensures that impulse buttons (e.g. mouse wheel) that were pressed
    // and released within a single tic are not carried over to the next tic.
    memset(mousebutton_latch_array, 0, sizeof(mousebutton_latch_array));

    if (players[consoleplayer].playerstate == PST_LIVE)
    {
        if (look < 0)
        {
            look += 16;
        }
        cmd->lookfly = look;
    }
    if (fly_height < 0)
    {
        fly_height += 16;
    }
    cmd->lookfly |= fly_height << 4;

//
// special buttons
//
    if (sendpause)
    {
        sendpause = false;
        // [crispy] ignore un-pausing in menus during demo recording
        if (!(MenuActive && demorecording && paused) && gameaction != ga_loadgame)
        {
        cmd->buttons = BT_SPECIAL | BTS_PAUSE;
        }
    }

    if (sendsave)
    {
        sendsave = false;
        cmd->buttons =
            BT_SPECIAL | BTS_SAVEGAME | (savegameslot << BTS_SAVESHIFT);
    }

    if (gp_flip_levels)
    {
        mousex_angleturn = -mousex_angleturn;
        cmd->angleturn = -cmd->angleturn;
        cmd->sidemove = -cmd->sidemove;
        if (crl_spectating)
            spect_angle = -spect_angle;
    }

    if (lowres_turn)
    {
        if (shortticfix)
        {
            signed short desired_angleturn;

            desired_angleturn = cmd->angleturn;

            // round angleturn to the nearest 256 unit boundary
            // for recording demos with single byte values for turn

            cmd->angleturn = (desired_angleturn + 128) & 0xff00;

            if (angle)
            {
                localview.ticangleturn = cmd->angleturn - mousex_angleturn;
            }

            // Carry forward the error from the reduced resolution to the
            // next tic, so that successive small movements can accumulate.

            prevcarry.angle += gp_flip_levels ?
                                cmd->angleturn - desired_angleturn :
                                desired_angleturn - cmd->angleturn;
        }
        else
        {
            // truncate angleturn to the nearest 256 boundary
            // for recording demos with single byte values for turn
            cmd->angleturn &= 0xff00;
        }
    }

    // RestlessRodent -- If spectating, send the movement commands instead
    if (crl_spectating && !MenuActive && !askforquit)
    	CRL_ImpulseCamera(cmd->forwardmove, cmd->sidemove, spect_angle); 
}


/*
==============
=
= G_DoLoadLevel
=
==============
*/

static void G_DoLoadLevel(void)
{
    int i;

    levelstarttic = gametic;    // for time calculation

    if (wipegamestate == GS_LEVEL)
    {
        wipegamestate = -1;             // force a wipe
    }

    gamestate = GS_LEVEL;
    for (i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i] && players[i].playerstate == PST_DEAD)
            players[i].playerstate = PST_REBORN;
        memset(players[i].frags, 0, sizeof(players[i].frags));
    }

    // [JN] CRL - wand start game mode.
    if (compat_pistol_start)
    {
        if (singleplayer)
        {
            G_PlayerReborn(0);
        }
        else if ((demoplayback || netdemo) /*&& !singledemo*/)
        {
            // no-op - silently ignore pistolstart when playing demo from the
            // demo reel
            // [JN] Do not rely on "singledemo" here to allow to play multiple
            // levels demo with Wand start mode enabled.
        }
        else
        {
            const char message[] = "Wand start game mode is not supported"
                                   " for demos and network play. Please disable"
                                   " Wand start mode in Gameplay Features"
                                   " menu.";
            if (!demo_p) demorecording = false;
            I_Error(message);
        }
    }

    P_SetupLevel(gameepisode, gamemap, 0, gameskill);
    // [JN] Do not reset chosen player view across levels in multiplayer
    // demo playback. However, it must be reset when starting a new game.
    if (usergame)
    {
        displayplayer = consoleplayer;      // view the guy you are playing
    }
    gameaction = ga_nothing;
    Z_CheckHeap();

//
// clear cmd building stuff
//

    memset(gamekeydown, 0, sizeof(gamekeydown));
    joyxmove = joyymove = joystrafemove = joylook = 0;
    mousex = mousey = 0;
    memset(&localview, 0, sizeof(localview)); // [crispy]
    I_ResetSmoothViewAngle();
    memset(&carry, 0, sizeof(carry)); // [crispy]
    memset(&prevcarry, 0, sizeof(prevcarry)); // [crispy]
    memset(&basecmd, 0, sizeof(basecmd)); // [crispy]
    sendpause = sendsave = paused = false;
    // [PN] Resume music playback after loading a savegame,
    // in case the game was previously paused. This prevents
    // the current track from staying silent even though
    // S_StartSong() skips restarting it.
    S_ResumeSound();
    memset(mousearray, 0, sizeof(mousearray));
    memset(mousebutton_latch_array, 0, sizeof(mousebutton_latch_array));
    memset(joyarray, 0, sizeof(joyarray));

    if (testcontrols)
    {
        CT_SetMessage(&players[consoleplayer], "PRESS ESCAPE TO QUIT.", false, NULL);
    }

    // [PN] Restart the autosave schedule once the level is fully loaded, but
    // keep existing snapshots so rewind can return to the previous level.
    // Rewind itself loads through G_InitNew() too, so skip this while restoring.
    if (!G_RewindIsRestoring())
    {
        G_ResetRewind(false);
    }
}

static void SetJoyButtons(unsigned int buttons_mask)
{
    int i;

    for (i=0; i<MAX_JOY_BUTTONS; ++i)
    {
        joybuttons[i] = (buttons_mask & (1 << i)) != 0;
    }
}

// If an InventoryMove*() function is called when the inventory is not active,
// it will instead activate the inventory without attempting to change the
// selected item. This action is indicated by a return value of false.
// Otherwise, it attempts to change items and will return a value of true.

static boolean InventoryMoveLeft(void)
{
    inventoryTics = 5 * TICRATE;

    // [JN] Do not pop-up while active menu or demo playback.
    if (MenuActive || demoplayback)
    {
        return false;
    }

    if (!inventory)
    {
        inventory = true;
        return false;
    }
    inv_ptr--;
    if (inv_ptr < 0)
    {
        inv_ptr = 0;
    }
    else
    {
        curpos--;
        if (curpos < 0)
        {
            curpos = 0;
        }
    }
    return true;
}

static boolean InventoryMoveRight(void)
{
    const player_t *plr;

    plr = &players[consoleplayer];
    inventoryTics = 5 * TICRATE;

    // [JN] Do not pop-up while active menu or demo playback.
    if (MenuActive || demoplayback)
    {
        return false;
    }

    if (!inventory)
    {
        inventory = true;
        return false;
    }
    inv_ptr++;
    if (inv_ptr >= plr->inventorySlotNum)
    {
        inv_ptr--;
        if (inv_ptr < 0)
            inv_ptr = 0;
    }
    else
    {
        curpos++;
        if (curpos > CURPOS_MAX)
        {
            curpos = CURPOS_MAX;
        }
    }
    return true;
}

static void SetMouseButtons(unsigned int buttons_mask)
{
    int i;

    for (i=0; i<MAX_MOUSE_BUTTONS; ++i)
    {
        unsigned int button_on = (buttons_mask & (1 << i)) != 0;

        // Detect button press:

        if (!mousebuttons[i] && button_on)
        {
            // [PN] Latch the button press so it is visible for at least
            // one ticcmd, even if the button is released before G_BuildTiccmd
            // is called. This fixes mouse wheel actions assigned to fire,
            // strafe, use, etc.
            mousebutton_latch[i] = true;

            // [JN] CRL - move spectator camera up/down.
            if (crl_spectating && !MenuActive && !askforquit)
            {
                if (i == 4)  // Hardcoded mouse wheel down
                {
                    CRL_ImpulseCameraVert(false, crl_camzspeed ? 64 : 32); 
                }
                else
                if (i == 3)  // Hardcoded mouse wheel up
                {
                    CRL_ImpulseCameraVert(true, crl_camzspeed ? 64 : 32);
                }
            }
        }

        mousebuttons[i] = button_on;
    }
}

/*
===============================================================================
=
= G_Responder
=
= get info needed to make ticcmd_ts for the players
=
===============================================================================
*/

boolean G_Responder(event_t * ev)
{
    player_t *plr;

    plr = &players[consoleplayer];

    // [crispy] demo pause (from prboom-plus)
    if (gameaction == ga_nothing && 
        (demoplayback || gamestate == GS_INTERMISSION))
    {
        if (I_Input_Activated(INPUT_PAUSE) && !askforquit)
        {
            if (paused ^= 2)
                S_PauseSound();
            else
                S_ResumeSound();
            return true;
        }
    }

    // [crispy] demo fast-forward
    if (I_Input_Activated(INPUT_DEMOSPEED)
    && (demoplayback || gamestate == GS_DEMOSCREEN))
    {
        singletics = !singletics;
        return (true);
    }

    if (I_Input_Deactivated(INPUT_USEARTIFACT))
    {                           // flag to denote that it's okay to use an artifact
        if (!inventory)
        {
            plr->readyArtifact = plr->inventory[inv_ptr].type;
        }
        usearti = true;
    }

    // Check for spy mode player cycle
    if (gamestate == GS_LEVEL && I_Input_Activated(INPUT_SPY) && !deathmatch)
    {                           // Cycle the display player
        do
        {
            displayplayer++;
            if (displayplayer == MAXPLAYERS)
            {
                displayplayer = 0;
            }
        }
        while (!playeringame[displayplayer]
               && displayplayer != consoleplayer);
        // [JN] Refresh status bar.
        SB_ForceRedraw();
        // [JN] Update sound values for appropriate player.
        S_UpdateSounds(players[displayplayer].mo);
        // [JN] Re-init automap variables for correct player arrow angle.
        if (automapactive)
        AM_initVariables();
        return (true);
    }

    // [JN] CRL - same to Doom behavior:
    // any other key pops up menu if in demos
    if (gameaction == ga_nothing && !singledemo && !askforquit
    && (demoplayback || gamestate == GS_DEMOSCREEN)) 
    {
        if (ev->type == ev_keydown
        || (ev->type == ev_mouse && ev->data1 &&
           !ev->data2 && !ev->data3)  // [JN] Do not consider mouse movement as pressing.
        || (ev->type == ev_joystick && ev->data1))
        {
            MN_ActivateMenu (); 
            return (true); 
        } 
        return (false); 
    } 

    if (I_Input_Activated(INPUT_REWIND))
    {
        G_Rewind();
        return true;
    }

    if (gamestate == GS_LEVEL)
    {
        if (CT_Responder(ev))
        {                       // Chat ate the event
            return (true);
        }
        if (SB_Responder(ev))
        {                       // Status bar ate the event
            return (true);
        }
        if (AM_Responder(ev))
        {                       // Automap ate the event
            return (true);
        }

        if (players[consoleplayer].cheatTics)
        {
            // [JN] Reset cheatTics if user have opened menu or moved/pressed mouse buttons.
            if (MenuActive || ev->type == ev_mouse)
            {
                players[consoleplayer].cheatTics = 0;
            }
            // [JN] Prevent other keys while cheatTics is running after typing "ID".
            if (players[consoleplayer].cheatTics > 0)
            {
                return true;
            }
        }
    }

    if (ev->type == ev_mouse)
    {
        testcontrols_mousespeed = abs(ev->data2);
    }

    // Raw device state.
    if (ev->type == ev_keydown)
    {
        if (ev->data1 < NUMKEYS
         && !I_Input_Activated(INPUT_PAUSE)
         && !I_Input_Activated(INPUT_INVLEFT)
         && !I_Input_Activated(INPUT_INVRIGHT))
        {
            gamekeydown[ev->data1] = true;
        }
    }
    else if (ev->type == ev_keyup)
    {
        if (ev->data1 < NUMKEYS)
        {
            gamekeydown[ev->data1] = false;
        }
    }
    else if (ev->type == ev_mouse)
    {
        // [JN] Do not treat mouse movement as a button press.
        // Prevents the player from firing a weapon when holding LMB
        // and moving the mouse after loading the game.
        if (!ev->data2 && !ev->data3)
            SetMouseButtons(ev->data1);
        mousex += ev->data2;
        mousey += ev->data3;
    }
    else if (ev->type == ev_joystick)
    {
        SetJoyButtons(ev->data1);
        joyxmove = ev->data2;
        joyymove = ev->data3;
        joystrafemove = ev->data4;
        joylook = ev->data5;
    }

    // Weapon cycling impulses.
    if (I_Input_Activated(INPUT_PREVWEAPON))
    {
        next_weapon = -1;
    }
    else if (I_Input_Activated(INPUT_NEXTWEAPON))
    {
        next_weapon = 1;
    }

    // Inventory impulses.
    if (I_Input_Activated(INPUT_INVLEFT))
    {
        if (InventoryMoveLeft())
        {
            return (true);
        }
    }
    else if (I_Input_Activated(INPUT_INVRIGHT))
    {
        if (InventoryMoveRight())
        {
            return (true);
        }
    }

    // [PN] Mouse and joystick presses re-arm the artifact, matching the old
    // SetMouseButtons/SetJoyButtons behavior. Keyboard releases re-arm it
    // via I_Input_Deactivated above; key repeats must not re-arm it.
    if (ev->type != ev_keydown && I_Input_Activated(INPUT_USEARTIFACT))
    {
        if (!inventory)
        {
            plr->readyArtifact = plr->inventory[inv_ptr].type;
        }
        usearti = true;
    }

    if (I_Input_Activated(INPUT_PAUSE) && !MenuActive && !askforquit)
    {
        sendpause = true;
        return (true);
    }

    // [JN] Flip level horizontally.
    if (I_Input_Activated(INPUT_FLIP_LEVELS))
    {
        gp_flip_levels ^= 1;
        // Redraw game screen
        R_ExecuteSetViewSize();
        // Audible feedback
        S_StartSound(NULL, sfx_switch);
    }
    // [JN] CRL - Toggle extended HUD.
    if (I_Input_Activated(INPUT_WIDGET_ENABLE))
    {
        widget_enable ^= 1;
        CT_SetMessage(&players[consoleplayer], widget_enable ?
                      ID_EXTHUD_ON : ID_EXTHUD_OFF, false, NULL);
        // Redraw status bar to possibly clean up
        // remainings of demo progress bar.
        SB_state = -1;
    }
    // [PN] CRL - Adjust game speed.
    if (I_Input_Activated(INPUT_SPEED_UP))
    {
        G_CRL_ChangeGameSpeed(1, true);
    }
    if (I_Input_Activated(INPUT_SPEED_DOWN))
    {
        G_CRL_ChangeGameSpeed(-1, true);
    }
    if (I_Input_Activated(INPUT_SPEED_RESET))
    {
        G_CRL_ChangeGameSpeed(0, true);
    }
    // [JN] CRL - Toggle spectator mode.
    if (I_Input_Activated(INPUT_SPECTATOR))
    {
        crl_spectating ^= 1;
        CT_SetMessage(&players[consoleplayer], crl_spectating ?
                     ID_SPECTATOR_ON : ID_SPECTATOR_OFF, false, NULL);
        I_SetPalette(crl_spectating ? 0 : sb_palette);
    }
    // [JN] CRL - Toggle freeze mode.
    if (I_Input_Activated(INPUT_FREEZE))
    {
        // Allow freeze only in single player game, otherwise desyncs may occur.
        if (demorecording)
        {
            CT_SetMessage(&players[consoleplayer], ID_FREEZE_NA_R, false, NULL);
            return true;
        }
        if (demoplayback)
        {
            CT_SetMessage(&players[consoleplayer], ID_FREEZE_NA_P, false, NULL);
            return true;
        }
        if (netgame)
        {
            CT_SetMessage(&players[consoleplayer], ID_FREEZE_NA_N, false, NULL);
            return true;
        }
        crl_freeze ^= 1;

        CT_SetMessage(&players[consoleplayer], crl_freeze ?
                     ID_FREEZE_ON : ID_FREEZE_OFF, false, NULL);
    }
    // [JN] CRL - Toggle notarget mode.
    if (I_Input_Activated(INPUT_NOTARGET))
    {
        player_t *player = &players[consoleplayer];

        // Allow notarget only in single player game, otherwise desyncs may occur.
        if (demorecording)
        {
            CT_SetMessage(&players[consoleplayer], ID_NOTARGET_NA_R, false, NULL);
            return true;
        }
        if (demoplayback)
        {
            CT_SetMessage(&players[consoleplayer], ID_NOTARGET_NA_P, false, NULL);
            return true;
        }
        if (netgame)
        {
            CT_SetMessage(&players[consoleplayer], ID_NOTARGET_NA_N, false, NULL);
            return true;
        }

        player->cheats ^= CF_NOTARGET;
        P_ForgetPlayer(player);

        CT_SetMessage(player, player->cheats & CF_NOTARGET ?
                    ID_NOTARGET_ON : ID_NOTARGET_OFF, false, NULL);
    }
    // [JN] Woof - Toggle Buddha mode.
    if (I_Input_Activated(INPUT_BUDDHA))
    {
        player_t *player = &players[consoleplayer];

        // Allow notarget only in single player game, otherwise desyncs may occur.
        if (demorecording)
        {
            CT_SetMessage(&players[consoleplayer], ID_BUDDHA_NA_R, false, NULL);
            return true;
        }
        if (demoplayback)
        {
            CT_SetMessage(&players[consoleplayer], ID_BUDDHA_NA_P, false, NULL);
            return true;
        }
        if (netgame)
        {
            CT_SetMessage(&players[consoleplayer], ID_BUDDHA_NA_N, false, NULL);
            return true;
        }
        player->cheats ^= CF_BUDDHA;
        CT_SetMessage(player, player->cheats & CF_BUDDHA ?
                    ID_BUDDHA_ON : ID_BUDDHA_OFF, false, NULL);
    }
    // [JN] Toggle short tics mode.
    if (I_Input_Activated(INPUT_SHORTTICS))
    {
        if (demorecording)
        {
            CT_SetMessage(&players[consoleplayer], ID_SHORTTICS_NA_R, false, NULL);
            return true;
        }
        if (demoplayback)
        {
            CT_SetMessage(&players[consoleplayer], ID_SHORTTICS_NA_P, false, NULL);
            return true;
        }
        if (netgame)
        {
            CT_SetMessage(&players[consoleplayer], ID_SHORTTICS_NA_N, false, NULL);
            return true;
        }

        lowres_turn = shortticfix ^= 1;
        CT_SetMessage(&players[consoleplayer], lowres_turn ?
                      ID_SHORTTICS_ON : ID_SHORTTICS_OFF, false, NULL);
        return true;
    }
    // [JN] Switch preferred soundtrack.
    if (I_Input_Activated(INPUT_SWITCH_OST))
    {
        if (remaster_ost_r || remaster_ost_o)
        {
            M_ID_RemasterOST(1);
            CT_SetMessage(&players[consoleplayer],
                          snd_remaster_ost == 1 ? ID_OST_REMIX :
                          snd_remaster_ost == 2 ? ID_OST_ORIGINAL : ID_OST_OFF,
                          false, NULL);
        }
        else // (!remaster_ost_r && !remaster_ost_o)
        {
            CT_SetMessage(&players[consoleplayer], ID_OST_NA, false, NULL);
        }
    }

    switch (ev->type)
    {
        case ev_keydown:
            return (true);      // eat key down events

        case ev_keyup:
            return (false);     // always let key up events filter down

        case ev_mouse:
            return (true);      // eat events

        case ev_joystick:
            return (true);      // eat events

        default:
            break;
    }
    return (false);
}

// [crispy] For fast polling.
void G_FastResponder (void)
{
    if (newfastmouse)
    {
        mousex += fastmouse.data2;
        mousey += fastmouse.data3;

        newfastmouse = false;
    }
}

// [crispy]
void G_PrepTiccmd (void)
{
    const boolean strafe = I_Input_Active(INPUT_STRAFE);

    // [JN] Deny camera rotation/looking while active menu in multiplayer.
    if (netgame && (MenuActive || askforquit))
    {
        mousex = 0;
        mousey = 0;
        return;
    }

    if (mousex && !strafe)
    {
        localview.rawangle -= CalcMouseAngle(mousex);
        basecmd.angleturn = CarryAngle(localview.rawangle);
        localview.angle = gp_flip_levels ?
            -(basecmd.angleturn << 16) : (basecmd.angleturn << 16);
        mousex = 0;
    }

    if (!MenuActive && !askforquit && mousey && mouse_look)
    {
        const double vert = CalcMouseVert(mousey) / MLOOKUNIT;
        const int delta = mouse_y_invert ? CarryPitch(-vert) : CarryPitch(vert);
        // [PN] Spectator mouse look
        if (!crl_spectating)
        {
            basecmd.lookdir += delta;
            basecmd.r_lookdir += delta;
        }
        CRL_LimitLookdir(delta);
        mousey = 0;
    }
}

/*
===============================================================================
=
= G_Ticker
=
===============================================================================
*/

void G_Ticker(void)
{
    int i, buf;
    ticcmd_t *cmd = NULL;

//
// do player reborns if needed
//
    for (i = 0; i < MAXPLAYERS; i++)
        if (playeringame[i] && players[i].playerstate == PST_REBORN)
            G_DoReborn(i);

//
// do things to change the game state
//
    while (gameaction != ga_nothing)
    {
        switch (gameaction)
        {
            case ga_loadlevel:
                G_DoLoadLevel();
                break;
            case ga_newgame:
                G_DoNewGame();
                break;
            case ga_loadgame:
                G_DoLoadGame();
                break;
            case ga_savegame:
                G_DoSaveGame();
                break;
            case ga_playdemo:
                G_DoPlayDemo();
                break;
            case ga_rewind:
                G_LoadAutoKeyframe();
                break;
            case ga_screenshot:
                V_ScreenShot("HTIC%02i.%s");
                gameaction = ga_nothing;
                break;
            case ga_completed:
                G_DoCompleted();
                break;
            case ga_worlddone:
                G_DoWorldDone();
                break;
            case ga_victory:
                F_StartFinale();
                break;
            default:
                break;
        }
    }


    // [crispy] demo sync of revenant tracers and RNG (from prboom-plus)
    if (paused & 2 || (!demoplayback && MenuActive && !netgame))
    {
        // [JN] Means: no-op! Stop tics from running while demo is paused.
    }
    else
    {
//
// get commands, check consistancy, and build new consistancy check
//
    //buf = gametic%BACKUPTICS;
    buf = (gametic / ticdup) % BACKUPTICS;

    for (i = 0; i < MAXPLAYERS; i++)
        if (playeringame[i])
        {
            cmd = &players[i].cmd;

            memcpy(cmd, &netcmds[i], sizeof(ticcmd_t));

            if (demoplayback)
                G_ReadDemoTiccmd(cmd);
            if (demorecording)
                G_WriteDemoTiccmd(cmd);

            if (netgame && !netdemo && !(gametic % ticdup))
            {
                if (gametic > BACKUPTICS
                    && consistancy[i][buf] != cmd->consistancy)
                {
                    I_Error("consistency failure (%i should be %i)",
                            cmd->consistancy, consistancy[i][buf]);
                }
                if (players[i].mo)
                    consistancy[i][buf] = players[i].mo->x;
                else
                    consistancy[i][buf] = m_rndindex;
            }
        }

    // [crispy] increase demo tics counter
    if (demoplayback || demorecording)
    {
        defdemotics++;
    }

//
// check for special buttons
//
    for (i = 0; i < MAXPLAYERS; i++)
        if (playeringame[i])
        {
            if (players[i].cmd.buttons & BT_SPECIAL)
            {
                switch (players[i].cmd.buttons & BT_SPECIALMASK)
                {
                    case BTS_PAUSE:
                        paused ^= 1;
                        if (paused)
                        {
                            S_PauseSound();
                        }
                        else
                        {
                            S_ResumeSound();
                        }
                        break;

                    case BTS_SAVEGAME:
                        // [crispy] never override savegames by demo playback
                        if (demoplayback)
                        break;
                        if (!savedescription[0])
                        {
                            if (netgame)
                            {
                                M_StringCopy(savedescription,
                                             DEH_String("NET GAME"),
                                             sizeof(savedescription));
                            }
                            else
                            {
                                M_StringCopy(savedescription,
                                             DEH_String("SAVE GAME"),
                                             sizeof(savedescription));
                            }
                        }
                        savegameslot =
                            (players[i].cmd.
                             buttons & BTS_SAVEMASK) >> BTS_SAVESHIFT;
                        P_RequestSavePreviewCapture();
                        gameaction = ga_savegame;
                        // [crispy] un-pause immediately after saving
                        // (impossible to send save and pause specials within the same tic)
                        if (demorecording && paused)
                        sendpause = true;
                        break;
                }
            }
        }
    }
    // turn inventory off after a certain amount of time
    if (inventory && !(--inventoryTics))
    {
        players[consoleplayer].readyArtifact =
            players[consoleplayer].inventory[inv_ptr].type;
        inventory = false;
    }

    oldleveltime = realleveltime;

    // [crispy] no pause at intermission screen during demo playback 
    // to avoid desyncs (from prboom-plus)
    if ((paused & 2 || (!demoplayback && MenuActive && !netgame)) 
        && gamestate == GS_INTERMISSION)
    {
    return;
    }

//
// do main actions
//
//
// do main actions
//
    switch (gamestate)
    {
        case GS_LEVEL:
            P_Ticker();
            SB_Ticker();
            AM_Ticker();
            G_SaveAutoKeyframe();
            // [JN] Not really needed in single player game.
            if (netgame)
            {
                CT_Ticker();
            }
            // [JN] Target's health widget.
            if (widget_health  || (xhair_draw && xhair_color > 1))
            {
                player_t *player = &players[displayplayer];
                // Do an overflow-safe trace to gather target's health.
                P_AimLineAttack(player->mo, player->mo->angle, MISSILERANGE, true);
            }
            break;
        case GS_INTERMISSION:
            IN_Ticker();
            break;
        case GS_FINALE:
            F_Ticker();
            break;
        case GS_DEMOSCREEN:
            D_PageTicker();
            break;
    }

    // [JN] Reduce message tics independently from framerate and game states.
    // Tics can't go negative.
    MSG_Ticker();

    //
    // [JN] Query time for time-related widgets:
    //

    // Level / DeathMatch timer
    if (widget_time)
    {
        const int time = (deathmatch && TimerGame ? TimerGame : leveltime);
        ID_FormatWidgetTime(ID_Level_Time, sizeof(ID_Level_Time), time, widget_time);
    }
    // Total time
    if (widget_totaltime)
    {
        const int totaltime = totalleveltimes + leveltime;
        ID_FormatWidgetTime(ID_Total_Time, sizeof(ID_Total_Time), totaltime, widget_totaltime);
    }
    // Local time
    if (msg_local_time)
    {
        const time_t t = time(NULL);
        const struct tm *const tm = localtime(&t);

        if (msg_local_time == 1)
        {
            // 12-hour (HH:MM AM/PM)
            // [PN] Always show AM/PM independently of the system locale
            snprintf(ID_Local_Time, sizeof(ID_Local_Time), "%d:%02d %s",
                    (tm->tm_hour % 12 == 0) ? 12 : tm->tm_hour % 12, tm->tm_min,
                    (tm->tm_hour >= 12) ? "PM" : "AM");
        }
        else
        {
            // 24-hour (HH:MM)
            snprintf(ID_Local_Time, sizeof(ID_Local_Time), "%d:%02d", tm->tm_hour, tm->tm_min);
        }
    }
}


/*
==============================================================================

						PLAYER STRUCTURE FUNCTIONS

also see P_SpawnPlayer in P_Things
==============================================================================
*/

/*
====================
=
= G_PlayerFinishLevel
=
= Can when a player completes a level
====================
*/

static void G_PlayerFinishLevel(int player)
{
    player_t *p;
    int i;

/*      // BIG HACK
	inv_ptr = 0;
	curpos = 0;
*/
    // END HACK
    p = &players[player];
    for (i = 0; i < p->inventorySlotNum; i++)
    {
        p->inventory[i].count = 1;
    }
    p->artifactCount = p->inventorySlotNum;

    if (!deathmatch)
    {
        for (i = 0; i < 16; i++)
        {
            P_PlayerUseArtifact(p, arti_fly);
        }
    }
    memset(p->powers, 0, sizeof(p->powers));
    memset(p->keys, 0, sizeof(p->keys));
    playerkeys = 0;
//      memset(p->inventory, 0, sizeof(p->inventory));
    if (p->chickenTics)
    {
        p->readyweapon = p->mo->special1.i;       // Restore weapon
        p->chickenTics = 0;
    }
    p->messageTics = 0;
    p->messageCenteredTics = 0;
    p->targetsheathTics = 0;
    p->lookdir = p->oldlookdir = 0;
    p->r_lookdir = p->r_oldlookdir = 0;
    p->mo->flags &= ~MF_SHADOW; // Remove invisibility
    p->extralight = 0;          // Remove weapon flashes
    p->fixedcolormap = 0;       // Remove torch
    p->damagecount = 0;         // No palette changes
    p->bonuscount = 0;
    p->rain1 = NULL;
    p->rain2 = NULL;
    if (p == &players[consoleplayer])
    {
        SB_state = -1;          // refresh the status bar
    }
    // [JN] Return controls to the player.
    crl_spectating = 0;
}

/*
====================
=
= G_PlayerReborn
=
= Called after a player dies
= almost everything is cleared and initialized
====================
*/

void G_PlayerReborn(int player)
{
    player_t *p;
    int i;
    int frags[MAXPLAYERS];
    int killcount, itemcount, secretcount;
    boolean secret;

    secret = false;
    memcpy(frags, players[player].frags, sizeof(frags));
    killcount = players[player].killcount;
    itemcount = players[player].itemcount;
    secretcount = players[player].secretcount;

    p = &players[player];
    if (p->didsecret)
    {
        secret = true;
    }
    memset(p, 0, sizeof(*p));

    memcpy(players[player].frags, frags, sizeof(players[player].frags));
    players[player].killcount = killcount;
    players[player].itemcount = itemcount;
    players[player].secretcount = secretcount;

    p->usedown = p->attackdown = true;  // don't do anything immediately
    p->playerstate = PST_LIVE;
    p->health = MAXHEALTH;
    p->readyweapon = p->pendingweapon = wp_goldwand;
    p->weaponowned[wp_staff] = true;
    p->weaponowned[wp_goldwand] = true;
    p->messageTics = 0;
    p->messageCenteredTics = 0;
    p->targetsheathTics = 0;
    p->lookdir = 0;
    p->r_lookdir = 0;
    p->ammo[am_goldwand] = 50;
    for (i = 0; i < NUMAMMO; i++)
    {
        p->maxammo[i] = maxammo[i];
    }
    if (gamemap == 9 || secret)
    {
        p->didsecret = true;
    }
    if (p == &players[consoleplayer])
    {
        SB_state = -1;          // refresh the status bar
        inv_ptr = 0;            // reset the inventory pointer
        curpos = 0;
    }
}

/*
====================
=
= G_CheckSpot
=
= Returns false if the player cannot be respawned at the given mapthing_t spot
= because something is occupying it
====================
*/

static boolean G_CheckSpot(int playernum, const mapthing_t *const mthing)
{
    fixed_t x, y;
    subsector_t *ss;
    unsigned an;
    mobj_t *mo;

    x = mthing->x << FRACBITS;
    y = mthing->y << FRACBITS;

    players[playernum].mo->flags2 &= ~MF2_PASSMOBJ;
    if (!P_CheckPosition(players[playernum].mo, x, y))
    {
        players[playernum].mo->flags2 |= MF2_PASSMOBJ;
        return false;
    }
    players[playernum].mo->flags2 |= MF2_PASSMOBJ;

// spawn a teleport fog
    ss = R_PointInSubsector(x, y);
    an = ((unsigned) ANG45 * (mthing->angle / 45)) >> ANGLETOFINESHIFT;

    mo = P_SpawnMobj(x + 20 * finecosine[an], y + 20 * finesine[an],
                     ss->sector->floorheight + TELEFOGHEIGHT, MT_TFOG);

    if (players[consoleplayer].viewz != 1)
        S_StartSound(mo, sfx_telept);   // don't start sound on first frame

    return true;
}

/*
====================
=
= G_DeathMatchSpawnPlayer
=
= Spawns a player at one of the random death match spots
= called at level load and each death
====================
*/

void G_DeathMatchSpawnPlayer(int playernum)
{
    int i, j;
    int selections;

    selections = deathmatch_p - deathmatchstarts;
    if (selections < 4)
        I_Error("Only %i deathmatch spots, 4 required", selections);

    for (j = 0; j < 20; j++)
    {
        i = P_Random() % selections;
        if (G_CheckSpot(playernum, &deathmatchstarts[i]))
        {
            deathmatchstarts[i].type = playernum + 1;
            P_SpawnPlayer(&deathmatchstarts[i]);
            return;
        }
    }

// no good spot, so the player will probably get stuck
    P_SpawnPlayer(&playerstarts[playernum]);
}

// [crispy] clear the "savename" variable,
// i.e. restart level from scratch upon resurrection
void G_ClearSavename (void)
{
    M_StringCopy(savename, "", sizeof(savename));
}

/*
====================
=
= G_DoReborn
=
====================
*/

static void G_DoReborn(int playernum)
{
    int i;

    // quit demo unless -demoextend
    if (!demoextend && G_CheckDemoStatus())
        return;
    if (!netgame)
        gameaction = ga_loadlevel;      // reload the level from scratch
    else
    {                           // respawn at the start
        players[playernum].mo->player = NULL;   // dissasociate the corpse

        // spawn at random spot if in death match
        if (deathmatch)
        {
            G_DeathMatchSpawnPlayer(playernum);
            return;
        }

        if (G_CheckSpot(playernum, &playerstarts[playernum]))
        {
            P_SpawnPlayer(&playerstarts[playernum]);
            return;
        }
        // try to spawn at one of the other players spots
        for (i = 0; i < MAXPLAYERS; i++)
            if (G_CheckSpot(playernum, &playerstarts[i]))
            {
                playerstarts[i].type = playernum + 1;   // fake as other player
                P_SpawnPlayer(&playerstarts[i]);
                playerstarts[i].type = i + 1;   // restore
                return;
            }
        // he's going to be inside something.  Too bad.
        P_SpawnPlayer(&playerstarts[playernum]);
    }
}


void G_ScreenShot(void)
{
    gameaction = ga_screenshot;
}


/*
====================
=
= G_DoCompleted
=
====================
*/

boolean secretexit;

void G_ExitLevel(void)
{
    secretexit = false;
    gameaction = ga_completed;
}

void G_SecretExitLevel(void)
{
    secretexit = true;
    gameaction = ga_completed;
}

// [crispy] format time for level statistics
#define TIMESTRSIZE 16
static void G_FormatLevelStatTime(char *str, int tics)
{
    int exitHours, exitMinutes;
    float exitTime, exitSeconds;

    exitTime = (float) tics / 35;
    exitHours = exitTime / 3600;
    exitTime -= exitHours * 3600;
    exitMinutes = exitTime / 60;
    exitTime -= exitMinutes * 60;
    exitSeconds = exitTime;

    if (exitHours)
    {
        M_snprintf(str, TIMESTRSIZE, "%d:%02d:%05.2f",
                    exitHours, exitMinutes, exitSeconds);
    }
    else
    {
        M_snprintf(str, TIMESTRSIZE, "%01d:%05.2f", exitMinutes, exitSeconds);
    }
}

// [crispy] Write level statistics upon exit
static void G_WriteLevelStat(void)
{
    FILE *fstream;

    int i, playerKills = 0, playerItems = 0, playerSecrets = 0;

    char levelString[8];
    char levelTimeString[TIMESTRSIZE];
    char totalTimeString[TIMESTRSIZE];
    char *decimal;

    static boolean firsttime = true;

    if (firsttime)
    {
        firsttime = false;
        fstream = M_fopen("levelstat.txt", "w");
    }
    else
    {
        fstream = M_fopen("levelstat.txt", "a");
    }

    if (fstream == NULL)
    {
        fprintf(stderr, "G_WriteLevelStat: Unable to open levelstat.txt for writing!\n");
        return;
    }

    M_snprintf(levelString, sizeof(levelString), "E%dM%d",
                gameepisode, gamemap);

    G_FormatLevelStatTime(levelTimeString, leveltime);
    G_FormatLevelStatTime(totalTimeString, totalleveltimes + leveltime);

    // Total time ignores centiseconds
    decimal = strchr(totalTimeString, '.');
    if (decimal != NULL)
    {
        *decimal = '\0';
    }

    for (i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i])
        {
            playerKills += players[i].killcount;
            playerItems += players[i].itemcount;
            playerSecrets += players[i].secretcount;
        }
    }

    fprintf(fstream, "%s%s - %s (%s)  K: %d/%d  I: %d/%d  S: %d/%d\n",
            levelString, (secretexit ? "s" : ""),
            levelTimeString, totalTimeString, playerKills, totalkills, 
            playerItems, totalitems, playerSecrets, totalsecret);

    fclose(fstream);
}

static void G_DoCompleted(void)
{
    int i;
    static const int afterSecret[5] = { 7, 5, 5, 5, 4 };

    // [crispy] Write level statistics upon exit
    if (M_ParmExists("-levelstat"))
    {
        G_WriteLevelStat();
    }

    gameaction = ga_nothing;

    // quit demo unless -demoextend
    if (!demoextend && G_CheckDemoStatus())
    {
        return;
    }
    for (i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i])
        {
            G_PlayerFinishLevel(i);
        }
    }
    prevmap = gamemap;
    if (secretexit == true)
    {
        gamemap = 9;
    }
    else if (gamemap == 9)
    {                           // Finished secret level
        gamemap = afterSecret[gameepisode - 1];
        // [JN] Force set "didsecret" flag, so cross mark
        // will not dissapear on interlude screen.
        for (i = 0 ; i < MAXPLAYERS ; i++)
        {
            players[i].didsecret = true;
        }
    }
    else if (gamemap == 8)
    {
        // [crispy] track intermission at end of episode
        finalintermission = true;
    }
    else
    {
        gamemap++;
    }

    // [crispy] CPhipps - total time for all completed levels
    // cph - modified so that only whole seconds are added to the totalleveltimes
    // value; so our total is compatible with the "naive" total of just adding
    // the times in seconds shown for each level. Also means our total time
    // will agree with Compet-n.
    totaltimes = (totalleveltimes += (leveltime - leveltime % TICRATE));

    gamestate = GS_INTERMISSION;
    IN_Start();
}

//============================================================================
//
// G_WorldDone
//
//============================================================================

void G_WorldDone(void)
{
    gameaction = ga_worlddone;

    // [crispy] track intermission at end of episode
    if (finalintermission)
    {
        gameaction = ga_victory;
    }
}

//============================================================================
//
// G_DoWorldDone
//
//============================================================================

static void G_DoWorldDone(void)
{
    // [JN] jff 3/17/98 allow new level's music to be loaded
    idmusnum = -1;
    gamestate = GS_LEVEL;
    G_DoLoadLevel();
    gameaction = ga_nothing;
    // [JN] jff 4/12/98 clear any marks on the automap
    AM_ClearMarks();
}

//---------------------------------------------------------------------------
//
// PROC G_LoadGame
//
// Can be called by the startup code or the menu task.
//
//---------------------------------------------------------------------------

void G_LoadGame(char *name)
{
    M_StringCopy(savename, name, sizeof(savename));
    gameaction = ga_loadgame;
}

// [PN] Retry loading after user confirms force-load on savegame WAD mismatch.
void G_ForceLoadGame(void)
{
    force_loadgame = true;
    gameaction = ga_loadgame;
}

//---------------------------------------------------------------------------
//
// PROC G_DoLoadGame
//
// Called by G_Ticker based on gameaction.
//
//---------------------------------------------------------------------------

#define VERSIONSIZE 16
static const byte savegame_wad_header[4] = {'P', 'W', 'A', 'D'};

// [PN] Resolve source WAD and map lump name for the savegame map.
static const char *G_GetMapWadName(int episode, int map, char *mapname)
{
    int lumpnum;

    M_snprintf(mapname, 9, "E%dM%d", episode, map);
    lumpnum = W_CheckNumForName(mapname);

    if (lumpnum < 0)
    {
        return NULL;
    }

    return W_WadNameForLump(lumpinfo[lumpnum]);
}

// [crispy] point to active artifact after load
void G_RestoreArtifactPointer(void)
{
    const player_t *const p = &players[consoleplayer];

    for (int i = 0; i < p->inventorySlotNum; i++)
    {
        if (p->inventory[i].type == p->readyArtifact)
        {
            curpos = inv_ptr = i;
            curpos = (curpos > CURPOS_MAX) ? CURPOS_MAX : curpos;
            break;
        }
    }
}

void G_DoLoadGame(void)
{
    int i;
    int a, b, c;
    int d, e, f;
    byte wad_header[4];
    boolean force_load_requested;
    boolean terminated = false;
    char savestr[SAVESTRINGSIZE];
    char save_wad[SAVEGAME_WADNAMESIZE];
    char mapname[9];
    char vcheck[VERSIONSIZE], readversion[VERSIONSIZE];
    const char *map_wad;


    gameaction = ga_nothing;
    force_load_requested = force_loadgame;
    force_loadgame = false;

    SV_OpenRead(savename);

    // [JN] Do not erase save data,
    // it will be needed for "On death action" feature.
    /*
    free(savename);
    savename = NULL;
    */

    // Skip the description field
    SV_Read(savestr, SAVESTRINGSIZE);

    memset(vcheck, 0, sizeof(vcheck));
    DEH_snprintf(vcheck, VERSIONSIZE, "version %i", HERETIC_VERSION);
    SV_Read(readversion, VERSIONSIZE);

    if (strncmp(readversion, vcheck, VERSIONSIZE) != 0)
    {                           // Bad version
        SV_Close();
        return;
    }
    gameskill = SV_ReadByte();
    gameepisode = SV_ReadByte();
    gamemap = SV_ReadByte();
    // [JN] Read chosen by IDMUS music from saved game.
    idmusnum = SV_ReadByte();
    // [JN] jff 3/18/98 account for unsigned byte
    if (idmusnum == 255)
    {
        idmusnum = -1;
    }
    for (i = 0; i < MAXPLAYERS; i++)
    {
        playeringame[i] = SV_ReadByte();
    }

    for (i = 0; i < 4; i++)
    {
        wad_header[i] = SV_ReadByte();
    }

    if (memcmp(wad_header, savegame_wad_header, sizeof(wad_header)) != 0)
    {
        SV_Close();
        return;
    }

    SV_Read(save_wad, SAVEGAME_WADNAMESIZE);

    for (i = 0; i < SAVEGAME_WADNAMESIZE; i++)
    {
        if (save_wad[i] == '\0')
        {
            terminated = true;
            break;
        }
    }

    if (!terminated)
    {
        save_wad[SAVEGAME_WADNAMESIZE - 1] = '\0';
    }

    map_wad = G_GetMapWadName(gameepisode, gamemap, mapname);

    // [PN] Check WAD compatibility only on first load attempt.
    // Force-load retry (after confirmation) must bypass this prompt.
    if (!force_load_requested && save_wad[0] != '\0'
    && (map_wad == NULL || strcasecmp(save_wad, map_wad) != 0))
    {
        MN_ForceLoadGame(save_wad, map_wad, mapname);
        SV_Close();
        return;
    }

    // Load a base level
    G_InitNew(gameskill, gameepisode, gamemap);

    // Create leveltime
    a = SV_ReadByte();
    b = SV_ReadByte();
    c = SV_ReadByte();
    leveltime = (a << 16) + (b << 8) + c;

    // [JN] Create total level time
    d = SV_ReadByte();
    e = SV_ReadByte();
    f = SV_ReadByte();
    totalleveltimes = (d << 16) + (e << 8) + f;

    // De-archive all the modifications
    P_UnArchivePlayers();
    P_UnArchiveWorld();
    P_UnArchiveThinkers();
    P_UnArchiveSpecials();
    P_RestoreTargets();
    // [JN] Restore automap marks.
    P_UnArchiveAutomap();
    // [plums] restore old sector specials.
    P_UnArchiveOldSpecials();
    // [PN] Restore gameplay settings.
    fastparm = (SV_ReadByte() != 0);
    respawnparm = (SV_ReadByte() != 0);
    coop_spawns = (SV_ReadByte() != 0);

    // [crispy] point to active artifact after load
    G_RestoreArtifactPointer();

    if (SV_ReadByte() != SAVE_GAME_TERMINATOR)
    {                           // Missing savegame termination marker
        I_Error("Bad savegame");
    }

    SV_Close();

    // Draw the pattern into the back screen
    R_FillBackScreen();

    // [crispy] if the player is dead in this savegame,
    // do not consider it for reload
    if (players[consoleplayer].health <= 0)
	G_ClearSavename();

    // [JN] If "On death action" is set to "last save",
    // then prevent holded "use" button to work for next few tics.
    // This fixes imidiate pressing on wall upon reloading
    // a save game, if "use" button is kept pressed.
    if (singleplayer && gp_death_use_action == 1)
	players[consoleplayer].usedown = true;
}


/*
====================
=
= G_InitNew
=
= Can be called by the startup code or the menu task
= consoleplayer, displayplayer, playeringame[] should be set
====================
*/

skill_t d_skill;
int d_episode;
int d_map;

void G_DeferedInitNew(skill_t skill, int episode, int map)
{
    d_skill = skill;
    d_episode = episode;
    d_map = map;
    G_ClearSavename();
    gameaction = ga_newgame;

    // [crispy] if a new game is started during demo recording, start a new demo
    if (demorecording)
    {
	G_CheckDemoStatus();
	Z_Free(demoname);
	G_RecordDemo(skill, 1, episode, map, orig_demoname);
    }
}

static void G_DoNewGame(void)
{
    // [JN] Andrey Budko: allow new level's music to be loaded
    idmusnum = -1;
    coop_spawns = false;
    G_ResetRewind(true);
    G_InitNew(d_skill, d_episode, d_map);
    gameaction = ga_nothing;
}

// [PN] Keep runtime monster behavior in sync with gameplay parameter flags.
static void G_ApplyGameplaySettings(skill_t skill)
{
    int i;
    int speed;

    respawnmonsters = respawnparm;

    // [PN] Set monster missile speeds.
    speed = (fastparm || skill == sk_nightmare) ? 1 : 0;
    for (i = 0; MonsterMissileInfo[i].type != -1; i++)
    {
        mobjinfo[MonsterMissileInfo[i].type].speed
            = MonsterMissileInfo[i].speed[speed] << FRACBITS;
    }
}

void G_InitNew(skill_t skill, int episode, int map)
{
    int i;
    // [JN] Support for sky textures from H+H IWAD.
    static const char *skyLumpNames[2][5] = {
        { "SKY1", "SKY2", "SKY3", "SKY1", "SKY3" },
        { "SKY1", "SKY2", "SKY3", "SKY4", "SKY5" }
    };
    const boolean RemasterSky = (R_CheckTextureNumForName(DEH_String("SKY4")) != -1)
                             && (R_CheckTextureNumForName(DEH_String("SKY5")) != -1);
    const char *ep6Sky = DEH_String(RemasterSky ? "SKY6" : "SKY1");

    if (paused)
    {
        paused = false;
        S_ResumeSound();
    }
    if (skill < sk_baby)
        skill = sk_baby;
    if (skill > sk_nightmare)
        skill = sk_nightmare;
    if (episode < 1)
        episode = 1;
    // Up to 9 episodes for testing
    if (episode > 9)
        episode = 9;
    if (map < 1)
        map = 1;
    if (map > 9)
        map = 9;
    M_ClearRandom();
    G_ApplyGameplaySettings(skill);
    // Force players to be initialized upon first level load
    for (i = 0; i < MAXPLAYERS; i++)
    {
        players[i].playerstate = PST_REBORN;
        players[i].didsecret = false;
    }
    // Set up a bunch of globals
    usergame = true;            // will be set false if a demo
    paused = false;
    demorecording = false;
    demoplayback = false;
    netdemo = false;
    // [JN] Reset automap scale. Fixes:
    // https://doomwiki.org/wiki/Automap_scale_preserved_after_warps_in_Heretic_and_Hexen
    automapactive = false; 
    // [JN] jff 4/16/98 force marks on automap cleared every new level start
    AM_ClearMarks();
    gameepisode = episode;
    gamemap = map;
    gameskill = skill;

    // [crispy] CPhipps - total time for all completed levels
    totalleveltimes = 0;

    // [crispy] track intermission at end of episode
    finalintermission = false;

    defdemotics = 0;

    // Set the sky map
    if (episode > 5)
    {
        skytexture = R_TextureNumForName(ep6Sky);
    }
    else
    {
        skytexture = R_TextureNumForName(DEH_String(skyLumpNames[RemasterSky][episode - 1]));
    }

//
// give one null ticcmd_t
//
#if 0
    gametic = 0;
    maketic = 1;
    for (i = 0; i < MAXPLAYERS; i++)
        nettics[i] = 1;         // one null event for this gametic
    memset(localcmds, 0, sizeof(localcmds));
    memset(netcmds, 0, sizeof(netcmds));
#endif
    G_DoLoadLevel();
}

// -----------------------------------------------------------------------------
// G_DoSelectiveGame
//  [JN] Start new game with given parameters in "Level select" menu.
// -----------------------------------------------------------------------------

void G_DoSelectiveGame (int choice)
{
    int i;
    player_t *plr = &players[consoleplayer];
    // [JN] Andrey Budko: allow new level's music to be loaded
    idmusnum = -1;
    demoplayback = false;
    netdemo = false;
    netgame = false;
    deathmatch = false;
    // [crispy] reset game speed after demo fast-forward
    singletics = false;
    // [JN] jff 4/16/98 force marks on automap cleared every new level start
    AM_ClearMarks();
    playeringame[1] = playeringame[2] = playeringame[3] = 0;
    consoleplayer = 0;
    gameaction = ga_nothing;
    automapactive = false;

    // Close "Level select" menu
    MenuActive = false;

    // [PN] Must be set before G_InitNew(), because level loading happens there.
    fastparm = level_select[22];
    respawnparm = level_select[23];
    coop_spawns = level_select[34];

    G_ResetRewind(true);
    G_InitNew (level_select[0],
               gamemode == shareware ? 1 : level_select[1],
               level_select[2]); 

    // Health
    plr->health = level_select[3];
    plr->mo->health = level_select[3];

    // Armor
    plr->armorpoints = level_select[4];
    // Armor type. Set to 0 if no armor given.
    plr->armortype = level_select[5] == 0 ? 0 : level_select[5];

    // Weapons
    plr->weaponowned[wp_gauntlets]  = level_select[6];
    plr->weaponowned[wp_crossbow]   = level_select[7];
    plr->weaponowned[wp_blaster]    = level_select[8];
    plr->weaponowned[wp_skullrod]   = gamemode == shareware ? 0 : level_select[9];
    plr->weaponowned[wp_phoenixrod] = gamemode == shareware ? 0 : level_select[10];
    plr->weaponowned[wp_mace]       = gamemode == shareware ? 0 : level_select[11];

    // Bag of Holding
    plr->backpack = level_select[12];
    if (level_select[12])
    {
        for (i = 0 ; i < NUMAMMO ; i++)
        {
            plr->maxammo[i] *= 2;
        }
    }

    // Ammo
    plr->ammo[0] = level_select[13]; // Wand crystals
    plr->ammo[1] = level_select[14]; // Ethereal arrows
    plr->ammo[2] = level_select[15]; // Claw orbs
    plr->ammo[3] = level_select[16]; // Hellstaff runes
    plr->ammo[4] = level_select[17]; // Flame orbs
    plr->ammo[5] = level_select[18]; // Mace spheres

    // Keys
    plr->keys[0] = level_select[19]; // Yellow key
    plr->keys[1] = level_select[20]; // Green key
    plr->keys[2] = level_select[21]; // Blue key

    // Artifacts
    for (i = 0 ; i < level_select[24] ; i++) P_GiveArtifact(plr, arti_health, NULL);
    for (i = 0 ; i < level_select[25] ; i++) P_GiveArtifact(plr, arti_superhealth, NULL);
    for (i = 0 ; i < level_select[26] ; i++) P_GiveArtifact(plr, arti_firebomb, NULL);
    for (i = 0 ; i < level_select[27] ; i++) P_GiveArtifact(plr, arti_tomeofpower, NULL);
    for (i = 0 ; i < level_select[28] ; i++) P_GiveArtifact(plr, arti_invulnerability, NULL);
    for (i = 0 ; i < level_select[29] ; i++) P_GiveArtifact(plr, arti_egg, NULL);
    for (i = 0 ; i < level_select[30] ; i++) P_GiveArtifact(plr, arti_teleport, NULL);
    for (i = 0 ; i < level_select[31] ; i++) P_GiveArtifact(plr, arti_invisibility, NULL);
    for (i = 0 ; i < level_select[32] ; i++) P_GiveArtifact(plr, arti_fly, NULL);
    for (i = 0 ; i < level_select[33] ; i++) P_GiveArtifact(plr, arti_torch, NULL);
}


/*
===============================================================================

							DEMO RECORDING

===============================================================================
*/

#define DEMOMARKER      0x80
#define DEMOHEADER_RESPAWN    0x20
#define DEMOHEADER_LONGTICS   0x10
#define DEMOHEADER_NOMONSTERS 0x02

// [crispy] demo progress bar and timer widget
int defdemotics = 0, deftotaldemotics;

static void G_ReadDemoTiccmd(ticcmd_t *const cmd)
{
    if (*demo_p == DEMOMARKER)
    {                           // end of demo data stream
        G_CheckDemoStatus();
        return;
    }
    cmd->forwardmove = ((signed char) *demo_p++);
    cmd->sidemove = ((signed char) *demo_p++);

    // If this is a longtics demo, read back in higher resolution

    if (longtics)
    {
        cmd->angleturn = *demo_p++;
        cmd->angleturn |= (*demo_p++) << 8;
    }
    else
    {
        cmd->angleturn = ((unsigned char) *demo_p++) << 8;
    }

    cmd->buttons = (unsigned char) *demo_p++;
    cmd->lookfly = (unsigned char) *demo_p++;
    cmd->arti = (unsigned char) *demo_p++;
}

// Increase the size of the demo buffer to allow unlimited demos

static void IncreaseDemoBuffer(void)
{
    int current_length;
    byte *new_demobuffer;
    byte *new_demop;
    int new_length;

    // Find the current size

    current_length = demoend - demobuffer;

    // Generate a new buffer twice the size
    new_length = current_length * 2;

    new_demobuffer = Z_Malloc(new_length, PU_STATIC, 0);
    new_demop = new_demobuffer + (demo_p - demobuffer);

    // Copy over the old data

    memcpy(new_demobuffer, demobuffer, current_length);

    // Free the old buffer and point the demo pointers at the new buffer.

    Z_Free(demobuffer);

    demobuffer = new_demobuffer;
    demo_p = new_demop;
    demoend = demobuffer + new_length;
}

static void G_WriteDemoTiccmd(ticcmd_t *const cmd)
{
    byte *demo_start;

    if (I_Input_Active(INPUT_DEMO_QUIT)) // press to end demo recording
        G_CheckDemoStatus();

    demo_start = demo_p;

    *demo_p++ = cmd->forwardmove;
    *demo_p++ = cmd->sidemove;

    // If this is a longtics demo, record in higher resolution

    if (longtics)
    {
        *demo_p++ = (cmd->angleturn & 0xff);
        *demo_p++ = (cmd->angleturn >> 8) & 0xff;
    }
    else
    {
        *demo_p++ = cmd->angleturn >> 8;
    }

    *demo_p++ = cmd->buttons;
    *demo_p++ = cmd->lookfly;
    *demo_p++ = cmd->arti;

    // reset demo pointer back
    demo_p = demo_start;

    if (demo_p > demoend - 16)
    {
        // [crispy] unconditionally disable savegame and demo limits
        /*
        if (vanilla_demo_limit)
        {
            // no more space
            G_CheckDemoStatus();
            return;
        }
        else
        */
        {
            // Vanilla demo limit disabled: unlimited
            // demo lengths!

            IncreaseDemoBuffer();
        }
    }

    G_ReadDemoTiccmd(cmd);      // make SURE it is exactly the same
}



/*
===================
=
= G_RecordDemo
=
===================
*/

void G_RecordDemo(skill_t skill, int numplayers, int episode, int map,
                  const char *name)
{
    size_t demoname_size;
    int i;
    int maxsize;

    // [crispy] demo file name suffix counter
    static unsigned int j = 0;
    FILE *fp = NULL;

    // [crispy] the name originally chosen for the demo, i.e. without "-00000"
    if (!orig_demoname)
    {
	orig_demoname = name;
    }

    //!
    // @category demo
    //
    // Record or playback a demo with high resolution turning.
    //

    longtics = D_NonVanillaRecord(M_ParmExists("-longtics"),
                                  "vvHeretic longtics demo");

    // If not recording a longtics demo, record in low res

    lowres_turn = !longtics;

    //!
    // @category demo
    //
    // Don't smooth out low resolution turning when recording a demo.
    //

    shortticfix = (!M_ParmExists("-noshortticfix"));
    //[crispy] make shortticfix the default

    G_ResetRewind(true);
    G_InitNew(skill, episode, map);
    usergame = false;
    demoname_size = strlen(name) + 5 + 6; // [crispy] + 6 for "-00000"
    demoname = Z_Malloc(demoname_size, PU_STATIC, NULL);
    M_snprintf(demoname, demoname_size, "%s.lmp", name);
    maxsize = 0x20000;

    // [crispy] prevent overriding demos by adding a file name suffix
    for ( ; j <= 99999 && (fp = fopen(demoname, "rb")) != NULL; j++)
    {
	M_snprintf(demoname, demoname_size, "%s-%05d.lmp", name, j);
	fclose (fp);
    }

    //!
    // @arg <size>
    // @category demo
    // @vanilla
    //
    // Specify the demo buffer size (KiB)
    //

    i = M_CheckParmWithArgs("-maxdemo", 1);
    if (i)
        maxsize = atoi(myargv[i + 1]) * 1024;
    demobuffer = Z_Malloc(maxsize, PU_STATIC, NULL);
    demoend = demobuffer + maxsize;

    demo_p = demobuffer;
    *demo_p++ = skill;
    *demo_p++ = episode;
    *demo_p++ = map;

    // Write special parameter bits onto player one byte.
    // This aligns with vvHeretic demo usage:
    //   0x20 = -respawn
    //   0x10 = -longtics
    //   0x02 = -nomonsters

    *demo_p = 1; // assume player one exists
    if (D_NonVanillaRecord(respawnparm, "vvHeretic -respawn header flag"))
    {
        *demo_p |= DEMOHEADER_RESPAWN;
    }
    if (longtics)
    {
        *demo_p |= DEMOHEADER_LONGTICS;
    }
    if (D_NonVanillaRecord(nomonsters, "vvHeretic -nomonsters header flag"))
    {
        *demo_p |= DEMOHEADER_NOMONSTERS;
    }
    demo_p++;

    for (i = 1; i < MAXPLAYERS; i++)
        *demo_p++ = playeringame[i];

    demorecording = true;
}

/*
================================================================================
=
= G_DemoProgressBar
=
= [crispy] demo progress bar
=
================================================================================
*/

static void G_DemoProgressBar (const int lumplength)
{
    int   numplayersingame = 0;
    byte *demo_ptr = demo_p;

    for (int i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i])
        {
            numplayersingame++;
        }
    }

    deftotaldemotics = defdemotics = 0;

    while (*demo_ptr != DEMOMARKER && (demo_ptr - demobuffer) < lumplength)
    {
        // [JN] Note: Heretic using extra two pointers: lookfly and arti,
        // so unlike Doom (5 : 4) we using (7 : 6) here.
        // Thanks to Roman Fomin for pointing out.
        demo_ptr += numplayersingame * (longtics ? 7 : 6);
        deftotaldemotics++;
    }
}

/*
===================
=
= G_PlayDemo
=
===================
*/

static const char *defdemoname;

void G_DeferedPlayDemo(const char *name)
{
    defdemoname = name;
    gameaction = ga_playdemo;

    // [crispy] fast-forward demo up to the desired map
    if (demowarp)
    {
        nodrawers = true;
        singletics = true;
    }
}

void G_DoPlayDemo(void)
{
    skill_t skill;
    int i, lumpnum, episode, map;
    int lumplength; // [crispy]

    gameaction = ga_nothing;
    lumpnum = W_GetNumForName(defdemoname);
    demobuffer = W_CacheLumpNum(lumpnum, PU_STATIC);

    // [crispy] ignore empty demo lumps
    lumplength = W_LumpLength(lumpnum);
    if (lumplength < 0xd)
    {
        demoplayback = true;
        G_CheckDemoStatus();
        return;
    }

    demo_p = demobuffer;
    skill = *demo_p++;
    episode = *demo_p++;
    map = *demo_p++;

    // vvHeretic allows extra options to be stored in the upper bits of
    // the player 1 present byte. However, this is a non-vanilla extension.
    if (D_NonVanillaPlayback((*demo_p & DEMOHEADER_LONGTICS) != 0,
                             lumpnum, "vvHeretic longtics demo"))
    {
        longtics = true;
    }
    if (D_NonVanillaPlayback((*demo_p & DEMOHEADER_RESPAWN) != 0,
                             lumpnum, "vvHeretic -respawn header flag"))
    {
        respawnparm = true;
    }
    if (D_NonVanillaPlayback((*demo_p & DEMOHEADER_NOMONSTERS) != 0,
                             lumpnum, "vvHeretic -nomonsters header flag"))
    {
        nomonsters = true;
    }

    for (i = 0; i < MAXPLAYERS; i++)
        playeringame[i] = (*demo_p++) != 0;

    if (playeringame[1] || M_CheckParm("-solo-net") > 0
                        || M_CheckParm("-netdemo") > 0)
    {
    	netgame = true;
        solonet = true;
    }

    precache = false;           // don't spend a lot of time in loadlevel
    // [PN] Force to reset rewind key frames in demos.
    G_ResetRewind(true);
    G_InitNew(skill, episode, map);
    precache = true;
    usergame = false;
    demoplayback = true;

    if (netgame == true)
    {
      netdemo = true;
    }

    // [crispy] demo progress bar
    G_DemoProgressBar(lumplength);
}


/*
===================
=
= G_TimeDemo
=
===================
*/

void G_TimeDemo(char *name)
{
    skill_t skill;
    int episode, map, i;
    int lumpnum, lumplength; // [crispy]

    demobuffer = demo_p = W_CacheLumpName(name, PU_STATIC);

    // [crispy] ignore empty demo lumps
    lumpnum = W_GetNumForName(name);
    lumplength = W_LumpLength(lumpnum);
    if (lumplength < 0xd)
    {
        demoplayback = true;
        G_CheckDemoStatus();
        return;
    }

    skill = *demo_p++;
    episode = *demo_p++;
    map = *demo_p++;

    // Read special parameter bits: see G_RecordDemo() for details.
    longtics = (*demo_p & DEMOHEADER_LONGTICS) != 0;

    // don't overwrite arguments from the command line
    respawnparm |= (*demo_p & DEMOHEADER_RESPAWN) != 0;
    nomonsters  |= (*demo_p & DEMOHEADER_NOMONSTERS) != 0;

    for (i = 0; i < MAXPLAYERS; i++)
    {
        playeringame[i] = (*demo_p++) != 0;
    }

    if (playeringame[1] || M_CheckParm("-solo-net") > 0
                        || M_CheckParm("-netdemo") > 0)
    {
      netgame = true;
      solonet = true;
    }

    G_ResetRewind(true);
    G_InitNew(skill, episode, map);
    starttime = I_GetTime();

    // [JN] Disable rendering the screen entirely.
    nodrawers = M_CheckParm ("-nodraw");

    usergame = false;
    demoplayback = true;
    timingdemo = true;
    singletics = true;

    if (netgame == true)
    {
      netdemo = true;
    }

    // [crispy] demo progress bar
    G_DemoProgressBar(lumplength);
}

#define DEMO_FOOTER_SEPARATOR "\n"
#define NUM_DEMO_FOOTER_LUMPS 4

static size_t WriteCmdLineLump(MEMFILE *stream)
{
    int i;
    long pos;
    char *tmp, **filenames;

    filenames = W_GetWADFileNames();

    pos = mem_ftell(stream);

    tmp = M_StringJoin("-iwad \"", M_BaseName(filenames[0]), "\"", NULL);
    mem_fputs(tmp, stream);
    free(tmp);

    if (filenames[1])
    {
        mem_fputs(" -file", stream);

        for (i = 1; filenames[i]; i++)
        {
            tmp = M_StringJoin(" \"", M_BaseName(filenames[i]), "\"", NULL);
            mem_fputs(tmp, stream);
            free(tmp);
        }
    }

    filenames = DEH_GetFileNames();

    if (filenames)
    {
        mem_fputs(" -deh", stream);

        for (i = 0; filenames[i]; i++)
        {
            tmp = M_StringJoin(" \"", M_BaseName(filenames[i]), "\"", NULL);
            mem_fputs(tmp, stream);
            free(tmp);
        }
    }

    mem_fputs(" -complevel 0", stream);

    if (M_CheckParm("-solo-net"))
    {
        mem_fputs(" -solo-net", stream);
    }

    return mem_ftell(stream) - pos;
}

static long WriteFileInfo(const char *name, size_t size, long filepos,
                          MEMFILE *stream)
{
    filelump_t fileinfo = { 0 };

    fileinfo.filepos = LONG(filepos);
    fileinfo.size = LONG(size);

    if (name)
    {
        size_t len = strnlen(name, 8);
        if (len < 8)
        {
            len++;
        }
        memcpy(fileinfo.name, name, len);
    }

    mem_fwrite(&fileinfo, 1, sizeof(fileinfo), stream);

    filepos += size;
    return filepos;
}

static void G_AddDemoFooter(void)
{
    byte *data;
    size_t size;
    long filepos;

    MEMFILE *stream = mem_fopen_write();

    wadinfo_t header = { "PWAD" };
    header.numlumps = LONG(NUM_DEMO_FOOTER_LUMPS);
    mem_fwrite(&header, 1, sizeof(header), stream);

    mem_fputs(PACKAGE_FULLNAME_HERETIC, stream);  // [JN] Use full port name.
    mem_fputs(DEMO_FOOTER_SEPARATOR, stream);
    size = WriteCmdLineLump(stream);
    mem_fputs(DEMO_FOOTER_SEPARATOR, stream);

    header.infotableofs = LONG(mem_ftell(stream));
    mem_fseek(stream, 0, MEM_SEEK_SET);
    mem_fwrite(&header, 1, sizeof(header), stream);
    mem_fseek(stream, 0, MEM_SEEK_END);

    filepos = sizeof(wadinfo_t);
    filepos = WriteFileInfo("PORTNAME", strlen(PACKAGE_FULLNAME_HERETIC), filepos, stream);
    filepos = WriteFileInfo(NULL, strlen(DEMO_FOOTER_SEPARATOR), filepos, stream);
    filepos = WriteFileInfo("CMDLINE", size, filepos, stream);
    WriteFileInfo(NULL, strlen(DEMO_FOOTER_SEPARATOR), filepos, stream);

    mem_get_buf(stream, (void **)&data, &size);

    while (demo_p > demoend - size)
    {
        IncreaseDemoBuffer();
    }

    memcpy(demo_p, data, size);
    demo_p += size;

    mem_fclose(stream);
}

/*
===================
=
= G_CheckDemoStatus
=
= Called after a death or level completion to allow demos to be cleaned up
= Returns true if a new demo loop action will take place
===================
*/

boolean G_CheckDemoStatus(void)
{
    if (timingdemo)
    {
        const int endtime = I_GetTime();
        const int realtics = endtime - starttime;
        const float fps = ((float)gametic * TICRATE) / realtics;

        // Prevent recursive calls
        timingdemo = false;
        demoplayback = false;

        i_error_safe = true;
        I_Error ("Timed %i gametics in %i realtics.\n"
                 "Average fps: %f", gametic, realtics, fps);
    }

    if (demoplayback)
    {
        if (singledemo)
            I_Quit();

        W_ReleaseLumpName(defdemoname);
        demoplayback = false;
        netdemo = false;
        netgame = false;
        D_AdvanceDemo();
        return true;
    }

    if (demorecording)
    {
        *demo_p++ = DEMOMARKER;
        G_AddDemoFooter();
        M_WriteFile(demoname, demobuffer, demo_p - demobuffer);
        Z_Free(demobuffer);
        demorecording = false;
        // [crispy] if a new game is started during demo recording, start a new demo
        if (gameaction != ga_newgame)
        {
        I_Error("Demo %s recorded", demoname);
        }
        else
        {
            fprintf(stderr, "Demo %s recorded\n", demoname);
        }
    }

    return false;
}

/**************************************************************************/
/**************************************************************************/

//==========================================================================
//
// G_SaveGame
//
// Called by the menu task.  <description> is a 24 byte text string.
//
//==========================================================================

void G_SaveGame(int slot, char *description)
{
    savegameslot = slot;
    M_StringCopy(savedescription, description, sizeof(savedescription));
    P_RequestSavePreviewCapture();
    sendsave = true;
}

//==========================================================================
//
// G_DoSaveGame
//
// Called by G_Ticker based on gameaction.
//
//==========================================================================

static void G_DoSaveGame(void)
{
    if (!P_IsSavePreviewReady())
    {
        // [PN] Delay save until next frame captures a clean world-only preview.
        gameaction = ga_nothing;
        sendsave = true;
        return;
    }

    int i;
    char *filename;
    char verString[VERSIONSIZE];
    char mapname[9];
    char wadname[SAVEGAME_WADNAMESIZE];
    const char *wad_file;
    char *description;

    filename = SV_Filename(savegameslot);

    description = savedescription;

    SV_Open(filename);
    SV_Write(description, SAVESTRINGSIZE);
    memset(verString, 0, sizeof(verString));
    DEH_snprintf(verString, VERSIONSIZE, "version %i", HERETIC_VERSION);
    SV_Write(verString, VERSIONSIZE);
    SV_WriteByte(gameskill);
    SV_WriteByte(gameepisode);
    SV_WriteByte(gamemap);
    // [JN] Write chosen by IDMUS music into saved game.
    SV_WriteByte(idmusnum);
    for (i = 0; i < MAXPLAYERS; i++)
    {
        SV_WriteByte(playeringame[i]);
    }

    memset(wadname, 0, sizeof(wadname));
    wad_file = G_GetMapWadName(gameepisode, gamemap, mapname);

    if (wad_file != NULL)
    {
        M_StringCopy(wadname, wad_file, sizeof(wadname));
    }

    for (i = 0; i < 4; i++)
    {
        SV_WriteByte(savegame_wad_header[i]);
    }
    SV_Write(wadname, SAVEGAME_WADNAMESIZE);

    SV_WriteByte(leveltime >> 16);
    SV_WriteByte(leveltime >> 8);
    SV_WriteByte(leveltime);
    // [JN] Write total level times
    SV_WriteByte(totalleveltimes >> 16);
    SV_WriteByte(totalleveltimes >> 8);
    SV_WriteByte(totalleveltimes);
    P_ArchivePlayers();
    P_ArchiveWorld();
    P_ArchiveThinkers();
    P_ArchiveSpecials();
    // [JN] Archive automap marks.
    P_ArchiveAutomap();
    // [plums] write old sector specials (for revealed secrets) at the end
    // to keep save compatibility with previous versions.
    P_ArchiveOldSpecials();
    // [PN] Archive gameplay settings.
    SV_WriteByte(fastparm ? 1 : 0);
    SV_WriteByte(respawnparm ? 1 : 0);
    SV_WriteByte(coop_spawns ? 1 : 0);
    SV_WriteSaveGameEOF();
    // [PN] Write savegame preview thumbnail after terminator.
    P_ArchiveSavePreview();
    SV_Close();

    gameaction = ga_nothing;
    savedescription[0] = 0;
    M_StringCopy(savename, filename, sizeof(savename));
    CT_SetMessage(&players[consoleplayer], DEH_String(TXT_GAMESAVED), true, NULL);

    free(filename);

    // Draw the pattern into the back screen
    R_FillBackScreen();
}

//
// G_DemoGoToNextLevel
// [JN] Fast forward to next level while demo playback.
//

boolean demo_gotonextlvl;

void G_DemoGoToNextLevel (boolean start)
{
    // Disable screen rendering while fast forwarding.
    nodrawers = start;

    // Switch to fast tics running mode if not in -timedemo.
    if (!timingdemo)
    {
        singletics = start;
    }
} 
