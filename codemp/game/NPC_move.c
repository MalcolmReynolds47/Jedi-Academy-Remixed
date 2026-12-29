/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

//
// NPC_move.cpp
//
#include "b_local.h"
#include "g_jar_navigation.h"
#include "g_jar_campaign_actors.h"
#include "g_jar_scenes.h"
#include "g_jar_sandbox.h"
#include "g_nav.h"
#include "anims.h"

void G_Cylinder( vec3_t start, vec3_t end, float radius, vec3_t color );

qboolean G_BoundsOverlap(const vec3_t mins1, const vec3_t maxs1, const vec3_t mins2, const vec3_t maxs2);
int NAV_Steer( gentity_t *self, vec3_t dir, float distance );
extern int GetTime ( int lastTime );

navInfo_t	frameNavInfo;
extern qboolean FlyingCreature( gentity_t *ent );

extern qboolean PM_InKnockDown( playerState_t *ps );

/*
-------------------------
NPC_ClearPathToGoal
-------------------------
*/

qboolean NPC_ClearPathToGoal( vec3_t dir, gentity_t *goal )
{
	trace_t	trace;
	float radius, dist, tFrac;

	//FIXME: What does do about area portals?  THIS IS BROKEN
	//if ( trap->inPVS( NPC->r.currentOrigin, goal->r.currentOrigin ) == qfalse )
	//	return qfalse;

	//Look ahead and see if we're clear to move to our goal position
	if ( NAV_CheckAhead( NPCS.NPC, goal->r.currentOrigin, &trace, ( NPCS.NPC->clipmask & ~CONTENTS_BODY )|CONTENTS_BOTCLIP ) )
	{
		//VectorSubtract( goal->r.currentOrigin, NPC->r.currentOrigin, dir );
		return qtrue;
	}

	if (!FlyingCreature(NPCS.NPC))
	{
		//See if we're too far above
		if ( fabs( NPCS.NPC->r.currentOrigin[2] - goal->r.currentOrigin[2] ) > 48 )
			return qfalse;
	}

	//This is a work around
	radius = ( NPCS.NPC->r.maxs[0] > NPCS.NPC->r.maxs[1] ) ? NPCS.NPC->r.maxs[0] : NPCS.NPC->r.maxs[1];
	dist = Distance( NPCS.NPC->r.currentOrigin, goal->r.currentOrigin );
	tFrac = 1.0f - ( radius / dist );

	if ( trace.fraction >= tFrac )
		return qtrue;

	//See if we're looking for a navgoal
	if ( goal->flags & FL_NAVGOAL )
	{
		//Okay, didn't get all the way there, let's see if we got close enough:
		if ( NAV_HitNavGoal( trace.endpos, NPCS.NPC->r.mins, NPCS.NPC->r.maxs, goal->r.currentOrigin, NPCS.NPCInfo->goalRadius, FlyingCreature( NPCS.NPC ) ) )
		{
			//VectorSubtract(goal->r.currentOrigin, NPC->r.currentOrigin, dir);
			return qtrue;
		}
	}

	return qfalse;
}

/*
-------------------------
NPC_CheckCombatMove
-------------------------
*/

static QINLINE qboolean NPC_CheckCombatMove( void )
{
	//return NPCInfo->combatMove;
	if ( ( NPCS.NPCInfo->goalEntity && NPCS.NPC->enemy && NPCS.NPCInfo->goalEntity == NPCS.NPC->enemy ) || ( NPCS.NPCInfo->combatMove ) )
	{
		return qtrue;
	}

	if ( NPCS.NPCInfo->goalEntity && NPCS.NPCInfo->watchTarget )
	{
		if ( NPCS.NPCInfo->goalEntity != NPCS.NPCInfo->watchTarget )
		{
			return qtrue;
		}
	}

	return qfalse;
}

/*
-------------------------
NPC_LadderMove
-------------------------
*/

static void NPC_LadderMove( vec3_t dir )
{
	//FIXME: this doesn't guarantee we're facing ladder
	//ALSO: Need to be able to get off at top
	//ALSO: Need to play an anim
	//ALSO: Need transitionary anims?

	if ( ( dir[2] > 0 ) || ( dir[2] < 0 && NPCS.NPC->client->ps.groundEntityNum == ENTITYNUM_NONE ) )
	{
		//Set our movement direction
		NPCS.ucmd.upmove = (dir[2] > 0) ? 127 : -127;

		//Don't move around on XY
		NPCS.ucmd.forwardmove = NPCS.ucmd.rightmove = 0;
	}
}

/*
-------------------------
NPC_GetMoveInformation
-------------------------
*/

static QINLINE qboolean NPC_GetMoveInformation( vec3_t dir, float *distance )
{
	//NOTENOTE: Use path stacks!

	//Make sure we have somewhere to go
	if ( NPCS.NPCInfo->goalEntity == NULL )
		return qfalse;

	//Get our move info
	VectorSubtract( NPCS.NPCInfo->goalEntity->r.currentOrigin, NPCS.NPC->r.currentOrigin, dir );
	*distance = VectorNormalize( dir );

	VectorCopy( NPCS.NPCInfo->goalEntity->r.currentOrigin, NPCS.NPCInfo->blockedDest );

	return qtrue;
}

/*
-------------------------
NAV_GetLastMove
-------------------------
*/

void NAV_GetLastMove( navInfo_t *info )
{
	*info = frameNavInfo;
}

/*
-------------------------
NPC_GetMoveDirection
-------------------------
*/

