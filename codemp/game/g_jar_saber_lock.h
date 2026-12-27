// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_SABER_LOCK_H
#define G_JAR_SABER_LOCK_H

#include "bg_jar_saber_lock.h"
#include "g_jar_sandbox.h"
#include "g_jar_lock_roles.h"
#include "g_jar_lock_strength.h"

// A normal lock break acts on both fighters and can shove them or award
// a win. With just one half left, release that fighter in place. Keep
// other animation tracks (e.g. a hit that already interrupted the lock).
static inline void JAR_ReleaseSaberLock(gclient_t *client)
{
	playerState_t *ps = &client->ps;
	if (client->renderInfo.lookTarget == ps->saberLockEnemy && client->renderInfo.lookTargetClearTime) {
		client->renderInfo.lookTarget = ENTITYNUM_NONE;
		client->renderInfo.lookTargetClearTime = 0;
	}
	BG_JAR_ReleaseSaberLock(ps);
}

// Only the server has both lock timers. A different opponent can be
// standing in a disconnected player's slot by the time the NPC thinks.
static inline const gentity_t *JAR_LiveSaberLockPartner(const gentity_t *actor)
{
	const playerState_t *ps = &actor->client->ps;
	const int partner = ps->saberLockEnemy;
	if (partner < 0 || partner >= ENTITYNUM_WORLD)
		return NULL;
	const gentity_t *other = &g_entities[partner];
	if (other != actor && other->inuse && other->client && other->health > 0 &&
		actor->health > 0 && ps->saberLockTime > level.time &&
		!BG_JAR_LockEnded(ps, actor->client->pers.cmd.serverTime) &&
		(partner >= MAX_CLIENTS || other->client->pers.connected == CON_CONNECTED) &&
		other->client->ps.saberLockEnemy == actor->s.number &&
		other->client->ps.saberLockTime == ps->saberLockTime)
		return other;
	return NULL;
}

// A hit can replace one torso pose while both lock clocks still match.
// Never derive a break animation from a pain or idle animation number.
// Legs may already be standing under a valid forced torso frame.
static inline qboolean JAR_ReleaseInterruptedLock(playerState_t *ps, const playerState_t *other, const pmove_t *move)
{
	if (!BG_JAR_PlayerNPCLock(ps) || other->duelInProgress || !JAR_CampaignActive())
		return qfalse;
	const qboolean paired = ps->saberLockFrame && other->saberLockFrame &&
		BG_InSaberLock(ps->torsoAnim) && BG_InSaberLock(other->torsoAnim);
	if (paired && (!move || !BG_JAR_FallingFromLock(ps, move)))
		return qfalse;
	gentity_t *actor = &g_entities[ps->clientNum];
	const gentity_t *partner = &g_entities[ps->saberLockEnemy];
	if (!actor->client || &actor->client->ps != ps || !partner->client || &partner->client->ps != other ||
		!JAR_MP_AutonomousNPC(ps->clientNum < MAX_CLIENTS ? partner : actor))
		return qfalse;
	// A floor can vanish while both torso poses are still locked. Release
	// the verified pair together before the distance check launches them.
	if (paired && JAR_LiveSaberLockPartner(actor) == partner)
		JAR_ReleaseSaberLock(partner->client);
	JAR_ReleaseSaberLock(actor->client);
	return qtrue;
}

static inline void JAR_CheckCampaignLock(gentity_t *actor)
{
	const playerState_t *ps = &actor->client->ps;
	if ((!ps->saberLockTime && !ps->saberLockFrame) || ps->duelInProgress ||
		!JAR_CampaignActive())
		return;
	if (actor->s.number < MAX_CLIENTS && ps->saberLockEnemy >= 0 && ps->saberLockEnemy < MAX_CLIENTS)
		return;
	const gentity_t *partner = JAR_LiveSaberLockPartner(actor);
	if (!partner)
		JAR_ReleaseSaberLock(actor->client);
	else
		JAR_ReleaseInterruptedLock(&actor->client->ps, &partner->client->ps, NULL);
}

// SP holds both animation timers for the lock. In MP the legs can already
// be standing while the torso still tracks a forced lock frame. A random
// full-body idle would make the next movement step break a live pair.
static inline qboolean JAR_KeepSaberLockPose(const gentity_t *actor)
{
	const playerState_t *ps = &actor->client->ps;
	if (!ps->saberLockFrame || !BG_JAR_PlayerNPCLock(ps) ||
		!BG_InSaberLock(ps->torsoAnim) || !JAR_CampaignActive())
		return qfalse;
	const gentity_t *other = JAR_LiveSaberLockPartner(actor);
	return other && !other->client->ps.duelInProgress && other->client->ps.saberLockFrame &&
		BG_InSaberLock(other->client->ps.torsoAnim) &&
		JAR_MP_AutonomousNPC(actor->s.number < MAX_CLIENTS ? other : actor);
}

// MP normally queues a whole series of pushes for one button press.
// SP advances once, on the current command's rising edge. Keep any Force
// Push credits separate so they still use the ordinary MP advancement.
static inline qboolean JAR_CampaignLockInput(gentity_t *actor, pmove_t *move)
{
	if (!JAR_KeepSaberLockPose(actor))
		return qfalse;

	playerState_t *ps = &actor->client->ps;
	if (ps->saberLockHitCheckTime == level.time || ps->saberLockAdvance)
		return qtrue;
	if ((move->cmd.buttons & BUTTON_ATTACK) && !(actor->client->buttons & BUTTON_ATTACK) &&
		!(move->cmd.buttons & BUTTON_TALK)) {
		const qboolean rosh = actor->NPC && actor->NPC_type && !Q_stricmp(actor->NPC_type, "rosh_dark");
		const int strength = JAR_LockStrength(actor, move->cmd.serverTime,
			Q_max(0, Q_min(3, g_npcspskill.integer)), rosh || JAR_LockBoss(actor), JAR_LockSubboss(actor));
		ps->saberLockHitIncrementTime = ps->saberLockHitCheckTime = level.time;
		// A weak, recovering fighter can fail to move the blades. Never
		// step backwards past the first frame of an MP lock animation.
		if (strength > 0) {
			move->jarLockStrength = strength;
			ps->saberLockAdvance = qtrue;
		}
	} else if (ps->saberLockHits > 0) {
		ps->saberLockHitCheckTime = level.time;
		--ps->saberLockHits;
		ps->saberLockAdvance = qtrue;
	}
	return qtrue;
}

#endif
