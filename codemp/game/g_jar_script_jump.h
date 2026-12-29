// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_SCRIPT_JUMP_H
#define G_JAR_SCRIPT_JUMP_H

#include "g_jar_campaign_actors.h"

// Horizontal speed is constant. The distance to the apex from the higher
// endpoint is proportional to the time between that endpoint and the apex.
static inline float JAR_JumpApexDistance(float distance, float rise, float drop)
{
	const float high = sqrtf(rise);
	return distance * high / (high + sqrtf(rise + drop));
}

// Scripts can switch back to combat just before the landing. Carry the
// NPC collision rules through that last part of the same jump.
static inline qboolean JAR_ScriptJump(const gentity_t *actor)
{
	return actor->s.eType == ET_NPC && actor->NPC && !actor->m_pVehicle &&
		(actor->NPC->behaviorState == BS_JUMP || actor->NPC->jumpState == JS_JUMPING) &&
		JAR_CampaignActor(actor);
}

static inline qboolean JAR_SafeScriptLanding(const gentity_t *actor)
{
	return JAR_ScriptJump(actor) && actor->NPC->jumpState == JS_JUMPING &&
		(actor->NPC->scriptFlags & SCF_NO_FALLTODEATH);
}

// On Taspir the script assigns Alora her enemy before BS_JUMP can
// finish its landing. Complete only that jump's marker. Other moves
// (including Kyle's route through the Vjun core) continue on foot.
static inline qboolean JAR_AloraLandingTask(gentity_t *actor, qboolean restored)
{
	gNPC_t *ai = actor->NPC;
	const gentity_t *goal = ai->tempGoal;
	// A combat think can replace the destination with the player and
	// later clear it. The jump task still refers to the original tag.
	const qboolean opponent = actor->enemy &&
		actor->enemy->s.number >= 0 && actor->enemy->s.number < level.maxclients;
	vec3_t mark;
	if (restored && actor->enemy && !opponent)
		return qfalse;
	return ai->behaviorState == BS_DEFAULT && goal &&
		(goal == ai->goalEntity || (opponent && ai->goalEntity == actor->enemy) || (restored && !ai->goalEntity)) &&
		(goal->flags & FL_NAVGOAL) &&
		!Q_stricmp(level.mapname, "maps/taspir2.bsp") && VALIDSTRING(actor->targetname) &&
		!Q_stricmp(actor->targetname, "npc_aloraChoice1") && !trap->ICARUS_IsRunning(actor->s.number) &&
		trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_MOVE_NAV) &&
		TAG_GetOrigin2(NULL, "aloraChoiceNav1", mark) && VectorCompare(goal->r.currentOrigin, mark);
}

static inline void JAR_CompleteAloraLanding(gentity_t *actor)
{
	gNPC_t *ai = actor->NPC;
	if (ai->tempGoal == ai->goalEntity) {
		ai->goalEntity = NULL;
		ai->goalTime = level.time;
		ai->aiFlags &= ~NPCAI_MOVING;
	}
	trap->ICARUS_TaskIDComplete((sharedEntity_t *)actor, TID_MOVE_NAV);
}

// NPC_BSJump normally handles this. If the script already handed the
// actor to combat, release the temporary jump flags after its landing.
static inline void JAR_FinishScriptJump(gentity_t *actor)
{
	if (actor->s.eType != ET_NPC || !actor->NPC || actor->NPC->behaviorState == BS_JUMP ||
		(actor->NPC->jumpState != JS_JUMPING && actor->NPC->jumpState != JS_LANDING) ||
		actor->client->ps.groundEntityNum == ENTITYNUM_NONE || !JAR_CampaignActor(actor))
		return;

	actor->NPC->jumpState = JS_WAITING;
	actor->flags &= ~FL_NO_KNOCKBACK;
	if (JAR_AloraLandingTask(actor, qfalse))
		JAR_CompleteAloraLanding(actor);
}

#endif
