// SPDX-License-Identifier: GPL-2.0-only
#include "bg_jar_saber_lock.h"

// Prediction can start with nextSnap's player and the previous NPC pose.
// Only the server knows both lock timers and attack counts. Replaying a
// draw against a stale or absent opponent would shove both fighters.
static qboolean PM_PredictCampaignLock(playerState_t *ps)
{
#ifdef _CGAME
	if (BG_JAR_PlayerNPCLock(ps) && PM_CampaignPlayer(ps)) {
		if (BG_JAR_FallingFromLock(ps, pm))
			BG_JAR_ReleaseSaberLock(ps);
		else if (ps->saberLockFrame && BG_InSaberLock(ps->torsoAnim))
			ps->torsoTimer = ps->weaponTime = 0;
		return qtrue;
	}
#endif
	return qfalse;
}

// Preserve the sequence across multiple choices within one movement step.
// PM_Footsteps still needs the actual command time after a saber attack.
// Seeding through that field could freeze a slope transition for hours.
static float PM_SaberRandom(void)
{
	return Q_random(PM_CampaignRules() ? &pml.saberSeed : &pm->cmd.serverTime);
}

enum { PM_CAMPAIGN_CHAIN_LIMIT = 15 };

// Delta playerstate sends four bits for this count. Sixteen wrapped to
// zero just as a long fast combo had to decide between attacking and
// returning to ready. Keep the original ceiling for other modes and NPCs.
static void PM_LimitSaberChain(playerState_t *ps)
{
	if (ps->saberAttackChainCount > PM_CAMPAIGN_CHAIN_LIMIT)
		ps->saberAttackChainCount = PM_CampaignPlayer(ps) ? PM_CAMPAIGN_CHAIN_LIMIT : 16;
}

// Match SP's ordinary on-foot chain decision in bg_panimate.cpp. Rage
// recovery takes priority over the power and the primary saber. Angle -1
// means there is no proposed direction. The prediction clock is shared.
static qboolean PM_CampaignChainDone(const playerState_t *ps, const saberInfo_t *primary, int angle)
{
	const int count = ps->saberAttackChainCount;
	if (ps->fd.forceRageRecoveryTime > ps->commandTime)
		return count > 0;
	if (ps->fd.forcePowersActive & (1 << FP_RAGE))
		return qfalse;
	if (primary && primary->maxChain == -1)
		return qfalse;
	if (primary && primary->maxChain > 0)
	{
		// Never require a count that cannot be sent to a player.
		const int limit = ps->clientNum < MAX_CLIENTS ? PM_CAMPAIGN_CHAIN_LIMIT : 16;
		return count >= (primary->maxChain < limit ? primary->maxChain : limit);
	}

	// SP rolls inclusive bounds. Use the command stream for the same
	// choice on every replay. Other MP modes keep PM_irand_timesync.
	if (ps->fd.saberAnimLevel == SS_MEDIUM)
		return count > 2 + (int)(4 * PM_SaberRandom());
	if (ps->fd.saberAnimLevel != SS_STRONG)
		return qfalse;
	const int draw = (int)(2 * PM_SaberRandom());
	if (angle == -1)
		return count > draw;
	if (count > 2 + draw)
		return qtrue;
	if (angle < 135 || angle > 215)
		return count > 0;
	return count > (angle == 180 ? 1 : 2);
}

#ifdef _GAME
// NPCs are simulated only on the server. The request must still belong
// to the live actor that will play it, including on a reused entity slot.
static gentity_t *PM_CampaignGuardActor(const playerState_t *ps)
{
	if (ps->clientNum < MAX_CLIENTS || ps->clientNum >= ENTITYNUM_WORLD ||
		ps->duelInProgress || ps->saberInFlight || ps->saberHolstered >= 2 ||
		ps->weaponstate == WEAPON_RAISING || ps->weaponstate == WEAPON_DROPPING ||
		ps->forceHandExtend != HANDEXTEND_NONE || ps->saberLockTime > level.time)
		return NULL;
	gentity_t *actor = &g_entities[ps->clientNum];
	if (actor->s.eType != ET_NPC || !actor->client || &actor->client->ps != ps ||
		!JAR_JediCanTimeGuard(actor))
		return NULL;
	return actor;
}

