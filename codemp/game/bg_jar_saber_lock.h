// SPDX-License-Identifier: GPL-2.0-only
#ifndef BG_JAR_SABER_LOCK_H
#define BG_JAR_SABER_LOCK_H

#include "anims.h"
#include "bg_local.h"

// Shared by the server and client prediction. A new client can still
// join an older campaign server that only uses the animation clock.
static inline qboolean PM_CampaignSaberRules(void)
{
#ifdef _GAME
	return JAR_CampaignActive();
#elif defined(_CGAME)
	return cgs.gametype == GT_FFA && !strcmp(CG_ConfigString(CS_GAME_VERSION), JAR_COOP_GAME_VERSION);
#else
	return qfalse;
#endif
}

static inline qboolean PM_CampaignSaberPlayer(const playerState_t *ps)
{
	return ps->clientNum < MAX_CLIENTS && PM_CampaignSaberRules();
}

static inline qboolean BG_JAR_PlayerNPCLock(const playerState_t *ps)
{
	return !ps->duelInProgress && ps->clientNum >= 0 && ps->clientNum < ENTITYNUM_WORLD &&
		ps->saberLockEnemy >= 0 && ps->saberLockEnemy < ENTITYNUM_WORLD &&
		((ps->clientNum < MAX_CLIENTS) != (ps->saberLockEnemy < MAX_CLIENTS));
}

// A command can reach the deadline before the server frame does. Release
// before movement splits that command or freezes input at exact equality.
static inline qboolean BG_JAR_LockEnded(const playerState_t *ps, int commandTime)
{
	if ((!ps->saberLockTime && !ps->saberLockFrame) || ps->duelInProgress)
		return qfalse;
	// An invalid slot can never be the missing half of a live lock.
	return ps->saberLockEnemy < 0 || ps->saberLockEnemy >= ENTITYNUM_WORLD ||
		(ps->saberLockTime <= commandTime && BG_JAR_PlayerNPCLock(ps));
}

// Check once after movement, against the same hull and mask as the ground
// trace. Rounded velocity alone can mistake a stair for a pit at high fps.
static inline qboolean BG_JAR_FallingFromLock(const playerState_t *ps, const pmove_t *move)
{
	if (ps->groundEntityNum != ENTITYNUM_NONE || ps->velocity[2] >= 0)
		return qfalse;
	trace_t ground;
	vec3_t end;
	VectorCopy(ps->origin, end);
	end[2] -= STEPSIZE + 0.25f;
	move->trace(&ground, ps->origin, move->mins, move->maxs, end, ps->clientNum, move->tracemask);
	return !ground.startsolid && !ground.allsolid &&
		(ground.fraction == 1.0f || ground.plane.normal[2] < MIN_WALK_NORMAL);
}

// Release only this fighter. Preserve any pain or other animation that
// already interrupted one of the two tracks.
static inline void BG_JAR_ReleaseSaberLock(playerState_t *ps)
{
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

#ifdef _CGAME
static inline void PM_ExpireCampaignLock(playerState_t *ps, int commandTime)
{
	if (BG_JAR_LockEnded(ps, commandTime) && PM_CampaignSaberPlayer(ps))
		BG_JAR_ReleaseSaberLock(ps);
}
#endif

#endif
