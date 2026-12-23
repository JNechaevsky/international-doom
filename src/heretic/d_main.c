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

// D_main.c

#include <stdio.h>
#include <stdlib.h>
#include <SDL.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "txt_main.h"
#include "txt_io.h"

#include "net_client.h"

#include "config.h"
#include "ct_chat.h"
#include "doomdef.h"
#include "doomkeys.h"
#include "deh_main.h"
#include "d_iwad.h"
#include "d_launcher.h"
#include "f_wipe.h"
#include "i_endoom.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_sound.h"
#include "i_swap.h" // [crispy] SHORT()
#include "i_system.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_config.h"
#include "m_controls.h"
#include "m_misc.h"
#include "m_random.h"
#include "p_local.h"
#include "s_sound.h"
#include "w_main.h"
#include "v_diskicon.h"
#include "v_trans.h"
#include "v_video.h"
#include "am_map.h"

#include "icon.c"

#include "id_vars.h"
#include "id_func.h"


#define STARTUP_WINDOW_X 17
#define STARTUP_WINDOW_Y 7

GameMode_t gamemode = indetermined;
const char *gamedescription = "unknown";

boolean nomonsters;             // checkparm of -nomonsters
boolean fastparm;               // checkparm of -fast
boolean respawnparm;            // checkparm of -respawn
boolean debugmode;              // checkparm of -debug
boolean ravpic;                 // checkparm of -ravpic
boolean coop_spawns = false;    // [crispy] checkparm of -coop_spawns
boolean cdrom;                  // true if cd-rom mode active

skill_t startskill;
int startepisode;
int startmap;
//int graphical_startup = 0;
static boolean using_graphical_startup;
static boolean main_loop_started = false;
boolean autostart;

// wipegamestate can be set to -1 to force a wipe on the next draw
gamestate_t wipegamestate = GS_DEMOSCREEN;

boolean advancedemo;

static void D_PageDrawer(void);

// [JN] Enhanced maps (heretic_ex.wad):
boolean heretic_ex = false;

// [JN] Remastered soundtracks:
boolean remaster_ost_r = false; // Remix (heretic_mus_remix.wad)
boolean remaster_ost_o = false; // Original (heretic_mus_orig.wad)

//---------------------------------------------------------------------------
//
// PROC D_ProcessEvents
//
// Send all the events of the given timestamp down the responder chain.
//
//---------------------------------------------------------------------------

void D_ProcessEvents(void)
{
    event_t *ev;

    while ((ev = D_PopEvent()) != NULL)
    {
        if (F_Responder(ev))
        {
            continue;
        }
        if (MN_Responder(ev))
        {
            continue;
        }
        G_Responder(ev);
    }
}

// -----------------------------------------------------------------------------
// ID_DrawMessage
// [PN/JN] Draws message on the screen.
// -----------------------------------------------------------------------------

// [JN] Message fading speed depending on msg_fade variable.
static const int fade_speed[] = {0, TICRATE, TICRATE * 0.75f, TICRATE * 0.50f};

static void ID_DrawMessage (void)
{
    player_t *player = &players[displayplayer];

    // [PN] Early exit if no message
    if (player->messageTics <= 0 || !player->message)
    {
        return;
    }

    // [PN] Pre-calculate centered X position
    const int x = 160 - (MN_TextAWidth(player->message) >> 1);

    if (msg_fade)
    {
        // [PN] Calculate alpha only when fade is active
        int alpha = 255;
        if (player->messageTics < fade_speed[msg_fade])
        {
            alpha = (player->messageTics * 255) / TICRATE;
        }
        MN_DrTextAFade(player->message, x, 1, player->messageColor, alpha);
    }
    else
    {
        MN_DrTextA(player->message, x, 1, player->messageColor);
    }
}

// -----------------------------------------------------------------------------
// ID_DrawMessageCentered
// [PN/JN] Draws message on the screen.
// -----------------------------------------------------------------------------

static void ID_DrawMessageCentered (void)
{
    player_t *player = &players[displayplayer];

    // [PN] Early exit if no message
    if (player->messageCenteredTics <= 0 || !player->messageCentered)
    {
        return;
    }

    // [PN] Pre-calculate Y position based on revealed secrets
    const int y = (gp_revealed_secrets == 1) ? 10 : 60;

    if (msg_fade)
    {
        // [PN] Calculate alpha only when fade is active
        int alpha = 255;
        if (player->messageCenteredTics < fade_speed[msg_fade])
        {
            alpha = (player->messageCenteredTics * 255) / TICRATE;
        }
        MN_DrTextACenteredFade(player->messageCentered, y, cr[CR_YELLOW], alpha);
    }
    else
    {
        MN_DrTextACentered(player->messageCentered, y, cr[CR_YELLOW]);
    }
}

// -----------------------------------------------------------------------------
// R_CleanShotHook
//  [PN] Clean screenshot hook: V_ScreenShot reads the just-uploaded frame
//  off-screen (i_video.c) while the screen stays frozen on the previous one.
// -----------------------------------------------------------------------------

static void R_CleanShotHook (void)
{
    V_ScreenShot("HTIC%02i.%s");
    R_SetViewSize(dp_screen_size, dp_detail_level);
    cleanshot_pending = false;
}

