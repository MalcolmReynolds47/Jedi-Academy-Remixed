// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_BOSSES_H
#define G_JAR_CAMPAIGN_BOSSES_H
// Include after g_local.h.
void JAR_CampaignBossInit(gentity_t *actor);
qboolean JAR_CampaignBossProtected(const gentity_t *actor);
qboolean JAR_CampaignUndyingHit(gentity_t *actor);
#endif
