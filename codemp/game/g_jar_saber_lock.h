// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_SABER_LOCK_H
#define G_JAR_SABER_LOCK_H

#include "anims.h"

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
	ps->saberLockTime = ps->saberLockFrame = ps->saberLockHits = 0;
	ps->saberLockEnemy = ENTITYNUM_NONE;
	ps->saberLockHitCheckTime = ps->saberLockHitIncrementTime = 0;
	ps->saberLockAdvance = qfalse;
	if (BG_InSaberLock(ps->torsoAnim)) {
		ps->torsoAnim = BOTH_STAND1;
		ps->torsoTimer = ps->weaponTime = 0;
		ps->weaponstate = WEAPON_READY;
		ps->saberMove = LS_READY;
		ps->saberBlocking = BLK_NO;
		ps->saberBlocked = BLOCKED_NONE;
	}
	if (BG_InSaberLock(ps->legsAnim)) {
		ps->legsAnim = BOTH_STAND1;
		ps->legsTimer = 0;
	}
}

// Only the server has both lock timers. A different opponent can be
// standing in a disconnected player's slot by the time the NPC thinks.
static inline void JAR_CheckCampaignLock(gentity_t *actor)
{
	const playerState_t *ps = &actor->client->ps;
	if ((!ps->saberLockTime && !ps->saberLockFrame) || ps->duelInProgress ||
		!JAR_CampaignActive())
		return;
	const int partner = ps->saberLockEnemy;
	if (partner >= 0 && partner < ENTITYNUM_WORLD) {
		const gentity_t *other = &g_entities[partner];
		if (actor->s.number < MAX_CLIENTS && partner < MAX_CLIENTS)
			return;
		if (other != actor && other->inuse && other->client && other->health > 0 &&
			actor->health > 0 && ps->saberLockTime > level.time &&
			(partner >= MAX_CLIENTS || other->client->pers.connected == CON_CONNECTED) &&
			other->client->ps.saberLockEnemy == actor->s.number &&
			other->client->ps.saberLockTime == ps->saberLockTime)
			return;
	}
	JAR_ReleaseSaberLock(actor->client);
}

#endif
