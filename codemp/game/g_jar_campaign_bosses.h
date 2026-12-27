// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_BOSSES_H
#define G_JAR_CAMPAIGN_BOSSES_H
// Include after g_local.h.
qboolean JAR_CampaignIsBoss(const gentity_t *actor);
void JAR_CampaignBossInit(gentity_t *actor);
qboolean JAR_CampaignBossProtected(const gentity_t *actor);
qboolean JAR_CampaignPitFighter(const gentity_t *actor, const gentity_t *hazard, int flags, int mod);
qboolean JAR_CampaignUndyingHit(gentity_t *actor);
#endif
