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
// DESCRIPTION:
//    Configuration file interface.
//


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <assert.h>
#include <locale.h>

#include "SDL_filesystem.h"

#include "config.h"

#include "doomtype.h"
#include "doomkeys.h"
#include "d_iwad.h"
#include "i_system.h"
#include "m_argv.h"
#include "m_config.h"
#include "m_misc.h"

#include "z_zone.h"

//
// DEFAULTS
//

// Location where all configuration data is stored - 
// default.cfg, savegames, etc.

const char *configdir;

static char *autoload_path = "";

// Default filenames for configuration files.

static const char *default_main_config;

// [JN] "savegames_path" config file variable.

char *SavePathConfig = "";

// [PN] Keep savegames in per-WAD subfolders.

int organize_savefiles = 0;

// [JN] Location where screenshots are saved.

char *screenshotdir;

// [JN] "screenshots_path" config file variable.

char *ShotPathConfig = "";

// [PN] Keep screenshots in per-WAD subfolders.

int organize_screenshots = 0;

typedef enum 
{
    DEFAULT_INT,
    DEFAULT_INT_HEX,
    DEFAULT_STRING,
    DEFAULT_FLOAT,
    DEFAULT_KEY,
    DEFAULT_COMMENT,   // [PN] synthetic entry: emits a comment line on save
} default_type_t;

typedef struct
{
    // Name of the variable
    const char *name;

    // Pointer to the location in memory of the variable
    union {
        int *i;
        char **s;
        float *f;
    } location;

    // Type of the variable
    default_type_t type;

    // If this is a key value, the original integer scancode we read from
    // the config file before translating it to the internal key value.
    // If zero, we didn't read this value from a config file.
    int untranslated;

    // The value we translated the scancode into when we read the 
    // config file on startup.  If the variable value is different from
    // this, it has been changed and needs to be converted; otherwise,
    // use the 'untranslated' value.
    int original_translated;

    // If true, this config variable has been bound to a variable
    // and is being used.
    boolean bound;
} default_t;

typedef struct
{
    default_t *defaults;
    int numdefaults;
    const char *filename;
} default_collection_t;