qboolean NPC_GetMoveDirection( vec3_t out, float *distance )
{
	vec3_t		angles;

	//Clear the struct
	memset( &frameNavInfo, 0, sizeof( frameNavInfo ) );

	//Get our movement, if any
	if ( NPC_GetMoveInformation( frameNavInfo.direction, &frameNavInfo.distance ) == qfalse )
		return qfalse;

	//Setup the return value
	*distance = frameNavInfo.distance;

	//For starters
	VectorCopy( frameNavInfo.direction, frameNavInfo.pathDirection );

	//If on a ladder, move appropriately
	if ( NPCS.NPC->watertype & CONTENTS_LADDER )
	{
		NPC_LadderMove( frameNavInfo.direction );
		return qtrue;
	}

	//Attempt a straight move to goal
	if ( NPC_ClearPathToGoal( frameNavInfo.direction, NPCS.NPCInfo->goalEntity ) == qfalse )
	{
		//See if we're just stuck
		if ( NAV_MoveToGoal( NPCS.NPC, &frameNavInfo ) == WAYPOINT_NONE )
		{
			//Can't reach goal, just face
			vectoangles( frameNavInfo.direction, angles );
			NPCS.NPCInfo->desiredYaw	= AngleNormalize360( angles[YAW] );
			VectorCopy( frameNavInfo.direction, out );
			*distance = frameNavInfo.distance;
			return qfalse;
		}

		frameNavInfo.flags |= NIF_MACRO_NAV;
	}

	//Avoid any collisions on the way
	if ( NAV_AvoidCollision( NPCS.NPC, NPCS.NPCInfo->goalEntity, &frameNavInfo ) == qfalse )
	{
		//FIXME: Emit a warning, this is a worst case scenario
		//FIXME: if we have a clear path to our goal (exluding bodies), but then this
		//			check (against bodies only) fails, shouldn't we fall back
		//			to macro navigation?  Like so:
		if ( !(frameNavInfo.flags&NIF_MACRO_NAV) )
		{//we had a clear path to goal and didn't try macro nav, but can't avoid collision so try macro nav here
			//See if we're just stuck
			if ( NAV_MoveToGoal( NPCS.NPC, &frameNavInfo ) == WAYPOINT_NONE )
			{
				//Can't reach goal, just face
				vectoangles( frameNavInfo.direction, angles );
				NPCS.NPCInfo->desiredYaw	= AngleNormalize360( angles[YAW] );
				VectorCopy( frameNavInfo.direction, out );
				*distance = frameNavInfo.distance;
				return qfalse;
			}

			frameNavInfo.flags |= NIF_MACRO_NAV;
		}
	}

	//Setup the return values
	VectorCopy( frameNavInfo.direction, out );
	*distance = frameNavInfo.distance;

	return qtrue;
}

/*
-------------------------
NPC_GetMoveDirectionAltRoute
-------------------------
*/
extern int	NAVNEW_MoveToGoal( gentity_t *self, navInfo_t *info );
extern qboolean NAVNEW_AvoidCollision( gentity_t *self, gentity_t *goal, navInfo_t *info, qboolean setBlockedInfo, int blockedMovesLimit );
// The water-room switch is in a flat recess. Two players standing on
// its approach trigger leave space on the sides, but local avoidance
// can pin Kyle in a corner. Check the full route before taking a side.
static qboolean NPC_BastClear(gentity_t *actor, const vec3_t a, const vec3_t b)
{
	trace_t tr;
	trap->Trace(&tr, a, actor->r.mins, actor->r.maxs, b, actor->s.number,
		actor->clipmask | CONTENTS_BODY | CONTENTS_BOTCLIP, qfalse, 0, 0);
	return !tr.startsolid && !tr.allsolid && tr.fraction == 1.0f;
}

static qboolean NPC_BastTurn(vec3_t out)
{
	gentity_t *actor = NPCS.NPC, *goal = NPCS.NPCInfo->goalEntity;
	const float *p = actor->r.currentOrigin;
	vec3_t end, bend, entry;
	if (!goal || goal != NPCS.NPCInfo->tempGoal || !(goal->flags & FL_NAVGOAL) ||
		NPCS.NPCInfo->behaviorState != BS_CINEMATIC || !VALIDSTRING(actor->targetname) ||
		Q_stricmp(level.mapname, "maps/vjun2.bsp") || !JAR_CampaignActor(actor) ||
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV))
		return qfalse;

	const qboolean shaft = !Q_stricmp(actor->targetname, "npc_tempKyle");
	if ((!shaft && Q_stricmp(actor->targetname, "npc_fight1Kyle")) ||
		!TAG_GetOrigin2(NULL, shaft ? "kyleAirJumpNav1" : "kyleDoorNav1", end) ||
		!VectorCompare(end, goal->r.currentOrigin) || fabsf(p[2] - end[2]) > 14)
		return qfalse;
	if (shaft) {
		// Players can stand against both walls while leaving the
		// middle of the straight air-shaft approach open.
		if (p[0] < end[0] || p[0] > end[0] + 500 || fabsf(p[1]-end[1]) > 56) return qfalse;
	} else if (p[1] < end[1] || DistanceSquared(p, end) > 240*240) {
		return qfalse;
	}

	end[2] = p[2];
	if (NPC_BastClear(actor, p, end)) {
		VectorSubtract(end, p, out);
		return VectorNormalize(out) > 3;
	}
	if (shaft) {
		VectorSet(bend, p[0], end[1], p[2]);
		if (!NPC_BastClear(actor, p, bend) || !NPC_BastClear(actor, bend, end)) return qfalse;
		VectorSubtract(bend, p, out);
		return VectorNormalize(out) > 3;
	}
	const float side = p[0] < end[0] ? -60.0f : 60.0f;
	const float lanes[3] = { 0, side, -side };
	for (int i = 0; i < 3; ++i) {
		VectorSet(bend, end[0] + lanes[i], end[1] + 32, end[2]);
		if (!NPC_BastClear(actor, bend, end)) continue;
		if (NPC_BastClear(actor, p, bend)) {
			VectorSubtract(bend, p, out);
		} else {
			VectorSet(entry, bend[0], end[1] + 152, end[2]);
			if (!NPC_BastClear(actor, entry, bend)) continue;
			if (!NPC_BastClear(actor, p, entry)) {
				vec3_t back = { p[0], entry[1], p[2] };
				if (p[1] >= entry[1] || !NPC_BastClear(actor, p, back) ||
					!NPC_BastClear(actor, back, entry)) continue;
				VectorCopy(back, entry);
			}
			VectorSubtract(entry, p, out);
		}
		if (VectorNormalize(out) > 3) return qtrue;
	}
	return qfalse;
}

