// SPDX-License-Identifier: GPL-2.0-only
// NPC_spawn.c owns both the native actor constructor and the cast table.

void JAR_CW_ReadCast(gentity_t *actor, jarCWCast_t *out)
{
	const jarCastMember_t *m;
	memset(out, 0, sizeof(*out));
	if (!JAR_CampaignActor(actor))
		return;
	m = &jarCast[actor->s.number];
	out->authored = qtrue;
	out->performer = m->performer;
	out->ready = m->ready;
	out->unarmed = m->unarmed;
	out->noDelay = m->noDelay;
	out->turf = m->turf;
	VectorCopy(m->home, out->home);
	if (m->cameraGroup)
		Q_strncpyz(out->cameraGroup, m->cameraGroup, sizeof(out->cameraGroup));
}

void JAR_CW_WriteCast(gentity_t *actor, const jarCWCast_t *saved)
{
	jarCastMember_t *m = &jarCast[actor->s.number];
	const char *group = JAR_CampaignActor(actor) ? m->cameraGroup : NULL;
	memset(m, 0, sizeof(*m));
	if (!saved->authored)
		return;
	m->authored = qtrue;
	m->epoch = JAR_MP_EntityEpoch(actor->s.number);
	m->performer = saved->performer;
	m->ready = saved->ready;
	m->unarmed = saved->unarmed;
	m->noDelay = saved->noDelay;
	m->turf = saved->turf;
	VectorCopy(saved->home, m->home);
	if (saved->cameraGroup[0])
		m->cameraGroup = group && !strcmp(group, saved->cameraGroup) ? group : G_NewString(saved->cameraGroup);
}

gentity_t *JAR_CW_NewActor(const char *type, const jarCWCast_t *cast, int spawnflags,
	const vec3_t origin, const vec3_t angles, qboolean vehicle, qboolean begin)
{
	gentity_t *spawner, *actor;
	if (!JAR_CW_Recreating() || !VALIDSTRING(type))
		return NULL;
	spawner = G_TrySpawn();
	if (!spawner)
		return NULL;
	spawner->classname = vehicle ? "NPC_Vehicle" : "NPC_spawner";
	spawner->NPC_type = (char *)type; // NPC_Spawn_Do duplicates this string.
	spawner->count = -1;
	spawner->spawnflags = spawnflags & ~NSF_DROP_TO_FLOOR;
	spawner->use = NPC_Spawn;
	VectorCopy(origin, spawner->s.origin);
	G_SetOrigin(spawner, spawner->s.origin);
	VectorCopy(angles, spawner->s.angles);
	JAR_CW_WriteCast(spawner, cast);
	actor = NPC_Spawn_Do(spawner);
	if (spawner->inuse)
		G_FreeEntity(spawner);
	if (!actor || !actor->inuse || !actor->NPC || !actor->client || !actor->NPC->tempGoal)
		return NULL;
	actor->spawnflags = spawnflags;
	JAR_CW_WriteCast(actor, cast);
	if (begin)
		NPC_Begin(actor);
	if (!actor->inuse || !actor->client || !actor->NPC)
		return NULL;
	JAR_CW_WriteCast(actor, cast);
	return actor;
}
