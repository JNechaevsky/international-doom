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
//	DOOM graphics stuff for SDL.
//


#include <stdlib.h>
#include <string.h>

#if defined(_M_X64) || defined(_M_IX86)
#include <emmintrin.h>
#endif

#include "SDL.h"
#include "SDL_opengl.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <SDL_syswm.h>

// [PN] Direct D3D11 upload: Map(WRITE_DISCARD) on SDL's streaming texture, bypassing
// SDL_LockTexture's staging copy. SDL 2.32.10 layout only; falls back on mismatch.
#if SDL_VERSIONNUM(SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL) == SDL_VERSIONNUM(2, 32, 10) \
 && defined(SDL_VIDEO_RENDER_D3D11) && SDL_VIDEO_RENDER_D3D11 \
 && !defined(I_DOOM_DISABLE_DIRECT_UPLOAD)
#define I_UPLOAD_DIRECT_D3D11 1
// [PN] rpcndr.h and doomtype.h both define "boolean"; hide the SDK one for d3d11.h.
#define boolean rpc_boolean
#define COBJMACROS
#include <d3d11.h>
#undef boolean
#undef COBJMACROS
#endif
#endif

#include "config.h"
#include "d_loop.h"
#include "deh_str.h"
#include "doomtype.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_system.h"
#include "i_threads.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_config.h"
#include "m_misc.h"
#include "tables.h"
#include "v_diskicon.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "txt_main.h"

#include "id_vars.h"


// -----------------------------------------------------------------------------
// Video state
// -----------------------------------------------------------------------------

static int vid_startup_delay = 35;
static int vid_resize_delay = 35;

int SCREENWIDTH, SCREENHEIGHT, SCREENHEIGHT_4_3;
int SCREENAREA; // [JN] SCREENWIDTH * SCREENHEIGHT
int NONWIDEWIDTH; // [crispy] non-widescreen SCREENWIDTH
int WIDESCREENDELTA; // [crispy] horizontal widescreen offset

void (*post_rendering_hook)(void); // [crispy]

// These are (1) the window (or the full screen) that our game is rendered to
// and (2) the renderer that scales the texture (see below) into this window.

static SDL_Window *screen;
static SDL_Renderer *renderer;

// Window title

static const char *window_title = "";

// [JN] Defines window title composition:
// 1 - only game name will appear.
// 0 - game name, port name and version will appear.

static int vid_window_title_short = 1;

// These are (1) the 320x200x8 paletted buffer that we draw to (i.e. the one
// that holds I_VideoBuffer), (2) the 320x200x32 RGBA intermediate buffer that
// we blit the former buffer to, (3) the intermediate 320x200 texture that we
// load the RGBA buffer to and that we render into another texture (4) which
// is upscaled by an integer factor UPSCALE using "nearest" scaling and which
// in turn is finally rendered to screen using "linear" scaling.
//
// [PN] Transposed backbuffer: the game buffer holds pixel (x,y) at
// x*SCREENHEIGHT + y (row pitch SCREENHEIGHT), so wall columns write
// sequentially. The argbbuffer surface and the streaming texture are
// therefore created with swapped dimensions; presentation un-rotates by
// 90 degrees with a vertical flip (verified pixel-exact on software and
// direct3d11 backends). All window/logical coordinates stay in normal
// screen orientation.

SDL_Surface *argbbuffer = NULL;
static SDL_Texture *texture = NULL;
static SDL_Texture *texture_upscaled = NULL;


// palette

static SDL_Texture *curpane = NULL;
static SDL_Texture *redpane = NULL;
static SDL_Texture *yelpane = NULL;
static SDL_Texture *grnpane = NULL;
// Hexen exclusive color panes
static SDL_Texture *grnspane = NULL;
static SDL_Texture *bluepane = NULL;
static SDL_Texture *graypane = NULL;
static SDL_Texture *orngpane = NULL;
static int pane_alpha;
// [JN] Smooth palette.
int    red_pane_alpha, yel_pane_alpha, grn_pane_alpha;
int    gray_pane_alpha, orng_pane_alpha;

// display has been set up?

static boolean initialized = false;

// disable mouse?

static boolean nomouse = false;
int usemouse = 1;

// [JN/PN] Mouse coordinates for menu control.

// Used by in-game menu
int menu_mouse_x, menu_mouse_y;
// Used by SDL cursor for position saving and resoring
static int menu_mouse_x_sdl, menu_mouse_y_sdl;
boolean menu_mouse_allow, menu_mouse_allow_click;

// SDL video driver name

char *vid_video_driver = "";

// [JN] Allow to choose render driver to use.
// https://wiki.libsdl.org/SDL2/SDL_HINT_RENDER_DRIVER

#ifdef _WIN64
// On 64-bit Windows, use Direct3D 11 by default for better performance.
// On 32-bit Windows, keep the default (Direct3D 9), and on other systems
// let the OS choose scaler for better compatibility.
char *vid_screen_scaler_api = "direct3d11";
#endif

// [JN] Window X and Y position to save and restore.

int vid_window_position_y = 0;
int vid_window_position_x = 0;

// SDL display number on which to run.

int vid_video_display = 0;

// Screen width and height, from configuration file.

int vid_window_width = 640;
int vid_window_height = 480;

// vid_fullscreen mode, 0x0 for SDL_WINDOW_FULLSCREEN_DESKTOP.

int vid_fullscreen_width = 0, vid_fullscreen_height = 0;

// Maximum number of pixels to use for intermediate scale buffer.

static int vid_max_scaling_buffer_pixels = 16000000;

// Run in full screen mode?  (int type for config code)

int vid_fullscreen = true;

// [JN] Exclusive full screen mode.

int vid_fullscreen_exclusive = 0;

// Aspect ratio correction mode

int vid_aspect_ratio_correct = true;
static int actualheight;

// Force integer scales for resolution-independent rendering

int vid_integer_scaling = false;

// VGA Porch palette change emulation

int vid_vga_porch_flash = false;

// Force software rendering, for systems which lack effective hardware
// acceleration

int vid_force_software_renderer = false;

// Grab the mouse? (int type for config code). nograbmouse_override allows
// this to be temporarily disabled via the command line.

static int mouse_grab = true;
static boolean nograbmouse_override = false;

// The screen buffer; this is modified to draw things to the screen

pixel_t *I_VideoBuffer = NULL;

// If true, game is running as a screensaver

boolean screensaver_mode = false;

// Flag indicating whether the screen is currently visible:
// when the screen isnt visible, don't render the screen

boolean screenvisible = true;

// [JN] Externalized FPS value used for FPS counter.

int id_fps_value;

// [JN] Moved to upper level to prevent following while demo warp:
// - prevent force frame rate uncapping after demo warp
// - disk icon drawing
// - palette changing
int demowarp;

// If this is true, the screen is rendered but not blitted to the
// video buffer.

static boolean noblit;

// Callback function to invoke to determine whether to grab the
// mouse pointer.

static grabmouse_callback_t mouse_grab_callback = NULL;

// Does the window currently have focus?

boolean window_focused = true;

// [JN] Does the sound volume needs to be updated?
// Used for "snd_mute_inactive" feature.

boolean volume_needs_update = false;

// Window resize state.

static boolean need_resize = false;
static unsigned int last_resize_time;

// Joystick/gamepad hysteresis
unsigned int joywait = 0;
static unsigned int controller_refresh_wait = 0;
static const unsigned int controller_refresh_interval = 3 * TICRATE;

// Icon RGB data and dimensions
static const unsigned int *icon_data;
static int icon_w;
static int icon_h;

// [JN] Used for realtime resizing of ENDOOM screen.
boolean endoom_screen_active = false;

// [AM] Fractional part of the current tic, in the half-open
//      range of [0.0, 1.0).  Used for interpolation.
fixed_t fractionaltic;

void *I_GetSDLWindow(void)
{
    return screen;
}

void *I_GetSDLRenderer(void)
{
    return renderer;
}

// Forward declarations for functions defined in later sections.
static void AdjustWindowSize(void);
static int HandleWindowResize(void *data, SDL_Event *event);
static void UpdateGrab(void);


// -----------------------------------------------------------------------------
// Asynchronous frame upload
// -----------------------------------------------------------------------------

// [PN] Frame upload: a worker copies frame N-1 into one of two surfaces/textures
// while the main thread renders and presents the other; other configs stay sync.

#define I_UPLOAD_CHUNK_ROWS 64
#define I_UPLOAD_PARALLEL_MIN_BYTES (4 * 1024 * 1024)

// [PN] Row chunk for the transposed-frame copy; locked texture rows may be padded.
typedef struct
{
    byte *dst;
    const byte *src;
    int src_pitch;
    int dst_pitch;
    int row_bytes;
} i_uploadcopy_t;

// [PN] Asynchronous pipeline state.

static boolean upload_async;           // pipeline is active right now
static SDL_Surface *upload_surface;    // second transposed render surface
static SDL_Thread *upload_thread;
static SDL_sem *upload_wake_sem;
static SDL_sem *upload_done_sem;
static SDL_Texture *upload_tex;
static SDL_Texture *upload_texture_next; // upload target while the other is presented
static const void *upload_pixels;
static int upload_pitch;
static int upload_result;
static boolean upload_job_pending;     // worker is uploading a frame
static boolean upload_thread_quit;
static boolean upload_swap_pending;    // I_BeginFrame() must swap the surfaces
static boolean upload_have_frame;      // texture holds a normal presentable frame
static boolean upload_new_frame;       // an upload finished and is not swapped in yet
static boolean upload_clean_shot;      // texture holds a clean screenshot frame
static boolean upload_allowed;         // engine calls I_BeginFrame() each frame
static boolean upload_failed;          // worker error: stay on the inline path
static boolean upload_d3d11;           // cached renderer check, set by I_UploadReconfigure()

// [PN] Presentation may overlap the worker's copy, but the SDL renderer is not
// thread-safe: this phase handshake allows exactly that overlap.
#define I_UPLOAD_PHASE_IDLE 0
#define I_UPLOAD_PHASE_LOCKING 1
#define I_UPLOAD_PHASE_COPYING 2
#define I_UPLOAD_PHASE_COPY_DONE 3
#define I_UPLOAD_PHASE_PRESENTING 4

static SDL_SpinLock upload_phase_lock;
static int upload_phase;
static SDL_atomic_t upload_worker_done; // worker finished the current job

static void I_UploadCopyRange(void *userdata, int start, int end)
{
    i_uploadcopy_t *const copy = (i_uploadcopy_t *)userdata;
    const byte *src = copy->src + (size_t)start * copy->src_pitch;
    byte *dst = copy->dst + (size_t)start * copy->dst_pitch;
    const int row_bytes = copy->row_bytes;

    if (copy->src_pitch == copy->dst_pitch && copy->dst_pitch == row_bytes)
    {
        memcpy(dst, src, (size_t)(end - start) * row_bytes);
        return;
    }

    for (int row = start; row < end; ++row)
    {
        memcpy(dst, src, row_bytes);
        src += copy->src_pitch;
        dst += copy->dst_pitch;
    }
}

// [PN] Copy rows with non-temporal stores: the staging memory is never read
// back by the CPU. Returns false if the layout does not fit.
static boolean I_UploadCopyNT(byte *dst, int dst_pitch, const byte *src,
                              int src_pitch, int rows, int row_bytes)
{
#if defined(_M_X64) || defined(_M_IX86)
    if ((row_bytes & 15) != 0 || (dst_pitch & 15) != 0 || (src_pitch & 15) != 0
     || ((size_t)dst & 15) != 0 || ((size_t)src & 15) != 0)
        return false;

    for (int row = 0; row < rows; ++row)
    {
        const __m128i *s = (const __m128i *)src;
        __m128i *d = (__m128i *)dst;
        const int n = row_bytes / 16;
        int i = 0;

        // [PN] Four stores per iteration: ~14% faster NT copy than one by one.
        for (; i + 3 < n; i += 4)
        {
            const __m128i a = _mm_loadu_si128(s + i);
            const __m128i b = _mm_loadu_si128(s + i + 1);
            const __m128i c = _mm_loadu_si128(s + i + 2);
            const __m128i e = _mm_loadu_si128(s + i + 3);

            _mm_stream_si128(d + i, a);
            _mm_stream_si128(d + i + 1, b);
            _mm_stream_si128(d + i + 2, c);
            _mm_stream_si128(d + i + 3, e);
        }
        for (; i < n; ++i)
        {
            _mm_stream_si128(d + i, _mm_loadu_si128(s + i));
        }

        src += src_pitch;
        dst += dst_pitch;
    }
    _mm_sfence();
    return true;
#else
    return false;
#endif
}

static void I_UploadSetPhase(int phase)
{
    SDL_AtomicLock(&upload_phase_lock);
    upload_phase = phase;
    SDL_AtomicUnlock(&upload_phase_lock);
}