// -----------------------------------------------------------------------------
// D_Display
//  draw current display, possibly wiping it from the previous
// -----------------------------------------------------------------------------

static void D_Display (void)
{
    if (nodrawers)
    {
        return;  // for comparative timing / profiling
    }

    int      nowtime;
    int      tics;
    int      wipestart;
    boolean  done;
    boolean  wipe;
    static   gamestate_t oldgamestate = -1;

    // [crispy] post-rendering function pointer to apply config changes
    // that affect rendering and that are better applied after the current
    // frame has finished rendering
    if (post_rendering_hook)
    {
        post_rendering_hook();
        post_rendering_hook = NULL;
    }

    if (vid_uncapped_fps)
    {
        I_UpdateFracTic();

        // [JN] Prevent player rotation while automap panning by mouse.
        if (!automapactive || !automap_mouse_pan || am_followplayer)
        {
            I_StartDisplay();
            G_FastResponder();
            G_PrepTiccmd();
        }
    }

    // [PN] The async uploader alternates surfaces: use it only while the
    // fullscreen HUD (a full-frame redraw) is on screen; the incremental
    // classic status bar keeps the synchronous upload path.
    I_AsyncUploadSetAllowed(dp_screen_size >= 11
                         && (!automapactive || automap_overlay));

    // [PN] Async upload frame boundary: switch to the free render surface.
    I_BeginFrame();
    R_UpdateViewBuffer();

    // change the view size if needed
    if (setsizeneeded)
    {
        R_ExecuteSetViewSize();
        oldgamestate = -1;  // force background redraw
    }

    // save the current screen if about to wipe
    // [JN] Make screen wipe optional, use external config variable.
    if (gamestate != wipegamestate && vid_screenwipe_hr)
    {
        wipe = true;
        wipe_StartScreen();
    }
    else
    {
        wipe = false;
    }

    // [JN/PN] Arm the clean-shot hook; it runs at the end of this frame,
    // after I_FinishUpdate has uploaded the clean frame.
    if (cleanshot_pending)
    post_rendering_hook = R_CleanShotHook;

    // do buffered drawing
    switch (gamestate)
    {
        case GS_LEVEL:
            if (!gametic)
            break;

            // draw the view directly
            R_RenderPlayerView(&players[displayplayer]);
            // [PN] Capture clean world-only preview before automap/HUD/widgets/menu overlays.
            P_UpdateSavePreviewCache();

            // [JN] Fail-safe: return earlier if post rendering hook is still active.
            if (post_rendering_hook && !cleanshot_pending)
            return;

            // see if the border needs to be initially drawn
            if (oldgamestate != GS_LEVEL)
            R_FillBackScreen();  // draw the pattern into the back screen

            // see if the border needs to be updated to the screen
            if (scaledviewwidth != SCREENWIDTH)
            R_DrawViewBorder();  // erase old menu stuff

            // [PN] Skip all HUD overlays for clean screenshot.
            if (!cleanshot_pending)
            {
                // [JN] Draw automap on top of player view and view border,
                // and update while playing. This also needed for widgets update.
                if (automapactive)
                AM_Drawer();

                // [PN] Optionally draw minimap.
                if (!automapactive && automap_mini)
                AM_MiniDrawer();

                // [JN] Allow to draw level name separately from automap.
                if (automapactive || (widget_levelname && widget_enable && dp_screen_size < 13))
                AM_LevelNameDrawer();

                // [JN] Main status bar drawing function.
                if (dp_screen_size < 13 || (automapactive && !automap_overlay))
                SB_Drawer();

                // [JN] Do not draw any widgets if not in game level.
                if (widget_enable)
                {
                    // [JN] Left widgets are available while active game level.
                    if (dp_screen_size < 13)
                    ID_LeftWidgets();

                    // [crispy] demo progress bar
                    if (demoplayback && demo_bar)
                    ID_DemoBar();

                    // [crispy] demo timer widget
                    if (demoplayback && (demo_timer == 1 || demo_timer == 3))
                    {
                        ID_DemoTimer(demo_timerdir ? (deftotaldemotics - defdemotics) : defdemotics);
                    }
                    else if (demorecording && (demo_timer == 2 || demo_timer == 3))
                    {
                        ID_DemoTimer(leveltime);
                    }

                    // [JN] Target's health widget.
                    // Actual health values are gathered in G_Ticker.
                    if (widget_health)
                    ID_DrawTargetsHealth();

                    // [PN] Player speed widget.
                    if (widget_speed)
                    ID_DrawPlayerSpeed();
                }

                // [JN] Draw crosshair.
                if (xhair_draw && !automapactive)
                ID_DrawCrosshair();

                // [JN] Chat drawer
                if (netgame && chatmodeon)
                CT_Drawer();
            }
            break;

        case GS_INTERMISSION:
            IN_Drawer();
            break;

        case GS_FINALE:
            F_Drawer();
            break;

        case GS_DEMOSCREEN:
            D_PageDrawer();
            break;
    }

    // clean up border stuff
    if (gamestate != oldgamestate && gamestate != GS_LEVEL)
    I_SetPalette (0);

    // Box showing current mouse speed
    if (testcontrols)
    V_DrawMouseSpeedBox(testcontrols_mousespeed);

    oldgamestate = wipegamestate = gamestate;

    // [PN] Skip pause pic, messages and menu for clean screenshot.
    if (!cleanshot_pending)
    {
        if (paused && !MenuActive && !askforquit)
        {
            const int x = 160;
            const int y = netgame ? 70 : (viewwindowy / vid_resolution) + 5;
            V_DrawShadowedPatchOptional(x, y, 1, W_CacheLumpName(DEH_String("PAUSED"), PU_CACHE));
        }

        // [JN] Draw right widgets in any states except finale text screens.
        if (widget_enable)
        {
            if (gamestate != GS_FINALE)
            ID_RightWidgets();
        }

        // Handle player messages
        ID_DrawMessage();

        // [JN] Handle centered player messages.
        ID_DrawMessageCentered();

        // menu is drawn even on top of everything
        MN_Drawer();
    }

    // send out any new accumulation
    NetUpdate();

    // [JN] Apply post-processing effects and forcefully
    // update status bar if any effect is active.
    // Supress V_PProc_OverbrightGlow ...
                    // In non game level states
    V_PProc_Display((gamestate != GS_LEVEL) || 
                    // While active automap
                    (automapactive && !automap_overlay) ||
                    // While invlulenability effect
                     players[displayplayer].fixedcolormap);
    if (V_PProc_EffectsActive())
        SB_state = -1;

    // normal update
    if (!wipe)
    {
        I_FinishUpdate();  // page flip or blit buffer

        // [PN] Finish the clean shot in this same non-presented frame.
        if (post_rendering_hook && cleanshot_pending)
        {
            post_rendering_hook();
            post_rendering_hook = NULL;
        }
        return;
    }

    // wipe update
    // [PN] Wipes reuse one buffer across several presents: finish async upload first.
    I_AsyncUploadPause();
    wipe_EndScreen();
    wipestart = I_GetTime () - 1;

    do
    {
        do
        {
            nowtime = I_GetTime ();
            tics = nowtime - wipestart;
            I_Sleep(1);
        } while (tics <= 0);

        wipestart = nowtime;
        done = wipe_ScreenWipe(tics);
        MN_Drawer();       // menu is drawn even on top of wipes
        I_FinishUpdate();  // page flip or blit buffer
    } while (!done);
    I_AsyncUploadResume();
}

