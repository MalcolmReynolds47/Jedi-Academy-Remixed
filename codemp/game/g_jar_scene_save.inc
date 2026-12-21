// Campaign VM half of the server checkpoint. Paired with JAR_ICARUSLoad.
// Entity slots and helper entities are transient. Runtime pointers, host
// cvar handles, filenames outside the mounted game and assets are omitted.
#include "qcommon/jar_checkpoint_stream.h"

#define JAR_CK_SCENE 0x4353434au /* JCSC */
#define JAR_CK_SCENE_VERSION 2
#define JAR_CK_VISUAL (JAR_SCENE_LHAND | JAR_SCENE_RHAND | JAR_SCENE_SKIN | JAR_SCENE_BRIGHT | JAR_SCENE_LEFT_ARM | JAR_SCENE_RADIUS)

typedef struct {
	jarSceneState_t state;
	jarCameraPath_t path;
	float scale;
	char music[MAX_STRING_CHARS];
} jarSceneSnapshot_t;

static int JAR_SceneWord(jarCheckpointStream_t *s, int n)
{
	if (s->src)
		return JAR_CKGet(s);
	JAR_CKPut(s, n);
	return n;
}

static int JAR_SceneLimit(jarCheckpointStream_t *s, int n, int maxValue)
{
	n = JAR_SceneWord(s, n);
	if (n < 0 || n > maxValue) {
		s->ok = 0;
		return 0;
	}
	return n;
}

static void JAR_SceneFloat(jarCheckpointStream_t *s, float *v)
{
	int bits;
	memcpy(&bits, v, sizeof(bits));
	bits = JAR_SceneWord(s, bits);
	memcpy(v, &bits, sizeof(bits));
	if (!(*v >= -1.0e30f && *v <= 1.0e30f))
		s->ok = 0;
}

static void JAR_SceneString(jarCheckpointStream_t *s, char *text, int capacity)
{
	if (s->src)
		JAR_CKGetString(s, text, capacity);
	else
		JAR_CKPutString(s, text, capacity);
}

// Fields are encoded individually. Saved absolute game times use one
// common offset, including an active shot or movie that began at time 0.
// A zero task deadline, in contrast, marks a disabled timer.
#define SC_INT(x) ((x) = JAR_SceneWord(s, (x)))
#define SC_BOOL(x) ((x) = (qboolean)JAR_SceneLimit(s, (x), 1))
#define SC_N(x, maxValue) ((x) = JAR_SceneLimit(s, (x), (maxValue)))
#define SC_FLOAT(x) JAR_SceneFloat(s, &(x))
#define SC_STR(x) JAR_SceneString(s, (x), sizeof(x))
#define SC_TIME(x) do { SC_INT(x); (x) = (int)((unsigned)(x) + offset); } while (0)
#define SC_TIMER(x) do { SC_INT(x); if (x) { (x) = (int)((unsigned)(x) + offset); if (!(x)) (x) = 1; } } while (0)

static void JAR_SceneSaveTrack(jarCheckpointStream_t *s, jarSceneTrack_t *t, unsigned int offset)
{
	SC_FLOAT(t->from);
	SC_FLOAT(t->to);
	SC_TIME(t->start);
	SC_N(t->duration, 3600000);
}