// Rancor's exit route turns around a tight corner and crosses
// a narrow landing with a deep open shaft. A direct grid shortcut can
// strand a prisoner at the bend or carry them off that landing.
// Steer normally at floor level and leave the actual ICARUS goal intact.
static qboolean NPC_RancorEscapeTurn(vec3_t out)
{
	gentity_t *actor = NPCS.NPC, *goal = NPCS.NPCInfo->goalEntity;
	const char *name = actor->targetname;
	const float *p = actor->r.currentOrigin;
	vec3_t end;
	float x, y;
	if (!goal || goal != NPCS.NPCInfo->tempGoal || !(goal->flags & FL_NAVGOAL) ||
		!VALIDSTRING(name) || Q_stricmpn(name, "jail", 4) ||
		name[4] < '1' || name[4] > '4' || Q_stricmpn(name + 5, "_cell", 5) ||
		name[10] < '1' || name[10] > '4' || Q_stricmp(name + 11, "_prisoner1") ||
		Q_stricmp(level.mapname, "maps/t2_rancor.bsp") || !JAR_CampaignActor(actor) ||
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV) ||
		!TAG_GetOrigin2(NULL, "escape_nav3", end) || !VectorCompare(goal->r.currentOrigin, end))
		return qfalse;

	// The center of the Rancor platform has no static ground below
	// it for the navigation grid. Walk to the nearer open end.
	const int ground = actor->client->ps.groundEntityNum;
	if (ground >= MAX_CLIENTS && ground < level.num_entities &&
		g_entities[ground].inuse && VALIDSTRING(g_entities[ground].targetname) &&
		!Q_stricmp(g_entities[ground].targetname, "rancor_prelift")) {
		x = p[0];
		y = p[1] + (p[1] < g_entities[ground].r.currentOrigin[1] ? -64 : 64);
	} else if (p[0] > -460 && p[0] < -334 && p[1] > 3224 && p[1] < 3360 && fabsf(p[2] - 1608) < 26) {
		x = -294;
		y = 3296;
	} else if (p[0] > -408 && p[0] < -248 && p[1] > 2576 && p[1] < 2936 &&
		p[2] > 1598 && p[2] < 1716) {
		// Keep climbing the ramp instead of orbiting its first step.
		x = -328;
		y = 2528;
	} else if (p[0] > -1250 && p[0] < -1048 && p[1] > 2800 && p[1] < 3152 && fabsf(p[2] - 1512) < 26) {
		// Line up with the nearer walkway, then cross the landing.
		x = fabsf(p[1] - 2976) < 94 ? -1196 : -1028;
		y = p[1] < 2976 ? 2856 : 3096;
	} else return qfalse;
	VectorSet(out, x - p[0], y - p[1], 0.0f);
	return VectorNormalize(out) > 0;
}

// A pair walking in file can fit inside the full 128-unit avoidance
// trace. On a scripted approach let the trailing performer keep walking
// while there is room for the next step. At a bend follow the partner
// around the obstacle, never through a wall or into a stationary actor.
static qboolean NPC_ScenePace(gentity_t *actor, vec3_t out)
{
	if (frameNavInfo.distance < 64)
		return qfalse;
	trace_t tr;
	vec3_t ahead, mins, travel;
	VectorCopy(actor->r.mins, mins);
	mins[2] += STEPSIZE;
	VectorMA(actor->r.currentOrigin, fminf(frameNavInfo.distance, MAX_COLL_AVOID_DIST),
		frameNavInfo.direction, ahead);
	trap->Trace(&tr, actor->r.currentOrigin, mins, actor->r.maxs, ahead, actor->s.number,
		CONTENTS_BODY, qfalse, 0, 0);
	if (tr.startsolid || tr.entityNum >= ENTITYNUM_WORLD)
		return qfalse;
	gentity_t *next = &g_entities[tr.entityNum];
	if (!next->NPC || !(next->NPC->scriptFlags & SCF_WALKING) || !next->NPC->goalEntity ||
		!JAR_CampaignActor(next) || next->NPC->goalEntity != next->NPC->tempGoal)
		return qfalse;
	VectorSubtract(next->NPC->goalEntity->r.currentOrigin, next->r.currentOrigin, travel);
	VectorNormalize(travel);
	if (DotProduct(travel, frameNavInfo.direction) < 0.75f)
		return qfalse;
	VectorMA(actor->r.currentOrigin, 18, frameNavInfo.direction, ahead);
	trap->Trace(&tr, actor->r.currentOrigin, mins, actor->r.maxs, ahead, actor->s.number,
		actor->clipmask | CONTENTS_BOTCLIP, qfalse, 0, 0);
	if (tr.startsolid)
		return qfalse;
	if (tr.fraction == 1) {
		VectorCopy(frameNavInfo.direction, out);
		return qtrue;
	}
	VectorSubtract(next->r.currentOrigin, actor->r.currentOrigin, travel);
	travel[2] = 0;
	if (VectorNormalize(travel) < 52 || DotProduct(travel, frameNavInfo.direction) < 0.5f)
		return qfalse;
	VectorMA(actor->r.currentOrigin, 28, travel, ahead);
	trap->Trace(&tr, actor->r.currentOrigin, mins, actor->r.maxs, ahead, actor->s.number,
		actor->clipmask | CONTENTS_BOTCLIP, qfalse, 0, 0);
	if (tr.startsolid || tr.fraction < 1)
		return qfalse;
	VectorCopy(travel, out);
	return qtrue;
}

