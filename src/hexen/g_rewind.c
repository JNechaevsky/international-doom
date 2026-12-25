//
// Copyright(C) 2026-2027 Polina "Aura" N.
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

#include <stdlib.h>
#include <string.h>

#include "h2def.h"
#include "ct_chat.h"
#include "g_rewind.h"
#include "i_system.h"
#include "i_timer.h"
#include "m_random.h"
#include "p_local.h"
#include "p_spec.h"
#include "s_sound.h"

#include "id_vars.h"

// [PN] Owned by g_game.c/p_user.c; shared with rewind keyframes.
extern int inventoryTics;
extern int newtorch;
extern int newtorchdelta;

// [PN] Rewind keeps full snapshots ("quick saves") at real-time intervals.
// Pressing rewind jumps to the previous recorded snapshot; no command replay
// or reverse animation is involved.
typedef struct keyframe_s
{
    byte *data;
    size_t size;

    // [PN] State not covered by the standard savegame stream.
    int leveltime;
    int realleveltime;
    uint64_t timestamp;
    m_rngstate_t rng;

    // [PN] Transient Hexen state not carried by SV_SaveRewind.
    int TimerGame;
    int inventoryTics;
    boolean inventory;
    int inv_ptr;
    int curpos;
    int newtorch;
    int newtorchdelta;
    byte *anim_state;

    // [PN] Player state the SV save stream drops or zeroes.
    int cheatTics[MAXPLAYERS];
    const char *targetsname[MAXPLAYERS];
    int targetsheath[MAXPLAYERS];
    int targetsmaxheath[MAXPLAYERS];
    int targetsheathTics[MAXPLAYERS];
    int graycount[MAXPLAYERS];
    int orngcount[MAXPLAYERS];
    int poisoner_index[MAXPLAYERS];
    int attacker_index[MAXPLAYERS];

    struct keyframe_s *next;
    struct keyframe_s *prev;
} keyframe_t;

static keyframe_t *queue_top;
static keyframe_t *queue_tail;
static int queue_count;
static boolean disable_rewind;
static boolean rewind_restoring;

// [PN] Snapshots are scheduled by the monotonic real (wall-clock) timer.
static uint64_t rewind_next_save_timer;
static boolean rewind_timer_armed;
static int rewind_current_interval;

static boolean RewindQueueIsEmpty(void)
{
    return queue_top == NULL;
}

static void StopActiveSounds(void)
{
    S_StopAllSound();
}

static boolean RewindAllowedGamestate(void)
{
    return gamestate == GS_LEVEL
        || gamestate == GS_INTERMISSION
        || gamestate == GS_FINALE;
}

static int RewindIntervalTics(void)
{
    return TICRATE * BETWEEN(1, 600, rewind_interval);
}

static uint64_t RewindIntervalUS(void)
{
    return (uint64_t)RewindIntervalTics() * 1000000ULL / TICRATE;
}

static int RewindDepth(void)
{
    return BETWEEN(10, 600, rewind_depth);
}

static int RewindTimeout(void)
{
    return BETWEEN(0, 25, rewind_timeout);
}

static void FreeKeyframe(keyframe_t *keyframe)
{
    if (keyframe == NULL)
    {
        return;
    }

    free(keyframe->data);
    free(keyframe->anim_state);
    free(keyframe);
}

static void RemoveTailKeyframe(void)
{
    keyframe_t *oldtail;

    if (queue_tail == NULL)
    {
        return;
    }

    oldtail = queue_tail;
    queue_tail = oldtail->prev;

    if (queue_tail != NULL)
    {
        queue_tail->next = NULL;
    }
    else
    {
        queue_top = NULL;
    }

    FreeKeyframe(oldtail);
    --queue_count;
}

static void PushKeyframe(keyframe_t *keyframe)
{
    while (queue_count >= RewindDepth())
    {
        RemoveTailKeyframe();
    }

    keyframe->next = queue_top;
    keyframe->prev = NULL;

    if (queue_top != NULL)
    {
        queue_top->prev = keyframe;
    }
    else
    {
        queue_tail = keyframe;
    }

    queue_top = keyframe;
    ++queue_count;
}

static keyframe_t *PopKeyframe(void)
{
    keyframe_t *keyframe;

    if (RewindQueueIsEmpty())
    {
        return NULL;
    }

    keyframe = queue_top;
    queue_top = keyframe->next;

    if (queue_top != NULL)
    {
        queue_top->prev = NULL;
    }
    else
    {
        queue_tail = NULL;
    }

    keyframe->next = NULL;
    keyframe->prev = NULL;
    --queue_count;

    return keyframe;
}

// [PN] Pointer fields dropped by the SV reader are archived as one-based
// P_MobjThinker indices and resolved again after unarchiving.
static int RewindMobjToIndex(const mobj_t *target)
{
    int index = 0;

    if (target == NULL)
    {
        return 0;
    }

    for (const thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        if (th->function == P_MobjThinker)
        {
            ++index;
            if ((const mobj_t *)th == target)
            {
                return index;
            }
        }
    }

    return 0;
}

