//
// Copyright(C) 2026 Polina "Aura" N.
// Copyright(C) 2026 Julia Nechaevskaya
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
//  Threaded rasterization of the software renderer. The wall, sky and plane
//  passes only record their per-column and per-span parameters; the pixels
//  are filled afterwards, column tile by column tile, on SDL threads.
//  The same pool also runs masked mid-texture and sprite columns and wide
//  2D patches, split into column ranges with I_ThreadsRunRange().
//

#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "doomtype.h"
#include "i_system.h"
#include "id_vars.h"
#include "i_threads.h"


// Columns per tile. Smaller tiles balance the load better, larger tiles
// reduce the number of span pieces crossing a tile boundary.

#define TILE_WIDTH  64

// Maximum number of rendering threads, the main thread included.

#define MAX_THREADS 16

typedef struct
{
    i_drawcmd_t *items;
    int          count;
    int          capacity;
} cmdlist_t;

typedef struct
{
    int     index;      // index into columns or spans
    int     x1;
    int     x2;
    boolean span;       // false = column command
} tileitem_t;

typedef struct
{
    tileitem_t *items;
    int         count;
    int         capacity;
} tile_t;

static tile_t *tiles;
static int     numtiles;
static int     maxtiles;

static cmdlist_t columns;
static cmdlist_t spans;

// Worker pool.

static SDL_Thread   *workers[MAX_THREADS];
static int           numworkers;
static SDL_sem      *wake_sem;
static SDL_sem      *done_sem;
static SDL_atomic_t next_tile;
static boolean       pool_shutdown;

// Per job state, published to the workers before they are woken up.

static i_drawapply_t job_apply;

// Parallel-for job state.

static i_threadsrange_t range_fn;
static void *range_data;
static int range_chunk, range_count, range_tasks;
static SDL_atomic_t next_task;


// -----------------------------------------------------------------------------
// I_ThreadsGrow
//  Makes room for one more item in a growable list.
// -----------------------------------------------------------------------------

static void I_ThreadsGrow (void **items, int *capacity, int count, size_t size)
{
    if (count < *capacity)
        return;

    *capacity = (*capacity == 0) ? 64 : *capacity * 2;
    *items = I_Realloc(*items, (size_t)*capacity * size);

    if (*items == NULL)
        I_Error("I_ThreadsGrow: out of memory");
}


// -----------------------------------------------------------------------------
// I_ThreadsRunTile
// Applies all commands recorded for one tile, in the recorded order.
// -----------------------------------------------------------------------------

static void I_ThreadsRunTile (const int t, const i_drawapply_t apply)
{
    const tile_t *const tile = &tiles[t];

    for (int i = 0; i < tile->count; ++i)
    {
        const tileitem_t *const item = &tile->items[i];
        const i_drawcmd_t *const cmd = item->span ? &spans.items[item->index]
                                                  : &columns.items[item->index];

        apply(cmd, item->x1, item->x2);
    }
}


// -----------------------------------------------------------------------------
// I_ThreadsTakeTiles
// Takes tiles from the shared queue until it is empty.
// -----------------------------------------------------------------------------

static void I_ThreadsTakeTiles (void)
{
    for (;;)
    {
        const int t = SDL_AtomicAdd(&next_tile, 1);

        if (t >= numtiles)
            break;

        I_ThreadsRunTile(t, job_apply);
    }
}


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

        if (range_tasks > 0)
            I_ThreadsTakeRange();
        else
            I_ThreadsTakeTiles();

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
    int threads = SDL_GetCPUCount();

    if (threads < 1)
        threads = 1;

    if (threads > MAX_THREADS)
        threads = MAX_THREADS;

    return threads;
}

int I_ThreadsNumThreads (void)
{
    return I_ThreadsDesiredThreads();
}


// -----------------------------------------------------------------------------
// I_ThreadsBegin
// Starts recording a frame for the given (unscaled) view width.
// -----------------------------------------------------------------------------

void I_ThreadsBegin (const int width)
{
    const int want = (width + TILE_WIDTH - 1) / TILE_WIDTH;

    if (want > maxtiles)
    {
        tile_t *newtiles = realloc(tiles, (size_t)want * sizeof(*newtiles));

        if (newtiles == NULL)
            I_Error("I_ThreadsBegin: out of memory");

        memset(newtiles + maxtiles, 0, (size_t)(want - maxtiles) * sizeof(*newtiles));

        tiles = newtiles;
        maxtiles = want;
    }
    else if (want < numtiles)
    {
        // The view got narrower (screen size or renderer resolution changed),
        // release the tiles that are no longer in use.
        for (int i = want; i < numtiles; ++i)
        {
            free(tiles[i].items);

            tiles[i].items = NULL;
            tiles[i].count = 0;
            tiles[i].capacity = 0;
        }
    }

    numtiles = want;

    columns.count = 0;
    spans.count = 0;

    for (int i = 0; i < numtiles; ++i)
        tiles[i].count = 0;
}