// Follow linked running marks even when a visible destination would
// otherwise cut across the set. Let ordinary navigation handle blockers.
static qboolean NPC_SceneRun(vec3_t out)
{
	gentity_t *actor = NPCS.NPC;
	gentity_t *goal = NPCS.NPCInfo->goalEntity;
	vec3_t point, mins;
	trace_t tr;
	if (!goal || goal != NPCS.NPCInfo->tempGoal || !(NPCS.NPCInfo->scriptFlags & SCF_RUNNING) ||
		!actor->client || actor->localAnimIndex > 1 || !JAR_SceneActive() || !JAR_CampaignActor(actor) ||
		actor->client->ps.groundEntityNum == ENTITYNUM_NONE || actor->client->ps.m_iVehicleNum ||
		actor->NPC->controlledTime > level.time || JAR_MP_ActorControlled(actor) ||
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV) ||
		!TAG_RunWaypoint(actor->r.currentOrigin, goal->r.currentOrigin, point) ||
		fabsf(point[2] - actor->r.currentOrigin[2]) > STEPSIZE)
		return qfalse;
	VectorCopy(actor->r.mins, mins);
	mins[2] += STEPSIZE;
	trap->Trace(&tr, actor->r.currentOrigin, mins, actor->r.maxs, point, actor->s.number,
		actor->clipmask | CONTENTS_BOTCLIP, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid)
		return qfalse;
	if (tr.fraction < 1) {
		// A rising door may still intersect the far end of the trace.
		// Keep approaching while it opens. PMove checks the actual gap
		// at every step, including when the door stops or reverses.
		if (tr.entityNum >= ENTITYNUM_WORLD)
			return qfalse;
		const gentity_t *door = &g_entities[tr.entityNum];
		if (door->s.eType != ET_MOVER || door->moverState != MOVER_1TO2 ||
			door->s.pos.trDelta[2] <= 0 || !VALIDSTRING(door->classname) ||
			Q_stricmp(door->classname, "func_door"))
			return qfalse;
	}
	VectorSubtract(point, actor->r.currentOrigin, out);
	out[2] = 0;
	return VectorNormalize(out) > 0 ? qtrue : qfalse;
}

// STEER::SafeToGoTo uses the waypoint path for long scripted walks,
// even if the destination happens to be visible from the first mark.
// Retain the next node until the actor is near it. Reselecting the
// nearest node every think cuts across the middle of wide turns.
static qboolean NPC_SceneWaypoint(vec3_t out)
{
	typedef struct {
		unsigned int epoch;
		int id, task, until;
		vec3_t goal, point;
	} leg_t;
	static leg_t legs[64];
	gentity_t *actor = NPCS.NPC;
	gentity_t *goal = NPCS.NPCInfo->goalEntity;
	if (!goal || goal != NPCS.NPCInfo->tempGoal || !(NPCS.NPCInfo->scriptFlags & SCF_WALKING) ||
		(NPCS.NPCInfo->scriptFlags & SCF_RUNNING) || !actor->client || actor->localAnimIndex > 1 ||
		!JAR_SceneActive() || !JAR_CampaignActor(actor) || !trap->Nav_GetNumNodes() ||
		actor->client->ps.groundEntityNum == ENTITYNUM_NONE || actor->client->ps.m_iVehicleNum ||
		actor->NPC->controlledTime > level.time || JAR_MP_ActorControlled(actor) ||
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV))
		return qfalse;

	leg_t *leg = &legs[actor->s.number % ARRAY_LEN(legs)];
	const unsigned int epoch = JAR_MP_EntityEpoch(actor->s.number);
	if (leg->id != actor->s.number || leg->epoch != epoch || leg->task != actor->taskID[TID_MOVE_NAV] ||
		!VectorCompare(goal->r.currentOrigin, leg->goal) ||
		leg->until <= level.time || leg->until > level.time + 6500 ||
		DistanceSquared(actor->r.currentOrigin, leg->point) <= 48*48)
	{
		if (frameNavInfo.distance < 500)
			return NPC_ScenePace(actor, out);
		navInfo_t route = frameNavInfo;
		const int node = NAVNEW_MoveToGoal(actor, &route);
		if (node == WAYPOINT_NONE)
			return qfalse;
		vec3_t point;
		trap->Nav_GetNodePosition(node, point);
		if (DistanceSquared(point, actor->r.currentOrigin) <= 48*48 ||
			fabsf(point[2] - actor->r.currentOrigin[2]) > STEPSIZE)
			return qfalse;
		VectorCopy(point, leg->point);
		VectorCopy(goal->r.currentOrigin, leg->goal);
		leg->epoch = epoch;
		leg->id = actor->s.number;
		leg->task = actor->taskID[TID_MOVE_NAV];
		leg->until = level.time + 6500;
	}

	// Check the set here. A partner already on the path does not
	// invalidate it. The movement step still collides with other actors.
	trace_t tr;
	trap->Trace(&tr, actor->r.currentOrigin, actor->r.mins, actor->r.maxs, leg->point,
		actor->s.number, actor->clipmask & ~CONTENTS_BODY, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || tr.fraction < 1.0f)
		return qfalse;
	VectorSubtract(leg->point, actor->r.currentOrigin, out);
	out[2] = 0;
	return VectorNormalize(out) > 0 ? qtrue : qfalse;
}

