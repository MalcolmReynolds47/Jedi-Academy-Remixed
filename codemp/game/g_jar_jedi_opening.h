// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_JEDI_OPENING_H
#define G_JAR_JEDI_OPENING_H

#include "g_jar_lock_roles.h"
#include "g_jar_scenes.h"
#include "g_jar_sandbox.h"
#include "g_jar_lock_entry.h"
#include <limits.h>

// SP uses the loser's pain timer. In a party that timer would also
// suppress other Jedi and let a later hit extend this one's opening.
static inline void JAR_AwardJediOpening(gentity_t *self, const gentity_t *loser)
{
	// A second player can meet the blade while this Jedi is chasing
	// someone else. Only the actual opponent needs time to recover.
	const int pose = Q_max(0, loser->client->ps.torsoTimer);
	const int64_t next = (int64_t)level.time + pose + 500 + 1000;
	loser->client->jarNextSaberLock = next > INT_MAX ? INT_MAX : (int)next;
	if (self->enemy != loser) {
		JAR_EndJediOpening(self);
		return;
	}
	jarJediOpening_t *win = &self->NPC->jarOpening;
	win->seat = loser->s.number + 1;
	win->entered = loser->client->pers.enterTime;
	win->life = loser->client->ps.persistant[PERS_SPAWN_COUNT];
	win->start = level.time;
	win->pose = pose;
	self->client->ps.saberEventFlags |= SEF_LOCK_WON;
}

static inline qboolean JAR_JediFreeAfterLock(const gentity_t *self)
{
	return self->health > 0 && self->client->ps.weapon == WP_SABER &&
		!self->client->ps.saberInFlight && self->client->ps.saberHolstered < 2 &&
		!self->client->ps.m_iVehicleNum && self->NPC->controlledTime <= level.time &&
		self->NPC->charmedTime <= level.time && !self->r.mIsRoffing &&
		self->NPC->behaviorState != BS_CINEMATIC &&
		!(self->NPC->scriptFlags & (SCF_FORCED_MARCH | SCF_FIRE_WEAPON | SCF_DONT_FIRE)) &&
		!JAR_SceneActive();
}

static inline qboolean JAR_JediWonLock(const gentity_t *self)
{
	if (!self->NPC || !(self->client->ps.saberEventFlags & SEF_LOCK_WON))
		return qfalse;
	const jarJediOpening_t *win = &self->NPC->jarOpening;
	if (!win->seat)
		return qtrue; // Ordinary multiplayer or an NPC duel.
	const gentity_t *opponent = self->enemy;
	if (NPC_PlayerInPlay(opponent) && opponent->s.number == win->seat - 1 &&
		opponent == &g_entities[opponent->s.number] && JAR_CampaignActive() &&
		opponent->client->pers.enterTime == win->entered &&
		opponent->client->ps.persistant[PERS_SPAWN_COUNT] == win->life &&
		opponent->client->respawnTime <= win->start && !(opponent->r.svFlags & SVF_BOT) &&
		NPC_ValidEnemyFor(self, opponent) && JAR_MP_AutonomousNPC(self) &&
		JAR_JediFreeAfterLock(self) && self->client->ps.saberLockTime <= level.time &&
		opponent->client->ps.saberLockTime <= level.time &&
		!self->client->ps.duelInProgress && !opponent->client->ps.duelInProgress &&
		level.time >= win->start &&
		(int64_t)level.time - win->start <= (int64_t)win->pose + 500 + 2000)
		return qtrue;
	JAR_EndJediOpening(self);
	return qfalse;
}

static inline qboolean JAR_JediPressingWin(const gentity_t *self)
{
	if (!JAR_JediWonLock(self) || !self->enemy)
		return qfalse;
	const jarJediOpening_t *win = &self->NPC->jarOpening;
	return win->seat ? (int64_t)level.time - win->start < (int64_t)win->pose + 500 :
		self->enemy->painDebounceTime > level.time;
}

// SP holds the finishing pose even for commanders. PMove ignores attack
// through its last millisecond, so keep the follow-up for the next think.
static inline qboolean JAR_JediFinishingBreak(gentity_t *self, usercmd_t *cmd)
{
	playerState_t *ps = &self->client->ps;
	if (!self->NPC->jarOpening.seat || ps->torsoTimer <= 0 ||
		!BG_SuperBreakWinAnim(ps->torsoAnim) || !JAR_JediWonLock(self))
		return qfalse;
	if (ps->groundEntityNum != ENTITYNUM_NONE)
		VectorClear(ps->velocity);
	VectorClear(ps->moveDir);
	cmd->rightmove = cmd->forwardmove = cmd->upmove = 0;
	cmd->buttons &= ~BUTTON_ATTACK;
	self->NPC->attackHoldTime = 0;
	return qtrue;
}

// Jedi_AttackDecide rolls 0..30. Use the SP role priorities only for
// the recorded campaign advantage.
static inline int JAR_JediFollowChance(const gentity_t *self)
{
	const int kind = self->client->NPC_class;
	if (self->NPC->jarOpening.seat) {
		if (JAR_LockBoss(self)) return 20;
		if (self->NPC_type && !Q_stricmp(self->NPC_type, "alora")) return 10;
		if (kind == CLASS_SHADOWTROOPER) return 5;
	}
	if (kind == CLASS_DESANN || kind == CLASS_LUKE ||
		(self->NPC_type && !Q_stricmp(self->NPC_type, "yoda"))) return 20;
	if (kind == CLASS_TAVION) return 10;
	if (kind == CLASS_REBORN && self->NPC->rank == RANK_LT_JG) return 5;
	return self->NPC->rank;
}

#endif
