//
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2014-2017 RestlessRodent
// Copyright(C) 2015-2018 Fabian Greffrath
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


#include "id_vars.h"
#include "m_config.h"  // [JN] M_Bind*Variable


// -----------------------------------------------------------------------------
// [JN] ID-specific config variables.
// -----------------------------------------------------------------------------

//
// Startup launcher
//

int show_startup_launcher = 1;
int launcher_position_x = 0;
int launcher_position_y = 0;
int launcher_width_x = 0;
int launcher_width_y = 0;
char *launcher_default_iwad = "";
char *launcher_command_line = "";

//
// Screenshots
//

char *screenshots_format = "png";     // "png" or "jpg"
int screenshots_png_compression = 6;  // 0 ... 10
int screenshots_jpg_quality = 90;     // 1 ... 100

//
// Video options
//

int vid_truecolor = 0;
int vid_resolution = 2;
int vid_widescreen = 0;
int vid_uncapped_fps = 0;
int vid_fpslimit = 0;
int vid_render_threads = 0;
int vid_vsync = 1;
int vid_showfps = 0;
int vid_smooth_scaling = 0;
// Miscellaneous
int vid_screenwipe = 1;
// [JN] Heretic and Hexen doesn't have screen wipe enabled by default.
int vid_screenwipe_hr = 0;
int vid_diskicon = 1;
int vid_endoom = 0;
int vid_graphical_startup = 0;
int vid_banners = 1;
// Post-processing
int post_homshimmer = 0;
int post_supersample = 0;
int post_overglow = 0;
int post_bloom = 0;
int post_rgbdrift = 0;
int post_vhsdist = 0;
int post_vignette = 0;
int post_filmgrain = 0;
int post_motionblur = 0;
int post_dofblur = 0;

//
// Display options
//

int dp_screen_size = 10;
int dp_detail_level = 0;  // Blocky mode (0 = high, 1 = normal)
int vid_gamma = 10;
int vid_fov = 90;
int dp_menu_shading = 0;
int dp_level_brightness = 0;
// Color settings
int vid_saturation = 100;
float vid_contrast = 1.000000;
float vid_r_intensity = 1.000000;
float vid_g_intensity = 1.000000;
float vid_b_intensity = 1.000000;
// Messages Settings
int msg_show = 1;
int msg_alignment = 0;
int msg_text_shadows = 0;
int msg_fade = 0;
int msg_local_time = 0;

//
// Sound options
//

int snd_monosfx = 0;
int snd_channels = 8;
int snd_mute_inactive = 0;
int snd_remaster_ost = 0;

//
// Control settings
//

int mouse_look = 0;

//
// Widgets and automap
//

int widget_enable = 1;
int widget_font = 1;
int widget_scheme = 1;
int widget_location = 0;
int widget_alignment = 0;
int widget_kis = 0;
int widget_kis_format = 0;
int widget_kis_items = 1;
int widget_time = 0;
int widget_totaltime = 0;
int widget_levelname = 0;
int widget_coords = 0;
int widget_speed = 0;
int widget_render = 0;
int widget_health = 0;
// Automap
int automap_scheme = 0;
int automap_smooth = 0;
// [JN] Heretic and Hexen are using antialiasing for automap drawing by default.
int automap_smooth_hr = 1;
int automap_thick = 0;
int automap_square = 0;
int automap_textured_bg = 1;
int automap_scroll_bg = 1;
int automap_secrets = 0;
int automap_blink = 0;
int automap_rotate = 0;
int automap_overlay = 0;
int automap_shading = 0;
int automap_mouse_pan = 0;
int automap_mini = 0;
int automap_mini_size = 4;
int automap_mini_thick = 0;
int automap_mini_shading = 7;
int automap_mini_zoom = 0;

//
// Gameplay features
//

// Visual
int vis_brightmaps = 0;
int vis_translucency = 0;
int vis_fake_contrast = 1;
int vis_sprite_light = 0;
int vis_sprite_shadows = 0;
int vis_smooth_palette = 0;
int vis_improved_fuzz = 0;
int vis_colored_blood = 0;
int vis_swirling_liquids = 0;
int vis_invul_sky = 0;
int vis_linear_sky = 0;
int vis_flip_corpses = 0;