#define CONFIG_VARIABLE_GENERIC(name, type) \
    { #name, {NULL}, type, 0, 0, false }

#define CONFIG_VARIABLE_KEY(name) \
    CONFIG_VARIABLE_GENERIC(name, DEFAULT_KEY)
#define CONFIG_VARIABLE_INT(name) \
    CONFIG_VARIABLE_GENERIC(name, DEFAULT_INT)
#define CONFIG_VARIABLE_INT_HEX(name) \
    CONFIG_VARIABLE_GENERIC(name, DEFAULT_INT_HEX)
#define CONFIG_VARIABLE_FLOAT(name) \
    CONFIG_VARIABLE_GENERIC(name, DEFAULT_FLOAT)
#define CONFIG_VARIABLE_STRING(name) \
    CONFIG_VARIABLE_GENERIC(name, DEFAULT_STRING)
// [PN] Emits a comment (or blank line) to the config file when saving.
// Use: CONFIG_VARIABLE_COMMENT("Section title") or CONFIG_VARIABLE_COMMENT("")
#define CONFIG_VARIABLE_COMMENT(text) \
    { (text), {NULL}, DEFAULT_COMMENT, 0, 0, true }
// [JN] Consolidated shortcut-macros for normal and alt binding.
#define CONFIG_VARIABLE_KEYBIND(name1, name2) \
    CONFIG_VARIABLE_GENERIC(name1, DEFAULT_KEY), \
    CONFIG_VARIABLE_GENERIC(name2, DEFAULT_KEY)
// [PN] Consolidated shortcut-macros for normal and alt mouse binding.
#define CONFIG_VARIABLE_MOUSEBIND(name1, name2) \
    CONFIG_VARIABLE_GENERIC(name1, DEFAULT_INT), \
    CONFIG_VARIABLE_GENERIC(name2, DEFAULT_INT)


//! @begin_config_file default

static default_t	doom_defaults_list[] =
{
    //
    // Autoload
    //

    CONFIG_VARIABLE_COMMENT("Files and folders"),
    CONFIG_VARIABLE_COMMENT(" Paths may be absolute (e.g. \"C:\\Games\\Inter-Doom\\autoload\")"),
    CONFIG_VARIABLE_COMMENT(" or relative to the game folder (e.g. \".\\autoload\")."),
    CONFIG_VARIABLE_STRING(autoload_path),
    CONFIG_VARIABLE_STRING(music_pack_path),
    CONFIG_VARIABLE_STRING(screenshots_path),
    CONFIG_VARIABLE_STRING(savegames_path),
    CONFIG_VARIABLE_INT(organize_screenshots),
    CONFIG_VARIABLE_INT(organize_savefiles),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Autoload-related (Miscellaneous options)
    //

    CONFIG_VARIABLE_COMMENT("Autoload-related"),
    CONFIG_VARIABLE_INT(autoload_wad),
    CONFIG_VARIABLE_INT(autoload_deh),
    CONFIG_VARIABLE_INT(autoload_hhe),
    CONFIG_VARIABLE_INT(autoload_seh),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Startup launcher
    //

    CONFIG_VARIABLE_COMMENT("Startup launcher"),
    CONFIG_VARIABLE_INT(show_startup_launcher),
    CONFIG_VARIABLE_INT(launcher_position_x),
    CONFIG_VARIABLE_INT(launcher_position_y),
    CONFIG_VARIABLE_INT(launcher_width_x),
    CONFIG_VARIABLE_INT(launcher_width_y),
    CONFIG_VARIABLE_STRING(launcher_default_iwad),
    CONFIG_VARIABLE_STRING(launcher_command_line),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Screenshots
    //

    CONFIG_VARIABLE_COMMENT("Screenshots (\"png\" or \"jpg\")"),
    CONFIG_VARIABLE_STRING(screenshots_format),
    CONFIG_VARIABLE_INT(screenshots_png_compression),
    CONFIG_VARIABLE_INT(screenshots_jpg_quality),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Render
    //

    CONFIG_VARIABLE_COMMENT("Renderer"),
    CONFIG_VARIABLE_INT(vid_startup_delay),
    CONFIG_VARIABLE_INT(vid_resize_delay),
    CONFIG_VARIABLE_STRING(vid_video_driver),
#ifdef _WIN64
    CONFIG_VARIABLE_STRING(vid_screen_scaler_api),
#endif
    CONFIG_VARIABLE_INT(vid_fullscreen),
    CONFIG_VARIABLE_INT(vid_fullscreen_exclusive),
    CONFIG_VARIABLE_INT(vid_window_position_x),
    CONFIG_VARIABLE_INT(vid_window_position_y),
    CONFIG_VARIABLE_INT(vid_video_display),
    CONFIG_VARIABLE_INT(vid_aspect_ratio_correct),
    CONFIG_VARIABLE_INT(vid_integer_scaling),
    CONFIG_VARIABLE_INT(vid_vga_porch_flash),
    CONFIG_VARIABLE_INT(vid_window_width),
    CONFIG_VARIABLE_INT(vid_window_height),
    CONFIG_VARIABLE_INT(vid_fullscreen_width),
    CONFIG_VARIABLE_INT(vid_fullscreen_height),
    CONFIG_VARIABLE_INT(vid_window_title_short),
    CONFIG_VARIABLE_INT(vid_force_software_renderer),
    CONFIG_VARIABLE_INT(vid_max_scaling_buffer_pixels),
    CONFIG_VARIABLE_COMMENT(""),

    // Video options
    CONFIG_VARIABLE_COMMENT("Video options"),
    CONFIG_VARIABLE_INT(vid_truecolor),
    CONFIG_VARIABLE_INT(vid_resolution),
    CONFIG_VARIABLE_INT(vid_widescreen),
    CONFIG_VARIABLE_INT(vid_uncapped_fps),
    CONFIG_VARIABLE_INT(vid_fpslimit),
    CONFIG_VARIABLE_INT(vid_render_threads),
    CONFIG_VARIABLE_INT(vid_vsync),
    CONFIG_VARIABLE_INT(vid_showfps),
    CONFIG_VARIABLE_INT(vid_smooth_scaling),
    CONFIG_VARIABLE_INT(vid_screenwipe),
    CONFIG_VARIABLE_INT(vid_diskicon),
    CONFIG_VARIABLE_INT(vid_endoom),
    CONFIG_VARIABLE_INT(vid_graphical_startup),    
    CONFIG_VARIABLE_INT(vid_banners),
    CONFIG_VARIABLE_COMMENT(""),
    
    // Post-processing
    CONFIG_VARIABLE_COMMENT("Post-processing"),
    CONFIG_VARIABLE_INT(post_homshimmer),
    CONFIG_VARIABLE_INT(post_supersample),
    CONFIG_VARIABLE_INT(post_overglow),
    CONFIG_VARIABLE_INT(post_bloom),
    CONFIG_VARIABLE_INT(post_rgbdrift),
    CONFIG_VARIABLE_INT(post_vhsdist),
    CONFIG_VARIABLE_INT(post_vignette),
    CONFIG_VARIABLE_INT(post_filmgrain),
    CONFIG_VARIABLE_INT(post_motionblur),
    CONFIG_VARIABLE_INT(post_dofblur),
    CONFIG_VARIABLE_COMMENT(""),

    // Display options
    CONFIG_VARIABLE_COMMENT("Display options"),
    CONFIG_VARIABLE_INT(vid_gamma),
    CONFIG_VARIABLE_INT(vid_fov),
    CONFIG_VARIABLE_INT(vid_saturation),
    CONFIG_VARIABLE_FLOAT(vid_contrast),
    CONFIG_VARIABLE_FLOAT(vid_r_intensity),
    CONFIG_VARIABLE_FLOAT(vid_g_intensity),
    CONFIG_VARIABLE_FLOAT(vid_b_intensity),
    CONFIG_VARIABLE_INT(dp_screen_size),
    CONFIG_VARIABLE_INT(dp_detail_level),
    CONFIG_VARIABLE_INT(dp_menu_shading),
    CONFIG_VARIABLE_INT(dp_level_brightness),
    CONFIG_VARIABLE_COMMENT(""),

    // Messages
    CONFIG_VARIABLE_COMMENT("Messages"),
    CONFIG_VARIABLE_INT(msg_show),
    CONFIG_VARIABLE_INT(msg_alignment),
    CONFIG_VARIABLE_INT(msg_text_shadows),
    CONFIG_VARIABLE_INT(msg_fade),
    CONFIG_VARIABLE_INT(msg_local_time),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Sound and Music
    //

    CONFIG_VARIABLE_COMMENT("Sound and Music"),
    CONFIG_VARIABLE_INT(sfx_volume),
    CONFIG_VARIABLE_INT(music_volume),
    CONFIG_VARIABLE_INT(snd_sfxdevice),
    CONFIG_VARIABLE_INT(snd_musicdevice),
    CONFIG_VARIABLE_STRING(snd_musiccmd),
    CONFIG_VARIABLE_STRING(snd_dmxoption),
    CONFIG_VARIABLE_INT_HEX(opl_io_port),
    CONFIG_VARIABLE_INT(snd_monosfx),
    CONFIG_VARIABLE_INT(snd_pitchshift),
    CONFIG_VARIABLE_INT(snd_channels),
    CONFIG_VARIABLE_INT(snd_mute_inactive),
    CONFIG_VARIABLE_INT(snd_remaster_ost),
#ifdef HAVE_FLUIDSYNTH
    CONFIG_VARIABLE_INT(fsynth_chorus_active),
    CONFIG_VARIABLE_FLOAT(fsynth_chorus_depth),
    CONFIG_VARIABLE_FLOAT(fsynth_chorus_level),
    CONFIG_VARIABLE_INT(fsynth_chorus_nr),
    CONFIG_VARIABLE_FLOAT(fsynth_chorus_speed),
    CONFIG_VARIABLE_STRING(fsynth_midibankselect),
    CONFIG_VARIABLE_INT(fsynth_polyphony),
    CONFIG_VARIABLE_INT(fsynth_reverb_active),
    CONFIG_VARIABLE_FLOAT(fsynth_reverb_damp),
    CONFIG_VARIABLE_FLOAT(fsynth_reverb_level),
    CONFIG_VARIABLE_FLOAT(fsynth_reverb_roomsize),
    CONFIG_VARIABLE_FLOAT(fsynth_reverb_width),
    CONFIG_VARIABLE_FLOAT(fsynth_gain),
    CONFIG_VARIABLE_STRING(fsynth_sf_path),
#endif // HAVE_FLUIDSYNTH
    CONFIG_VARIABLE_STRING(timidity_cfg_path),
    CONFIG_VARIABLE_STRING(gus_patch_path),
    CONFIG_VARIABLE_INT(gus_ram_kb),
#ifdef _WIN32
    CONFIG_VARIABLE_STRING(winmm_midi_device),
    CONFIG_VARIABLE_INT(winmm_complevel),
    CONFIG_VARIABLE_INT(winmm_reset_type),
    CONFIG_VARIABLE_INT(winmm_reset_delay),
#endif
    CONFIG_VARIABLE_INT(use_libsamplerate),
    CONFIG_VARIABLE_FLOAT(libsamplerate_scale),
    CONFIG_VARIABLE_INT(snd_samplerate),
    CONFIG_VARIABLE_INT(snd_cachesize),
    CONFIG_VARIABLE_INT(snd_maxslicetime_ms),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Keyboard controls
    //

    // Movement
    CONFIG_VARIABLE_COMMENT("Keyboard controls"),
    CONFIG_VARIABLE_KEYBIND(key_up, key_up2),
    CONFIG_VARIABLE_KEYBIND(key_down, key_down2),
    CONFIG_VARIABLE_KEYBIND(key_left, key_left2),
    CONFIG_VARIABLE_KEYBIND(key_right, key_right2),
    CONFIG_VARIABLE_KEYBIND(key_strafeleft, key_strafeleft2),
    CONFIG_VARIABLE_KEYBIND(key_straferight, key_straferight2),
    CONFIG_VARIABLE_KEYBIND(key_speed, key_speed2),
    CONFIG_VARIABLE_KEYBIND(key_strafe, key_strafe2),
    CONFIG_VARIABLE_KEYBIND(key_jump, key_jump2), // Hexen
    CONFIG_VARIABLE_KEYBIND(key_180turn, key_180turn2),

    // Action
    CONFIG_VARIABLE_KEYBIND(key_fire, key_fire2),
    CONFIG_VARIABLE_KEYBIND(key_use, key_use2),

    // View
    CONFIG_VARIABLE_KEYBIND(key_lookup, key_lookup2),
    CONFIG_VARIABLE_KEYBIND(key_lookdown, key_lookdown2),
    CONFIG_VARIABLE_KEYBIND(key_lookcenter, key_lookcenter2),

    // Flying
    CONFIG_VARIABLE_KEYBIND(key_flyup, key_flyup2),
    CONFIG_VARIABLE_KEYBIND(key_flydown, key_flydown2),
    CONFIG_VARIABLE_KEYBIND(key_flycenter, key_flycenter2),

    // Inventory
    CONFIG_VARIABLE_KEYBIND(key_invleft, key_invleft2),
    CONFIG_VARIABLE_KEYBIND(key_invright, key_invright2),
    CONFIG_VARIABLE_KEYBIND(key_useartifact, key_useartifact2),

    // Advanced movement
    CONFIG_VARIABLE_INT(always_run),
    CONFIG_VARIABLE_KEYBIND(key_autorun, key_autorun2),
    CONFIG_VARIABLE_KEYBIND(key_mouse_look, key_mouse_look2),
    CONFIG_VARIABLE_KEYBIND(key_novert, key_novert2),
    
    // Special keys
    CONFIG_VARIABLE_KEYBIND(key_prevlevel, key_prevlevel2),
    CONFIG_VARIABLE_KEYBIND(key_reloadlevel, key_reloadlevel2),
    CONFIG_VARIABLE_KEYBIND(key_nextlevel, key_nextlevel2),
    CONFIG_VARIABLE_KEYBIND(key_demospeed, key_demospeed2),
    CONFIG_VARIABLE_KEYBIND(key_flip_levels, key_flip_levels2),
    CONFIG_VARIABLE_KEYBIND(key_widget_enable, key_widget_enable2),

    // Special modes
    CONFIG_VARIABLE_KEYBIND(key_spectator, key_spectator2), // RestlessRodent -- CRL
    CONFIG_VARIABLE_KEYBIND(key_freeze, key_freeze2),
    CONFIG_VARIABLE_KEYBIND(key_notarget, key_notarget2),
    CONFIG_VARIABLE_KEYBIND(key_buddha, key_buddha2),
    CONFIG_VARIABLE_KEYBIND(key_shorttics, key_shorttics2),
    CONFIG_VARIABLE_KEYBIND(key_speed_up, key_speed_up2),
    CONFIG_VARIABLE_KEYBIND(key_speed_down, key_speed_down2),
    CONFIG_VARIABLE_KEYBIND(key_speed_reset, key_speed_reset2),
    CONFIG_VARIABLE_KEYBIND(key_rewind, key_rewind2),

    // Weapons
    CONFIG_VARIABLE_KEYBIND(key_weapon1, key_weapon1_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon2, key_weapon2_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon3, key_weapon3_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon4, key_weapon4_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon5, key_weapon5_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon6, key_weapon6_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon7, key_weapon7_2),
    CONFIG_VARIABLE_KEYBIND(key_weapon8, key_weapon8_2),
    CONFIG_VARIABLE_KEYBIND(key_prevweapon, key_prevweapon2),
    CONFIG_VARIABLE_KEYBIND(key_nextweapon, key_nextweapon2),

    // Artifacts
    CONFIG_VARIABLE_KEYBIND(key_arti_quartz, key_arti_quartz2),
    CONFIG_VARIABLE_KEYBIND(key_arti_urn, key_arti_urn2),
    CONFIG_VARIABLE_KEYBIND(key_arti_bomb, key_arti_bomb2),
    CONFIG_VARIABLE_KEYBIND(key_arti_tome, key_arti_tome2),
    CONFIG_VARIABLE_KEYBIND(key_arti_ring, key_arti_ring2),
    CONFIG_VARIABLE_KEYBIND(key_arti_chaosdevice, key_arti_chaosdevice2),
    CONFIG_VARIABLE_KEYBIND(key_arti_shadowsphere, key_arti_shadowsphere2),
    CONFIG_VARIABLE_KEYBIND(key_arti_wings, key_arti_wings2),
    CONFIG_VARIABLE_KEYBIND(key_arti_torch, key_arti_torch2),
    CONFIG_VARIABLE_KEYBIND(key_arti_morph, key_arti_morph2),
    CONFIG_VARIABLE_KEYBIND(key_arti_health, key_arti_health2),
    CONFIG_VARIABLE_KEYBIND(key_arti_poisonbag, key_arti_poisonbag2),
    CONFIG_VARIABLE_KEYBIND(key_arti_blastradius, key_arti_blastradius2),
    CONFIG_VARIABLE_KEYBIND(key_arti_teleport, key_arti_teleport2),
    CONFIG_VARIABLE_KEYBIND(key_arti_teleportother, key_arti_teleportother2),
    CONFIG_VARIABLE_KEYBIND(key_arti_egg, key_arti_egg2),
    CONFIG_VARIABLE_KEYBIND(key_arti_invulnerability, key_arti_invulnerability2),
    CONFIG_VARIABLE_KEYBIND(key_arti_servant, key_arti_servant2),
    CONFIG_VARIABLE_KEYBIND(key_arti_bracers, key_arti_bracers2),
    CONFIG_VARIABLE_KEYBIND(key_arti_boots, key_arti_boots2),
    CONFIG_VARIABLE_KEYBIND(key_arti_krater, key_arti_krater2),
    CONFIG_VARIABLE_KEYBIND(key_arti_incant, key_arti_incant2),
    CONFIG_VARIABLE_KEYBIND(key_arti_all, key_arti_all2),

    // Automap
    CONFIG_VARIABLE_KEYBIND(key_map_toggle, key_map_toggle2),
    CONFIG_VARIABLE_KEYBIND(key_map_mini, key_map_mini2),
    CONFIG_VARIABLE_KEYBIND(key_map_zoomin, key_map_zoomin2),
    CONFIG_VARIABLE_KEYBIND(key_map_zoomout, key_map_zoomout2),
    CONFIG_VARIABLE_KEYBIND(key_map_maxzoom, key_map_maxzoom2),
    CONFIG_VARIABLE_KEYBIND(key_map_follow, key_map_follow2),
    CONFIG_VARIABLE_KEYBIND(key_map_rotate, key_map_rotate2),
    CONFIG_VARIABLE_KEYBIND(key_map_overlay, key_map_overlay2),
    CONFIG_VARIABLE_KEYBIND(key_map_mousepan, key_map_mousepan2),
    CONFIG_VARIABLE_KEYBIND(key_map_highlight, key_map_highlight2),
    CONFIG_VARIABLE_KEYBIND(key_map_grid, key_map_grid2),
    CONFIG_VARIABLE_KEYBIND(key_map_mark, key_map_mark2),
    CONFIG_VARIABLE_KEYBIND(key_map_clearmark, key_map_clearmark2),
    CONFIG_VARIABLE_KEY(key_map_north),
    CONFIG_VARIABLE_KEY(key_map_south),
    CONFIG_VARIABLE_KEY(key_map_east),
    CONFIG_VARIABLE_KEY(key_map_west),

    // Function keys
    CONFIG_VARIABLE_KEYBIND(key_menu_help, key_menu_help2),
    CONFIG_VARIABLE_KEYBIND(key_menu_save, key_menu_save2),
    CONFIG_VARIABLE_KEYBIND(key_menu_load, key_menu_load2),
    CONFIG_VARIABLE_KEYBIND(key_menu_volume, key_menu_volume2),
    CONFIG_VARIABLE_KEYBIND(key_menu_detail, key_menu_detail2),
    CONFIG_VARIABLE_KEYBIND(key_menu_qsave, key_menu_qsave2),
    CONFIG_VARIABLE_KEYBIND(key_menu_endgame, key_menu_endgame2),
    CONFIG_VARIABLE_KEYBIND(key_menu_messages, key_menu_messages2),
    CONFIG_VARIABLE_KEYBIND(key_menu_qload, key_menu_qload2),
    CONFIG_VARIABLE_KEYBIND(key_menu_quit, key_menu_quit2),
    CONFIG_VARIABLE_KEYBIND(key_menu_gammad, key_menu_gammad2),
    CONFIG_VARIABLE_KEYBIND(key_menu_gamma, key_menu_gamma2),
    CONFIG_VARIABLE_KEYBIND(key_spy, key_spy2),

    // Shortcut keys
    CONFIG_VARIABLE_KEYBIND(key_pause, key_pause2),
    CONFIG_VARIABLE_KEYBIND(key_menu_screenshot, key_menu_screenshot2),
    CONFIG_VARIABLE_KEYBIND(key_menu_cleanshot, key_menu_cleanshot2),
    CONFIG_VARIABLE_KEYBIND(key_message_refresh, key_message_refresh2),
    CONFIG_VARIABLE_KEYBIND(key_message_refresh_hr, key_message_refresh_hr2),
    CONFIG_VARIABLE_KEYBIND(key_demo_quit, key_demo_quit2),
    CONFIG_VARIABLE_KEYBIND(key_switch_ost, key_switch_ost2),

    // Multiplayer
    CONFIG_VARIABLE_KEYBIND(key_multi_msg, key_multi_msg2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer1, key_multi_msgplayer1_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer2, key_multi_msgplayer2_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer3, key_multi_msgplayer3_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer4, key_multi_msgplayer4_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer5, key_multi_msgplayer5_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer6, key_multi_msgplayer6_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer7, key_multi_msgplayer7_2),
    CONFIG_VARIABLE_KEYBIND(key_multi_msgplayer8, key_multi_msgplayer8_2),

    // Special menu keys, not available for rebinding
    CONFIG_VARIABLE_KEY(key_menu_activate),
    CONFIG_VARIABLE_KEY(key_menu_up),
    CONFIG_VARIABLE_KEY(key_menu_down),
    CONFIG_VARIABLE_KEY(key_menu_left),
    CONFIG_VARIABLE_KEY(key_menu_right),
    CONFIG_VARIABLE_KEY(key_menu_back),
    CONFIG_VARIABLE_KEY(key_menu_forward),
    CONFIG_VARIABLE_KEY(key_menu_confirm),
    CONFIG_VARIABLE_KEY(key_menu_abort),
    CONFIG_VARIABLE_KEY(key_menu_incscreen),
    CONFIG_VARIABLE_KEY(key_menu_decscreen),
    CONFIG_VARIABLE_KEY(key_menu_del),
    CONFIG_VARIABLE_INT(vanilla_keyboard_mapping),
    CONFIG_VARIABLE_COMMENT(""),

    CONFIG_VARIABLE_COMMENT("Multiplayer"),
    CONFIG_VARIABLE_STRING(player_name),
    CONFIG_VARIABLE_STRING(chatmacro0),
    CONFIG_VARIABLE_STRING(chatmacro1),
    CONFIG_VARIABLE_STRING(chatmacro2),
    CONFIG_VARIABLE_STRING(chatmacro3),
    CONFIG_VARIABLE_STRING(chatmacro4),
    CONFIG_VARIABLE_STRING(chatmacro5),
    CONFIG_VARIABLE_STRING(chatmacro6),
    CONFIG_VARIABLE_STRING(chatmacro7),
    CONFIG_VARIABLE_STRING(chatmacro8),
    CONFIG_VARIABLE_STRING(chatmacro9),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Mouse controls
    //

    CONFIG_VARIABLE_COMMENT("Mouse controls"),
    CONFIG_VARIABLE_INT(mouse_enable),
    CONFIG_VARIABLE_INT(mouse_grab),
    CONFIG_VARIABLE_INT(mouse_novert),
    CONFIG_VARIABLE_INT(mouse_y_invert),
    CONFIG_VARIABLE_INT(mouse_dclick_use),
    CONFIG_VARIABLE_INT(mouse_x_sensitivity),
    CONFIG_VARIABLE_INT(mouse_y_sensitivity),
    CONFIG_VARIABLE_INT(mouse_xy_acceleration),
    CONFIG_VARIABLE_INT(mouse_strafe_divisor),
    CONFIG_VARIABLE_INT(mouse_look),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_fire, mouseb_fire2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_forward, mouseb_forward2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_speed, mouseb_speed2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_strafe, mouseb_strafe2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_use, mouseb_use2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_strafeleft, mouseb_strafeleft2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_straferight, mouseb_straferight2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_backward, mouseb_backward2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_prevweapon, mouseb_prevweapon2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_nextweapon, mouseb_nextweapon2),

    // Heretic & Hexen: Inventory
    CONFIG_VARIABLE_MOUSEBIND(mouseb_invleft, mouseb_invleft2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_invright, mouseb_invright2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_useartifact, mouseb_useartifact2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_quartz, mouseb_arti_quartz2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_urn, mouseb_arti_urn2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_bomb, mouseb_arti_bomb2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_tome, mouseb_arti_tome2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_ring, mouseb_arti_ring2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_chaosdevice, mouseb_arti_chaosdevice2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_shadowsphere, mouseb_arti_shadowsphere2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_wings, mouseb_arti_wings2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_torch, mouseb_arti_torch2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_morph, mouseb_arti_morph2),

    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_health, mouseb_arti_health2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_poisonbag, mouseb_arti_poisonbag2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_blastradius, mouseb_arti_blastradius2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_teleport, mouseb_arti_teleport2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_teleportother, mouseb_arti_teleportother2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_egg, mouseb_arti_egg2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_invulnerability, mouseb_arti_invulnerability2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_servant, mouseb_arti_servant2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_bracers, mouseb_arti_bracers2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_boots, mouseb_arti_boots2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_krater, mouseb_arti_krater2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_incant, mouseb_arti_incant2),
    CONFIG_VARIABLE_MOUSEBIND(mouseb_arti_all, mouseb_arti_all2),

    // Hexen: Jump
    CONFIG_VARIABLE_MOUSEBIND(mouseb_jump, mouseb_jump2),    

    // Heretic & Hexen: permanent "noartiskip" mode
    CONFIG_VARIABLE_INT(ctrl_noartiskip),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Joystick controls
    //

    CONFIG_VARIABLE_COMMENT("Joystick controls"),
	CONFIG_VARIABLE_INT(gamepad_enable),
    CONFIG_VARIABLE_INT(gamepad_type),
    CONFIG_VARIABLE_STRING(joystick_guid),
    CONFIG_VARIABLE_INT(joystick_index),
    CONFIG_VARIABLE_INT(use_analog),
    CONFIG_VARIABLE_INT(joystick_x_axis),
    CONFIG_VARIABLE_INT(joystick_x_invert),
    CONFIG_VARIABLE_INT(joystick_turn_sensitivity),
    CONFIG_VARIABLE_INT(joystick_y_axis),
    CONFIG_VARIABLE_INT(joystick_y_invert),
    CONFIG_VARIABLE_INT(joystick_strafe_axis),
    CONFIG_VARIABLE_INT(joystick_strafe_invert),
    CONFIG_VARIABLE_INT(joystick_move_sensitivity),
    CONFIG_VARIABLE_INT(joystick_look_axis),
    CONFIG_VARIABLE_INT(joystick_look_invert),
    CONFIG_VARIABLE_INT(joystick_look_sensitivity),
    CONFIG_VARIABLE_INT(joystick_x_dead_zone),
    CONFIG_VARIABLE_INT(joystick_y_dead_zone),
    CONFIG_VARIABLE_INT(joystick_strafe_dead_zone),
    CONFIG_VARIABLE_INT(joystick_look_dead_zone),    
    CONFIG_VARIABLE_INT(joystick_physical_button0),
    CONFIG_VARIABLE_INT(joystick_physical_button1),
    CONFIG_VARIABLE_INT(joystick_physical_button2),
    CONFIG_VARIABLE_INT(joystick_physical_button3),
    CONFIG_VARIABLE_INT(joystick_physical_button4),
    CONFIG_VARIABLE_INT(joystick_physical_button5),
    CONFIG_VARIABLE_INT(joystick_physical_button6),
    CONFIG_VARIABLE_INT(joystick_physical_button7),
    CONFIG_VARIABLE_INT(joystick_physical_button8),
    CONFIG_VARIABLE_INT(joystick_physical_button9),
    CONFIG_VARIABLE_INT(joystick_physical_button10),
    CONFIG_VARIABLE_INT(joybtn_use),
    CONFIG_VARIABLE_INT(joybtn_strafe),
    CONFIG_VARIABLE_INT(joybtn_fire),
    CONFIG_VARIABLE_INT(joybtn_speed),
    CONFIG_VARIABLE_INT(joybtn_jump),
    CONFIG_VARIABLE_INT(joybtn_strafeleft),
    CONFIG_VARIABLE_INT(joybtn_straferight),
    CONFIG_VARIABLE_INT(joybtn_prevweapon),
    CONFIG_VARIABLE_INT(joybtn_nextweapon),
    CONFIG_VARIABLE_INT(joybtn_menu_activate),
    CONFIG_VARIABLE_INT(joybtn_toggle_automap),
    CONFIG_VARIABLE_INT(joybtn_useartifact),
    CONFIG_VARIABLE_INT(joybtn_invleft),
    CONFIG_VARIABLE_INT(joybtn_invright),
    CONFIG_VARIABLE_INT(joybtn_flyup),
    CONFIG_VARIABLE_INT(joybtn_flydown),
    CONFIG_VARIABLE_INT(joybtn_flycenter),
    CONFIG_VARIABLE_COMMENT(""),

    // Widgets
    CONFIG_VARIABLE_COMMENT("Widgets"),
    CONFIG_VARIABLE_INT(widget_enable),
    CONFIG_VARIABLE_INT(widget_font),
    CONFIG_VARIABLE_INT(widget_scheme),
    CONFIG_VARIABLE_INT(widget_location),
    CONFIG_VARIABLE_INT(widget_alignment),
    CONFIG_VARIABLE_INT(widget_kis),
    CONFIG_VARIABLE_INT(widget_kis_format),
    CONFIG_VARIABLE_INT(widget_kis_items),
    CONFIG_VARIABLE_INT(widget_time),
    CONFIG_VARIABLE_INT(widget_totaltime),
    CONFIG_VARIABLE_INT(widget_levelname),
    CONFIG_VARIABLE_INT(widget_coords),
    CONFIG_VARIABLE_INT(widget_speed),
    CONFIG_VARIABLE_INT(widget_render),
    CONFIG_VARIABLE_INT(widget_health),
    CONFIG_VARIABLE_COMMENT(""),

    // Automap
    CONFIG_VARIABLE_COMMENT("Automap"),
    CONFIG_VARIABLE_INT(automap_scheme),
    CONFIG_VARIABLE_INT(automap_smooth),
    CONFIG_VARIABLE_INT(automap_thick),
    CONFIG_VARIABLE_INT(automap_square),
    CONFIG_VARIABLE_INT(automap_textured_bg),
    CONFIG_VARIABLE_INT(automap_scroll_bg),
    CONFIG_VARIABLE_INT(automap_secrets),
    CONFIG_VARIABLE_INT(automap_blink),
    CONFIG_VARIABLE_INT(automap_rotate),
    CONFIG_VARIABLE_INT(automap_overlay),
    CONFIG_VARIABLE_INT(automap_shading),
    CONFIG_VARIABLE_INT(automap_mouse_pan),
    CONFIG_VARIABLE_INT(automap_mini),
    CONFIG_VARIABLE_INT(automap_mini_size),
    CONFIG_VARIABLE_INT(automap_mini_thick),
    CONFIG_VARIABLE_INT(automap_mini_shading),
    CONFIG_VARIABLE_INT(automap_mini_zoom),
    CONFIG_VARIABLE_COMMENT(""),

    //
    // Gameplay Features
    //

    // Visual
    CONFIG_VARIABLE_COMMENT("Gameplay Features"),
    CONFIG_VARIABLE_INT(vis_brightmaps),
    CONFIG_VARIABLE_INT(vis_translucency),
    CONFIG_VARIABLE_INT(vis_fake_contrast),
    CONFIG_VARIABLE_INT(vis_sprite_light),
    CONFIG_VARIABLE_INT(vis_sprite_shadows),
    CONFIG_VARIABLE_INT(vis_smooth_palette),
    CONFIG_VARIABLE_INT(vis_improved_fuzz),
    CONFIG_VARIABLE_INT(vis_colored_blood),
    CONFIG_VARIABLE_INT(vis_swirling_liquids),
    CONFIG_VARIABLE_INT(vis_invul_sky),
    CONFIG_VARIABLE_INT(vis_linear_sky),
    CONFIG_VARIABLE_INT(vis_flip_corpses),

    // Crosshair
    CONFIG_VARIABLE_INT(xhair_draw),
    CONFIG_VARIABLE_INT(xhair_color),

    // Status Bar
    CONFIG_VARIABLE_INT(st_fullscreen_layout),
    CONFIG_VARIABLE_INT(st_colored_stbar),
    CONFIG_VARIABLE_INT(st_negative_health),
    CONFIG_VARIABLE_INT(st_blinking_keys),
    CONFIG_VARIABLE_INT(st_ammo_widget),
    CONFIG_VARIABLE_INT(st_ammo_widget_translucent),
    CONFIG_VARIABLE_INT(st_ammo_widget_colors),
    CONFIG_VARIABLE_INT(st_weapon_widget),
    CONFIG_VARIABLE_INT(st_armor_icon),
    CONFIG_VARIABLE_INT(st_armor_value),

    // Audible
    CONFIG_VARIABLE_INT(aud_z_axis_sfx),
    CONFIG_VARIABLE_INT(aud_full_sounds),
    CONFIG_VARIABLE_INT(aud_crushed_corpse),
    CONFIG_VARIABLE_INT(aud_exit_sounds),

    // Physical
    CONFIG_VARIABLE_INT(phys_torque),
    CONFIG_VARIABLE_INT(phys_ssg_tear_monsters),
    CONFIG_VARIABLE_INT(phys_toss_drop),
    CONFIG_VARIABLE_INT(phys_floating_powerups),
    CONFIG_VARIABLE_INT(phys_weapon_alignment),
    CONFIG_VARIABLE_INT(phys_breathing),

    // Gameplay
    CONFIG_VARIABLE_INT(gp_default_class),
    CONFIG_VARIABLE_INT(gp_default_skill),
    CONFIG_VARIABLE_INT(gp_revealed_secrets),
    CONFIG_VARIABLE_STRING(gp_revealed_secrets_msg),
    CONFIG_VARIABLE_INT(gp_flip_levels),
    CONFIG_VARIABLE_INT(gp_death_use_action),

    // Demos
    CONFIG_VARIABLE_INT(demo_timer),
    CONFIG_VARIABLE_INT(demo_timerdir),
    CONFIG_VARIABLE_INT(demo_bar),
    CONFIG_VARIABLE_INT(demo_internal),

    // Compatibility-breaking
    CONFIG_VARIABLE_INT(compat_pistol_start),
    CONFIG_VARIABLE_INT(compat_blockmap_fix),
    CONFIG_VARIABLE_INT(compat_vertical_aiming),
    CONFIG_VARIABLE_INT(compat_auto_sr50),
    CONFIG_VARIABLE_INT(compat_intercepts),

    CONFIG_VARIABLE_INT(a11y_invul),
    CONFIG_VARIABLE_INT(a11y_pal_flash),
    CONFIG_VARIABLE_INT(a11y_move_bob),
    CONFIG_VARIABLE_INT(a11y_weapon_bob),
    CONFIG_VARIABLE_INT(a11y_quake_intensity),
    CONFIG_VARIABLE_INT(a11y_colorblind),
    CONFIG_VARIABLE_INT(menu_highlight),
    CONFIG_VARIABLE_INT(menu_esc_key),
    CONFIG_VARIABLE_INT(menu_cap_fps),

    // Game modes
    CONFIG_VARIABLE_INT(game_speed),
    CONFIG_VARIABLE_INT(rewind_enable),
    CONFIG_VARIABLE_INT(rewind_interval),
    CONFIG_VARIABLE_INT(rewind_depth),
    CONFIG_VARIABLE_INT(rewind_timeout),
};