//
// D_GrabMouseCallback
//
// Called to determine whether to grab the mouse pointer
//

static boolean D_GrabMouseCallback(void)
{
    // [JN] CRL - always grab mouse in spectator mode.
    // It's supposed to be controlled by hand, even while pause.
    // However, do not grab mouse while active game menu.

    if (crl_spectating)
        return MenuActive ? false : true;

    // [JN] CRL - ensure that cursor won't appear while
    // active automap paining by mouse. But still show in menu, though,
    // since it will overtako mouse contols.
    if (!MenuActive && automapactive && !am_followplayer && automap_mouse_pan)
        return true;

    // when menu is active or game is paused, release the mouse

    if (MenuActive || paused)
        return false;

    // [JN] Always grab the mouse on non-level game states.
    if ((gamestate == GS_INTERMISSION || gamestate == GS_FINALE)
    && (!demoplayback && !advancedemo))
        return true;

    // only grab mouse when playing levels (but not demos)

    return (gamestate == GS_LEVEL) && !demoplayback && !advancedemo;
}

//---------------------------------------------------------------------------
//
// PROC D_DoomLoop
//
//---------------------------------------------------------------------------

void D_DoomLoop(void)
{
    main_loop_started = true;

    while (1)
    {
        // Process one or more tics
        // Will run at least one tic
        TryRunTics();

        // Move positional sounds
        if (oldgametic < gametic)
        {
            // [JN] Mute and restore sound and music volume.
            if (snd_mute_inactive && volume_needs_update)
            {
                S_MuteUnmuteSound (!window_focused);
            }

            S_UpdateSounds(players[displayplayer].mo);
            oldgametic = gametic;
        }

        // Update display, next frame, with current state.
        if (screenvisible)
        {
            D_Display();
        }

    }
}

/*
===============================================================================

						DEMO LOOP

===============================================================================
*/

static int demosequence;
static int pagetic;
static const char *pagename;


/*
================
=
= D_PageTicker
=
= Handles timing for warped projection
=
================
*/

void D_PageTicker(void)
{
    if (--pagetic < 0)
        D_AdvanceDemo();
}


/*
================
=
= D_PageDrawer
=
================
*/

static void D_PageDrawer(void)
{
    V_DrawFullscreenRawOrPatch(W_GetNumForName(pagename));
    if (demosequence == 1)
    {
        V_DrawPatch(4, 160, W_CacheLumpName(DEH_String("ADVISOR"), PU_CACHE));
    }
}

/*
=================
=
= D_AdvanceDemo
=
= Called after each demo or intro demosequence finishes
=================
*/

void D_AdvanceDemo(void)
{
    advancedemo = true;
}

