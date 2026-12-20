// Include after g_local.h. All adapters are restricted to map-authored actors.
#ifndef G_JAR_CAMPAIGN_ACTORS_H
#define G_JAR_CAMPAIGN_ACTORS_H

void JAR_CampaignActorsReset(void);
qboolean JAR_CampaignSpawnActor(gentity_t *spawner);
qboolean JAR_CampaignActor(const gentity_t *actor);
qboolean JAR_CampaignActorThink(gentity_t *actor);
qboolean JAR_CampaignActorInTurf(const gentity_t *actor, const vec3_t point);
qboolean JAR_CampaignNoghriFire(gentity_t *actor, vec3_t muzzle, const vec3_t direction);
int JAR_CampaignActorClass(gentity_t *actor, const char *name, int nativeClass);
int JAR_CampaignActorWeapon(gentity_t *actor, const char *name, int nativeWeapon);
void JAR_CampaignActorModel(gentity_t *actor, char *model, char *skin, qboolean *md3Model);
void JAR_CampaignActorSabers(gentity_t *actor, int *primary, int *secondary);

#endif