static default_collection_t doom_defaults =
{
    doom_defaults_list,
    arrlen(doom_defaults_list),
    NULL,
};

// Search a collection for a variable

static default_t *SearchCollection(default_collection_t *collection, const char *name)
{
    int i;

    for (i=0; i<collection->numdefaults; ++i) 
    {
        if (!strcmp(name, collection->defaults[i].name))
        {
            return &collection->defaults[i];
        }
    }

    return NULL;
}

// Mapping from DOS keyboard scan code to internal key code (as defined
// in doomkey.h). I think I (fraggle) reused this from somewhere else
// but I can't find where. Anyway, notes:
//  * KEY_PAUSE is wrong - it's in the KEY_NUMLOCK spot. This shouldn't
//    matter in terms of Vanilla compatibility because neither of
//    those were valid for key bindings.
//  * There is no proper scan code for PrintScreen (on DOS machines it
//    sends an interrupt). So I added a fake scan code of 126 for it.
//    The presence of this is important so we can bind PrintScreen as
//    a screenshot key.
static const int scantokey[128] =
{
    0  ,    27,     '1',    '2',    '3',    '4',    '5',    '6',
    '7',    '8',    '9',    '0',    '-',    '=',    KEY_BACKSPACE, 9,
    'q',    'w',    'e',    'r',    't',    'y',    'u',    'i',
    'o',    'p',    '[',    ']',    13,		KEY_RCTRL, 'a',    's',
    'd',    'f',    'g',    'h',    'j',    'k',    'l',    ';',
    '\'',   '`',    KEY_RSHIFT,'\\',   'z',    'x',    'c',    'v',
    'b',    'n',    'm',    ',',    '.',    '/',    KEY_RSHIFT,KEYP_MULTIPLY,
    KEY_RALT,  ' ',  KEY_CAPSLOCK,KEY_F1,  KEY_F2,   KEY_F3,   KEY_F4,   KEY_F5,
    KEY_F6,   KEY_F7,   KEY_F8,   KEY_F9,   KEY_F10,  /*KEY_NUMLOCK?*/KEY_PAUSE,KEY_SCRLCK,KEY_HOME,
    KEY_UPARROW,KEY_PGUP,KEY_MINUS,KEY_LEFTARROW,KEYP_5,KEY_RIGHTARROW,KEYP_PLUS,KEY_END,
    KEY_DOWNARROW,KEY_PGDN,KEY_INS,KEY_DEL,0,   0,      0,      KEY_F11,
    KEY_F12,  0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      KEY_PRTSCR, 0
};


