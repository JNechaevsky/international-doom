//
// Copyright(C) 2025-2026 Polina "Aura" N.
// Copyright(C) 2025 Julia Nechaevskaya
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
//  Video post processing effects for software renderer.
//

#include <stdlib.h>
#include <string.h>
#include "d_loop.h"
#include "m_random.h"
#include "v_postproc.h"
#include "i_threads.h"

// -----------------------------------------------------------------------------
// Threaded post-processing helpers
//  [PN] Most of the effects rasterise into the transposed frame buffer with
//  per-pixel independent loops, so the pixel ranges are spread over the pool.
// -----------------------------------------------------------------------------

#define PP_CHUNK 65536

typedef struct
{
    Uint32       *dst;
    const Uint32 *src;
} pp_copy_t;

static void V_PProc_CopyRange (void *userdata, const int start, const int end)
{
    const pp_copy_t *const job = (const pp_copy_t *)userdata;

    memcpy(job->dst + start, job->src + start,
           (size_t) (end - start) * sizeof(*job->dst));
}

static void V_PProc_Copy (Uint32 *const dst, const Uint32 *const src, const int count)
{
    pp_copy_t job = { dst, src };

    I_ThreadsRunRange(count, PP_CHUNK * 4, V_PProc_CopyRange, &job);
}




// -----------------------------------------------------------------------------
// V_PProc_HomShimmer
//  [PN] CRL - "Shimmering HOM" à la DOS. Instead of a clear, the view window
//  of three game tics ago is laid under the frame, so whatever the renderer skips
//  shows a leftover of an older generation. Latched to gametic, so repeat frames
//  of uncapped mode re-apply the window but never re-save their own swap.
// -----------------------------------------------------------------------------

#define HOM_SHIMMER_HISTORY 4

static pixel_t *hom_shimmer_snap;
static int      hom_shimmer_area;     // SCREENAREA the ring was allocated for
static int      hom_shimmer_last_tic;

void V_PProc_HomShimmer (int x, int y, int w, int h)
{
    const int slot   = gametic % HOM_SHIMMER_HISTORY;
    const int prior  = (gametic + 1) % HOM_SHIMMER_HISTORY;
    const boolean fresh = (gametic != hom_shimmer_last_tic);

    // The window is the renderer's business, keep the copy inside ours.
    x = BETWEEN(0, SCREENWIDTH  - 1, x);
    y = BETWEEN(0, SCREENHEIGHT - 1, y);
    w = BETWEEN(0, SCREENWIDTH  - x, w);
    h = BETWEEN(0, SCREENHEIGHT - y, h);

    if (w == 0 || h == 0)
    {
        return;
    }

    // The ring is sized for the current resolution; a change drops the leftovers.
    if (hom_shimmer_area != SCREENAREA)
    {
        free(hom_shimmer_snap);
        hom_shimmer_snap = malloc((size_t) HOM_SHIMMER_HISTORY * SCREENAREA *
                                  sizeof(*hom_shimmer_snap));
        hom_shimmer_area = SCREENAREA;
    }

    if (hom_shimmer_snap == NULL)
    {
        return;
    }

    // gametic backwards (new game or level) means old leftovers have nothing to show.
    if (fresh && gametic < hom_shimmer_last_tic)
    {
        memset(hom_shimmer_snap, 0, (size_t) HOM_SHIMMER_HISTORY * hom_shimmer_area *
               sizeof(*hom_shimmer_snap));
    }

    for (int i = 0; i < w; i++)
    {
        const size_t off = (size_t) (x + i) * SCREENHEIGHT + y;
        const size_t col = (size_t) h * sizeof(*hom_shimmer_snap);

        if (fresh)
        {
            memcpy(hom_shimmer_snap + (size_t) slot * hom_shimmer_area + off,
                   I_VideoBuffer + off, col);
        }

        memcpy(I_VideoBuffer + off,
               hom_shimmer_snap + (size_t) prior * hom_shimmer_area + off, col);
    }

    if (fresh)
    {
        hom_shimmer_last_tic = gametic;
    }
}

// -----------------------------------------------------------------------------
// V_PProc_SupersampledSmoothing
//  [PN] Applies a fast full-screen smoothing effect via supersampled downscale
//  and upscale. This technique reduces pixel harshness and aliasing effects by
//  averaging screen regions into a smaller buffer and then scaling them back,
//  producing soft transitions and visually pleasing results.
//
//  Unlike traditional blurring, this method preserves structure and color
//  boundaries, creating a subtle antialiasing-like effect. The smoothing level
//  is controlled by `post_supersample`, where higher values produce stronger
//  smoothing.
// -----------------------------------------------------------------------------

typedef struct
{
    Uint32 *pixels;
    int     stride, w, h, block;
} pp_ss_t;