void D_DoAdvanceDemo(void)
{
    players[consoleplayer].playerstate = PST_LIVE;      // don't reborn
    advancedemo = false;
    usergame = false;           // can't save / end game here
    paused = false;
    gameaction = ga_nothing;
    demosequence = (demosequence + 1) % 7;
    switch (demosequence)
    {
        case 0:
            pagetic = 210;
            gamestate = GS_DEMOSCREEN;
            pagename = DEH_String("TITLE");
            S_StartSong(mus_titl, false);
            break;
        case 1:
            pagetic = 140;
            gamestate = GS_DEMOSCREEN;
            pagename = DEH_String("TITLE");
            break;
        case 2:
            if (demo_internal)
            {
                G_DeferedPlayDemo(DEH_String("demo1"));
            }
            break;
        case 3:
            pagetic = 200;
            gamestate = GS_DEMOSCREEN;
            pagename = DEH_String("CREDIT");
            break;
        case 4:
            if (demo_internal)
            {
                G_DeferedPlayDemo(DEH_String("demo2"));
            }
            break;
        case 5:
            pagetic = 200;
            gamestate = GS_DEMOSCREEN;
            if (gamemode == shareware)
            {
                pagename = DEH_String("ORDER");
            }
            else
            {
                pagename = DEH_String("CREDIT");
            }
            break;
        case 6:
            if (demo_internal)
            {
                G_DeferedPlayDemo(DEH_String("demo3"));
            }
            break;
    }
}


/*
=================
=
= D_StartTitle
=
=================
*/

void D_StartTitle(void)
{
    gameaction = ga_nothing;
    demosequence = -1;
    D_AdvanceDemo();
}

// -----------------------------------------------------------------------------
// D_SetSavegameDirectory
//  [PN] Organize save files: with "organize_savefiles" on, savegames are
//  stored in a savegames subfolder named after the WAD the maps load from.
//  Re-callable so a menu toggle can reapply the setting at runtime.
// -----------------------------------------------------------------------------

void D_SetSavegameDirectory (void)
{
    char *newdir = M_GetSaveGameDir("heretic.wad");

    if (organize_savefiles)
    {
        char *subdir = M_AppendSubdir(newdir, W_MapsSourceWADName());

        if (subdir != NULL)
        {
            free(newdir);
            newdir = subdir;
        }
    }

    free(savegamedir);
    savegamedir = newdir;
}

// -----------------------------------------------------------------------------
// D_SetScreenshotDirectory
//  [PN] Organize screenshots: reapplies the screenshots
//  directory with the current "organize_screenshots" state.
// -----------------------------------------------------------------------------

void D_SetScreenshotDirectory (void)
{
    M_SetScreenshotDir(W_MapsSourceWADName());
}


/*
==============
=
= D_CheckRecordFrom
=
= -recordfrom <savegame num> <demoname>
==============
*/

static void D_CheckRecordFrom(void)
{
    int p;
    char *filename;

    //!
    // @vanilla
    // @category demo
    // @arg <savenum> <demofile>
    //
    // Record a demo, loading from the given filename. Equivalent
    // to -loadgame <savenum> -record <demofile>.

    p = M_CheckParmWithArgs("-recordfrom", 2);
    if (!p)
        return;

    filename = SV_Filename(myargv[p + 1][0] - '0');
    G_LoadGame(filename);
    G_DoLoadGame();             // load the gameskill etc info from savegame

    G_RecordDemo(gameskill, 1, gameepisode, gamemap, myargv[p + 2]);
    D_DoomLoop();               // never returns
    free(filename);
}

/*
===============
=
= D_AddFile
=
===============
*/

// MAPDIR should be defined as the directory that holds development maps
// for the -wart # # command

#define MAPDIR "\\data\\"

#define SHAREWAREWADNAME "heretic1.wad"

char *iwadfile;


static void wadprintf(void)
{
    if (debugmode)
    {
        return;
    }
}

static boolean D_AddFile(char *file)
{
    const wad_file_t *handle;

    printf("  adding %s\n", file);

    handle = W_AddFile(file);

    return handle != NULL;
}

//==========================================================
//
//  Startup Thermo code
//
//==========================================================
#define MSG_Y       9
#define THERM_X     14
#define THERM_Y     14

int thermMax;
int thermCurrent;
char smsg[80];                  // status bar line

//
//  Heretic startup screen shit
//

static int startup_line = STARTUP_WINDOW_Y;

static void hprintf(const char *string)
{
    if (using_graphical_startup)
    {
        TXT_BGColor(TXT_COLOR_CYAN, 0);
        TXT_FGColor(TXT_COLOR_BRIGHT_WHITE);

        TXT_GotoXY(STARTUP_WINDOW_X, startup_line);
        ++startup_line;
        TXT_Puts(string);

        TXT_UpdateScreen();
    }

    // haleyjd: shouldn't be WATCOMC-only
    if (debugmode)
        puts(string);
}

static void drawstatus(void)
{
    int i;

    TXT_GotoXY(1, 24);
    TXT_BGColor(TXT_COLOR_BLUE, 0);
    TXT_FGColor(TXT_COLOR_BRIGHT_WHITE);

    for (i=0; smsg[i] != '\0'; ++i) 
    {
        TXT_PutChar(smsg[i]);
    }
}

static void status(const char *string)
{
    if (using_graphical_startup)
    {
        M_StringConcat(smsg, string, sizeof(smsg));
        drawstatus();
    }
}