static void SaveDefaultCollection(default_collection_t *collection)
{
    default_t *defaults;
    int i, v;
    FILE *f;
	
    f = M_fopen(collection->filename, "w");
    if (!f)
	return; // can't write the file, but don't complain

    defaults = collection->defaults;
		
    for (i=0 ; i<collection->numdefaults ; i++)
    {
        int chars_written;

        // [PN] Write comment entries as-is and skip normal formatting.
        if (defaults[i].type == DEFAULT_COMMENT)
        {
            const char *c = defaults[i].name ? defaults[i].name : "";
            if (c[0] == '\0')
            {
                // blank separator line
                fprintf(f, "\n");
            }
            else
            {
                // section/comment line
                fprintf(f, "# %s\n", c);
            }
            continue;
        }

        // Ignore unbound variables

        if (!defaults[i].bound)
        {
            continue;
        }

        // Print the name and line up all values at 30 characters

        chars_written = fprintf(f, "%s ", defaults[i].name);

        for (; chars_written < 30; ++chars_written)
            fprintf(f, " ");

        // Print the value

        switch (defaults[i].type) 
        {
            case DEFAULT_KEY:

                // use the untranslated version if we can, to reduce
                // the possibility of screwing up the user's config
                // file
                
                v = *defaults[i].location.i;

                if (v == KEY_RSHIFT)
                {
                    // Special case: for shift, force scan code for
                    // right shift, as this is what Vanilla uses.
                    // This overrides the change check below, to fix
                    // configuration files made by old versions that
                    // mistakenly used the scan code for left shift.

                    v = 54;
                }
                else if (defaults[i].untranslated
                      && v == defaults[i].original_translated)
                {
                    // Has not been changed since the last time we
                    // read the config file.

                    v = defaults[i].untranslated;
                }
                else
                {
                    // search for a reverse mapping back to a scancode
                    // in the scantokey table

                    int s;

                    for (s=0; s<128; ++s)
                    {
                        if (scantokey[s] == v)
                        {
                            v = s;
                            break;
                        }
                    }
                }

	        fprintf(f, "%i", v);
                break;

            case DEFAULT_INT:
	        fprintf(f, "%i", *defaults[i].location.i);
                break;

            case DEFAULT_INT_HEX:
	        fprintf(f, "0x%x", *defaults[i].location.i);
                break;

            case DEFAULT_FLOAT:
                fprintf(f, "%f", *defaults[i].location.f);
                break;

            case DEFAULT_STRING:
	        fprintf(f,"\"%s\"", *defaults[i].location.s);
                break;

            case DEFAULT_COMMENT:
                // [PN] Already emitted above; keep this case to silence -Wswitch.
                break;
        }

        fprintf(f, "\n");
    }

    fclose (f);
}