static void V_PProc_SupersampledSmoothingRange (void *userdata, const int t0, const int t1)
{
    const pp_ss_t *const job = (const pp_ss_t *)userdata;
    Uint32 *restrict const pixels = job->pixels;
    const int stride = job->stride, w = job->w, h = job->h, block = job->block;

    for (int t = t0; t < t1; ++t)
    {
        const int by = t * block;
        for (int bx = 0; bx < w; bx += block)
        {
            int r = 0, g = 0, b = 0, count = 0;

            // [PN] Loop through each pixel in the block to calculate average color
            for (int y = by; y < by + block && y < h; ++y)
            {
                for (int x = bx; x < bx + block && x < w; ++x)
                {
                    const Uint32 c = pixels[y * stride + x];
                    r += (c >> 16) & 0xFF;
                    g += (c >> 8) & 0xFF;
                    b += c & 0xFF;
                    ++count;
                }
            }

            // [PN] Avoid division by zero; if no pixels, skip processing
            if (count == 0)
                continue;

            // [PN] Calculate the average color for the block
            const Uint32 avg = (0xFF << 24) | ((r / count) << 16) | ((g / count) << 8) | (b / count);

            // [PN] Apply the averaged color back to all pixels in the block
            for (int y = by; y < by + block && y < h; ++y)
                for (int x = bx; x < bx + block && x < w; ++x)
                    pixels[y * stride + x] = avg;
        }
    }
}


void V_PProc_SupersampledSmoothing (boolean st_background_on, int st_height)
{
    // [PN] Ensure framebuffer is valid and in 32-bit mode
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    // [PN] Transposed surface: w = SCREENHEIGHT (pitch), h = SCREENWIDTH.
    // [JN] Exclude status bar area from smoothing if active: the bar spans
    // screen rows, which are surface columns here.
    const int stride = argbbuffer->w;
    const int w = stride - (st_background_on ? st_height : 0);
    const int h = argbbuffer->h;
    Uint32 *restrict pixels = (Uint32*)argbbuffer->pixels;
    const int block = post_supersample + 1;

    pp_ss_t job = { pixels, stride, w, h, block };
    I_ThreadsRunRange((h + block - 1) / block, 8, V_PProc_SupersampledSmoothingRange, &job);

}


// -----------------------------------------------------------------------------
// V_PProc_OverbrightGlow
//  [PN] Applies a soft, color-tinted glow to the frame based on the dominant
//  hue of bright areas. Glow intensity and color adapt over time using
//  exponential smoothing.
// -----------------------------------------------------------------------------

static int pp_glow_sums[1024][4];

typedef struct
{
    Uint32 *pixels;
    int     glow_r, glow_g, glow_b;
} pp_glow_t;

static void V_PProc_OverbrightGlowRange (void *userdata, const int start, const int end)
{
    const pp_glow_t *const job = (const pp_glow_t *)userdata;
    Uint32 *p = job->pixels + start;
    const Uint32 *const last = job->pixels + end;
    const int glow_r = job->glow_r, glow_g = job->glow_g, glow_b = job->glow_b;

    int bright_count = 0;
    int bright_r = 0, bright_g = 0, bright_b = 0;

    for (; p < last; ++p)
    {
        Uint32 c = *p;
        int r = (c >> 16) & 0xFF;
        int g = (c >> 8) & 0xFF;
        int b = c & 0xFF;

        // [PN] Accumulate values for bright pixel count and average color
        bright_r += r;
        bright_g += g;
        bright_b += b;
        bright_count++;

        // [PN] Apply glow effect dynamically during the same loop
        int glow_r_adj = ((256 + glow_r) * r) >> 8;
        int glow_g_adj = ((256 + glow_g) * g) >> 8;
        int glow_b_adj = ((256 + glow_b) * b) >> 8;

        // [PN] Branchless clamping (ensuring values don't exceed 255)
        glow_r_adj = glow_r_adj > 255 ? 255 : glow_r_adj;
        glow_g_adj = glow_g_adj > 255 ? 255 : glow_g_adj;
        glow_b_adj = glow_b_adj > 255 ? 255 : glow_b_adj;

        *p = (0xFF << 24) | (glow_r_adj << 16) | (glow_g_adj << 8) | glow_b_adj;
    }

    const int task = start / PP_CHUNK;

    pp_glow_sums[task][0] = bright_count;
    pp_glow_sums[task][1] = bright_r;
    pp_glow_sums[task][2] = bright_g;
    pp_glow_sums[task][3] = bright_b;
}

static void V_PProc_OverbrightGlow (void)
{
    // [PN] Validate input buffer and 32-bit format.
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    const int w = argbbuffer->w;
    const int h = argbbuffer->h;
    Uint32 *restrict pixels = (Uint32 *)argbbuffer->pixels;

    static int glow_r = 0, glow_g = 0, glow_b = 0;

    const int rate = 13; // how quickly we adapt (~0.05 in Q8.8)
    const int npix = w * h;

    pp_glow_t job = { pixels, glow_r, glow_g, glow_b };

    I_ThreadsRunRange(npix, PP_CHUNK, V_PProc_OverbrightGlowRange, &job);

    const int tasks = (npix + PP_CHUNK - 1) / PP_CHUNK;
    int bright_count = 0;
    int bright_r = 0, bright_g = 0, bright_b = 0;

    for (int t = 0; t < tasks; t++)
    {
        bright_count += pp_glow_sums[t][0];
        bright_r += pp_glow_sums[t][1];
        bright_g += pp_glow_sums[t][2];
        bright_b += pp_glow_sums[t][3];
    }

    // [PN] Adapt exposure based on the average brightness of bright pixels
    if (bright_count > 0)
    {
        glow_r = ((glow_r * (rate - 1)) + (bright_r / bright_count)) / rate;
        glow_g = ((glow_g * (rate - 1)) + (bright_g / bright_count)) / rate;
        glow_b = ((glow_b * (rate - 1)) + (bright_b / bright_count)) / rate;
    }
}