// [PN] Wait for the renderer to be free: returns 1 if the COPYING phase was
// claimed (call I_UploadEndPresent()), 0 if the worker is idle.
static int I_UploadBeginPresent(void)
{
    for (;;)
    {
        int phase;

        SDL_AtomicLock(&upload_phase_lock);
        phase = upload_phase;
        if (phase == I_UPLOAD_PHASE_COPYING)
        {
            upload_phase = I_UPLOAD_PHASE_PRESENTING;
            SDL_AtomicUnlock(&upload_phase_lock);
            return 1;
        }
        SDL_AtomicUnlock(&upload_phase_lock);

        // [PN] Renderer free: worker idle and not about to lock; done flag covers the window.
        if (phase == I_UPLOAD_PHASE_IDLE
         && (!upload_job_pending || SDL_AtomicGet(&upload_worker_done) != 0))
            return 0;

        if (SDL_AtomicGet(&upload_worker_done) != 0)
            return 0;

#ifdef _WIN32
        YieldProcessor();
#else
        SDL_Delay(0);
#endif
    }
}

static void I_UploadEndPresent(void)
{
    SDL_AtomicLock(&upload_phase_lock);
    if (upload_phase == I_UPLOAD_PHASE_PRESENTING)
        upload_phase = I_UPLOAD_PHASE_COPYING;
    SDL_AtomicUnlock(&upload_phase_lock);
}

// [PN] Enable multithread protection on the D3D11 device: the worker uses it
// directly. Checked at runtime because SDL may fall back from the requested driver.
static void I_UploadEnableThreadSafeDevice(void)
{
#if defined(_WIN32) && defined(SDL_HINT_RENDER_DIRECT3D_THREADSAFE)
    if (upload_allowed && !vid_force_software_renderer)
    {
        SDL_SetHintWithPriority(SDL_HINT_RENDER_DIRECT3D_THREADSAFE,
                                "1", SDL_HINT_OVERRIDE);
    }
#endif
}

// [PN] Pipeline needs D3D11 and an engine calling I_BeginFrame() (Doom only:
// Heretic/Hexen redraw the status bar incrementally on one persistent surface).
static boolean I_UploadIsDirect3D11(void)
{
#if defined(_WIN32) && defined(SDL_HINT_RENDER_DIRECT3D_THREADSAFE)
    SDL_RendererInfo info;

    if (!upload_allowed)
        return false;

    if (SDL_GetRendererInfo(renderer, &info) != 0 || info.name == NULL)
        return false;

    return (SDL_strcasecmp(info.name, "direct3d11") == 0);
#else
    return false;
#endif
}

#if defined(I_UPLOAD_DIRECT_D3D11)
// [PN] Private SDL 2.32.10 struct layouts (SDL_sysrender.h, SDL_render_d3d11.c);
// the compile-time version gate keeps them in sync with the headers.
typedef struct
{
    const void *magic;
    Uint32 format;
    int access;
    int w;
    int h;
    int modMode;
    SDL_BlendMode blendMode;
    SDL_ScaleMode scaleMode;
    SDL_Color color;
    SDL_Renderer *renderer;
    SDL_Texture *native;
    void *yuv;
    void *pixels;
    int pitch;
    SDL_Rect locked_rect;
    SDL_Surface *locked_surface;
    Uint32 last_command_generation;
    void *driverdata;
} i_upload_sdltexture_t;

typedef struct
{
    ID3D11Texture2D *mainTexture;
    ID3D11ShaderResourceView *mainTextureResourceView;
    ID3D11RenderTargetView *mainTextureRenderTargetView;
    ID3D11Texture2D *stagingTexture;
    int lockedTexturePositionX;
    int lockedTexturePositionY;
    int scaleMode;
} i_upload_d3dtexture_t;

// [PN] Mapping a texture the GPU is still reading stalls, so keep a small ring
// of spare streaming textures and reuse the one idle for several frames.
#define I_UPLOAD_RING_EXTRA 4

static SDL_Texture *upload_ring[I_UPLOAD_RING_EXTRA];
static int upload_ring_count;
static int upload_ring_pos;
static ID3D11Device *upload_d3d_device;
static ID3D11DeviceContext *upload_d3d_context;
static SDL_atomic_t upload_direct_ok;

// [PN] I_DOOM_NO_DIRECT_UPLOAD (non-empty, not "0") forces the SDL_LockTexture()
// path at runtime; read on every reconfigure.
static boolean I_UploadDirectAllowed(void)
{
    const char *const env = getenv("I_DOOM_NO_DIRECT_UPLOAD");

    return (env == NULL || env[0] == '\0' || (env[0] == '0' && env[1] == '\0'));
}

// [PN] Also verify the loaded SDL library version: a shared SDL2.dll may differ
// from the 2.32.10 headers the private layouts were copied from.
static boolean I_UploadDirectRuntimeVersionOK(void)
{
    SDL_version version;

    SDL_GetVersion(&version);
    return (version.major == 2 && version.minor == 32 && version.patch == 10);
}

static boolean I_UploadDirectAcquireDevice(void)
{
    if (upload_d3d_context != NULL)
        return true;

    upload_d3d_device = SDL_RenderGetD3D11Device(renderer);
    if (upload_d3d_device == NULL)
        return false;

    ID3D11Device_GetImmediateContext(upload_d3d_device, &upload_d3d_context);
    if (upload_d3d_context == NULL)
    {
        ID3D11Device_Release(upload_d3d_device);
        upload_d3d_device = NULL;
        return false;
    }

    return true;
}

static void I_UploadDirectReleaseDevice(void)
{
    if (upload_d3d_context != NULL)
    {
        ID3D11DeviceContext_Release(upload_d3d_context);
        upload_d3d_context = NULL;
    }
    if (upload_d3d_device != NULL)
    {
        ID3D11Device_Release(upload_d3d_device);
        upload_d3d_device = NULL;
    }
}

// [PN] Return the ID3D11 texture behind an SDL streaming texture, or NULL if any
// field/descriptor check fails; the caller then keeps the SDL_LockTexture() path.
static ID3D11Texture2D *I_UploadDirectTexture(SDL_Texture *tex)
{
    const i_upload_sdltexture_t *const sdl =
        (const i_upload_sdltexture_t *)tex;
    const i_upload_d3dtexture_t *d3d;
    D3D11_TEXTURE2D_DESC desc;

    if (tex == NULL || upload_d3d_context == NULL)
        return NULL;

    if (sdl->magic == NULL
     || sdl->format != SDL_PIXELFORMAT_ARGB8888
     || sdl->access != SDL_TEXTUREACCESS_STREAMING
     || sdl->w != SCREENHEIGHT || sdl->h != SCREENWIDTH
     || sdl->renderer != renderer
     || sdl->native != NULL || sdl->yuv != NULL
     || sdl->driverdata == NULL)
        return NULL;

    d3d = (const i_upload_d3dtexture_t *)sdl->driverdata;
    if (d3d->mainTexture == NULL || d3d->stagingTexture != NULL)
        return NULL;

    memset(&desc, 0, sizeof(desc));
    ID3D11Texture2D_GetDesc(d3d->mainTexture, &desc);
    if (desc.Width != (UINT)SCREENHEIGHT || desc.Height != (UINT)SCREENWIDTH
     || desc.MipLevels != 1 || desc.ArraySize != 1
     || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM
     || desc.SampleDesc.Count != 1
     || desc.Usage != D3D11_USAGE_DYNAMIC
     || (desc.CPUAccessFlags & D3D11_CPU_ACCESS_WRITE) == 0
     || (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0)
        return NULL;

    return d3d->mainTexture;
}

static void I_UploadRingDestroy(void)
{
    while (upload_ring_count > 0)
    {
        --upload_ring_count;
        SDL_DestroyTexture(upload_ring[upload_ring_count]);
        upload_ring[upload_ring_count] = NULL;
    }
    upload_ring_pos = 0;
}

static boolean I_UploadRingCreate(void)
{
    SDL_ScaleMode scale_mode = SDL_ScaleModeNearest;

    while (upload_ring_count < I_UPLOAD_RING_EXTRA)
    {
        SDL_Texture *const tex = SDL_CreateTexture(renderer,
                                                   SDL_PIXELFORMAT_ARGB8888,
                                                   SDL_TEXTUREACCESS_STREAMING,
                                                   SCREENHEIGHT, SCREENWIDTH);
        if (tex == NULL)
        {
            I_UploadRingDestroy();
            return false;
        }

        // Same filtering as the shown texture (see I_UploadReconfigure).
        if (texture != NULL
         && SDL_GetTextureScaleMode(texture, &scale_mode) == 0)
            SDL_SetTextureScaleMode(tex, scale_mode);

        upload_ring[upload_ring_count++] = tex;
    }

    upload_ring_pos = 0;
    return true;
}

// [PN] Decide whether direct uploads can start and prepare the ring, before
// waking the worker: it only reads the atomic and validated textures.
static void I_UploadDirectSetup(boolean active)
{
    SDL_AtomicSet(&upload_direct_ok, 0);

    if (!active || !I_UploadDirectAllowed()
     || !I_UploadDirectRuntimeVersionOK() || !I_UploadIsDirect3D11())
        return;

    if (!I_UploadDirectAcquireDevice())
        return;

    if (upload_ring_count == 0 && !I_UploadRingCreate())
        return;

    // [PN] Validate every object that can become an upload target (textures move roles).
    if (I_UploadDirectTexture(texture) == NULL
     || I_UploadDirectTexture(upload_texture_next) == NULL)
    {
        I_UploadRingDestroy();
        return;
    }
    for (int i = 0; i < upload_ring_count; ++i)
    {
        if (I_UploadDirectTexture(upload_ring[i]) == NULL)
        {
            I_UploadRingDestroy();
            return;
        }
    }

    SDL_AtomicSet(&upload_direct_ok, 1);
}
#endif

// [PN] Swap in the finished upload: the previously shown texture goes to the
// ring's back (or the original two-texture swap without a ring).
static void I_UploadSwapTextures(void)
{
    SDL_Texture *const previous = texture;

    texture = upload_texture_next;

#if defined(I_UPLOAD_DIRECT_D3D11)
    if (upload_ring_count > 0)
    {
        upload_texture_next = upload_ring[upload_ring_pos];
        upload_ring[upload_ring_pos] = previous;
        upload_ring_pos = (upload_ring_pos + 1) % upload_ring_count;
        return;
    }
#endif

    upload_texture_next = previous;
}

// [PN] With spare logical CPUs pin the upload thread to the last one, so its
// copy does not contend with the render pool or the main thread for a core.
static void I_UploadPinThread(void)
{
#if defined(_WIN32)
    DWORD_PTR process_mask, system_mask;
    int cpu = -1;

    if (I_ThreadsNumThreads() >= SDL_GetCPUCount())
        return;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask))
        return;
    if (process_mask == 0 || (process_mask & (process_mask - 1)) == 0)
        return;

    for (int i = 0; i < (int)(sizeof(DWORD_PTR) * 8); ++i)
    {
        if (process_mask & ((DWORD_PTR)1 << i))
            cpu = i;
    }
    if (cpu > 0)
        SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << cpu);
#endif
}

static int I_UploadThread(void *unused)
{
    (void)unused;

    I_UploadPinThread();

    for (;;)
    {
        SDL_SemWait(upload_wake_sem);

        if (upload_thread_quit)
            break;

        I_UploadSetPhase(I_UPLOAD_PHASE_LOCKING);
        {
            void *pixels = NULL;
            int pitch = 0;
            int lock_kind = 0; // 1 = SDL_LockTexture, 2 = direct D3D11 Map
#if defined(I_UPLOAD_DIRECT_D3D11)
            ID3D11Texture2D *direct = NULL;

            // [PN] Fast path: write straight into SDL's dynamic streaming texture, skipping
            // the staging texture and copy of SDL_LockTexture()/SDL_UnlockTexture().
            if (SDL_AtomicGet(&upload_direct_ok) != 0)
            {
                D3D11_MAPPED_SUBRESOURCE mapped;

                direct = I_UploadDirectTexture(upload_tex);
                if (direct != NULL
                 && SUCCEEDED(ID3D11DeviceContext_Map(upload_d3d_context,
                                                      (ID3D11Resource *)direct, 0,
                                                      D3D11_MAP_WRITE_DISCARD, 0,
                                                      &mapped)))
                {
                    pixels = mapped.pData;
                    pitch = mapped.RowPitch;
                    lock_kind = 2;
                }
                else
                {
                    direct = NULL;
                    SDL_AtomicSet(&upload_direct_ok, 0);
                }
            }
#endif

            if (lock_kind == 0
             && SDL_LockTexture(upload_tex, NULL, &pixels, &pitch) == 0)
                lock_kind = 1;

            if (lock_kind != 0)
            {
                i_uploadcopy_t copy;

                copy.row_bytes = SDL_min(SCREENHEIGHT * 4,
                                         SDL_min(upload_pitch, pitch));
                copy.dst = (byte *)pixels;
                copy.src = (const byte *)upload_pixels;
                copy.src_pitch = upload_pitch;
                copy.dst_pitch = pitch;
                I_UploadSetPhase(I_UPLOAD_PHASE_COPYING);
                if (!I_UploadCopyNT(copy.dst, copy.dst_pitch, copy.src,
                                    copy.src_pitch, SCREENWIDTH, copy.row_bytes))
                {
                    I_UploadCopyRange(&copy, 0, SCREENWIDTH);
                }

                // [PN] Do not unlock while the main thread presents the other texture:
                // the SDL renderer is not thread-safe.
                for (;;)
                {
                    boolean may_finish = false;

                    SDL_AtomicLock(&upload_phase_lock);
                    if (upload_phase == I_UPLOAD_PHASE_COPYING)
                    {
                        upload_phase = I_UPLOAD_PHASE_COPY_DONE;
                        may_finish = true;
                    }
                    SDL_AtomicUnlock(&upload_phase_lock);

                    if (may_finish)
                        break;
#ifdef _WIN32
                    YieldProcessor();
#else
                    SDL_Delay(0);
#endif
                }

#if defined(I_UPLOAD_DIRECT_D3D11)
                if (lock_kind == 2)
                    ID3D11DeviceContext_Unmap(upload_d3d_context,
                                              (ID3D11Resource *)direct, 0);
                else
#endif
                    SDL_UnlockTexture(upload_tex);
                upload_result = 0;
            }
            else
            {
                upload_result = SDL_UpdateTexture(upload_tex, NULL,
                                                  upload_pixels, upload_pitch);
            }
        }
        I_UploadSetPhase(I_UPLOAD_PHASE_IDLE);
        SDL_AtomicSet(&upload_worker_done, 1);
        SDL_SemPost(upload_done_sem);
    }

    return 0;
}

