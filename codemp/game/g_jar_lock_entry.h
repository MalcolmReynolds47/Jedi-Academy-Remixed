// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_LOCK_ENTRY_H
#define G_JAR_LOCK_ENTRY_H

#include "anims.h"
#include "g_jar_campaign.h"
#include "g_jar_sandbox.h"

qboolean PM_InKnockDown(playerState_t *ps);
qboolean BG_SaberLockBreakAnim(int anim);
qboolean BG_SuperBreakWinAnim(int anim);

// Match SP PM_LockedAnim for grapples, the scepter and monster holds.
// These moves stay committed even for the highest-ranking opponent.
static inline qboolean JAR_JediLockedPose(const playerState_t *ps)
{
	if (!ps->torsoTimer) return qfalse;
	switch (ps->torsoAnim) {
	case BOTH_KYLE_PA_1:
	case BOTH_KYLE_PA_2:
	case BOTH_KYLE_PA_3:
	case BOTH_PLAYER_PA_1:
	case BOTH_PLAYER_PA_2:
	case BOTH_PLAYER_PA_3:
	case BOTH_PLAYER_PA_3_FLY:
	case BOTH_TAVION_SCEPTERGROUND:
	case BOTH_TAVION_SWORDPOWER:
	case BOTH_SCEPTER_START:
	case BOTH_SCEPTER_HOLD:
	case BOTH_SCEPTER_STOP:
	case BOTH_GRABBED:
	case BOTH_RELEASED:
	case BOTH_HANG_IDLE:
	case BOTH_HANG_ATTACK:
	case BOTH_HANG_PAIN:
		return qtrue;
	default:
		return qfalse;
	}
}

static inline qboolean JAR_JediCommittedPose(playerState_t *ps)
{
	if (PM_InKnockDown(ps) || JAR_JediLockedPose(ps))
		return qtrue;
	return ps->torsoTimer > 0 && (BG_SaberLockBreakAnim(ps->torsoAnim) ||
		(ps->torsoAnim == BOTH_A2_STABBACK1 && ps->torsoTimer > 300));
}

// SP WP_SabersCheckLock excludes the last break and requires one second
// since the end of pain. In co-op a player's pause is personal. It never
// blocks an unrelated pair or prevents a normal strike or parry.
static inline qboolean JAR_CampaignPreventsLock(const gentity_t *a, const gentity_t *b)
{
	if (!!a->NPC == !!b->NPC || !JAR_CampaignActive())
		return qfalse;
	const gentity_t *npc = a->NPC ? a : b;
	const gentity_t *player = a->NPC ? b : a;
	if (!JAR_MP_AutonomousNPC(npc) || player->s.eType != ET_PLAYER || player->s.number < 0 ||
		player->s.number >= level.maxclients || (player->r.svFlags & SVF_BOT) ||
		player->client->ps.duelInProgress || npc->client->ps.duelInProgress)
		return qfalse;
	// Both stock saber droids can swing, but their rig has no lock
	// animations. SP excludes them before selecting either lock role.
	if (npc->client->NPC_class == CLASS_SABER_DROID)
		return qtrue;
	return player->client->jarNextSaberLock > level.time ||
		(npc->painDebounceTime > 0 && (int64_t)npc->painDebounceTime + 1000 > level.time) ||
		JAR_JediCommittedPose(&npc->client->ps) || JAR_JediCommittedPose(&player->client->ps);
}

#endif