// -----------------------------------------------------------------------------
// V_PProc_BloomGlow
//  [PN] Applies an optimized bloom effect with adaptive blur size.
//  Fixed 4x4 downscale, separable blur, resolution-aware bloom spread.
// -----------------------------------------------------------------------------

typedef struct
{
    Uint32 *src;
    Uint32 *bloom;
    Uint32 *blur;
    int     w, h, sw, sh, stride;
    int     blur_radius, recip, boost;
} pp_bloom_t;

static void V_PProc_BloomDownsampleRange (void *userdata, const int b0, const int b1)
{
    const pp_bloom_t *const job = (const pp_bloom_t *)userdata;
    const Uint32 *restrict const src = job->src;
    Uint32 *restrict const bloom = job->bloom;
    const int w = job->w, h = job->h, sw = job->sw, stride = job->stride;

    for (int by = b0; by < b1; ++by)
    {
        const int y0 = by * 4;
        const int y_max = (y0 + 4 < h) ? 4 : h - y0;
        for (int bx = 0; bx < sw; ++bx)
        {
            const int x0 = bx * 4;
            const int x_max = (x0 + 4 < w) ? 4 : w - x0;
            int sum_r = 0, sum_g = 0, sum_b = 0, count = 0;

            for (int dy = 0; dy < y_max; ++dy)
            {
                const int y = y0 + dy;
                const int row = y * w;
                for (int dx = 0; dx < x_max; ++dx)
                {
                    const int x = x0 + dx;
                    const Uint32 c = src[row + x];
                    const int r = (c >> 16) & 0xFF;
                    const int g = (c >> 8) & 0xFF;
                    const int b = c & 0xFF;
                    const int luma = (r * 3 + g * 6 + b) >> 3; // [PN] fast luma estimation
                    if (luma > 200)
                    {
                        sum_r += r;
                        sum_g += g;
                        sum_b += b;
                        ++count;
                    }
                }
            }
            if (count)
                bloom[by * stride + bx] = (0xFF << 24)
                                        | ((sum_r / count) << 16)
                                        | ((sum_g / count) << 8)
                                        |  (sum_b / count);
            else
                bloom[by * stride + bx] = 0;
        }
    }
}

static void V_PProc_BloomHorizRange (void *userdata, const int y0, const int y1)
{
    const pp_bloom_t *const job = (const pp_bloom_t *)userdata;
    const Uint32 *restrict const bloom = job->bloom;
    Uint32 *restrict const blur = job->blur;
    const int sw = job->sw, stride = job->stride;
    const int blur_radius = job->blur_radius, recip = job->recip;

    // [PN] Main loop — per scan‑line
    for (int y = y0; y < y1; ++y)
    {
        const int row = y * stride;
        int r_sum = 0, g_sum = 0, b_sum = 0;

        // [JN] Initialize sum for the first window.
        for (int kx = -blur_radius; kx <= blur_radius; ++kx)
        {
            const Uint32 c = bloom[row + (blur_radius + kx)];
            r_sum += (c >> 16) & 0xFF;
            g_sum += (c >> 8) & 0xFF;
            b_sum += c & 0xFF;
        }
        blur[row + blur_radius] = (0xFF << 24)
                                | (((r_sum * recip) >> 16) << 16)
                                | (((g_sum * recip) >> 16) << 8)
                                |  ((b_sum * recip) >> 16);

        // [JN] Sliding window for the remaining x.
        for (int x = blur_radius + 1; x < sw - blur_radius; ++x)
        {
            // [JN] Subtract the left pixel, add the right pixel.
            const Uint32 c_out = bloom[row + (x - blur_radius - 1)];
            const Uint32 c_in  = bloom[row + (x + blur_radius)];
            r_sum += ((c_in >> 16) & 0xFF) - ((c_out >> 16) & 0xFF);
            g_sum += ((c_in >> 8) & 0xFF) - ((c_out >> 8) & 0xFF);
            b_sum += (c_in & 0xFF) - (c_out & 0xFF);

            blur[row + x] = (0xFF << 24)
                          | (((r_sum * recip) >> 16) << 16)
                          | (((g_sum * recip) >> 16) << 8)
                          |  ((b_sum * recip) >> 16);
        }
    }
}

