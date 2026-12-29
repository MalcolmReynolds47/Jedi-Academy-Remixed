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

// Recheck the live opponent after the recoil, whether the AI held
// attack or released it while the blade rebounded.
static qboolean PM_JediBounceInReach(const playerState_t *ps)
{
	if (ps->clientNum < MAX_CLIENTS || ps->clientNum >= ENTITYNUM_WORLD ||
		(pm->cmd.buttons & (BUTTON_FORCEGRIP | BUTTON_FORCE_DRAIN |
		BUTTON_FORCE_LIGHTNING | BUTTON_FORCEPOWER)) || ps->fd.forceJumpCharge ||
		(ps->fd.forcePowersActive & ((1 << FP_DRAIN) | (1 << FP_GRIP) | (1 << FP_HEAL) | (1 << FP_LIGHTNING))))
		return qfalse;
	gentity_t *self = &g_entities[ps->clientNum];
	if (self->s.eType != ET_NPC || !self->client || &self->client->ps != ps ||
		self->painDebounceTime > level.time || !JAR_JediFreeToFightPlayer(self) ||
		!JAR_JediFreeToAct(self, qtrue) || JAR_CampaignWaiting())
		return qfalse;

	gentity_t *foe = self->enemy;
	const playerState_t *target = &foe->client->ps;
	if (target->weapon != WP_SABER || !target->saberEntityNum || BG_SabersOff(&foe->client->ps) ||
		target->saberInFlight || target->m_iVehicleNum || JAR_JediCommittedPose(&foe->client->ps))
		return qfalse;
	vec3_t toward, forward, relative, angles = {0, ps->viewangles[YAW], 0};
	VectorSubtract(foe->r.currentOrigin, self->r.currentOrigin, toward);
	AngleVectors(angles, forward, NULL, NULL);
	const saberInfo_t *saber = &self->client->saber[0];
	// Allow the blade, the forward arm and the target's body radius.
	const float reach = saber->blade[0].lengthMax + 32 + fmaxf(16, foe->r.maxs[0]);
	if (VectorLengthSquared(toward) > reach * reach || DotProduct(forward, toward) <= 0)
		return qfalse;

	// Project both positions over the Jedi's 300 ms lookahead. Matching
	// steps preserve reach, but a sidestep or jump can clear the blade
	// even when the separation along the original line stays constant.
	VectorSubtract(target->velocity, ps->velocity, relative);
	VectorMA(toward, 0.3f, relative, toward);
	return VectorLengthSquared(toward) <= reach * reach && G_ClearLOS4(self, foe);
}
#endif

static saberMoveName_t PM_HeldSaberBounce(playerState_t *ps, saberMoveName_t choice)
{
#ifdef _GAME
	// SP only replaces a repeated movement input. A deliberate AI cut
	// or transition can start in the same quadrant as the recoil.
	// PM_WeaponLightsaber still checks the kata once for the chosen move.
	if (ps->saberMove >= LS_B1_BR && ps->saberMove <= LS_D1_BL &&
		((choice >= LS_A_TL2BR && choice <= LS_A_T2B) ||
		 (choice >= LS_T1_BR__R && choice <= LS_T1_BL__L)) &&
		PM_JediBounceInReach(ps))
		return choice;
#endif
	return saberMoveData[ps->saberMove].chain_attack;
}

static saberMoveName_t PM_ReleasedSaberBounce(playerState_t *ps)
{
#ifdef _GAME
	if (PM_JediBounceInReach(ps) &&
		!PM_CampaignChainDone(ps, &g_entities[ps->clientNum].client->saber[0], -1))
	{
		// Q_B has no transition of its own. Use the same low entry as
		// transitionMove[Q_B][Q_BL] instead of restarting overhead.
		const saberMoveName_t next = ps->saberMove == LS_D1_B_ ?
			LS_T1_BR_BL : saberMoveData[ps->saberMove].chain_attack;
		// This is a transition. SP counts it before the following cut.
		ps->saberAttackChainCount++;
		PM_LimitSaberChain(ps);
		if (d_JediAI.integer >= 2)
			trap->Print("Jedi rebound %d at %d move %d>%d chain %d\n", ps->clientNum,
				level.time, ps->saberMove, next, ps->saberAttackChainCount);
		return next;
	}
#endif
	// MP normally goes straight to ready after a downward deflection.
	return ps->saberMove == LS_D1_B_ ? LS_READY : saberMoveData[ps->saberMove].chain_idle;
}

// The dual and staff styles have separate guard sets. Keep the
// original last-move exception for player prediction and ordinary MP.
static int PM_StyleGuardAnim(const playerState_t *ps, int move, int anim)
{
	if (move == LS_REFLECT_LL)
	{
#ifdef _GAME
		if (!PM_CampaignGuardActor(ps)) return anim;
#else
		return anim;
#endif
	}
	const int top = ps->fd.saberAnimLevel == SS_STAFF ? BOTH_P7_S7_T_ : BOTH_P6_S6_T_;
	return top + (anim - BOTH_P1_S1_T_);
}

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