static boolean I_UploadEnsureThread(void)
{
    if (upload_thread != NULL)
        return true;

    if (upload_wake_sem == NULL)
        upload_wake_sem = SDL_CreateSemaphore(0);
    if (upload_done_sem == NULL)
        upload_done_sem = SDL_CreateSemaphore(0);

    if (upload_wake_sem == NULL || upload_done_sem == NULL)
        return false;

    upload_thread_quit = false;
    upload_thread = SDL_CreateThread(I_UploadThread, "i_upload", NULL);

    if (upload_thread == NULL)
    {
        SDL_DestroySemaphore(upload_wake_sem);
        SDL_DestroySemaphore(upload_done_sem);
        upload_wake_sem = NULL;
        upload_done_sem = NULL;
        return false;
    }

    return true;
}

// [PN] Wait for the outstanding upload. On failure the pipeline is switched off
// and the inline path takes over.
static boolean I_UploadWaitIdle(void)
{
    if (!upload_job_pending)
        return true;

    SDL_SemWait(upload_done_sem);
    upload_job_pending = false;

    if (upload_result != 0)
    {
        upload_async = false;
        upload_failed = true;
        upload_swap_pending = false;
        upload_have_frame = false;
        upload_new_frame = false;
        upload_clean_shot = false;
        return false;
    }

    upload_new_frame = true;
    return true;
}

static void I_UploadReset(void)
{
    upload_job_pending = false;
    upload_swap_pending = false;
    upload_have_frame = false;
    upload_new_frame = false;
    upload_clean_shot = false;
    SDL_AtomicSet(&upload_worker_done, 0);
    I_UploadSetPhase(I_UPLOAD_PHASE_IDLE);
}

static void I_UploadStart(void)
{
    upload_tex = upload_texture_next;
    upload_pixels = argbbuffer->pixels;
    upload_pitch = argbbuffer->pitch;
    SDL_AtomicSet(&upload_worker_done, 0);
    upload_job_pending = true;
    SDL_SemPost(upload_wake_sem);
}

// [PN] Sync upload: locking the streaming texture keeps the staging create/map/copy
// sequence but lets the pixel copy run on the render pool.
static void I_UploadFrameSync(void)
{
    void *pixels = NULL;
    int pitch = 0;

    if (SDL_LockTexture(texture, NULL, &pixels, &pitch) == 0)
    {
        i_uploadcopy_t copy;

        copy.row_bytes = SDL_min(argbbuffer->w * 4,
                                 SDL_min(argbbuffer->pitch, pitch));
        copy.dst = (byte *)pixels;
        copy.src = (const byte *)argbbuffer->pixels;
        copy.src_pitch = argbbuffer->pitch;
        copy.dst_pitch = pitch;

        if (argbbuffer->h >= 16
         && (size_t)argbbuffer->h * copy.row_bytes >= I_UPLOAD_PARALLEL_MIN_BYTES
         && I_ThreadsNumThreads() > 1)
        {
            I_ThreadsRunRange(argbbuffer->h, I_UPLOAD_CHUNK_ROWS,
                              I_UploadCopyRange, &copy);
        }
        else
        {
            I_UploadCopyRange(&copy, 0, argbbuffer->h);
        }

        SDL_UnlockTexture(texture);
    }
    else
    {
        SDL_UpdateTexture(texture, NULL, argbbuffer->pixels, argbbuffer->pitch);
    }
}

static void I_UploadShutdown(void)
{
    if (upload_job_pending)
        I_UploadWaitIdle();
    upload_async = false;
    upload_failed = false;
    I_UploadReset();

    if (upload_thread != NULL)
    {
        upload_thread_quit = true;
        SDL_SemPost(upload_wake_sem);
        SDL_WaitThread(upload_thread, NULL);
        upload_thread = NULL;
    }

    if (upload_wake_sem != NULL)
    {
        SDL_DestroySemaphore(upload_wake_sem);
        upload_wake_sem = NULL;
    }
    if (upload_done_sem != NULL)
    {
        SDL_DestroySemaphore(upload_done_sem);
        upload_done_sem = NULL;
    }

#if defined(I_UPLOAD_DIRECT_D3D11)
    SDL_AtomicSet(&upload_direct_ok, 0);
    I_UploadRingDestroy();
    I_UploadDirectReleaseDevice();
#endif
}

// [PN] Decide whether the async pipeline can run and ensure its surface/thread exist.
static void I_UploadReconfigure(void)
{
    upload_async = false;
    upload_failed = false;
    I_UploadReset();
#if defined(I_UPLOAD_DIRECT_D3D11)
    SDL_AtomicSet(&upload_direct_ok, 0);
#endif

    // [PN] Cache the renderer check; I_BeginFrame() would otherwise query it every frame.
    upload_d3d11 = I_UploadIsDirect3D11();
    if (!upload_d3d11)
        return;

    if (!I_UploadEnsureThread())
        return;

    if (upload_surface == NULL)
    {
        upload_surface = SDL_CreateRGBSurfaceWithFormat(
            0, SCREENHEIGHT, SCREENWIDTH, 32, SDL_PIXELFORMAT_ARGB8888);
    }

    if (upload_surface == NULL)
        return;

    if (upload_texture_next == NULL)
    {
        SDL_ScaleMode scale_mode = SDL_ScaleModeNearest;

        upload_texture_next = SDL_CreateTexture(renderer,
                                                SDL_PIXELFORMAT_ARGB8888,
                                                SDL_TEXTUREACCESS_STREAMING,
                                                SCREENHEIGHT, SCREENWIDTH);

        // [PN] CreateUpscaledTexture() leaves "linear" scale quality; give the upload
        // target the shown texture's mode or alternating textures make edges shimmer.
        if (upload_texture_next != NULL && texture != NULL)
        {
            if (SDL_GetTextureScaleMode(texture, &scale_mode) != 0)
                scale_mode = SDL_ScaleModeNearest;
            SDL_SetTextureScaleMode(upload_texture_next, scale_mode);
        }
    }

    if (upload_texture_next == NULL)
        return;

    // [PN] The pipeline adds latency, so only for uncapped mode and demos
    // (vid_uncapped_fps || singletics); capped play keeps the direct path.
    upload_async = (vid_uncapped_fps || singletics);

#if defined(I_UPLOAD_DIRECT_D3D11)
    // [PN] Only prepare the ring when async is about to run; failure leaves
    // the regular SDL_LockTexture() upload in place.
    I_UploadDirectSetup(upload_async);
#endif
}

// [PN] Called by D_Display at frame start: switch to the surface the worker is
// not uploading, so wipes and mid-frame I_FinishUpdate() stay on one surface.
void I_BeginFrame(void)
{
    const boolean wanted = (upload_allowed && !upload_failed
                         && (vid_uncapped_fps || singletics)
                         && upload_d3d11);

    if (wanted && !upload_async)
    {
        // Uncapped mode was enabled from the menu after startup.
        I_UploadReconfigure();
    }
    else if (!wanted && upload_async)
    {
        // Uncapped mode was switched off: drop back to the inline upload.
        if (upload_job_pending)
            I_UploadWaitIdle();
        upload_async = false;
        I_UploadReset();
    }

    if (upload_async && upload_swap_pending)
    {
        SDL_Surface *const previous = argbbuffer;

        argbbuffer = upload_surface;
        upload_surface = previous;
        I_VideoBuffer = argbbuffer->pixels;
        V_RestoreBuffer();
        upload_swap_pending = false;
    }
}

boolean I_AsyncUploadActive(void)
{
    return upload_async;
}

// [PN] Doom main loop: enables the asynchronous pipeline before I_InitGraphics().
void I_EnableAsyncUpload(void)
{
    upload_allowed = true;
}

// [PN] Engines with an incremental classic status bar only allow the async
// pipeline while a full-frame screen (fullscreen HUD) is being drawn.
void I_AsyncUploadSetAllowed(boolean allowed)
{
    upload_allowed = allowed;
}

// [PN] Screen wipes reuse one buffer across several I_FinishUpdate() calls:
// flush the async upload and use the inline path for the wipe.
void I_AsyncUploadPause(void)
{
    if (!upload_async)
        return;

    if (upload_job_pending)
        I_UploadWaitIdle();
    upload_async = false;
    I_UploadReset();
}

void I_AsyncUploadResume(void)
{
    if (!upload_allowed || upload_failed || upload_thread == NULL
     || upload_surface == NULL || upload_texture_next == NULL)
        return;

    if (!(vid_uncapped_fps || singletics) || !upload_d3d11)
        return;

    I_UploadReset();
    upload_async = true;
}


// -----------------------------------------------------------------------------
// Frame presentation and screenshots
// -----------------------------------------------------------------------------

static void LimitTextureSize(int *w_upscale, int *h_upscale)
{
    SDL_RendererInfo rinfo;
    int orig_w, orig_h;

    orig_w = *w_upscale;
    orig_h = *h_upscale;

    // Query renderer and limit to maximum texture dimensions of hardware:
    if (SDL_GetRendererInfo(renderer, &rinfo) != 0)
    {
        I_Error("CreateUpscaledTexture: SDL_GetRendererInfo() call failed: %s",
                SDL_GetError());
    }

    while (*w_upscale * SCREENWIDTH > rinfo.max_texture_width)
    {
        --*w_upscale;
    }
    while (*h_upscale * SCREENHEIGHT > rinfo.max_texture_height)
    {
        --*h_upscale;
    }

    if ((*w_upscale < 1 && rinfo.max_texture_width > 0) ||
        (*h_upscale < 1 && rinfo.max_texture_height > 0))
    {
        I_Error("CreateUpscaledTexture: Can't create a texture big enough for "
                "the whole screen! Maximum texture size %dx%d",
                rinfo.max_texture_width, rinfo.max_texture_height);
    }

    // We limit the amount of texture memory used for the intermediate buffer,
    // since beyond a certain point there are diminishing returns. Also,
    // depending on the hardware there may be performance problems with very
    // huge textures, so the user can use this to reduce the maximum texture
    // size if desired.

    if (vid_max_scaling_buffer_pixels < SCREENAREA)
    {
        I_Error("CreateUpscaledTexture: vid_max_scaling_buffer_pixels too small "
                "to create a texture buffer: %d < %d",
                vid_max_scaling_buffer_pixels, SCREENAREA);
    }

    while (*w_upscale * *h_upscale * SCREENAREA
           > vid_max_scaling_buffer_pixels)
    {
        if (*w_upscale > *h_upscale)
        {
            --*w_upscale;
        }
        else
        {
            --*h_upscale;
        }
    }

    if (*w_upscale != orig_w || *h_upscale != orig_h)
    {
        printf("CreateUpscaledTexture: Limited texture size to %dx%d "
               "(max %d pixels, max texture size %dx%d)\n",
               *w_upscale * SCREENWIDTH, *h_upscale * SCREENHEIGHT,
               vid_max_scaling_buffer_pixels,
               rinfo.max_texture_width, rinfo.max_texture_height);
    }
}

