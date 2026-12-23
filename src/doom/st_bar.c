//
// Copyright(C) 1993-1996 Id Software, Inc.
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
// DESCRIPTION:
//	Status bar code.
//	Does the face/direction indicator animatin.
//	Does palette indicators as well (red pain/berserk, bright pickup)
//


#include <stdio.h>
#include <stdlib.h> // [PN] overlay cache buffers
#include <string.h> // [PN] overlay cache blits
#include <ctype.h>  // isdigit

#if defined(_M_X64) || defined(_M_IX86)
#include <emmintrin.h> // [PN] overlay cache blits
#endif

#include "i_swap.h" // [crispy] SHORT()
#include "i_system.h"
#include "i_threads.h"
#include "i_video.h"
#include "z_zone.h"
#include "m_controls.h"
#include "m_misc.h"
#include "m_random.h"
#include "w_wad.h"
#include "d_main.h"
#include "deh_main.h"
#include "deh_misc.h"
#include "g_game.h"
#include "p_local.h"
#include "mn_menu.h"
#include "s_sound.h"
#include "v_video.h"
#include "doomstat.h"
#include "d_englsh.h"
#include "v_trans.h"
#include "ct_chat.h"
#include "st_bar.h"
#include "am_map.h"

#include "id_vars.h"
#include "id_func.h"


// Palette indices.
// For damage/bonus red-/gold-shifts
#define STARTREDPALS		1
#define STARTBONUSPALS		9
#define NUMREDPALS			8
#define NUMBONUSPALS		4
// Radiation suit, green shift.
#define RADIATIONPAL		13


// Number of status faces.
#define ST_NUMPAINFACES     5
#define ST_NUMSTRAIGHTFACES 3
#define ST_NUMTURNFACES     2
#define ST_NUMSPECIALFACES  3
#define ST_MUCHPAIN         20

#define ST_FACESTRIDE       (ST_NUMSTRAIGHTFACES+ST_NUMTURNFACES+ST_NUMSPECIALFACES)
#define ST_NUMEXTRAFACES    2
#define ST_NUMFACES         (ST_FACESTRIDE*ST_NUMPAINFACES+ST_NUMEXTRAFACES)

#define ST_TURNOFFSET       (ST_NUMSTRAIGHTFACES)
#define ST_OUCHOFFSET       (ST_TURNOFFSET + ST_NUMTURNFACES)
#define ST_EVILGRINOFFSET   (ST_OUCHOFFSET + 1)
#define ST_RAMPAGEOFFSET    (ST_EVILGRINOFFSET + 1)
#define ST_GODFACE          (ST_NUMPAINFACES*ST_FACESTRIDE)
#define ST_DEADFACE         (ST_GODFACE+1)

#define ST_EVILGRINCOUNT        (TICRATE*2)
#define ST_STRAIGHTFACECOUNT    (TICRATE/2)
#define ST_TURNCOUNT            (TICRATE)
#define ST_OUCHCOUNT            (TICRATE)
#define ST_RAMPAGEDELAY         (TICRATE*2)


// graphics are drawn to a backing screen and blitted to the real screen
static pixel_t *st_backing_screen;

// main player in game
static player_t *plyr; 

int st_palette = 0;

// used for evil grin
static int oldweaponsowned[NUMWEAPONS]; 

static patch_t *sbar;                // main bar background
static patch_t *sbarr;               // main bar right, for doom 1.0
static patch_t *tallnum[10];         // 0-9, tall numbers
static patch_t *tallpercent;         // tall % sign
static patch_t *tallminus;           // [JN] "minus" symbol
static patch_t *shortnum_y[10];      // 0-9, short, yellow numbers
static patch_t *shortnum_g[10];      // 0-9, short, gray numbers
static patch_t *keys[NUMCARDS];      // 3 key-cards, 3 skulls
static patch_t *faces[ST_NUMFACES];  // face status patches
static patch_t *faceback[MAXPLAYERS];// [JN] killough 3/7/98: make array
static patch_t *armsbg;              // ARMS background

// [JN] Versions prior 1.4 does not have STTMINUS patch.
// If case of using such versions, drawing negative health is not possible.
static boolean no_sttminus = false;

// [crispy] blinking key or skull in the status bar
int st_keyorskull[3];

static int st_fragscount; // number of frags so far in deathmatch
static int st_oldhealth = -1;  // used to use appopriately pained face
static int st_facecount = 0;  // count until face changes
static int st_faceindex = 1;  // current face index, used by w_faces
static int st_randomnumber; // a random number per tick
static int faceindex; // [crispy] fix status bar face hysteresis

// [JN] Condition to redraw status bar background. 
boolean st_fullupdate = true;

// [JN] Arrays for holding buffered background of status bar elements.
static int ammo_bg[5], hlth_bg[5], frgs_bg[5], face_bg[5], armr_bg[5];
static int keys_bg[5], amoc_bg[5], amom_bg[5], disk_bg[5];

// [PN] Reuse one static table of status bar element rectangles for background restore.
static int *const st_elements_bg[] =
{
    ammo_bg, hlth_bg, frgs_bg, face_bg, armr_bg,
    keys_bg, amoc_bg, amom_bg, disk_bg
};

cheatseq_t cheat_wait = CHEAT("id", 0);
cheatseq_t cheat_mus = CHEAT("idmus", 2);
cheatseq_t cheat_god = CHEAT("iddqd", 0);
cheatseq_t cheat_ammo = CHEAT("idkfa", 0);
cheatseq_t cheat_ammonokey = CHEAT("idfa", 0);
cheatseq_t cheat_keys = CHEAT("idka", 0);
cheatseq_t cheat_noclip = CHEAT("idspispopd", 0);
cheatseq_t cheat_commercial_noclip = CHEAT("idclip", 0);
cheatseq_t cheat_choppers = CHEAT("idchoppers", 0);
cheatseq_t cheat_clev = CHEAT("idclev", 2);
cheatseq_t cheat_mypos = CHEAT("idmypos", 0);
// [JN] IDDT cheat, moved from am_map.c
cheatseq_t cheat_amap = CHEAT("iddt", 0);
// [PN] Woof-style automap reveal cheats.
static cheatseq_t cheat_reveal_kill = CHEAT("iddkt", 0);
static cheatseq_t cheat_reveal_item = CHEAT("iddit", 0);
static cheatseq_t cheat_reveal_scrt = CHEAT("iddst", 0);

// [crispy] new cheats
static cheatseq_t cheat_massacre1 = CHEAT("tntem", 0);
static cheatseq_t cheat_massacre2 = CHEAT("killem", 0);
static cheatseq_t cheat_freeze = CHEAT("freeze", 0);
static cheatseq_t cheat_notarget = CHEAT("notarget", 0);
static cheatseq_t cheat_buddha = CHEAT("buddha", 0);

cheatseq_t cheat_powerup[7] =
{
    CHEAT("idbeholdv", 0),
    CHEAT("idbeholds", 0),
    CHEAT("idbeholdi", 0),
    CHEAT("idbeholdr", 0),
    CHEAT("idbeholda", 0),
    CHEAT("idbeholdl", 0),
    CHEAT("idbehold", 0),
};

// -----------------------------------------------------------------------------
// cht_CheckCheatSP
// [crispy] restrict cheat usage
// -----------------------------------------------------------------------------

