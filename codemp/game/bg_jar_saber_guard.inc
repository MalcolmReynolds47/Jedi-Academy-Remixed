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

// Delta playerstate sends four bits for this count. Sixteen wrapped to
// zero just as a long fast combo had to decide between attacking and
// returning to ready. Keep the original ceiling for other modes and NPCs.
static void PM_LimitSaberChain(playerState_t *ps)
{
	if (ps->saberAttackChainCount > 15)
		ps->saberAttackChainCount = PM_CampaignSaberPlayer(ps) ? 15 : 16;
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
