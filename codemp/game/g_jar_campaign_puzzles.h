// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_PUZZLES_H
#define G_JAR_CAMPAIGN_PUZZLES_H

int JAR_CampaignBlastDelay(const gentity_t *brush);
qboolean JAR_CampaignSolitary(const gentity_t *ent);
gentity_t *JAR_CampaignForceAim(gentity_t *player, qboolean pull, float range);

#endif