// Parses integer values in the configuration file

static int ParseIntParameter(const char *strparm)
{
    int parm;

    if (strparm[0] == '0' && strparm[1] == 'x')
        sscanf(strparm+2, "%x", (unsigned int *) &parm);
    else
        sscanf(strparm, "%i", &parm);

    return parm;
}

static void SetVariable(default_t *def, const char *value)
{
    int intparm;

    // parameter found

    switch (def->type)
    {
        case DEFAULT_STRING:
            *def->location.s = M_StringDuplicate(value);
            break;

        case DEFAULT_INT:
        case DEFAULT_INT_HEX:
            *def->location.i = ParseIntParameter(value);
            break;

        case DEFAULT_KEY:

            // translate scancodes read from config
            // file (save the old value in untranslated)

            intparm = ParseIntParameter(value);
            def->untranslated = intparm;
            if (intparm >= 0 && intparm < 128)
            {
                intparm = scantokey[intparm];
            }
            else if (intparm >= 128 && intparm <= 255)
            {
                // [PN] Newer CRL keycodes that do not have a DOS scancode
                // are saved directly, so keep them intact on load.
            }
            else
            {
                intparm = 0;
            }

            def->original_translated = intparm;
            *def->location.i = intparm;
            break;

        case DEFAULT_FLOAT:
        {
            // Different locales use different decimal separators.
            // However, the choice of the current locale isn't always
            // under our own control. If the atof() function fails to
            // parse the string representing the floating point number
            // using the current locale's decimal separator, it will
            // return 0, resulting in silent sound effects. To
            // mitigate this, we replace the first non-digit,
            // non-minus character in the string with the current
            // locale's decimal separator before passing it to atof().
            struct lconv *lc = localeconv();
            char dec, *str;
            int i = 0;

            dec = lc->decimal_point[0];
            str = M_StringDuplicate(value);

            // Skip sign indicators.
            if (str[i] == '-' || str[i] == '+')
            {
                i++;
            }

            for ( ; str[i] != '\0'; i++)
            {
                if (!isdigit(str[i]))
                {
                    str[i] = dec;
                    break;
                }
            }

            *def->location.f = (float) atof(str);
            free(str);
        }
            break;

        case DEFAULT_COMMENT:
            // [PN] Comment entries are not real variables; nothing to set.
            break;
    }
}

