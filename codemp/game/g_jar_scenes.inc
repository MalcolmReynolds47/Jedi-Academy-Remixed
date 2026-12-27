// Server-authoritative campaign cinematics and ICARUS task completion.
// Included only by g_ICARUScb.c. A single invisible entity carries the
// interpolated shot, including its visibility origin. Reliable commands
// describe infrequent scene changes and can be replayed to a late joiner.
#include "g_jar_scenes.h"
#include "g_jar_sandbox.h"
#include "jar_scene_media.h"
#include "qcommon/jar_cinematics.h"

typedef struct {
	float from, to;
	int start, duration;
} jarSceneTrack_t;

typedef struct {
	vec3_t origin, angles;
	int note, count;
} jarSceneFrame_t;

typedef struct {
	int count, step, start, next;
	char name[MAX_QPATH];
	jarSceneFrame_t frames[2048];
	char notes[128][96];
} jarCameraPath_t;

typedef struct {
	int clip, start, duration;
	qboolean flip;
} jarScenePose_t;

typedef struct {
	char group[MAX_QPATH];
	jarScenePose_t legs, torso;
	int gaze;
	unsigned gazeEpoch;
	int voiceTask, voiceEnd;
	int voiceLength, voiceChannel;
	char voiceSound[MAX_QPATH];
	int roffTask, roffEnd, path, pathStart;
	vec3_t pathOrigin, pathAngles;
	int startFrame, endFrame, nextFrame, frameTask;
	int forward, right;
	qboolean loop, noImpact, safeRemove, scriptBroadcast;
	int forceButtons, visual;
	int shaderFrame, shaderFlags;
	qboolean shaderStopped, noAngles;
} jarSceneActor_t;

typedef struct {
	int flags, shot, lastFrame, visualSerial;
	qboolean dirty, skipping, collidableRoffs;
	int cameraNum, skipOwner;
	char skip[MAX_QPATH];
	jarSceneTrack_t pos[3], angles[3], fov;
	char follow[MAX_QPATH], track[MAX_QPATH], groupTag[MAX_QPATH];
	float groupZ, turnSpeed, trackSpeed, distance;
	int fadeStart, fadeDuration, shakeStart, shakeDuration;
	vec4_t fadeFrom, fadeTo;
	float shake;
	int movie, movieStart, movieLength, pauseMsec;
	int voiceStart, voiceLength;
	char voiceKey[MAX_QPATH];
	char oldScale[32], oldMusic[MAX_STRING_CHARS];
	qboolean combatMusic;
	int durations[JAR_SCENE_MOVIES];
} jarSceneState_t;

static jarSceneState_t jarScene;

// Votes and playback speed belong to the connected party. Keep both
// outside the serialized scene, including on restores in the same map.
static unsigned jarSceneGeneration;
static int jarSceneAdvanceUntil;
static int jarSceneEntryUntil;
unsigned JAR_SceneGeneration(void) { return jarSceneGeneration; }
qboolean JAR_SceneAdvancing(void) { return jarSceneAdvanceUntil != 0 ? qtrue : qfalse; }

void JAR_SceneCancelAdvance(void)
{
	if (jarSceneAdvanceUntil || jarSceneEntryUntil)
		trap->Cvar_Set(JAR_SCENE_FAST, "0");
	jarSceneEntryUntil = 0;
	jarSceneAdvanceUntil = 0;
}

static void JAR_SceneBoundary(void)
{
	++jarSceneGeneration;
	jarScene.skipping = qfalse;
	JAR_SceneCancelAdvance();
}
static jarCameraPath_t jarCameraPath;
static jarSceneActor_t jarActor[MAX_GENTITIES];

#include "g_jar_scene_poses.inc"

static float JAR_TrackAt(const jarSceneTrack_t *t, int now)
{
	float f = t->duration > 0 ? Com_Clamp(0.0f, 1.0f, (float)(now - t->start) / t->duration) : 1.0f;
	return t->from + f * (t->to - t->from);
}

static void JAR_TrackSet(jarSceneTrack_t *t, float from, float to, int start, float duration)
{
	t->from = from;
	t->to = to;
	t->start = start;
	t->duration = (int)Com_Clamp(0.0f, 3600000.0f, duration);
}

static float JAR_PanDelta(float a, float b, float direction)
{
	float delta = AngleNormalize180(b - a);
	if (direction > 0.0f && delta < 0.0f)
		delta += 360.0f;
	else if (direction < 0.0f && delta > 0.0f)
		delta -= 360.0f;
	return delta;
}

