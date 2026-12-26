// SPDX-License-Identifier: GPL-2.0-only
// Include after g_local.h. Server-local, opt-in campaign checkpoints.
#ifndef G_JAR_CAMPAIGN_WORLD_H
#define G_JAR_CAMPAIGN_WORLD_H

#define JAR_CW_VERSION 2

void JAR_CW_Init(void);
void JAR_CW_MapSpawn(gentity_t *entity, qboolean worldScript);
// Stable campaign placement during map initialization, or zero for runtime entities.
int JAR_CW_MapOrdinal(const gentity_t *entity);
void JAR_CW_Forget(gentity_t *entity);
void JAR_CW_Portal(gentity_t *entity, qboolean open);
void JAR_CW_ActorSpawn(gentity_t *spawner, gentity_t *actor);
qboolean JAR_CW_Recreating(void);

int JAR_CW_Save(void *out, int capacity);
int JAR_CW_Restore(const void *data, int length, const int *clientMap, int clientCount, qboolean apply);

#endif