static const inline int cht_CheckCheatSP (cheatseq_t *cht, char key)
{
    if (!cht_CheckCheat(cht, key))
    {
        return false;
    }
    else
    if (!singleplayer)
    {
        // plyr->message = "Cheater!";
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// WeaponAvailable
// [crispy] only give available weapons
// -----------------------------------------------------------------------------

static boolean WeaponAvailable (int w)
{
    if (w < 0 || w >= NUMWEAPONS)
    {
        return false;
    }

    if (w == wp_supershotgun && !havessg)
    {
        return false;
    }

    if ((w == wp_bfg || w == wp_plasma) && gamemode == shareware)
    {
        return false;
    }

    return true;
}

// -----------------------------------------------------------------------------
// GiveBackpack
// [crispy] give or take backpack
// -----------------------------------------------------------------------------

static void GiveBackpack (boolean give)
{
    int i;
    
    if (give && !plyr->backpack)
    {
        for (i = 0; i < NUMAMMO; i++)
        {
            plyr->maxammo[i] *= 2;
        }
        plyr->backpack = true;
    }
    else
    if (!give && plyr->backpack)
    {
        for (i = 0; i < NUMAMMO; i++)
        {
            plyr->maxammo[i] /= 2;
        }
        plyr->backpack = false;
    }
}

// -----------------------------------------------------------------------------
// [crispy] adapted from boom202s/M_CHEAT.C:467-498
// -----------------------------------------------------------------------------

static const int ST_cheat_massacre (boolean explode)
{
    int killcount = 0;
    thinker_t *th;

    for (th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        if (th->function.acp1 == (actionf_p1)P_MobjThinker)
        {
            mobj_t *mo = (mobj_t *)th;
            const int amount = explode ? 10000 : mo->health;

            if (mo->flags & MF_COUNTKILL || mo->type == MT_SKULL)
            {
                if (mo->health > 0)
                {
                    P_DamageMobj(mo, NULL, NULL, amount);
                    killcount++;
                }
                if (mo->type == MT_PAIN)
                {
                    A_PainDie(mo);
                    P_SetMobjState(mo, S_PAIN_DIE6);
                }
            }
        }
    }

    // [crispy] disable brain spitters
    // numbraintargets = -1;

    return killcount;
}

// -----------------------------------------------------------------------------
// ST_CheatRevealThing
//  [PN] Cycle automap camera through matching things.
// -----------------------------------------------------------------------------

static void ST_CheatRevealThing (const int flags, const boolean alive_only, int *last_index)
{
    thinker_t *th;
    mobj_t *first_match = NULL;
    mobj_t *selected = NULL;
    int match_index = 0;
    int selected_index = -1;
    const int target_index = *last_index + 1;

    if (!automapactive)
    {
        return;
    }

    for (th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        if (th->function.acp1 != (actionf_p1)P_MobjThinker)
        {
            continue;
        }

        mobj_t *mo = (mobj_t *) th;

        if (!(mo->flags & flags))
        {
            continue;
        }

        if (alive_only && mo->health <= 0)
        {
            continue;
        }

        if (!first_match)
        {
            first_match = mo;
        }

        if (match_index == target_index)
        {
            selected = mo;
            selected_index = match_index;
            break;
        }

        ++match_index;
    }

    if (!selected && first_match)
    {
        selected = first_match;
        selected_index = 0;
    }

    if (selected)
    {
        am_followplayer = 0;
        AM_SetMapCenter(selected->x, selected->y);
        *last_index = selected_index;
    }
    else
    {
        *last_index = -1;
    }
}

// -----------------------------------------------------------------------------
// ST_CheatRevealKill
//  [PN] Cycle automap camera through alive monsters.
// -----------------------------------------------------------------------------

static void ST_CheatRevealKill (void)
{
    static int last_index = -1;
    static int last_episode = -1;
    static int last_map = -1;

    if (last_episode != gameepisode || last_map != gamemap)
    {
        last_episode = gameepisode;
        last_map = gamemap;
        last_index = -1;
    }

    ST_CheatRevealThing(MF_COUNTKILL, true, &last_index);
}

// -----------------------------------------------------------------------------
// ST_CheatRevealItem
//  [PN] Cycle automap camera through countable items.
// -----------------------------------------------------------------------------

static void ST_CheatRevealItem (void)
{
    static int last_index = -1;
    static int last_episode = -1;
    static int last_map = -1;

    if (last_episode != gameepisode || last_map != gamemap)
    {
        last_episode = gameepisode;
        last_map = gamemap;
        last_index = -1;
    }

    ST_CheatRevealThing(MF_COUNTITEM, false, &last_index);
}

// -----------------------------------------------------------------------------
// ST_IsSecretSector
//  [PN] Treat both live and already-revealed secret sectors as valid targets.
// -----------------------------------------------------------------------------

static boolean ST_IsSecretSector (const sector_t *sec)
{
    return sec->special == 9 || sec->oldspecial == 9;
}

// -----------------------------------------------------------------------------
// ST_CheatRevealSecret
//  [PN] Cycle automap camera through secret sectors.
// -----------------------------------------------------------------------------

static void ST_CheatRevealSecret (void)
{
    static int last_secret = -1;
    static int last_episode = -1;
    static int last_map = -1;

    if (!automapactive || numsectors <= 0)
    {
        return;
    }

    if (last_episode != gameepisode || last_map != gamemap)
    {
        last_episode = gameepisode;
        last_map = gamemap;
        last_secret = -1;
    }

    for (int step = 0; step < numsectors; ++step)
    {
        int i = last_secret + 1 + step;
        i %= numsectors;

        if (ST_IsSecretSector(&sectors[i])
        && sectors[i].linecount > 0
        && sectors[i].lines != NULL
        && sectors[i].lines[0] != NULL
        && sectors[i].lines[0]->v1 != NULL)
        {
            am_followplayer = 0;
            AM_SetMapCenter(sectors[i].lines[0]->v1->x, sectors[i].lines[0]->v1->y);
            last_secret = i;
            break;
        }
    }
}

// -----------------------------------------------------------------------------
// ST_Responder
// Respond to keyboard input events, intercept cheats.
// -----------------------------------------------------------------------------

boolean ST_Responder (event_t *ev)
{
    int i;

    // if a user keypress...
    if (ev->type == ev_keydown)
    {
        // [JN] Allow cheats in Nightmare, as it was done in old released
        // version of Chocorenderlimits, but still disallow in netgame.
        if (!netgame /*&& gameskill != sk_nightmare*/)
        {
            // [JN] If user types "id", activate timer to prevent
            // other than typing actions in G_Responder.
            if (cht_CheckCheat(&cheat_wait, ev->data2))
            {
                plyr->cheatTics = TICRATE * 2;
            }

            // 'dqd' cheat for toggleable god mode
            if (cht_CheckCheatSP(&cheat_god, ev->data2))
            {
                // [crispy] dead players are first respawned at the current position
                mapthing_t mt = {0};

                if (plyr->playerstate == PST_DEAD)
                {
                    angle_t an;

                    mt.x = plyr->mo->x >> FRACBITS;
                    mt.y = plyr->mo->y >> FRACBITS;
                    mt.angle = (plyr->mo->angle + ANG45/2)*(uint64_t)45/ANG45;
                    mt.type = consoleplayer + 1;
                    P_SpawnPlayer(&mt);

                    // [crispy] spawn a teleport fog
                    an = plyr->mo->angle >> ANGLETOFINESHIFT;
                    P_SpawnMobj(plyr->mo->x+20*finecosine[an], plyr->mo->y+20*finesine[an], plyr->mo->z, MT_TFOG);
                    S_StartSound(NULL, sfx_telept);

                    // [crispy] fix reviving as "zombie" if god mode was already enabled
                    if (plyr->mo)
                    {
                        plyr->mo->health = deh_god_mode_health;
                    }
                    plyr->health = deh_god_mode_health;
                }

                plyr->cheats ^= CF_GODMODE;
                if (plyr->cheats & CF_GODMODE)
                {
                    if (plyr->mo)
                    {
                        plyr->mo->health = 100;
                    }
                    plyr->health = deh_god_mode_health;
                    CT_SetMessage(plyr, DEH_String(STSTR_DQDON), false, NULL);
                }
                else 
                {
                    CT_SetMessage(plyr, DEH_String(STSTR_DQDOFF), false, NULL);
                }
                plyr->cheatTics = 1;
            }
            // 'fa' cheat for killer fucking arsenal
            else if (cht_CheckCheatSP(&cheat_ammonokey, ev->data2))
            {
                plyr->armorpoints = deh_idfa_armor;
                plyr->armortype = deh_idfa_armor_class;

                // [crispy] give backpack
                GiveBackpack(true);

                for (i=0;i<NUMWEAPONS;i++)
                {
                    if (WeaponAvailable(i)) // [crispy] only give available weapons
                    {
                        plyr->weaponowned[i] = true;
                    }
                }
                for (i=0;i<NUMAMMO;i++)
                {
                    plyr->ammo[i] = plyr->maxammo[i];
                }

                plyr->cheatTics = 1;
                CT_SetMessage(plyr, DEH_String(STSTR_FAADDED), false, NULL);
            }
            // 'kfa' cheat for key full ammo
            else if (cht_CheckCheatSP(&cheat_ammo, ev->data2))
            {
                plyr->armorpoints = deh_idkfa_armor;
                plyr->armortype = deh_idkfa_armor_class;

                // [crispy] give backpack
                GiveBackpack(true);

                for (i = 0 ; i < NUMWEAPONS ; i++)
                {
                    if (WeaponAvailable(i)) // [crispy] only give available weapons
                    {
                        plyr->weaponowned[i] = true;
                    }
                }
                for (i = 0 ; i < NUMAMMO ; i++)
                {
                    plyr->ammo[i] = plyr->maxammo[i];
                }
                for (i = 0 ; i < NUMCARDS ; i++)
                {
                    plyr->cards[i] = true;
                }

                plyr->cheatTics = 1;
                CT_SetMessage(plyr, DEH_String(STSTR_KFAADDED), false, NULL);
            }
            // [JN] 'ka' for keys only
            else if (cht_CheckCheatSP(&cheat_keys, ev->data2))
            {
                for (i = 0; i < NUMCARDS ; i++)
                {
                    plyr->cards[i] = true;
                }

                plyr->cheatTics = 1;
                CT_SetMessage(plyr, DEH_String(STSTR_KAADDED), false, NULL);
            }
            // 'mus' cheat for changing music
            else if (cht_CheckCheat(&cheat_mus, ev->data2))
            {
                char buf[3];
                int  musnum;

                CT_SetMessage(plyr, DEH_String(STSTR_MUS), false, NULL);
                cht_GetParam(&cheat_mus, buf);

                // Note: The original v1.9 had a bug that tried to play back
                // the Doom II music regardless of gamemode.  This was fixed
                // in the Ultimate Doom executable so that it would work for
                // the Doom 1 music as well.
                // [JN] Fixed: using a proper IDMUS selection for shareware 
                // and registered game versions.
                if (gamemode == commercial /*|| gameversion < exe_ultimate*/)
                {
                    musnum = mus_runnin + (buf[0]-'0')*10 + buf[1]-'0' - 1;

                    // [crispy] prevent crash with IDMUS00
                    if (musnum < mus_runnin || musnum >= NUMMUSIC)
                    {
                        CT_SetMessage(plyr, DEH_String(STSTR_NOMUS), false, NULL);
                    }
                    else
                    {
                        S_ChangeMusic(musnum, 1);
                        // [JN] jff 3/17/98 remember idmus number for restore
                        idmusnum = musnum;
                    }
                }
                else
                {
                    musnum = mus_e1m1 + (buf[0]-'1')*9 + (buf[1]-'1');

                    // [crispy] prevent crash with IDMUS0x or IDMUSx0
                    if (musnum < mus_e1m1 || musnum >= mus_runnin
                    // [crispy] support dedicated music tracks for the 4th episode
                    || S_music[musnum].lumpnum == -1)
                    {
                        CT_SetMessage(plyr, DEH_String(STSTR_NOMUS), false, NULL);
                    }
                    else
                    {
                        S_ChangeMusic(musnum, 1);
                        // [JN] jff 3/17/98 remember idmus number for restore
                        idmusnum = musnum;
                    }
                }

                plyr->cheatTics = 1;
            }
            // Noclip cheat.
            // For Doom 1, use the idspipsopd cheat; for all others, use idclip            
            // [crispy] allow both idspispopd and idclip cheats in all gamemissions
            else 
            if (cht_CheckCheatSP(&cheat_noclip, ev->data2)
            || (cht_CheckCheatSP(&cheat_commercial_noclip, ev->data2)))
            {	
                plyr->cheats ^= CF_NOCLIP;

                if (plyr->cheats & CF_NOCLIP)
                {
                    plyr->mo->flags |= MF_NOCLIP;
                    CT_SetMessage(plyr, DEH_String(STSTR_NCON), false, NULL);
                }
                else
                {
                    plyr->mo->flags &= ~MF_NOCLIP;
                    CT_SetMessage(plyr, DEH_String(STSTR_NCOFF), false, NULL);
                }

                plyr->cheatTics = 1;
            }

            // 'behold?' power-up cheats
            for (i = 0 ; i < 6 ; i++)
            {
                if (cht_CheckCheatSP(&cheat_powerup[i], ev->data2))
                {
                    if (!plyr->powers[i])
                    {
                        P_GivePower( plyr, i);
                    }
                    else if (i!=pw_strength)
                    {
                        plyr->powers[i] = 1;
                    }
                    else
                    {
                        plyr->powers[i] = 0;
                    }

                    plyr->cheatTics = 1;
                    CT_SetMessage(plyr, DEH_String(STSTR_BEHOLDX), false, NULL);
                }
            }
            // 'behold' power-up menu
            if (cht_CheckCheatSP(&cheat_powerup[6], ev->data2))
            {
                CT_SetMessage(plyr, DEH_String(STSTR_BEHOLD), false, NULL);
            }
            // 'choppers' invulnerability & chainsaw
            else if (cht_CheckCheatSP(&cheat_choppers, ev->data2))
            {
                plyr->weaponowned[wp_chainsaw] = true;
                plyr->powers[pw_invulnerability] = true;
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, DEH_String(STSTR_CHOPPERS), false, NULL);
            }
            // 'mypos' for player position
            else if (cht_CheckCheat(&cheat_mypos, ev->data2))
            {
                static char buf[52];

                M_snprintf(buf, sizeof(buf), "ang=0x%x;x,y=(0x%x,0x%x)",
                           players[displayplayer].mo->angle,
                           players[displayplayer].mo->x,
                           players[displayplayer].mo->y);
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, buf, false, NULL);
            }
            // [JN] IDDT cheating, moved from am_map.c
            else if ((!deathmatch || gameversion <= exe_doom_1_8)
            && cht_CheckCheat(&cheat_amap, ev->data2))
            {
                iddt_cheating = (iddt_cheating + 1) % 3;
                plyr->cheatTics = 1;
            }
            // [PN] Woof-style automap reveal cheats.
            else if (!deathmatch && cht_CheckCheat(&cheat_reveal_kill, ev->data2))
            {
                ST_CheatRevealKill();
                plyr->cheatTics = 1;
            }
            else if (!deathmatch && cht_CheckCheat(&cheat_reveal_item, ev->data2))
            {
                ST_CheatRevealItem();
                plyr->cheatTics = 1;
            }
            else if (!deathmatch && cht_CheckCheat(&cheat_reveal_scrt, ev->data2))
            {
                ST_CheatRevealSecret();
                plyr->cheatTics = 1;
            }
            // [crispy] implement Boom's "tntem" cheat
            else if (cht_CheckCheatSP(&cheat_massacre1, ev->data2))
            {
                static char buf[52];
                const int killcount = ST_cheat_massacre(true);

                M_snprintf(buf, sizeof(buf), "Monsters killed: %d", killcount);
                
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, buf, false, NULL);
            }
            // [JN] implement MBF's "killem" cheat, which kills, not explodes enemies.
            else if (cht_CheckCheatSP(&cheat_massacre2, ev->data2))
            {
                static char buf[52];
                const int killcount = ST_cheat_massacre(false);

                M_snprintf(buf, sizeof(buf), "Monsters killed: %d", killcount);
                
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, buf, false, NULL);
            }
            // [JN] CRL - Freeze mode.
            else if (cht_CheckCheatSP(&cheat_freeze, ev->data2))
            {
                crl_freeze ^= 1;
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, crl_freeze ?
                              ID_FREEZE_ON : ID_FREEZE_OFF, false, NULL);
            }
            // [JN] Implement Woof's "notarget" cheat.
            else if (cht_CheckCheatSP(&cheat_notarget, ev->data2))
            {
                plyr->cheats ^= CF_NOTARGET;
                P_ForgetPlayer(plyr);
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, plyr->cheats & CF_NOTARGET ?
                               ID_NOTARGET_ON : ID_NOTARGET_OFF, false, NULL);
            }
            // [JN] Implement Woof's "buddha" cheat.
            else if (cht_CheckCheatSP(&cheat_buddha, ev->data2))
            {
                plyr->cheats ^= CF_BUDDHA;
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, plyr->cheats & CF_BUDDHA ?
                               ID_BUDDHA_ON : ID_BUDDHA_OFF, false, NULL);
            }
        }

        // 'clev' change-level cheat
        if (!netgame && cht_CheckCheat(&cheat_clev, ev->data2))
        {
            char  buf[3];
            int   epsd;
            int   map;

            cht_GetParam(&cheat_clev, buf);

            if (gamemode == commercial)
            {
                epsd = 0;
                map = (buf[0] - '0')*10 + buf[1] - '0';
            }
            else
            {
                epsd = buf[0] - '0';
                map = buf[1] - '0';

                // Chex.exe always warps to episode 1.

                if (gameversion == exe_chex)
                {
                    if (epsd > 1)
                    {
                        epsd = 1;
                    }
                    if (map > 5)
                    {
                        map = 5;
                    }
                }
            }

            // Catch invalid maps.
            if (gamemode != commercial)
            {
                if (epsd < 1)
                {
                    return false;
                }
                if (epsd > 4)
                {
                    // [crispy] Sigil
                    if (!(sigil && epsd == 5) &&
                        !(sigil2 && epsd == 6))
                    return false;
                }
                if (epsd == 4 && gameversion < exe_ultimate)
                {
                    return false;
                }
                if (map < 1)
                {
                    return false;
                }
                if (map > 9)
                {
                    return false;
                }
            }
            else
            {
                if (map < 1)
                {
                    return false;
                }
                if (map > 40)
                {
                    return false;
                }
            }

            // So be it.
            // [crisp] allow IDCLEV during demo playback and warp to the requested map
            if (demoplayback)
            {
                demowarp = map;
                nodrawers = true;
                singletics = true;

                if (map <= gamemap)
                {
                    G_DoPlayDemo();
                }

                return true;
            }
            else
            {
                plyr->cheatTics = 1;
                CT_SetMessage(plyr, DEH_String(STSTR_CLEV), false, NULL);
                G_DeferedInitNew(gameskill, epsd, map);
            }
        }
        // [PN] The word is typed and the digits are still coming in: show what
        // this game mode numbers the current and the next level, so it is clear
        // what to type.
        else if (!netgame && cheat_clev.chars_read >= cheat_clev.sequence_len)
        {
            static char msg[40];
            int         epsd, map;

            if (G_NextLevel(&epsd, &map))
            {
                if (gamemode == commercial)
                {
                    M_snprintf(msg, sizeof(msg), "CURRENT: MAP%02d, NEXT: MAP%02d",
                               gamemap, map);
                }
                else
                {
                    M_snprintf(msg, sizeof(msg), "CURRENT: E%dM%d, NEXT: E%dM%d",
                               gameepisode, gamemap, epsd, map);
                }

                CT_SetMessage(plyr, msg, false, NULL);
            }
        }

        // [PN] The shield raised by "id" lasts two seconds, and a slow typist
        // may still be entering the digits when it runs out. Keep the shield up
        // until they arrive, so they are not taken for weapon switching.
        if (!netgame
        && (cheat_clev.chars_read >= cheat_clev.sequence_len
         || cheat_mus.chars_read  >= cheat_mus.sequence_len))
        {
            plyr->cheatTics = TICRATE * 2;
        }
    }

    return false;
}