// Crosshair
int xhair_draw = 0;
int xhair_color = 0;

// Status bar
int st_fullscreen_layout = 0;
int st_colored_stbar = 0;
int st_negative_health = 0;
int st_blinking_keys = 0;
int st_ammo_widget = 0;
int st_ammo_widget_translucent = 0;
int st_ammo_widget_colors = 0;
int st_weapon_widget = 0;
int st_armor_icon = 0;
int st_armor_value = 0;

// Audible
int aud_z_axis_sfx = 0;
int aud_full_sounds = 0;
int aud_crushed_corpse = 0;
int aud_exit_sounds = 0;

// Physical
int phys_torque = 0;
int phys_ssg_tear_monsters = 0;
int phys_toss_drop = 0;
int phys_floating_powerups = 0;
int phys_weapon_alignment = 0;
int phys_breathing = 0;

// Gameplay
int gp_default_class = 0;
int gp_default_skill = 2;
int gp_revealed_secrets = 0;
char *gp_revealed_secrets_msg = "A secret is revealed!";
int gp_flip_levels = 0;
int gp_death_use_action = 0;

// Demos
int demo_timer = 0;
int demo_timerdir = 0;
int demo_bar = 0;
int demo_internal = 1;

// Compatibility-breaking
int compat_pistol_start = 0;
int compat_blockmap_fix = 0;
int compat_vertical_aiming = 0;
int compat_auto_sr50 = 0;
int compat_intercepts = 0;

//
// Miscellaneous
//

int a11y_invul = 0;
int a11y_pal_flash = 0;
int a11y_move_bob = 20;
int a11y_weapon_bob = 20;
int a11y_quake_intensity = 20;
int a11y_colorblind = 0;
int autoload_wad = 1;
int autoload_deh = 1;
int autoload_hhe = 1;
int autoload_seh = 1;
int menu_highlight = 1;
int menu_esc_key = 0;
int menu_cap_fps = 0;

//
// Game modes
//

int crl_spectating = 0;  // RestlessRodent -- CRL
int crl_freeze = 0;
int game_speed = 100;
int rewind_enable = 1;
int rewind_interval = 1;
int rewind_depth = 60;
int rewind_timeout = 10;


// -----------------------------------------------------------------------------
// [JN] ID-specific config variables binding functions.
// -----------------------------------------------------------------------------