static qboolean JAR_ScenePathValid(const char *s)
{
	const char *p;
	if (!s || !s[0] || s[0] == '/' || strstr(s, "//"))
		return qfalse;
	for (p = s; *p; ++p) {
		if (!((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') ||
			(*p >= 'a' && *p <= 'z') || *p == '_' || *p == '-' || *p == '/'))
			return qfalse;
	}
	return qtrue;
}

static qboolean JAR_ScenePathName(const char *s)
{
	return JAR_ScenePathValid(s) && strlen(s) < MAX_QPATH - 13 ? qtrue : qfalse;
}

#include "g_jar_scene_paths.inc"

static int JAR_ReadMedia(void *file, void *data, int length)
{
	return trap->FS_Read(data, length, *(fileHandle_t *)file);
}

static int JAR_MediaLength(const char *path, qboolean movie)
{
	fileHandle_t file = 0;
	jarMediaStream_t input;
	int result = 0;
	input.remaining = trap->FS_Open(path, &file, FS_READ);
	if (file && input.remaining > 0 && input.remaining <= (movie ? 96 : 12) * 1024 * 1024) {
		input.file = &file;
		input.read = JAR_ReadMedia;
		input.pos = input.used = 0;
		result = movie ? JAR_RoQDuration(&input) : JAR_VoiceDuration(&input);
	}
	if (file)
		trap->FS_Close(file);
	return result;
}

static void JAR_SceneMovie(const char *name)
{
	int id;
	char base[MAX_QPATH], path[MAX_QPATH];
	const char *slash = strrchr(name, '/');
	COM_StripExtension(slash ? slash + 1 : name, base, sizeof(base));
	for (id = 1; id < JAR_SCENE_MOVIES; ++id) {
		if (!Q_stricmp(base, jarSceneMovie[id]))
			break;
	}
	if (id == JAR_SCENE_MOVIES || jarScene.movie)
		return;
	if (!jarScene.durations[id]) {
		Com_sprintf(path, sizeof(path), "video/%s.roq", jarSceneMovie[id]);
		jarScene.durations[id] = JAR_MediaLength(path, qtrue);
	}
	if (!jarScene.durations[id]) {
		Com_Printf("Campaign movie %s is unavailable, continuing the script.\n", jarSceneMovie[id]);
		return;
	}
	JAR_SceneBoundary();
	jarScene.movie = id;
	jarScene.movieStart = level.time;
	jarScene.movieLength = id == JAR_TITLE_MOVIE ? JAR_TITLE_END_MS : jarScene.durations[id];
	jarScene.dirty = qtrue;
	trap->Cvar_Set(JAR_SCENE_PAUSED, "1");
}

static void JAR_SceneMovieEnd(void)
{
	if (!jarScene.movie)
		return;
	jarScene.pauseMsec += level.time - jarScene.movieStart;
	JAR_SceneBoundary();
	jarScene.movie = jarScene.movieStart = jarScene.movieLength = 0;
	trap->Cvar_Set(JAR_SCENE_PAUSE_MS, va("%d", jarScene.pauseMsec));
	trap->Cvar_Set(JAR_SCENE_PAUSED, "0");
	jarScene.dirty = qtrue;
}

// Store the complete camera path as relative keys. Advance using authored
// frame times, even if several keys elapse in a single server frame.
static qboolean JAR_ReadCameraPath(jarCameraPath_t *out, const char *name)
{
	char path[MAX_QPATH];
	fileHandle_t file = 0;
	unsigned char header[20], frame[32];
	int size, i, j, count, step, notes;
	out->count = 0;
	if (!JAR_ScenePathName(name))
		return qfalse;
	Com_sprintf(path, sizeof(path), "scripts/%s.rof", name);
	size = trap->FS_Open(path, &file, FS_READ);
	if (!file)
		return qfalse;
	if (size < 20 || trap->FS_Read(header, 20, file) != 20 ||
		memcmp(header, "ROFF", 4) || JAR_MediaUInt(header + 4) != 2)
		goto failed;
	count = (int)JAR_MediaUInt(header + 8);
	step = (int)JAR_MediaUInt(header + 12);
	notes = (int)JAR_MediaUInt(header + 16);
	if (count < 1 || count > (int)ARRAY_LEN(out->frames) ||
		step < 1 || step > 10000 || notes < 0 || notes > (int)ARRAY_LEN(out->notes) ||
		size < 20 + count * 32)
		goto failed;
	for (i = 0; i < count; ++i) {
		jarSceneFrame_t *f = &out->frames[i];
		if (trap->FS_Read(frame, sizeof(frame), file) != sizeof(frame))
			goto failed;
		for (j = 0; j < 6; ++j) {
			unsigned int bits = JAR_MediaUInt(frame + j * 4);
			float value;
			memcpy(&value, &bits, sizeof(value));
			if (!(value >= -1000000.0f && value <= 1000000.0f))
				goto failed;
			if (j < 3)
				f->origin[j] = value;
			else
				f->angles[j-3] = j == 5 ? -value : value;
		}
		f->note = (int)JAR_MediaUInt(frame + 24);
		f->count = (int)JAR_MediaUInt(frame + 28);
		if (f->count < 0 || f->count > notes ||
			(f->count && (f->note < 0 || f->note > notes - f->count)))
			goto failed;
	}
	for (i = 0; i < notes; ++i) {
		char *text = out->notes[i];
		for (j = 0; j < (int)sizeof(out->notes[i]); ++j) {
			if (trap->FS_Read(text + j, 1, file) != 1)
				goto failed;
			if (!text[j])
				break;
		}
		if (j == (int)sizeof(out->notes[i]))
			goto failed;
	}
	trap->FS_Close(file);
	out->next = 0;
	out->count = count;
	out->step = step;
	out->start = level.time;
	Q_strncpyz(out->name, name, sizeof(out->name));
	return qtrue;
failed:
	trap->FS_Close(file);
	return qfalse;
}

static qboolean JAR_LoadCameraPath(const char *name)
{
	if (!JAR_ReadCameraPath(&jarCameraPath, name))
		return qfalse;
	jarScene.follow[0] = jarScene.track[0] = '\0';
	return qtrue;
}

static void JAR_CameraPathAdvance(void)
{
	while (jarCameraPath.next < jarCameraPath.count) {
		int i, cut = 0, start = jarCameraPath.start + jarCameraPath.next * jarCameraPath.step;
		jarSceneFrame_t *f = &jarCameraPath.frames[jarCameraPath.next];
		if (start > level.time)
			break;
		for (i = 0; i < f->count; ++i) {
			const char *note = jarCameraPath.notes[f->note + i];
			float a, b, duration;
			if (!Q_stricmpn(note, "cut", 3)) {
				cut = 1;
				++jarScene.shot;
				note += 3;
				while (*note == ' ')
					++note;
			}
			if (sscanf(note, "fovzoom %f %f %f", &a, &b, &duration) == 3)
				JAR_TrackSet(&jarScene.fov, a, b, start, duration);
			else if (sscanf(note, "fov %f", &a) == 1)
				JAR_TrackSet(&jarScene.fov, a, a, start, 0);
		}
		for (i = 0; i < 3; ++i) {
			float p = JAR_TrackAt(&jarScene.pos[i], start);
			float a = JAR_TrackAt(&jarScene.angles[i], start);
			// CGCam_StopRoff clears movement on the last frame while the
			// pan still finishes. Keep the last reached position so the
			// next command starts there, including after a checkpoint.
			const float dest = jarCameraPath.next + 1 == jarCameraPath.count ? p : p + f->origin[i];
			JAR_TrackSet(&jarScene.pos[i], p, dest, start, cut ? 0 : jarCameraPath.step);
			JAR_TrackSet(&jarScene.angles[i], a, a + f->angles[i], start, cut ? 0 : jarCameraPath.step);
		}
		++jarCameraPath.next;
	}
}

static void JAR_CameraDestroy(void)
{
	int n = jarScene.cameraNum;
	jarScene.cameraNum = ENTITYNUM_NONE;
	if (n >= level.maxclients && n < level.num_entities && g_entities[n].inuse &&
		g_entities[n].s.time2 == JAR_SCENE_CAMERA_TAG)
		G_FreeEntity(&g_entities[n]);
}

// SP touches the entrance at 1900 ms, steps each link of a
// runner chain every 50 ms and draws the first frame at 2100 ms.
enum { SP_FIRST_VIEW_MS = 2100, SP_ENTRY_MS = 1900, SP_STEP_MS = 50 };
static int jarEntryTime, jarEntryFrame;
static int jarFirstViewTime;
static qboolean jarWaitForTouch;

void JAR_SceneMissionStart(qboolean touchStart)
{
	jarFirstViewTime = -1;
	jarEntryTime = level.time;
	jarEntryFrame = level.framenum;
	jarWaitForTouch = touchStart;
}

// A newly spawned SP actor starts with lastShotTime == 0. The weapon
// remains ready through the first three seconds of the mission clock.
qboolean JAR_SceneOpeningAim(void)
{
	return (jarScene.flags & JAR_SCENE_VIEW) && jarFirstViewTime >= 0 &&
		level.time - jarFirstViewTime < 3000 - SP_FIRST_VIEW_MS;
}

static int JAR_CameraCommandTime(void)
{
	// All camera commands before that render see the same cg.time of zero.
	return level.time <= jarFirstViewTime ? jarFirstViewTime - SP_FIRST_VIEW_MS : level.time;
}

static void JAR_CameraEnable(void)
{
	gentity_t *camera;
	int i, initialMs = 0;
	if (jarScene.flags & JAR_SCENE_VIEW)
		return;
	camera = G_TrySpawn();
	if (!camera)
		return;
	camera->classname = "jar_scene_camera";
	camera->s.eType = ET_INVISIBLE;
	const int steps = level.framenum - jarEntryFrame;
	if (jarEntryTime >= 0 && level.time - jarEntryTime <= FRAMETIME &&
		steps >= 0 && steps <= (SP_FIRST_VIEW_MS - SP_ENTRY_MS) / SP_STEP_MS &&
		!JAR_CampaignRestoring())
	{
		if (!jarScene.movie)
			initialMs = SP_FIRST_VIEW_MS - SP_ENTRY_MS - steps * SP_STEP_MS;
		jarFirstViewTime = level.time + initialMs;
		// Standing actors have the same head start on their first idle.
		for (i = level.maxclients; i < level.num_entities; ++i)
		{
			gentity_t *actor = &g_entities[i];
			if (actor->inuse && JAR_ScenePerformer(actor) && actor->client->idleTime <= level.time)
			{
				// SP actors placed above the floor begin their idle clock
				// on the 1600 ms landing tick. Those already on the ground
				// have been idle since the level started.
				const float fall = actor->s.origin[2] - actor->r.currentOrigin[2];
				const int landed = fall > 8.0f && actor->client->ps.groundEntityNum != ENTITYNUM_NONE;
				actor->client->idleTime = JAR_CameraCommandTime() + (landed ? 1600 : 0);
			}
		}
	}
	jarEntryTime = -1;
	camera->s.time = JAR_CameraCommandTime();
	camera->s.time2 = JAR_SCENE_CAMERA_TAG;
	camera->r.svFlags = SVF_BROADCAST | SVF_PORTAL;
	camera->r.contents = 0;
	jarScene.cameraNum = camera->s.number;
	JAR_SceneBoundary();
	jarScene.flags |= JAR_SCENE_VIEW;
	if (initialMs)
	{
		// Run ordinary simulation ticks between packets. The opening
		// stays interactive and speech and skip voting remain active.
		jarSceneEntryUntil = jarFirstViewTime;
		trap->Cvar_Set(JAR_SCENE_FAST, "1");
	}
	trap->Cvar_Set(JAR_SCENE_FILMING, "1");
	++jarScene.shot;
	jarScene.follow[0] = jarScene.track[0] = '\0';
	jarScene.distance = 0.0f;
	jarCameraPath.count = 0;
	// SP initializes the camera at map load. Enabling it resets the
	// lens and bars, leaving position and orientation for the script.
	// A shot with MOVE but no PAN must not inherit the leader's yaw.
	JAR_TrackSet(&jarScene.fov, 90.0f, 90.0f, level.time, 0);
	jarScene.dirty = qtrue;
}

static void JAR_CameraDisable(void)
{
	if (jarScene.flags & JAR_SCENE_VIEW) {
		JAR_SceneBoundary();
		trap->Cvar_Set(JAR_SCENE_FILMING, "0");
	}
	JAR_CameraDestroy();
	jarScene.flags &= ~JAR_SCENE_VIEW;
	jarScene.skip[0] = '\0';
	jarScene.follow[0] = jarScene.track[0] = '\0';
	jarScene.distance = 0.0f;
	jarCameraPath.count = 0;
	jarScene.dirty = qtrue;
}

static qboolean JAR_SceneEmpty(const char *text)
{
	return !text || !*text || !Q_stricmp(text, "NULL") || !Q_stricmp(text, "none");
}

void JAR_SceneGroup(gentity_t *actor, const char *group)
{
	if (JAR_CampaignActive() && actor && actor->s.number >= 0 && actor->s.number < ENTITYNUM_WORLD)
		Q_strncpyz(jarActor[actor->s.number].group, JAR_SceneEmpty(group) ? "" : group, MAX_QPATH);
}

static gentity_t *JAR_SceneTarget(const char *name)
{
	gentity_t *target;
	if (JAR_SceneEmpty(name))
		return NULL;
	if (!Q_stricmp(name, "player"))
		return JAR_CampaignLeader();
	target = G_Find(NULL, FOFS(targetname), name);
	return target ? target : G_Find(NULL, FOFS(script_targetname), name);
}

static qboolean JAR_CameraFocus(vec3_t center)
{
	int i, count = 0;
	VectorClear(center);
	for (i = 0; i < level.num_entities; ++i) {
		gentity_t *ent = &g_entities[i];
		if (!ent->inuse || !jarActor[i].group[0] || Q_stricmp(jarActor[i].group, jarScene.follow))
			continue;
		VectorAdd(center, ent->r.currentOrigin, center);
		if (ent->client)
			center[2] += ent->client->ps.viewheight;
		++count;
	}
	if (!count) {
		gentity_t *target = JAR_SceneTarget(jarScene.follow);
		if (!target)
			return qfalse;
		VectorCopy(target->r.currentOrigin, center);
		if (target->client)
			center[2] += target->client->ps.viewheight;
	} else {
		VectorScale(center, 1.0f / count, center);
	}
	if (jarScene.groupTag[0]) {
		vec3_t offset;
		if (TAG_GetOrigin(NULL, jarScene.groupTag, offset))
			VectorAdd(center, offset, center);
	}
	center[2] += jarScene.groupZ;
	return qtrue;
}

static void JAR_CameraUpdate(void)
{
	int i;
	float dt = Com_Clamp(0.0f, 0.2f, 0.001f * (level.time - jarScene.lastFrame));
	gentity_t *camera;
	vec3_t angles, origin, focus;
	if (!(jarScene.flags & JAR_SCENE_VIEW))
		return;
	if (jarScene.cameraNum < level.maxclients || jarScene.cameraNum >= level.num_entities ||
		!g_entities[jarScene.cameraNum].inuse || g_entities[jarScene.cameraNum].s.time2 != JAR_SCENE_CAMERA_TAG) {
		JAR_CameraDisable();
		return;
	}
	camera = &g_entities[jarScene.cameraNum];
	JAR_CameraPathAdvance();
	for (i = 0; i < 3; ++i) {
		origin[i] = JAR_TrackAt(&jarScene.pos[i], level.time);
		angles[i] = JAR_TrackAt(&jarScene.angles[i], level.time);
	}
	if (jarScene.track[0]) {
		gentity_t *next = JAR_SceneTarget(jarScene.track);
		if (next) {
			vec3_t diff;
			float remaining;
			VectorSubtract(next->r.currentOrigin, origin, diff);
			remaining = VectorNormalize(diff);
			if (jarScene.trackSpeed <= 0.0f || remaining <= dt * jarScene.trackSpeed) {
				VectorCopy(next->r.currentOrigin, origin);
				if (next->target && next->target[0])
					Q_strncpyz(jarScene.track, next->target, sizeof(jarScene.track));
			} else {
				VectorMA(origin, dt * jarScene.trackSpeed, diff, origin);
			}
			for (i = 0; i < 3; ++i)
				JAR_TrackSet(&jarScene.pos[i], origin[i], origin[i], level.time, 0);
		}
	}
	if (jarScene.follow[0] && JAR_CameraFocus(focus)) {
		vec3_t dir, goal;
		VectorSubtract(focus, origin, dir);
		if (VectorNormalize(dir) > 0.001f) {
			vectoangles(dir, goal);
			for (i = 0; i < 2; ++i) {
				float delta = AngleNormalize180(goal[i] - angles[i]);
				if (jarScene.turnSpeed > 0.0f) {
					float step = dt * jarScene.turnSpeed;
					delta = Com_Clamp(-step, step, delta);
				}
				angles[i] += delta;
				JAR_TrackSet(&jarScene.angles[i], angles[i], angles[i], level.time, 0);
			}
			if (jarScene.distance > 0.0f)
				VectorMA(focus, -jarScene.distance, dir, origin);
		}
	}
	// time2 identifies this helper. frame is a shot serial: do not
	// interpolate through walls on a hard cut or after slot reuse.
	camera->s.frame = jarScene.shot & 65535;
	camera->s.speed = Com_Clamp(1.0f, 160.0f, JAR_TrackAt(&jarScene.fov, level.time));
	VectorCopy(origin, camera->s.origin2);
	VectorCopy(angles, camera->s.angles2);
	VectorCopy(origin, camera->r.currentOrigin);
	trap->LinkEntity((sharedEntity_t *)camera);
}

static void JAR_SceneCamera(const char *data)
{
	float a[9];
	char name[MAX_QPATH];
	int i;
	if (!strcmp(data, "enable")) {
		JAR_CameraEnable();
	} else if (!strcmp(data, "disable")) {
		JAR_CameraDisable();
	} else if (sscanf(data, "move %f %f %f %f", a, a+1, a+2, a+3) == 4) {
		jarCameraPath.count = 0;
		jarScene.track[0] = '\0';
		if (a[3] <= 0.0f)
			++jarScene.shot;
		for (i = 0; i < 3; ++i)
			JAR_TrackSet(&jarScene.pos[i], JAR_TrackAt(&jarScene.pos[i], level.time), a[i], JAR_CameraCommandTime(), a[3]);
	} else if (sscanf(data, "pan %f %f %f %f %f %f %f", a, a+1, a+2, a+3, a+4, a+5, a+6) == 7) {
		jarCameraPath.count = 0;
		jarScene.follow[0] = '\0';
		jarScene.distance = 0.0f;
		if (a[6] <= 0.0f)
			++jarScene.shot;
		for (i = 0; i < 3; ++i) {
			float now = JAR_TrackAt(&jarScene.angles[i], level.time);
			JAR_TrackSet(&jarScene.angles[i], now, now + JAR_PanDelta(now, a[i], a[i+3]), JAR_CameraCommandTime(), a[6]);
		}
	} else if (sscanf(data, "zoom %f %f", a, a+1) == 2) {
		JAR_TrackSet(&jarScene.fov, JAR_TrackAt(&jarScene.fov, level.time), a[0], JAR_CameraCommandTime(), a[1]);
	} else if (sscanf(data, "roll %f %f", a, a+1) == 2) {
		float now = JAR_TrackAt(&jarScene.angles[ROLL], level.time);
		JAR_TrackSet(&jarScene.angles[ROLL], now, now + JAR_PanDelta(now, a[0], 0.0f), JAR_CameraCommandTime(), a[1]);
	} else if (sscanf(data, "fade %f %f %f %f %f %f %f %f %f",
		a, a+1, a+2, a+3, a+4, a+5, a+6, a+7, a+8) == 9) {
		for (i = 0; i < 4; ++i) {
			jarScene.fadeFrom[i] = Com_Clamp(0.0f, 1.0f, a[i]);
			jarScene.fadeTo[i] = Com_Clamp(0.0f, 1.0f, a[4+i]);
		}
		jarScene.fadeStart = JAR_CameraCommandTime();
		jarScene.fadeDuration = (int)Com_Clamp(0.0f, 3600000.0f, a[8]);
		jarScene.dirty = qtrue;
	} else if (sscanf(data, "shake %f %f", a, a+1) == 2) {
		jarScene.shake = Com_Clamp(0.0f, 128.0f, a[0]);
		jarScene.shakeStart = level.time;
		jarScene.shakeDuration = (int)Com_Clamp(0.0f, 3600000.0f, a[1]);
		jarScene.dirty = qtrue;
	} else if (sscanf(data, "follow %63s %f %f", name, a, a+1) == 3) {
		Q_strncpyz(jarScene.follow, JAR_SceneEmpty(name) ? "" : name, sizeof(jarScene.follow));
		jarScene.turnSpeed = a[1] != 0.0f ? Com_Clamp(0.0f, 3600.0f, a[0]) : 0.0f;
	} else if (sscanf(data, "track %63s %f %f", name, a, a+1) == 3) {
		Q_strncpyz(jarScene.track, JAR_SceneEmpty(name) ? "" : name, sizeof(jarScene.track));
		jarScene.trackSpeed = Com_Clamp(0.0f, 100000.0f, a[0]);
	} else if (sscanf(data, "distance %f %f", a, a+1) == 2) {
		jarScene.distance = a[0];
	} else if (sscanf(data, "path %63s", name) == 1 && !JAR_LoadCameraPath(name)) {
		Com_Printf("Campaign camera path unavailable: %s\n", name);
	}
}

static void JAR_SceneSend(int clientNum)
{
	const float *a = jarScene.fadeFrom, *b = jarScene.fadeTo;
	trap->SendServerCommand(clientNum,
		va("jar_scene %d %d %d %d %d %d %d %.4g %.4g %.4g %.4g %.4g %.4g %.4g %.4g %d %d %.4g",
			jarScene.flags, jarScene.cameraNum, jarScene.movie, jarScene.movieStart, jarScene.movieLength,
			jarScene.fadeStart, jarScene.fadeDuration, a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3],
			jarScene.shakeStart, jarScene.shakeDuration, jarScene.shake));
}