static void CreateUpscaledTexture(boolean force)
{
    int w, h;
    int h_upscale, w_upscale;
    static int h_upscale_old, w_upscale_old;

    // Get the size of the renderer output. The units this gives us will be
    // real world pixels, which are not necessarily equivalent to the screen's
    // window size (because of highdpi).
    if (SDL_GetRendererOutputSize(renderer, &w, &h) != 0)
    {
        I_Error("Failed to get renderer output size: %s", SDL_GetError());
    }

    // When the screen or window dimensions do not match the aspect ratio
    // of the texture, the rendered area is scaled down to fit. Calculate
    // the actual dimensions of the rendered area.

    if (w * actualheight < h * SCREENWIDTH)
    {
        // Tall window.

        h = w * actualheight / SCREENWIDTH;
    }
    else
    {
        // Wide window.

        w = h * SCREENWIDTH / actualheight;
    }

    // Pick texture size the next integer multiple of the screen dimensions.
    // If one screen dimension matches an integer multiple of the original
    // resolution, there is no need to overscale in this direction.

    w_upscale = (w + SCREENWIDTH - 1) / SCREENWIDTH;
    h_upscale = (h + SCREENHEIGHT - 1) / SCREENHEIGHT;

    // Minimum texture dimensions of 320x200.

    if (w_upscale < 1)
    {
        w_upscale = 1;
    }
    if (h_upscale < 1)
    {
        h_upscale = 1;
    }

    LimitTextureSize(&w_upscale, &h_upscale);

    // Create a new texture only if the upscale factors have actually changed.

    if (h_upscale == h_upscale_old && w_upscale == w_upscale_old && !force)
    {
        return;
    }

    h_upscale_old = h_upscale;
    w_upscale_old = w_upscale;

    // Set the scaling quality for rendering the upscaled texture to "linear",
    // which looks much softer and smoother than "nearest" but does a better
    // job at downscaling from the upscaled texture to screen.

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");

    SDL_Texture *new_texture, *old_texture;

    new_texture = SDL_CreateTexture(renderer,
                                    SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_TARGET,
                                    w_upscale * SCREENWIDTH,
                                    h_upscale * SCREENHEIGHT);

    old_texture = texture_upscaled;
    texture_upscaled = new_texture;

    if (old_texture != NULL)
    {
        SDL_DestroyTexture(old_texture);
    }
}

// [PN] Render the transposed streaming texture into a W×H destination space
// (window logical size or a target texture), un-rotating it to normal
// orientation. Semantics verified against SDL software and direct3d11.
static void PresentTransposed(SDL_Texture *tex, int W, int H)
{
    SDL_Rect d;

    d.w = H;
    d.h = W;
    d.x = (W - H) / 2;
    d.y = (H - W) / 2;

    SDL_RenderCopyEx(renderer, tex, NULL, &d, 90.0, NULL, SDL_FLIP_VERTICAL);
}

// [PN] Present the streaming texture (caller runs SDL_RenderPresent); separate
// so the async path can freeze the last normal frame without uploading.
static void I_PresentFrame(void)
{
    // Make sure the pillarboxes are kept clear each frame.

    SDL_RenderClear(renderer);

    if (vid_smooth_scaling && !vid_force_software_renderer)
    {
        // [PN] Rotate the transposed texture into the upscaled target, which
        // stays in normal orientation; its pixel dimensions are the destination
        // space here (targets ignore the logical size).

        int tw = SCREENWIDTH, th = SCREENHEIGHT;

        SDL_QueryTexture(texture_upscaled, NULL, NULL, &tw, &th);
        SDL_SetRenderTarget(renderer, texture_upscaled);
        PresentTransposed(texture, tw, th);

        // Finally, render this upscaled texture to screen using linear scaling.

        SDL_SetRenderTarget(renderer, NULL);
        SDL_RenderCopy(renderer, texture_upscaled, NULL, NULL);
    }
    else
    {
        SDL_SetRenderTarget(renderer, NULL);
        // [PN] Un-transpose on presentation into the logical window space.
        PresentTransposed(texture, SCREENWIDTH, actualheight);
    }

    if (curpane)
    {
        SDL_SetTextureAlphaMod(curpane, pane_alpha);
        SDL_RenderCopy(renderer, curpane, NULL, NULL);
    }
}

//
// I_FinishUpdate
//
void I_FinishUpdate(void)
{
    if (!initialized)
        return;

    if (noblit)
        return;

    if (need_resize)
    {
        if (SDL_GetTicks() > last_resize_time + vid_resize_delay)
        {
            // When the window is resized (we're not in vid_fullscreen mode),
            // save the new window size.
            const int flags = SDL_GetWindowFlags(screen);
            if ((flags & SDL_WINDOW_FULLSCREEN_DESKTOP) == 0)
            {
                SDL_GetWindowSize(screen, &vid_window_width, &vid_window_height);

                // Adjust the window by resizing again so that the window
                // is the right aspect ratio.
                AdjustWindowSize();
                SDL_SetWindowSize(screen, vid_window_width, vid_window_height);
            }
            CreateUpscaledTexture(false);
            need_resize = false;
        }
        else
        {
            return;
        }
    }

    UpdateGrab();

#if 0 // SDL2-TODO
    // Don't update the screen if the window isn't visible.
    // Not doing this breaks under Windows when we alt-tab away
    // while vid_fullscreen.

    if (!(SDL_GetAppState() & SDL_APPACTIVE))
        return;
#endif

    // [crispy] [AM] Real FPS counter
    if (vid_showfps)
    {
        static int lastmili;
        static int fpscount;

        fpscount++;

        const uint32_t i = SDL_GetTicks();
        const int mili = i - lastmili;

        // Update FPS counter every 1/4th of second
        if (mili >= 250)
        {
            id_fps_value = (fpscount * 1000) / mili;
            fpscount = 0;
            lastmili = i;
        }
    }

    // Draw disk icon before blit, if necessary.
    if (vid_diskicon && diskicon_enabled)
        V_DrawDiskIcon();

    if (upload_async && upload_swap_pending)
    {
        // [PN] Inter-frame redraw (SDL resize between frames): finish and show the
        // uploaded frame, keep the pipeline state for the next I_BeginFrame().
        I_UploadWaitIdle();

        if (upload_async)
        {
            if (upload_new_frame)
            {
                I_UploadSwapTextures();
                upload_new_frame = false;
                upload_have_frame = true;
            }

            if (upload_have_frame)
            {
                I_PresentFrame();
                SDL_RenderPresent(renderer);
            }
        }
        else
        {
            I_UploadFrameSync();
            I_PresentFrame();
            SDL_RenderPresent(renderer);
        }
    }
    else if (upload_async)
    {
        if (cleanshot_pending)
        {
            // [PN] Clean shot: finish the upload in flight, freeze the last normal frame,
            // then upload the world-only frame into the off-screen texture for the read.
            I_UploadWaitIdle();

            if (!upload_async)
            {
                I_UploadFrameSync();
                return;
            }

            if (upload_new_frame)
            {
                I_UploadSwapTextures();
                upload_new_frame = false;
                upload_have_frame = true;
            }

            if (upload_have_frame)
            {
                I_PresentFrame();
                SDL_RenderPresent(renderer);
            }

            SDL_UpdateTexture(upload_texture_next, NULL,
                              argbbuffer->pixels, argbbuffer->pitch);

            // [PN] Read the clean frame from "texture"; the last normal frame stays in
            // upload_texture_next and is swapped back after the read.
            {
                SDL_Texture *const swap = texture;
                texture = upload_texture_next;
                upload_texture_next = swap;
            }
            upload_clean_shot = upload_have_frame;
            upload_have_frame = false;
            return;
        }

        boolean presented = false;

        // [PN] Present the last completed frame before waiting for the upload: the
        // phase handshake overlaps presentation with the worker's copy.
        if (upload_have_frame)
        {
            const int claim = I_UploadBeginPresent();

            I_PresentFrame();
            SDL_RenderPresent(renderer);
            if (claim > 0)
                I_UploadEndPresent();
            presented = true;
        }

        I_UploadWaitIdle();

        if (upload_async)
        {
            if (upload_new_frame)
            {
                I_UploadSwapTextures();
                upload_new_frame = false;
                upload_have_frame = true;
            }

            // [PN] First frame after enabling / clean shot: show the frame just uploaded.
            if (!presented && upload_have_frame)
            {
                I_PresentFrame();
                SDL_RenderPresent(renderer);
            }

            // [PN] Hand the rendered frame to the worker; I_BeginFrame() swaps surfaces next.
            I_UploadStart();
            upload_swap_pending = true;
        }
        else
        {
            I_UploadFrameSync();
            I_PresentFrame();
            SDL_RenderPresent(renderer);
        }
    }
    else
    {
        I_UploadFrameSync();

        // [PN] Clean screenshot: upload only, present nothing. The screen freezes
        // on the last normal frame while I_RenderReadPixels grabs the uploaded
        // texture off-screen below.
        if (cleanshot_pending)
        {
            return;
        }

        I_PresentFrame();
        SDL_RenderPresent(renderer);
    }

    if (vid_uncapped_fps && !singletics)
    {
        // Limit framerate
        if (vid_fpslimit >= TICRATE)
        {
            uint64_t target_time = 1000000ull / vid_fpslimit;
            static uint64_t start_time;

            while (1)
            {
                uint64_t current_time = I_GetTimeUS();
                uint64_t elapsed_time = current_time - start_time;
                uint64_t remaining_time = 0;

                if (elapsed_time >= target_time)
                {
                    start_time = current_time;
                    break;
                }

                remaining_time = target_time - elapsed_time;

                if (remaining_time > 1000)
                {
                    I_Sleep((remaining_time - 1000) / 1000);
                }
            }
        }
    }
}

//
// I_ReadScreen
//
void I_ReadScreen(pixel_t *scr)
{
    memcpy(scr, I_VideoBuffer, SCREENAREA * sizeof(*scr));
}

// [crispy] take screenshot of the rendered image

void I_RenderReadPixels(byte **data, int *w, int *h)
{
    SDL_Rect rect;

    // [PN] Wait for the upload worker before reading pixels back (screenshots only).
    if (upload_async)
        I_UploadWaitIdle();

    // [crispy] adjust cropping rectangle if necessary
    rect.x = rect.y = 0;
    SDL_GetRendererOutputSize(renderer, &rect.w, &rect.h);
    int temp;
    if (vid_aspect_ratio_correct)
    {
        if (rect.w * actualheight > rect.h * SCREENWIDTH)
        {
            temp = rect.w;
            rect.w = rect.h * SCREENWIDTH / actualheight;
            rect.x = (temp - rect.w) / 2;
        }
        else if (rect.h * SCREENWIDTH > rect.w * actualheight)
        {
            temp = rect.h;
            rect.h = rect.w * actualheight / SCREENWIDTH;
            rect.y = (temp - rect.h) / 2;
        }
    }

    // [crispy] native PNG pixel format
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    const uint32_t png_format = SDL_PIXELFORMAT_ABGR8888;
#else
    const uint32_t png_format = SDL_PIXELFORMAT_RGBA8888;
#endif
    SDL_PixelFormat *const format = SDL_AllocFormat(png_format);
    temp = rect.w * format->BytesPerPixel; // [crispy] pitch

    // [crispy] allocate memory for screenshot image
    byte *const pixels = malloc((size_t)rect.h * temp);

    // [PN] Clean screenshot: the screen is frozen on the last normal frame and the
    // clean frame only lives in the streaming texture, so render it into a private
    // off-screen target and read back from there, never touching the back buffer.
    if (cleanshot_pending)
    {
        static SDL_Texture *shot;
        static int shot_w, shot_h;

        if (shot == NULL || shot_w != rect.w || shot_h != rect.h)
        {
            if (shot != NULL)
            {
                SDL_DestroyTexture(shot);
            }
            shot = SDL_CreateTexture(renderer,
                                     SDL_PIXELFORMAT_ARGB8888,
                                     SDL_TEXTUREACCESS_TARGET,
                                     rect.w, rect.h);
            shot_w = rect.w;
            shot_h = rect.h;
        }

        SDL_SetRenderTarget(renderer, shot);
        SDL_RenderClear(renderer);
        // [PN] The streaming texture holds a transposed image; un-rotate it
        // into the screen-oriented shot target.
        PresentTransposed(texture, rect.w, rect.h);
        SDL_RenderFlush(renderer);

        rect.x = rect.y = 0;
        SDL_RenderReadPixels(renderer, &rect, format->format, pixels, temp);
        SDL_SetRenderTarget(renderer, NULL);

        // [PN] Restore the last normal frame (in the other texture) after the clean
        // shot read, so the next present shows it.
        if (upload_async && upload_clean_shot)
        {
            SDL_Texture *const swap = texture;

            texture = upload_texture_next;
            upload_texture_next = swap;
            upload_clean_shot = false;
            upload_have_frame = true;
        }
    }
    else
    {
        // [crispy] As far as I understand the issue, SDL_RenderPresent()
        // may return early, i.e. before it has actually finished rendering the
        // current texture to screen -- from where we want to capture it.
        // However, it does never return before it has finished rendering the
        // *previous* texture.
        // Thus, we add a second call to SDL_RenderPresent() here to make sure
        // that it has at least finished rendering the previous texture, which
        // already contains the scene that we actually want to capture.
        if (post_rendering_hook)
        {
            if (vid_smooth_scaling && !vid_force_software_renderer)
                SDL_RenderCopy(renderer, texture_upscaled, NULL, NULL);
            else
                PresentTransposed(texture, SCREENWIDTH, actualheight);
            SDL_RenderPresent(renderer);
        }

        SDL_RenderReadPixels(renderer, &rect, format->format, pixels, temp);
    }

    *data = pixels;
    *w = rect.w;
    *h = rect.h;

    SDL_FreeFormat(format);
}


// -----------------------------------------------------------------------------
// Palette and colour panes
// -----------------------------------------------------------------------------

//
// I_SetPalette
//

