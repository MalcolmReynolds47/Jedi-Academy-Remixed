// SPDX-License-Identifier: GPL-2.0-only
// Campaign-specific decisions made by the server's Jedi AI.
#ifndef G_JAR_JEDI_GUARD_H
#define G_JAR_JEDI_GUARD_H

#include "g_jar_campaign_actors.h"
#include "g_jar_scenes.h"
#include "w_saber.h"

static inline qboolean JAR_JediCampaignGuard(const gentity_t *self)
{
	return JAR_CampaignActor(self) && JAR_MP_AutonomousNPC(self) &&
		self->health > 0 && self->client->ps.weapon == WP_SABER &&
		!self->client->ps.m_iVehicleNum && self->NPC->controlledTime <= level.time &&
		!self->r.mIsRoffing && self->NPC->jumpState != JS_JUMPING &&
		self->NPC->behaviorState != BS_CINEMATIC && self->NPC->behaviorState != BS_JUMP &&
		!(self->NPC->scriptFlags & (SCF_FORCED_MARCH | SCF_FIRE_WEAPON | SCF_DONT_FIRE)) &&
		!JAR_SceneActive();
}

// MP uses reborn classes for both Alora definitions.
static inline qboolean JAR_JediFastGuard(const gentity_t *self)
{
	return self->client->NPC_class == CLASS_TAVION || self->client->NPC_class == CLASS_SHADOWTROOPER ||
		(self->NPC_type && (!Q_stricmp(self->NPC_type, "alora_dual") || !Q_stricmp(self->NPC_type, "alora")));
}

// Timers can be expired or held indefinitely. The slowest ordinary guard
// takes 1600 ms (a civilian jump parry on easy). Leave room for a longer
// dodge animation without passing a sentinel or huge range to Q_irand.
static inline int JAR_JediGuardDuration(int64_t milliseconds)
{
	return milliseconds <= 0 ? 0 : milliseconds > 2000 ? 2000 : (int)milliseconds;
}

// Follow the active path in SP Jedi_ReCalcParryTime. Even on hard, moving
// the body to evade a low cut takes longer than moving the guard alone.
static inline int JAR_JediGuardTime(const gentity_t *self, evasionType_t evasion, int skill)
{
	if (evasion == EVASION_DODGE || evasion == EVASION_CARTWHEEL)
		return JAR_JediGuardDuration(self->client->ps.torsoTimer);
	if (self->client->ps.saberInFlight)
		return 50 * Q_irand(1, 3);

	int delay = skill <= 0 ? 400 : skill == 1 ? 200 : 100;
	const int rank = self->NPC->rank;
	if (JAR_JediFastGuard(self))
		delay /= 2;
	else if (rank >= RANK_LT_JG) {
		if (!Q_irand(0, 2))
			delay /= 2;
	} else if (rank == RANK_CIVILIAN)
		delay *= Q_irand(1, 3);
	else if (rank != RANK_CREWMAN || evasion == EVASION_PARRY ||
		evasion == EVASION_DUCK_PARRY || evasion == EVASION_JUMP_PARRY)
		delay *= Q_irand(1, 2);

	switch (evasion) {
	case EVASION_DUCK:
	case EVASION_DUCK_PARRY: return delay + 250;
	case EVASION_JUMP:
	case EVASION_JUMP_PARRY: return delay + 400;
	case EVASION_FJUMP: return delay + 300;
	case EVASION_OTHER: return delay + 50;
	default: return delay;
	}
}

#endif