static void JAR_SceneLine(int clientNum, int n)
{
	const jarSceneActor_t *actor = &jarActor[n];
	if (actor->voiceSound[0] && actor->voiceEnd > level.time && !JAR_SceneAdvancing()) {
		int handle = G_SoundIndex(actor->voiceSound);
		if (handle > 0 && handle < MAX_SOUNDS)
			trap->SendServerCommand(clientNum, va("jar_voice %d %d %d %d %d", n + 1, handle,
				actor->voiceChannel, actor->voiceEnd, actor->voiceLength));
	}
}

static void JAR_SceneResumeLines(int clientNum)
{
	int i;
	for (i = 0; i < level.num_entities; ++i)
		if (g_entities[i].inuse && jarActor[i].voiceSound[0])
			JAR_SceneLine(clientNum, i);
}

static void JAR_SceneSendVoice(int clientNum)
{
	if (jarScene.voiceKey[0] && level.time < jarScene.voiceStart + jarScene.voiceLength)
		trap->SendServerCommand(clientNum, va("jar_speech %d %d %s", jarScene.voiceStart,
			jarScene.voiceLength, jarScene.voiceKey));
}

void JAR_SceneJoin(int clientNum)
{
	if (!JAR_CampaignActive() || clientNum < 0 || clientNum >= level.maxclients)
		return;
	JAR_SceneSend(clientNum);
	JAR_SceneResumeLines(clientNum);
	JAR_SceneSendVoice(clientNum);
}