static void V_PProc_BloomVertRange (void *userdata, const int x0, const int x1)
{
    const pp_bloom_t *const job = (const pp_bloom_t *)userdata;
    Uint32 *restrict const bloom = job->bloom;
    const Uint32 *restrict const blur = job->blur;
    const int sh = job->sh, stride = job->stride;
    const int blur_radius = job->blur_radius, recip = job->recip;

    // [PN] Vertical blur
    for (int x = x0; x < x1; ++x)
    {
        int r_sum = 0, g_sum = 0, b_sum = 0;

        // [JN] Initialize sum for the first window along y.
        for (int ky = -blur_radius; ky <= blur_radius; ++ky)
        {
            const int krow = (blur_radius + ky) * stride;
            const Uint32 c = blur[krow + x];
            r_sum += (c >> 16) & 0xFF;
            g_sum += (c >> 8) & 0xFF;
            b_sum += c & 0xFF;
        }
        bloom[blur_radius * stride + x] = (0xFF << 24)
                                        | (((r_sum * recip) >> 16) << 16)
                                        | (((g_sum * recip) >> 16) << 8)
                                        |  ((b_sum * recip) >> 16);

        // [JN] Sliding window along y.
        for (int y = blur_radius + 1; y < sh - blur_radius; ++y)
        {
            const int row_out = (y - blur_radius - 1) * stride;
            const int row_in  = (y + blur_radius) * stride;
            const Uint32 c_out = blur[row_out + x];
            const Uint32 c_in  = blur[row_in + x];
            r_sum += ((c_in >> 16) & 0xFF) - ((c_out >> 16) & 0xFF);
            g_sum += ((c_in >> 8) & 0xFF) - ((c_out >> 8) & 0xFF);
            b_sum += (c_in & 0xFF) - (c_out & 0xFF);

            bloom[y * stride + x] = (0xFF << 24)
                                  | (((r_sum * recip) >> 16) << 16)
                                  | (((g_sum * recip) >> 16) << 8)
                                  |  ((b_sum * recip) >> 16);
        }
    }
}

static void V_PProc_BloomUpscaleRange (void *userdata, const int b0, const int b1)
{
    const pp_bloom_t *const job = (const pp_bloom_t *)userdata;
    Uint32 *restrict const src = job->src;
    const Uint32 *restrict const bloom = job->bloom;
    const int w = job->w, h = job->h, sw = job->sw, stride = job->stride;
    const int boost = job->boost;

    for (int by = b0; by < b1; ++by)
    {
        const int y0 = by * 4;
        const int y_max = (y0 + 4 < h) ? 4 : h - y0;
        for (int bx = 0; bx < sw; ++bx)
        {
            const Uint32 bloom_px = bloom[by * stride + bx];
            const int r_b = (bloom_px >> 16) & 0xFF;
            const int g_b = (bloom_px >> 8) & 0xFF;
            const int b_b = bloom_px & 0xFF;

            if ((r_b | g_b | b_b) == 0)
                continue;

            const int x0 = bx * 4;
            const int x_max = (x0 + 4 < w) ? 4 : w - x0;

            for (int dy = 0; dy < y_max; ++dy)
            {
                const int y = y0 + dy;
                const int row = y * w;
                for (int dx = 0; dx < x_max; ++dx)
                {
                    const int x = x0 + dx;
                    Uint32 *restrict p = &src[row + x];
                    const Uint32 base = *p;
                    const int r = (base >> 16) & 0xFF;
                    const int g = (base >> 8) & 0xFF;
                    const int b = base & 0xFF;
                    int r_blend = r + ((r_b * boost) >> 2); if (r_blend > 255) r_blend = 255;
                    int g_blend = g + ((g_b * boost) >> 2); if (g_blend > 255) g_blend = 255;
                    int b_blend = b + ((b_b * boost) >> 2); if (b_blend > 255) b_blend = 255;
                    *p = (0xFF << 24) | (r_blend << 16) | (g_blend << 8) | b_blend;
                }
            }
        }
    }
}

static void V_PProc_BloomGlow(void)
{
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    const int w = argbbuffer->w;
    const int h = argbbuffer->h;
    const int sw = w >> 2; // [PN] downscale factor fixed at 4
    const int sh = h >> 2;
    const int stride = sw;
    const size_t needed_size = (size_t)(sw * sh) * sizeof(Uint32);

    static Uint32 *bloom_buf = NULL;
    static Uint32 *blur_buf = NULL;
    static size_t bloom_buf_size = 0;
    static size_t blur_buf_size = 0;

    // [PN] Reallocate bloom buffer if needed
    if (bloom_buf_size != needed_size)
    {
        free(bloom_buf);
        bloom_buf = (Uint32 *)malloc(needed_size);
        if (!bloom_buf)
            return;
        memset(bloom_buf, 0, needed_size);
        bloom_buf_size = needed_size;
    }

    // [PN] Reallocate blur buffer if needed
    if (blur_buf_size != needed_size)
    {
        free(blur_buf);
        blur_buf = (Uint32 *)malloc(needed_size);
        if (!blur_buf)
            return;
        memset(blur_buf, 0, needed_size);
        blur_buf_size = needed_size;
    }

    Uint32 *restrict src = (Uint32*)argbbuffer->pixels;
    Uint32 *restrict bloom = bloom_buf;
    Uint32 *restrict blur = blur_buf;

    // [PN] Determine blur radius based on resolution
    const int blur_radius = (vid_resolution >= 3) ? 2 : 1; // 1 -> 3x3, 2 -> 5x5 blur

    #define RECIP3  21845  // (1/3) * 65536
    #define RECIP5  13107  // (1/5) * 65536
    const int count = 2 * blur_radius + 1;
    const int recip = (count == 3) ? RECIP3 : RECIP5;

    // [JN] Calculate blending boost depending on rendering resolution.
    // [PN] Indexed by vid_resolution, so it must cover every step up to MAXHIRES.
    static const int boost_factor[] = { 0, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2 };
    const int boost = boost_factor[vid_resolution];

    pp_bloom_t job = { src, bloom, blur, w, h, sw, sh, stride, blur_radius, recip, boost };

    I_ThreadsRunRange(sh, 8, V_PProc_BloomDownsampleRange, &job);
    I_ThreadsRunRange(sh, 8, V_PProc_BloomHorizRange, &job);
    I_ThreadsRunRange(sw, 16, V_PProc_BloomVertRange, &job);
    I_ThreadsRunRange(sh, 8, V_PProc_BloomUpscaleRange, &job);
}