// -----------------------------------------------------------------------------
// ST_calcPainOffset
// -----------------------------------------------------------------------------

static const int ST_calcPainOffset (void)
{
    int        health;
    static int lastcalc;
    static int oldhealth = -1;

    health = plyr->health > 100 ? 100 : plyr->health;

    if (health != oldhealth)
    {
        lastcalc = ST_FACESTRIDE * (((100 - health) * ST_NUMPAINFACES) / 101);
        oldhealth = health;
    }

    return lastcalc;
}

// -----------------------------------------------------------------------------
// ST_updateFaceWidget
// This is a not-very-pretty routine which handles the face states 
// and their timing. // the precedence of expressions is:
//  dead > evil grin > turned head > straight ahead
// -----------------------------------------------------------------------------

static void ST_updateFaceWidget (void)
{
    int         i;
    static int  lastattackdown = -1;
    static int  priority = 0;
    angle_t     badguyangle;
    angle_t     diffang;
    boolean     doevilgrin;

    // [crispy] fix status bar face hysteresis
    int painoffset = ST_calcPainOffset();
    // [crispy] no evil grin or rampage face in god mode
    const boolean invul = (plyr->cheats & CF_GODMODE) || plyr->powers[pw_invulnerability];

    if (priority < 11)
    {
        // dead
        if (!plyr->health)
        {
            priority = 10;
            painoffset = 0;
            faceindex = ST_DEADFACE;
            st_facecount = 1;
        }
    }

    if (priority < 10)
    {
        // [JN] invulnerability (moved up here)
        if (invul)
        {
            priority = 9;
            painoffset = 0;
            faceindex = ST_GODFACE;
            st_facecount = 1;
        }
    }

    if (priority < 9)
    {
        if (plyr->bonuscount)
        {
            // picking up bonus
            doevilgrin = false;

            for (i = 0 ; i < NUMWEAPONS ; i++)
            {
                if (oldweaponsowned[i] != plyr->weaponowned[i])
                {
                    doevilgrin = true;
                    oldweaponsowned[i] = plyr->weaponowned[i];
                }
            }
            // [crispy] no evil grin in god mode
            if (doevilgrin && !invul)
            {
                // evil grin if just picked up weapon
                priority = 8;
                st_facecount = ST_EVILGRINCOUNT;
                faceindex = ST_EVILGRINOFFSET;
            }
        }
    }

    if (priority < 8)
    {
        if (plyr->damagecount && plyr->attacker && plyr->attacker != plyr->mo)
        {
            // being attacked
            priority = 7;

            // [crispy] show "Ouch Face" as intended
            if (st_oldhealth - plyr->health > ST_MUCHPAIN)
            {
                // [crispy] raise "Ouch Face" priority
                priority = 8;
                st_facecount = ST_TURNCOUNT;
                faceindex = ST_OUCHOFFSET;
            }
            else
            {
                badguyangle = R_PointToAngle2(plyr->mo->x,
                                              plyr->mo->y,
                                              plyr->attacker->x,
                                              plyr->attacker->y);

                if (badguyangle > plyr->mo->angle)
                {
                    // whether right or left
                    diffang = badguyangle - plyr->mo->angle;
                    i = diffang > ANG180; 
                }
                else
                {
                    // whether left or right
                    diffang = plyr->mo->angle - badguyangle;
                    i = diffang <= ANG180; 
                } // confusing, aint it?

                st_facecount = ST_TURNCOUNT;

                if (diffang < ANG45)
                {
                    // head-on    
                    faceindex = ST_RAMPAGEOFFSET;
                }
                else if (i ^ gp_flip_levels) // [Nugget] Flip levels
                {
                    // turn face right
                    faceindex = ST_TURNOFFSET;
                }
                else
                {
                    // turn face left
                    faceindex = ST_TURNOFFSET+1;
                }
            }
        }
    }

    if (priority < 7)
    {
        // getting hurt because of your own damn stupidity
        if (plyr->damagecount)
        {
            // [crispy] show "Ouch Face" as intended
            if (st_oldhealth - plyr->health > ST_MUCHPAIN)
            {
                priority = 7;
                st_facecount = ST_TURNCOUNT;
                faceindex = ST_OUCHOFFSET;
            }
            else
            {
                priority = 6;
                st_facecount = ST_TURNCOUNT;
                faceindex = ST_RAMPAGEOFFSET;
            }
        }
    }

    if (priority < 6)
    {
        // rapid firing
        if (plyr->attackdown)
        {
            if (lastattackdown==-1)
            {
                lastattackdown = ST_RAMPAGEDELAY;
            }
            // [crispy] no rampage face in god mode
            else if (!--lastattackdown && !invul)
            {
                priority = 5;
                faceindex = ST_RAMPAGEOFFSET;
                st_facecount = 1;
                lastattackdown = 1;
            }
        }
        else
        {
            lastattackdown = -1;
        }
    }

    // [JN] Processed above to fix status bar face hysteresis
    // while getting hurt/ouch face and going into invulnerability state.
    /*
    if (priority < 5)
    {
        // invulnerability
        if (invul)
        {
            priority = 4;

            painoffset = 0;
            faceindex = ST_GODFACE;
            st_facecount = 1;
        }
    }
    */

    // look left or look right if the facecount has timed out
    if (!st_facecount)
    {
        faceindex = st_randomnumber % 3;
        st_facecount = ST_STRAIGHTFACECOUNT;
        priority = 0;
    }

    st_facecount--;

    // [crispy] fix status bar face hysteresis
    st_faceindex = painoffset + faceindex;
}

// -----------------------------------------------------------------------------
// ST_doPaletteStuff
// -----------------------------------------------------------------------------

static void ST_doPaletteStuff (void)
{
    int palette;
    int cnt = plyr->damagecount;

    if (plyr->powers[pw_strength])
    {
        // slowly fade the berzerk out
        const int bzc = 12 - (plyr->powers[pw_strength]>>6);

        if (bzc > cnt)
        {
            cnt = bzc;
        }
    }

    if (cnt)
    {
        palette = (cnt+7)>>3;

        // [JN] A11Y - Palette flash effects.
        // For A11Y, fix missing first pain palette index for smoother effect.
        // [PN] Simplified pain palette logic and reduced redundancy.
        switch (a11y_pal_flash)
        {
            case 1:  // Halved
                palette = MIN((palette > 4 ? 4 : palette), NUMREDPALS - 1) + STARTREDPALS - 1;
                break;
            case 2:  // Quartered
                palette = MIN((palette > 2 ? 2 : palette), NUMREDPALS - 1) + STARTREDPALS - 1;
                break;
            case 3:  // Off
                palette = 0;
                break;
            default: // On
                palette = MIN(palette, NUMREDPALS - 1) + STARTREDPALS;
                break;
        }
    }
    else if (plyr->bonuscount)
    {
        palette = (plyr->bonuscount+7)>>3;

        // [JN] A11Y - Palette flash effects.
        // Fix missing first bonus palette index
        // by subtracting -1 from STARTBONUSPALS, not NUMBONUSPALS.
        // [PN] Simplified bonus palette logic and reduced redundancy.
        palette = MIN(palette, NUMBONUSPALS) + STARTBONUSPALS - 1;

        switch (a11y_pal_flash)
        {
            case 1:  // Halved
                palette = MIN(palette, 10);
                break;
            case 2:  // Quartered
                palette = MIN(palette, 9);
                break;
            case 3:  // Off
                palette = 0;
                break;
        }
    }
    else if (plyr->powers[pw_ironfeet] > 4*32 || plyr->powers[pw_ironfeet] & 8)
    {
        palette = RADIATIONPAL;
    }
    else
    {
        palette = 0;
    }

    // In Chex Quest, the player never sees red.  Instead, the
    // radiation suit palette is used to tint the screen green,
    // as though the player is being covered in goo by an
    // attacking flemoid.

    if (gameversion == exe_chex
    &&  palette >= STARTREDPALS && palette < STARTREDPALS + NUMREDPALS)
    {
        palette = RADIATIONPAL;
    }

    if (palette != st_palette)
    {
        st_palette = palette;
	I_SetPalette (palette);
    }
}