static void JAR_SceneVoice(gentity_t *speaker, int taskID, const char *baseName,
	soundChannel_t channel, qboolean broadcast)
{
	int n = speaker->s.number;
	int length;
	char path[MAX_QPATH + 5];
	const char *key;
	jarSceneActor_t *actor = &jarActor[n];
	Com_sprintf(path, sizeof(path), "%s.mp3", baseName);
	length = JAR_MediaLength(path, qfalse);
	if (!length) {
		Com_sprintf(path, sizeof(path), "%s.wav", baseName);
		length = JAR_MediaLength(path, qfalse);
	}
	actor->voiceSound[0] = '\0';
	if (!length) {
		// A handful of unused stock lines have no audio file. Keep the
		// subtitle and complete the wait without emitting a missing sound.
		length = 2000;
		path[0] = '\0';
	}
	actor->voiceTask = taskID;
	// Entry ticks run before the first snapshot. The mixer starts
	// with the first rendered frame, so none of the line has played yet.
	const int start = jarSceneEntryUntil > level.time ? jarSceneEntryUntil : level.time;
	actor->voiceEnd = start + length;
	trap->ICARUS_TaskIDSet((sharedEntity_t *)speaker, TID_CHAN_VOICE, taskID);
	if (jarScene.skipping || JAR_SceneAdvancing())
		return;
	if (path[0] && JAR_ScenePathValid(baseName) && strlen(baseName) < sizeof(actor->voiceSound)) {
		// Global lines still belong to the speaker. The mixer measures
		// volume against the actor's number for facial animation.
		actor->voiceLength = length;
		actor->voiceChannel = broadcast ? CHAN_VOICE_GLOBAL : channel;
		Q_strncpyz(actor->voiceSound, baseName, sizeof(actor->voiceSound));
		JAR_SceneLine(-1, n);
	}
	key = strrchr(baseName, '/');
	key = key ? key + 1 : baseName;
	if (Q_stricmp(key, "null") && JAR_ScenePathName(key)) {
		jarScene.voiceLength = length;
		jarScene.voiceStart = start;
		Q_strncpyz(jarScene.voiceKey, key, sizeof(jarScene.voiceKey));
		JAR_SceneSendVoice(-1);
	}
}