// -----------------------------------------------------------------------------
// drawTXTStartup
//  [PN] Simplified thermo drawing routine.
//  The progress bar now fills up to 51 characters
//  independently, without relying on thermCurrent/thermMax.
//  This guarantees a smooth full draw on every startup.
// -----------------------------------------------------------------------------

static void drawTXTStartup(void)
{
    if (!using_graphical_startup)
    {
        return;
    }

    for (int progress = 1; progress <= 51; progress++)
    {
        if (progress == 5)
            hprintf(DEH_String("Loading graphics"));
        if (progress == 35)
            hprintf(DEH_String("Init game engine."));
        if (progress == 40)
            hprintf(DEH_String("Checking network game status."));

        TXT_GotoXY(THERM_X, THERM_Y);

        TXT_FGColor(TXT_COLOR_BRIGHT_GREEN);
        TXT_BGColor(TXT_COLOR_GREEN, 0);

        for (int i = 0; i < progress; i++)
        {
            TXT_PutChar(0xdb);
        }

        TXT_UpdateScreen();

        // [JN] Эмуляция «медленной» загрузки.
        if (vid_graphical_startup == 2)
        {
            I_Sleep(50);
        }
    }
}

static void initStartup(void)
{
    byte *textScreen;
    const byte *loading;

    if (!vid_graphical_startup || debugmode || testcontrols)
    {
        using_graphical_startup = false;
        return;
    }

    // [PN] Use the main game window/renderer for startup textscreen (ENDOOM-style).
    TXT_PreInit((SDL_Window *) I_GetSDLWindow(), (SDL_Renderer *) I_GetSDLRenderer());

    if (!TXT_Init())
    {
        using_graphical_startup = false;
        return;
    }

    I_InitWindowTitle();
    I_InitWindowIcon();

    // Blit main screen
    textScreen = TXT_GetScreenData();
    loading = W_CacheLumpName(DEH_String("LOADING"), PU_CACHE);
    memcpy(textScreen, loading, 4000);

    // Print version string

    TXT_BGColor(TXT_COLOR_RED, 0);
    TXT_FGColor(TXT_COLOR_YELLOW);
    TXT_GotoXY(46, 2);
    TXT_Puts(HERETIC_VERSION_TEXT);

    TXT_UpdateScreen();

    using_graphical_startup = true;
}

static void finishStartup(void)
{
    if (using_graphical_startup)
    {
        TXT_Shutdown();
    }
}

char tmsg[300];
void tprintf(const char *msg, int initflag)
{
    printf("%s", msg);
}

// haleyjd: moved up, removed WATCOMC code
static void CleanExit(void)
{
    DEH_printf("Exited from HERETIC.\n");
    exit(1);
}

void CheckAbortStartup(void)
{
    // haleyjd: removed WATCOMC
    // haleyjd FIXME: this should actually work in text mode too, but how to
    // get input before SDL video init?
    if(using_graphical_startup)
    {
        if(TXT_GetChar() == 27)
            CleanExit();
    }
}

//
// Add configuration file variable bindings.
//

static void D_BindVariables(void)
{
    int i;

    I_BindInputVariables();
    I_BindVideoVariables();
    I_BindJoystickVariables();
    I_BindSoundVariables();

    M_BindControls();
    M_BindHereticControls();
    M_BindChatControls(MAXPLAYERS);

    key_multi_msgplayer[0] = CT_KEY_GREEN;
    key_multi_msgplayer[1] = CT_KEY_YELLOW;
    key_multi_msgplayer[2] = CT_KEY_RED;
    key_multi_msgplayer[3] = CT_KEY_BLUE;

    NET_BindVariables();

    // [JN] Game-dependent variables:
    M_BindIntVariableKeybind("key_message_refresh", &key_message_refresh_hr, "key_message_refresh2", &key_message_refresh_hr2);
    M_BindIntVariable("sfx_volume",             &snd_MaxVolume);
    M_BindIntVariable("music_volume",           &snd_MusicVolume);
    //M_BindIntVariable("graphical_startup",      &graphical_startup);

    M_BindStringVariable("savegames_path",      &SavePathConfig);
    M_BindStringVariable("screenshots_path",    &ShotPathConfig);
    M_BindIntVariable("organize_screenshots",   &organize_screenshots);
    M_BindIntVariable("organize_savefiles",     &organize_savefiles);

    // Multiplayer chat macros

    for (i=0; i<10; ++i)
    {
        char buf[12];

        M_snprintf(buf, sizeof(buf), "chatmacro%i", i);
        M_BindStringVariable(buf, &chat_macros[i]);
    }

	// [JN] Bind ID-specific config variables.
	ID_BindVariables(heretic);
}

// 
// Called at exit to display the ENDOOM screen (ENDTEXT in Heretic)
//

static void D_Endoom(void)
{
    byte *endoom_data;
    const char *endoom_name;

    // Disable ENDOOM?

    if (!vid_endoom || testcontrols || !main_loop_started)
    {
        return;
    }

    // [JN] Extended to show for "PWAD only".
    endoom_name = DEH_String("ENDTEXT");
    endoom_data = W_CacheLumpName(endoom_name, PU_STATIC);
    
    if (vid_endoom == 1
    || (vid_endoom == 2 && !W_IsIWADLump(lumpinfo[W_GetNumForName(endoom_name)])))
    {
        I_Endoom(endoom_data);
    }
}

