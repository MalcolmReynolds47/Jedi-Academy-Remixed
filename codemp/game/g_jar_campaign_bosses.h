// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_BOSSES_H
#define G_JAR_CAMPAIGN_BOSSES_H
// Include after g_local.h.
qboolean JAR_CampaignIsBoss(const gentity_t *actor);
void JAR_CampaignBossInit(gentity_t *actor);
qboolean JAR_CampaignBossProtected(const gentity_t *actor);
qboolean JAR_CampaignPitFighter(const gentity_t *actor, const gentity_t *hazard, int flags, int mod);
qboolean JAR_CampaignUndyingHit(gentity_t *actor);

// Combat decisions and the scripted handoff must agree on which
// characters actually wield the scepter and the Sith sword.
enum { JAR_TOMB_SCEPTER = 1, JAR_TOMB_SWORD };

static inline qboolean JAR_BossName(const gentity_t *actor, const char *name)
{
	return VALIDSTRING(actor->targetname) && !Q_stricmp(actor->targetname,name);
}

static inline int JAR_TombRole(const gentity_t *actor)
{
	if (!VALIDSTRING(actor->NPC_type))
		return 0;
	if ((JAR_BossName(actor,"npc_tavion_firstboss_LS") ||
		 JAR_BossName(actor,"npc_tavion_firstboss_DS")) && !Q_stricmp(actor->NPC_type,"tavion_scepter"))
		return JAR_TOMB_SCEPTER;
	if (JAR_BossName(actor,"tavion_ragnos") && !Q_stricmp(actor->NPC_type,"tavion_sith_sword"))
		return JAR_TOMB_SWORD;
	return 0;
}
#endif