void I_SetPalette(int palette)
{
    // [PN] Alpha values for palette flash effects (cases 13-27).
    // Each row corresponds to a palette case, with 4 intensity levels:
    // [Full intensity, Half intensity, Quarter intensity, Minimal visibility/Off].
    static const int alpha_values[15][4] = {
        {  31,  16,   8,   4 }, // case 13
        {  51,  26,  12,  10 }, // case 14
        {  76,  38,  19,  11 }, // case 15
        { 102,  51,  26,  12 }, // case 16
        { 127,  64,  32,  13 }, // case 17
        { 153,  77,  38,  14 }, // case 18
        { 178,  89,  45,  15 }, // case 19
        { 204, 102,  51,  16 }, // case 20
        { 128,  64,  32,  16 }, // case 21
        { 127,  64,  32,   0 }, // case 22
        { 106,  53,  27,   0 }, // case 23
        {  52,  26,  13,   0 }, // case 24
        { 127,  64,  32,   0 }, // case 25
        {  96,  48,  24,   0 }, // case 26
        {  72,  36,  18,   0 }  // case 27
    };

    // [JN] Don't change palette while demo warp.
    if (demowarp)
    {
        return;
    }

    switch (palette)
    {
        case 0:
            curpane = NULL;
            break;
        case 1:
            if (vis_smooth_palette)
            {
                curpane = redpane;
                pane_alpha = red_pane_alpha;
                break;
            }
        case 2:
        case 3:
        case 4:
        case 5:
        case 6:
        case 7:
        case 8:
            curpane = redpane;
            pane_alpha = 0xff * palette / 9;
            break;
        case 9:
            if (vis_smooth_palette)
            {
                curpane = yelpane;
                pane_alpha = yel_pane_alpha;
                break;
            }
        case 10:
        case 11:
        case 12:
            curpane = yelpane;
            pane_alpha = 0xff * (palette - 8) / 8;
            break;
        // [PN] A11Y - Palette flash effects for following cases:
        case 13:
            curpane = grnpane;
            pane_alpha = alpha_values[palette - 13][a11y_pal_flash];
            break;
        // Hexen exclusive color panes and palette indexes
        // https://doomwiki.org/wiki/PLAYPAL#Hexen
        case 14:  // STARTPOISONPALS + 1 (13 is shared with other games)
        case 15:
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
            curpane = grnspane;
            if (vis_smooth_palette)
            {
                pane_alpha = grn_pane_alpha;
            }
            else
            {
                pane_alpha = alpha_values[palette - 13][a11y_pal_flash];
            }
            break;
        case 21:  // STARTICEPAL
            curpane = bluepane;
            pane_alpha = alpha_values[palette - 13][a11y_pal_flash];
            break;
        case 22:  // STARTHOLYPAL
            curpane = graypane;
            if (vis_smooth_palette)
            {
                pane_alpha = gray_pane_alpha;
            }
            else
            {
                pane_alpha = alpha_values[palette - 13][a11y_pal_flash];
            }
            break;
        case 23:
        case 24:
            curpane = graypane;
            pane_alpha = alpha_values[palette - 13][a11y_pal_flash];
            break;
        case 25:  // STARTSCOURGEPAL
        case 26:
        case 27:
            curpane = orngpane;
            if (vis_smooth_palette)
            {
                pane_alpha = orng_pane_alpha;
            }
            else
            {
                pane_alpha = alpha_values[palette - 13][a11y_pal_flash];
            }
            break;
        default:
            I_Error("Unknown palette: %d!\n", palette);
            break;
    }
}

// [PN] Apply intensity correction to RGB channels
#define ADJUST_INTENSITY(r, g, b, r_intensity, g_intensity, b_intensity) \
    { (r) = (byte)BETWEEN(0, 255, (int)((r) * (r_intensity))); \
      (g) = (byte)BETWEEN(0, 255, (int)((g) * (g_intensity))); \
      (b) = (byte)BETWEEN(0, 255, (int)((b) * (b_intensity))); }

// [PN] Apply saturation correction to RGB channels
#define ADJUST_SATURATION(r, g, b, a_hi, a_lo) \
    { const float one_minus_a_hi = 1.0f - (a_hi); \
      const byte new_r = (byte)BETWEEN(0, 255, (int)(one_minus_a_hi * (r) + (a_lo) * ((g) + (b)))); \
      const byte new_g = (byte)BETWEEN(0, 255, (int)(one_minus_a_hi * (g) + (a_lo) * ((r) + (b)))); \
      const byte new_b = (byte)BETWEEN(0, 255, (int)(one_minus_a_hi * (b) + (a_lo) * ((r) + (g)))); \
      (r) = new_r; \
      (g) = new_g; \
      (b) = new_b; }

// [PN] Apply contrast adjustment to RGB channels
#define ADJUST_CONTRAST(r, g, b, contrast) \
    { const float contrast_adjustment = 128 * (1.0f - (contrast)); \
      (r) = (byte)BETWEEN(0, 255, (int)((contrast) * (r) + contrast_adjustment)); \
      (g) = (byte)BETWEEN(0, 255, (int)((contrast) * (g) + contrast_adjustment)); \
      (b) = (byte)BETWEEN(0, 255, (int)((contrast) * (b) + contrast_adjustment)); }

// [PN] Apply colorblind filter to RGB channels
#define ADJUST_COLORBLIND(r, g, b, matrix) \
    { const byte orig_r = (r); \
      const byte orig_g = (g); \
      const byte orig_b = (b); \
      (r) = (byte)BETWEEN(0, 255, (int)((matrix)[0][0] * orig_r + (matrix)[0][1] * orig_g + (matrix)[0][2] * orig_b)); \
      (g) = (byte)BETWEEN(0, 255, (int)((matrix)[1][0] * orig_r + (matrix)[1][1] * orig_g + (matrix)[1][2] * orig_b)); \
      (b) = (byte)BETWEEN(0, 255, (int)((matrix)[2][0] * orig_r + (matrix)[2][1] * orig_g + (matrix)[2][2] * orig_b)); }

void I_SetColorPanes(boolean recreate_argbbuffer)
{
    // [PN] Pane textures are created on the main thread: finish any pending upload first.
    if (upload_async)
        I_UploadWaitIdle();

    // [PN] Define a structure to hold texture names and their colors
    typedef struct
    {
        SDL_Texture **texture;  // Pointer to the texture variable
        uint8_t r, g, b;        // RGB values
    } pane_t;

    // [PN] Array of pane definitions
    static const pane_t panes[] = {
        { &redpane,  0xff, 0x0,  0x0  },  // red
        { &yelpane,  0xd7, 0xba, 0x45 },  // yellow
        { &grnpane,  0x0,  0xff, 0x0  },  // green
        { &grnspane, 0x2c, 0x5c, 0x24 },  // green (Hexen: poison)
        { &bluepane, 0x0,  0x0,  0xe0 },  // blue (Hexen: ice)
        { &graypane, 0x82, 0x82, 0x82 },  // gray (Hexen: Wraithverge)
        { &orngpane, 0x96, 0x6e, 0x0  }   // orange (Hexen: Arc of Death)
    };

    // [PN] Precompute saturation values (0..100 desaturate, 101..200 oversaturate).
    const int saturation = BETWEEN(0, 200, vid_saturation);
    const float a_hi = (saturation < 100) ? I_SaturationPercent[saturation]
                                           : -(float)(saturation - 100) * 0.0066f;
    const float a_lo = a_hi * 0.5f;

    // [PN] Safely free and allocate the surface to avoid memory leaks.
    // [JN] This is have to be done just once, at startup. No need to
    // destroy and recreate argbbuffer every time color adjustment happens.
    if (recreate_argbbuffer)
    {
        if (argbbuffer != NULL)
        {
            SDL_FreeSurface(argbbuffer);
            argbbuffer = NULL;
        }

        argbbuffer = SDL_CreateRGBSurfaceWithFormat(
                     0, SCREENHEIGHT, SCREENWIDTH, 32, SDL_PIXELFORMAT_ARGB8888);
        // [PN] Transposed: surface w=SCREENHEIGHT, h=SCREENWIDTH, so the row
        // pitch equals the buffer pitch and I_VideoBuffer[x*SCREENHEIGHT+y]
        // uploads to the texture with a plain contiguous copy.
    }

    // [PN] Solid-colour panes need a single texel, not full-screen textures.
    SDL_Surface *const pane_surface = SDL_CreateRGBSurfaceWithFormat(
        0, 1, 1, 32, SDL_PIXELFORMAT_ARGB8888);
    if (pane_surface == NULL)
    {
        I_Error("I_SetColorPanes: Failed to create pane surface: %s", SDL_GetError());
    }

    // [PN] Adjust and create textures from the defined colors
    for (int i = 0; i < sizeof(panes) / sizeof(panes[0]); ++i)
    {
        // Destroy previous pane texture before replacing it to avoid leaks
        // during interactive slider changes in menu.
        if (*(panes[i].texture) != NULL)
        {
            SDL_DestroyTexture(*(panes[i].texture));
            *(panes[i].texture) = NULL;
        }

        // [PN] Extract original RGB values
        byte r = panes[i].r;
        byte g = panes[i].g;
        byte b = panes[i].b;

        // [PN] Apply intensity, saturation and contrast adjustments
        ADJUST_INTENSITY(r, g, b, vid_r_intensity, vid_g_intensity, vid_b_intensity);
        ADJUST_SATURATION(r, g, b, a_hi, a_lo);
        ADJUST_CONTRAST(r, g, b, vid_contrast);
        ADJUST_COLORBLIND(r, g, b, colorblind_matrix[a11y_colorblind]);

        // [PN] Fill the single pixel with the modified colour
        SDL_FillRect(pane_surface, NULL, I_MapRGB(r, g, b));

        // [PN] Create texture from surface
        *(panes[i].texture) = SDL_CreateTextureFromSurface(renderer, pane_surface);
        if (*(panes[i].texture) == NULL)
        {
            I_Error("I_SetColorPanes: Failed to create pane texture: %s", SDL_GetError());
        }

        // [PN] Set blend mode
        SDL_SetTextureBlendMode(*(panes[i].texture), SDL_BLENDMODE_BLEND);
    }

    SDL_FreeSurface(pane_surface);
}


// -----------------------------------------------------------------------------
// Video mode and window management
// -----------------------------------------------------------------------------

//
// Set the window title
//

void I_SetWindowTitle(const char *title)
{
    window_title = title;
}

//
// Call the SDL function to set the window title, based on
// the title set with I_SetWindowTitle.
//

void I_InitWindowTitle(void)
{
    // [JN] Leave only game name in window title.
    char *const buf = M_StringJoin(window_title, vid_window_title_short ?
                                   NULL : " - ", PACKAGE_FULLNAME, NULL);
    SDL_SetWindowTitle(screen, buf);
    free(buf);
}

void I_RegisterWindowIcon(const unsigned int *icon, int width, int height)
{
    // [PN] On Windows, let the system itself set the application icon.
    // This fixes incorrect icon display in Task Manager.
#ifndef _WIN32
    icon_data = icon;
    icon_w = width;
    icon_h = height;
#endif
}

// Set the application icon

void I_InitWindowIcon(void)
{
    SDL_Surface *const surface = SDL_CreateRGBSurfaceFrom((void *) icon_data, icon_w, icon_h,
                                                          32, icon_w * 4,
                                                          0xffu << 24, 0xffu << 16,
                                                          0xffu << 8, 0xffu << 0);

    SDL_SetWindowIcon(screen, surface);
    SDL_FreeSurface(surface);
}

#ifdef _WIN32
// [PN] Windows paints the title bar light unless the app opts in.
// SDL2 has no API for it, so DWM is asked directly; on Windows 10 the caption
// does not repaint on its own, hence the WM_NCACTIVATE pair at the end.
static void I_ApplyTitleBarColor(void)
{
    typedef HRESULT (WINAPI *dwm_set_t)(HWND, DWORD, LPCVOID, DWORD);
    static dwm_set_t set_attr;
    SDL_SysWMinfo info;

    SDL_VERSION(&info.version);

    if (screen == NULL || !SDL_GetWindowWMInfo(screen, &info))
        return;

    if (set_attr == NULL)
    {
        const HMODULE dwmapi = LoadLibraryA("dwmapi.dll");

        if (dwmapi == NULL)
            return;

        set_attr = (dwm_set_t) GetProcAddress(dwmapi, "DwmSetWindowAttribute");

        if (set_attr == NULL)
            return;
    }

    const HWND hwnd = info.info.win.window;
    const BOOL dark = I_SystemUsesDarkTheme();

    // 20 on Windows 10 2004 and later, 19 on older builds.
    if (FAILED(set_attr(hwnd, 20, &dark, sizeof(dark))))
        set_attr(hwnd, 19, &dark, sizeof(dark));

    // The caption does not repaint on its own, so flip activation once.
    SendMessageW(hwnd, WM_NCACTIVATE, FALSE, 0);
    SendMessageW(hwnd, WM_NCACTIVATE, TRUE, 0);
}
#endif