// -----------------------------------------------------------------------------
// V_PProc_AnalogRGBDrift
//  [PN] Applies analog-style RGB drift effect by offsetting red and blue 
//  channels horizontally in opposite directions.
//  Creates a chromatic aberration/glitchy visual by shifting color channels 
//  on CPU after the frame is rendered.
// -----------------------------------------------------------------------------

typedef struct
{
    pixel_t       *src;
    const pixel_t *orig;
    const int     *x_src_r;
    const int     *x_src_b;
    int            width, height;
} pp_rgbdrift_t;

static void V_PProc_AnalogRGBDriftRange (void *userdata, const int y0, const int y1)
{
    const pp_rgbdrift_t *const job = (const pp_rgbdrift_t *)userdata;
    pixel_t *restrict const src = job->src;
    const pixel_t *restrict const chromabuf = job->orig;
    const int *restrict const x_src_r = job->x_src_r;
    const int *restrict const x_src_b = job->x_src_b;
    const int width = job->width;
    const int height = job->height;

    for (int y = y0; y < y1; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const size_t idx = (size_t)x * height + y;
            const pixel_t orig = chromabuf[idx];
            const pixel_t rsrc = chromabuf[(size_t)x_src_r[x] * height + y];
            const pixel_t bsrc = chromabuf[(size_t)x_src_b[x] * height + y];

            const int r = (rsrc >> 16) & 0xFF;
            const int g = (orig >> 8) & 0xFF;
            const int b = bsrc & 0xFF;

            src[idx] = 0xFF000000 | (r << 16) | (g << 8) | b;
        }
    }
}

static void V_PProc_AnalogRGBDrift (void)
{
    // [PN] Check if the framebuffer is valid.
    if (!argbbuffer)
        return;

    const int width = SCREENWIDTH;
    const int height = SCREENHEIGHT;
    const size_t total_pixels = SCREENAREA;
    const size_t needed_size = total_pixels * sizeof(pixel_t);

    // [PN] Static buffer to store the original frame for safe sampling during modification
    static pixel_t *restrict chromabuf = NULL;
    static size_t chromabuf_size = 0;

    // [PN] Reallocate buffer if resolution has changed
    if (chromabuf_size != needed_size)
    {
        free(chromabuf);
        chromabuf = malloc(needed_size);
        if (!chromabuf)
            return;
        chromabuf_size = needed_size;
    }

    // [PN] Copy the current frame into the temporary buffer
    pixel_t *restrict const src = (pixel_t*)argbbuffer->pixels;
    V_PProc_Copy(chromabuf, src, (int)total_pixels);

    // [JN] Calculate the RGB drift offset depending on resolution.
    const int dx = post_rgbdrift + ((vid_resolution > 2) ? (vid_resolution - 2) : 0);

    // [PN] Precompute shifted column indices for red (left) and blue (right) channels
    static int *restrict x_src_r = NULL;
    static int *restrict x_src_b = NULL;
    static int allocated_width = 0;
    static int last_dx = -1;

    if (allocated_width != width || last_dx != dx)
    {
        free(x_src_r);
        free(x_src_b);

        x_src_r = malloc(sizeof(int) * width);
        x_src_b = malloc(sizeof(int) * width);
        if (!x_src_r || !x_src_b)
        {
            free(x_src_r); x_src_r = NULL;
            free(x_src_b); x_src_b = NULL;
            return;
        }

        // [PN] Precompute the column indices for the red and blue channel shifts
        for (int x = 0; x < width; ++x)
        {
            x_src_r[x] = (x - dx < 0) ? 0 : x - dx; // Red shifts left
            x_src_b[x] = (x + dx >= width) ? width - 1 : x + dx; // Blue shifts right
        }

        allocated_width = width;
        last_dx = dx;
    }

    pp_rgbdrift_t job = { src, chromabuf, x_src_r, x_src_b, width, height };
    I_ThreadsRunRange(height, 32, V_PProc_AnalogRGBDriftRange, &job);
}



// -----------------------------------------------------------------------------
// V_PProc_VHSLineDistortion
//  [PN] Applies a VHS-style horizontal line glitch effect.
//  Random horizontal line segments are shifted left or right across the frame,
//  mimicking analog tape distortions. This effect is subtle but expressive,
//  especially at higher resolutions or during gameplay intensity spikes.
//  It introduces short-lived pixel offsets for 2–4 scanlines at a time,
//  with randomized amplitude and location each frame.
// -----------------------------------------------------------------------------

