// Authored campaign devices. Include after g_local.h.
#ifndef G_JAR_CAMPAIGN_ENTITIES_H
#define G_JAR_CAMPAIGN_ENTITIES_H

void JAR_CampaignEntitiesReset(void);
void JAR_CampaignPlayerMovement(gentity_t *player);
qboolean JAR_CampaignAnchor(const char *name, vec3_t point);
qboolean JAR_CampaignApproach(const vec3_t goal, vec3_t point);
void JAR_CampaignBindTags(void);
void JAR_CampaignEntityFrame(void);
qboolean JAR_CampaignSpawnEntity(gentity_t *ent);
qboolean JAR_CampaignFloorUnit(const gentity_t *ent);
qboolean JAR_CampaignRailLock(const char *trackName, qboolean locked);
void JAR_CampaignDropKey(gentity_t *actor);
qboolean JAR_CampaignCameraCommand(gentity_t *actor, usercmd_t *cmd);
qboolean JAR_CampaignEmplacedSeat(gentity_t *gun, gentity_t *user);
qboolean JAR_CampaignEWebTarget(gentity_t *user);
int JAR_CampaignSecretsFound(void);
void JAR_CampaignRestoreSecrets(int found);

#endif