// Adjust vid_window_width / vid_window_height variables to be an an aspect
// ratio consistent with the vid_aspect_ratio_correct variable.
static void AdjustWindowSize(void)
{
    if (vid_aspect_ratio_correct || vid_integer_scaling)
    {
        static int old_v_w, old_v_h;

        if (old_v_w > 0 && old_v_h > 0)
        {
            int rendered_height;

            // rendered height does not necessarily match window height
            if (vid_window_height * old_v_w > vid_window_width * old_v_h)
            {
                rendered_height = (vid_window_width * old_v_h + old_v_w - 1) / old_v_w;
            }
            else
            {
                rendered_height = vid_window_height;
            }

            vid_window_width = rendered_height * SCREENWIDTH / actualheight;
        }

        old_v_w = SCREENWIDTH;
        old_v_h = actualheight;
#if 0
        if (vid_window_width * actualheight <= vid_window_height * SCREENWIDTH)
        {
            // We round up vid_window_height if the ratio is not exact; this leaves
            // the result stable.
            vid_window_height = (vid_window_width * actualheight + SCREENWIDTH - 1) / SCREENWIDTH;
        }
        else
        {
            vid_window_width = vid_window_height * SCREENWIDTH / actualheight;
        }
#endif
    }
}

// Set video size to a particular scale factor (1x, 2x, 3x, etc.)

static void SetScaleFactor(int factor)
{
    int height;

    // Pick 320x200 or 320x240, depending on aspect ratio correct
    if (vid_aspect_ratio_correct)
    {
        height = ORIGHEIGHT_4_3;
    }
    else
    {
        height = ORIGHEIGHT;
    }

    vid_window_width = factor * ORIGWIDTH;
    vid_window_height = factor * height;
    vid_fullscreen = false;
}

void I_GraphicsCheckCommandLine(void)
{
    int i;

    //!
    // @category video
    // @vanilla
    //
    // Disable blitting the screen.
    //

    noblit = M_CheckParm("-noblit");

    //!
    // @category video
    //
    // Don't grab the mouse when running in windowed mode.
    //

    nograbmouse_override = M_ParmExists("-nograbmouse");

    // default to fullscreen mode, allow override with command line
    // nofullscreen because we love prboom

    //!
    // @category video
    //
    // Run in a window.
    //

    if (M_CheckParm("-window") || M_CheckParm("-nofullscreen"))
    {
        vid_fullscreen = false;
    }

    //!
    // @category video
    //
    // Run in fullscreen mode.
    //

    if (M_CheckParm("-fullscreen"))
    {
        vid_fullscreen = true;
    }

    //!
    // @category video
    //
    // Disable the mouse.
    //

    nomouse = M_CheckParm("-nomouse") > 0;

    //!
    // @category video
    // @arg <x>
    //
    // Specify the screen width, in pixels. Implies -window.
    //

    i = M_CheckParmWithArgs("-width", 1);

    if (i > 0)
    {
        vid_window_width = atoi(myargv[i + 1]);
        vid_window_height = vid_window_width * 2;
        AdjustWindowSize();
        vid_fullscreen = false;
    }

    //!
    // @category video
    // @arg <y>
    //
    // Specify the screen height, in pixels. Implies -window.
    //

    i = M_CheckParmWithArgs("-height", 1);

    if (i > 0)
    {
        vid_window_height = atoi(myargv[i + 1]);
        vid_window_width = vid_window_height * 2;
        AdjustWindowSize();
        vid_fullscreen = false;
    }

    //!
    // @category video
    // @arg <WxY>
    //
    // Specify the dimensions of the window. Implies -window.
    //

    i = M_CheckParmWithArgs("-geometry", 1);

    if (i > 0)
    {
        int w, h, s;

        s = sscanf(myargv[i + 1], "%ix%i", &w, &h);
        if (s == 2)
        {
            vid_window_width = w;
            vid_window_height = h;
            vid_fullscreen = false;
        }
    }

    //!
    // @category video
    // @arg <x>
    //
    // Specify the display number on which to show the screen.
    //

    i = M_CheckParmWithArgs("-display", 1);

    if (i > 0)
    {
        int display = atoi(myargv[i + 1]);
        if (display >= 0)
        {
            vid_video_display = display;
        }
    }

    //!
    // @category video
    //
    // Don't scale up the screen with -1, or double up
    // the screen to 2x...6x its normal size. Implies -window.
    //
    if (M_CheckParm("-1"))
    {
        SetScaleFactor(1);
    }
    else if (M_CheckParm("-2"))
    {
        SetScaleFactor(2);
    }
    else if (M_CheckParm("-3"))
    {
        SetScaleFactor(3);
    }
    else if (M_CheckParm("-4"))
    {
        SetScaleFactor(4);
    }
    else if (M_CheckParm("-5"))
    {
        SetScaleFactor(5);
    }
    else if (M_CheckParm("-6"))
    {
        SetScaleFactor(6);
    }
}

// Check if we have been invoked as a screensaver by xscreensaver.

void I_CheckIsScreensaver(void)
{
    const char *const env = getenv("XSCREENSAVER_WINDOW");

    if (env != NULL)
    {
        screensaver_mode = true;
    }
}

static void SetSDLVideoDriver(void)
{
    // Allow a default value for the SDL video driver to be specified
    // in the configuration file.

    if (strcmp(vid_video_driver, "") != 0)
    {
        char *const env_string = M_StringJoin("SDL_VIDEODRIVER=", vid_video_driver, NULL);

        putenv(env_string);
        // env_string deliberately not freed; see putenv manpage
    }
}

// Check the display bounds of the display referred to by 'vid_video_display' and
// set x and y to a location that places the window in the center of that
// display.
void CenterWindow(int *x, int *y, int w, int h)
{
    SDL_Rect bounds;

    if (SDL_GetDisplayBounds(vid_video_display, &bounds) < 0)
    {
        fprintf(stderr, "CenterWindow: Failed to read display bounds "
                        "for display #%d!\n", vid_video_display);
        return;
    }

    *x = bounds.x + SDL_max((bounds.w - w) / 2, 0);
    *y = bounds.y + SDL_max((bounds.h - h) / 2, 0);
}

static void I_ToggleFullScreen(void)
{
    unsigned int flags = 0;

    vid_fullscreen = !vid_fullscreen;

    if (vid_fullscreen)
    {
        flags |= vid_fullscreen_exclusive ? SDL_WINDOW_FULLSCREEN :
                                            SDL_WINDOW_FULLSCREEN_DESKTOP;
    }

    if (vid_fullscreen_exclusive)
    {
        SDL_DisplayMode mode;
        SDL_GetCurrentDisplayMode(vid_video_display, &mode);
        SDL_SetWindowSize(screen, mode.w, mode.h);
    }

    SDL_SetWindowFullscreen(screen, flags);
    // [JN] Hack to fix missing window icon after starting in vid_fullscreen mode.
    I_InitWindowIcon();

    if (!vid_fullscreen)
    {
        AdjustWindowSize();
        SDL_SetWindowSize(screen, vid_window_width, vid_window_height);
    }
}

void I_UpdateExclusiveFullScreen(void)
{
    unsigned int flags = 0;

    flags |= vid_fullscreen_exclusive ? SDL_WINDOW_FULLSCREEN :
                                        SDL_WINDOW_FULLSCREEN_DESKTOP;

    if (vid_fullscreen_exclusive)
    {
        SDL_DisplayMode mode;
        SDL_GetCurrentDisplayMode(vid_video_display, &mode);
        SDL_SetWindowSize(screen, mode.w, mode.h);
    }

    SDL_SetWindowFullscreen(screen, flags);
}

static void SetVideoMode(void)
{
    int w, h;
    int x = 0, y = 0;

    // In windowed mode, the window can be resized while the game is
    // running.
    int window_flags = SDL_WINDOW_RESIZABLE;
    SDL_DisplayMode mode;

    w = vid_window_width;
    h = vid_window_height;

    // Set the highdpi flag - this makes a big difference on Macs with
    // retina displays, especially when using small window sizes.
    window_flags |= SDL_WINDOW_ALLOW_HIGHDPI;

#ifdef _WIN64
    // [JN] Choose render driver to use.
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, vid_screen_scaler_api);
#endif

    // [JN] Ensure 'mode.w/h' is initialized before use.
    if (SDL_GetCurrentDisplayMode(vid_video_display, &mode) != 0)
    {
        I_Error("Could not get display mode for video display #%d: %s",
                vid_video_display, SDL_GetError());
    }

    if (vid_fullscreen)
    {
        if (!vid_fullscreen_exclusive)
        {
            // This window_flags means "Never change the screen resolution!
            // Instead, draw to the entire screen by scaling the texture
            // appropriately".
            window_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        }
        else
        {
            // [JN] Use native resolution for exclusive fullscreen mode.
            // Width (w) and height (h) are set from SDL.
            w = mode.w;
            h = mode.h;
            window_flags |= SDL_WINDOW_FULLSCREEN;
        }

        // in vid_fullscreen mode, the window "position" still matters, because
        // we use it to control which display we run vid_fullscreen on.
        CenterWindow(&x, &y, w, h);
    }

    // [JN] If window X and Y coords was not set,
    // place game window in the center of the screen.
    if (vid_window_position_x == 0 || vid_window_position_y == 0)
    {
        vid_window_position_x = x/2 + w/2;
        vid_window_position_y = y/2 + h/2;
    }

    // Create window and renderer contexts. We set the window title
    // later anyway and leave the window position "undefined". If
    // "window_flags" contains the vid_fullscreen flag (see above), then
    // w and h are ignored.

    if (screen == NULL)
    {
        screen = SDL_CreateWindow(NULL, vid_window_position_x, vid_window_position_y,
                                  w, h, window_flags);

        if (screen == NULL)
        {
            I_Error("Error creating window for video startup: %s",
            SDL_GetError());
        }

        // [JN] Always enable resolution-independent minimal window size
        // and do not increase minimal window size with higher resolutions.
        SDL_SetWindowMinimumSize(screen, SCREENWIDTH / vid_resolution,
                                 actualheight / vid_resolution);

        I_InitWindowTitle();
        I_InitWindowIcon();
#ifdef _WIN32
        I_ApplyTitleBarColor();
#endif
    }

    // The SDL_RENDERER_TARGETTEXTURE flag is required to render the
    // intermediate texture into the upscaled texture.
    int renderer_flags = SDL_RENDERER_TARGETTEXTURE;

    // Turn on vsync if we aren't in a -timedemo
    if ((!singletics && mode.refresh_rate > 0) || demowarp)
    {
        if (vid_vsync) // [crispy] uncapped vsync
        {
            renderer_flags |= SDL_RENDERER_PRESENTVSYNC;
        }
    }

    // Force software mode
    if (vid_force_software_renderer)
    {
        renderer_flags |= SDL_RENDERER_SOFTWARE;
        renderer_flags &= ~SDL_RENDERER_PRESENTVSYNC;
        vid_vsync = false;
    }

    if (renderer != NULL)
    {
#if defined(I_UPLOAD_DIRECT_D3D11)
        SDL_AtomicSet(&upload_direct_ok, 0);
        I_UploadRingDestroy();
        I_UploadDirectReleaseDevice();
#endif
        SDL_DestroyRenderer(renderer);
        // all associated textures get destroyed
        texture = NULL;
        upload_texture_next = NULL;
        texture_upscaled = NULL;
        curpane = NULL;
        redpane = NULL;
        yelpane = NULL;
        grnpane = NULL;
        grnspane = NULL;
        bluepane = NULL;
        graypane = NULL;
        orngpane = NULL;
    }

    // [PN] Worker thread uses the D3D11 device: create it with multithread protection.
    I_UploadEnableThreadSafeDevice();

    renderer = SDL_CreateRenderer(screen, -1, renderer_flags);

    // If we could not find a matching render driver,
    // try again without hardware acceleration.

    if (renderer == NULL && !vid_force_software_renderer)
    {
        renderer_flags |= SDL_RENDERER_SOFTWARE;
        renderer_flags &= ~SDL_RENDERER_PRESENTVSYNC;

        renderer = SDL_CreateRenderer(screen, -1, renderer_flags);

        // If this helped, save the setting for later.
        if (renderer != NULL)
        {
            vid_force_software_renderer = 1;
        }
    }

    if (renderer == NULL)
    {
        I_Error("Error creating renderer for screen window: %s",
                SDL_GetError());
    }

    // Important: Set the "logical size" of the rendering context. At the same
    // time this also defines the aspect ratio that is preserved while scaling
    // and stretching the texture into the window.

    if (vid_aspect_ratio_correct || vid_integer_scaling)
    {
        SDL_RenderSetLogicalSize(renderer,
                                 SCREENWIDTH,
                                 actualheight);
    }

    // Force integer scales for resolution-independent rendering.

    SDL_RenderSetIntegerScale(renderer, vid_integer_scaling);

    // Blank out the full screen area in case there is any junk in
    // the borders that won't otherwise be overwritten.

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderPresent(renderer);


    // Format of argbbuffer must match the screen pixel format because we
    // import the surface data into the texture.

    if (argbbuffer != NULL)
    {
        SDL_FreeSurface(argbbuffer);
        argbbuffer = NULL;
    }

    if (argbbuffer == NULL)
    {
        // [PN] Allocate argbbuffer and initialize color panes
        I_SetColorPanes(true);
    }

    if (texture != NULL)
    {
        SDL_DestroyTexture(texture);
    }

    // Set the scaling quality for rendering the intermediate texture into
    // the upscaled texture to "nearest", which is gritty and pixelated and
    // resembles software scaling pretty well.

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");

    // Create the intermediate texture that the RGBA surface gets loaded into.
    // The SDL_TEXTUREACCESS_STREAMING flag means that this texture's content
    // is going to change frequently.
    // [PN] Transposed: w=SCREENHEIGHT, h=SCREENWIDTH (see I_FinishUpdate).

    texture = SDL_CreateTexture(renderer,
                                SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_STREAMING,
                                SCREENHEIGHT, SCREENWIDTH);

    // [JN] Workaround for SDL 2.0.14+ alt-tab bug