// -----------------------------------------------------------------------------
// ST_doSmoothPaletteStuff
// [JN/PN] Smooth palette handling.
// Handles smooth palette transitions for a better visual effect.
// -----------------------------------------------------------------------------

static void ST_doSmoothPaletteStuff (void)
{
    int red = plyr->damagecount;
    int yel = plyr->bonuscount;
    int grn = plyr->powers[pw_ironfeet] > 4*32 || plyr->powers[pw_ironfeet] & 8;
    int palette = 0;
    // [JN] A11Y - Palette flash effects.
    // [PN] Maximum alpha values for palette flash effects (damage and bonus).
    // Each row represents an effect type, with 4 intensity levels:
    // [Full intensity, Half intensity, Quarter intensity, Minimal visibility/Off].
    static const int max_alpha[2][4] = {
        { 226, 113, 56, 0 }, // Damage (red)
        { 127,  64, 32, 0 }  // Bonus (yellow)
    };

    // [PN] Calculate berserk fade value if active
    if (plyr->powers[pw_strength])
    {
        int bzc = (12 << 1) - (plyr->powers[pw_strength] >> 6);
        
        // [JN] Berserk is almost faded out. Handle final fading differently:
        if (bzc > 0 && bzc < 13)
        {
            // [PN] If have a radiation suit, switch to the green palette immediately.
            bzc = plyr->powers[pw_ironfeet] ? 0 : 780 - plyr->powers[pw_strength];
        }

        // [JN/PN] A11Y - Palette flash effects.
        // Adjust berserk tics based on accessibility setting.
        bzc >>= (a11y_pal_flash == 1) ? 1 :
                (a11y_pal_flash == 2) ? 2 : 0;

        // [PN] Take the maximum of berserk or damage value
        red = MAX(bzc, red);
    }

    if (red)
    {
        palette = 1;
        red_pane_alpha = MIN(red * PAINADD, max_alpha[0][a11y_pal_flash]);
    }
    else if (yel)
    {
        palette = 9;
        yel_pane_alpha = MIN(yel * BONUSADD, max_alpha[1][a11y_pal_flash]);
    }
    else if (grn)
    {
        palette = RADIATIONPAL;
    }

    // In Chex Quest, the player never sees red.  Instead, the
    // radiation suit palette is used to tint the screen green,
    // as though the player is being covered in goo by an
    // attacking flemoid.

    if (gameversion == exe_chex
    &&  palette >= STARTREDPALS && palette < STARTREDPALS + NUMREDPALS)
    {
        palette = RADIATIONPAL;
    }

    if (palette != st_palette || red || yel)
    {
        st_palette = palette;
        I_SetPalette (palette);
    }
}

// -----------------------------------------------------------------------------
// ST_UpdateFragsCounter
// [JN] Updated to int type, allowing to show frags of any player.
// [PN] Calculates total frags for a player, excluding their own.
//      Limits the count to -99 and 99 if big_values is false.
// -----------------------------------------------------------------------------

static int ST_UpdateFragsCounter (int playernum, boolean big_values)
{
    st_fragscount = 0;

    // [PN] Update frag count by adding frags of other players and 
    // subtracting player's own frags to avoid self-inclusion.
    for (int i = 0 ; i < MAXPLAYERS ; i++)
    {
        st_fragscount += (i != playernum) ? players[playernum].frags[i] : 
                                           -players[playernum].frags[i];
    }
    
    // [JN] Prevent overflow, ST_DrawBigNumber can only draw three 
    // digit number, and status bar fits well only two digits number.
    // Limit the value between -99 and 99.
    if (!big_values)
    {
        st_fragscount = BETWEEN(-99, 99, st_fragscount);
    }

    return st_fragscount;
}

// -----------------------------------------------------------------------------
// ST_Ticker
// -----------------------------------------------------------------------------

void ST_Ticker (void)
{
    // refresh everything if this is him coming back to life
    ST_updateFaceWidget();

    st_randomnumber = M_Random();
    st_oldhealth = plyr->health;

    // [JN] Update CRL_Widgets_t data.
    IDWidget.kills = totalkilled;
    IDWidget.totalkills = totalkills;
    IDWidget.items = plyr->itemcount;
    IDWidget.totalitems = totalitems;
    IDWidget.secrets = plyr->secretcount;
    IDWidget.totalsecrets = totalsecret;

    IDWidget.x = plyr->mo->x >> FRACBITS;
    IDWidget.y = plyr->mo->y >> FRACBITS;
    IDWidget.ang = plyr->mo->angle / ANG1;

    if (deathmatch)
    {
        if (playeringame[0])
        {
            IDWidget.frags_g = ST_UpdateFragsCounter(0, true);
        }
        if (playeringame[1])
        {
            IDWidget.frags_i = ST_UpdateFragsCounter(1, true);
        }
        if (playeringame[2])
        {
            IDWidget.frags_b = ST_UpdateFragsCounter(2, true);
        }
        if (playeringame[3])
        {
            IDWidget.frags_r = ST_UpdateFragsCounter(3, true);
        }
    }

    // [JN] Update blinking key or skull timer.
    for (int i = 0 ; i < 3 ; i++)
    {
        if (plyr->tryopen[i])
        {
            plyr->tryopen[i]--;
        }
    }

    // Do red-/gold-shifts from damage/items
    if (!crl_spectating)
    {
        if (vis_smooth_palette)
            ST_doSmoothPaletteStuff();
        else
            ST_doPaletteStuff();
    }
}

// -----------------------------------------------------------------------------
// ST_WidgetColor
// [crispy] return ammo/health/armor widget color
// -----------------------------------------------------------------------------

enum
{
    hudcolor_ammo,
    hudcolor_health,
    hudcolor_frags,
    hudcolor_armor
} hudcolor_t;

static byte *ST_WidgetColor (const int i)
{
    if (!st_colored_stbar)
    {
        return NULL;
    }

    switch (i)
    {
        case hudcolor_ammo:
        {
            if (weaponinfo[plyr->readyweapon].ammo == am_noammo)
            {
                return NULL;
            }
            else
            {
                int ammo =  plyr->ammo[weaponinfo[plyr->readyweapon].ammo];
                int fullammo = maxammo[weaponinfo[plyr->readyweapon].ammo];

                if (ammo < fullammo/4)
                    return cr[CR_RED];
                else if (ammo < fullammo/2)
                    return cr[CR_YELLOW];
                else if (ammo <= fullammo)
                    return cr[CR_GREEN];
                else
                    return cr[CR_BLUE2];
            }
            break;
        }
        case hudcolor_health:
        {
            int health = plyr->health;

            // [crispy] Invulnerability powerup and God Mode cheat turn Health values gray
            // [JN] I'm using different health values, represented by crosshair,
            // and thus a little bit different logic.
            if (plyr->cheats & CF_GODMODE || plyr->powers[pw_invulnerability])
                return cr[CR_WHITE];
            else if (health > 100)
                return cr[CR_BLUE2];
            else if (health >= 67)
                return cr[CR_GREEN];
            else if (health >= 34)
                return cr[CR_YELLOW];
            else
                return cr[CR_RED];
            break;
        }
        case hudcolor_frags:
        {
            int frags = st_fragscount;

            if (frags < 0)
                return cr[CR_RED];
            else if (frags == 0)
                return cr[CR_YELLOW];
            else
                return cr[CR_GREEN];

            break;
        }
        case hudcolor_armor:
        {
	    // [crispy] Invulnerability powerup and God Mode cheat turn Armor values gray
	    if (plyr->cheats & CF_GODMODE || plyr->powers[pw_invulnerability])
                return cr[CR_WHITE];
	    // [crispy] color by armor type
	    else if (plyr->armortype >= 2)
                return cr[CR_BLUE2];
	    else if (plyr->armortype == 1)
                return cr[CR_GREEN];
	    else if (plyr->armortype == 0)
                return cr[CR_RED];
            break;
        }
    }

    return NULL;
}

// -----------------------------------------------------------------------------
// ST_DrawBigNumber
// [PN/JN] Draws a three digit big red number using STTNUM* graphics.
// [PN] Supports negative values and ensures proper digit placement.
//      Capped at 999 for positive numbers and 99 for negative numbers.
// -----------------------------------------------------------------------------

