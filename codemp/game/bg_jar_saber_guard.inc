// SPDX-License-Identifier: GPL-2.0-only
// Shared by the server and client prediction. A new client can still
// join an older campaign server that only uses the animation clock.
static qboolean PM_CampaignSaberRules(void)
{
#ifdef _GAME
	extern qboolean JAR_CampaignActive(void);
	return JAR_CampaignActive();
#elif defined(_CGAME)
	return cgs.gametype == GT_FFA && !strcmp(CG_ConfigString(CS_GAME_VERSION), JAR_COOP_GAME_VERSION);
#else
	return qfalse;
#endif
}

static qboolean PM_CampaignSaberPlayer(const playerState_t *ps)
{
	return ps->clientNum < MAX_CLIENTS && PM_CampaignSaberRules();
}

// Preserve the sequence across multiple choices within one movement step.
// PM_Footsteps still needs the actual command time after a saber attack.
// Seeding through that field could freeze a slope transition for hours.
static float PM_SaberRandom(void)
{
	return Q_random(PM_CampaignSaberRules() ? &pml.saberSeed : &pm->cmd.serverTime);
}

enum { PM_CAMPAIGN_CHAIN_LIMIT = 15 };

// Delta playerstate sends four bits for this count. Sixteen wrapped to
// zero just as a long fast combo had to decide between attacking and
// returning to ready. Keep the original ceiling for other modes and NPCs.
static void PM_LimitSaberChain(playerState_t *ps)
{
	if (ps->saberAttackChainCount > PM_CAMPAIGN_CHAIN_LIMIT)
		ps->saberAttackChainCount = PM_CampaignSaberPlayer(ps) ? PM_CAMPAIGN_CHAIN_LIMIT : 16;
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

// The server can queue the same reaction just as the previous one ends.
// Like SP, compare the actual clip after the style offset. Without a
// restart BG_SetAnim skips a matching part even when its timer expired.
static qboolean PM_RestartSaberContact(const playerState_t *ps, int move, int anim)
{
	return (ps->saberBlocked == BLOCKED_BOUNCE_MOVE || ps->saberBlocked == BLOCKED_PARRY_BROKEN) &&
		move == ps->saberMove && move >= LS_B1_BR && move <= LS_PARRY_LL &&
		(ps->torsoAnim == anim || ps->legsAnim == anim) && !ps->duelInProgress &&
		PM_CampaignSaberPlayer(ps);
}

// For a physical player parry the server has already selected both the
// side and the recovery time.
static void PM_ApplySaberContact(void)
{
	playerState_t *ps = pm->ps;
	const qboolean timed = PM_SaberInParry(ps->saberMove) && PM_CampaignSaberPlayer(ps);
	ps->torsoTimer = 0;
	PM_SetSaberMove(ps->saberMove);
	if (timed)
	{
		// The current command already deducted pml.msec. Don't restart
		// the clock on prediction replay or query an unsent defense rank.
		if (ps->weaponTime < 0) ps->weaponTime = 0;
		if (ps->torsoTimer < ps->weaponTime) ps->torsoTimer = ps->weaponTime;
	}
	else ps->weaponTime = ps->torsoTimer;
	ps->saberBlocked = BLOCKED_NONE;
}
