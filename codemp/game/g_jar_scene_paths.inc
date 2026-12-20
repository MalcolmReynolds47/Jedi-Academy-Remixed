// PLAY_ROFF offsets in JA's campaign scripts are in world space. Multiplayer's
// stock ROFF branch rotates them by initial yaw and does not advance the
// server origin of static props. Sample the stock v2 paths at server time
// instead. Paths with extra notetracks retain the engine playback path.
typedef struct {
	vec3_t pos, ang;
} jarActorKey_t;

typedef struct {
	char name[MAX_QPATH];
	int count, step, first;
} jarActorPath_t;

// Per-level cache. Replaying a looping TIE path allocates nothing. The entire
// stock campaign has 87 actor paths and fewer than 14,000 keys across all maps.
static jarActorPath_t jarActorPaths[128];
static jarActorKey_t jarActorKeys[16384];
static int jarPathCount, jarKeyCount;

static int JAR_LoadActorPath(const char *name)
{
	char path[MAX_QPATH], base[MAX_QPATH];
	unsigned char header[20], frame[32];
	fileHandle_t file = 0;
	int i, j, size, count, step;
	jarActorPath_t *track;
	jarActorKey_t *keys;
	COM_StripExtension(name, base, sizeof(base));
	if (!JAR_ScenePathName(base))
		return 0;
	for (i = 0; i < jarPathCount; ++i) {
		if (!Q_stricmp(base, jarActorPaths[i].name))
			return i + 1;
	}
	if (jarPathCount >= (int)ARRAY_LEN(jarActorPaths))
		return 0;
	Com_sprintf(path, sizeof(path), "scripts/%s.rof", base);
	size = trap->FS_Open(path, &file, FS_READ);
	if (!file)
		return 0;
	if (size < 20 || trap->FS_Read(header, 20, file) != 20 ||
		memcmp(header, "ROFF", 4) || JAR_MediaUInt(header + 4) != 2 ||
		JAR_MediaUInt(header + 16) != 0)
		goto failed;
	count = (int)JAR_MediaUInt(header + 8);
	step = (int)JAR_MediaUInt(header + 12);
	if (count < 1 || count + 1LL > (int)ARRAY_LEN(jarActorKeys) - jarKeyCount ||
		step < 1 || step > 10000 || size < 20 + count * 32)
		goto failed;
	keys = &jarActorKeys[jarKeyCount];
	memset(keys, 0, sizeof(*keys));
	for (i = 1; i <= count; ++i) {
		if (trap->FS_Read(frame, sizeof(frame), file) != sizeof(frame))
			goto failed;
		for (j = 0; j < 6; ++j) {
			unsigned int raw = JAR_MediaUInt(frame + 4*j);
			float delta;
			memcpy(&delta, &raw, sizeof(delta));
			if (!(delta >= -1000000.0f && delta <= 1000000.0f))
				goto failed;
			if (j < 3)
				keys[i].pos[j] = keys[i-1].pos[j] + delta;
			else
				keys[i].ang[j-3] = keys[i-1].ang[j-3] + delta;
		}
	}
	trap->FS_Close(file);
	track = &jarActorPaths[jarPathCount++];
	Q_strncpyz(track->name, base, sizeof(track->name));
	track->count = count;
	track->step = step;
	track->first = jarKeyCount;
	jarKeyCount += count + 1;
	return jarPathCount;
failed:
	trap->FS_Close(file);
	return 0;
}

static qboolean JAR_SceneActorPlay(gentity_t *ent, int taskID, const char *name)
{
	int id = JAR_LoadActorPath(name);
	jarSceneActor_t *actor = &jarActor[ent->s.number];
	if (!id)
		return qfalse;
	actor->path = id;
	actor->pathStart = level.time;
	actor->roffTask = taskID;
	actor->roffEnd = 0;
	VectorCopy(ent->r.currentOrigin, actor->pathOrigin);
	VectorCopy(ent->r.currentAngles, actor->pathAngles);
	ent->r.mIsRoffing = qtrue;
	ent->next_roff_time = level.time + jarActorPaths[id-1].count * jarActorPaths[id-1].step;
	// Byss TIEs are destructible scenery. Preserve authored bounds, health
	// and death targets while making a non-solid flight path shootable.
	if (jarScene.collidableRoffs && !ent->client && ent->takedamage && !ent->r.contents)
		ent->r.contents = CONTENTS_BODY;
	trap->ICARUS_TaskIDSet((sharedEntity_t *)ent, TID_MOVE_NAV, taskID);
	return qtrue;
}

static void JAR_SceneActorPathFrame(gentity_t *ent, jarSceneActor_t *actor)
{
	const jarActorPath_t *path = &jarActorPaths[actor->path-1];
	int elapsed = Com_Clampi(0, path->count * path->step, level.time - actor->pathStart);
	int frame = elapsed / path->step, i;
	const jarActorKey_t *a = &jarActorKeys[path->first + frame];
	const jarActorKey_t *b = frame < path->count ? a + 1 : a;
	float t = (float)(elapsed % path->step) / path->step;
	if (ent->taskID[TID_MOVE_NAV] != actor->roffTask) {
		actor->path = 0;
		ent->r.mIsRoffing = qfalse;
		ent->next_roff_time = 0;
		return;
	}
	for (i = 0; i < 3; ++i) {
		ent->r.currentOrigin[i] = actor->pathOrigin[i] + a->pos[i] + t * (b->pos[i] - a->pos[i]);
		ent->r.currentAngles[i] = actor->pathAngles[i] + a->ang[i] + t * (b->ang[i] - a->ang[i]);
	}
	VectorCopy(ent->r.currentOrigin, ent->s.pos.trBase);
	VectorCopy(ent->r.currentAngles, ent->s.apos.trBase);
	VectorCopy(ent->r.currentAngles, ent->s.angles);
	VectorClear(ent->s.pos.trDelta);
	VectorClear(ent->s.apos.trDelta);
	ent->s.pos.trTime = ent->s.apos.trTime = level.time;
	ent->s.pos.trType = ent->s.apos.trType = frame < path->count ? TR_INTERPOLATE : TR_STATIONARY;
	if (ent->client) {
		VectorCopy(ent->r.currentOrigin, ent->client->ps.origin);
		VectorCopy(ent->r.currentAngles, ent->client->ps.viewangles);
		VectorClear(ent->client->ps.velocity);
		if (ent->NPC)
			ent->NPC->desiredYaw = ent->r.currentAngles[YAW];
	}
	trap->LinkEntity((sharedEntity_t *)ent);
	if (frame == path->count) {
		actor->path = 0;
		ent->r.mIsRoffing = qfalse;
		ent->next_roff_time = 0;
		trap->ICARUS_TaskIDComplete((sharedEntity_t *)ent, TID_MOVE_NAV);
	}
}