qboolean NPC_GetMoveDirectionAltRoute( vec3_t out, float *distance, qboolean tryStraight )
{
	vec3_t		angles;

	NPCS.NPCInfo->aiFlags &= ~NPCAI_BLOCKED;

	//Clear the struct
	memset( &frameNavInfo, 0, sizeof( frameNavInfo ) );

	//Get our movement, if any
	if ( NPC_GetMoveInformation( frameNavInfo.direction, &frameNavInfo.distance ) == qfalse )
		return qfalse;

	//Setup the return value
	*distance = frameNavInfo.distance;

	//For starters
	VectorCopy( frameNavInfo.direction, frameNavInfo.pathDirection );

	//If on a ladder, move appropriately
	if ( NPCS.NPC->watertype & CONTENTS_LADDER )
	{
		NPC_LadderMove( frameNavInfo.direction );
		return qtrue;
	}

	if (NPC_RancorEscapeTurn(out) || NPC_BastTurn(out)) {
		// Strafe during the turn so forward momentum cannot carry
		// a trailing prisoner past the edge while the body rotates.
		vectoangles(out, angles);
		NPCS.NPCInfo->desiredYaw = AngleNormalize360(angles[YAW]);
		NPCS.NPCInfo->combatMove = qtrue;
		return qtrue;
	}

	if (tryStraight && NPC_SceneRun(out)) {
		// STEER projects the travel vector onto the current facing.
		// The script can then turn the actor independently of the run.
		NPCS.NPCInfo->desiredYaw = AngleNormalize360(vectoyaw(out));
		NPCS.NPCInfo->desiredPitch = 0;
		NPCS.NPCInfo->combatMove = qtrue;
		return qtrue;
	}
	if (tryStraight && NPC_SceneWaypoint(out))
		return qtrue;

	//Attempt a straight move to goal
	if ( !tryStraight || NPC_ClearPathToGoal( frameNavInfo.direction, NPCS.NPCInfo->goalEntity ) == qfalse )
	{//blocked
		//Can't get straight to goal, use macro nav
		if ( NAVNEW_MoveToGoal( NPCS.NPC, &frameNavInfo ) == WAYPOINT_NONE )
		{
			//Can't reach goal, just face
			vectoangles( frameNavInfo.direction, angles );
			NPCS.NPCInfo->desiredYaw	= AngleNormalize360( angles[YAW] );
			VectorCopy( frameNavInfo.direction, out );
			*distance = frameNavInfo.distance;
			return qfalse;
		}
		//else we are on our way
		frameNavInfo.flags |= NIF_MACRO_NAV;
	}
	else
	{//we have no architectural problems, see if there are ents inthe way and try to go around them
		//not blocked
		if ( d_altRoutes.integer )
		{//try macro nav
			navInfo_t	tempInfo;
			memcpy( &tempInfo, &frameNavInfo, sizeof( tempInfo ) );
			if ( NAVNEW_AvoidCollision( NPCS.NPC, NPCS.NPCInfo->goalEntity, &tempInfo, qtrue, 5 ) == qfalse )
			{//revert to macro nav
				//Can't get straight to goal, dump tempInfo and use macro nav
				if ( NAVNEW_MoveToGoal( NPCS.NPC, &frameNavInfo ) == WAYPOINT_NONE )
				{
					//Can't reach goal, just face
					vectoangles( frameNavInfo.direction, angles );
					NPCS.NPCInfo->desiredYaw	= AngleNormalize360( angles[YAW] );
					VectorCopy( frameNavInfo.direction, out );
					*distance = frameNavInfo.distance;
					return qfalse;
				}
				//else we are on our way
				frameNavInfo.flags |= NIF_MACRO_NAV;
			}
			else
			{//otherwise, either clear or can avoid
				memcpy( &frameNavInfo, &tempInfo, sizeof( frameNavInfo ) );
			}
		}
		else
		{//OR: just give up
			if ( NAVNEW_AvoidCollision( NPCS.NPC, NPCS.NPCInfo->goalEntity, &frameNavInfo, qtrue, 30 ) == qfalse )
			{//give up
				return qfalse;
			}
		}
	}

	//Setup the return values
	VectorCopy( frameNavInfo.direction, out );
	*distance = frameNavInfo.distance;

	return qtrue;
}

