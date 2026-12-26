// SPDX-License-Identifier: GPL-2.0-only
// Shared by the server and client prediction. For a physical player parry
// the server has already selected both the side and the recovery time.
static void PM_ApplySaberContact(void)
{
	playerState_t *ps = pm->ps;
	qboolean timed = qfalse;
	if (ps->clientNum < MAX_CLIENTS && PM_SaberInParry(ps->saberMove))
	{
#ifdef _GAME
		extern qboolean JAR_CampaignActive(void);
		timed = JAR_CampaignActive();
#elif defined(_CGAME)
		timed = cgs.gametype == GT_FFA && atoi(Info_ValueForKey(CG_ConfigString(CS_SERVERINFO), "jar_campaign"));
#endif
	}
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