static mobj_t *RewindIndexToMobj(const int index)
{
    int current = 0;

    if (index <= 0)
    {
        return NULL;
    }

    for (thinker_t *th = thinkercap.next; th != &thinkercap; th = th->next)
    {
        if (th->function == P_MobjThinker)
        {
            ++current;
            if (current == index)
            {
                return (mobj_t *)th;
            }
        }
    }

    return NULL;
}

static void CaptureRewindState(keyframe_t *const keyframe)
{
    int i;

    keyframe->leveltime = leveltime;
    keyframe->realleveltime = realleveltime;
    M_SaveRandomState(&keyframe->rng);

    keyframe->TimerGame = TimerGame;
    keyframe->inventoryTics = inventoryTics;
    keyframe->inventory = inventory;
    keyframe->inv_ptr = inv_ptr;
    keyframe->curpos = curpos;
    keyframe->newtorch = newtorch;
    keyframe->newtorchdelta = newtorchdelta;

    for (i = 0; i < MAXPLAYERS; ++i)
    {
        const player_t *const player = &players[i];

        keyframe->cheatTics[i] = player->cheatTics;
        keyframe->targetsname[i] = player->targetsname;
        keyframe->targetsheath[i] = player->targetsheath;
        keyframe->targetsmaxheath[i] = player->targetsmaxheath;
        keyframe->targetsheathTics[i] = player->targetsheathTics;
        keyframe->graycount[i] = player->graycount;
        keyframe->orngcount[i] = player->orngcount;
        keyframe->poisoner_index[i] = RewindMobjToIndex(player->poisoner);
        keyframe->attacker_index[i] = RewindMobjToIndex(player->attacker);
    }

    const size_t anim_state_size = (size_t)P_GetAnimStateSize();

    if (anim_state_size > 0)
    {
        keyframe->anim_state = malloc(anim_state_size);
        if (keyframe->anim_state != NULL)
        {
            P_SaveAnimState(keyframe->anim_state);
        }
    }
}

static void RestoreRewindState(const keyframe_t *const keyframe)
{
    int i;

    leveltime = keyframe->leveltime;
    realleveltime = keyframe->realleveltime;
    M_RestoreRandomState(&keyframe->rng);

    TimerGame = keyframe->TimerGame;
    inventoryTics = keyframe->inventoryTics;
    inventory = keyframe->inventory;
    inv_ptr = keyframe->inv_ptr;
    curpos = keyframe->curpos;
    newtorch = keyframe->newtorch;
    newtorchdelta = keyframe->newtorchdelta;

    for (i = 0; i < MAXPLAYERS; ++i)
    {
        player_t *const player = &players[i];

        player->cheatTics = keyframe->cheatTics[i];
        player->targetsname = keyframe->targetsname[i];
        player->targetsheath = keyframe->targetsheath[i];
        player->targetsmaxheath = keyframe->targetsmaxheath[i];
        player->targetsheathTics = keyframe->targetsheathTics[i];
        player->graycount = keyframe->graycount[i];
        player->orngcount = keyframe->orngcount[i];
        player->poisoner = RewindIndexToMobj(keyframe->poisoner_index[i]);
        player->attacker = RewindIndexToMobj(keyframe->attacker_index[i]);
    }

    P_RestoreAnimState(keyframe->anim_state);
}

static keyframe_t *SaveFullKeyframe(const uint64_t timestamp)
{
    keyframe_t *const keyframe = calloc(1, sizeof(*keyframe));

    if (keyframe == NULL)
    {
        return NULL;
    }

    if (!SV_SaveRewind(&keyframe->data, &keyframe->size))
    {
        FreeKeyframe(keyframe);
        return NULL;
    }

    CaptureRewindState(keyframe);

    if (keyframe->anim_state == NULL)
    {
        // [PN] Animation/lightning state is required for an exact snapshot.
        FreeKeyframe(keyframe);
        return NULL;
    }

    keyframe->timestamp = timestamp;

    return keyframe;
}

static boolean LoadFullKeyframe(const keyframe_t *keyframe)
{
    const boolean old_rewind_restoring = rewind_restoring;
    boolean result;

    StopActiveSounds();

    rewind_restoring = true;
    result = SV_LoadRewind(keyframe->data, keyframe->size);

    if (!result)
    {
        rewind_restoring = old_rewind_restoring;
        return false;
    }

    // [PN] Ensure no stale one-shot SFX channels survive restore.
    StopActiveSounds();
    RestoreRewindState(keyframe);
    rewind_restoring = old_rewind_restoring;

    return true;
}