void G_UcmdMoveForDir( gentity_t *self, usercmd_t *cmd, vec3_t dir )
{
	vec3_t	forward, right;
	float	fDot, rDot;

	AngleVectors( self->r.currentAngles, forward, right, NULL );

	dir[2] = 0;
	VectorNormalize( dir );
	//NPCs cheat and store this directly because converting movement into a ucmd loses precision
	VectorCopy( dir, self->client->ps.moveDir );

	fDot = DotProduct( forward, dir ) * 127.0f;
	rDot = DotProduct( right, dir ) * 127.0f;
	//Must clamp this because DotProduct is not guaranteed to return a number within -1 to 1, and that would be bad when we're shoving this into a signed byte
	if ( fDot > 127.0f )
	{
		fDot = 127.0f;
	}
	if ( fDot < -127.0f )
	{
		fDot = -127.0f;
	}
	if ( rDot > 127.0f )
	{
		rDot = 127.0f;
	}
	if ( rDot < -127.0f )
	{
		rDot = -127.0f;
	}
	cmd->forwardmove = floor(fDot);
	cmd->rightmove = floor(rDot);

	/*
	vec3_t	wishvel;
	for ( int i = 0 ; i < 3 ; i++ )
	{
		wishvel[i] = forward[i]*cmd->forwardmove + right[i]*cmd->rightmove;
	}
	VectorNormalize( wishvel );
	if ( !VectorCompare( wishvel, dir ) )
	{
		Com_Printf( "PRECISION LOSS: %s != %s\n", vtos(wishvel), vtos(dir) );
	}
	*/
}

// Both Yavin crossings become walkable only after a saber cut. Until the
// actor leaves the narrow clip brushes, follow the newly opened path
// without letting the navigation graph steer him toward nearby rocks.
static qboolean NPC_YavinTreeCrossing( vec3_t dir, float *distance )
{
	gentity_t *actor = NPCS.NPC;
	gentity_t *goal = NPCS.NPCInfo->goalEntity;
	vec3_t end;
	if ( !actor->targetname || Q_stricmp(actor->targetname, "npc_roshFollow") ||
		Q_stricmp(level.mapname, "maps/yavin1b.bsp") || !JAR_CampaignActor(actor) ||
		NPCS.NPCInfo->behaviorState != BS_CINEMATIC || !goal || goal != NPCS.NPCInfo->tempGoal )
		return qfalse;

	const float *p = actor->r.currentOrigin;
	if ( TAG_GetOrigin2(NULL, "roshJumpNav1", end) && VectorCompare(end, goal->r.currentOrigin) )
	{
		// A party member can stand beside the takeoff. Approach from
		// inland before turning onto the ledge, away from the river below.
		if ( p[2] < end[2] - 36.0f || DistanceSquared(p, end) > 224.0f * 224.0f )
			return qfalse;
		float inland = p[1] < end[1] - 10.0f ? 56.0f : 0.0f;
		VectorSet(dir, end[0] + inland - p[0], end[1] - p[1], 0.0f);
	}
	else if ( TAG_GetOrigin2(NULL, "roshLandNav2", end) && VectorCompare(end, goal->r.currentOrigin) )
	{
		// The last trunk climbs diagonally. Follow the center line between
		// the authored approach and landing, looking a short way ahead.
		vec3_t start, along;
		gentity_t *ramp = G_Find(NULL, FOFS(targetname), "tree3_ramp");
		if ( !ramp || !ramp->r.linked || !ramp->r.contents || !TAG_GetOrigin2(NULL, "roshJumpNav2", start) )
			return qfalse;
		VectorSet(along, end[0] - start[0], end[1] - start[1], 0.0f);
		float length = VectorNormalize(along);
		VectorSet(dir, end[0] - p[0], end[1] - p[1], 0.0f);
		float remaining = DotProduct(dir, along);
		if ( remaining < 0.0f || remaining > length + 96.0f || p[2] < ramp->r.absmin[2] ||
			fabsf(dir[0] * along[1] - dir[1] * along[0]) > 96.0f )
			return qfalse;
		if ( remaining > 56.0f )
			VectorMA(dir, 56.0f - remaining, along, dir);
	}
	else if ( TAG_GetOrigin2(NULL, "after_tree1", end) && VectorCompare(end, goal->r.currentOrigin) )
	{
		gentity_t *bridge = G_Find(NULL, FOFS(targetname), "tree1_clip");
		if ( !bridge || !bridge->r.linked )
			return qfalse;

		float start = bridge->r.absmin[0], finish = bridge->r.absmax[0];
		float middle = 0.5f * (bridge->r.absmin[1] + bridge->r.absmax[1]);
		if ( p[0] < start - 160.0f || p[0] > finish || fabsf(p[1] - middle) > 160.0f ||
			p[2] < bridge->r.absmin[2] )
			return qfalse;

		// The brush waits for an empty volume. If a player is
		// standing under the trunk, Rosh must not become its blocker too.
		if ( !bridge->r.contents && p[0] < start - 32.0f )
		{
			VectorClear(dir);
		}
		else
		{
			float ahead = p[0] < start - 32.0f ? start - 16.0f : p[0] + 56.0f;
			if ( !bridge->r.contents )
				ahead = start - 64.0f;
			VectorSet(dir, ahead - p[0], middle - p[1], 0.0f);
		}
	}
	else
	{
		return qfalse;
	}

	NPCS.NPCInfo->aiFlags &= ~NPCAI_BLOCKED;
	memset(&frameNavInfo, 0, sizeof(frameNavInfo));
	NPC_GetMoveInformation(frameNavInfo.pathDirection, &frameNavInfo.distance);
	*distance = frameNavInfo.distance;
	VectorNormalize(dir);
	VectorCopy(dir, frameNavInfo.direction);
	return qtrue;
}

#include "g_jar_bast_ascent.h"