static qboolean JAR_SeenByParty(gentity_t *ent)
{
	int i;
	if (jarScene.flags & JAR_SCENE_VIEW) {
		int n = jarScene.cameraNum;
		if (n >= level.maxclients && n < level.num_entities && g_entities[n].inuse &&
			trap->InPVS(g_entities[n].s.origin2, ent->r.currentOrigin))
			return qtrue;
	}
	for (i = 0; i < level.maxclients; ++i) {
		gentity_t *viewer = &g_entities[i];
		if (!viewer->inuse || !viewer->client || viewer->client->pers.connected != CON_CONNECTED ||
			viewer->client->sess.sessionTeam == TEAM_SPECTATOR)
			continue;
		if (trap->InPVS(viewer->r.currentOrigin, ent->r.currentOrigin))
			return qtrue;
	}
	return qfalse;
}

// The rescue counter and BS_REMOVE run together after a prisoner
// reaches escape_nav3. That exit is also the multiplayer spawn. If a
// teammate watches it, solid evacuees can block every subsequent group.
static qboolean JAR_EscapedPrisoner(const gentity_t *ent)
{
	const char *name = ent->targetname;
	if ((jarScene.flags & JAR_SCENE_VIEW) || Q_stricmp(level.mapname, "maps/t2_rancor.bsp") ||
		!VALIDSTRING(name) || Q_stricmpn(name, "jail", 4))
		return qfalse;
	return name[4] >= '1' && name[4] <= '4' && !Q_stricmpn(name + 5, "_cell", 5) &&
		name[10] >= '1' && name[10] <= '4' && !Q_stricmp(name + 11, "_prisoner1");
}

void Q3_RemoveEnt(gentity_t *victim);

