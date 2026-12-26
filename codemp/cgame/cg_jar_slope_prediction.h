// SPDX-License-Identifier: GPL-2.0-only
#pragma once

// slopeRecalcTime is local to Pmove. Starting the replay with the last
// prediction's deadline makes older commands wait for a future footstep.
typedef struct {
	unsigned command;
	int time, legs, flip, deadline;
} jarSlopeSample_t;

typedef struct {
	qboolean active;
	int client, spawn, teleport, ackTime, current;
	jarSlopeSample_t samples[CMD_BACKUP];
} jarSlopeHistory_t;

static qboolean CG_JAR_UseSlopeHistory(int gametype, const char *version)
{
	return gametype == GT_FFA && !strcmp(version, JAR_COOP_GAME_VERSION) ? qtrue : qfalse;
}

static void CG_JAR_ClearSlopeHistory(jarSlopeHistory_t *history)
{
	if (history->active)
		memset(history, 0, sizeof(*history));
}

// Restore the prediction made at the server's acknowledged command. The
// command number bounds the lifetime even when a clock or ring slot repeats.
static void CG_JAR_BeginSlopeReplay(jarSlopeHistory_t *history, playerState_t *ps, int client, int current)
{
	const int spawn = ps->persistant[PERS_SPAWN_COUNT];
	const int teleport = ps->eFlags & EF_TELEPORT_BIT;
	ps->slopeRecalcTime = 0;
	if (ps->clientNum != client || ps->pm_type != PM_NORMAL || ps->m_iVehicleNum ||
		ps->persistant[PERS_TEAM] == TEAM_SPECTATOR || (ps->pm_flags & PMF_FOLLOW))
	{
		CG_JAR_ClearSlopeHistory(history);
		return;
	}

	if (history->client != client || history->spawn != spawn || history->teleport != teleport ||
		ps->commandTime < history->ackTime || current < history->current)
		CG_JAR_ClearSlopeHistory(history);

	history->active = qtrue;
	history->client = client;
	history->spawn = spawn;
	history->teleport = teleport;
	history->ackTime = ps->commandTime;
	history->current = current;
	for (unsigned age = 0; age < CMD_BACKUP; ++age)
	{
		const unsigned command = (unsigned)current - age;
		const jarSlopeSample_t *sample = &history->samples[command & CMD_MASK];
		if (sample->command != command || sample->time != ps->commandTime)
			continue;
		if (sample->legs == ps->legsAnim && sample->flip == ps->legsFlip)
			ps->slopeRecalcTime = sample->deadline;
		break;
	}
}

static void CG_JAR_RecordSlope(jarSlopeHistory_t *history, const playerState_t *ps, int command)
{
	jarSlopeSample_t *sample = &history->samples[command & CMD_MASK];
	sample->command = command;
	sample->time = ps->commandTime;
	sample->legs = ps->legsAnim;
	sample->flip = ps->legsFlip;
	sample->deadline = ps->slopeRecalcTime;
}