#if defined(_WIN32)
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "1", SDL_HINT_OVERRIDE);
#endif

    // Initially create the upscaled texture for rendering to screen

    CreateUpscaledTexture(true);

    // [JN] Set the initial position of the mouse cursor.
    {
        int screen_w, screen_h;

        SDL_GetWindowSize(screen, &screen_w, &screen_h);
        menu_mouse_x_sdl = (int)(screen_w / 1.3);
        menu_mouse_y_sdl = (int)(screen_h / 1.3);
    }
}

// [crispy] re-calculate SCREENWIDTH, SCREENHEIGHT, NONWIDEWIDTH and WIDESCREENDELTA
void I_GetScreenDimensions(void)
{
    int w = 16, h = 9;

    SCREENWIDTH = ORIGWIDTH * vid_resolution;
    SCREENHEIGHT = ORIGHEIGHT * vid_resolution;

    NONWIDEWIDTH = SCREENWIDTH;

    const int ah = (vid_aspect_ratio_correct == 1) ? (6 * SCREENHEIGHT / 5) : SCREENHEIGHT;

    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(vid_video_display, &mode) == 0)
    {
        // [crispy] sanity check: really widescreen display?
        if (mode.w * ah >= mode.h * SCREENWIDTH)
        {
            w = mode.w;
            h = mode.h;
        }
    }

    // [crispy] widescreen rendering makes no sense without aspect ratio correction
    if (vid_widescreen && vid_aspect_ratio_correct == 1)
    {
        switch (vid_widescreen)
        {
            case RATIO_16_10:
                w = 16;
                h = 10;
                break;
            case RATIO_16_9:
                w = 16;
                h = 9;
                break;
            case RATIO_21_9:
                w = 21;
                h = 9;
                break;
            case RATIO_32_9:
                w = 32;
                h = 9;
                break;
            default:
                break;
        }

        SCREENWIDTH = w * ah / h;
        // [crispy] make sure SCREENWIDTH is an integer multiple of 4 ...
        if (vid_resolution > 1)
        {
            // [Nugget] Since we have uneven resolution multipliers, mask it twice
            SCREENWIDTH = (((SCREENWIDTH * vid_resolution) & (int)~3) / vid_resolution + 3) & (int)~3;
        }
        else
        {
            SCREENWIDTH = (SCREENWIDTH + 3) & (int)~3;
        }

        // [crispy] ... but never exceeds MAXWIDTH (array size!)
        SCREENWIDTH = MIN(SCREENWIDTH, MAXWIDTH);
    }

    SCREENAREA = SCREENWIDTH * SCREENHEIGHT;
    WIDESCREENDELTA = ((SCREENWIDTH - NONWIDEWIDTH) / vid_resolution) / 2;
}

void I_InitGraphics(void)
{
    // Pass through the XSCREENSAVER_WINDOW environment variable to
    // SDL_WINDOWID, to embed the SDL window into the Xscreensaver
    // window.

    const char *const env = getenv("XSCREENSAVER_WINDOW");

    if (env != NULL)
    {
        char winenv[30];
        unsigned int winid;

        sscanf(env, "0x%x", &winid);
        M_snprintf(winenv, sizeof(winenv), "SDL_WINDOWID=%u", winid);

        putenv(M_StringDuplicate(winenv));
        // putenv parameter deliberately duplicated; see putenv manpage
    }

    SetSDLVideoDriver();

    // [JN] Set an event watcher for window resize to allow
    // update window contents on fly.
    SDL_AddEventWatch(HandleWindowResize, screen);

    if (SDL_Init(SDL_INIT_VIDEO) < 0)
    {
        I_Error("Failed to initialize video: %s", SDL_GetError());
    }

    // When in screensaver mode, run full screen and auto detect
    // screen dimensions (don't change video mode)
    if (screensaver_mode)
    {
        vid_fullscreen = true;
    }

    // [crispy] run-time variable high-resolution rendering
    I_GetScreenDimensions();


    // [crispy] (re-)initialize resolution-agnostic patch drawing
    V_Init();

    if (vid_aspect_ratio_correct == 1)
    {
        actualheight = 6 * SCREENHEIGHT / 5;
    }
    else
    {
        actualheight = SCREENHEIGHT;
    }

    // Create the game window; this may switch graphic modes depending
    // on configuration.
    AdjustWindowSize();
    SetVideoMode();


    // SDL2-TODO UpdateFocus();
    UpdateGrab();

    // On some systems, it takes a second or so for the screen to settle
    // after changing modes.  We include the option to add a delay when
    // setting the screen mode, so that the game doesn't start immediately
    // with the player unable to see anything.

    if (vid_fullscreen && !screensaver_mode)
    {
        SDL_Delay(vid_startup_delay);
    }

    // The actual 320x200 canvas that we draw to. This is the pixel buffer of
    // the 8-bit paletted screen buffer that gets blit on an intermediate
    // 32-bit RGBA screen buffer that gets loaded into a texture that gets
    // finally rendered into our window or full screen in I_FinishUpdate().

    I_VideoBuffer = argbbuffer->pixels;
    V_RestoreBuffer();

    // Clear the screen to black.

    memset(I_VideoBuffer, 0, SCREENAREA * sizeof(*I_VideoBuffer));

    // clear out any events waiting at the start and center the mouse

    SDL_Event dummy;
    while (SDL_PollEvent(&dummy))
    {
    }

    // [PN] Start the asynchronous upload pipeline when the renderer allows it.
    I_UploadReconfigure();

    initialized = true;
}

// [crispy] re-initialize only the parts of the rendering stack that are really necessary

void I_ReInitGraphics(int reinit)
{
    // [PN] Finish any upload in flight and stop using the old renderer/surfaces.
    if (upload_job_pending)
        I_UploadWaitIdle();
    upload_async = false;
    I_UploadReset();

#if defined(I_UPLOAD_DIRECT_D3D11)
    // [PN] The old device/context and upload textures are about to go away.
    SDL_AtomicSet(&upload_direct_ok, 0);
    I_UploadDirectReleaseDevice();
#endif

    // [crispy] re-set rendering resolution and re-create framebuffers
    if (reinit & REINIT_FRAMEBUFFERS)
    {
        I_GetScreenDimensions();

        // [crispy] re-initialize resolution-agnostic patch drawing
        V_Init();

        SDL_FreeSurface(argbbuffer);
        if (upload_surface != NULL)
        {
            SDL_FreeSurface(upload_surface);
            upload_surface = NULL;
        }
        argbbuffer = SDL_CreateRGBSurfaceWithFormat(
            0, SCREENHEIGHT, SCREENWIDTH, 32, SDL_PIXELFORMAT_ARGB8888);

        I_VideoBuffer = argbbuffer->pixels;
        V_RestoreBuffer();

        // [crispy] it will get re-created below with the new resolution
        SDL_DestroyTexture(texture);
        if (upload_texture_next != NULL)
        {
            SDL_DestroyTexture(upload_texture_next);
            upload_texture_next = NULL;
        }
#if defined(I_UPLOAD_DIRECT_D3D11)
        I_UploadRingDestroy();
#endif
    }

    // [crispy] re-create renderer
    if (reinit & REINIT_RENDERER)
    {
        SDL_RendererInfo info = {0};

        SDL_GetRendererInfo(renderer, &info);
        int flags = info.flags;

        if (vid_vsync && !(flags & SDL_RENDERER_SOFTWARE))
        {
            flags |= SDL_RENDERER_PRESENTVSYNC;
        }
        else
        {
            flags &= ~SDL_RENDERER_PRESENTVSYNC;
        }

        SDL_DestroyRenderer(renderer);
#if defined(I_UPLOAD_DIRECT_D3D11)
        // [PN] SDL_DestroyRenderer() destroys the ring textures together with
        // the rest; only forget them here so they are not destroyed twice.
        upload_ring_count = 0;
        upload_ring_pos = 0;
#endif
        I_UploadEnableThreadSafeDevice();
        renderer = SDL_CreateRenderer(screen, -1, flags);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);

        // [crispy] the texture gets destroyed in SDL_DestroyRenderer(), force its re-creation
        curpane = NULL;
        redpane = NULL;
        yelpane = NULL;
        grnpane = NULL;
        grnspane = NULL;
        bluepane = NULL;
        graypane = NULL;
        orngpane = NULL;
        texture_upscaled = NULL;
        upload_texture_next = NULL;
    }

    // [crispy] re-create textures
    if (reinit & REINIT_TEXTURES)
    {
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");

        texture = SDL_CreateTexture(renderer,
                                    SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STREAMING,
                                    SCREENHEIGHT, SCREENWIDTH);

        // [crispy] force its re-creation
        CreateUpscaledTexture(true);
    }

    // [crispy] re-set logical rendering resolution
    if (reinit & REINIT_ASPECTRATIO)
    {
        if (vid_aspect_ratio_correct == 1)
        {
            actualheight = 6 * SCREENHEIGHT / 5;
        }
        else
        {
            actualheight = SCREENHEIGHT;
        }

        if (vid_aspect_ratio_correct || vid_integer_scaling)
        {
            SDL_RenderSetLogicalSize(renderer,
                                     SCREENWIDTH,
                                     actualheight);
        }
        else
        {
            SDL_RenderSetLogicalSize(renderer, 0, 0);
        }

#if SDL_VERSION_ATLEAST(2, 0, 5)
        SDL_RenderSetIntegerScale(renderer, vid_integer_scaling);
#endif
    }

    // [crispy] adjust the window size and re-set the palette
    need_resize = true;

    // [PN] Old renderer is gone: start the pipeline anew if the new one supports it.
    I_UploadReconfigure();
}

// [crispy] calls native SDL vsync toggle
void I_ToggleVsync(void)
{
    // [PN] Do not touch the renderer while the upload worker may still use it.
    if (upload_async)
        I_UploadWaitIdle();

#if SDL_VERSION_ATLEAST(2, 0, 18)
    SDL_RenderSetVSync(renderer, vid_vsync);
#else
    I_ReInitGraphics(REINIT_RENDERER | REINIT_TEXTURES | REINIT_ASPECTRATIO);
#endif
}


// -----------------------------------------------------------------------------
// Events and input
// -----------------------------------------------------------------------------

static boolean MouseShouldBeGrabbed(void)
{
    // never grab the mouse when in screensaver mode

    if (screensaver_mode)
        return false;

    // if the window doesn't have focus, never grab it

    if (!window_focused)
        return false;

    // Don't grab the mouse if mouse input is disabled

    if (!usemouse || nomouse)
        return false;

    // if we specify not to grab the mouse, never grab

    if (nograbmouse_override || !mouse_grab)
        return false;

    // Invoke the mouse_grab callback function to determine whether
    // the mouse should be grabbed

    if (mouse_grab_callback != NULL)
    {
        return mouse_grab_callback();
    }
    else
    {
        return true;
    }
}

void I_SetGrabMouseCallback(grabmouse_callback_t func)
{
    mouse_grab_callback = func;
}

static void SetShowCursor(boolean show)
{
    if (!screensaver_mode)
    {
        // When the cursor is hidden, grab the input.
        // Relative mode implicitly hides the cursor.
        SDL_SetRelativeMouseMode(!show);
        SDL_GetRelativeMouseState(NULL, NULL);
    }
}

static void UpdateGrab(void)
{
    static boolean currently_grabbed = false;

    const boolean grab = MouseShouldBeGrabbed();

    if (screensaver_mode)
    {
        // Hide the cursor in screensaver mode

        SetShowCursor(false);
    }
    else if (grab && !currently_grabbed)
    {
        SetShowCursor(false);
    }
    else if (!grab && currently_grabbed)
    {
        SetShowCursor(true);

        // [JN] Restore cursor position.
        SDL_WarpMouseInWindow(screen, menu_mouse_x_sdl, menu_mouse_y_sdl);

        SDL_GetRelativeMouseState(NULL, NULL);
    }

    currently_grabbed = grab;
}