static void ST_DrawBigNumber (int val, int x, int y, byte *table)
{
    dp_translation = table;

    // [PN] Determine the sign and absolute value
    const boolean negative = (val < 0);
    int absVal = negative ? -val : val;

    // [PN] Apply limits based on the sign
    absVal = negative ? (absVal > 99 ? 99 : absVal) : (absVal > 999 ? 999 : absVal);

    // [PN] Draw minus symbol for negative values (adjust position based on digit count)
    if (negative)
        V_DrawPatch(x + (absVal <= 9 ? 20 : 5) - 4, y, tallminus);

    // [PN] Draw hundreds place if applicable
    if (absVal > 99)
        V_DrawPatch(x - 4, y, tallnum[absVal / 100]);

    absVal %= 100;
    x += 14;

    // [PN] Draw tens place if applicable or if original value had more than two digits
    if (absVal > 9 || val >= 100 || val <= -100)
        V_DrawPatch(x - 4, y, tallnum[absVal / 10]);

    absVal %= 10;
    x += 14;

    // [PN] Draw ones place
    V_DrawPatch(x - 4, y, tallnum[absVal]);

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// ST_DrawPercent
// [JN] Draws big red percent sign.
// -----------------------------------------------------------------------------

static void ST_DrawPercent (const int x, const int y, byte *table)
{
    dp_translation = table;
    V_DrawPatch(x, y, tallpercent);
    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// ST_DrawBigNumberWithPercent
// [PN] Draws a left-aligned big number with a percent sign using STTNUM* graphics.
//      Supports negatives, caps values, and auto-appends a % symbol.
// -----------------------------------------------------------------------------

static void ST_DrawBigNumberWithPercent (int val, int x, int y, byte *table)
{
    dp_translation = table;

    const boolean negative = (val < 0);
    int absVal = negative ? -val : val;

    // [PN] Apply limits
    absVal = negative ? (absVal > 99 ? 99 : absVal) : (absVal > 999 ? 999 : absVal);

    // [PN] Draw minus sign if needed
    if (negative)
    {
        V_DrawPatch(x, y, tallminus);
        x += 14;
    }

    // [PN] Draw digits from highest to lowest, left-aligned
    if (!negative && absVal > 99)
    {
        V_DrawPatch(x, y, tallnum[absVal / 100]);
        x += 14;
    }

    if (absVal > 9 || val >= 100 || val <= -100)
    {
        V_DrawPatch(x, y, tallnum[(absVal % 100) / 10]);
        x += 14;
    }

    V_DrawPatch(x, y, tallnum[absVal % 10]);
    x += 14;

    // [PN] Append percent symbol
    if (dp_screen_size != 12 && dp_screen_size != 14)
    {
        V_DrawPatch(x, y, tallpercent);
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// ST_DrawBigNumberCentered
// [PN] Variant of ST_DrawBigNumber with "visual centering" heuristic.
//      This version offsets narrow numbers to the left so that short values
//      like "5" or "42" appear visually centered around the given X coordinate.
//      Used when actual patch widths are not consulted.
// -----------------------------------------------------------------------------

static void ST_DrawBigNumberCentered(int val, int x, int y, byte *table)
{
    dp_translation = table;

    // [PN] Determine the sign and absolute value
    const boolean negative = (val < 0);
    int absVal = negative ? -val : val;

    // [PN] Clamp value: max 999 for positive, max 99 for negative
    absVal = negative ? (absVal > 99 ? 99 : absVal) : (absVal > 999 ? 999 : absVal);

    // [PN] Apply horizontal shift to simulate centering:
    // 1 digit → shift -16px, 2 digits → shift -8px, 3 digits → no shift
    int shift = 0;
    if (absVal < 10)
        shift = -16;
    else if (absVal < 100)
        shift = -8;
    // [JN] Shift with minus symbol as well.
    if (negative)
        shift += 4;

    x += shift;

    // [PN] Draw minus sign, slightly offset to align with digits
    if (negative && tallminus)
        V_DrawPatch(x + (absVal <= 9 ? 20 : 5) - 4, y, tallminus);

    // [PN] Draw hundreds digit if applicable
    if (absVal > 99)
        V_DrawPatch(x - 4, y, tallnum[absVal / 100]);

    absVal %= 100;
    x += 14;

    // [PN] Draw tens digit if applicable
    if (absVal > 9 || val >= 100 || val <= -100)
        V_DrawPatch(x - 4, y, tallnum[absVal / 10]);

    absVal %= 10;
    x += 14;

    // [PN] Draw ones digit
    V_DrawPatch(x - 4, y, tallnum[absVal]);

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// ST_DrawSmallNumberY
// [PN] Draws a three digit yellow number using STYSNUM* graphics.
// -----------------------------------------------------------------------------

static void ST_DrawSmallNumberY (int val, const int x, const int y)
{
    // [JN] Limit the value between 0 and 999.
    val = BETWEEN(0, 999, val);

    // [PN] Check if we need to draw hundreds
    const boolean showHundreds = (val > 99);

    // [PN] Draw hundreds digit if applicable
    if (showHundreds)
        V_DrawPatch(x - 4, y, shortnum_y[val / 100]);

    // [PN] Move to the next digit and reduce
    val %= 100;
    int xpos = x + 4;

    // [PN] Draw tens digit if the number is > 9 or we drew hundreds
    if (val > 9 || showHundreds)
        V_DrawPatch(xpos - 4, y, shortnum_y[val / 10]);

    // [PN] Move to the last digit
    val %= 10;
    xpos += 4;

    // [PN] Draw ones digit
    V_DrawPatch(xpos - 4, y, shortnum_y[val]);
}

// -----------------------------------------------------------------------------
// ST_DrawSmallNumberG
// [JN] Draws a one digit gray number using STGNUM* graphics.
// -----------------------------------------------------------------------------

static void ST_DrawSmallNumberG (int val, const int x, const int y)
{
    // [JN] Limit the value between 0 and 9.
    val = BETWEEN(0, 9, val);

    V_DrawPatch(x + 4, y, shortnum_g[val]);
}

// -----------------------------------------------------------------------------
// ST_DrawSmallNumberFunc
// [JN] Decides which small font drawing function to use: if weapon is owned,
//      draw using yellow font. Else, draw using gray font.
// -----------------------------------------------------------------------------

static void ST_DrawWeaponNumberFunc (const int val, const int x, const int y, const boolean have_it)
{
    have_it ? ST_DrawSmallNumberY(val, x, y) : ST_DrawSmallNumberG(val, x, y);
}

// -----------------------------------------------------------------------------
// ST_CacheRequiredLump
// [PN] Resolve a mandatory lump once and reuse cached lumpnum.
// -----------------------------------------------------------------------------

static int ST_CacheRequiredLump (int *cache, const char *name)
{
    if (*cache == -1)
    {
        *cache = W_GetNumForName(name);
    }

    return *cache;
}

// -----------------------------------------------------------------------------
// ST_CacheFallbackLump
// [PN] Resolve a primary/fallback lump pair once and cache final result.
// -----------------------------------------------------------------------------

static int ST_CacheFallbackLump (int *cache, const char *primary, const char *fallback)
{
    if (*cache == -2)
    {
        *cache = W_CheckNumForName(primary);

        if (*cache == -1)
        {
            *cache = W_CheckNumForName(fallback);
        }
    }

    return *cache;
}

// -----------------------------------------------------------------------------
// ST_UpdateElementsBackground
// [JN] Use V_CopyRect to draw/update background under elements.
//      This is notably faster than re-drawing entire background.
// [PN] Refactored with loop to avoid repetition and make code more concise.
// -----------------------------------------------------------------------------

static void ST_UpdateElementsBackground (void)
{
    // [PN] Loop through each element and copy its background using V_CopyRect.
    for (int i = 0; i < sizeof(st_elements_bg)/sizeof(st_elements_bg[0]); i++)
    {
        const int *element = st_elements_bg[i];

        V_CopyRect(element[0], element[1],
                   st_backing_screen,
                   element[2], element[3],
                   element[0], element[4]);
    }
}

// -----------------------------------------------------------------------------
// ST_DrawElementsOriginal
// [JN] Original status bar elements layout, also known as Crispy HUD.
// -----------------------------------------------------------------------------

static void ST_DrawElementsOriginal (int wide_x)
{
    // [PN] Cache widget colors once per draw pass to avoid repeated calculations.
    byte *ammo_color = NULL;
    byte *health_color = ST_WidgetColor(hudcolor_health);
    byte *armor_color = ST_WidgetColor(hudcolor_armor);

    // [crispy] draw berserk pack instead of no ammo if appropriate
    if (dp_screen_size > 10 && (!automapactive || automap_overlay))
    {
        if (plyr->readyweapon == wp_fist && plyr->powers[pw_strength])
        {
            static int lump = -2;
            patch_t *patch;
            lump = ST_CacheFallbackLump(&lump, DEH_String("PSTRA0"), DEH_String("MEDIA0"));

            if (lump != -1)
            {
                patch = W_CacheLumpNum(lump, PU_CACHE);

                // [crispy] (23,179) is the center of the Ammo widget
                V_DrawPatch(44 - 21 - SHORT(patch->width)/2 + SHORT(patch->leftoffset) - wide_x,
                            179 - SHORT(patch->height)/2 + SHORT(patch->topoffset),
                            patch);
            }
        }
    }

    // Ammo amount for current weapon
    if (weaponinfo[plyr->readyweapon].ammo != am_noammo)
    {
        ammo_color = ST_WidgetColor(hudcolor_ammo);
        ST_DrawBigNumber(plyr->ammo[weaponinfo[plyr->readyweapon].ammo],
                         6 - wide_x, 171, ammo_color);
    }

    // Health, negative health
    {
        const boolean neghealth = st_negative_health && plyr->health <= 0 && !no_sttminus;

        ST_DrawBigNumber(neghealth ? plyr->health_negative : plyr->health,
                         52 - wide_x, 171, health_color);
        ST_DrawPercent(90 - wide_x, 171, health_color);
    }

    // Frags of Arms
    if (deathmatch)
    {
        byte *frags_color;
        st_fragscount = ST_UpdateFragsCounter(displayplayer, false);
        frags_color = ST_WidgetColor(hudcolor_frags);
        ST_DrawBigNumber(st_fragscount, 100 - wide_x, 171, frags_color);
    }
    else
    {
        // Pistol
        ST_DrawWeaponNumberFunc(2, 107 - wide_x, 172, plyr->weaponowned[1]);
        // Shotgun or Super Shotgun
        ST_DrawWeaponNumberFunc(3, 119 - wide_x, 172, plyr->weaponowned[2] || plyr->weaponowned[8]);
        // Chaingun
        ST_DrawWeaponNumberFunc(4, 131 - wide_x, 172, plyr->weaponowned[3]);
        // Rocket Launcher
        ST_DrawWeaponNumberFunc(5, 107 - wide_x, 182, plyr->weaponowned[4]);
        // Plasma Gun
        ST_DrawWeaponNumberFunc(6, 119 - wide_x, 182, plyr->weaponowned[5]);
        // BFG9000
        ST_DrawWeaponNumberFunc(7, 131 - wide_x, 182, plyr->weaponowned[6]);
    }

    // Player face background
    if (dp_screen_size == 11 || dp_screen_size == 13)
    {
        V_DrawPatch(143, 169, netgame ? faceback[displayplayer] : faceback[1]);
    }
    // Player face
    if (dp_screen_size <= 11 || dp_screen_size == 13 || (automapactive && !automap_overlay))
    {
        V_DrawPatch(143, 168, faces[st_faceindex]);
    }

    // [crispy] blinking keys and regular key widgets in one pass
    for (int i = 0, y = 0 ; i < 3 ; i++, y += 10)
    {
        if (st_blinking_keys && plyr->tryopen[i])
        {
            if (!(plyr->tryopen[i] & (2 * KEYBLINKMASK - 1)))
            {
                S_StartSound(NULL, sfx_itemup);
            }
            if (plyr->tryopen[i] & KEYBLINKMASK)
            {
                V_DrawPatch(239 + wide_x, 171 + y, keys[i + st_keyorskull[i]]);
            }
        }

        if (plyr->cards[it_blueskull + i])
        {
            V_DrawPatch(239 + wide_x, 171 + y, keys[3 + i]);
        }
        else if (plyr->cards[it_bluecard + i])
        {
            V_DrawPatch(239 + wide_x, 171 + y, keys[i]);
        }
    }

    // Armor
    ST_DrawBigNumber(plyr->armorpoints, 183 + wide_x, 171, armor_color);
    ST_DrawPercent(221 + wide_x, 171, armor_color);

    // Ammo (current)
    ST_DrawSmallNumberY(plyr->ammo[0], 280 + wide_x, 173);
    ST_DrawSmallNumberY(plyr->ammo[1], 280 + wide_x, 179);
    ST_DrawSmallNumberY(plyr->ammo[3], 280 + wide_x, 185);
    ST_DrawSmallNumberY(plyr->ammo[2], 280 + wide_x, 191);

    // Ammo (max)
    ST_DrawSmallNumberY(plyr->maxammo[0], 306 + wide_x, 173);
    ST_DrawSmallNumberY(plyr->maxammo[1], 306 + wide_x, 179);
    ST_DrawSmallNumberY(plyr->maxammo[3], 306 + wide_x, 185);
    ST_DrawSmallNumberY(plyr->maxammo[2], 306 + wide_x, 191);
}

// -----------------------------------------------------------------------------
// ST_DrawElementsRemaster
// [JN] KEX engine inspired elements layout.
// -----------------------------------------------------------------------------

static void ST_DrawElementsRemaster (int wide_x)
{
    // [PN] Cache remaster icon lumps to avoid repeated name lookups every draw pass.
    static int armor_icon_lump[2] = { -1, -1 };
    static int ammo_icon_lump[4] = { -1, -1, -1, -1 };

    // [PN] Cache widget colors once per draw pass to avoid repeated calculations.
    byte *ammo_color = NULL;
    byte *health_color = ST_WidgetColor(hudcolor_health);
    byte *armor_color = ST_WidgetColor(hudcolor_armor);

    // Player face and background (netgame only)
    if (dp_screen_size <= 14)
    {
        if (netgame)
        {
            V_DrawPatch(0 - wide_x, 169, faceback[displayplayer]);
        }

        V_DrawPatch(0 - wide_x, 168, faces[st_faceindex]);
    }

    // Health, negative health
    {
        const boolean neghealth = st_negative_health && plyr->health <= 0 && !no_sttminus;

        ST_DrawBigNumberWithPercent(neghealth ? plyr->health_negative : plyr->health,
                                    39 - wide_x, 176, health_color);
    }

    // Armor
    {
        static const char *const armor_icon_names[2] = { "ARM1A0", "ARM2A0" };
        const int wide_reduce = (dp_screen_size == 12 || dp_screen_size == 14) ? 14 : 0;
        const int armor_icon = (plyr->armortype < 2) ? 0 : 1;
        const int lump = ST_CacheRequiredLump(&armor_icon_lump[armor_icon],
                                              DEH_String(armor_icon_names[armor_icon]));
        patch_t *patch;
        patch = W_CacheLumpNum(lump, PU_CACHE);

        V_DrawPatch(115 - SHORT(patch->width)  / 2 + SHORT(patch->leftoffset) - wide_x - wide_reduce,
                    183 - SHORT(patch->height) / 2 + SHORT(patch->topoffset), patch);
        
        ST_DrawBigNumberWithPercent(plyr->armorpoints, 142 - wide_x - wide_reduce, 176, armor_color);
    }

    // Frags (deathmatch only)
    if (deathmatch)
    {
        byte *frags_color;
        st_fragscount = ST_UpdateFragsCounter(displayplayer, false);
        frags_color = ST_WidgetColor(hudcolor_frags);
        ST_DrawBigNumber(st_fragscount, 188 + wide_x, 176, frags_color);
    }

    // Ammo amount for current weapon
    {
        if (weaponinfo[plyr->readyweapon].ammo != am_noammo)
        {
            static const char *const ammo_icon_names[4] = {
                "CLIPA0", "SHELA0", "ROCKA0", "CELLA0"
            };
            const int ammotype = weaponinfo[plyr->readyweapon].ammo;
            const int ammo_icon = (ammotype == am_clip)  ? 0 :
                                  (ammotype == am_shell) ? 1 :
                                  (ammotype == am_misl)  ? 2 : 3;
            const int lump = ST_CacheRequiredLump(&ammo_icon_lump[ammo_icon],
                                                  DEH_String(ammo_icon_names[ammo_icon]));
            patch_t *patch;
            patch = W_CacheLumpNum(lump, PU_CACHE);

            V_DrawPatch(294 - SHORT(patch->width)  / 2 + SHORT(patch->leftoffset) + wide_x,
                        184 - SHORT(patch->height) / 2 + SHORT(patch->topoffset), patch);

            ammo_color = ST_WidgetColor(hudcolor_ammo);
            ST_DrawBigNumber(plyr->ammo[weaponinfo[plyr->readyweapon].ammo],
                             245 + wide_x, 176, ammo_color);
        }            
        // [crispy] draw berserk pack instead of no ammo if appropriate
        else if (plyr->readyweapon == wp_fist && plyr->powers[pw_strength])
        {
            static int lump = -2;
            patch_t *patch;
            lump = ST_CacheFallbackLump(&lump, DEH_String("PSTRA0"), DEH_String("MEDIA0"));

            if (lump != -1)
            {
                patch = W_CacheLumpNum(lump, PU_CACHE);

                V_DrawPatch(282 - 21 - SHORT(patch->width)/2 + SHORT(patch->leftoffset) + wide_x,
                            182 - SHORT(patch->height)/2 + SHORT(patch->topoffset), patch);
            }
        }

        if (dp_screen_size != 12 && dp_screen_size != 14)
        {
            // Pistol
            ST_DrawWeaponNumberFunc(2, 236 + wide_x, 193, plyr->weaponowned[1]);
            // Shotgun or Super Shotgun
            ST_DrawWeaponNumberFunc(3, 244 + wide_x, 193, plyr->weaponowned[2] || plyr->weaponowned[8]);
            // Chaingun
            ST_DrawWeaponNumberFunc(4, 252 + wide_x, 193, plyr->weaponowned[3]);
            // Rocket Launcher
            ST_DrawWeaponNumberFunc(5, 260 + wide_x, 193, plyr->weaponowned[4]);
            // Plasma Gun
            ST_DrawWeaponNumberFunc(6, 268 + wide_x, 193, plyr->weaponowned[5]);
            // BFG9000
            ST_DrawWeaponNumberFunc(7, 276 + wide_x, 193, plyr->weaponowned[6]);
        }
    }

    // [crispy] blinking keys and regular key widgets in one pass
    for (int i = 0, y = 0 ; i < 3 ; i++, y += 10)
    {
        if (st_blinking_keys && plyr->tryopen[i])
        {
            if (!(plyr->tryopen[i] & (2 * KEYBLINKMASK - 1)))
            {
                S_StartSound(NULL, sfx_itemup);
            }
            if (plyr->tryopen[i] & KEYBLINKMASK)
            {
                V_DrawPatch(308 + wide_x, 171 + y, keys[i + st_keyorskull[i]]);
            }
        }

        if (plyr->cards[it_blueskull + i])
        {
            V_DrawPatch(308 + wide_x, 171 + y, keys[3 + i]);
        }
        else if (plyr->cards[it_bluecard + i])
        {
            V_DrawPatch(308 + wide_x, 171 + y, keys[i]);
        }
    }
}

// -----------------------------------------------------------------------------
// ST_DrawElementsRemaster
// [JN] Doom 64 inspired elements layout.
// -----------------------------------------------------------------------------

static void ST_DrawElementsDoom64 (int wide_x)
{
    // [PN] Cache widget colors once per draw pass to avoid repeated calculations.
    byte *ammo_color = NULL;
    byte *health_color = ST_WidgetColor(hudcolor_health);
    byte *armor_color = ST_WidgetColor(hudcolor_armor);

    dp_translucent = (dp_screen_size == 12 || dp_screen_size == 14);

    // Health, negative health
    {
        const boolean neghealth = st_negative_health && plyr->health <= 0 && !no_sttminus;

        M_WriteTextNoShadow(44 - wide_x - (M_StringWidth("HEALTH") / 2), 171,
                            "HEALTH", cr[CR_LIGHTGRAY_DARK]);

        ST_DrawBigNumberCentered(neghealth ? plyr->health_negative : plyr->health,
                                 28 - wide_x, 180, health_color);
    }

    // [crispy] blinking keys and regular key widgets in one pass
    for (int i = 0, x = 0 ; i < 3 ; i++, x += 10)
    {
        if (st_blinking_keys && plyr->tryopen[i])
        {
            if (!(plyr->tryopen[i] & (2 * KEYBLINKMASK - 1)))
            {
                S_StartSound(NULL, sfx_itemup);
            }
            if (plyr->tryopen[i] & KEYBLINKMASK)
            {
                V_DrawPatch(78 + x + wide_x, 184, keys[i + st_keyorskull[i]]);
            }
        }

        if (plyr->cards[it_blueskull + i])
        {
            V_DrawPatch(78 + x - wide_x, 184, keys[3 + i]);
        }
        else if (plyr->cards[it_bluecard + i])
        {
            V_DrawPatch(78 + x - wide_x, 184, keys[i]);
        }
    }

    // Ammo amount for current weapon
    {
        if (weaponinfo[plyr->readyweapon].ammo != am_noammo)
        {
            ammo_color = ST_WidgetColor(hudcolor_ammo);
            ST_DrawBigNumberCentered(plyr->ammo[weaponinfo[plyr->readyweapon].ammo],
                                     (ORIGWIDTH/2) - 17, 180, ammo_color);
        }            
    }

    // Frags of Arms
    if (deathmatch)
    {
        byte *frags_color;
        M_WriteTextNoShadow(223 - (M_StringWidth("FRAGS") / 2) + wide_x, 171,
                            "FRAGS", cr[CR_LIGHTGRAY_DARK]);

        st_fragscount = ST_UpdateFragsCounter(displayplayer, false);
        frags_color = ST_WidgetColor(hudcolor_frags);
        ST_DrawBigNumberCentered(st_fragscount, 207 + wide_x, 180,
                                 frags_color);
    }
    else
    {
        // Pistol
        ST_DrawWeaponNumberFunc(2, 217 + wide_x, 181, plyr->weaponowned[1]);
        // Shotgun or Super Shotgun            
        ST_DrawWeaponNumberFunc(3, 226 + wide_x, 181, plyr->weaponowned[2] || plyr->weaponowned[8]);
        // Chaingun                            
        ST_DrawWeaponNumberFunc(4, 235 + wide_x, 181, plyr->weaponowned[3]);
        // Rocket Launcher                     
        ST_DrawWeaponNumberFunc(5, 217 + wide_x, 189, plyr->weaponowned[4]);
        // Plasma Gun                          
        ST_DrawWeaponNumberFunc(6, 226 + wide_x, 189, plyr->weaponowned[5]);
        // BFG9000                             
        ST_DrawWeaponNumberFunc(7, 235 + wide_x, 189, plyr->weaponowned[6]);
    }

    // Armor
    {
        M_WriteTextNoShadow(275 - (M_StringWidth("ARMOR") / 2) + wide_x, 171,
                            "ARMOR", cr[CR_LIGHTGRAY_DARK]);
        
        ST_DrawBigNumberCentered(plyr->armorpoints, 259 + wide_x, 180,
                                 armor_color);
    }

    dp_translucent = false;
}

// [PN] Fullscreen HUD overlay cache: record the V_DrawPatch list each frame; if it
// matches, blit the cached pixel runs. Translucent layouts draw directly.

#define ST_OVERLAY_MAX_CALLS 256
#define ST_OVERLAY_MAX_RUNS  16384

typedef struct
{
    patch_t *patch;
    int      x;
    int      y;
    byte    *xlat;
    boolean  translucent;
} st_overlay_call_t;

typedef struct
{
    uint32_t offset;  // pixel offset from the start of the screen buffer
    uint32_t length;  // run length in pixels
    uint32_t source;  // pixel offset of the run data in the compact buffer
} st_overlay_run_t;

static struct
{
    boolean  active;
    boolean  overflow;
    int      call_count;
    st_overlay_call_t calls[ST_OVERLAY_MAX_CALLS];
    int      cached_count;
    st_overlay_call_t cached[ST_OVERLAY_MAX_CALLS];
    int      mode;           // [PN] 0 = fullscreen HUD, 1 = classic status bar band
    int      layout;
    int      screenw;
    int      screenh;
    int      wsdelta;
    int      palette_epoch;
    int      c_gamemode;
    int      c_deathmatch;
    int      c_netgame;
    int      c_displayplayer;
    int      c_scaledviewwidth;
    int      c_vres;
    pixel_t *pixels;
    int      pixels_area;
    pixel_t *compact;
    int      compact_cap;
    st_overlay_run_t runs[ST_OVERLAY_MAX_RUNS];
    int      run_count;
} st_overlay;

// [PN] Record one V_DrawPatch call of the HUD pass (no pixels are drawn).
static void ST_OverlayRecordCall (int x, int y, patch_t *patch)
{
    if (st_overlay.call_count < ST_OVERLAY_MAX_CALLS)
    {
        st_overlay_call_t *const call = &st_overlay.calls[st_overlay.call_count];

        call->patch = patch;
        call->x = x;
        call->y = y;
        call->xlat = dp_translation;
        call->translucent = dp_translucent;
    }
    else
    {
        st_overlay.overflow = true;
    }

    st_overlay.call_count++;
}

static void ST_OverlayRecordSpan (pixel_t *dest, int count)
{
    if (st_overlay.run_count >= ST_OVERLAY_MAX_RUNS)
    {
        st_overlay.overflow = true;
        return;
    }

    st_overlay.runs[st_overlay.run_count].offset = (uint32_t)(dest - st_overlay.pixels);
    st_overlay.runs[st_overlay.run_count].length = (uint32_t) count;
    st_overlay.run_count++;
}

static boolean ST_OverlayCallsMatch (const int mode)
{
    if (!st_overlay.active
    ||  st_overlay.mode != mode
    ||  st_overlay.cached_count != st_overlay.call_count
    ||  st_overlay.screenw != SCREENWIDTH
    ||  st_overlay.screenh != SCREENHEIGHT
    ||  st_overlay.wsdelta != WIDESCREENDELTA
    ||  st_overlay.palette_epoch != v_palette_epoch)
    {
        return false;
    }

    if (mode == 0 && st_overlay.layout != st_fullscreen_layout)
        return false;

    if (mode == 1
    && (st_overlay.c_gamemode != gamemode
     || st_overlay.c_deathmatch != deathmatch
     || st_overlay.c_netgame != netgame
     || st_overlay.c_displayplayer != displayplayer
     || st_overlay.c_scaledviewwidth != scaledviewwidth
     || st_overlay.c_vres != vid_resolution))
    {
        return false;
    }

    for (int i = 0; i < st_overlay.call_count; i++)
    {
        const st_overlay_call_t *const a = &st_overlay.calls[i];
        const st_overlay_call_t *const b = &st_overlay.cached[i];

        if (a->patch != b->patch || a->x != b->x || a->y != b->y
        ||  a->xlat != b->xlat)
        {
            return false;
        }
    }

    return true;
}

// [PN] Runs are short, so memcpy() dispatch would dominate: copy 16 bytes at a time.
static inline void ST_OverlayCopyRun (pixel_t *dst, const pixel_t *src, int count)
{
#if defined(_M_X64) || defined(_M_IX86)
    while (count >= 8)
    {
        _mm_storeu_si128((__m128i *) dst,      _mm_loadu_si128((const __m128i *) src));
        _mm_storeu_si128((__m128i *)(dst + 4), _mm_loadu_si128((const __m128i *)(src + 4)));
        dst += 8;
        src += 8;
        count -= 8;
    }

    while (count >= 4)
    {
        _mm_storeu_si128((__m128i *) dst, _mm_loadu_si128((const __m128i *) src));
        dst += 4;
        src += 4;
        count -= 4;
    }
#endif

    while (count-- > 0)
        *dst++ = *src++;
}

// [PN] Classic bar band blit: one column range per worker.
static void ST_BarBlitRange (void *userdata, const int x0, const int x1)
{
    pixel_t *const dst = I_VideoBuffer;
    const pixel_t *const src = st_overlay.compact;
    (void) userdata;

    for (int x = x0; x < x1; ++x)
    {
        const st_overlay_run_t *const run = &st_overlay.runs[x];

        ST_OverlayCopyRun(dst + run->offset, src + run->source, (int) run->length);
    }
}

static void ST_OverlayBlit (void)
{
    pixel_t *const dst = I_VideoBuffer;
    const pixel_t *const src = st_overlay.compact;

    // [PN] The classic bar band is large enough to split over the pool.
    if (st_overlay.mode == 1 && st_overlay.run_count > 0
    &&  st_overlay.run_count * (int)st_overlay.runs[0].length >= 300000)
    {
        I_ThreadsRunRange(st_overlay.run_count, 64, ST_BarBlitRange, NULL);
        return;
    }

    for (int i = 0; i < st_overlay.run_count; i++)
    {
        const st_overlay_run_t *const run = &st_overlay.runs[i];

        ST_OverlayCopyRun(dst + run->offset, src + run->source, (int) run->length);
    }
}

// [PN] Draw the recorded calls directly (translucent layouts or cache failure).
static void ST_OverlayDrawCalls (void)
{
    for (int i = 0; i < st_overlay.call_count && i < ST_OVERLAY_MAX_CALLS; i++)
    {
        const st_overlay_call_t *const call = &st_overlay.calls[i];

        dp_translation = call->xlat;
        dp_translucent = call->translucent;
        V_DrawPatch(call->x, call->y, call->patch);
    }

    dp_translation = NULL;
    dp_translucent = false;
}

// [PN] Rasterize the recorded calls and collect their spans; false if not cacheable.
static boolean ST_OverlayBuild (void)
{
    if (st_overlay.pixels == NULL || st_overlay.pixels_area != SCREENAREA)
    {
        if (st_overlay.pixels != NULL)
            Z_Free(st_overlay.pixels);

        st_overlay.pixels = (pixel_t *) Z_Malloc((size_t) SCREENAREA * sizeof(pixel_t),
                                                 PU_STATIC, NULL);
        st_overlay.pixels_area = SCREENAREA;
    }

    st_overlay.run_count = 0;
    st_overlay.overflow = false;

    V_UseBuffer(st_overlay.pixels);
    v_patch_span_hook = ST_OverlayRecordSpan;

    for (int i = 0; i < st_overlay.call_count; i++)
    {
        const st_overlay_call_t *const call = &st_overlay.calls[i];

        dp_translation = call->xlat;
        dp_translucent = call->translucent;
        V_DrawPatch(call->x, call->y, call->patch);
    }

    v_patch_span_hook = NULL;
    dp_translation = NULL;
    dp_translucent = false;
    V_RestoreBuffer();

    if (st_overlay.overflow)
    {
        st_overlay.active = false;
        return false;
    }

    // [PN] Pack run pixels densely so the compact copy stays cache hot for the per-frame blit.
    {
        int total = 0;

        for (int i = 0; i < st_overlay.run_count; i++)
            total += (int) st_overlay.runs[i].length;

        if (total > st_overlay.compact_cap)
        {
            int cap = st_overlay.compact_cap ? st_overlay.compact_cap : 4096;
            pixel_t *compact;

            while (cap < total)
                cap *= 2;

            compact = (pixel_t *) realloc(st_overlay.compact,
                                          (size_t) cap * sizeof(pixel_t));
            if (compact == NULL)
            {
                st_overlay.active = false;
                return false;
            }

            st_overlay.compact = compact;
            st_overlay.compact_cap = cap;
        }

        uint32_t source = 0;

        for (int i = 0; i < st_overlay.run_count; i++)
        {
            st_overlay_run_t *const run = &st_overlay.runs[i];

            run->source = source;
            memcpy(st_overlay.compact + source, st_overlay.pixels + run->offset,
                   (size_t) run->length * sizeof(pixel_t));
            source += run->length;
        }
    }

    memcpy(st_overlay.cached, st_overlay.calls,
           (size_t) st_overlay.call_count * sizeof(st_overlay_call_t));
    st_overlay.cached_count = st_overlay.call_count;
    st_overlay.mode = 0;
    st_overlay.layout = st_fullscreen_layout;
    st_overlay.screenw = SCREENWIDTH;
    st_overlay.screenh = SCREENHEIGHT;
    st_overlay.wsdelta = WIDESCREENDELTA;
    st_overlay.palette_epoch = v_palette_epoch;
    st_overlay.active = true;

    return true;
}

// [PN] Fullscreen HUD pass: record calls, then blit the cached overlay or rebuild it.
static void ST_DrawFullscreen (int wide_x)
{
    boolean cacheable = true;

    st_overlay.call_count = 0;
    st_overlay.overflow = false;
    v_patch_record_hook = ST_OverlayRecordCall;

    switch (st_fullscreen_layout)
    {
        case 1:   ST_DrawElementsRemaster(wide_x);  break;
        case 2:   ST_DrawElementsDoom64(wide_x);    break;
        default:  ST_DrawElementsOriginal(wide_x);  break;
    }

    v_patch_record_hook = NULL;

    if (st_overlay.overflow)
    {
        // Incomplete call list: fall back to drawing the elements directly.
        st_overlay.active = false;

        switch (st_fullscreen_layout)
        {
            case 1:   ST_DrawElementsRemaster(wide_x);  break;
            case 2:   ST_DrawElementsDoom64(wide_x);    break;
            default:  ST_DrawElementsOriginal(wide_x);  break;
        }
        return;
    }

    for (int i = 0; i < st_overlay.call_count; i++)
    {
        if (st_overlay.calls[i].translucent)
        {
            cacheable = false;
            break;
        }
    }

    if (!cacheable)
    {
        st_overlay.active = false;
        ST_OverlayDrawCalls();
        return;
    }

    if (ST_OverlayCallsMatch(0))
    {
        ST_OverlayBlit();
        return;
    }

    if (ST_OverlayBuild())
        ST_OverlayBlit();
    else
        ST_OverlayDrawCalls();
}

// [PN] Classic bar: rebuild the backing band only when its inputs change.
static boolean ST_BackingNeedsRebuild (void)
{
    static boolean valid = false;
    static int gamemode_s, deathmatch_s, netgame_s, displayplayer_s;
    static int scaledviewwidth_s, vres_s, screenw_s, screenh_s, wsdelta_s, palette_s;

    if (valid
    &&  gamemode_s == gamemode
    &&  deathmatch_s == deathmatch
    &&  netgame_s == netgame
    &&  displayplayer_s == displayplayer
    &&  scaledviewwidth_s == scaledviewwidth
    &&  vres_s == vid_resolution
    &&  screenw_s == SCREENWIDTH
    &&  screenh_s == SCREENHEIGHT
    &&  wsdelta_s == WIDESCREENDELTA
    &&  palette_s == v_palette_epoch)
    {
        return false;
    }

    valid = true;
    gamemode_s = gamemode;
    deathmatch_s = deathmatch;
    netgame_s = netgame;
    displayplayer_s = displayplayer;
    scaledviewwidth_s = scaledviewwidth;
    vres_s = vid_resolution;
    screenw_s = SCREENWIDTH;
    screenh_s = SCREENHEIGHT;
    wsdelta_s = WIDESCREENDELTA;
    palette_s = v_palette_epoch;
    return true;
}

// [PN] Status bar background: rebuild it on demand, then copy the whole band.
static void ST_DrawBackingBand (void)
{
    if (ST_BackingNeedsRebuild())
    {
        pixel_t *dest;
        const char *name;
        const byte *src;

        V_UseBuffer(st_backing_screen);

        // [crispy] this is our own local copy of R_FillBackScreen() to
        // fill the entire background of st_backing_screen with the bezel pattern,
        // so it appears to the left and right of the status bar in widescreen mode
        dest = st_backing_screen;
        name = (gamemode == commercial) ? DEH_String("GRNROCK") : DEH_String("FLOOR7_2");
        src = W_CacheLumpName(name, PU_CACHE);

        // [crispy] use unified flat filling function
        V_FillFlat(SCREENHEIGHT - (ST_HEIGHT * vid_resolution), SCREENHEIGHT, 0, SCREENWIDTH, src, dest);

        // [crispy] preserve bezel bottom edge
        if (scaledviewwidth == SCREENWIDTH)
        {
            patch_t *patch = W_CacheLumpName(DEH_String("brdr_b"), PU_CACHE);

            for (int x = 0 ; x < WIDESCREENDELTA ; x += 8)
            {
                V_DrawPatch(x - WIDESCREENDELTA, 0, patch);
                V_DrawPatch(ORIGWIDTH + WIDESCREENDELTA - x - 8, 0, patch);
            }
        }

        // [crispy] center unity rerelease wide status bar
        if (SHORT(sbar->width) > ORIGWIDTH && SHORT(sbar->leftoffset) == 0)
        {
            V_DrawPatch((ORIGWIDTH - SHORT(sbar->width)) / 2, 0, sbar);
        }
        else
        {
            V_DrawPatch(0, 0, sbar);
        }

        // draw right side of bar if needed (Doom 1.0)
        if (sbarr)
        {
            V_DrawPatch(104, 0, sbarr);
        }

        // ARMS background
        if (!deathmatch)
        {
            V_DrawPatch(104, 0, armsbg);
        }

        // Player face background
        // [JN] killough 3/7/98: make face background change with displayplayer
        if (netgame)
        {
            V_DrawPatch(143, 0, faceback[displayplayer]);
        }

        V_RestoreBuffer();
    }

    V_CopyRect(0, 0, st_backing_screen, SCREENWIDTH, ST_HEIGHT * vid_resolution, 0, ST_Y * vid_resolution);
}

// [PN] Capture the finished classic bar band for the pixel cache.
static void ST_BarCacheStore (void)
{
    const int sh = SCREENHEIGHT;
    const int band_h = ST_HEIGHT * vid_resolution;
    const int y0 = ST_Y * vid_resolution;
    const int total = SCREENWIDTH * band_h;
    const pixel_t *const src = I_VideoBuffer;

    if (st_overlay.compact_cap < total)
    {
        int cap = st_overlay.compact_cap ? st_overlay.compact_cap : 4096;
        pixel_t *compact;

        while (cap < total)
            cap *= 2;

        compact = (pixel_t *) realloc(st_overlay.compact, (size_t) cap * sizeof(pixel_t));
        if (compact == NULL)
        {
            st_overlay.active = false;
            return;
        }

        st_overlay.compact = compact;
        st_overlay.compact_cap = cap;
    }

    for (int x = 0; x < SCREENWIDTH; ++x)
    {
        st_overlay_run_t *const run = &st_overlay.runs[x];

        run->offset = (uint32_t)(x * sh + y0);
        run->length = (uint32_t)band_h;
        run->source = (uint32_t)(x * band_h);
        memcpy(st_overlay.compact + (size_t) x * band_h,
               src + (size_t) x * sh + y0,
               (size_t) band_h * sizeof(pixel_t));
    }
    st_overlay.run_count = SCREENWIDTH;

    memcpy(st_overlay.cached, st_overlay.calls,
           (size_t) st_overlay.call_count * sizeof(st_overlay_call_t));
    st_overlay.cached_count = st_overlay.call_count;
    st_overlay.mode = 1;
    st_overlay.layout = st_fullscreen_layout;
    st_overlay.screenw = SCREENWIDTH;
    st_overlay.screenh = SCREENHEIGHT;
    st_overlay.wsdelta = WIDESCREENDELTA;
    st_overlay.palette_epoch = v_palette_epoch;
    st_overlay.c_gamemode = gamemode;
    st_overlay.c_deathmatch = deathmatch;
    st_overlay.c_netgame = netgame;
    st_overlay.c_displayplayer = displayplayer;
    st_overlay.c_scaledviewwidth = scaledviewwidth;
    st_overlay.c_vres = vid_resolution;
    st_overlay.active = true;
}

// [PN] Classic status bar pass: same record/match/blit idea as the fullscreen HUD.
static void ST_DrawClassicBar (int wide_x)
{
    // [PN] Only the async uploader alternates surfaces and needs the full band;
    // otherwise the bar is already on screen and only the elements are redrawn.
    if (!I_AsyncUploadActive())
    {
        if (st_fullupdate)
        {
            ST_DrawBackingBand();
            st_fullupdate = false;
        }

        ST_UpdateElementsBackground();
        ST_DrawElementsOriginal(wide_x);
        return;
    }

    st_overlay.call_count = 0;
    st_overlay.overflow = false;
    v_patch_record_hook = ST_OverlayRecordCall;

    ST_DrawElementsOriginal(wide_x);

    v_patch_record_hook = NULL;

    if (st_overlay.overflow)
    {
        st_overlay.active = false;

        if (st_fullupdate)
            ST_DrawBackingBand();
        else
            ST_UpdateElementsBackground();

        st_fullupdate = false;
        ST_DrawElementsOriginal(wide_x);
        return;
    }

    if (ST_OverlayCallsMatch(1))
    {
        ST_OverlayBlit();
        st_fullupdate = false;
        return;
    }

    if (st_fullupdate)
        ST_DrawBackingBand();
    else
        ST_UpdateElementsBackground();

    st_fullupdate = false;

    ST_OverlayDrawCalls();
    ST_BarCacheStore();
}

// -----------------------------------------------------------------------------
// ST_Drawer
// [JN] Main drawing function, totally rewritten.
// -----------------------------------------------------------------------------

void ST_Drawer (boolean force)
{
    const boolean st_background_on =
                  dp_screen_size <= 10 || (automapactive && !automap_overlay);

    if (force || pproc_display_effects || pproc_plyrview_effects)
    {
        // [JN] Wide status bar.
        const int wide_x = dp_screen_size > 12 && (!automapactive || automap_overlay) ?
                           WIDESCREENDELTA : 0;

        // [JN] Always show values of chosen player.
        plyr = &players[displayplayer];

        if (st_background_on)
        {
            ST_DrawClassicBar(wide_x);
        }
        else
        {
            st_fullupdate = false;
            ST_DrawFullscreen(wide_x);
        }
    }
}

// -----------------------------------------------------------------------------
// ST_Start
// -----------------------------------------------------------------------------

void ST_Start (void)
{
    I_SetPalette (0);

    plyr = &players[displayplayer];
    faceindex = 1; // [crispy] fix status bar face hysteresis across level changes
    st_faceindex = 1;
    st_palette = -1;
    st_oldhealth = -1;

    for (int i = 0 ; i < NUMWEAPONS ; i++)
    {
        oldweaponsowned[i] = plyr->weaponowned[i];
    }
}

// -----------------------------------------------------------------------------
// ST_Init
// -----------------------------------------------------------------------------

void ST_Init (void)
{
    int i, j, facenum;
    char namebuf[9];

    // Backing screen for buffered drawing
    st_backing_screen = (pixel_t *) Z_Malloc(MAXWIDTH * MAXHEIGHT
                      * sizeof(*st_backing_screen), PU_STATIC, 0);

    // Main status bar (or left/right parts for Doom 1.0)
    if (W_CheckNumForName("STBAR") >= 0)
    {
        sbar = W_CacheLumpName(DEH_String("STBAR"), PU_STATIC);
        sbarr = NULL;
    }
    else
    {
        sbar = W_CacheLumpName(DEH_String("STMBARL"), PU_STATIC);
        sbarr = W_CacheLumpName(DEH_String("STMBARR"), PU_STATIC);
    }

    // Arms background
    armsbg = W_CacheLumpName(DEH_String("STARMS"), PU_STATIC);

    // Face backgrounds for each player colour
    // [JN] killough 3/7/98: add better support for spy mode by loading
    // all player face backgrounds and using displayplayer to choose them:
    for (i = 0; i < MAXPLAYERS; i++)
    {
        DEH_snprintf(namebuf, 9, "STFB%d", i);
        faceback[i] = W_CacheLumpName(namebuf, PU_STATIC);
    }

    // Face states
    facenum = 0;
    for (i = 0; i < ST_NUMPAINFACES; i++)
    {
        for (j = 0; j < ST_NUMSTRAIGHTFACES; j++)
        {
            DEH_snprintf(namebuf, 9, "STFST%d%d", i, j);
            faces[facenum++] = W_CacheLumpName(namebuf, PU_STATIC);
        }

        DEH_snprintf(namebuf, 9, "STFTR%d0", i);   // turn right
        faces[facenum++] = W_CacheLumpName(namebuf, PU_STATIC);

        DEH_snprintf(namebuf, 9, "STFTL%d0", i);   // turn left
        faces[facenum++] = W_CacheLumpName(namebuf, PU_STATIC);

        DEH_snprintf(namebuf, 9, "STFOUCH%d", i);  // ouch!
        faces[facenum++] = W_CacheLumpName(namebuf, PU_STATIC);

        DEH_snprintf(namebuf, 9, "STFEVL%d", i);   // evil grin ;)
        faces[facenum++] = W_CacheLumpName(namebuf, PU_STATIC);

        DEH_snprintf(namebuf, 9, "STFKILL%d", i);  // rampage
        faces[facenum++] = W_CacheLumpName(namebuf, PU_STATIC);
    }

    // God and dead faces
    faces[facenum++] = W_CacheLumpName(DEH_String("STFGOD0"), PU_STATIC);
    faces[facenum++] = W_CacheLumpName(DEH_String("STFDEAD0"), PU_STATIC);

    // Key cards and skulls
    for (i = 0; i < NUMCARDS; i++)
    {
        DEH_snprintf(namebuf, 9, "STKEYS%d", i);
        keys[i] = W_CacheLumpName(namebuf, PU_STATIC);
    }

    // Load the numbers, tall and short (0-9)
    for (i = 0; i < 10; i++)
    {
        DEH_snprintf(namebuf, 9, "STTNUM%d", i);
        tallnum[i] = W_CacheLumpName(namebuf, PU_STATIC);

        DEH_snprintf(namebuf, 9, "STYSNUM%d", i);
        shortnum_y[i] = W_CacheLumpName(namebuf, PU_STATIC);

        DEH_snprintf(namebuf, 9, "STGNUM%d", i);
        shortnum_g[i] = W_CacheLumpName(namebuf, PU_STATIC);
    }

    // Percent sign
    tallpercent = W_CacheLumpName(DEH_String("STTPRCNT"), PU_STATIC);

    // [JN] Minus sign (may be absent in old IWADs)
    // Versions prior 1.4 does not have STTMINUS patch.
    // If case of using such versions, drawing negative health is not possible.
    if (W_CheckNumForName("STTMINUS") >= 0)
    {
        tallminus = W_CacheLumpName(DEH_String("STTMINUS"), PU_STATIC);
        no_sttminus = false;
    }
    else
    {
        tallminus = NULL;
        no_sttminus = true;
    }
}

// -----------------------------------------------------------------------------
// ST_InitElementsBackground
// [JN] Preallocate rectangle sizes for status bar buffered drawing 
//      to avoid some extra multiplying calculations while drawing.
// [PN] Using a macro instead of a function to avoid function call overhead
//      and to keep inline performance for this initialization task.
// -----------------------------------------------------------------------------

#define INIT_ELEMENT(bg, x, y, w, h, b) \
    bg[0] = (x + WIDESCREENDELTA) * vid_resolution; \
    bg[1] = y * vid_resolution; \
    bg[2] = w * vid_resolution; \
    bg[3] = h * vid_resolution; \
    bg[4] = b * vid_resolution;

void ST_InitElementsBackground (void)
{
    INIT_ELEMENT(ammo_bg, 0, 2, 45, 20, 170);   // Ammo
    INIT_ELEMENT(hlth_bg, 48, 2, 57, 20, 170);  // Health
    INIT_ELEMENT(frgs_bg, 105, 2, 37, 20, 170); // ARMS or frags
    INIT_ELEMENT(face_bg, 142, 0, 37, 32, 168); // Player face background
    INIT_ELEMENT(armr_bg, 179, 2, 56, 20, 170); // Armor
    INIT_ELEMENT(keys_bg, 236, 0, 13, 32, 168); // Keys
    INIT_ELEMENT(amoc_bg, 272, 5, 16, 24, 173); // Ammo (current)
    INIT_ELEMENT(amom_bg, 298, 5, 16, 24, 173); // Ammo (max)
    INIT_ELEMENT(disk_bg, 304 + WIDESCREENDELTA, 17, 16, 16, 185);  // Disk icon
}