static int JAR_SceneSnapshot(jarCheckpointStream_t *s, jarSceneSnapshot_t *snap, unsigned int offset,
	const int *slotMap, int slots)
{
	jarSceneState_t *state = &snap->state;
	jarCameraPath_t *path = &snap->path;
	int i;
	SC_N(state->flags, JAR_SCENE_MASK);
	SC_INT(state->shot);
	SC_TIME(state->lastFrame);
	SC_INT(state->visualSerial);
	SC_BOOL(state->skipping);
	SC_BOOL(state->collidableRoffs);
	SC_INT(state->skipOwner);
	SC_STR(state->skip);
	if (state->skip[0] && !JAR_ScenePathName(state->skip))
		return 0;
	if (state->skipOwner != ENTITYNUM_NONE) {
		state->skipOwner = JAR_CKMapSlot(state->skipOwner, slotMap, slots);
		if (state->skipOwner < 0) {
			if (state->skip[0])
				return 0;
			state->skipOwner = ENTITYNUM_NONE;
		}
	}
	for (i = 0; i < 3; ++i) {
		JAR_SceneSaveTrack(s, &state->pos[i], offset);
		JAR_SceneSaveTrack(s, &state->angles[i], offset);
	}
	JAR_SceneSaveTrack(s, &state->fov, offset);
	SC_STR(state->follow);
	SC_STR(state->track);
	SC_STR(state->groupTag);
	SC_FLOAT(state->groupZ);
	SC_FLOAT(state->turnSpeed);
	SC_FLOAT(state->trackSpeed);
	SC_FLOAT(state->distance);
	SC_TIME(state->fadeStart);
	SC_N(state->fadeDuration, 3600000);
	SC_TIME(state->shakeStart);
	SC_N(state->shakeDuration, 3600000);
	for (i = 0; i < 4; ++i) {
		SC_FLOAT(state->fadeFrom[i]);
		SC_FLOAT(state->fadeTo[i]);
	}
	SC_FLOAT(state->shake);
	SC_N(state->movie, JAR_SCENE_MOVIES - 1);
	SC_TIME(state->movieStart);
	SC_N(state->movieLength, JAR_ROQ_MAX_MS);
	SC_N(state->pauseMsec, 0x7fffffff);
	SC_TIME(state->voiceStart);
	SC_N(state->voiceLength, 3600000);
	SC_STR(state->voiceKey);
	if (!s->ok || (state->movie && !state->movieLength) ||
		(state->voiceKey[0] && !JAR_ScenePathName(state->voiceKey)))
		return 0;
	if (!state->movie)
		state->movieStart = 0;
	else
		state->durations[state->movie] = state->movieLength;
	SC_FLOAT(snap->scale);
	if (snap->scale < 0.05f || snap->scale > 4.0f)
		return 0;
	SC_BOOL(state->combatMusic);
	if (state->combatMusic) {
		SC_STR(state->oldMusic);
		SC_STR(snap->music);
	}
	// Store the mounted path name and its exact cursor. Resume from
	// authored keys without replaying earlier cuts or FOV notes.
	SC_N(path->count, ARRAY_LEN(path->frames));
	if (path->count) {
		int count = path->count;
		SC_N(path->next, path->count);
		SC_N(path->step, 10000);
		SC_TIME(path->start);
		SC_STR(path->name);
		if (!s->ok || !path->step || !JAR_ScenePathName(path->name))
			return 0;
		if (s->src) {
			char name[MAX_QPATH];
			int next = path->next, start = path->start, step = path->step;
			Q_strncpyz(name, path->name, sizeof(name));
			if (!JAR_ReadCameraPath(path, name) || path->count != count || path->step != step)
				return 0;
			path->next = next;
			path->start = start;
		}
	}
	return s->ok;
}

static void JAR_SceneSavePose(jarCheckpointStream_t *s, jarScenePose_t *pose, unsigned int offset)
{
	SC_N(pose->clip, MAX_TOTALANIMATIONS);
	if (pose->clip) {
		SC_TIME(pose->start);
		SC_N(pose->duration, 3600000);
		SC_BOOL(pose->flip);
	}
}

static int JAR_SceneSaveActor(jarCheckpointStream_t *s, jarSceneActor_t *a, int *visual, unsigned int offset)
{
	int i, pathCount = 0, step = 0;
	char name[MAX_QPATH] = "";
	if (!s->src && a->path) {
		const jarActorPath_t *p;
		if (a->path < 1 || a->path > jarPathCount)
			return 0;
		p = &jarActorPaths[a->path - 1];
		Q_strncpyz(name, p->name, sizeof(name));
		pathCount = p->count;
		step = p->step;
	}
	SC_STR(a->group);
	SC_INT(a->voiceTask);
	SC_TIMER(a->voiceEnd);
	SC_INT(a->roffTask);
	SC_TIMER(a->roffEnd);
	SC_STR(name);
	if (name[0]) {
		SC_N(pathCount, ARRAY_LEN(jarActorKeys));
		SC_N(step, 10000);
		SC_TIME(a->pathStart);
		for (i = 0; i < 3; ++i) {
			SC_FLOAT(a->pathOrigin[i]);
			SC_FLOAT(a->pathAngles[i]);
		}
		if (!s->ok || !JAR_ScenePathName(name))
			return 0;
		if (s->src) {
			// Only warms the immutable level path cache on validation.
			a->path = JAR_LoadActorPath(name);
			if (!a->path || jarActorPaths[a->path - 1].count != pathCount ||
				jarActorPaths[a->path - 1].step != step)
				return 0;
		}
	}
	SC_INT(a->startFrame);
	SC_INT(a->endFrame);
	SC_TIMER(a->nextFrame);
	SC_INT(a->frameTask);
	SC_INT(a->forward);
	SC_INT(a->right);
	SC_BOOL(a->loop);
	SC_BOOL(a->noImpact);
	SC_BOOL(a->safeRemove);
	SC_BOOL(a->scriptBroadcast);
	SC_INT(a->forceButtons);
	SC_INT(a->shaderFrame);
	SC_INT(a->shaderFlags);
	SC_BOOL(a->shaderStopped);
	SC_BOOL(a->noAngles);
	SC_N(*visual, JAR_CK_VISUAL);
	if (!s->src || JAR_CKGet32(s->src + 4) >= 2) {
		JAR_SceneSavePose(s, &a->legs, offset);
		JAR_SceneSavePose(s, &a->torso, offset);
		SC_N(a->gaze, ENTITYNUM_WORLD);
		SC_STR(a->voiceSound);
		if (a->voiceSound[0]) {
			SC_N(a->voiceLength, JAR_ROQ_MAX_MS);
			SC_INT(a->voiceChannel);
			if (!a->voiceLength || !a->voiceEnd || !JAR_ScenePathValid(a->voiceSound) ||
				Q_stricmpn(a->voiceSound, "sound/", 6) ||
				(a->voiceChannel != CHAN_VOICE && a->voiceChannel != CHAN_VOICE_ATTEN &&
				 a->voiceChannel != CHAN_VOICE_GLOBAL))
				return 0;
		}
	}
	return s->ok;
}

