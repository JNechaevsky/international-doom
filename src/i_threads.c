//
// Copyright(C) 2026-2027 Polina "Aura" N.
// Copyright(C) 2026-207 Julia Nechaevskaya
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
//  Worker pool shared by column-slab rendering and 2D range drawing.
//  I_ThreadsRunRange() splits work into column ranges across SDL threads.
//

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "doomtype.h"
#include "i_system.h"
#include "id_vars.h"
#include "i_threads.h"


// Maximum number of rendering threads, the main thread included.

#define MAX_THREADS 16

// Worker pool.

static SDL_Thread   *workers[MAX_THREADS];
static int           numworkers;
static SDL_sem      *wake_sem;
static SDL_sem      *done_sem;
static SDL_atomic_t active_workers;
static boolean       pool_shutdown;

// Parallel-for job state.

static i_threadsrange_t range_fn;
static void *range_data;
static int range_chunk, range_count, range_tasks;
static SDL_atomic_t next_task;


// -----------------------------------------------------------------------------
// I_ThreadsTakeRange
// Takes chunks of the parallel-for range until it is empty.
// -----------------------------------------------------------------------------

static void I_ThreadsTakeRange (void)
{
    for (;;)
    {
        const int t = SDL_AtomicAdd(&next_task, 1);

        if (t >= range_tasks)
            break;

        const int start = t * range_chunk;
        int end = start + range_chunk;

        if (end > range_count)
            end = range_count;

        range_fn(range_data, start, end);
    }
}


// -----------------------------------------------------------------------------
// I_ThreadsWorker
// -----------------------------------------------------------------------------

static int I_ThreadsWorker (void *unused)
{
    (void)unused;

    for (;;)
    {
        SDL_SemWait(wake_sem);

        if (pool_shutdown)
            break;

        I_ThreadsTakeRange();

        // [PN] The last worker to finish signals the single done event.
        if (SDL_AtomicDecRef(&active_workers))
            SDL_SemPost(done_sem);
    }

    return 0;
}


// -----------------------------------------------------------------------------
// I_ThreadsStartWorkers
// -----------------------------------------------------------------------------

static void I_ThreadsStartWorkers (const int threads)
{
    if (wake_sem == NULL)
    {
        wake_sem = SDL_CreateSemaphore(0);
        done_sem = SDL_CreateSemaphore(0);
    }

    if (wake_sem == NULL || done_sem == NULL)
        return;

    pool_shutdown = false;

    for (int i = 0; i < threads - 1; ++i)
    {
        SDL_Thread *const thread = SDL_CreateThread(I_ThreadsWorker, "i_threads", NULL);

        if (thread == NULL)
            break;

        workers[numworkers++] = thread;
    }
}


// -----------------------------------------------------------------------------
// I_ThreadsStopWorkers
// -----------------------------------------------------------------------------

static void I_ThreadsStopWorkers (void)
{
    if (numworkers == 0)
        return;

    pool_shutdown = true;

    for (int i = 0; i < numworkers; ++i)
        SDL_SemPost(wake_sem);

    for (int i = 0; i < numworkers; ++i)
        SDL_WaitThread(workers[i], NULL);

    numworkers = 0;
    pool_shutdown = false;
}


// -----------------------------------------------------------------------------
// I_ThreadsDesiredThreads
// One thread per CPU core, capped, main thread included.
// -----------------------------------------------------------------------------

static int I_ThreadsDesiredThreads (void)
{
    // [PN] CPU count is fixed at runtime: query SDL once, keep the capped result.
    static int threads;

    if (threads == 0)
    {
        threads = SDL_GetCPUCount();

        if (threads < 1)
            threads = 1;

        if (threads > MAX_THREADS)
            threads = MAX_THREADS;
    }

    return threads;
}

int I_ThreadsNumThreads (void)
{
    return I_ThreadsDesiredThreads();
}


// -----------------------------------------------------------------------------
// I_ThreadsRunRange
// Runs fn(userdata, start, end) over [0, count) in chunks, on the pool.
// -----------------------------------------------------------------------------

// [PN] Simple reusable barrier. Safe here because I_ThreadsRunRange(count, 1)
// runs exactly `count` slabs concurrently (main + count-1 workers).
static SDL_atomic_t barrier_arrived;
static SDL_atomic_t barrier_gen;

void I_ThreadsBarrier (const int count)
{
    const int gen = SDL_AtomicGet(&barrier_gen);

    if (SDL_AtomicAdd(&barrier_arrived, 1) + 1 == count)
    {
        SDL_AtomicSet(&barrier_arrived, 0);
        SDL_AtomicAdd(&barrier_gen, 1);
    }
    else
    {
        while (SDL_AtomicGet(&barrier_gen) == gen)
            SDL_Delay(0);
    }
}