static qboolean NPC_BastAscent(gentity_t *actor, const vec3_t goal)
{
	gNPC_t *info = actor->NPC;
	playerState_t *ps = &actor->client->ps;
	const float *p = actor->r.currentOrigin;
	vec3_t start, middle, end, dir;
	if (p[2] < 5056 || p[2] > 5650 || info->controlledTime > level.time ||
		JAR_MP_ActorControlled(actor) || actor->r.mIsRoffing || ps->m_iVehicleNum ||
		!TAG_GetOrigin2(NULL, "nav_kyletop1", start) ||
		!TAG_GetOrigin2(NULL, "nav_kyletop2", middle) ||
		!TAG_GetOrigin2(NULL, "nav_kyletop3", end)) return qfalse;
	const qboolean first = VectorCompare(goal, start);
	const qboolean second = VectorCompare(goal, middle);
	if (!first && !second && !VectorCompare(goal, end)) return qfalse;
	if (info->jumpState == JS_JUMPING) return qtrue;
	if (ps->groundEntityNum == ENTITYNUM_NONE || ps->gravity <= 0) return qfalse;

	// ICARUS owns all three tasks. A restored second task can already
	// be under the platform, so take it back to the first takeoff point.
	if (fabsf(p[2]-start[2]) < 16 && (first || (second && DistanceSquared(p,start) > 48*48))) {
		if (!JAR_BastRing(actor, start, dir)) return qtrue;
		info->desiredYaw = vectoyaw(dir);
		ps->speed = info->stats.runSpeed;
		G_UcmdMoveForDir(actor, &NPCS.ucmd, dir);
		return qtrue;
	}
	if (first || fabsf(p[2]-(second ? start[2] : middle[2])) >= 16)
		return qfalse;
	if (!JAR_BastFlight(actor, goal, second ? 5392 : 5608, dir))
		return qtrue;
	VectorCopy(dir, ps->velocity);
	info->desiredYaw = vectoyaw(dir);
	VectorClear(ps->moveDir);
	NPCS.ucmd.forwardmove = NPCS.ucmd.rightmove = NPCS.ucmd.upmove = 0;
	NPC_SetAnim(actor, SETANIM_BOTH, BOTH_JUMP1, SETANIM_FLAG_OVERRIDE);
	info->jumpState = JS_JUMPING;
	return qtrue;
}

// The generator cannot recover the authored targetjump from Kyle_Leap
// to Kyle_Wayescape. It crosses a 320-unit rise through a small opening.
// Leave the ICARUS move to kyle_core_goal pending until he walks off
// the landing. This also lets a save on either floor resume the move.
static qboolean NPC_BastCoreJump(void)
{
	gentity_t *actor = NPCS.NPC, *goal = NPCS.NPCInfo->goalEntity;
	vec3_t end, dir;
	const float *p = actor->r.currentOrigin;
	playerState_t *ps = &actor->client->ps;
	if (!goal || goal != NPCS.NPCInfo->tempGoal || !(goal->flags & FL_NAVGOAL) ||
		NPCS.NPCInfo->behaviorState != BS_CINEMATIC || !VALIDSTRING(actor->targetname) ||
		Q_stricmp(actor->targetname, "npc_tempKyle") || Q_stricmp(level.mapname, "maps/vjun2.bsp") ||
		!JAR_CampaignActor(actor) || !trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV))
		return qfalse;
	if (NPC_BastAscent(actor, goal->r.currentOrigin)) return qtrue;
	if (!TAG_GetOrigin2(NULL, "kyle_core_goal", end) || !VectorCompare(end, goal->r.currentOrigin))
		return qfalse;

	if (NPCS.NPCInfo->jumpState == JS_JUMPING) return qtrue;
	if (ps->groundEntityNum == ENTITYNUM_NONE || ps->gravity <= 0 ||
		fabsf(p[2]-2792) > 12 || fabsf(p[0]-312) > 72 || p[1] < 55 || p[1] > 365)
		return qfalse;

	VectorSet(dir, 312-p[0], 160-p[1], 0);
	NPCS.NPCInfo->desiredYaw = 90;
	if (VectorNormalize(dir) > 15) {
		ps->speed = NPCS.NPCInfo->stats.walkSpeed;
		G_UcmdMoveForDir(actor, &NPCS.ucmd, dir);
		return qtrue;
	}

	// Keep the apex below the ceiling. Native pmove handles collision
	// and JAR_FinishScriptJump releases the jump state on landing.
	const float rise = sqrtf(2.0f*(3176-p[2])/ps->gravity);
	const float flight = rise + sqrtf(2.0f*60/ps->gravity);
	VectorSet(ps->velocity, (328-p[0])/flight, (256-p[1])/flight, rise*ps->gravity);
	NPC_SetAnim(actor, SETANIM_BOTH, BOTH_JUMP1, SETANIM_FLAG_OVERRIDE);
	NPCS.NPCInfo->jumpState = JS_JUMPING;
	return qtrue;
}