static char *JAR_SceneReadString(jarCheckpointStream_t *s, char *prior, qboolean apply)
{
	char text[MAX_STRING_CHARS];
	char *copy;
	int bytes;
	if (!JAR_CKGetString(s, text, sizeof(text)) || !text[0] || !apply)
		return NULL;
	if (prior && !strcmp(prior, text))
		return prior;
	// G_NewString performs editor escape translation. A runtime string
	// has already been processed, and must keep literal slash sequences.
	bytes = (int)strlen(text) + 1;
	copy = (char *)G_Alloc(bytes);
	memcpy(copy, text, bytes);
	return copy;
}

static int JAR_SceneRecord(const gentity_t *ent)
{
	int i;
	static const jarSceneActor_t empty;
	int n = ent->s.number;
	if (!ent->inuse || n < 0 || n >= ENTITYNUM_WORLD ||
		(ent->s.eType == ET_INVISIBLE && (ent->s.time2 == JAR_SCENE_CAMERA_TAG ||
			ent->s.time2 == JAR_SCENE_VISUAL_TAG)))
		return 0;
	if (ent->parms || ent->delayScriptTime || ent->script_targetname ||
		memcmp(&jarActor[n], &empty, sizeof(empty)) || trap->ICARUS_IsInitialized(n))
		return 1;
	for (i = 0; i < NUM_BSETS; ++i)
		if (ent->behaviorSet[i])
			return 1;
	return 0;
}