static void HandleWindowEvent(const SDL_WindowEvent *event)
{
    int flags = 0;

    switch (event->event)
    {
#if 0 // SDL2-TODO
        case SDL_ACTIVEEVENT:
            // need to update our focus state
            UpdateFocus();
            break;
#endif
        case SDL_WINDOWEVENT_EXPOSED:
            break;

        case SDL_WINDOWEVENT_RESIZED:
            need_resize = true;
            last_resize_time = SDL_GetTicks();
            break;

        // Don't render the screen when the window is minimized:

        case SDL_WINDOWEVENT_MINIMIZED:
            screenvisible = false;
            break;

        case SDL_WINDOWEVENT_MAXIMIZED:
        case SDL_WINDOWEVENT_RESTORED:
            screenvisible = true;
            break;

        // Update the value of window_focused when we get a focus event
        //
        // We try to make ourselves be well-behaved: the grab on the mouse
        // is removed if we lose focus (such as a popup window appearing),
        // and we dont move the mouse around if we aren't focused either.

        case SDL_WINDOWEVENT_FOCUS_GAINED:
            window_focused = true;
            // [JN] Focus gained in exclusive fullscreen mode.
            // Set SDL_WINDOW_FULLSCREEN flag to the window.
            if (vid_fullscreen_exclusive && vid_fullscreen)
            {
                flags |= SDL_WINDOW_FULLSCREEN;
                SDL_SetWindowFullscreen(screen, flags);
            }
            volume_needs_update = true;
            break;

        case SDL_WINDOWEVENT_FOCUS_LOST:
            window_focused = false;
            // [JN] Focus lost in exclusive fullscreen mode.
            // Clear SDL_WINDOW_FULLSCREEN flag from the window.
            if (vid_fullscreen_exclusive && vid_fullscreen)
            {
                flags &= ~SDL_WINDOW_FULLSCREEN;
                SDL_SetWindowFullscreen(screen, flags);
            }
            volume_needs_update = true;
            break;

        // We want to save the user's preferred monitor to use for running the
        // game, so that next time we're run we start on the same display. So
        // every time the window is moved, find which display we're now on and
        // update the vid_video_display config variable.

        case SDL_WINDOWEVENT_MOVED:
        {
            const int i = SDL_GetWindowDisplayIndex(screen);

            if (i >= 0)
            {
                vid_video_display = i;
            }
            // [JN] Get X and Y coordinates after moving a window.
            // But do not get in vid_fullscreen mode, since x and y becomes 0,
            // which will cause position reset to "centered" in SetVideoMode.
            if (!vid_fullscreen)
            {
                SDL_GetWindowPosition(screen, &vid_window_position_x, &vid_window_position_y);
            }
            break;
        }

        default:
            break;
    }
}

// -----------------------------------------------------------------------------
// HandleWindowResize
// [JN] Updates window contents (SDL texture) on fly while resizing.
// SDL_WINDOWEVENT_RESIZED from above is still needed to get rid of
// black borders after window size has been changed.
// -----------------------------------------------------------------------------

static int HandleWindowResize(void *data, SDL_Event *event)
{
    if (event->type == SDL_WINDOWEVENT
     && event->window.event == SDL_WINDOWEVENT_RESIZED)
    {
        // Redraw window contents:
        if (endoom_screen_active)
        {
            TXT_UpdateScreen();
        }
        else
        {
            I_FinishUpdate();
        }
    }
    return 0;
}

static boolean ToggleFullScreenKeyShortcut(const SDL_Keysym *sym)
{
    Uint16 flags = (KMOD_LALT | KMOD_RALT);
#if defined(__MACOSX__)
    flags |= (KMOD_LGUI | KMOD_RGUI);
#endif
    return (sym->scancode == SDL_SCANCODE_RETURN ||
            sym->scancode == SDL_SCANCODE_KP_ENTER) && (sym->mod & flags) != 0;
}

// -----------------------------------------------------------------------------
// I_WindowToGameCursorPosition
//  [PN] Converts window-space cursor coordinates (obtained from SDL_GetMouseState)
//  into normalized in-game coordinates (SCREENWIDTH x SCREENHEIGHT), taking
//  into account the actual renderer output size and any letterboxing or
//  pillarboxing caused by aspect ratio correction.
// -----------------------------------------------------------------------------

static void I_WindowToGameCursorPosition(int win_x, int win_y, int *game_x, int *game_y)
{
    int out_w, out_h;
    SDL_GetRendererOutputSize(renderer, &out_w, &out_h);

    SDL_Rect dst = {0, 0, out_w, out_h};

    // Apply letterboxing/pillarboxing if aspect ratio correction is active
    if (vid_aspect_ratio_correct)
    {
        if (out_w * actualheight > out_h * SCREENWIDTH)
        {
            int tempw = out_w;
            dst.w = out_h * SCREENWIDTH / actualheight;
            dst.x = (tempw - dst.w) / 2;
        }
        else if (out_h * SCREENWIDTH > out_w * actualheight)
        {
            int temph = out_h;
            dst.h = out_w * actualheight / SCREENWIDTH;
            dst.y = (temph - dst.h) / 2;
        }
    }

    // Clamp cursor to the visible render area
    if (win_x < dst.x)
    {
        win_x = dst.x;
    }
    if (win_x >= dst.x + dst.w)
    {
        win_x = dst.x + dst.w - 1;
    }
    if (win_y < dst.y)
    {
        win_y = dst.y;
    }
    if (win_y >= dst.y + dst.h)
    {
        win_y = dst.y + dst.h - 1;
    }

    const int relx = win_x - dst.x;
    const int rely = win_y - dst.y;

    // Convert to game-space coordinates
    *game_x = relx * SCREENWIDTH  / dst.w;
    *game_y = rely * SCREENHEIGHT / dst.h;
}

// [JN] Reinitialize mouse cursor position on changing rendering resoluton
void I_ReInitCursorPosition(void)
{
    // [PN] Drop stale motion events generated during renderer/window reinit.
    // They may still be in the queue with old coordinate space and can cause
    // a one-frame menu cursor jump to a different item.
    SDL_PumpEvents();
    SDL_FlushEvent(SDL_MOUSEMOTION);

    int wx, wy;
    SDL_GetMouseState(&wx, &wy);

    menu_mouse_x_sdl = wx;
    menu_mouse_y_sdl = wy;

    // [PN] Also clear accumulated relative deltas to avoid a stray ev_mouse tick.
    SDL_GetRelativeMouseState(NULL, NULL);
}

static void I_GetEvent(void)
{
    SDL_Event sdlevent;

    SDL_PumpEvents();

    while (SDL_PollEvent(&sdlevent))
    {
        switch (sdlevent.type)
        {
            case SDL_KEYDOWN:
                if (ToggleFullScreenKeyShortcut(&sdlevent.key.keysym))
                {
                    I_ToggleFullScreen();
                    break;
                }
                // deliberate fall-though

            case SDL_KEYUP:
                I_HandleKeyboardEvent(&sdlevent);
                break;

            case SDL_MOUSEMOTION:
                if (window_focused)
                {
                    // [PN] Fast polling consumes the relative mouse state every frame,
                    // so I_ReadMouse() may never see movement at tic rate. Enable menu
                    // mouse control from real motion events instead.
                    if (usemouse && !nomouse
                    && (sdlevent.motion.xrel != 0 || sdlevent.motion.yrel != 0))
                    {
                        menu_mouse_allow = true;
                    }

                    if (menu_mouse_allow)
                    {
                        // [PN] Get mouse coordinates for menu control
                        if (vid_aspect_ratio_correct == 0)
                        {
                            // [PN] Free resize: map window coords to game coords
                            I_WindowToGameCursorPosition(sdlevent.motion.x, sdlevent.motion.y,
                                                         &menu_mouse_x, &menu_mouse_y);
                        }
                        else
                        {
                            const float div_factor = (vid_aspect_ratio_correct == 1) ? 1.2f : 1.0f;
                            menu_mouse_x = sdlevent.motion.x;
                            menu_mouse_y = (int)(sdlevent.motion.y / div_factor);
                        }
                        // [JN] Get mouse coordinates for SDL control
                        SDL_GetMouseState(&menu_mouse_x_sdl, &menu_mouse_y_sdl);
                    }
                }
                break;

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            case SDL_MOUSEWHEEL:
                if (usemouse && !nomouse && window_focused)
                {
                    I_HandleMouseEvent(&sdlevent);
                }
                break;

            case SDL_CONTROLLERDEVICEADDED:
            case SDL_CONTROLLERDEVICEREMOVED:
            case SDL_JOYDEVICEADDED:
            case SDL_JOYDEVICEREMOVED:
                // [PN] Keep controller state in sync globally via SDL hotplug events
                // so all games/menus see up-to-date connection status.
                I_RefreshControllerState();
                break;

            case SDL_QUIT:
                if (screensaver_mode)
                {
                    I_Quit();
                }
                else
                {
                    event_t event;
                    event.type = ev_quit;
                    D_PostEvent(&event);
                }
                break;

            case SDL_WINDOWEVENT:
                if (sdlevent.window.windowID == SDL_GetWindowID(screen))
                {
                    HandleWindowEvent(&sdlevent.window);
                }
                break;

            default:
                break;
        }
    }
}

//
// I_StartTic
//
void I_StartTic(void)
{
    if (!initialized)
    {
        return;
    }

    I_GetEvent();

    const unsigned int now = I_GetTime();

    if (usemouse && !nomouse && window_focused)
    {
        I_ReadMouse();
    }

    if (gamepad_enable)
    {
        if (now >= controller_refresh_wait)
        {
            // [PN] Global fallback polling for controller hotplug state.
            // SDL hotplug events are primary; fallback stays slow and lightweight.
            I_RefreshControllerState();
            controller_refresh_wait = now + controller_refresh_interval;
        }

        if (joywait < now)
        {
            I_UpdateJoystick();
        }
    }
}

// [PN] Poll SDL events while a menu is active so menu mouse control can
// update every rendered frame instead of only at tic rate.
void I_PollMenuMouse(void)
{
    I_GetEvent();
}

void I_UpdateFracTic(void) // [crispy]
{
    // [AM] Figure out how far into the current tic we're in as a fixed_t.
    fractionaltic = I_GetFracRealTime();
}

void I_StartDisplay(void) // [crispy]
{
    SDL_PumpEvents();

    if (usemouse && !nomouse && window_focused)
    {
        I_ReadMouseUncapped();
    }
}

// [PN] Current display refresh rate, or 0 if it cannot be determined. Re-read
// once per second so a monitor or mode change is noticed; used by view
// smoothing to stay off on 60 Hz displays even when vsync is disabled and
// frames are rendered faster than the display.

int I_GetDisplayRefreshRate (void)
{
    static int display = -1;
    static uint64_t last_check;
    static int refresh;

    const uint64_t now = I_GetTimeUS();

    if (display != vid_video_display || now - last_check >= 1000000)
    {
        SDL_DisplayMode mode;

        display = vid_video_display;
        last_check = now;
        refresh = (SDL_GetCurrentDisplayMode(display, &mode) == 0)
                ? mode.refresh_rate : 0;
    }

    return refresh;
}


// -----------------------------------------------------------------------------
// Shutdown
// -----------------------------------------------------------------------------

void I_ShutdownGraphics(void)
{
    if (initialized)
    {
        SetShowCursor(true);

        I_UploadShutdown();

        SDL_FreeSurface(argbbuffer);
        if (upload_surface != NULL)
        {
            SDL_FreeSurface(upload_surface);
            upload_surface = NULL;
        }
        SDL_DestroyTexture(texture_upscaled);
        SDL_DestroyTexture(texture);
        if (upload_texture_next != NULL)
        {
            SDL_DestroyTexture(upload_texture_next);
            upload_texture_next = NULL;
        }
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(screen);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);

        initialized = false;
    }
}


// -----------------------------------------------------------------------------
// Configuration bindings
// -----------------------------------------------------------------------------

// Bind all variables controlling video options into the configuration
// file system.
void I_BindVideoVariables(void)
{
    M_BindIntVariable("vid_startup_delay",             &vid_startup_delay);
    M_BindIntVariable("vid_resize_delay",              &vid_resize_delay);
    M_BindIntVariable("vid_fullscreen",                &vid_fullscreen);
    M_BindIntVariable("vid_fullscreen_exclusive",      &vid_fullscreen_exclusive);
    M_BindIntVariable("vid_video_display",             &vid_video_display);
    M_BindIntVariable("vid_aspect_ratio_correct",      &vid_aspect_ratio_correct);
    M_BindIntVariable("vid_integer_scaling",           &vid_integer_scaling);
    M_BindIntVariable("vid_vga_porch_flash",           &vid_vga_porch_flash);
    M_BindIntVariable("vid_fullscreen_width",          &vid_fullscreen_width);
    M_BindIntVariable("vid_fullscreen_height",         &vid_fullscreen_height);
    M_BindIntVariable("vid_window_title_short",        &vid_window_title_short);
    M_BindIntVariable("vid_force_software_renderer",   &vid_force_software_renderer);
    M_BindIntVariable("vid_max_scaling_buffer_pixels", &vid_max_scaling_buffer_pixels);
    M_BindIntVariable("vid_window_width",              &vid_window_width);
    M_BindIntVariable("vid_window_height",             &vid_window_height);
    M_BindStringVariable("vid_video_driver",           &vid_video_driver);
#ifdef _WIN64
    M_BindStringVariable("vid_screen_scaler_api",      &vid_screen_scaler_api);
#endif
    M_BindIntVariable("vid_window_position_x",         &vid_window_position_x);
    M_BindIntVariable("vid_window_position_y",         &vid_window_position_y);
    M_BindIntVariable("mouse_enable",                  &usemouse);
    M_BindIntVariable("mouse_grab",                    &mouse_grab);
}