/*
-------------------------
NPC_MoveToGoal

  Now assumes goal is goalEntity, was no reason for it to be otherwise
-------------------------
*/
#if	AI_TIMERS
extern int navTime;
#endif//	AI_TIMERS
qboolean NPC_MoveToGoal( qboolean tryStraight )
{
	float	distance;
	vec3_t	dir;

#if	AI_TIMERS
	int	startTime = GetTime(0);
#endif//	AI_TIMERS
	//If taking full body pain, don't move
	if ( PM_InKnockDown( &NPCS.NPC->client->ps ) || ( ( NPCS.NPC->s.legsAnim >= BOTH_PAIN1 ) && ( NPCS.NPC->s.legsAnim <= BOTH_PAIN18 ) ) )
	{
		return qtrue;
	}

	/*
	if( NPC->s.eFlags & EF_LOCKED_TO_WEAPON )
	{//If in an emplaced gun, never try to navigate!
		return qtrue;
	}
	*/
	//rwwFIXMEFIXME: emplaced support

	//FIXME: if can't get to goal & goal is a target (enemy), try to find a waypoint that has line of sight to target, at least?
	if (NPC_BastCoreJump()) return qtrue;

	//Get our movement direction
	qboolean onTree = NPC_YavinTreeCrossing(dir, &distance);
	if ( onTree )
	{
		if ( VectorLengthSquared(dir) == 0.0f ) return qtrue;
	}
	else if ( !NPC_GetMoveDirectionAltRoute(dir, &distance, tryStraight) )
	{
		gentity_t *goal = NPCS.NPCInfo->goalEntity;
		if (!goal || FlyingCreature(NPCS.NPC) ||
		    !JAR_NavDirection(NPCS.NPC, goal->r.currentOrigin, dir, &NPCS.ucmd)) return qfalse;
		distance = Distance(NPCS.NPC->r.currentOrigin,goal->r.currentOrigin);
		if (VectorLengthSquared(dir) == 0) return qtrue;
	}

	// The first Wedge escape crosses a narrow catwalk. A straight line
	// from the rooftop to the far marker cuts across the empty side.
	// Line up with the walkway before leaving the roof.
	if ( NPCS.NPC->targetname && !Q_stricmp(NPCS.NPC->targetname, "npc_FakePlayer") &&
		!Q_stricmp(level.mapname, "maps/t2_wedge.bsp") && JAR_CampaignActor(NPCS.NPC) &&
		NPCS.NPCInfo->goalEntity && NPCS.NPCInfo->goalEntity == NPCS.NPCInfo->tempGoal )
	{
		vec3_t end;
		if ( TAG_GetOrigin2(NULL, "nav_escape1a", end) &&
			VectorCompare(end, NPCS.NPCInfo->goalEntity->r.currentOrigin) &&
			end[1] - NPCS.NPC->r.currentOrigin[1] > 640.0f )
		{
			VectorSet(dir, end[0] - NPCS.NPC->r.currentOrigin[0], 160.0f, 0.0f);
			VectorNormalize(dir);
		}
	}

	NPCS.NPCInfo->distToGoal		= distance;

	//Convert the move to angles
	vectoangles( dir, NPCS.NPCInfo->lastPathAngles );
	if ( (NPCS.ucmd.buttons&BUTTON_WALKING) )
	{
		NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.walkSpeed;
	}
	else
	{
		NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.runSpeed;
	}

	//FIXME: still getting ping-ponging in certain cases... !!!  Nav/avoidance error?  WTF???!!!
	//If in combat move, then move directly towards our goal
	if ( NPC_CheckCombatMove() )
	{//keep current facing
		G_UcmdMoveForDir( NPCS.NPC, &NPCS.ucmd, dir );
	}
	else
	{//face our goal
		//FIXME: strafe instead of turn if change in dir is small and temporary
		NPCS.NPCInfo->desiredPitch	= 0.0f;
		NPCS.NPCInfo->desiredYaw		= AngleNormalize360( NPCS.NPCInfo->lastPathAngles[YAW] );

		//Pitch towards the goal and also update if flying or swimming
		if ( (NPCS.NPC->client->ps.eFlags2&EF2_FLYING) )//moveType == MT_FLYSWIM )
		{
			NPCS.NPCInfo->desiredPitch = AngleNormalize360( NPCS.NPCInfo->lastPathAngles[PITCH] );

			if ( dir[2] )
			{
				float scale = (dir[2] * distance);
				if ( scale > 64 )
				{
					scale = 64;
				}
				else if ( scale < -64 )
				{
					scale = -64;
				}
				NPCS.NPC->client->ps.velocity[2] = scale;
				//NPC->client->ps.velocity[2] = (dir[2] > 0) ? 64 : -64;
			}
		}

		//Set any final info
		// On a narrow bridge steer along the trunk while turning to face it.
		if ( onTree )
			G_UcmdMoveForDir( NPCS.NPC, &NPCS.ucmd, dir );
		else
			NPCS.ucmd.forwardmove = 127;
	}

#if	AI_TIMERS
	navTime += GetTime( startTime );
#endif//	AI_TIMERS
	return qtrue;
}

/*
-------------------------
void NPC_SlideMoveToGoal( void )

  Now assumes goal is goalEntity, if want to use tempGoal, you set that before calling the func
-------------------------
*/
qboolean NPC_SlideMoveToGoal( void )
{
	float	saveYaw = NPCS.NPC->client->ps.viewangles[YAW];
	qboolean ret;

	NPCS.NPCInfo->combatMove = qtrue;

	ret = NPC_MoveToGoal( qtrue );

	NPCS.NPCInfo->desiredYaw	= saveYaw;

	return ret;
}


/*
-------------------------
NPC_ApplyRoff
-------------------------
*/

void NPC_ApplyRoff(void)
{
	BG_PlayerStateToEntityState( &NPCS.NPC->client->ps, &NPCS.NPC->s, qfalse );
	//VectorCopy ( NPC->r.currentOrigin, NPC->lastOrigin );
	//rwwFIXMEFIXME: Any significance to this?

	// use the precise origin for linking
	trap->LinkEntity((sharedEntity_t *)NPCS.NPC);
}