static int JAR_SceneSaveEntity(jarCheckpointStream_t *s, int oldSlot, int slot, unsigned int offset, qboolean apply,
	const int *slotMap, int slots)
{
	gentity_t *ent = slot >= 0 && (!s->src || apply) ? &g_entities[slot] : NULL;
	jarSceneActor_t actor = {0};
	parms_t parms = {0};
	int visual = 0, i, delayed = 0, hasParms = 0, behaviors = 0;
	if (!s->src) {
		gentity_t *helper = JAR_VisualHelper(oldSlot);
		actor = jarActor[oldSlot];
		visual = helper ? helper->s.frame : 0;
		delayed = ent->delayScriptTime;
		if (ent->parms) {
			hasParms = 1;
			parms = *ent->parms;
		}
		for (i = 0; i < NUM_BSETS; ++i)
			if (ent->behaviorSet[i] && ent->behaviorSet[i][0])
				behaviors |= 1 << i;
		// A custom ROFF with engine-managed notetracks has no reliable
		// seek API. Do not produce a save that would lose its callbacks.
		if (actor.roffEnd && ent->r.mIsRoffing && !actor.path)
			return 0;
	}
	if (!JAR_SceneSaveActor(s, &actor, &visual, offset))
		return 0;
	SC_TIMER(delayed);
	if (slot < 0 && (actor.voiceEnd || actor.roffEnd || actor.path || actor.nextFrame || delayed))
		return 0;
	SC_N(hasParms, 1);
	if (hasParms)
		for (i = 0; i < MAX_PARMS; ++i)
			SC_STR(parms.parm[i]);
	SC_N(behaviors, (1 << NUM_BSETS) - 1);
	if (!s->src) {
		JAR_CKPutString(s, ent->script_targetname, MAX_STRING_CHARS);
		for (i = 0; i < NUM_BSETS; ++i)
			if (behaviors & (1 << i))
				JAR_CKPutString(s, ent->behaviorSet[i], MAX_STRING_CHARS);
	} else {
		char *name = JAR_SceneReadString(s, ent ? ent->script_targetname : NULL, ent ? qtrue : qfalse);
		if (ent)
			ent->script_targetname = name;
		for (i = 0; i < NUM_BSETS; ++i) {
			char *behavior = NULL;
			if (behaviors & (1 << i))
				behavior = JAR_SceneReadString(s, ent ? ent->behaviorSet[i] : NULL, ent ? qtrue : qfalse);
			if (ent)
				ent->behaviorSet[i] = behavior;
		}
		if (s->ok && ent) {
			ent->delayScriptTime = delayed;
			if (hasParms) {
				if (!ent->parms)
					ent->parms = (parms_t *)G_Alloc(sizeof(parms_t));
				*ent->parms = parms;
			} else {
				ent->parms = NULL;
			}
			if (actor.gaze) {
				int target = JAR_CKMapSlot(actor.gaze - 1, slotMap, slots);
				actor.gaze = target + 1;
				actor.gazeEpoch = target >= 0 ? JAR_MP_EntityEpoch(target) : 0;
			}
			jarActor[slot] = actor;
			if (actor.scriptBroadcast)
				ent->r.svFlags |= SVF_BROADCAST;
			if (actor.path) {
				const jarActorPath_t *p = &jarActorPaths[actor.path - 1];
				ent->r.mIsRoffing = qtrue;
				ent->next_roff_time = actor.pathStart + p->count * p->step;
			}
			if (visual)
				JAR_SceneVisual(ent, JAR_CK_VISUAL, visual);
		}
	}
	return s->ok;
}

int JAR_SceneSave(void *out, int capacity)
{
	jarCheckpointStream_t stream, *s = &stream;
	jarSceneSnapshot_t snap;
	char map[MAX_QPATH];
	int i, count = 0;
	if (!JAR_CampaignActive() || level.num_entities > ENTITYNUM_WORLD)
		return 0;
	JAR_CKBegin(s, out, capacity);
	trap->Cvar_VariableStringBuffer("mapname", map, sizeof(map));
	JAR_CKPutString(s, map, sizeof(map));
	JAR_CKPut(s, level.time);
	snap.state = jarScene;
	snap.path = jarCameraPath;
	snap.scale = 1.0f;
	if (jarScene.oldScale[0]) {
		char value[32];
		trap->Cvar_VariableStringBuffer("timescale", value, sizeof(value));
		snap.scale = (float)atof(value);
	}
	if (jarScene.combatMusic)
		trap->GetConfigstring(CS_MUSIC, snap.music, sizeof(snap.music));
	if (!JAR_SceneSnapshot(s, &snap, 0, NULL, 0))
		return 0;
	for (i = 0; i < level.num_entities; ++i)
		count += JAR_SceneRecord(&g_entities[i]);
	JAR_CKPut(s, count);
	for (i = 0; i < level.num_entities; ++i) {
		if (JAR_SceneRecord(&g_entities[i])) {
			if (g_entities[i].s.number != i)
				return 0;
			JAR_CKPut(s, i);
			if (!JAR_SceneSaveEntity(s, i, i, 0, qfalse, NULL, 0))
				return 0;
		}
	}
	return JAR_CKFinish(s, JAR_CK_SCENE, JAR_CK_SCENE_VERSION);
}

static qboolean JAR_SceneRestoreState(jarSceneSnapshot_t *snap)
{
	int i;
	if (snap->state.flags & JAR_SCENE_VIEW) {
		JAR_CameraEnable();
		if (!(jarScene.flags & JAR_SCENE_VIEW))
			return qfalse;
	} else {
		JAR_CameraDisable();
	}
	snap->state.cameraNum = jarScene.cameraNum;
	JAR_SceneRetireMarks(qtrue);
	// Rebuild helper slots instead of persisting their entity numbers.
	for (i = 0; i < level.num_entities; ++i) {
		gentity_t *helper = JAR_VisualHelper(i);
		if (helper)
			G_FreeEntity(helper);
		if (jarActor[i].path) {
			g_entities[i].r.mIsRoffing = qfalse;
			g_entities[i].next_roff_time = 0;
		}
	}
	memset(jarActor, 0, sizeof(jarActor));
	JAR_SceneTimeScale(1.0f);
	if (jarScene.combatMusic && !snap->state.combatMusic)
		trap->SetConfigstring(CS_MUSIC, jarScene.oldMusic);
	jarScene = snap->state;
	JAR_SceneBoundary();
	jarCameraPath = snap->path;
	JAR_SceneTimeScale(snap->scale);
	if (jarScene.combatMusic)
		trap->SetConfigstring(CS_MUSIC, snap->music);
	trap->Cvar_Set(JAR_SCENE_PAUSE_MS, va("%d", jarScene.pauseMsec));
	trap->Cvar_Set(JAR_SCENE_PAUSED, jarScene.movie ? "1" : "0");
	return qtrue;
}

