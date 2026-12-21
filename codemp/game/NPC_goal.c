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

//b_goal.cpp
#include "b_local.h"
#include "g_jar_campaign_actors.h"
#include "g_jar_scenes.h"
#include "g_nav.h"
#include "icarus/Q3_Interface.h"

extern qboolean FlyingCreature( gentity_t *ent );
/*
SetGoal
*/

void SetGoal( gentity_t *goal, float rating )
{
	NPCS.NPCInfo->goalEntity = goal;
//	NPCInfo->goalEntityNeed = rating;
	NPCS.NPCInfo->goalTime = level.time;
//	NAV_ClearLastRoute(NPC);
	if ( goal )
	{
//		Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_INFO, "NPC_SetGoal: %s @ %s (%f)\n", goal->classname, vtos( goal->currentOrigin), rating );
	}
	else
	{
//		Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_INFO, "NPC_SetGoal: NONE\n" );
	}
}


/*
NPC_SetGoal
*/

void NPC_SetGoal( gentity_t *goal, float rating )
{
	if ( goal == NPCS.NPCInfo->goalEntity )
	{
		return;
	}

	if ( !goal )
	{
//		Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_ERROR, "NPC_SetGoal: NULL goal\n" );
		return;
	}

	if ( goal->client )
	{
//		Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_ERROR, "NPC_SetGoal: goal is a client\n" );
		return;
	}

	if ( NPCS.NPCInfo->goalEntity )
	{
//		Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_INFO, "NPC_SetGoal: push %s\n", NPCInfo->goalEntity->classname );
		NPCS.NPCInfo->lastGoalEntity = NPCS.NPCInfo->goalEntity;
//		NPCInfo->lastGoalEntityNeed = NPCInfo->goalEntityNeed;
	}

	SetGoal( goal, rating );
}


/*
NPC_ClearGoal
*/

void NPC_ClearGoal( void )
{
	gentity_t	*goal;

	if ( !NPCS.NPCInfo->lastGoalEntity )
	{
		SetGoal( NULL, 0.0 );
		return;
	}

	goal = NPCS.NPCInfo->lastGoalEntity;
	NPCS.NPCInfo->lastGoalEntity = NULL;
//	NAV_ClearLastRoute(NPC);
	if ( goal->inuse && !(goal->s.eFlags & EF_NODRAW) )
	{
//		Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_INFO, "NPC_ClearGoal: pop %s\n", goal->classname );
		SetGoal( goal, 0 );//, NPCInfo->lastGoalEntityNeed
		return;
	}

	SetGoal( NULL, 0.0 );
}

/*
-------------------------
G_BoundsOverlap
-------------------------
*/

qboolean G_BoundsOverlap(const vec3_t mins1, const vec3_t maxs1, const vec3_t mins2, const vec3_t maxs2)
{//NOTE: flush up against counts as overlapping
	if(mins1[0]>maxs2[0])
		return qfalse;

	if(mins1[1]>maxs2[1])
		return qfalse;

	if(mins1[2]>maxs2[2])
		return qfalse;

	if(maxs1[0]<mins2[0])
		return qfalse;

	if(maxs1[1]<mins2[1])
		return qfalse;

	if(maxs1[2]<mins2[2])
		return qfalse;

	return qtrue;
}

void NPC_ReachedGoal( void )
{
//	Debug_NPCPrintf( NPC, d_npcai, DEBUG_LEVEL_INFO, "UpdateGoal: reached goal entity\n" );
	NPC_ClearGoal();
	NPCS.NPCInfo->goalTime = level.time;

//MCG - Begin
	NPCS.NPCInfo->aiFlags &= ~NPCAI_MOVING;
	NPCS.ucmd.forwardmove = 0;
	//Return that the goal was reached
	trap->ICARUS_TaskIDComplete( (sharedEntity_t *)NPCS.NPC, TID_MOVE_NAV );
//MCG - End
}
// Test a scripted mark at the current position or the end of a clear
// approach. Use the linked bounds, including any model-specific offsets.
static qboolean NPC_WalkAtMark(const gentity_t *actor, const vec3_t origin,
	const vec3_t point, float radius)
{
	if (DistanceSquared(origin, point) < radius * radius)
		return qtrue;
	for (int i = 0; i < 3; ++i) {
		const float shift = origin[i] - actor->r.currentOrigin[i];
		// Stock humanoids have a 16-unit half-width in SP and 15 in MP.
		// Compare the mark with the SP bounds without widening the
		// collision hull or changing custom-sized actors.
		const float edge = (i < 2 && actor->r.mins[i] == -15 && actor->r.maxs[i] == 15) ? 1 : 0;
		if (point[i] <= actor->r.absmin[i] + shift - edge || point[i] >= actor->r.absmax[i] + shift + edge)
			return qfalse;
	}
	return qtrue;
}