static const char *const loadparms[] = {"-file", "-merge", NULL}; // [crispy]

//---------------------------------------------------------------------------
//
// PROC D_DoomMain
//
//---------------------------------------------------------------------------

void D_DoomMain(void)
{
    GameMission_t gamemission;
    int p;
    char file[256];
    char demolumpname[9];

#ifdef _WIN32
    // [JN] Print colorized title.
    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), BACKGROUND_GREEN
                           | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE
                           | FOREGROUND_INTENSITY);

    for (p = 0 ; p < 26 ; p++) printf(" ");
    printf(PACKAGE_FULLNAME_HERETIC);
    for (p = 0 ; p < 37 ; p++) printf(" ");
    printf("\n");

    // [JN] Fallback to standard console colos.
    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), 
                            FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
#else
    I_PrintBanner(PACKAGE_FULLNAME_HERETIC);
#endif

    DEH_printf("Z_Init: Init zone memory allocation daemon.\n");
    Z_Init();

    I_AtExit(I_ShutdownGraphics, true);
    i_error_title = PACKAGE_FULLNAME_HERETIC;

    I_AtExit(D_Endoom, false);

    //!
    // @category game
    // @vanilla
    //
    // Disable monsters.
    //

    nomonsters = M_ParmExists("-nomonsters");

    fastparm = M_ParmExists("-fast");

    //!
    // @category game
    // @vanilla
    //
    // Monsters respawn after being killed.
    //

    respawnparm = M_ParmExists("-respawn");

    //!
    // @vanilla
    //
    // Take screenshots when F1 is pressed.
    //

    ravpic = M_ParmExists("-ravpic");

    debugmode = M_ParmExists("-debug");
    startepisode = 1;
    startmap = 1;
    autostart = false;

//
// get skill / episode / map from parms
//

    //!
    // @vanilla
    // @category net
    //
    // Start a deathmatch game.
    //

    if (M_ParmExists("-deathmatch"))
    {
        deathmatch = true;
    }

    //!
    // @category game
    // @arg <n>
    // @vanilla
    //
    // Start playing on episode n (1-4)
    //

    p = M_CheckParmWithArgs("-episode", 1);
    if (p)
    {
        startepisode = myargv[p + 1][0] - '0';
        startmap = 1;
        autostart = true;
    }

    //!
    // @category game
    // @arg <x> <y>
    // @vanilla
    //
    // Start a game immediately, warping to level ExMy.
    //

    p = M_CheckParmWithArgs("-warp", 1);
    if (p)
    {
        startepisode = myargv[p + 1][0] - '0';
        // [crispy] only if second argument is not another option
        if (p + 2 < myargc && myargv[p+2][0] != '-')
        {
            startmap = myargv[p + 2][0] - '0';
        }
        else
        {
            // [crispy] allow second digit without space in between for Heretic
            startmap = myargv[p + 1][1] - '0';
        }
        autostart = true;

        // [crispy] if used with -playdemo, fast-forward demo up to the desired map
        demowarp = startmap;
    }

//
// init subsystems
//

    // Check for -CDROM

    cdrom = false;

#ifdef _WIN32

    //!
    // @category obscure
    // @platform windows
    // @vanilla
    //
    // Save configuration data and savegames in c:\heretic.cd,
    // allowing play from CD.
    //

    if (M_CheckParm("-cdrom"))
    {
        cdrom = true;
    }