static qboolean JAR_SceneDecode(const void *src, int bytes, const int *slotMap, int slots,
	qboolean live, qboolean apply)
{
	jarCheckpointStream_t stream, *s = &stream;
	jarSceneSnapshot_t snap;
	char map[MAX_QPATH], expected[MAX_QPATH];
	unsigned int offset;
	unsigned char seen[ENTITYNUM_WORLD] = {0};
	int prior = -1, count, i;
	if (!JAR_CampaignActive() || slots < 0 || slots > MAX_GENTITIES ||
		(!JAR_CKOpen(s, src, bytes, JAR_CK_SCENE, JAR_CK_SCENE_VERSION) &&
		 !JAR_CKOpen(s, src, bytes, JAR_CK_SCENE, 1)))
		return qfalse;
	trap->Cvar_VariableStringBuffer("mapname", expected, sizeof(expected));
	if (!JAR_CKGetString(s, map, sizeof(map)) || !map[0] || Q_stricmp(map, expected))
		return qfalse;
	offset = (unsigned)level.time - (unsigned)JAR_CKGet(s);
	memset(&snap, 0, sizeof(snap));
	if (!JAR_SceneSnapshot(s, &snap, offset, slotMap, slots))
		return qfalse;
	if (live && snap.state.skipOwner != ENTITYNUM_NONE &&
		(snap.state.skipOwner >= level.num_entities || !g_entities[snap.state.skipOwner].inuse))
		return qfalse;
	count = JAR_CKCount(s, ENTITYNUM_WORLD);
	if (!s->ok || (apply && !JAR_SceneRestoreState(&snap)))
		return qfalse;
	for (i = 0; i < count; ++i) {
		int oldSlot = JAR_CKCount(s, ENTITYNUM_WORLD - 1);
		int slot = JAR_CKMapSlot(oldSlot, slotMap, slots);
		if (!s->ok || oldSlot <= prior)
			return qfalse;
		prior = oldSlot;
		if (slot >= 0) {
			if (seen[slot] || (live && (slot >= level.num_entities ||
				!g_entities[slot].inuse || g_entities[slot].s.number != slot)))
				return qfalse;
			seen[slot] = 1;
		}
		if (!JAR_SceneSaveEntity(s, oldSlot, slot, offset, apply, slotMap, slots))
			return qfalse;
	}
	if (!s->ok || s->pos != s->size)
		return qfalse;
	if (apply) {
		JAR_CameraUpdate();
		JAR_SceneSend(-1);
		trap->SendServerCommand(-1, "jar_voice_stop");
		JAR_SceneResumeLines(-1);
		if (jarScene.voiceKey[0] && level.time < jarScene.voiceStart + jarScene.voiceLength)
			JAR_SceneSendVoice(-1);
		else
			trap->SendServerCommand(-1, "jar_speech 0 0 -");
		jarScene.dirty = qfalse;
	}
	return qtrue;
}

qboolean JAR_SceneLoad(const void *src, int bytes, const int *slotMap, int numSlots, qboolean validateOnly)
{
	// First pass permits planned slots while the world is being reconciled.
	// Before applying anything, recheck against live slot assignments.
	if (!JAR_SceneDecode(src, bytes, slotMap, numSlots, validateOnly ? qfalse : qtrue, qfalse))
		return qfalse;
	return validateOnly ? qtrue : JAR_SceneDecode(src, bytes, slotMap, numSlots, qtrue, qtrue);
}

#undef SC_INT
#undef SC_BOOL
#undef SC_N
#undef SC_FLOAT
#undef SC_STR
#undef SC_TIME
#undef SC_TIMER
#undef JAR_CK_VISUAL
#undef JAR_CK_SCENE
#undef JAR_CK_SCENE_VERSION