static gentity_t *PM_CampaignBoltGuard(const playerState_t *ps)
{
	if (ps->clientNum < MAX_CLIENTS || ps->clientNum >= ENTITYNUM_WORLD ||
		ps->saberBlocked < BLOCKED_UPPER_RIGHT_PROJ || ps->saberBlocked > BLOCKED_TOP_PROJ)
		return NULL;
	gentity_t *actor = &g_entities[ps->clientNum];
	if (actor->s.eType != ET_NPC || !actor->client || &actor->client->ps != ps ||
		!JAR_JediPendingBolt(actor))
		return NULL;
	return actor;
}

static gentity_t *PM_CampaignJediParry(const playerState_t *ps)
{
	if (ps->saberBlocked != BLOCKED_BOUNCE_MOVE || !PM_SaberInParry(ps->saberMove))
		return NULL;
	return PM_CampaignGuardActor(ps);
}

// The AI can guard a swing just before the blades touch. Only apply
// campaign timing from ready or a prior parry, never during an attack.
static gentity_t *PM_CampaignSwingGuard(const playerState_t *ps)
{
	if (ps->saberBlocked < BLOCKED_UPPER_RIGHT || ps->saberBlocked > BLOCKED_TOP ||
		(ps->saberMove != LS_READY && !PM_SaberInParry(ps->saberMove)))
		return NULL;
	return PM_CampaignGuardActor(ps);
}
#endif

// The server can queue the same reaction just as the previous one ends.
// Like SP, compare the actual clip after the style offset. Without a
// restart BG_SetAnim skips a matching part even when its timer expired.
static qboolean PM_RestartSaberContact(const playerState_t *ps, int move, int anim)
{
#ifdef _GAME
	// A repeated prediction can arrive after the move returned to ready
	// while the old style-specific guard is still on the torso or legs.
	if (ps->clientNum >= MAX_CLIENTS && (ps->torsoAnim == anim || ps->legsAnim == anim) &&
		((PM_SaberInParry(move) && PM_CampaignSwingGuard(ps)) ||
		 (PM_SaberInReflect(move) && PM_CampaignBoltGuard(ps))))
		return qtrue;
#endif
	if ((ps->saberBlocked != BLOCKED_BOUNCE_MOVE && ps->saberBlocked != BLOCKED_PARRY_BROKEN) ||
		move != ps->saberMove || move < LS_B1_BR || move > LS_PARRY_LL ||
		(ps->torsoAnim != anim && ps->legsAnim != anim) || ps->duelInProgress)
		return qfalse;
#ifdef _GAME
	// A second cut can select the expired dual or staff guard on the
	// very command that follows a return to ready.
	if (ps->clientNum >= MAX_CLIENTS)
		return PM_CampaignJediParry(ps) != NULL;
#endif
	return PM_CampaignPlayer(ps);
}

// For a physical player parry the server has already selected both the
// side and the recovery time.
static void PM_ApplySaberContact(void)
{
	playerState_t *ps = pm->ps;
	const qboolean timed = PM_SaberInParry(ps->saberMove) && PM_CampaignPlayer(ps);
#ifdef _GAME
	// Setting a move can consume saberBlocked. Identify the physical
	// guard first, leaving projectile blocks on their separate path.
	const gentity_t *jedi = PM_CampaignJediParry(ps);
#endif
	ps->torsoTimer = 0;
	PM_SetSaberMove(ps->saberMove);
	if (timed)
	{
		// The current command already deducted pml.msec. Don't restart
		// the clock on prediction replay or query an unsent defense rank.
		if (ps->weaponTime < 0) ps->weaponTime = 0;
		if (ps->torsoTimer < ps->weaponTime) ps->torsoTimer = ps->weaponTime;
	}
#ifdef _GAME
	else if (jedi)
	{
		// SP PM_SaberBlocking rolls the NPC's weapon recovery separately
		// from the defense cooldown. Keep the actual clip on the torso.
		ps->weaponTime = JAR_JediGuardTime(jedi, EVASION_PARRY, g_npcspskill.integer);
	}
#endif
	else ps->weaponTime = ps->torsoTimer;
	ps->saberBlocked = BLOCKED_NONE;
}