static void V_PProc_VHSLineDistortion (void)
{
    // [PN] Check if argbbuffer exists and is in 32-bit pixel format
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    // [PN] Transposed layout: a screen row is a strided run along x
    // (pitch SCREENHEIGHT); block ranges over screen y (contiguous).
    const int width  = SCREENWIDTH;  // screen x range
    const int height = SCREENHEIGHT; // screen y range
    const int pitch  = SCREENHEIGHT; // stride between screen columns

    // [PN] Framebuffer pointer; restrict allows better compiler optimization
    Uint32 *restrict pixels = (Uint32 *restrict)argbbuffer->pixels;

    // [PN] Block height: 4–6 lines scaled by resolution
    const int block_height = (4 + ID_RealRandom() % 3) * vid_resolution;

    // [PN] Start line: random, but ensures block fits within frame
    const int y_start = ID_RealRandom() % (height > block_height ? height - block_height : 1);

    // [PN] Horizontal shift: range [-5..+5]
    const int shift_val = (ID_RealRandom() % 11) - 5;
    if (shift_val == 0)
        return;

    const int abs_shift = (shift_val > 0) ? shift_val : -shift_val;
    const Uint32 black_pixel = 0xFF000000;

    // [PN] Apply line distortion per row within the selected block
    for (int y = y_start; y < y_start + block_height; ++y)
    {
        if (shift_val > 0)
        {
            // [PN] Right shift — copy pixels rightward
            for (int x = width - 1; x >= abs_shift; --x)
                pixels[x * pitch + y] = pixels[(x - abs_shift) * pitch + y];

            // [PN] Fill left edge with black
            for (int x = 0; x < abs_shift; ++x)
                pixels[x * pitch + y] = black_pixel;
        }
        else
        {
            // [PN] Left shift — copy pixels leftward
            for (int x = abs_shift; x < width; ++x)
                pixels[(x - abs_shift) * pitch + y] = pixels[x * pitch + y];

            // [PN] Fill right edge with black
            for (int x = width - abs_shift; x < width; ++x)
                pixels[x * pitch + y] = black_pixel;
        }
    }
}

// -----------------------------------------------------------------------------
// V_PProc_ScreenVignette
//  [PN] Applies a radial vignette effect that darkens pixels based on distance
//  from screen center. Intensity is controlled by 'post_vignette' variable,
//  mapping to predefined attenuation levels.
//  The effect subtly focuses player's vision toward center, enhancing atmosphere.
//
//  Implemented using Q8.8 fixed-point math — no floats used.
// -----------------------------------------------------------------------------

typedef struct
{
    Uint32 *fb;
    int     w, cx, cy;
    int     max_dist2;
    int     att_max;
} pp_vignette_t;

static void V_PProc_ScreenVignetteRange (void *userdata, const int y0, const int y1)
{
    const pp_vignette_t *const job = (const pp_vignette_t *)userdata;
    const int w = job->w, cx = job->cx, cy = job->cy;
    const int max_dist2 = job->max_dist2, att_max = job->att_max;
    Uint32 *restrict const fb = job->fb;

    for (int y = y0; y < y1; ++y)
    {
        const int dy   = y - cy;
        const int dy2  = dy * dy;
        Uint32 *restrict row = fb + (size_t)y * w;

        int x      = 0;
        int dx     = -cx;
        int dist2  = dx * dx + dy2;
        int inc    = (dx << 1) + 1;

        for (; x < w; ++x)
        {
            // [PN] Attenuation (Q8.8): 0..255
            const int atten  = (dist2 >= max_dist2)
                               ? att_max
                               : (dist2 * att_max) / max_dist2;
            const int scale  = 256 - atten;          // 1.0 – attenuation

            // [PN] Apply scale
            const Uint32 px = row[x];
            const int r = (((px >> 16) & 0xFF) * scale) >> 8;
            const int g = (((px >>  8) & 0xFF) * scale) >> 8;
            const int b = (( px        & 0xFF) * scale) >> 8;

            // [PN] Incremental x² update
            row[x] = 0xFF000000 | (r << 16) | (g << 8) | b;

            dist2 += inc;
            inc   += 2;
        }
    }
}

static void V_PProc_ScreenVignette (void)
{
    // [PN] Validate input buffer and 32-bit pixel format
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    const int  w  = argbbuffer->w;
    const int  h  = argbbuffer->h;
    Uint32 *restrict const fb = (Uint32 *)argbbuffer->pixels;

    const int cx = w >> 1;
    const int cy = h >> 1;
    const int max_dist2 = cx * cx + cy * cy;

    static const int att_tbl[] = { 0, 80, 146, 200, 255 };
    const int att_max = att_tbl[post_vignette];
    if (att_max == 0)
        return;

    pp_vignette_t job = { fb, w, cx, cy, max_dist2, att_max };

    I_ThreadsRunRange(h, 32, V_PProc_ScreenVignetteRange, &job);
}

// -----------------------------------------------------------------------------
// V_PProc_MotionBlur
//  [PN] Applies a motion blur effect by blending the current frame with a 
//  previously stored frame. This creates a perceptual smearing effect that 
//  enhances the feeling of motion, especially at lower framerates.
//
//  The blending strength is dynamically controlled by the post_motionblur 
//  variable, which adjusts the RGB weighting between the current 
//  and previous frame (e.g., 9:1 = very subtle, 9:1 = strong trail).
//
//  At uncapped framerate, the function uses a minimal ring buffer for frame 
//  history; at capped framerate (35 FPS), it switches to a simpler single-buffer 
//  mode for efficiency.
//
//  The function responds to resolution changes and preserves internal state 
//  across frames to maintain smooth and stable rendering effects.
// -----------------------------------------------------------------------------