qboolean ReachedGoal( gentity_t *goal )
{
	//FIXME: For script waypoints, need a special check
/*
	int		goalWpNum;
	vec3_t	vec;
	//vec3_t	angles;
	float	delta;

	if ( goal->flags & FL_NAVGOAL )
	{//waypoint_navgoal
		return NAV_HitNavGoal( NPC->currentOrigin, NPC->mins, NPC->maxs, goal, FlyingCreature( NPC ) );
	}

	if ( goal == NPCInfo->tempGoal && !(goal->flags & FL_NAVGOAL))
	{//MUST touch waypoints, even if moving to it
		//This is odd, it just checks to see if they are on the same
		//surface and the tempGoal in in the FOV - does NOT check distance!
		// are we on same surface?

		//FIXME: NPC->waypoint reset every frame, need to find it first
		//Should we do that here?  (Still will do it only once per frame)
		if ( NPC->waypoint >= 0 && NPC->waypoint < num_waypoints )
		{
			goalWpNum = NAV_FindWaypointAt ( goal->currentOrigin );
			if ( NPC->waypoint != goalWpNum )
			{
				return qfalse;
			}
		}

		VectorSubtract ( NPCInfo->tempGoal->currentOrigin, NPC->currentOrigin, vec);
		//Who cares if it's in our FOV?!
		/*
		// is it in our FOV
		vectoangles ( vec, angles );
		delta = AngleDelta ( NPC->client->ps.viewangles[YAW], angles[YAW] );
		if ( fabs ( delta ) > NPCInfo->stats.hfov )
		{
			return qfalse;
		}
		*/

		/*
		//If in the same waypoint as tempGoal, we're there, right?
		if ( goal->waypoint >= 0 && goal->waypoint < num_waypoints )
		{
			if ( NPC->waypoint == goal->waypoint )
			{
				return qtrue;
			}
		}
		*/

/*
		if ( VectorLengthSquared( vec ) < (64*64) )
		{//Close enough
			return qtrue;
		}

		return qfalse;
	}
*/
	if ( NPCS.NPCInfo->aiFlags & NPCAI_TOUCHED_GOAL )
	{
		NPCS.NPCInfo->aiFlags &= ~NPCAI_TOUCHED_GOAL;
		return qtrue;
	}
/*
	if ( goal->s.eFlags & EF_NODRAW )
	{
		goalWpNum = NAV_FindWaypointAt( goal->currentOrigin );
		if ( NPC->waypoint == goalWpNum )
		{
			return qtrue;
		}
		return qfalse;
	}

	if(goal->client && goal->health <= 0)
	{//trying to get to dead guy
		goalWpNum = NAV_FindWaypointAt( goal->currentOrigin );
		if ( NPC->waypoint == goalWpNum )
		{
			VectorSubtract(NPC->currentOrigin, goal->currentOrigin, vec);
			vec[2] = 0;
			delta = VectorLengthSquared(vec);
			if(delta <= 800)
			{//with 20-30 of other guy's origin
				return qtrue;
			}
		}
	}
*/
	gentity_t *actor = NPCS.NPC;
	const int radius = NPCS.NPCInfo->goalRadius;
	const qboolean reached = NAV_HitNavGoal(actor->r.currentOrigin, actor->r.mins, actor->r.maxs,
		goal->r.currentOrigin, radius, FlyingCreature(actor));
	if (goal != NPCS.NPCInfo->tempGoal || !actor->client || actor->localAnimIndex > 1 ||
		!JAR_SceneActive() || !JAR_CampaignActor(actor) || FlyingCreature(actor) ||
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV))
		return reached;

	if (!(actor->NPC->scriptFlags & (SCF_RUNNING | SCF_WALKING)) ||
		actor->NPC->controlledTime > level.time || JAR_MP_ActorControlled(actor) ||
		actor->client->ps.m_iVehicleNum)
		return reached;

	// SP STEER::Reached tests the marker itself against the linked
	// actor bounds, or the center distance against the marker radius.
	// A box expanded by both can end a walk or run a whole shot early.
	const float r = radius & ~NAVGOAL_USE_RADIUS;
	const float *point = goal->r.currentOrigin;
	if (NPC_WalkAtMark(actor, actor->r.currentOrigin, point, r))
		return qtrue;
	if (!reached)
		return qfalse;

	// Preserve the normal arrival if another actor or a solid set piece
	// prevents the last step, or if the marker is above or below us.
	if (point[2] <= actor->r.absmin[2] || point[2] >= actor->r.absmax[2])
		return qtrue;
	vec3_t end = {point[0], point[1], actor->r.currentOrigin[2]};
	trace_t tr;
	trap->Trace(&tr, actor->r.currentOrigin, actor->r.mins, actor->r.maxs,
		end, actor->s.number, actor->clipmask, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid)
		return qtrue;
	// A mark can lie against scenery. If its near edge is reachable,
	// finish approaching it before cueing the next line.
	return tr.fraction < 1.0f && !NPC_WalkAtMark(actor, tr.endpos, point, r) ? qtrue : qfalse;
}

/*
static gentity_t *UpdateGoal( void )

Id removed a lot of shit here... doesn't seem to handle waypoints independently of goalentity

In fact, doesn't seem to be any waypoint info on entities at all any more?

MCG - Since goal is ALWAYS goalEntity, took out a lot of sending goal entity pointers around for no reason
*/

gentity_t *UpdateGoal( void )
{
	gentity_t	*goal;

	if ( !NPCS.NPCInfo->goalEntity )
	{
		return NULL;
	}

	if ( !NPCS.NPCInfo->goalEntity->inuse )
	{//Somehow freed it, but didn't clear it
		NPC_ClearGoal();
		return NULL;
	}

	goal = NPCS.NPCInfo->goalEntity;

	if ( ReachedGoal( goal ) )
	{
		NPC_ReachedGoal();
		goal = NULL;//so they don't keep trying to move to it
	}//else if fail, need to tell script so?

	return goal;
}
