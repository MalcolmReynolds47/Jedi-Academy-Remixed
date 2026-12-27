// SPDX-License-Identifier: GPL-2.0-only
// Server-only single-saber decisions for authored campaign opponents.
#ifndef G_JAR_JEDI_STYLES_H
#define G_JAR_JEDI_STYLES_H

#include "g_jar_campaign_actors.h"

static inline qboolean JAR_JediApplyCampaignStyle(gentity_t *self, int requested, int style, qboolean spawn)
{
	forcedata_t *fd = &self->client->ps.fd;
	if (style < SS_FAST || style > SS_STRONG || style > fd->forcePowerLevel[FP_SABER_OFFENSE] ||
		(self->client->saber[0].stylesForbidden & (1 << style)))
		return qfalse;
	fd->saberAnimLevel = style;
	if (d_JediAI.integer >= 2)
		trap->Print("Campaign saber style entity=%d type=%s source=%s requested=%d chosen=%d\n",
			self->s.number, self->NPC_type, spawn ? "spawn" : "adjust", requested, style);
	return qtrue;
}

static inline qboolean JAR_JediCampaignStyle(gentity_t *self, int requested, qboolean spawn)
{
	// SP starts with the style from the NPC definition. Its named cultists
	// then override rank on adjustments. The powered variants ending in 2
	// keep the ordinary rank rules after their first stance.
	static const struct {
		const char *name, *openingOnly;
		int fixed;
	} roles[] = {
		{"cultist_saber",              "cultist_saber2",              SS_FAST},
		{"cultist_saber_throw",        "cultist_saber_throw2",        SS_FAST},
		{"cultist_saber_med",          "cultist_saber_med2",          SS_MEDIUM},
		{"cultist_saber_med_throw",    "cultist_saber_med_throw2",    SS_MEDIUM},
		{"cultist_saber_strong",       "cultist_saber_strong2",       SS_STRONG},
		{"cultist_saber_strong_throw", "cultist_saber_strong_throw2", SS_STRONG},
		{"cultist_saber_all",          "cultist_saber_all2",          SS_NONE},
		{"cultist_saber_all_throw",    "cultist_saber_all_throw2",    SS_NONE},
		{"reborn_new", NULL, SS_NONE},
		{"reborn_new2", NULL, SS_NONE}
	};

	if (level.gametype != GT_FFA || !JAR_CampaignActor(self) || !JAR_MP_AutonomousNPC(self) ||
		!VALIDSTRING(self->NPC_type) || (self->r.svFlags & SVF_BOT) ||
		self->NPC->controlledTime > level.time || self->NPC->behaviorState == BS_CINEMATIC ||
		self->client->playerTeam != NPCTEAM_ENEMY ||
		self->client->enemyTeam != NPCTEAM_PLAYER || self->client->ps.m_iVehicleNum ||
		self->client->ps.weapon != WP_SABER || self->client->saber[1].model[0])
		return qfalse;

	const saberInfo_t *saber = &self->client->saber[0];
	if (!saber->model[0] || saber->numBlades != 1 || (saber->saberFlags & SFL_TWO_HANDED))
		return qfalse;

	// Ordinary spawns copy the parsed style to the session before
	// NPC_Begin. Reinforcements can begin immediately on this frame.
	if (self->client->NPC_class == CLASS_SHADOWTROOPER) {
		if (!spawn || (Q_stricmp(self->NPC_type, "RebornMaster") &&
			Q_stricmp(self->NPC_type, "ShadowTrooper") && Q_stricmp(self->NPC_type, "ShadowTrooper2")))
			return qfalse;
		return JAR_JediApplyCampaignStyle(self, requested, requested, qtrue);
	}
	if (self->client->NPC_class != CLASS_REBORN)
		return qfalse;

	for (int i = 0; i < ARRAY_LEN(roles); ++i) {
		if (Q_stricmp(self->NPC_type, roles[i].name) &&
			!(spawn && roles[i].openingOnly && !Q_stricmp(self->NPC_type, roles[i].openingOnly)))
			continue;

		forcedata_t *fd = &self->client->ps.fd;
		int style = requested;
		if (!spawn) {
			// These single hilts never learn Desann, Tavion, dual or staff.
			// SP keeps the current stance when a stronger style is unknown.
			if (roles[i].fixed) style = roles[i].fixed;
			else if (style < SS_FAST) style = SS_FAST;
			else if (style > SS_STRONG) style = fd->saberAnimLevel;
		}
		return JAR_JediApplyCampaignStyle(self, requested, style, spawn);
	}
	return qfalse;
}

#endif