static void JAR_SceneActorFrame(gentity_t *ent)
{
	jarSceneActor_t *actor = &jarActor[ent->s.number];
	sharedEntity_t *shared = (sharedEntity_t *)ent;
	if (actor->voiceEnd && actor->voiceEnd <= level.time) {
		actor->voiceEnd = 0;
		actor->voiceSound[0] = '\0';
		if (ent->taskID[TID_CHAN_VOICE] == actor->voiceTask)
			trap->ICARUS_TaskIDComplete(shared, TID_CHAN_VOICE);
	}
	if (actor->path)
		JAR_SceneActorPathFrame(ent, actor);
	if (actor->roffEnd && level.time >= actor->roffEnd && !ent->r.mIsRoffing) {
		actor->roffEnd = 0;
		if (ent->taskID[TID_MOVE_NAV] == actor->roffTask)
			trap->ICARUS_TaskIDComplete(shared, TID_MOVE_NAV);
	}
	if (ent->client && ent->NPC)
		JAR_ScenePoseFrame(ent, actor);
	if (ent->client && trap->ICARUS_IsInitialized(ent->s.number)) {
		// -1 is a hold until explicitly replaced. A shared BOTH task
		// completes only after both animation timers have expired.
		const playerState_t *ps = &ent->client->ps;
		if (ent->taskID[TID_ANIM_BOTH] >= 0) {
			if (ps->legsTimer == 0 && ps->torsoTimer == 0)
				trap->ICARUS_TaskIDComplete(shared, TID_ANIM_BOTH);
		} else {
			if (ps->legsTimer == 0 && ent->taskID[TID_ANIM_LOWER] >= 0)
				trap->ICARUS_TaskIDComplete(shared, TID_ANIM_LOWER);
			if (ps->torsoTimer == 0 && ent->taskID[TID_ANIM_UPPER] >= 0)
				trap->ICARUS_TaskIDComplete(shared, TID_ANIM_UPPER);
		}
	}
	if (!ent->client && actor->nextFrame && level.time >= actor->nextFrame) {
		int step = actor->endFrame < actor->startFrame ? -1 : 1;
		if ((actor->endFrame - ent->s.frame) * step > 0)
			ent->s.frame += step;
		if (ent->s.frame == actor->endFrame) {
			if (ent->taskID[TID_ANIM_BOTH] == actor->frameTask)
				trap->ICARUS_TaskIDComplete(shared, TID_ANIM_BOTH);
			if (actor->loop)
				ent->s.frame = actor->startFrame;
			else
				actor->nextFrame = 0;
		}
		if (actor->nextFrame)
			actor->nextFrame = level.time + 100;
	}
	if (actor->safeRemove && ent->NPC && JAR_CampaignLeader() &&
		(!JAR_SeenByParty(ent) || JAR_EscapedPrisoner(ent))) {
		actor->safeRemove = qfalse;
		if (ent->target3)
			G_UseTargets2(ent, ent, ent->target3);
		if (ent->inuse)
			Q3_RemoveEnt(ent);
	}
}

static void JAR_SceneTimeScale(float value)
{
	// Campaign slow-motion is map-local. Do not carry it into the next
	// level or overwrite the host's initial speed on a scripted reset.
	if (value == 1.0f) {
		if (jarScene.oldScale[0]) {
			trap->Cvar_Set("timescale", jarScene.oldScale);
			jarScene.oldScale[0] = '\0';
		}
		return;
	}
	if (!(value >= 0.05f && value <= 4.0f))
		return;
	if (!jarScene.oldScale[0]) {
		trap->Cvar_VariableStringBuffer("timescale", jarScene.oldScale, sizeof(jarScene.oldScale));
		if (!jarScene.oldScale[0])
			Q_strncpyz(jarScene.oldScale, "1", sizeof(jarScene.oldScale));
	}
	trap->Cvar_Set("timescale", va("%.5g", value));
}

void JAR_SceneShutdown(void)
{
	JAR_SceneRetireMarks(qtrue);
	trap->Cvar_Set(JAR_SCENE_FILMING, "0");
	JAR_SceneBoundary();
	JAR_SceneTimeScale(1.0f);
	if (jarScene.movie)
		JAR_SceneMovieEnd();
}

void JAR_SceneInit(void)
{
	static vmCvar_t paused, pausedMsec, advance, filming;
	jarPathCount = jarKeyCount = 0;
	jarEntryTime = jarFirstViewTime = -1;
	jarWaitForTouch = qfalse;
	memset(&jarScene, 0, sizeof(jarScene));
	memset(&jarCameraPath, 0, sizeof(jarCameraPath));
	memset(jarSceneMarks, 0, sizeof(jarSceneMarks));
	memset(jarActor, 0, sizeof(jarActor));
	jarScene.skipOwner = jarScene.cameraNum = ENTITYNUM_NONE;
	jarScene.flags = JAR_SCENE_VIDEO_IN | JAR_SCENE_VIDEO_OUT;
	jarScene.lastFrame = level.time;
	trap->Cvar_Register(&filming, JAR_SCENE_FILMING, "0", CVAR_ROM);
	trap->Cvar_Set(JAR_SCENE_FILMING, "0");
	trap->Cvar_Register(&paused, JAR_SCENE_PAUSED, "0", CVAR_ROM);
	trap->Cvar_Register(&pausedMsec, JAR_SCENE_PAUSE_MS, "0", CVAR_ROM);
	trap->Cvar_Register(&advance, JAR_SCENE_FAST, "0", CVAR_ROM);
	JAR_SceneBoundary();
	trap->Cvar_Set(JAR_SCENE_FAST, "0");
	trap->Cvar_Set(JAR_SCENE_PAUSED, "0");
	trap->Cvar_Set(JAR_SCENE_PAUSE_MS, "0");
}

static gentity_t *JAR_VisualHelper(int actorNum)
{
	int n = jarActor[actorNum].visual;
	if (n >= MAX_CLIENTS && n < level.num_entities && g_entities[n].inuse &&
		g_entities[n].s.eType == ET_INVISIBLE && g_entities[n].s.time2 == JAR_SCENE_VISUAL_TAG &&
		g_entities[n].s.otherEntityNum == actorNum)
		return &g_entities[n];
	return NULL;
}

static void JAR_SceneVisual(gentity_t *actor, int mask, int value)
{
	int n = actor->s.number;
	gentity_t *helper = JAR_VisualHelper(n);
	int flags = ((helper ? helper->s.frame : 0) & ~mask) | (value & mask);
	if (!flags) {
		jarActor[n].visual = 0;
		if (helper)
			G_FreeEntity(helper);
		return;
	}
	if (!helper) {
		helper = G_TrySpawn();
		if (!helper)
			return; // Cosmetics never take precedence over a gameplay entity.
		helper->classname = "jar_scene_actor";
		helper->s.eType = ET_INVISIBLE;
		helper->s.time2 = JAR_SCENE_VISUAL_TAG;
		helper->s.time = ++jarScene.visualSerial;
		helper->s.otherEntityNum = n;
		helper->r.svFlags = SVF_BROADCAST;
		helper->r.contents = 0;
		VectorCopy(actor->r.currentOrigin, helper->r.currentOrigin);
		jarActor[n].visual = helper->s.number;
	}
	helper->s.frame = flags;
	trap->LinkEntity((sharedEntity_t *)helper);
}