#define MAX_BLUR_LAG 1

typedef struct
{
    Uint32       *fb;
    const Uint32 *oldF;
    int           w_cur, w_prev;
} pp_mblur_t;

static void V_PProc_MotionBlurRange (void *userdata, const int start, const int end)
{
    const pp_mblur_t *const job = (const pp_mblur_t *)userdata;
    Uint32 *restrict const fb = job->fb;
    const Uint32 *restrict const oldF = job->oldF;
    const int w_cur = job->w_cur, w_prev = job->w_prev;

    for (int i = start; i < end; ++i)
    {
        const Uint32 c = fb[i];
        const Uint32 o = oldF[i];

        const int r = (((c >> 16 & 0xFF) * w_cur)  + ((o >> 16 & 0xFF) * w_prev)) >> 8;
        const int g = (((c >>  8 & 0xFF) * w_cur)  + ((o >>  8 & 0xFF) * w_prev)) >> 8;
        const int b = (((c       & 0xFF) * w_cur)  + ((o       & 0xFF) * w_prev)) >> 8;

        fb[i] = 0xFF000000 | (r << 16) | (g << 8) | b;
    }
}


static void V_PProc_MotionBlur (void)
{
    // [PN] Validate framebuffer & format
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    const int  w   = argbbuffer->w;
    const int  h   = argbbuffer->h;
    Uint32 *restrict const fb = (Uint32 *)argbbuffer->pixels;
    const size_t pix_cnt = (size_t)w * h;
    const size_t buf_sz  = pix_cnt * sizeof(Uint32);

    // [PN] Q8.8 weight table (≈curr/10 * 256, prev/10 * 256) ↴
    static const uint16_t Wtbl[5][2] = {
        {205,  51}, // Soft  ( 0.8, 0.2 )
        {179,  77}, // Light ( 0.7, 0.3 )
        {154, 102}, // Med   ( 0.6, 0.4 )
        {128, 128}, // Heavy ( 0.5, 0.5 )
        { 26, 230}  // Ghost ( 0.1, 0.9 )
    };

    const uint16_t w_cur  = Wtbl[post_motionblur - 1][0];
    const uint16_t w_prev = Wtbl[post_motionblur - 1][1];

    // [PN] Buffer management
    static Uint32 *prev_frame = NULL;              // single‑buffer mode
    static size_t prev_size   = 0;

    static Uint32 *ring[MAX_BLUR_LAG + 1] = {0};   // uncapped‑FPS ring
    static size_t ring_size = 0;
    static int    ring_idx  = 0;

    const int uncapped = vid_uncapped_fps;

    if (uncapped)
    {
        if (ring_size != buf_sz)
        {
            for (int i = 0; i <= MAX_BLUR_LAG; ++i)
            {
                Uint32 *tmp = realloc(ring[i], buf_sz);
                if (!tmp)
                {
                    free(ring[i]);
                    ring[i] = NULL;
                }
                else
                {
                    ring[i] = tmp;
                    memset(tmp, 0, buf_sz);
                }
            }
            ring_size = buf_sz;
        }
    }
    else if (prev_size != buf_sz)
    {
        Uint32 *tmp = realloc(prev_frame, buf_sz);
        if (!tmp)
        {
            free(prev_frame);
            prev_frame = NULL;
        }
        else
        {
            prev_frame = tmp;
            memset(tmp, 0, buf_sz);
        }
        prev_size = buf_sz;
    }

    // [PN] Choose previous‑frame source
    const uint32_t *restrict const oldF = uncapped
        ? ring[(ring_idx + MAX_BLUR_LAG) & MAX_BLUR_LAG]
        : prev_frame;

    if (!oldF) return;   // nothing to blend with yet

    // [PN] Blend loop
    pp_mblur_t job = { fb, oldF, w_cur, w_prev };
    I_ThreadsRunRange((int)pix_cnt, PP_CHUNK, V_PProc_MotionBlurRange, &job);

    // [PN] Save current frame
    if (uncapped)
    {
        ring_idx = (ring_idx + 1) & MAX_BLUR_LAG;  // mod power‑of‑two
        V_PProc_Copy(ring[ring_idx], fb, (int)pix_cnt);
    }
    else
    {
        V_PProc_Copy(prev_frame, fb, (int)pix_cnt);
    }
}

// -----------------------------------------------------------------------------
// V_PProc_FilmGrain
//  [PN] Adds a pseudo-random film grain effect to the screen. Grain pattern is
//  updated once per game tick using a fast integer-based formula and stored in
//  a reusable 8-bit buffer.
// -----------------------------------------------------------------------------

typedef struct
{
    uint8_t     *map;
    unsigned int seed;
    int          amp;
    int          mix_seed;
} pp_grain_noise_t;

typedef struct
{
    Uint32        *pixels;
    const uint8_t *noise;
} pp_grain_apply_t;

