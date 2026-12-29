// Include after g_local.h. The NPC definition and staff helpers also serve MP spawners.
#ifndef G_JAR_CAMPAIGN_ACTORS_H
#define G_JAR_CAMPAIGN_ACTORS_H

// Server NPCs only. Use a spare movement bit so a checkpoint mid-drop
// keeps the same gravity without adding a field to the save or protocol.
#define PMF_JAR_CEILING_DROP (1 << 15)

void JAR_CampaignActorsReset(void);
qboolean JAR_CampaignSpawnActor(gentity_t *spawner);
qboolean JAR_CampaignActor(const gentity_t *actor);
qboolean JAR_CampaignAmbusher(gentity_t *actor);
qboolean JAR_CampaignActorThink(gentity_t *actor);
qboolean JAR_CampaignActorInTurf(const gentity_t *actor, const vec3_t point);
qboolean JAR_NoghriFire(gentity_t *actor, vec3_t muzzle, const vec3_t direction);
qboolean JAR_NoghriProjectile(const gentity_t *shot);
qboolean JAR_NoghriSource(const gentity_t *shot);
void JAR_NoghriImpact(gentity_t *shot);
qboolean JAR_NoghriImmune(const gentity_t *actor);
int JAR_NPCDefinitionWeapon(gentity_t *actor, const char *name, int nativeWeapon);
void JAR_CampaignActorModel(gentity_t *actor, char *model, char *skin, qboolean *md3Model);
void JAR_CampaignActorSabers(gentity_t *actor, int *primary, int *secondary);

#endif