static void FreeKeyframeQueue(void)
{
    keyframe_t *current = queue_top;

    while (current != NULL)
    {
        keyframe_t *next = current->next;

        FreeKeyframe(current);
        current = next;
    }

    queue_top = NULL;
    queue_tail = NULL;
    queue_count = 0;
}

void G_Rewind(void)
{
    if (!rewind_enable || netgame || demoplayback || demorecording || !RewindAllowedGamestate())
    {
        CT_SetMessage(&players[consoleplayer], "REWIND NOT AVAILABLE", true, NULL);
        return;
    }

    gameaction = ga_rewind;
}

void G_SaveAutoKeyframe(void)
{
    const int interval_tics = RewindIntervalTics();
    const int timeout_ms = RewindTimeout();
    keyframe_t *keyframe = NULL;
    const uint64_t start_time = I_GetTimeUS();
    const uint64_t now = I_GetTimeUS();

    if (!rewind_enable || disable_rewind || gamestate != GS_LEVEL
     || netgame || demoplayback || demorecording || MenuActive || askforquit
     || paused || crl_freeze || rewind_restoring)
    {
        return;
    }

    if (interval_tics != rewind_current_interval)
    {
        rewind_current_interval = interval_tics;

        if (!RewindQueueIsEmpty())
        {
            // [PN] Wall-clock timestamps stay valid across interval changes;
            // keep history and only reschedule the next snapshot.
            rewind_timer_armed = true;
            rewind_next_save_timer = now + RewindIntervalUS();
        }
        else
        {
            rewind_timer_armed = false;
        }
    }

    if (rewind_timer_armed && now < rewind_next_save_timer)
    {
        return;
    }

    keyframe = SaveFullKeyframe(now);

    if (keyframe == NULL)
    {
        disable_rewind = true;
        CT_SetMessage(&players[consoleplayer], "REWIND DISABLED", true, NULL);
        return;
    }

    rewind_timer_armed = true;
    rewind_next_save_timer = now + RewindIntervalUS();

    PushKeyframe(keyframe);

    // [PN] Guard against excessive periodic FULL snapshot cost.
    if (timeout_ms > 0)
    {
        const uint64_t elapsed_us = I_GetTimeUS() - start_time;

        if (elapsed_us > (uint64_t)timeout_ms * 1000)
        {
            disable_rewind = true;
            CT_SetMessage(&players[consoleplayer], "SLOW KEY FRAMING: REWIND DISABLED", true, NULL);
        }
    }
}

void G_LoadAutoKeyframe(void)
{
    keyframe_t *target = NULL;
    uint64_t target_time;
    uint64_t now;

    gameaction = ga_nothing;
    now = I_GetTimeUS();

    // [PN] Find the previous recorded snapshot (strictly older than the
    // current real timer, so a snapshot saved at the current tic is not reloaded).
    for (keyframe_t *it = queue_top; it != NULL; it = it->next)
    {
        if (it->timestamp < now)
        {
            target = it;
            break;
        }
    }

    if (target == NULL)
    {
        CT_SetMessage(&players[consoleplayer], "NO REWIND KEY FRAMES", true, NULL);
        return;
    }

    target_time = target->timestamp;

    if (!LoadFullKeyframe(target))
    {
        CT_SetMessage(&players[consoleplayer], "NO REWIND KEY FRAMES", true, NULL);
        return;
    }

    // [PN] Consume the restored snapshot and discard all newer snapshots
    // from the abandoned timeline. The next press jumps further back.
    while (queue_top != NULL && queue_top->timestamp >= target_time)
    {
        keyframe_t *out = PopKeyframe();

        FreeKeyframe(out);
    }

    // [PN] Recording resumes after a full interval measured from now. An
    // immediate replacement snapshot would only allow meaningless tiny rewinds.
    rewind_timer_armed = true;
    rewind_next_save_timer = I_GetTimeUS() + RewindIntervalUS();

    StopActiveSounds();
    CT_SetMessage(&players[consoleplayer], "RESTORED KEY FRAME", true, NULL);
}

void G_ResetRewind(boolean force)
{
    disable_rewind = false;

    if (force && !rewind_restoring)
    {
        FreeKeyframeQueue();
        rewind_timer_armed = false;
        rewind_current_interval = 0;
    }
    else if (!force && !rewind_restoring)
    {
        // [PN] A level load starts a new autosave schedule but keeps the
        // existing snapshots, so rewinding can cross level boundaries.
        rewind_current_interval = RewindIntervalTics();

        if (RewindQueueIsEmpty())
        {
            // [PN] No history yet: let the next G_SaveAutoKeyframe record a
            // base snapshot immediately.
            rewind_timer_armed = false;
        }
        else
        {
            rewind_timer_armed = true;
            rewind_next_save_timer = I_GetTimeUS() + RewindIntervalUS();
        }
    }
}

boolean G_RewindIsRestoring(void)
{
    return rewind_restoring;
}