static void V_PProc_FilmGrainNoiseRange (void *userdata, const int start, const int end)
{
    const pp_grain_noise_t *const job = (const pp_grain_noise_t *)userdata;
    uint8_t *const grain_noise_map = job->map;
    const unsigned int seed = job->seed;
    const int amp = job->amp;
    const int mix_seed = job->mix_seed;

    for (int i = start; i < end; ++i)
    {
            // [JN] Fast low-cost pixel shuffler — XORs a mixed index with seed,
            // then distorts bits via variable right-shift.
            // Produces grain-like chaos with no patterns or banding.
            // No multiplications, no rand() per pixel.
            unsigned int mix = seed ^ (i + (i >> 7) + (i << 3));
            mix ^= (mix >> mix_seed);
            
            const int offset = (int)(mix % (amp * 2 + 1)) - amp;
            grain_noise_map[i] = (uint8_t)(offset + 128);
    }
}

static void V_PProc_FilmGrainApplyRange (void *userdata, const int start, const int end)
{
    const pp_grain_apply_t *const job = (const pp_grain_apply_t *)userdata;
    Uint32 *restrict const pixels = job->pixels;
    const uint8_t *restrict const noise = job->noise;

    // [PN] Apply per-pixel noise offset to RGB channels
    for (int i = start; i < end; ++i)
    {
        const int offset = (int)noise[i] - 128;

        const Uint32 px = pixels[i];
        int r = ((px >> 16) & 0xFF) + offset;
        int g = ((px >>  8) & 0xFF) + offset;
        int b = ( px        & 0xFF) + offset;

        // [PN] Clamp RGB values to 0..255
        if (r < 0) r = 0; else if (r > 255) r = 255;
        if (g < 0) g = 0; else if (g > 255) g = 255;
        if (b < 0) b = 0; else if (b > 255) b = 255;

        // [PN] Store final pixel with original alpha
        pixels[i] = 0xFF000000 | (r << 16) | (g << 8) | b;
    }
}


static void V_PProc_FilmGrain (void)
{
    // [PN] Early out if buffer is invalid or pixel format isn't 32-bit RGBA
    if (!argbbuffer || argbbuffer->format->BytesPerPixel != 4)
        return;

    static uint8_t *restrict grain_noise_map = NULL; // [PN] Persistent 8-bit noise buffer
    static size_t grain_noise_map_size = 0;          // [PN] Ensures reallocation on res change
    static int last_gametic_updated = -1;            // [PN] Only recompute noise once per tic

    const int w = argbbuffer->w;
    const int h = argbbuffer->h;
    const size_t npix = (size_t)w * h;

    // [PN] Allocate or resize noise map to match resolution
    if (grain_noise_map_size != npix)
    {
        free(grain_noise_map);
        grain_noise_map = (uint8_t *)malloc(npix);
        if (!grain_noise_map)
        {
            grain_noise_map_size = 0;
            return;
        }
        grain_noise_map_size = npix;
        last_gametic_updated = -1; // [PN] Force full refresh
    }

    if (gametic != last_gametic_updated)
    {
        const unsigned int seed = ID_RealRandom();      // [PN] Per-frame noise basis
        const int amp = post_filmgrain * 2;             // [PN] Noise amplitude range: [-amp..+amp]
        const int mix_seed = (ID_RealRandom() % 8) + 1; // [JN] Randomized mixed seed for using below.

        pp_grain_noise_t job = { grain_noise_map, seed, amp, mix_seed };
        I_ThreadsRunRange((int)npix, PP_CHUNK, V_PProc_FilmGrainNoiseRange, &job);

        last_gametic_updated = gametic;
    }

    Uint32 *restrict const pixels = (Uint32 *restrict)argbbuffer->pixels;
    const uint8_t *restrict const noise = grain_noise_map;

    pp_grain_apply_t job = { pixels, noise };
    I_ThreadsRunRange((int)npix, PP_CHUNK, V_PProc_FilmGrainApplyRange, &job);
}


// -----------------------------------------------------------------------------
// V_PProc_Display and V_PProc_PlayerView
//  [JN] Dilute functions that triggers general purpose post-processing effects 
//  (D_Display) and for player view only (R_RenderPlayerView).
// -----------------------------------------------------------------------------

boolean pproc_display_effects;
boolean pproc_plyrview_effects;

boolean V_PProc_EffectsActive (void)
{
    return (pproc_display_effects || pproc_plyrview_effects);
}

void V_PProc_Display (boolean supress)
{
    pproc_display_effects =
        post_overglow || post_rgbdrift || post_vhsdist;
    
    if (cleanshot_pending)
        return;

    // Overbright Glow
    if (post_overglow && !supress)
        V_PProc_OverbrightGlow();

    // Analog RGB Drift
    if (post_rgbdrift)
        V_PProc_AnalogRGBDrift();

    // VHS Line Distortion
    if (post_vhsdist)
        V_PProc_VHSLineDistortion();
}

void V_PProc_PlayerView (void)
{
    pproc_plyrview_effects =
        post_bloom || post_filmgrain || post_motionblur || post_vignette;

    if (cleanshot_pending)
        return;

    // Soft bloom
    if (post_bloom)
        V_PProc_BloomGlow();

    // Film Grain
    if (post_filmgrain)
        V_PProc_FilmGrain();

    // Motion Blur
    if (post_motionblur)
        V_PProc_MotionBlur();

    // Screen Vignette
    if (post_vignette)
        V_PProc_ScreenVignette();
}
