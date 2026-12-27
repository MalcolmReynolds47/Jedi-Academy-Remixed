// SPDX-License-Identifier: GPL-2.0-only
#pragma once

// Movement can run before the first mission menu arrives. Predict the
// campaign rules from the game version even on that first command.
static inline qboolean PM_CampaignRules(void)
{
#ifdef _GAME
	return JAR_CampaignActive();
#elif defined(_CGAME)
	return cgs.gametype == GT_FFA && !strcmp(CG_ConfigString(CS_GAME_VERSION), JAR_COOP_GAME_VERSION);
#else
	return qfalse;
#endif
}

static inline qboolean PM_CampaignPlayer(const playerState_t *ps)
{
	return ps->clientNum < MAX_CLIENTS && PM_CampaignRules();
}
