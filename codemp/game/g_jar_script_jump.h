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
}

#endif
