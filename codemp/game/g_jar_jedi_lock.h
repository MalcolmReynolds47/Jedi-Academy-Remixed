// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_JEDI_LOCK_H
#define G_JAR_JEDI_LOCK_H

#include "g_jar_campaign.h"
#include "g_jar_jedi_guard.h"
#include "g_jar_lock_roles.h"
#include "g_jar_saber_lock.h"

// Include replacement Jedi as well as map actors. Scripted attacks and
// NPC duels keep their original choices.
static inline qboolean JAR_JediPlayerLock(const gentity_t *self)
{
	const int seat = self->client->ps.saberLockEnemy;
	if (seat < 0 || seat >= level.maxclients || !JAR_KeepSaberLockPose(self) ||
		self->client->ps.weapon != WP_SABER || self->NPC->controlledTime > level.time ||
		self->r.mIsRoffing || self->NPC->behaviorState == BS_CINEMATIC ||
		(self->NPC->scriptFlags & (SCF_FORCED_MARCH | SCF_FIRE_WEAPON | SCF_DONT_FIRE)) ||
		JAR_SceneActive())
		return qfalse;
	const gentity_t *player = &g_entities[seat];
	return player->s.eType == ET_PLAYER && !player->NPC && !(player->r.svFlags & SVF_BOT);
}

// Check the live pair before the result animations replace the two
// lock poses. The player can occupy seat zero and can win or lose.
static inline gentity_t *JAR_JediLockDuelist(const playerState_t *ps,
	const playerState_t *other, qboolean victory)
{
	if (!victory || ps->clientNum < MAX_CLIENTS || !BG_JAR_PlayerNPCLock(ps))
		return NULL;
	gentity_t *self = &g_entities[ps->clientNum];
	if (!self->NPC || !self->client || &self->client->ps != ps || !JAR_JediPlayerLock(self) ||
		self->enemy != &g_entities[ps->saberLockEnemy] || !NPC_PlayerInPlay(self->enemy) ||
		&self->enemy->client->ps != other || !NPC_ValidEnemyFor(self, self->enemy) ||
		!JAR_JediFreeAfterLock(self))
		return NULL;
	return self;
}

// SP PM_SaberLockBreak rolls against the winning tap. Bosses,
// subbosses and shadowtroopers resist four in five such finishes.
static inline qboolean JAR_JediSuperBreak(const gentity_t *defender, int strength)
{
	if (Q_irand(0, 7) >= strength)
		return qfalse;
	if (defender && (JAR_LockBoss(defender) || JAR_LockSubboss(defender) ||
		defender->client->NPC_class == CLASS_SHADOWTROOPER))
		return Q_irand(0, 4) == 0;
	return qtrue;
}

// In solo the losing NPC waits out its own animation and another
// half second before Jedi_Attack can respond. A longer stun still wins.
static inline void JAR_JediLostLock(gentity_t *self)
{
	const int pose = Q_max(0, self->client->ps.torsoTimer);
	const int64_t ready = (int64_t)level.time + pose + 500;
	if (self->painDebounceTime < ready)
		self->painDebounceTime = ready > INT_MAX ? INT_MAX : (int)ready;
	self->NPC->attackHoldTime = 0;
}

// SP moves every 50 ms. Faster MP frames can replay a movement command
// with attack cleared between two 50 ms decisions. NPC_Think has already
// scheduled the next decision, including its rounding remainder. Only the
// first decision after a fast tap has that deadline within 100 ms of it.
static inline qboolean JAR_JediLockHeld(const gentity_t *self)
{
	const playerState_t *ps = &self->client->ps;
	const int tap = ps->saberLockHitIncrementTime;
	const int next = self->NPC->nextBStateThink;
	// w_saber starts a 10 s lock without resetting the old tap timestamp.
	return (self->client->buttons & BUTTON_ATTACK) ||
		(tap > 0 && tap >= ps->saberLockTime - 10000 && tap <= level.time &&
			next > level.time && next - tap <= FRAMETIME);
}

static inline void JAR_JediLockAttack(gentity_t *self, usercmd_t *cmd, const vmCvar_t *skill)
{
	const qboolean solo = JAR_JediPlayerLock(self);
	const int kind = self->client->NPC_class;
	float chance;
	if (kind == CLASS_DESANN || (self->NPC_type && !Q_stricmp(self->NPC_type, "yoda")))
		chance = skill->integer ? 4.0f : 3.0f;
	else if (kind == CLASS_TAVION || (solo && (JAR_JediFastGuard(self) ||
		(kind == CLASS_KYLE && (self->spawnflags & 1)))))
		chance = 2.0f + skill->value;
	else {
		const float cap = RANK_LT * 0.5f + 3.0f;
		chance = self->NPC->rank * 0.5f + (skill->value ? 1.0f : 0.0f);
		if (chance > cap) chance = cap;
	}

	if (solo) {
		if (JAR_LockBoss(self)) chance += Q_irand(0, 2);
		else if (JAR_LockSubboss(self)) chance += Q_irand(-1, 1);
		// NPC_CheckAttackHold runs after this decision.
		self->NPC->attackHoldTime = 0;
		cmd->buttons &= ~BUTTON_ATTACK;
	}
	// SP still rolls on the release frame.
	if (flrand(-4.0f, chance) >= 0.0f && (!solo || !JAR_JediLockHeld(self)))
		cmd->buttons |= BUTTON_ATTACK;
}

#endif