void I_ThreadsRunRange (const int count, const int chunk, i_threadsrange_t fn, void *userdata)
{
    if (count <= 0)
        return;

    const int threads = I_ThreadsDesiredThreads();

    if (threads != numworkers + 1)
    {
        I_ThreadsStopWorkers();

        if (threads > 1)
            I_ThreadsStartWorkers(threads);
    }

    range_fn = fn;
    range_data = userdata;
    range_chunk = chunk;
    range_count = count;
    range_tasks = (count + chunk - 1) / chunk;

    if (numworkers > 0 && range_tasks > 1)
    {
        // [PN] Main takes a chunk: wake range_tasks - 1 workers; one chunk runs inline.
        int wake = range_tasks - 1;

        if (wake > numworkers)
            wake = numworkers;

        SDL_AtomicSet(&next_task, 0);
        SDL_AtomicSet(&active_workers, wake);

        for (int i = 0; i < wake; ++i)
            SDL_SemPost(wake_sem);

        I_ThreadsTakeRange();

        // [PN] A worker that hits I_Error parks and hands the message to main,
        // so it cannot post done_sem.  Keep checking for that handoff instead
        // of blocking forever on the semaphore.
        for (;;)
        {
            I_HandlePendingError();

            if (SDL_SemWaitTimeout(done_sem, 10) == 0)
                break;
        }

        I_HandlePendingError();
    }
    else
    {
        for (int t = 0; t < range_tasks; ++t)
        {
            int start = t * chunk;
            int end = start + chunk;

            if (end > count)
                end = count;

            fn(userdata, start, end);
        }
    }

    range_tasks = 0;
}


// -----------------------------------------------------------------------------
// Shared slab helpers (Doom and Heretic)
// -----------------------------------------------------------------------------

static int slab_env_k = -2;

int I_SlabEnvK (void)
{
    if (slab_env_k == -2)
    {
        const char *const s = getenv("R_SLAB_K");
        slab_env_k = s ? atoi(s) : -1;
    }

    return slab_env_k;
}

int I_SlabChooseK (const int viewwidth)
{
    int k = I_SlabEnvK();

    if (k < 0)
    {
        const int threads = I_ThreadsNumThreads();

        k = (threads >= I_SLAB_MAX) ? I_SLAB_MAX
          : (threads >= 8) ? 8 : 1;
    }

    // [PN] 0/1 = one full-width serial slab (old "serial reference" semantics).
    if (k < 1)
        k = 1;

    if (k > I_ThreadsNumThreads())
        k = I_ThreadsNumThreads();
    if (k > I_SLAB_MAX)
        k = I_SLAB_MAX;

    while (k > 1 && viewwidth / k < 32)
        k--;

    return k;
}

void I_SlabBalanceInit (i_slabbalance_t *const balance, const int width, const int k)
{
    for (int i = 0; i <= k; i++)
        balance->bounds[i] = (width * i) / k;
    for (int i = 0; i < k; i++)
        balance->work[i] = 0.0;
    balance->k = k;
    balance->width = width;
}

// [PN] Adaptive load balancing: every frame slowly move a small share of the
// view width from slower slabs to faster ones. Output is independent of the
// split points; the plan is damped and has hysteresis.
void I_SlabBalanceNext (i_slabbalance_t *const balance, const i_slabctx_t *const ctx)
{
    const int width = balance->width;
    const int k = balance->k;
    double total = 0.0;

    for (int i = 0; i < k; i++)
    {
        const double w = (double)ctx[i].time_us;
        balance->work[i] = balance->work[i] * 0.9 + w * 0.1;
        total += balance->work[i];
    }
    if (total <= 0.0)
        return;

    const double ideal = 1.0 / k;
    int over = 0, under = 0;
    double worst = 0.0;
    double tp[I_SLAB_MAX];

    for (int i = 0; i < k; i++)
    {
        tp[i] = balance->work[i] / total;
        if (tp[i] > ideal)
            over++;
        else
            under++;
        if (tp[i] > worst)
            worst = tp[i];
    }

    if (worst <= ideal * 1.10)
        return;

    const double shuffle = ideal * 0.25;
    double remove = shuffle / 2.0;
    double add = shuffle - remove;
    if (over > 0)
        remove /= over;
    if (under > 0)
        add /= under;

    double widths[I_SLAB_MAX];
    double sum = 0.0;
    for (int i = 0; i < k; i++)
    {
        const double oldw =
            (double)(balance->bounds[i + 1] - balance->bounds[i]) / width;
        const double imbalance = fabs(tp[i] - ideal);
        widths[i] = (imbalance > ideal * 0.10)
                  ? oldw + ((tp[i] > ideal) ? -remove : add)
                  : oldw;
        sum += widths[i];
    }
    if (sum <= 0.0)
        return;

    int start = 0;
    double cum = 0.0;
    for (int i = 0; i < k - 1; i++)
    {
        cum += widths[i] / sum;
        int end = (int)lround((double)width * cum);
        end = MAX(end, start + 1);
        end = MIN(end, width - (k - 1 - i));
        balance->bounds[i + 1] = end;
        start = end;
    }
}