static void LoadDefaultCollection(default_collection_t *collection)
{
    FILE *f;
    default_t *def;
    char defname[80];
    char strparm[100];

    // read the file in, overriding any set defaults
    f = M_fopen(collection->filename, "r");

    if (f == NULL)
    {
        // File not opened, but don't complain. 
        // It's probably just the first time they ran the game.

        return;
    }

    while (!feof(f))
    {
        if (fscanf(f, "%79s %99[^\n]\n", defname, strparm) != 2)
        {
            // This line doesn't match

            continue;
        }

        // Find the setting in the list

        def = SearchCollection(collection, defname);

        if (def == NULL || !def->bound)
        {
            // Unknown variable?  Unbound variables are also treated
            // as unknown.

            continue;
        }

        // Strip off trailing non-printable characters (\r characters
        // from DOS text files)

        while (strlen(strparm) > 0 && !isprint(strparm[strlen(strparm)-1]))
        {
            strparm[strlen(strparm)-1] = '\0';
        }

        // Surrounded by quotes? If so, remove them.
        if (strlen(strparm) >= 2
         && strparm[0] == '"' && strparm[strlen(strparm) - 1] == '"')
        {
            strparm[strlen(strparm) - 1] = '\0';
            memmove(strparm, strparm + 1, sizeof(strparm) - 1);
        }

        SetVariable(def, strparm);
    }

    fclose (f);
}