#endif

    if (cdrom)
    {
        M_SetConfigDir(DEH_String("c:\\heretic.cd"));
    }
    else
    {
        M_SetConfigDir(NULL);
    }

    // Load defaults before initing other systems
    DEH_printf("M_LoadDefaults: Load system defaults.\n");
    M_SetConfigFilenames(PROGRAM_PREFIX "heretic.ini");
    D_BindVariables();
    M_LoadDefaults();

    // [JN] Initialize random LUTs.
    M_InitRandom(heretic);

    I_AtExit(M_SaveDefaults, true); // [crispy] always save configuration at exit

    // [JN] Use chosen default skill level.
    startskill = gp_default_skill;

    //!
    // @category game
    // @arg <skill>
    // @vanilla
    //
    // Set the game skill, 1-5 (1: easiest, 5: hardest).  A skill of
    // 0 disables all monsters.
    //

    p = M_CheckParmWithArgs("-skill", 1);
    if (p)
    {
        startskill = myargv[p + 1][0] - '1';
        autostart = true;
    }

    // [PN] Show startup launcher.
    if (show_startup_launcher && !D_MaybeShowIWADLauncher(IWAD_MASK_HERETIC))
    {
        I_Quit();
    }

    DEH_printf("W_Init: Init WADfiles.\n");

    iwadfile = D_FindIWAD(IWAD_MASK_HERETIC, &gamemission);

    if (iwadfile == NULL)
    {
        I_Error("Game mode indeterminate. No IWAD was found. Try specifying\n"
                "one with the '-iwad' command line parameter.");
    }

    D_AddFile(iwadfile);
    W_CheckCorrectIWAD(heretic);

    //!
    // @category mod
    //
    // Disable auto-loading of .wad files.
    //
    if (!M_ParmExists("-noautoload") && gamemode != shareware
    && autoload_wad)  // [JN] Allow autoload per both IWAD and PWAD.
    {
        // [JN] Autoload remastered soundtracks if found in IWAD folders.
        D_AddFile(D_TryFindWADByName("heretic_mus_remix.wad"));
        D_AddFile(D_TryFindWADByName("heretic_mus_orig.wad"));

        char *autoload_dir;
        autoload_dir = M_GetAutoloadDir("heretic.wad");
        if (autoload_dir != NULL)
        {
            DEH_AutoLoadPatches(autoload_dir);
            W_AutoLoadWADs(autoload_dir);
            free(autoload_dir);
        }
    }

    // Load dehacked patches specified on the command line.
    DEH_ParseCommandLine();

    // Load PWAD files.
    W_ParseCommandLine();

    // [crispy] add wad files from autoload PWAD directories

    if (!M_ParmExists("-noautoload") && gamemode != shareware
    && autoload_wad == 2)  // [JN] Allow autoload per PWAD only.
    {
        int i;

        for (i = 0; loadparms[i]; i++)
        {
            int prm;
            prm = M_CheckParmWithArgs(loadparms[i], 1);
            if (prm)
            {
                while (++prm != myargc && myargv[prm][0] != '-')
                {
                    char *autoload_dir;
                    if ((autoload_dir = M_GetAutoloadDir(M_BaseName(myargv[prm]))))
                    {
                        W_AutoLoadWADs(autoload_dir);
                        free(autoload_dir);
                    }
                }
            }
        }
    }

    if (W_CheckNumForName("HEHACKED") != -1)
    {
        DEH_LoadLumpByName("HEHACKED", true, true);
    }

    //!
    // @arg <demo>
    // @category demo
    // @vanilla
    //
    // Play back the demo named demo.lmp.
    //

    p = M_CheckParmWithArgs("-playdemo", 1);
    if (!p)
    {
        //!
        // @arg <demo>
        // @category demo
        // @vanilla
        //
        // Play back the demo named demo.lmp, determining the framerate
        // of the screen.
        //

        p = M_CheckParmWithArgs("-timedemo", 1);
    }

    if (p)
    {
        char *uc_filename = strdup(myargv[p + 1]);
        M_ForceUppercase(uc_filename);

        // In Vanilla, the filename must be specified without .lmp,
        // but make that optional.
        if (M_StringEndsWith(uc_filename, ".LMP"))
        {
            M_StringCopy(file, myargv[p + 1], sizeof(file));
        }
        else
        {
            DEH_snprintf(file, sizeof(file), "%s.lmp", myargv[p + 1]);
        }

        free(uc_filename);

        if (D_AddFile(file))
        {
            M_StringCopy(demolumpname, lumpinfo[numlumps - 1]->name,
                         sizeof(demolumpname));
        }
        else
        {
            // The file failed to load, but copy the original arg as a
            // demo name to make tricks like -playdemo demo1 possible.
            M_StringCopy(demolumpname, myargv[p + 1], sizeof(demolumpname));
        }

        printf("Playing demo %s.\n", file);
    }

    // [JN] Check for enhanced maps (heretic_ex.wad)
    {
        heretic_ex = ((W_CheckMultipleLumps("WADINFO") > 1) &&
                      (W_CheckMultipleLumps("E1M1") > 1) &&
                      (W_CheckMultipleLumps("E2M1") > 1) &&
                      (W_CheckMultipleLumps("E3M1") > 1) &&
                      (W_CheckMultipleLumps("E4M1") > 1) &&
                      (W_CheckMultipleLumps("E5M1") > 1) &&
                      (W_CheckMultipleLumps("E6M1") > 1));
    }

    // [JN] Check for remastered soundtracks (heretic_mus_orig.wad and
    // heretic_mus_remix.wad), make sure it contains necessary music lumps.
    {
        remaster_ost_r = (W_CheckNumForName("H_OPEN") != -1) &&
                         (W_CheckNumForName("H_INTER") != -1);

        remaster_ost_o = (W_CheckNumForName("O_OPEN") != -1) &&
                         (W_CheckNumForName("O_INTER") != -1);        
    }

    // Generate the WAD hash table.  Speed things up a bit.
    W_GenerateHashTable();

    // [crispy] process .deh files from PWADs autoload directories

    if (!M_ParmExists("-noautoload") && gamemode != shareware
    && autoload_hhe == 2)  // [JN] Allow autoload per PWAD only.
    {
        int i;

        for (i = 0; loadparms[i]; i++)
        {
            int prm;
            prm = M_CheckParmWithArgs(loadparms[i], 1);
            if (prm)
            {
                while (++prm != myargc && myargv[prm][0] != '-')
                {
                    char *autoload_dir;
                    if ((autoload_dir = M_GetAutoloadDir(M_BaseName(myargv[prm]))))
                    {
                        DEH_AutoLoadPatches(autoload_dir);
                        free(autoload_dir);
                    }
                }
            }
        }
    }

    //!
    // @category demo
    //
    // Record or playback a demo, automatically quitting
    // after either level exit or player respawn.
    //

    demoextend = (!M_ParmExists("-nodemoextend"));
    //[crispy] make demoextend the default

    if (W_CheckNumForName(DEH_String("E2M1")) == -1)
    {
        gamemode = shareware;
        gamedescription = "Heretic (shareware)";
    }
    else if (W_CheckNumForName("EXTENDED") != -1)
    {
        // Presence of the EXTENDED lump indicates the retail version

        gamemode = retail;
        gamedescription = "Heretic: Shadow of the Serpent Riders";
    }
    else
    {
        gamemode = registered;
        gamedescription = "Heretic (registered)";
    }

    I_SetWindowTitle(gamedescription);

    // [PN] Set the default directory where savegames are saved.
    D_SetSavegameDirectory();

    // [PN] Set the default directory where screenshots are saved.
    D_SetScreenshotDirectory();

    I_PrintStartupBanner(gamedescription);

    if (M_ParmExists("-testcontrols"))
    {
        startepisode = 1;
        startmap = 1;
        autostart = true;
        testcontrols = true;
    }

    I_InitTimer();
    I_InitSound(heretic);
    I_InitMusic();

    tprintf("NET_Init: Init network subsystem.\n", 1);
    NET_Init ();

    D_ConnectNetGame();

    // [PN] Initialize main game window before startup textscreen so startup
    // can draw in the same SDL window and avoid focus flicker.
    I_GraphicsCheckCommandLine();
    I_SetGrabMouseCallback(D_GrabMouseCallback);
    I_RegisterWindowIcon(heretic_data, heretic_w, heretic_h);
    // [PN] Doom-style async upload: the engine calls I_BeginFrame() each frame.
    I_EnableAsyncUpload();
    I_InitGraphics();

    // haleyjd: removed WATCOMC
    initStartup();

    //
    //  Build status bar line!
    //
    smsg[0] = 0;
    if (deathmatch)
        status(DEH_String("DeathMatch..."));
    if (nomonsters)
        status(DEH_String("No Monsters..."));
    if (respawnparm)
        status(DEH_String("Respawning..."));
    if (autostart)
    {
        char temp[64];
        DEH_snprintf(temp, sizeof(temp),
                     "Warp to Episode %d, Map %d, Skill %d ",
                     startepisode, startmap, startskill + 1);
        status(temp);
    }
    wadprintf();                // print the added wadfiles

    // [PN] Once status lines colleted from above, draw text startup.
    drawTXTStartup();

    tprintf(DEH_String("MN_Init: Init menu system.\n"), 1);
    MN_Init();

    CT_Init();

    tprintf(DEH_String("R_Init: Init Heretic refresh daemon - ["), 1);
    R_Init();
    tprintf("\n", 0);

    tprintf(DEH_String("P_Init: Init Playloop state.\n"), 1);
    P_Init();

    tprintf(DEH_String("I_Init: Setting up machine state.\n"), 1);
    I_CheckIsScreensaver();
    I_InitJoystick();

    tprintf(DEH_String("S_Init: Setting up sound.\n"), 1);
    S_Init();
    S_Start();

    tprintf(DEH_String("D_CheckNetGame: Checking network game status.\n"), 1);
    D_CheckNetGame();

    // haleyjd: removed WATCOMC

    tprintf(DEH_String("SB_Init: Loading patches.\n"), 1);
    SB_Init();

    tprintf(DEH_String("AM_Init: Loading automap data.\n"), 1);
    AM_Init();

