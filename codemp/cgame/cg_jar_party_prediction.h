// SPDX-License-Identifier: GPL-2.0-only
#pragma once

// Client slots precede all non-player entities in a snapshot. Keep the
// movement hull and trajectory from the same frame as the local Pmove base.
typedef struct {
	const entityState_t *bodies[MAX_CLIENTS];
	qboolean rider[MAX_CLIENTS];
	vec3_t start;
	int commandTime;
	int count;
} jarPartyTrace_t;

static inline qboolean CG_JAR_BeginPartyTrace(jarPartyTrace_t *party, const snapshot_t *snap, int client)
{
	const playerState_t *ps = &snap->ps;
	memset(party, 0, sizeof(*party));
	if (ps->clientNum != client || ps->pm_type != PM_NORMAL || ps->m_iVehicleNum ||
		ps->persistant[PERS_TEAM] == TEAM_SPECTATOR || (ps->pm_flags & PMF_FOLLOW))
		return qfalse;

	party->commandTime = ps->commandTime;
	VectorCopy(ps->origin, party->start);
	for (int i = 0; i < snap->numEntities; ++i)
	{
		const entityState_t *ent = &snap->entities[i];
		if (ent->number >= MAX_CLIENTS)
			break;
		if (ent->m_iVehicleNum)
			party->rider[ent->number] = qtrue;
		else if (ent->number != client && ent->eType == ET_PLAYER && ent->solid &&
			ent->solid != SOLID_BMODEL)
			party->bodies[party->count++] = ent;
	}
	return qtrue;
}

// Fixed movement can split a command. Use one starting hull throughout
// each substep, including the alternate stair and slide traces.
static inline void CG_JAR_PartyStep(jarPartyTrace_t *party, int time, const vec3_t origin)
{
	if (party->commandTime != time)
	{
		party->commandTime = time;
		VectorCopy(origin, party->start);
	}
}

// A following or crossing player must not project into our starting hull.
// Even flush contact can leave the ground probe entirely inside a body.
static inline qboolean CG_JAR_PartyClear(const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t other, const vec3_t low, const vec3_t high)
{
	for (int axis = 0; axis < 3; ++axis)
	{
		if (start[axis] + maxs[axis] < other[axis] + low[axis] ||
			start[axis] + mins[axis] > other[axis] + high[axis])
			return qtrue;
	}
	return qfalse;
}