// Share the hand attachment and save record with the cinematic doubles.
void JAR_SceneScepter(gentity_t *actor)
{
	gentity_t *helper = JAR_VisualHelper(actor->s.number);
	if (!helper || (helper->s.frame & JAR_SCENE_LHAND) != JAR_SCENE_SCEPTER)
		JAR_SceneVisual(actor,JAR_SCENE_LHAND,JAR_SCENE_SCEPTER);
}

void JAR_SceneHandoff(int from, int to)
{
	if (from < 0 || from >= level.maxclients || to < 0 || to >= level.maxclients || from == to)
		return;
	gentity_t *helper = JAR_VisualHelper(from);
	JAR_SceneForget(to);
	jarActor[to] = jarActor[from];
	memset(&jarActor[from], 0, sizeof(jarActor[from]));
	if (helper) {
		helper->s.otherEntityNum = to;
		helper->s.time = ++jarScene.visualSerial;
	}
	if (jarScene.skipOwner == from)
		jarScene.skipOwner = to;

	// ICARUS transfers the player alias, but active orders hold entity pointers.
	gentity_t *old = &g_entities[from], *next = &g_entities[to];
	for (int n = MAX_CLIENTS; n < level.num_entities; ++n) {
		gentity_t *actor = &g_entities[n];
		if (!actor->NPC || !actor->client || !JAR_CampaignActor(actor) ||
		    actor->NPC->charmedTime > level.time || actor->NPC->controlledTime > level.time)
			continue;
		if (actor->NPC->watchTarget == old)
			actor->NPC->watchTarget = next;
		if (jarActor[n].gaze == from + 1)
			JAR_SceneGaze(actor, to);
		const qboolean follows = actor->client->leader == old;
		const qboolean locked = actor->enemy == old && (actor->NPC->scriptFlags & SCF_LOCKED_ENEMY) &&
		                        next->health > 0 && !(next->flags & FL_NOTARGET);
		if (follows)
			actor->client->leader = next;
		if (locked)
			actor->enemy = next;
		if ((follows || locked) && actor->NPC->goalEntity == old)
			actor->NPC->goalEntity = next;
	}
}

void JAR_SceneForget(int n)
{
	if (!JAR_CampaignActive() || n < 0 || n >= ENTITYNUM_MAX_NORMAL)
		return;
	jarSceneMarks[n] = MARK_UNUSED;
	if (jarActor[n].visual) {
		gentity_t *helper = JAR_VisualHelper(n);
		jarActor[n].visual = 0;
		if (helper && helper->s.number != n)
			G_FreeEntity(helper);
	}
	memset(&jarActor[n], 0, sizeof(jarActor[n]));
	if (n == jarScene.skipOwner)
		jarScene.skipOwner = ENTITYNUM_NONE;
	if (n == jarScene.cameraNum) {
		JAR_SceneBoundary();
		jarScene.cameraNum = ENTITYNUM_NONE;
		jarScene.flags &= ~JAR_SCENE_VIEW;
		trap->Cvar_Set(JAR_SCENE_FILMING, "0");
		jarScene.dirty = qtrue;
	}
}

qboolean JAR_SceneActive(void)
{
	return JAR_CampaignActive() && ((jarScene.flags & JAR_SCENE_VIEW) || jarScene.movie) ? qtrue : qfalse;
}

// Single-player resumes ICARUS waits at 20 Hz. A faster server must
// still move, animate and replicate the actor on every simulation step.
// Use the same 50 ms boundaries as JAR_SceneWaitComplete for signals
// and task groups, including when the server rate does not divide 1000.
static qboolean JAR_ScriptStep(void)
{
	if (!(jarScene.flags & JAR_SCENE_VIEW) || jarScene.skipping || !JAR_CampaignActive())
		return qtrue;
	return level.time <= level.previousTime || level.time / 50 != level.previousTime / 50 ? qtrue : qfalse;
}

void G_RunScriptTasks(gentity_t *ent)
{
	// The arrival tick hands a walk directly to the next scripted pose.
	// Waiting one more tick would expose an unrelated weapon idle.
	if (JAR_ScriptStep() || (ent->NPC && ent->NPC->goalTime == level.time))
		trap->ICARUS_MaintainTaskManager(ent->s.number);
}

qboolean JAR_SceneTravelLocked(void)
{
	return JAR_SceneActive() || (jarScene.flags & JAR_SCENE_LOCK) ? qtrue : qfalse;
}

qboolean JAR_SceneProtected(gentity_t *ent, int mod)
{
	if (!JAR_CampaignActive() || !ent || !ent->client || ent->s.number < 0 || ent->s.number >= ENTITYNUM_MAX_NORMAL)
		return qfalse;
	if (ent->s.number < level.maxclients && (JAR_SceneActive() || JAR_CampaignBetweenMissions()))
		return qtrue;
	return jarActor[ent->s.number].noImpact && (mod == MOD_FALLING || mod == MOD_CRUSH) ? qtrue : qfalse;
}

void JAR_SceneInput(gentity_t *ent, usercmd_t *cmd)
{
	jarSceneActor_t *actor;
	if (!JAR_CampaignActive() || !cmd || !ent || !ent->client || ent->s.number < 0 ||
		ent->s.number >= ENTITYNUM_MAX_NORMAL)
		return;
	if (ent->s.number < level.maxclients) {
		// Some entrances start by touching a trigger at the spawn point.
		// Any active player can touch it before the leader's first command.
		// Only the first input can set this clock, never a later cut.
		if (jarWaitForTouch && jarEntryTime >= 0 && ent->inuse &&
			ent->client->pers.connected == CON_CONNECTED &&
			ent->client->sess.sessionTeam != TEAM_SPECTATOR && !(ent->r.svFlags & SVF_BOT)) {
			jarEntryTime = level.time;
			jarEntryFrame = level.framenum;
			jarWaitForTouch = qfalse;
		}
		if (JAR_CampaignBetweenMissions()) {
			JAR_MaskSceneInput(cmd, &ent->client->ps, JAR_SCENE_LOCK, 0);
			return;
		}
		JAR_MaskSceneInput(cmd, &ent->client->ps, jarScene.flags, jarScene.movie);
	}
	actor = &jarActor[ent->s.number];
	if (actor->forward)
		cmd->forwardmove = (signed char)actor->forward;
	if (actor->right)
		cmd->rightmove = (signed char)actor->right;
	if (actor->noAngles) {
		cmd->angles[PITCH] = -ent->client->ps.delta_angles[PITCH];
		cmd->angles[ROLL] = -ent->client->ps.delta_angles[ROLL];
	}
	cmd->buttons |= actor->forceButtons;
}

