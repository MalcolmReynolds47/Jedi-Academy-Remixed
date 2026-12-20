// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_WORLD_PRIVATE_H
#define G_JAR_CAMPAIGN_WORLD_PRIVATE_H

#include "g_jar_campaign_world.h"
#include "qcommon/jar_checkpoint_stream.h"

// Fixed, typed callback tables live in the files that own the functions.
// A serialized value can only select a declared entry of the right kind.
// No function names, code addresses or dynamic symbol lookups in a save.
#define JAR_CW_CALLBACKS(X) \
	X(think) X(reached) X(blocked) X(touch) X(use) X(pain) X(die)
#define JAR_CW_KIND(field) JAR_CW_##field,
enum { JAR_CW_CALLBACKS(JAR_CW_KIND) JAR_CW_CALLBACK_COUNT };
#undef JAR_CW_KIND

typedef struct {
	int code, kind;
	union {
		void (*think)(gentity_t *);
		void (*reached)(gentity_t *);
		void (*blocked)(gentity_t *, gentity_t *);
		void (*touch)(gentity_t *, gentity_t *, trace_t *);
		void (*use)(gentity_t *, gentity_t *, gentity_t *);
		void (*pain)(gentity_t *, gentity_t *, int);
		void (*die)(gentity_t *, gentity_t *, gentity_t *, int, int);
	} fn;
} jarCWCallback_t;

#define JAR_CW_BIND(id, field, callback) { (id), JAR_CW_##field, { .field = (callback) } }

typedef struct {
	qboolean authored, performer, ready, unarmed, noDelay;
	float turf;
	vec3_t home;
	char cameraGroup[MAX_QPATH];
} jarCWCast_t;

void JAR_CW_ReadCast(gentity_t *actor, jarCWCast_t *out);
void JAR_CW_WriteCast(gentity_t *actor, const jarCWCast_t *saved);
gentity_t *JAR_CW_NewActor(const char *type, const jarCWCast_t *cast, int spawnflags,
	const vec3_t origin, const vec3_t angles, qboolean vehicle, qboolean begin);
gentity_t *JAR_CW_Reinforcement(const char *type, const vec3_t origin, const vec3_t angles);
int JAR_CW_Timers(jarCheckpointStream_t *s, gentity_t *ent, int *total, qboolean apply);
int JAR_CW_Rails(jarCheckpointStream_t *s, const int *slots, unsigned offset, qboolean apply);
void JAR_CW_CloseMonitors(void);

#endif