// -----------------------------------------------------------------------------
// I_ThreadsAddColumn
// Records a draw command covering a single screen column.
// -----------------------------------------------------------------------------

void I_ThreadsAddColumn (const i_drawcmd_t *const cmd)
{
    if (numtiles <= 0)
        return;

    const int tile = cmd->x1 / TILE_WIDTH;

    if (tile < 0 || tile >= numtiles)
        return;

    I_ThreadsGrow((void **)&columns.items, &columns.capacity,
                   columns.count, sizeof(*columns.items));

    columns.items[columns.count] = *cmd;
    const int index = columns.count++;

    I_ThreadsGrow((void **)&tiles[tile].items, &tiles[tile].capacity,
                   tiles[tile].count, sizeof(*tiles[tile].items));

    tileitem_t *const item = &tiles[tile].items[tiles[tile].count++];
    item->index = index;
    item->span = false;
    item->x1 = item->x2 = cmd->x1;
}


// -----------------------------------------------------------------------------
// I_ThreadsAddSpan
// Records a draw command covering a horizontal range of screen columns and
// splits it between every tile the range crosses.
// -----------------------------------------------------------------------------

void I_ThreadsAddSpan (const i_drawcmd_t *const cmd)
{
    if (numtiles <= 0)
        return;

    I_ThreadsGrow((void **)&spans.items, &spans.capacity,
                   spans.count, sizeof(*spans.items));

    spans.items[spans.count] = *cmd;
    const int index = spans.count++;

    int t1 = cmd->x1 / TILE_WIDTH;
    int t2 = cmd->x2 / TILE_WIDTH;

    if (t1 < 0)
        t1 = 0;
    if (t2 >= numtiles)
        t2 = numtiles - 1;

    for (int t = t1; t <= t2; ++t)
    {
        const int start = t * TILE_WIDTH;
        const int end = start + TILE_WIDTH - 1;
        const int x1 = (cmd->x1 > start) ? cmd->x1 : start;
        const int x2 = (cmd->x2 < end) ? cmd->x2 : end;

        if (x1 > x2)
            continue;

        I_ThreadsGrow((void **)&tiles[t].items, &tiles[t].capacity,
                       tiles[t].count, sizeof(*tiles[t].items));

        tileitem_t *const item = &tiles[t].items[tiles[t].count++];
        item->index = index;
        item->span = true;
        item->x1 = x1;
        item->x2 = x2;
    }
}


// -----------------------------------------------------------------------------
// I_ThreadsReplay
// Applies everything recorded since I_ThreadsBegin() and clears the queues.
// -----------------------------------------------------------------------------

void I_ThreadsReplay (const i_drawapply_t apply)
{
    if (numtiles <= 0)
        return;

    const int threads = I_ThreadsDesiredThreads();

    if (threads != numworkers + 1)
    {
        I_ThreadsStopWorkers();

        if (threads > 1)
            I_ThreadsStartWorkers(threads);
    }

    job_apply = apply;

    if (numworkers > 0)
    {
        SDL_AtomicSet(&next_tile, 0);

        for (int i = 0; i < numworkers; ++i)
            SDL_SemPost(wake_sem);

        I_ThreadsTakeTiles();

        for (int i = 0; i < numworkers; ++i)
            SDL_SemWait(done_sem);
    }
    else
    {
        for (int t = 0; t < numtiles; ++t)
            I_ThreadsRunTile(t, apply);
    }

    columns.count = 0;
    spans.count = 0;

    for (int i = 0; i < numtiles; ++i)
        tiles[i].count = 0;
}


// -----------------------------------------------------------------------------
// I_ThreadsRunRange
// Runs fn(userdata, start, end) over [0, count) in chunks, on the pool.
// -----------------------------------------------------------------------------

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

    if (numworkers > 0)
    {
        SDL_AtomicSet(&next_task, 0);

        for (int i = 0; i < numworkers; ++i)
            SDL_SemPost(wake_sem);

        I_ThreadsTakeRange();

        for (int i = 0; i < numworkers; ++i)
            SDL_SemWait(done_sem);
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