qboolean JAR_SceneCanSkip(void)
{
	return JAR_SceneActive() && !jarScene.skipping && !jarSceneAdvanceUntil ? qtrue : qfalse;
}

static qboolean JAR_SceneHasEnding(void)
{
	return jarScene.skip[0] && jarScene.skipOwner >= 0 && jarScene.skipOwner < level.num_entities &&
		g_entities[jarScene.skipOwner].inuse ? qtrue : qfalse;
}

qboolean JAR_SceneSkip(void)
{
	if (!JAR_SceneCanSkip())
		return qfalse;
	if (jarSceneEntryUntil)
		JAR_SceneCancelAdvance();
	if (jarScene.movie) {
		JAR_SceneMovieEnd();
		return qtrue;
	}
	trap->SendServerCommand(-1, "jar_voice_stop");
	jarScene.voiceKey[0] = '\0';
	trap->SendServerCommand(-1, "jar_speech 0 0 -");
	for (int i = 0; i < level.num_entities; ++i)
		jarActor[i].voiceSound[0] = '\0';
	if (JAR_SceneHasEnding())
		jarScene.skipping = qtrue;
	else {
		// Unscripted exits still have to run every task, trigger and move.
		// Bound a broken or interactive camera and restore control on expiry.
		jarSceneAdvanceUntil = level.time + 180000;
		trap->Cvar_Set(JAR_SCENE_FAST, "1");
	}
	return qtrue;
}

static void JAR_SceneApplySkip(void)
{
	char script[MAX_QPATH];
	gentity_t *owner, *lead = JAR_CampaignLeader();
	int n = jarScene.skipOwner;
	jarScene.skipping = qfalse;
	if (!jarScene.skip[0] || n < 0 || n >= level.num_entities || !g_entities[n].inuse)
		return;
	owner = &g_entities[n];
	Com_sprintf(script, sizeof(script), "scripts/%s", jarScene.skip);
	// This is the end-of-frame hook, outside every ICARUS callback.
	// Replace only the cinematic owner's task chain. Other actors and
	// map-wide script variables retain their identity.
	trap->ICARUS_FreeEnt((sharedEntity_t *)owner);
	trap->ICARUS_InitEnt((sharedEntity_t *)owner);
	JAR_CameraDisable();
	JAR_SceneTimeScale(1.0f);
	jarScene.flags &= ~(JAR_SCENE_LOCK | JAR_SCENE_NOGUNS | JAR_SCENE_NOHUD);
	jarScene.fadeDuration = jarScene.shakeDuration = 0;
	jarScene.fadeTo[3] = 0.0f;
	// Most replacements need the protagonist because the original stand-in
	// disappears mid-sequence. Zonju's runner survives. Its skip uses
	// affect(player, FLUSH), so running it on the player would cancel the
	// rest of its own cleanup, vehicle replacement and objective changes.
	if (!Q_stricmp(level.mapname, "maps/t2_trip.bsp") &&
		!Q_stricmp(script, "scripts/t2_trip/midgame_skip") &&
		VALIDSTRING(owner->classname) && !Q_stricmp(owner->classname, "target_scriptrunner"))
		lead = NULL;
	if (!trap->ICARUS_RunScript((sharedEntity_t *)(lead ? lead : owner), script))
		Com_Printf("Campaign skip script unavailable: %s\n", script);
}

void JAR_SceneFrame(void)
{
	int i;
	if (!JAR_CampaignActive())
		return;
	if (jarSceneEntryUntil && level.time >= jarSceneEntryUntil)
		JAR_SceneCancelAdvance();
	if (jarScene.movie && level.time - jarScene.movieStart >= jarScene.movieLength)
		JAR_SceneMovieEnd();
	if (jarSceneAdvanceUntil) {
		if (!JAR_SceneActive() || level.time >= jarSceneAdvanceUntil)
			JAR_SceneBoundary();
		else if (JAR_SceneHasEnding()) {
			JAR_SceneCancelAdvance();
			jarScene.skipping = qtrue;
		}
	}
	if (jarScene.skipping)
		JAR_SceneApplySkip();
	JAR_CameraUpdate();
	for (i = 0; i < level.num_entities; ++i) {
		if (g_entities[i].inuse)
			JAR_SceneActorFrame(&g_entities[i]);
	}
	JAR_SceneRetireMarks(qfalse);
	if (jarScene.dirty) {
		JAR_SceneSend(-1);
		jarScene.dirty = qfalse;
	}
	jarScene.lastFrame = level.time;
}

static qboolean JAR_CampaignGetFloat(gentity_t *ent, const char *name, float *value)
{
	if (!Q_stricmp(name, "SET_OBJECTIVE_LIGHTSIDE"))
		*value = (float)JAR_CampaignObjectiveStatus("LIGHTSIDE_OBJ");
	else if (!Q_stricmp(name, "SET_FORCE_PROTECT"))
		*value = ent->client && (ent->client->ps.fd.forcePowersActive & (1 << FP_PROTECT)) ? 1.0f : 0.0f;
	else if (!Q_stricmp(name, "SET_SABERACTIVE")) {
		gentity_t *actor = JAR_CampaignDecisionActor(ent, qfalse);
		*value = !actor || (actor->client && !BG_SabersOff(&actor->client->ps)) ? 1.0f : 0.0f;
	}
	else if (!Q_stricmp(name, "SET_PLAYER_LOCKED"))
		*value = (jarScene.flags & JAR_SCENE_LOCK) ? 1.0f : 0.0f;
	else if (!Q_stricmp(name, "SET_LOCK_PLAYER_WEAPONS"))
		*value = (jarScene.flags & JAR_SCENE_NOGUNS) ? 1.0f : 0.0f;
	else if (!Q_stricmp(name, "SET_NO_IMPACT_DAMAGE"))
		*value = jarActor[ent->s.number].noImpact ? 1.0f : 0.0f;
	else
		return qfalse;
	return qtrue;
}

static char *JAR_SceneLocation(gentity_t *ent)
{
	// Campaign blast zones are authored brush volumes. An actor outside
	// every zone must still yield a valid empty string for comparisons.
	gentity_t *volume = NULL;
	vec3_t mins, maxs;
	VectorAdd(ent->r.currentOrigin, ent->r.mins, mins);
	VectorAdd(ent->r.currentOrigin, ent->r.maxs, maxs);
	while ((volume = G_Find(volume, FOFS(classname), "trigger_location")) != NULL) {
		if (volume->message && !(volume->flags & FL_INACTIVE) &&
			trap->EntityContact(mins, maxs, (sharedEntity_t *)volume, qfalse))
			return volume->message;
	}
	return "";
}

#include "g_jar_scene_save.inc"