// Set the default filenames to use for configuration files.

void M_SetConfigFilenames(const char *main_config)
{
    default_main_config = main_config;
}

//
// M_SaveDefaults
//

void M_SaveDefaults (void)
{
    SaveDefaultCollection(&doom_defaults);
}

//
// Save defaults to alternate filenames
//

void M_SaveDefaultsAlternate(const char *main)
{
    const char *orig_main;

    // Temporarily change the filenames

    orig_main = doom_defaults.filename;

    doom_defaults.filename = main;

    M_SaveDefaults();

    // Restore normal filenames

    doom_defaults.filename = orig_main;
}

//
// M_LoadDefaults
//

void M_LoadDefaults (void)
{
    int i;

    // This variable is a special snowflake for no good reason.
    M_BindStringVariable("autoload_path", &autoload_path);

    // check for a custom default file

    //!
    // @arg <file>
    // @vanilla
    //
    // Load main configuration from the specified file, instead of the
    // default.
    //

    i = M_CheckParmWithArgs("-config", 1);

    if (i)
    {
	doom_defaults.filename = myargv[i+1];
	printf ("	default file: %s\n",doom_defaults.filename);
    }
    else
    {
        doom_defaults.filename
            = M_StringJoin(configdir, default_main_config, NULL);
    }

    printf("  saving config in %s\n", doom_defaults.filename);

    LoadDefaultCollection(&doom_defaults);
}

// Get a configuration file variable by its name

static default_t *GetDefaultForName(const char *name)
{
    default_t *result;

    // Try the main list and the extras

    result = SearchCollection(&doom_defaults, name);

    // Not found? Internal error.

    if (result == NULL)
    {
        I_Error("Unknown configuration variable: '%s'", name);
    }

    return result;
}

//
// Bind a variable to a given configuration file variable, by name.
//

void M_BindIntVariable(const char *name, int *location)
{
    default_t *variable;

    variable = GetDefaultForName(name);
    assert(variable->type == DEFAULT_INT
        || variable->type == DEFAULT_INT_HEX
        || variable->type == DEFAULT_KEY);

    variable->location.i = location;
    variable->bound = true;
}

void M_BindFloatVariable(const char *name, float *location)
{
    default_t *variable;

    variable = GetDefaultForName(name);
    assert(variable->type == DEFAULT_FLOAT);

    variable->location.f = location;
    variable->bound = true;
}

void M_BindStringVariable(const char *name, char **location)
{
    default_t *variable;

    variable = GetDefaultForName(name);
    assert(variable->type == DEFAULT_STRING);

    variable->location.s = location;
    variable->bound = true;
}

// [JN] Consolidated shortcut-function for normal and alt binding.

void M_BindIntVariableKeybind(const char *name1, int *location1, const char *name2, int *location2)
{
    M_BindIntVariable(name1, location1);
    M_BindIntVariable(name2, location2);
}

// Set the value of a particular variable; an API function for other
// parts of the program to assign values to config variables by name.

boolean M_SetVariable(const char *name, const char *value)
{
    default_t *variable;

    variable = GetDefaultForName(name);

    if (variable == NULL || !variable->bound)
    {
        return false;
    }

    SetVariable(variable, value);

    return true;
}

// Get the value of a variable.

int M_GetIntVariable(const char *name)
{
    default_t *variable;

    variable = GetDefaultForName(name);

    if (variable == NULL || !variable->bound
     || (variable->type != DEFAULT_INT && variable->type != DEFAULT_INT_HEX))
    {
        return 0;
    }

    return *variable->location.i;
}

const char *M_GetStringVariable(const char *name)
{
    default_t *variable;

    variable = GetDefaultForName(name);

    if (variable == NULL || !variable->bound
     || variable->type != DEFAULT_STRING)
    {
        return NULL;
    }

    return *variable->location.s;
}

float M_GetFloatVariable(const char *name)
{
    default_t *variable;

    variable = GetDefaultForName(name);

    if (variable == NULL || !variable->bound
     || variable->type != DEFAULT_FLOAT)
    {
        return 0;
    }

    return *variable->location.f;
}

// Get the path to the default configuration dir to use, if NULL
// is passed to M_SetConfigDir.

static char *GetDefaultConfigDir(void)
{
#if !defined(_WIN32) || defined(_WIN32_WCE)

    // Configuration settings are stored in an OS-appropriate path
    // determined by SDL.  On typical Unix systems, this might be
    // ~/.local/share/chocolate-doom.  On Windows, we behave like
    // Vanilla Doom and save in the current directory.

    char *result;
    char *copy;

    result = SDL_GetPrefPath("", PACKAGE_TARNAME);
    if (result != NULL)
    {
        copy = M_StringDuplicate(result);
        SDL_free(result);
        return copy;
    }
#endif /* #ifndef _WIN32 */
    return M_StringDuplicate(exedir);
}

// 
// SetConfigDir:
//
// Sets the location of the configuration directory, where configuration
// files are stored - default.cfg, chocolate-doom.cfg, savegames, etc.
//

void M_SetConfigDir(const char *dir)
{
    // Use the directory that was passed, or find the default.

    if (dir != NULL)
    {
        configdir = dir;
    }
    else
    {
        configdir = GetDefaultConfigDir();
    }

    if (strcmp(configdir, exedir) != 0)
    {
        printf("Using %s for configuration and saves\n", configdir);
    }

    // Make the directory if it doesn't already exist:

    M_MakeDirectory(configdir);
}

#define MUSIC_PACK_README \
"Extract music packs into this directory in .flac or .ogg format;\n"   \
"they will be automatically loaded based on filename to replace the\n" \
"in-game music with high quality versions.\n\n" \
"For more information check here:\n\n" \
"  <https://www.chocolate-doom.org/wiki/index.php/Digital_music_packs>\n\n"

// Set the value of music_pack_path if it is currently empty, and create
// the directory if necessary.
void M_SetMusicPackDir(void)
{
    const char *current_path;
    char *prefdir, *music_pack_path, *readme_path, *musicdir;

    current_path = M_GetStringVariable("music_pack_path");

    if (current_path != NULL && strlen(current_path) > 0)
    {
        char *const resolved = M_ResolveConfigPath(current_path);

        M_MakeDirectory(resolved);
        free(resolved);
        return;
    }

#ifdef _WIN32
    // [JN] On Windows, create "music-packs" directory in program folder.
    prefdir = M_StringDuplicate(".\\");
#else
    // [JN] On other OSes use system home folder.    
    prefdir = SDL_GetPrefPath("", PACKAGE_TARNAME);
#endif
    if (prefdir == NULL)
    {
        printf("M_SetMusicPackDir: SDL_GetPrefPath failed, music pack directory not set\n");
        return;
    }
    music_pack_path = M_StringJoin(prefdir, "music-packs", NULL);
    M_SetVariable("music_pack_path", music_pack_path);

    musicdir = M_ResolveConfigPath(music_pack_path);
    M_MakeDirectory(musicdir);

    // We write a README file with some basic instructions on how to use
    // the directory.
    readme_path = M_StringJoin(musicdir, DIR_SEPARATOR_S,
                               "README.txt", NULL);
    M_WriteFile(readme_path, MUSIC_PACK_README, strlen(MUSIC_PACK_README));

    free(readme_path);
    free(musicdir);
    free(music_pack_path);
#ifdef _WIN32
    // [JN] Note: prefdir not gathered via SDL_GetPrefPath,
    // so just use system "free" function, not SDL_free.
    free(prefdir);
#else
    SDL_free(prefdir);
#endif
}