void ID_BindVariables (GameMission_t mission)
{
    //
    // Startup launcher
    //

    M_BindIntVariable("show_startup_launcher",          &show_startup_launcher);
    M_BindIntVariable("launcher_position_x",            &launcher_position_x);
    M_BindIntVariable("launcher_position_y",            &launcher_position_y);
    M_BindIntVariable("launcher_width_x",               &launcher_width_x);
    M_BindIntVariable("launcher_width_y",               &launcher_width_y);
    M_BindStringVariable("launcher_default_iwad",       &launcher_default_iwad);
    M_BindStringVariable("launcher_command_line",       &launcher_command_line);

    //
    // Screenshots
    //

    M_BindStringVariable("screenshots_format",        &screenshots_format);
    M_BindIntVariable("screenshots_png_compression",  &screenshots_png_compression);
    M_BindIntVariable("screenshots_jpg_quality",      &screenshots_jpg_quality);

    //
    // Video options
    //

    M_BindIntVariable("vid_truecolor",                  &vid_truecolor);
    M_BindIntVariable("vid_resolution",                 &vid_resolution);
    M_BindIntVariable("vid_widescreen",                 &vid_widescreen);
    M_BindIntVariable("vid_uncapped_fps",               &vid_uncapped_fps);
    M_BindIntVariable("vid_fpslimit",                   &vid_fpslimit);
    M_BindIntVariable("vid_render_threads",             &vid_render_threads);
    M_BindIntVariable("vid_vsync",                      &vid_vsync);
    M_BindIntVariable("vid_showfps",                    &vid_showfps);
    M_BindIntVariable("vid_smooth_scaling",             &vid_smooth_scaling);
    // Miscellaneous
    if (mission == doom)
    {
        M_BindIntVariable("vid_screenwipe",             &vid_screenwipe);
    }
    if (mission == heretic || mission == hexen)
    {
        M_BindIntVariable("vid_screenwipe",             &vid_screenwipe_hr);
    }

    if (mission == doom)
    {
        M_BindIntVariable("vid_diskicon",               &vid_diskicon);
    }
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("vid_endoom",                 &vid_endoom);
    }
    if (mission == heretic || mission == hexen)
    {
        M_BindIntVariable("vid_graphical_startup",      &vid_graphical_startup);
    }
    if (mission == hexen)
    {
        M_BindIntVariable("vid_banners",                &vid_banners);
    }  
    // Post-processing
    M_BindIntVariable("post_homshimmer",                &post_homshimmer);
    M_BindIntVariable("post_supersample",               &post_supersample);
    M_BindIntVariable("post_overglow",                  &post_overglow);
    M_BindIntVariable("post_bloom",                     &post_bloom);
    M_BindIntVariable("post_rgbdrift",                  &post_rgbdrift);
    M_BindIntVariable("post_vhsdist",                   &post_vhsdist);
    M_BindIntVariable("post_vignette",                  &post_vignette);
    M_BindIntVariable("post_filmgrain",                 &post_filmgrain);
    M_BindIntVariable("post_motionblur",                &post_motionblur);
    M_BindIntVariable("post_dofblur",                   &post_dofblur);

    //
    // Display options
    //

    M_BindIntVariable("dp_screen_size",                 &dp_screen_size);
    M_BindIntVariable("dp_detail_level",                &dp_detail_level);
    M_BindIntVariable("vid_gamma",                      &vid_gamma);
    M_BindIntVariable("vid_fov",                        &vid_fov);
    M_BindIntVariable("dp_menu_shading",                &dp_menu_shading);
    M_BindIntVariable("dp_level_brightness",            &dp_level_brightness);
    // Color settings
    M_BindIntVariable("vid_saturation",                 &vid_saturation);
    M_BindFloatVariable("vid_contrast",                 &vid_contrast);
    M_BindFloatVariable("vid_r_intensity",              &vid_r_intensity);
    M_BindFloatVariable("vid_g_intensity",              &vid_g_intensity);
    M_BindFloatVariable("vid_b_intensity",              &vid_b_intensity);
    // Messages Settings
    M_BindIntVariable("msg_show",                       &msg_show);
    if (mission == doom)
    {
        M_BindIntVariable("msg_alignment",              &msg_alignment);
    }
    M_BindIntVariable("msg_text_shadows",               &msg_text_shadows);
    M_BindIntVariable("msg_fade",                       &msg_fade);
    M_BindIntVariable("msg_local_time",                 &msg_local_time);    

    //
    // Sound options
    //

    M_BindIntVariable("snd_monosfx",                    &snd_monosfx);
    M_BindIntVariable("snd_channels",                   &snd_channels);
    M_BindIntVariable("snd_mute_inactive",              &snd_mute_inactive);
    M_BindIntVariable("snd_remaster_ost",               &snd_remaster_ost);

    //
    // Control settings
    //

    M_BindIntVariable("mouse_look",                     &mouse_look);

    //
    // Widgets and automap
    //

    M_BindIntVariable("widget_enable",                  &widget_enable);
    M_BindIntVariable("widget_font",                    &widget_font);
    M_BindIntVariable("widget_scheme",                  &widget_scheme);
    M_BindIntVariable("widget_location",                &widget_location);
    M_BindIntVariable("widget_alignment",               &widget_alignment);
    M_BindIntVariable("widget_kis",                     &widget_kis);
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("widget_kis_format",          &widget_kis_format);
        M_BindIntVariable("widget_kis_items",           &widget_kis_items);
    }
    M_BindIntVariable("widget_time",                    &widget_time);
    M_BindIntVariable("widget_totaltime",               &widget_totaltime);
    M_BindIntVariable("widget_levelname",               &widget_levelname);
    M_BindIntVariable("widget_coords",                  &widget_coords);
    M_BindIntVariable("widget_speed",                   &widget_speed);
    M_BindIntVariable("widget_render",                  &widget_render);
    M_BindIntVariable("widget_health",                  &widget_health);
    // Automap
    if (mission == doom)
    {
        M_BindIntVariable("automap_scheme",             &automap_scheme);
        M_BindIntVariable("automap_smooth",             &automap_smooth);
    }
    if (mission == heretic || mission == hexen)
    {
        M_BindIntVariable("automap_smooth",             &automap_smooth_hr);
    }
    M_BindIntVariable("automap_thick",                  &automap_thick);
    M_BindIntVariable("automap_square",                 &automap_square);
    if (mission == heretic || mission == hexen)
    {
        M_BindIntVariable("automap_textured_bg",        &automap_textured_bg);
        M_BindIntVariable("automap_scroll_bg",          &automap_scroll_bg);
    }
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("automap_secrets",            &automap_secrets);
    }
    if (mission == doom)
    {
        M_BindIntVariable("automap_blink",              &automap_blink);
    }
    M_BindIntVariable("automap_rotate",                 &automap_rotate);
    M_BindIntVariable("automap_overlay",                &automap_overlay);
    M_BindIntVariable("automap_shading",                &automap_shading);
    M_BindIntVariable("automap_mouse_pan",              &automap_mouse_pan);
    M_BindIntVariable("automap_mini",                   &automap_mini);
    M_BindIntVariable("automap_mini_size",              &automap_mini_size);
    M_BindIntVariable("automap_mini_thick",             &automap_mini_thick);
    M_BindIntVariable("automap_mini_shading",           &automap_mini_shading);
    M_BindIntVariable("automap_mini_zoom",              &automap_mini_zoom);

    //
    // Gameplay features
    //

    // Visual
    M_BindIntVariable("vis_brightmaps",                 &vis_brightmaps);
    M_BindIntVariable("vis_translucency",               &vis_translucency);
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("vis_fake_contrast",          &vis_fake_contrast);
    }
    M_BindIntVariable("vis_sprite_light",               &vis_sprite_light);
    M_BindIntVariable("vis_sprite_shadows",             &vis_sprite_shadows);
    M_BindIntVariable("vis_smooth_palette",             &vis_smooth_palette);
    if (mission == doom)
    {
        M_BindIntVariable("vis_improved_fuzz",          &vis_improved_fuzz);
        M_BindIntVariable("vis_colored_blood",          &vis_colored_blood);
    }
    M_BindIntVariable("vis_swirling_liquids",           &vis_swirling_liquids);
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("vis_invul_sky",              &vis_invul_sky);
    }
    M_BindIntVariable("vis_linear_sky",                 &vis_linear_sky);
    M_BindIntVariable("vis_flip_corpses",               &vis_flip_corpses);
    
    // Crosshair
    M_BindIntVariable("xhair_draw",                     &xhair_draw);
    M_BindIntVariable("xhair_color",                    &xhair_color);
    
    // Status bar
    M_BindIntVariable("st_fullscreen_layout",           &st_fullscreen_layout);
    M_BindIntVariable("st_colored_stbar",               &st_colored_stbar);
    if (mission == doom)
    {
        M_BindIntVariable("st_negative_health",         &st_negative_health);
        M_BindIntVariable("st_blinking_keys",           &st_blinking_keys);
    }
    if (mission == heretic)
    {
        M_BindIntVariable("st_ammo_widget",             &st_ammo_widget);
        M_BindIntVariable("st_ammo_widget_translucent", &st_ammo_widget_translucent);
        M_BindIntVariable("st_ammo_widget_colors",      &st_ammo_widget_colors);
    }
    if (mission == hexen)
    {
        M_BindIntVariable("st_weapon_widget",           &st_weapon_widget);
        M_BindIntVariable("st_armor_icon",              &st_armor_icon);
        M_BindIntVariable("st_armor_value",             &st_armor_value);
    }        
    
    // Audible
    M_BindIntVariable("aud_z_axis_sfx",                 &aud_z_axis_sfx);
    if (mission == doom)
    {
        M_BindIntVariable("aud_full_sounds",            &aud_full_sounds);
        M_BindIntVariable("aud_crushed_corpse",         &aud_crushed_corpse);
        M_BindIntVariable("aud_exit_sounds",            &aud_exit_sounds);
    }
    
    // Physical
    M_BindIntVariable("phys_torque",                    &phys_torque);
    if (mission == doom)
    {
        M_BindIntVariable("phys_ssg_tear_monsters",     &phys_ssg_tear_monsters);
        M_BindIntVariable("phys_toss_drop",             &phys_toss_drop);
        M_BindIntVariable("phys_floating_powerups",     &phys_floating_powerups);
    }
    M_BindIntVariable("phys_weapon_alignment",          &phys_weapon_alignment);
    M_BindIntVariable("phys_breathing",                 &phys_breathing);
    
    // Gameplay
    if (mission == hexen)
    {
        M_BindIntVariable("gp_default_class",           &gp_default_class);
    }
    M_BindIntVariable("gp_default_skill",               &gp_default_skill);
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("gp_revealed_secrets",        &gp_revealed_secrets);
        M_BindStringVariable("gp_revealed_secrets_msg", &gp_revealed_secrets_msg);
    }
    M_BindIntVariable("gp_flip_levels",                 &gp_flip_levels);
    M_BindIntVariable("gp_death_use_action",            &gp_death_use_action);
    
    // Demos
    M_BindIntVariable("demo_timer",                     &demo_timer);
    M_BindIntVariable("demo_timerdir",                  &demo_timerdir);
    M_BindIntVariable("demo_bar",                       &demo_bar);
    M_BindIntVariable("demo_internal",                  &demo_internal);
    
    // Compatibility-breaking
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("compat_pistol_start",        &compat_pistol_start);
    }
    M_BindIntVariable("compat_blockmap_fix",            &compat_blockmap_fix);
    if (mission == doom)
    {
        M_BindIntVariable("compat_vertical_aiming",     &compat_vertical_aiming);
    }
    M_BindIntVariable("compat_auto_sr50",               &compat_auto_sr50);
    if (mission == doom)
    {
        M_BindIntVariable("compat_intercepts",          &compat_intercepts);
    }

    // Miscellaneous
    M_BindIntVariable("autoload_wad",                   &autoload_wad);
    if (mission == doom)
    {
        M_BindIntVariable("autoload_deh",               &autoload_deh);
    }
    if (mission == heretic)
    {
        M_BindIntVariable("autoload_hhe",               &autoload_hhe);
    }
    if (mission == strife)
    {
        M_BindIntVariable("autoload_seh",               &autoload_seh);
    }
    if (mission == doom || mission == heretic)
    {
        M_BindIntVariable("a11y_invul",                 &a11y_invul);
    }
    M_BindIntVariable("a11y_pal_flash",                 &a11y_pal_flash);
    M_BindIntVariable("a11y_move_bob",                  &a11y_move_bob);
    M_BindIntVariable("a11y_weapon_bob",                &a11y_weapon_bob);
    if (mission == hexen)
    {
        M_BindIntVariable("a11y_quake_intensity",       &a11y_quake_intensity);
    }
    M_BindIntVariable("a11y_colorblind",                &a11y_colorblind);
    M_BindIntVariable("menu_highlight",                 &menu_highlight);
    M_BindIntVariable("menu_esc_key",                   &menu_esc_key);
    M_BindIntVariable("menu_cap_fps",                   &menu_cap_fps);

    // Game modes
    M_BindIntVariable("game_speed",                     &game_speed);
    M_BindIntVariable("rewind_enable",                  &rewind_enable);
    M_BindIntVariable("rewind_interval",                &rewind_interval);
    M_BindIntVariable("rewind_depth",                   &rewind_depth);
    M_BindIntVariable("rewind_timeout",                 &rewind_timeout);
}
