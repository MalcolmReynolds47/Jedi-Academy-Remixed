// Included by mp_campaign_scene.c. The virtual filesystem supplies a
// two-frame ROFF in memory for both a camera and a moving actor.
static char sceneMap[64] = "mission";
static char sceneScale[32] = "1.25";
static char sceneMusic[MAX_STRING_CHARS] = "action";
static size_t sceneAllocated;

void *G_Alloc(int bytes)
{
	static union { void *aligned; unsigned char data[8192]; } pool;
	void *p = &pool.data[sceneAllocated];
	sceneAllocated += (bytes + 7) & ~7;
	assert(sceneAllocated <= sizeof(pool));
	return p;
}

static void SceneGetCvar(const char *name, char *out, int size)
{
	assert(!strcmp(name, "mapname") || !strcmp(name, "timescale"));
	Q_strncpyz(out, !strcmp(name, "mapname") ? sceneMap : sceneScale, size);
}
static void SceneSetCvar(const char *name, const char *value)
{
	if (!strcmp(name, "timescale"))
		Q_strncpyz(sceneScale, value, sizeof(sceneScale));
	else
		Set(name, value);
}
static void SceneGetConfig(int id, char *out, int size)
{
	assert(id == CS_MUSIC);
	Q_strncpyz(out, sceneMusic, size);
}
static void SceneSetConfig(int id, const char *value)
{
	assert(id == CS_MUSIC);
	Q_strncpyz(sceneMusic, value, sizeof(sceneMusic));
}