//
// start the appropriate game based on params
//

    //!
    // @category game
    //
    // Start single player game with items spawns as in cooperative netgame.
    //

    p = M_ParmExists("-coop_spawns");
    if (p)
    {
        coop_spawns = true;
    }

    D_CheckRecordFrom();

    //!
    // @arg <x>
    // @category demo
    // @vanilla
    //
    // Record a demo named x.lmp.
    //

    p = M_CheckParmWithArgs("-record", 1);
    if (p)
    {
        G_RecordDemo(startskill, 1, startepisode, startmap, myargv[p + 1]);
        D_DoomLoop();           // Never returns
    }

    p = M_CheckParmWithArgs("-playdemo", 1);
    if (p)
    {
        singledemo = true;      // Quit after one demo
        G_DeferedPlayDemo(demolumpname);
        D_DoomLoop();           // Never returns
    }

    // [crispy] we don't play a demo, so don't skip maps
    demowarp = 0;

    p = M_CheckParmWithArgs("-timedemo", 1);
    if (p)
    {
        G_TimeDemo(demolumpname);
        D_DoomLoop();           // Never returns
    }

    // [JN] Check for Automatic SR50 option.
    G_SetSideMove();

    //!
    // @category game
    // @arg <s>
    // @vanilla
    //
    // Load the game in savegame slot s.
    //

    p = M_CheckParmWithArgs("-loadgame", 1);
    if (p && p < myargc - 1)
    {
        char *filename;

	filename = SV_Filename(myargv[p + 1][0] - '0');
        G_LoadGame(filename);
	free(filename);
    }

    // Check valid episode and map
    if (autostart || netgame)
    {
        if (!D_ValidEpisodeMap(heretic, gamemode, startepisode, startmap))
        {
            startepisode = 1;
            startmap = 1;
        }
    }

    if (gameaction != ga_loadgame)
    {
        if (autostart || netgame)
        {
            G_InitNew(startskill, startepisode, startmap);
        }
        else
        {
            D_StartTitle();
        }
    }

    finishStartup();

    D_DoomLoop();               // Never returns
}