char *M_ResolveConfigPath (const char *path)
{
    const char *p = path;

    if (p == NULL || p[0] == '\0')
    {
        return M_StringDuplicate("");
    }

    if (exedir == NULL)
    {
        return M_StringDuplicate(p);
    }

    if (p[0] == DIR_SEPARATOR || p[0] == '/'
#ifdef _WIN32
    || (isalpha((unsigned char) p[0]) && p[1] == ':')
#endif
    )
    {
        return M_StringDuplicate(p);
    }

    if (p[0] == '.' && (p[1] == DIR_SEPARATOR || p[1] == '/'))
    {
        p += 2;
    }

    return M_StringJoin(exedir, p, NULL);
}

// -----------------------------------------------------------------------------
// M_AppendSubdir
//  [PN] Returns a new "<basedir><subdir_name>/" path, creating the folder.
//  NULL if no subfolder name was given. Caller frees basedir if needed.
// -----------------------------------------------------------------------------

char *M_AppendSubdir(const char *basedir, const char *subdir_name)
{
    if (subdir_name == NULL)
    {
        return NULL;
    }

    char *const subdir = M_StringJoin(basedir, subdir_name, DIR_SEPARATOR_S, NULL);
    M_MakeDirectory(subdir);

    return subdir;
}

//
// Calculate the path to the directory to use to store save games.
// Creates the directory as necessary.
//

char *M_GetSaveGameDir(const char *iwadname)
{
    char *savegamedir;
    char *topdir;
    int p;
    boolean keepcfg = false;

    //!
    // @arg <directory>
    //
    // Specify a path from which to load and save games. If the directory
    // does not exist then it will automatically be created.
    //

    p = M_CheckParmWithArgs("-savedir", 1);
    if (p)
    {
        savegamedir = myargv[p + 1];
        if (!M_FileExists(savegamedir))
        {
            M_MakeDirectory(savegamedir);
        }

        // add separator at end just in case
        savegamedir = M_StringJoin(savegamedir, DIR_SEPARATOR_S, NULL);

        printf("Save directory changed to %s\n", savegamedir);
    }
#ifdef _WIN32
    // In -cdrom mode, we write savegames to a specific directory
    // in addition to configs.

    else if (M_ParmExists("-cdrom"))
    {
        savegamedir = M_StringDuplicate(configdir);
    }
#endif
    // If not "doing" a configuration directory (Windows), don't "do"
    // a savegame directory, either.
    else if (!strcmp(configdir, exedir))
    {
#ifdef _WIN32
        // [JN] Check if "savegames_path" variable is existing in config file.
        const char *existing_path = M_GetStringVariable("savegames_path");

        if (existing_path != NULL && strlen(existing_path) > 0)
        {
            savegamedir = M_ResolveConfigPath(SavePathConfig);
        }
        else
        {
            // Config file variable not existing or empty, generate a path.
            SavePathConfig = M_StringJoin(".\\", "savegames", NULL);
            savegamedir = M_ResolveConfigPath(SavePathConfig);
        }
        keepcfg = true;
        M_MakeDirectory(savegamedir);
#else
	savegamedir = M_StringDuplicate("");
#endif
    }
    else
    {
        // ~/.local/share/chocolate-doom/savegames

        topdir = M_StringJoin(configdir, "savegames", NULL);
        M_MakeDirectory(topdir);

        // eg. ~/.local/share/chocolate-doom/savegames/doom2.wad/

        savegamedir = M_StringJoin(topdir, DIR_SEPARATOR_S, iwadname,
                                   DIR_SEPARATOR_S, NULL);

        M_MakeDirectory(savegamedir);

        free(topdir);
    }

    // Overwrite config file variable only if following command line
    // parameters are not present:
    if (!M_ParmExists("-savedir") && !M_ParmExists("-cdrom"))
    {
        if (!keepcfg)
        {
            SavePathConfig = savegamedir;
        }

        // add separator at end just in case
        savegamedir = M_StringJoin(savegamedir, DIR_SEPARATOR_S, NULL);
    }

    return savegamedir;
}

//
// Calculate the path to the directory for autoloaded WADs/DEHs.
// Creates the directory as necessary.
//
char *M_GetAutoloadDir(const char *iwadname)
{
    char *result;

    // Shareware IWADs do not support external content loading.
    if (D_IsSharewareIWADName(iwadname))
    {
        return NULL;
    }

    if (autoload_path == NULL || strlen(autoload_path) == 0)
    {
        char *prefdir;

#ifdef _WIN32
        // [JN] On Windows, create "autoload" directory in program folder.
        prefdir = M_StringDuplicate(".\\");
#else
        // [JN] On other OSes use system home folder.
        prefdir = SDL_GetPrefPath("", PACKAGE_TARNAME);
#endif

        if (prefdir == NULL)
        {
            printf("M_GetAutoloadDir: SDL_GetPrefPath failed\n");
            return NULL;
        }
        autoload_path = M_StringJoin(prefdir, "autoload", NULL);
#ifdef _WIN32
        // [JN] Note: prefdir not gathered via SDL_GetPrefPath,
        // so just use system "free" function, not SDL_free.
        free(prefdir);
#else
        SDL_free(prefdir);
#endif
    }

    {
        char *const basedir = M_ResolveConfigPath(autoload_path);
        M_MakeDirectory(basedir);

        result = M_StringJoin(basedir, DIR_SEPARATOR_S, iwadname, NULL);
        M_MakeDirectory(result);

        free(basedir);
    }

    // TODO: Add README file

    return result;
}

void M_SetScreenshotDir (const char *wadname)
{
    int p = M_CheckParmWithArgs("-shotdir", 1);

    // [PN] Re-callable: drop the previous path (always heap or NULL).
    free(screenshotdir);
    screenshotdir = NULL;

    if (p)
    {
        screenshotdir = myargv[p + 1];

        if (!M_FileExists(screenshotdir))
        {
            M_MakeDirectory(screenshotdir);
        }
        
        screenshotdir = M_StringJoin(screenshotdir, DIR_SEPARATOR_S, NULL);

        printf("Screenshot directory changed to %s\n", screenshotdir);
    }
#ifdef _WIN32
    // In -cdrom mode, we write screenshots to a specific directory
    // in addition to configs.

    else if (M_ParmExists("-cdrom"))
    {
        screenshotdir = M_StringDuplicate(configdir);
    }
#endif
    else
    {
        // [JN] Check if "screenshots_path" variable is existing in config file.
        const char *existing_path = M_GetStringVariable("screenshots_path");

        if (existing_path != NULL && strlen(existing_path) > 0)
        {
            screenshotdir = M_ResolveConfigPath(ShotPathConfig);
        }
        else
        {
#ifdef _WIN32
            // [JN] Always use "screenshots" folder in program folder.
            ShotPathConfig = M_StringJoin(".\\", "screenshots", NULL);
            screenshotdir = M_ResolveConfigPath(ShotPathConfig);
#else
            // ~/.local/share/inter-doom/screenshots
            screenshotdir = M_StringJoin(configdir, "screenshots", NULL);
            ShotPathConfig = screenshotdir;
#endif
        }
        M_MakeDirectory(screenshotdir);
        // add separator at end just in case
        screenshotdir = M_StringJoin(screenshotdir, DIR_SEPARATOR_S, NULL);
    }

    // [PN] "Organize screenshots": keep shots in a subfolder named after
    // the WAD the maps load from.
    if (organize_screenshots)
    {
        char *const subdir = M_AppendSubdir(screenshotdir, wadname);

        if (subdir != NULL)
        {
            screenshotdir = subdir;
        }
    }
}