static void Checkpoint(void)
{
	static int map[MAX_GENTITIES];
	static parms_t parameters;
	int i, n, old, current, before;
	gentity_t *actor;
	float delta = 20.0f;
	unsigned char *bytes;
	memset(g_entities, 0, (MAX_CLIENTS + 32) * sizeof(*g_entities));
	Setup();
	imports.Cvar_VariableStringBuffer = SceneGetCvar;
	imports.Cvar_Set = SceneSetCvar;
	imports.GetConfigstring = SceneGetConfig;
	imports.SetConfigstring = SceneSetConfig;
	actor = G_TrySpawn();
	old = actor->s.number;
	actor->r.currentOrigin[0] = 80;
	actor->parms = &parameters;
	strcpy(parameters.parm[0], "-2");
	strcpy(parameters.parm[15], "final");
	actor->behaviorSet[BSET_DELAYED] = "mission/later";
	actor->behaviorSet[BSET_DEATH] = "mission/death";
	actor->delayScriptTime = level.time + 600;
	actor->script_targetname = "actor";
	JAR_SceneGroup(actor, "cameraGroup");
	JAR_SceneVisual(actor, JAR_SCENE_BRIGHT, JAR_SCENE_BRIGHT);
	JAR_CameraEnable();
	JAR_SceneCamera("move 0 0 0 0");
	memset(blob, 0, sizeof(blob));
	memcpy(blob, "ROFF", 4);
	blob[4] = 2; blob[8] = 2; blob[12] = 50;
	memcpy(blob + 20, &delta, sizeof(delta));
	memcpy(blob + 52, &delta, sizeof(delta));
	length = 84;
	assert(JAR_LoadCameraPath("camera"));
	assert(JAR_SceneActorPlay(actor, 106, "flight"));
	jarActor[old].voiceTask = 107;
	jarActor[old].voiceEnd = level.time + 500;
	jarActor[old].voiceLength = 500;
	jarActor[old].voiceChannel = CHAN_VOICE_GLOBAL;
	strcpy(jarActor[old].voiceSound, "sound/chars/actor/speech");
	jarActor[old].legs.clip = BOTH_SIT2 + 1;
	jarActor[old].legs.start = level.time;
	jarActor[old].torso.clip = BOTH_STAND1_TALK2 + 1;
	jarActor[old].torso.start = level.time;
	jarActor[old].torso.duration = 800;
	jarActor[old].gaze = 2;
	jarActor[old].noImpact = qtrue;
	jarActor[old].scriptBroadcast = qtrue;
	jarScene.combatMusic = qtrue;
	strcpy(jarScene.oldMusic, "explore");
	jarScene.flags |= JAR_SCENE_LOCK;
	jarScene.pauseMsec = 321;
	jarScene.skipOwner = 1;
	strcpy(jarScene.skip, "mission/skip");
	strcpy(jarScene.voiceKey, "speech");
	jarScene.voiceStart = level.time;
	jarScene.voiceLength = 500;
	jarScene.movie = 1;
	jarScene.movieStart = level.time;
	jarScene.movieLength = 1000;
	jarScene.fadeStart = level.time;
	jarScene.fadeDuration = 600;
	JAR_SceneTimeScale(0.5f);
	level.time += 25;
	JAR_SceneFrame();
	assert(jarCameraPath.next == 1);
	n = JAR_SceneSave(NULL, 0);
	assert(n > 16);
	bytes = malloc(n);
	assert(bytes && !JAR_SceneSave(bytes, n - 1) && JAR_SceneSave(bytes, n) == n);
	JAR_SceneShutdown();
	assert(!strcmp(sceneScale, "1.25"));

	// Reassign all player/actor slots and restart on a different clock.
	memset(g_entities, 0, (MAX_CLIENTS + 32) * sizeof(*g_entities));
	Setup();
	imports.Cvar_Set = SceneSetCvar;
	level.time = 7500;
	strcpy(sceneMusic, "explore");
	G_TrySpawn();
	actor = G_TrySpawn();
	current = actor->s.number;
	actor->behaviorSet[BSET_SPAWN] = "should_be_cleared";
	for (i = 0; i < MAX_GENTITIES; ++i)
		map[i] = -1;
	map[0] = 0;
	map[1] = 2;
	map[2] = 1;
	before = commands;
	assert(!JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qtrue));
	map[old] = current;
	map[2] = 2;
	assert(!JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qtrue));
	map[2] = 1;
	strcpy(sceneMap, "other");
	assert(!JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qfalse));
	strcpy(sceneMap, "mission");
	assert(!JAR_SceneLoad(bytes, n - 1, map, MAX_GENTITIES, qfalse));
	bytes[n - 1] ^= 1;
	assert(!JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qfalse));
	bytes[n - 1] ^= 1;
	length = 0;
	assert(!JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qtrue));
	length = 84;
	assert(JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qtrue));
	assert(!JAR_SceneActive() && !actor->parms && !sceneAllocated && before == commands);
	assert(JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qfalse));
	assert(JAR_SceneActive() && jarScene.skipOwner == 2 && commands == before + 4);
	assert(jarActor[current].legs.start == 7475 && jarActor[current].legs.clip == BOTH_SIT2 + 1);
	assert(jarActor[current].torso.start == 7475 && jarActor[current].torso.duration == 800);
	assert(jarActor[current].gaze == 3 && jarActor[current].gazeEpoch == JAR_MP_EntityEpoch(2));
	assert(!strcmp(jarActor[current].voiceSound, "sound/chars/actor/speech"));
	assert(filmHold && filmPausedMs == 321 && jarScene.movieStart == 7475);
	assert(jarScene.fadeStart == 7475 && jarScene.fadeDuration == 600);
	assert(jarCameraPath.next == 1 && jarCameraPath.start == 7475);
	assert(JAR_TrackAt(&jarScene.pos[0], level.time) == 10);
	assert(!strcmp(sceneScale, "0.5") && !strcmp(sceneMusic, "action"));
	assert(!strcmp(actor->script_targetname, "actor") && !actor->behaviorSet[BSET_SPAWN]);
	assert(!strcmp(actor->behaviorSet[BSET_DELAYED], "mission/later"));
	assert(!strcmp(actor->behaviorSet[BSET_DEATH], "mission/death"));
	assert(actor->delayScriptTime == 8075 && !strcmp(actor->parms->parm[0], "-2"));
	assert(!strcmp(actor->parms->parm[15], "final") && actor->next_roff_time == 7575);
	assert(JAR_VisualHelper(current) && JAR_VisualHelper(current)->s.frame == JAR_SCENE_BRIGHT);
	assert((actor->r.svFlags & SVF_BROADCAST) && !strcmp(jarActor[current].group, "cameraGroup"));
	assert(jarActor[current].noImpact && jarActor[current].voiceEnd == 7975);
	assert(strstr(message, "jar_speech 7475 500 speech"));
	// These IDs are rebound by the engine half of the checkpoint.
	actor->taskID[TID_MOVE_NAV] = 106;
	actor->taskID[TID_CHAN_VOICE] = 107;
	level.time += 75;
	JAR_SceneFrame();
	assert(actor->r.currentOrigin[0] == 120 && lastComplete == 106);
	// Actors finish both offsets. SP's camera stops moving as the last key begins.
	assert(jarCameraPath.next == 2 && JAR_TrackAt(&jarScene.pos[0], level.time) == 20);
	level.time += 400;
	JAR_SceneFrame();
	assert(lastComplete == 107 && filmHold);
	level.time += 500;
	JAR_SceneFrame();
	assert(!filmHold && filmPausedMs == 1321);
	JAR_SceneShutdown();
	assert(!strcmp(sceneScale, "1.25"));
	campaign = qfalse;
	assert(!JAR_SceneSave(NULL, 0) && !JAR_SceneLoad(bytes, n, map, MAX_GENTITIES, qtrue));
	campaign = qtrue;
	free(bytes);
}
