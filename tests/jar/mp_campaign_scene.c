// Exercises the multiplayer scene controller using deterministic VM imports.
// All streams are synthetic. No retail content, game process or audio device.
#include "qcommon/q_shared.h"
#include "game/bg_public.h"
#include "game/b_local.h"
#include <assert.h>
#include <stdarg.h>

static qboolean campaign = qtrue;
static qboolean restoring, between;
qboolean JAR_CampaignBetweenMissions(void) { return campaign && between; }
qboolean JAR_CampaignRestoring(void) { return restoring; }
static unsigned epochs[MAX_GENTITIES];
unsigned JAR_MP_EntityEpoch(int slot) { return epochs[slot]; }
static gentity_t *decision;
qboolean JAR_CampaignActor(const gentity_t *actor) { return campaign && actor->inuse; }
gentity_t *JAR_CampaignDecisionActor(gentity_t *actor, qboolean ignite) {
	assert(actor == &g_entities[1] && !ignite);
	return decision;
}
qboolean JAR_CampaignActive(void) { return campaign; }
gentity_t *JAR_CampaignLeader(void) { return &g_entities[1]; }
int JAR_CampaignObjectiveStatus(const char *key) { assert(!strcmp(key, "LIGHTSIDE_OBJ")); return 2; }
qboolean BG_SabersOff(playerState_t *ps) { return ps->saberHolstered == 2 ? qtrue : qfalse; }

#include "game/g_jar_scenes.inc"
static qboolean Playing(int n) { return n >= 0 && n < level.maxclients && g_entities[n].inuse; }
#include "game/g_jar_scene_vote.inc"
#include "game/g_jar_script_jump.h"

gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;
static gameImport_t imports;
gameImport_t *trap = &imports;
static gclient_t clients[3];
static int filming, advancing, filmHold, filmPausedMs, commands, to, lastComplete, runner, lastReset, removals;
static char message[1024], scriptName[MAX_QPATH];
static unsigned char blob[8192];
static int length, pos;
static qboolean poolFull;

static void Error(int code, const char *msg, ...) { abort(); }
static void Print(const char *msg, ...) {}
void (*Com_Error)(int, const char *, ...) = Error;
void (*Com_Printf)(const char *, ...) = Print;
char *QDECL va(const char *fmt, ...)
{
	static char buffer[4096];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buffer, sizeof(buffer), fmt, ap);
	va_end(ap);
	return buffer;
}
int QDECL Com_sprintf(char *out, int size, const char *fmt, ...)
{
	int result;
	va_list ap;
	va_start(ap, fmt);
	result = vsnprintf(out, size, fmt, ap);
	va_end(ap);
	return result;
}
void COM_StripExtension(const char *in, char *out, int size)
{
	char *dot;
	Q_strncpyz(out, in, size);
	dot = strrchr(out, '.');
	if (dot)
		*dot = 0;
}
gentity_t *G_TrySpawn(void)
{
	int n = level.num_entities;
	if (poolFull)
		return NULL;
	memset(&g_entities[n], 0, sizeof(g_entities[n]));
	g_entities[n].s.number = n;
	g_entities[n].inuse = qtrue;
	++level.num_entities;
	return &g_entities[n];
}
void G_FreeEntity(gentity_t *ent)
{
	assert(ent->inuse && ent->s.number >= MAX_CLIENTS);
	JAR_SceneForget(ent->s.number);
	ent->inuse = qfalse;
}
gentity_t *G_Find(gentity_t *from, int field, const char *name) { return NULL; }
gentity_t *G_TempEntity(vec3_t origin, int type)
{
	static gentity_t sound;
	assert(type == EV_GLOBAL_SOUND);
	return &sound;
}
void G_UseTargets2(gentity_t *a, gentity_t *b, const char *name) {}
static int soundIndices;
int G_SoundIndex(const char *name) { ++soundIndices; return 1; }
void G_Sound(gentity_t *speaker, int channel, int handle) {}
void Q3_RemoveEnt(gentity_t *ent) { ++removals; }
int TAG_GetOrigin(const char *owner, const char *name, vec3_t out) { return 0; }

static void Reg(vmCvar_t *cvar, const char *name, const char *value, uint32_t flags)
{
	assert(flags & CVAR_ROM);
}
static void Set(const char *name, const char *value)
{
	if (!strcmp(name, JAR_SCENE_FILMING))
		filming = atoi(value);
	else if (!strcmp(name, JAR_SCENE_PAUSED))
		filmHold = atoi(value);
	else if (!strcmp(name, JAR_SCENE_PAUSE_MS))
		filmPausedMs = atoi(value);
	else if (!strcmp(name, JAR_SCENE_FAST))
		advancing = atoi(value);
	else
		assert(0);
}
static void Send(int clientNum, const char *text)
{
	assert(strlen(text) < sizeof(message));
	++commands;
	to = clientNum;
	Q_strncpyz(message, text, sizeof(message));
}
static int Open(const char *name, fileHandle_t *file, fsMode_t mode)
{
	assert(mode == FS_READ && file);
	if (length <= 0)
		return -1;
	*file = 1;
	pos = 0;
	return length;
}
static int Read(void *out, int bytes, fileHandle_t file)
{
	assert(file == 1 && bytes >= 0);
	if (bytes > length - pos)
		return 0;
	memcpy(out, blob + pos, bytes);
	pos += bytes;
	return bytes;
}
static void Close(fileHandle_t file) { assert(file == 1); }
static void Link(sharedEntity_t *e) { e->r.linked = qtrue; }
static void Unlink(sharedEntity_t *e) { e->r.linked = qfalse; }
static void Task(sharedEntity_t *ent, int type, int task) { ent->taskID[type] = task; }
static void Complete(sharedEntity_t *ent, int type)
{
	int id = ent->taskID[type], i;
	lastComplete = id;
	for (i = 0; i < NUM_TIDS; ++i)
		if (ent->taskID[i] == id)
			ent->taskID[i] = -1;
}
static qboolean Initialized(int n) { return qtrue; }
static void ChangeOwner(sharedEntity_t *ent) { lastReset = ent->s.number; }
static int Run(sharedEntity_t *ent, const char *script)
{
	runner = ent->s.number;
	assert(ent == (sharedEntity_t *)JAR_CampaignLeader());
	Q_strncpyz(scriptName, script, sizeof(scriptName));
	return 1;
}
static qboolean PVS(const vec3_t a, const vec3_t b) { return a[0] == b[0] ? qtrue : qfalse; }

static void Setup(void)
{
	int i;
	imports.Cvar_Register = Reg;
	imports.Cvar_Set = Set;
	imports.LinkEntity = Link;
	imports.UnlinkEntity = Unlink;
	imports.SendServerCommand = Send;
	imports.FS_Open = Open;
	imports.FS_Read = Read;
	imports.FS_Close = Close;
	imports.InPVS = PVS;
	imports.ICARUS_TaskIDSet = Task;
	imports.ICARUS_TaskIDComplete = Complete;
	imports.ICARUS_IsInitialized = Initialized;
	imports.ICARUS_InitEnt = ChangeOwner;
	imports.ICARUS_FreeEnt = ChangeOwner;
	imports.ICARUS_RunScript = Run;
	level.time = 1000;
	level.maxclients = 3;
	level.num_entities = MAX_CLIENTS;
	for (i = 0; i < level.maxclients; ++i) {
		g_entities[i].s.number = i;
		g_entities[i].inuse = qtrue;
		g_entities[i].client = &clients[i];
		clients[i].pers.connected = CON_CONNECTED;
		memset(g_entities[i].taskID, -1, sizeof(g_entities[i].taskID));
	}
	JAR_SceneInit();
}

static qboolean jumpScript;
static qboolean Running(int slot) { return jumpScript; }
static qboolean Pending(sharedEntity_t *ent, int type) { return ent->taskID[type] >= 0; }

int TAG_GetOrigin2(const char *owner, const char *name, vec3_t out)
{
	if (owner || Q_stricmp(name, "aloraChoiceNav1")) return 0;
	VectorSet(out, 64, 16, 32);
	return 1;
}

static void JumpHandoff(void)
{
	static gNPC_t ai;
	static gentity_t actor, goal;
	static gclient_t client;
	imports.ICARUS_IsRunning = Running;
	imports.ICARUS_TaskIDPending = Pending;
	actor.s.eType = ET_NPC;
	actor.inuse = qtrue;
	actor.NPC = &ai;
	actor.client = &client;
	actor.targetname = "npc_tempKyle";
	actor.enemy = &g_entities[0];
	memset(actor.taskID, -1, sizeof(actor.taskID));
	actor.taskID[TID_MOVE_NAV] = 54;
	actor.taskID[TID_CHAN_VOICE] = 55;
	ai.goalEntity = ai.tempGoal = &goal;
	ai.aiFlags = NPCAI_MOVING;
	goal.flags = FL_NAVGOAL;
	VectorSet(goal.r.currentOrigin, 64, 16, 32);
	Q_strncpyz(level.mapname, "maps/vjun2.bsp", sizeof(level.mapname));
	client.ps.groundEntityNum = ENTITYNUM_WORLD;

	// The normal jump behavior still owns the task. The fallback must
	// also leave a continuing route or a replacement move alone.
	ai.behaviorState = BS_JUMP;
	ai.jumpState = JS_LANDING;
	JAR_FinishScriptJump(&actor);
	assert(ai.jumpState == JS_LANDING && actor.taskID[TID_MOVE_NAV] == 54);
	ai.behaviorState = BS_CINEMATIC;
	JAR_FinishScriptJump(&actor);
	assert(ai.jumpState == JS_WAITING && actor.taskID[TID_MOVE_NAV] == 54);
	ai.behaviorState = BS_DEFAULT;
	Q_strncpyz(level.mapname, "maps/taspir2.bsp", sizeof(level.mapname));
	actor.targetname = "npc_alorals3";
	ai.jumpState = JS_LANDING;
	JAR_FinishScriptJump(&actor);
	assert(ai.goalEntity == &goal && actor.taskID[TID_MOVE_NAV] == 54);
	actor.targetname = "npc_aloraChoice1";
	ai.jumpState = JS_LANDING;
	goal.r.currentOrigin[0] += 1;
	JAR_FinishScriptJump(&actor);
	assert(ai.goalEntity == &goal && actor.taskID[TID_MOVE_NAV] == 54);
	goal.r.currentOrigin[0] -= 1;
	ai.jumpState = JS_LANDING;
	jumpScript = qtrue;
	JAR_FinishScriptJump(&actor);
	assert(ai.goalEntity == &goal && actor.taskID[TID_MOVE_NAV] == 54);
	jumpScript = qfalse;

	// Taspir can restore normal AI before the landing animation ends.
	ai.jumpState = JS_JUMPING;
	client.ps.groundEntityNum = ENTITYNUM_NONE;
	JAR_FinishScriptJump(&actor);
	assert(ai.jumpState == JS_JUMPING && actor.taskID[TID_MOVE_NAV] == 54);
	ai.jumpState = JS_LANDING;
	client.ps.groundEntityNum = ENTITYNUM_WORLD;
	campaign = qfalse;
	JAR_FinishScriptJump(&actor);
	assert(ai.jumpState == JS_LANDING && actor.taskID[TID_MOVE_NAV] == 54);
	campaign = qtrue;
	JAR_FinishScriptJump(&actor);
	assert(ai.jumpState == JS_WAITING && !ai.goalEntity && !(ai.aiFlags & NPCAI_MOVING));
	assert(lastComplete == 54 && actor.taskID[TID_MOVE_NAV] == -1);
	assert(actor.enemy == &g_entities[0] && actor.taskID[TID_CHAN_VOICE] == 55);

	// At 20 Hz an AI decision can start the chase on the landing tick.
	// A new script destination is different from the current opponent.
	actor.taskID[TID_MOVE_NAV] = 56;
	ai.aiFlags |= NPCAI_MOVING;
	ai.goalTime = level.time - 50;
	ai.goalEntity = &g_entities[1];
	ai.jumpState = JS_JUMPING;
	JAR_FinishScriptJump(&actor);
	assert(ai.goalEntity == &g_entities[1] && actor.taskID[TID_MOVE_NAV] == 56);
	ai.goalEntity = actor.enemy;
	ai.jumpState = JS_JUMPING;
	JAR_FinishScriptJump(&actor);
	assert(lastComplete == 56 && actor.taskID[TID_MOVE_NAV] == -1);
	assert(ai.goalEntity == &g_entities[0] && ai.goalTime == level.time - 50 && (ai.aiFlags & NPCAI_MOVING));
	assert(actor.enemy == &g_entities[0] && actor.taskID[TID_CHAN_VOICE] == 55);
	imports.ICARUS_IsRunning = NULL;
	imports.ICARUS_TaskIDPending = NULL;
	level.mapname[0] = 0;
}

static void ScriptedJump(void)
{
	static gNPC_t ai;
	static gentity_t actor;
	static gclient_t rider;
	actor.inuse = qtrue;
	actor.s.eType = ET_NPC;
	actor.client = &rider;
	actor.NPC = &ai;
	ai.behaviorState = BS_JUMP;
	ai.jumpState = JS_FACING;
	assert(JAR_ScriptJump(&actor) && !JAR_SafeScriptLanding(&actor));

	// From Taspir's upper ledge the actor must reach the lower platform
	// on descent. A midpoint apex would carry her past its far edge.
	const float d = sqrtf(679.0f * 679.0f + 441.0f * 441.0f);
	const float run = JAR_JumpApexDistance(d, 100.0f, 423.0f);
	const float speed = run / 0.5f;
	assert(fabsf(speed * (0.5f + sqrtf(523.0f / 400.0f)) - d) < 0.01f);
	assert(JAR_JumpApexDistance(0, 100, 32) == 0);
	assert(JAR_JumpApexDistance(500, 100, 0) == 250);

	ai.jumpState = JS_JUMPING;
	assert(!JAR_SafeScriptLanding(&actor));
	ai.scriptFlags |= SCF_NO_FALLTODEATH;
	actor.flags |= FL_NO_KNOCKBACK;
	rider.ps.groundEntityNum = ENTITYNUM_NONE;
	ai.behaviorState = BS_DEFAULT;
	JAR_FinishScriptJump(&actor);
	assert(JAR_ScriptJump(&actor) && JAR_SafeScriptLanding(&actor));
	campaign = qfalse;
	assert(!JAR_ScriptJump(&actor) && !JAR_SafeScriptLanding(&actor));
	campaign = qtrue;
	rider.ps.groundEntityNum = ENTITYNUM_WORLD;
	JAR_FinishScriptJump(&actor);
	assert(!JAR_ScriptJump(&actor) && !JAR_SafeScriptLanding(&actor));
	assert(!(actor.flags & FL_NO_KNOCKBACK));
}

static void Shot(void)
{
	gentity_t *cam;
	usercmd_t cmd = {0};
	int count;
	poolFull = qtrue;
	JAR_SceneCamera("enable");
	assert(!JAR_SceneActive());
	poolFull = qfalse;
	gentity_t *leader = JAR_CampaignLeader();
	vec3_t origin, angles;
	VectorCopy(leader->r.currentOrigin, origin);
	VectorCopy(leader->client->ps.viewangles, angles);
	VectorSet(leader->r.currentOrigin, 80, 120, 32);
	VectorSet(leader->client->ps.viewangles, -14, 135, 0);
	JAR_SceneCamera("enable");
	assert(JAR_SceneActive());
	JAR_CameraUpdate();
	assert(VectorLengthSquared(g_entities[jarScene.cameraNum].s.origin2) == 0);
	// The wreck-site camera has a position and zoom but no pan.
	JAR_SceneCamera("move -1944 -4512 4584 0");
	JAR_CameraUpdate();
	assert(VectorLengthSquared(g_entities[jarScene.cameraNum].s.angles2) == 0);
	VectorCopy(origin, leader->r.currentOrigin);
	VectorCopy(angles, leader->client->ps.viewangles);
	cam = &g_entities[jarScene.cameraNum];
	JAR_SceneCamera("move 0 0 16 0");
	JAR_SceneCamera("move 100 200 316 1000");
	JAR_SceneCamera("pan 0 350 0 0 0 0 0");
	JAR_SceneCamera("pan 0 10 0 0 0 0 1000");
	JAR_SceneCamera("zoom 40 1000");
	JAR_SceneCamera("fade 0 0 0 1 0 0 0 0 500");
	JAR_SceneCamera("shake 3 250");
	level.time += 500;
	JAR_SceneFrame();
	assert(commands == 1 && to == -1 && !strncmp(message, "jar_scene ", 10));
	assert(cam->s.eType == ET_INVISIBLE && cam->s.time2 == JAR_SCENE_CAMERA_TAG && cam->r.linked);
	assert((cam->r.svFlags & (SVF_PORTAL | SVF_BROADCAST)) == (SVF_PORTAL | SVF_BROADCAST));
	assert(fabsf(cam->s.origin2[0] - 50.0f) < 0.001f && fabsf(cam->s.origin2[2] - 166.0f) < 0.001f);
	assert(fabsf(AngleNormalize180(cam->s.angles2[YAW])) < 0.02f);
	// Halfway from the single-player camera's initial 90 degrees to 40.
	assert(cam->s.time == level.time - 500);
	assert(fabsf(cam->s.speed - 65.0f) < 0.001f);
	assert(fabsf(JAR_PanDelta(300, 40, -1) + 260.0f) < 0.02f);
	assert(fabsf(JAR_PanDelta(40, 300, 1) - 260.0f) < 0.02f);
	JAR_SceneJoin(2);
	assert(commands == 2 && to == 2);
	count = commands;
	level.time += 250;
	JAR_SceneFrame();
	assert(commands == count);
	cmd.buttons = BUTTON_ATTACK | BUTTON_TALK | BUTTON_USE;
	cmd.forwardmove = 127;
	cmd.generic_cmd = 5;
	cmd.serverTime = 2345;
	g_entities[2].client->ps.weapon = WP_SABER;
	JAR_SceneInput(&g_entities[2], &cmd);
	assert(cmd.buttons == BUTTON_TALK && !cmd.forwardmove && cmd.serverTime == 2345);
	assert(cmd.weapon == WP_SABER && !cmd.generic_cmd && JAR_SceneProtected(&g_entities[2], MOD_BLASTER));
	JAR_SceneCamera("disable");
	JAR_SceneFrame();
	assert(!cam->inuse && !JAR_SceneActive() && commands == count + 1);
	cmd.forwardmove = 51;
	JAR_SceneInput(&g_entities[2], &cmd);
	assert(cmd.forwardmove == 51 && !JAR_SceneProtected(&g_entities[2], MOD_BLASTER));
	// Results can be open without a camera, including after loading slot 0.
	between = qtrue;
	cmd.generic_cmd = 5;
	cmd.weapon = WP_BLASTER;
	cmd.buttons = BUTTON_TALK | BUTTON_ATTACK | BUTTON_USE;
	cmd.rightmove = 45;
	JAR_SceneInput(&g_entities[2], &cmd);
	assert(cmd.buttons == BUTTON_TALK && !cmd.forwardmove && !cmd.rightmove && !cmd.generic_cmd);
	assert(cmd.weapon == WP_SABER && cmd.serverTime == 2345);
	assert(JAR_SceneProtected(&g_entities[2], MOD_BLASTER));
	assert(JAR_SceneProtected(&g_entities[1], MOD_FALLING));
	assert(!JAR_SceneTravelLocked() && !JAR_SceneActive());
	between = qfalse;
	cmd.buttons = BUTTON_ATTACK;
	JAR_SceneInput(&g_entities[2], &cmd);
	assert(cmd.buttons == BUTTON_ATTACK && !JAR_SceneProtected(&g_entities[2], MOD_BLASTER));
	level.time += 600;
	JAR_SceneCamera("enable");
	JAR_CameraUpdate();
	cam = &g_entities[jarScene.cameraNum];
	assert(cam->s.origin2[0] == 100 && cam->s.origin2[2] == 316);
	assert(fabsf(AngleNormalize180(cam->s.angles2[YAW]) - 10.0f) < 0.02f);
	JAR_SceneCamera("disable");
}

static void Movie(void)
{
	int start = level.time;
	memset(blob, 0, sizeof(blob));
	blob[0] = 0x84; blob[1] = 0x10; blob[6] = 30;
	blob[8] = blob[16] = blob[24] = 0x11;
	blob[9] = blob[17] = blob[25] = 0x10;
	length = 32;
	JAR_SceneMovie("unsupported");
	assert(!filmHold && !JAR_SceneActive());
	JAR_SceneMovie("ja01");
	assert(filmHold && jarScene.movieLength == 100 && JAR_SceneActive() && JAR_SceneTravelLocked());
	JAR_SceneFrame();
	level.time += 80;
	JAR_SceneJoin(0);
	assert(to == 0 && strstr(message, va(" 2 %d 100 ", start)));
	level.time += 20;
	JAR_SceneFrame();
	assert(!filmHold && filmPausedMs == 100 && !JAR_SceneActive());
	JAR_SceneMovie("ja02");
	level.time += 20;
	assert(JAR_SceneSkip());
	assert(!filmHold && filmPausedMs == 120 && !JAR_SceneActive());
	// The opening holds for its text and score, even with a short
	// video track. Joins receive its original start, duration and ID.
	start = level.time;
	JAR_SceneMovie("jk0101_sw");
	assert(filmHold && jarScene.movieLength == 81000);
	level.time += 57000;
	JAR_SceneFrame();
	JAR_SceneJoin(0);
	assert(filmHold && to == 0 && strstr(message, va(" 1 %d 81000 ", start)));
	level.time += 23999;
	JAR_SceneFrame();
	assert(filmHold);
	++level.time;
	JAR_SceneFrame();
	assert(!filmHold && filmPausedMs == 81120 && !JAR_SceneActive());
	JAR_SceneMovie("jk0101_sw");
	level.time += 10000;
	assert(JAR_SceneSkip() && !filmHold && filmPausedMs == 91120);
	length = 9;
	JAR_SceneMovie("ja03");
	assert(!filmHold && !JAR_SceneActive());
}

static void SpeechAndActors(void)
{
	float value;
	gentity_t *speaker = &g_entities[1];
	gentity_t *actor;
	static gNPC_t npc;
	memset(blob, 0, sizeof(blob));
	blob[0] = blob[417] = 0xff;
	blob[1] = blob[418] = 0xfb;
	blob[2] = blob[419] = 0x90; // Two 128 kbps frames at 44.1 kHz.
	length = 834;
	JAR_SceneVoice(speaker, 87, "sound/chars/actor/line01", CHAN_VOICE, qtrue);
	assert(jarScene.voiceLength == 52 && speaker->taskID[TID_CHAN_VOICE] == 87);
	JAR_SceneJoin(2);
	assert(to == 2 && strstr(message, "jar_speech ") && strstr(message, "line01"));
	level.time += 51;
	JAR_SceneFrame();
	assert(speaker->taskID[TID_CHAN_VOICE] == 87);
	++level.time;
	JAR_SceneFrame();
	assert(lastComplete == 87 && speaker->taskID[TID_CHAN_VOICE] == -1);
	speaker->taskID[TID_ANIM_UPPER] = speaker->taskID[TID_ANIM_LOWER] = speaker->taskID[TID_ANIM_BOTH] = 88;
	speaker->client->ps.legsTimer = -1;
	JAR_SceneFrame();
	assert(lastComplete == 87);
	speaker->client->ps.legsTimer = 0;
	JAR_SceneFrame();
	assert(lastComplete == 88 && speaker->taskID[TID_ANIM_UPPER] == -1);
	actor = G_TrySpawn();
	actor->NPC = &npc;
	actor->r.currentOrigin[0] = g_entities[2].r.currentOrigin[0] = 55.0f;
	jarActor[actor->s.number].safeRemove = qtrue;
	JAR_SceneFrame();
	assert(!removals);
	g_entities[2].r.currentOrigin[0] = 99.0f;
	JAR_SceneFrame();
	assert(removals == 1);
	assert(JAR_CampaignGetFloat(speaker, "SET_OBJECTIVE_LIGHTSIDE", &value) && value == 2.0f);
	// A downed decision maker must not be interpreted as a holstered saber.
	decision = NULL;
	assert(JAR_CampaignGetFloat(speaker, "SET_SABERACTIVE", &value) && value == 1);
	decision = &g_entities[2];
	decision->client->ps.saberHolstered = 2;
	assert(JAR_CampaignGetFloat(speaker, "SET_SABERACTIVE", &value) && value == 0);
	decision->client->ps.saberHolstered = 0;
	assert(JAR_CampaignGetFloat(speaker, "SET_SABERACTIVE", &value) && value == 1);
	assert(!JAR_CampaignGetFloat(speaker, "SET_UNUSED", &value));
	assert(!JAR_SceneLocation(speaker)[0]);
	length = 0;
	JAR_SceneVoice(speaker, 89, "sound/chars/actor/unavailable", CHAN_VOICE, qtrue);
	assert(soundIndices == 2 && jarScene.voiceLength == 2000);
	level.time += 2000;
	JAR_SceneFrame();
	assert(lastComplete == 89);
}

static void FlightAndVisuals(void)
{
	gentity_t *actor = G_TrySpawn(), *helper;
	float x = 20.0f, z = -8.0f;
	int n = actor->s.number, count = commands;
	actor->takedamage = qtrue;
	actor->r.currentOrigin[0] = 80;
	actor->r.currentAngles[YAW] = 90;
	memset(blob, 0, sizeof(blob));
	memcpy(blob, "ROFF", 4);
	blob[4] = 2; blob[8] = 2; blob[12] = 50;
	memcpy(blob + 20, &x, sizeof(x));
	memcpy(blob + 52 + 8, &z, sizeof(z));
	length = 84;
	jarScene.collidableRoffs = qtrue;
	assert(JAR_SceneActorPlay(actor, 91, "test/flight"));
	assert(actor->r.mIsRoffing && actor->r.contents == CONTENTS_BODY);
	level.time += 25;
	JAR_SceneFrame();
	assert(actor->r.currentOrigin[0] == 90.0f && actor->r.currentOrigin[1] == 0);
	level.time += 75;
	JAR_SceneFrame();
	assert(lastComplete == 91 && !actor->r.mIsRoffing && actor->r.currentOrigin[2] == -8);
	length = 12;
	assert(!JAR_SceneActorPlay(actor, 92, "test/bad"));
	assert(JAR_SceneActorPlay(actor, 93, "test/flight"));
	assert(jarPathCount == 1 && jarKeyCount == 3);
	actor->taskID[TID_MOVE_NAV] = 94;
	JAR_SceneFrame();
	assert(!actor->r.mIsRoffing && actor->taskID[TID_MOVE_NAV] == 94);
	JAR_SceneVisual(actor, JAR_SCENE_BRIGHT, JAR_SCENE_BRIGHT);
	helper = JAR_VisualHelper(n);
	assert(helper && helper->s.otherEntityNum == n && helper->r.linked);
	JAR_SceneVisual(actor, JAR_SCENE_LHAND, 2);
	assert(helper == JAR_VisualHelper(n) && helper->s.frame == (JAR_SCENE_BRIGHT | 2));
	assert(count == commands);
	G_FreeEntity(actor);
	assert(!helper->inuse && !JAR_VisualHelper(n));
}

static void RoffAndSkip(void)
{
	float x = 60;
	int start = level.time;
	memset(blob, 0, sizeof(blob));
	memcpy(blob, "ROFF", 4);
	blob[4] = 2; blob[8] = 2; blob[12] = 50; blob[16] = 1;
	memcpy(blob + 20, &x, sizeof(x));
	blob[48] = 1;
	float yaw = 20;
	memcpy(blob + 52, &x, sizeof(x));
	memcpy(blob + 68, &yaw, sizeof(yaw));
	memcpy(blob + 84, "fov 55", 7);
	length = 91;
	JAR_SceneCamera("enable");
	// ROFF offsets start at the explicitly authored position.
	JAR_SceneCamera("move 0 0 0 0");
	JAR_SceneCamera("pan 0 0 0 0 0 0 0");
	assert(JAR_LoadCameraPath("maps/camera"));
	JAR_SceneFrame();
	level.time = start + 25;
	JAR_SceneFrame();
	assert(g_entities[jarScene.cameraNum].s.origin2[0] == 30);
	assert(g_entities[jarScene.cameraNum].s.speed == 55);
	level.time = start + 75;
	JAR_SceneFrame();
	assert(g_entities[jarScene.cameraNum].s.origin2[0] == 60);
	assert(g_entities[jarScene.cameraNum].s.angles2[YAW] == 10);
	level.time = start + 100;
	JAR_SceneCamera("move 100 0 0 1000");
	assert(jarScene.pos[0].from == 60);
	blob[48] = 2;
	assert(!JAR_LoadCameraPath("maps/camera"));
	assert(!JAR_LoadCameraPath("../bad"));
	assert(JAR_SceneSkip() && advancing && !JAR_SceneCanSkip());
	g_entities[2].s.number = 2;
	jarScene.skipOwner = 2;
	g_entities[2].inuse = qtrue;
	Q_strncpyz(jarScene.skip, "mission/outro_skip", sizeof(jarScene.skip));
	assert(!JAR_SceneSkip());
	assert(JAR_SceneActive());
	JAR_SceneFrame();
	assert(!advancing);
	assert(!JAR_SceneActive() && lastReset == 2 && runner == 1 && !strcmp(scriptName, "scripts/mission/outro_skip"));
}

#include "mp_campaign_scene_save.inc"

static void HandOffOrders(void)
{
	static gclient_t follower;
	static gNPC_t orders;
	Setup();
	gentity_t *actor = G_TrySpawn();
	gentity_t *original = &g_entities[0], *next = &g_entities[2];
	actor->NPC = &orders;
	actor->client = &follower;
	follower.leader = orders.goalEntity = orders.watchTarget = actor->enemy = original;
	next->health = original->health = 100;
	jarScene.skipOwner = 0;
	JAR_SceneHandoff(0, 2);
	assert(jarScene.skipOwner == 2);
	assert(follower.leader == next && orders.goalEntity == next && orders.watchTarget == next);
	assert(actor->enemy == original); // A freely chosen combat target is not an order.
	follower.leader = NULL;
	orders.scriptFlags = SCF_LOCKED_ENEMY;
	actor->enemy = next;
	JAR_SceneHandoff(2, 0);
	assert(actor->enemy == original && orders.goalEntity == original && orders.watchTarget == original);
	next->flags |= FL_NOTARGET;
	JAR_SceneHandoff(0, 2);
	assert(actor->enemy == original && orders.goalEntity == original);
	next->flags &= ~FL_NOTARGET;
	next->health = 0;
	JAR_SceneHandoff(0, 2);
	assert(actor->enemy == original);
	next->health = 100;
	follower.leader = orders.watchTarget = original;
	orders.charmedTime = level.time + 1;
	JAR_SceneHandoff(0, 2);
	assert(follower.leader == original && orders.watchTarget == original && actor->enemy == original);
	orders.charmedTime = level.time;
	orders.controlledTime = level.time + 1;
	JAR_SceneHandoff(0, 2);
	assert(follower.leader == original && orders.watchTarget == original && actor->enemy == original);
	orders.controlledTime = level.time;
	actor->inuse = qfalse;
	JAR_SceneHandoff(0, 2);
	assert(follower.leader == original && orders.goalEntity == original);
}

static void Vote(void)
{
	usercmd_t cmd = {0};
	Setup();
	level.maxclients = 4;
	g_entities[3].inuse = qtrue;
	cmd.buttons = BUTTON_USE;
	JAR_CampaignVoteInput(&g_entities[1], &cmd, qtrue);
	JAR_CameraEnable();
	JAR_CampaignVoteInput(&g_entities[1], &cmd, qtrue);
	SceneVoteFrame();
	assert(!cmd.buttons && !strcmp(message, "jar_skipvote 0 4 0 0"));
	cmd.buttons = BUTTON_USE | BUTTON_TALK;
	JAR_CampaignVoteInput(&g_entities[2], &cmd, qtrue);
	assert(!sceneVote.voted[2]);
	assert(SceneVoteCast(3) && SceneVoteCast(3) && !SceneVoteCast(4));
	SceneVoteFrame();
	assert(!strcmp(message, "jar_skipvote 1 4 1 0") && !advancing);
	SceneVoterLeft(3);
	g_entities[3].inuse = qfalse;
	SceneVoteFrame();
	assert(!strcmp(message, "jar_skipvote 0 3 0 0"));
	assert(SceneVoteCast(0));
	SceneVoteFrame();
	assert(!advancing);
	cmd.buttons = 0;
	JAR_CampaignVoteInput(&g_entities[1], &cmd, qtrue);
	cmd.buttons = BUTTON_USE;
	JAR_CampaignVoteInput(&g_entities[1], &cmd, qtrue);
	SceneVoteFrame();
	assert(advancing && !strcmp(message, "jar_skipvote 2 3 0 2"));
	JAR_CameraDisable();
	assert(!advancing);
	cmd.buttons = BUTTON_USE;
	JAR_CampaignVoteInput(&g_entities[1], &cmd, qfalse);
	assert(!cmd.buttons);
	JAR_CameraEnable();
	cmd.buttons = BUTTON_USE;
	JAR_CampaignVoteInput(&g_entities[1], &cmd, qtrue);
	SceneVoteFrame();
	assert(!sceneVote.votes);
	assert(SceneVoteCast(1));
	g_entities[3].inuse = qtrue;
	SceneVoteFrame();
	assert(!advancing && sceneVote.players == 4);
	assert(SceneVoteCast(3));
	SceneVoteFrame();
	assert(advancing && sceneVote.votes == 2);
	JAR_CameraDisable();
	JAR_CameraEnable();
	assert(SceneVoteCast(1));
	level.maxclients = 2;
	SceneVoteFrame();
	assert(advancing && sceneVote.votes == 1 && sceneVote.players == 2);
	level.time += 180001;
	JAR_SceneFrame();
	SceneVoteFrame();
	assert(!advancing && !sceneVote.votes);
	level.maxclients = 1;
	assert(SceneVoteCast(0));
	SceneVoteFrame();
	assert(advancing);
	JAR_CameraDisable();
	assert(!advancing && !SceneVoteCast(0));
}

static void LookPoints(void)
{
	gentity_t *mark = G_TrySpawn();
	int n = mark->s.number;
	mark->classname = "info_notnull";
	JAR_SceneShowMark(n);
	assert(!mark->r.linked);
	JAR_CameraEnable();
	assert(filming);
	JAR_SceneShowMark(n);
	JAR_SceneShowMark(n);
	JAR_SceneRetireMarks(qfalse);
	assert(mark->r.linked && mark->r.svFlags == SVF_BROADCAST && JAR_SceneTemporaryPoint(n));
	JAR_SceneShowMark(n);
	JAR_SceneRetireMarks(qfalse);
	assert(mark->r.linked);
	JAR_SceneRetireMarks(qfalse);
	assert(!mark->r.linked && !mark->r.svFlags);
	mark->r.svFlags = SVF_NOCLIENT;
	JAR_SceneShowMark(n);
	assert(!mark->r.linked && mark->r.svFlags == SVF_NOCLIENT);
	mark->r.svFlags = 0;
	mark->classname = "target_position";
	JAR_SceneShowMark(n);
	assert(mark->r.linked);
	JAR_SceneRetireMarks(qtrue);
	assert(!mark->r.linked && !mark->r.svFlags && !JAR_SceneTemporaryPoint(n));
	JAR_CameraDisable();
	assert(!filming);
	assert(!JAR_SceneWaitComplete(0, 25, 0) && JAR_SceneWaitComplete(0, 50, 0));
	assert(!JAR_SceneWaitComplete(0, 75, 50) && JAR_SceneWaitComplete(0, 100, 50));
	assert(!JAR_SceneWaitComplete(0, 4875, 4850) && JAR_SceneWaitComplete(0, 4900, 4850));
	assert(!JAR_SceneWaitComplete(0, 4875, 4874) && JAR_SceneWaitComplete(0, 4900, 4874));
	for (int tick = 16; tick <= 50; ++tick) {
		int clock = 0;
		for (int i = 0; i < 60; ++i) {
			const int start = clock;
			while (!JAR_SceneWaitComplete(start, clock, 50)) {
				clock += tick;
				assert(clock - start < 200);
			}
		}
		assert(clock >= 6000 && clock < 6000 + tick);
	}
	G_FreeEntity(mark);
}

static void Poses(void)
{
	static gclient_t client;
	static gNPC_t npc;
	gentity_t *ent = G_TrySpawn();
	jarSceneActor_t *actor = &jarActor[ent->s.number];
	playerState_t *ps = &client.ps;
	int now = level.time;
	ent->client = &client;
	ent->NPC = &npc;
	ent->s.eType = ET_NPC;
	ent->s.apos.trType = TR_INTERPOLATE;
	ent->health = 100;
	JAR_SceneAnimate(ent, qtrue, BOTH_SIT6, 700);
	JAR_SceneAnimate(ent, qtrue, -1, -1);
	JAR_SceneAnimate(ent, qfalse, BOTH_CIN_3, 250);
	JAR_SceneGaze(ent, 1);
	level.time += 50;
	ps->legsAnim = ps->torsoAnim = BOTH_STAND1;
	JAR_ScenePoseFrame(ent, actor);
	assert(ps->legsTimer == -1 && ent->s.legsAnim == BOTH_SIT6);
	assert(ps->torsoTimer == 200 && ent->s.torsoAnim == BOTH_CIN_3);
	assert(ent->s.hasLookTarget && ent->s.lookTarget == 1);
	assert(JAR_POSE_ELAPSED(level.time, ent->s.apos.trTime) == 50);
	assert(JAR_POSE_ELAPSED(100, JAR_POSE_TIME(-50)) == 150);
	++epochs[1];
	level.time += 200;
	JAR_ScenePoseFrame(ent, actor);
	assert(!ent->s.hasLookTarget && !actor->gaze && !ps->torsoTimer && !ent->s.apos.trDuration);
	assert(ps->legsTimer == -1 && ent->s.apos.trTime == JAR_POSE_TIME(now));
	JAR_SceneAnimate(ent, qtrue, BOTH_SIT6, 100);
	JAR_ScenePoseFrame(ent, actor);
	assert(ent->s.legsFlip && ent->s.apos.trTime == JAR_POSE_TIME(level.time));
	JAR_SceneAnimate(ent, qtrue, -1, 0);
	JAR_ScenePoseFrame(ent, actor);
	assert(!actor->legs.clip && !ent->s.apos.trTime);
	JAR_SceneAnimate(ent, qtrue, BOTH_CIN_5, -1);
	ent->health = 0;
	JAR_ScenePoseFrame(ent, actor);
	assert(!actor->legs.clip && !ent->s.apos.trTime);
	ent->health = 100;
	client.NPC_class = CLASS_VEHICLE;
	ent->NPC_type = "swoop";
	JAR_SceneAnimate(ent, qtrue, BOTH_CIN_1, -1);
	assert(!actor->legs.clip);
	ent->NPC_type = "swoop_cin";
	JAR_SceneAnimate(ent, qfalse, BOTH_CIN_8, -1);
	JAR_SceneAnimate(ent, qtrue, BOTH_CIN_8, -1);
	JAR_ScenePoseFrame(ent, actor);
	assert(!actor->torso.clip && !ent->s.apos.trDuration);
	assert(ent->s.legsAnim == BOTH_CIN_8 && ent->s.apos.trTime == JAR_POSE_TIME(level.time));
	G_FreeEntity(ent);
}

static void GestureHandoff(void)
{
	static gclient_t client;
	static gNPC_t npc;
	gentity_t *ent = G_TrySpawn();
	jarSceneActor_t *actor = &jarActor[ent->s.number];
	playerState_t *ps = &client.ps;
	int now;
	ent->client = &client;
	ent->NPC = &npc;
	ent->s.eType = ET_NPC;
	ent->s.apos.trType = TR_INTERPOLATE;
	ent->health = 100;
	JAR_SceneCamera("enable");
	now = level.time;
	JAR_SceneAnimate(ent, qtrue, BOTH_CIN_3, 150);
	JAR_SceneAnimate(ent, qfalse, BOTH_CIN_3, 150);
	JAR_ScenePoseFrame(ent, actor);
	level.time += 150;
	ent->s.legsAnim = ps->legsAnim = BOTH_STAND1;
	ps->legsTimer = 0;
	JAR_ScenePoseFrame(ent, actor);
	assert(!actor->legs.clip && !actor->torso.clip && !ps->legsTimer && !ps->torsoTimer);
	assert(ent->s.legsAnim == BOTH_CIN_3 && ent->s.torsoAnim == BOTH_CIN_3);
	assert(ps->legsAnim == BOTH_STAND1 && ent->s.apos.trTime == JAR_POSE_TIME(now));
	assert(ent->s.apos.trDuration == ent->s.apos.trTime);
	level.time += 25;
	JAR_SceneAnimate(ent, qtrue, BOTH_CIN_4, 100);
	JAR_SceneAnimate(ent, qfalse, BOTH_CIN_4, 100);
	JAR_ScenePoseFrame(ent, actor);
	assert(ent->s.legsAnim == BOTH_CIN_4 && ent->s.torsoAnim == BOTH_CIN_4);
	assert(ps->legsTimer == 100 && ps->torsoTimer == 100);
	ent->spawnflags = SFB_CINEMATIC | SFB_NOTSOLID | SFB_STARTINSOLID;
	ent->r.contents = 0;
	level.time += 125;
	ps->legsAnim = ps->torsoAnim = BOTH_STAND1;
	JAR_ScenePoseFrame(ent, actor);
	assert(ps->legsAnim == BOTH_CIN_4 && ps->torsoAnim == BOTH_CIN_4);
	assert(!ps->legsTimer && !ps->torsoTimer);
	assert(ent->s.apos.trTime == JAR_POSE_TIME(level.time - 125));
	level.time += 25;
	JAR_SceneAnimate(ent, qtrue, -1, 0);
	JAR_SceneAnimate(ent, qfalse, -1, 0);
	JAR_ScenePoseFrame(ent, actor);
	assert(!ent->s.apos.trTime && !ent->s.apos.trDuration);
	JAR_CameraDisable();
	G_FreeEntity(ent);
}

static void ScriptCadence(void)
{
	const int old = level.time, prev = level.previousTime;
	assert(JAR_ScriptStep());
	JAR_SceneCamera("enable");
	for (int step = 16; step <= 50; ++step) {
		int count = 0;
		level.time = 5025;
		for (int tick = 0; tick < 100; ++tick) {
			level.previousTime = level.time;
			level.time += step;
			count += JAR_ScriptStep();
		}
		assert(count == 2 * step);
	}
	level.time = 10025;
	level.previousTime = 10000;
	assert(!JAR_ScriptStep());
	jarScene.skipping = qtrue;
	assert(JAR_ScriptStep());
	jarScene.skipping = qfalse;
	level.time = old;
	level.previousTime = prev;
	JAR_CameraDisable();
}

static void EntryShot(void)
{
	gentity_t *actor = G_TrySpawn();
	static gclient_t performer;
	static gNPC_t ai;
	actor->client = &performer;
	actor->NPC = &ai;
	actor->s.origin[2] = 484;
	actor->r.currentOrigin[2] = 473;
	performer.ps.groundEntityNum = ENTITYNUM_WORLD;
	JAR_SceneMissionStart(qfalse);
	level.time += 25;
	++level.framenum;
	JAR_SceneCamera("enable");
	assert(JAR_SceneOpeningAim());
	assert(performer.idleTime == level.time - 350);
	assert(advancing && !JAR_SceneAdvancing() && JAR_SceneCanSkip());
	G_FreeEntity(actor);
	gentity_t *cam = &g_entities[jarScene.cameraNum];
	JAR_SceneCamera("move 0 0 0 0");
	JAR_SceneCamera("move 600 0 0 6000");
	JAR_SceneCamera("zoom 40 5000");
	JAR_SceneCamera("fade 0 0 0 1 0 0 0 0 2000");
	assert(cam->s.time == level.time - 1950);
	// The initial 150 ms of simulation do not consume any of the line.
	memset(blob, 0, sizeof(blob));
	blob[0] = blob[417] = 0xff;
	blob[1] = blob[418] = 0xfb;
	blob[2] = blob[419] = 0x90;
	length = 834;
	JAR_SceneVoice(&g_entities[1], 96, "sound/chars/actor/opening", CHAN_VOICE, qtrue);
	assert(jarScene.voiceStart == level.time + 150 && jarScene.voiceLength == 52);
	assert(jarActor[1].voiceEnd == jarScene.voiceStart + 52);
	level.time += 125;
	JAR_SceneFrame();
	assert(advancing && !JAR_SceneAdvancing());
	level.time += 25;
	JAR_SceneFrame();
	assert(!advancing && !JAR_SceneAdvancing() && JAR_SceneCanSkip());
	assert(cam->s.time == level.time - 2100 && jarScene.fadeStart == cam->s.time);
	assert(jarActor[1].voiceEnd == level.time + 52);
	JAR_SceneVoice(&g_entities[1], 97, "sound/chars/actor/reply", CHAN_VOICE, qtrue);
	assert(jarScene.voiceStart == level.time && jarActor[1].voiceEnd == level.time + 52);
	assert(fabsf(cam->s.origin2[0] - 210.0f) < 0.001f);
	assert(fabsf(cam->s.speed - 69.0f) < 0.001f);
	// Only the initial frame receives the SP client startup offset.
	level.time += 25;
	JAR_SceneCamera("move 360 0 0 1000");
	assert(jarScene.pos[0].start == level.time);
	level.time += 874;
	assert(JAR_SceneOpeningAim());
	++level.time;
	assert(!JAR_SceneOpeningAim());
	JAR_CameraDisable();

	// A touch script starts on the same tick as entry, one SP
	// frame earlier than a scheduled runner. A vote still interrupts.
	JAR_SceneMissionStart(qfalse);
	JAR_CameraEnable();
	assert(g_entities[jarScene.cameraNum].s.time == level.time - 1900);
	assert(advancing && !JAR_SceneAdvancing());
	level.time += 100;
	assert(JAR_CameraCommandTime() == level.time - 2000);
	assert(JAR_SceneSkip() && !jarSceneEntryUntil && JAR_SceneAdvancing());
	JAR_CameraDisable();
	assert(!advancing && !JAR_SceneAdvancing());

	// Two linked runners take the same two SP steps at every rate.
	for (int step = 16; step <= 50; ++step) {
		JAR_SceneMissionStart(qfalse);
		level.time += 2 * step;
		level.framenum += 2;
		JAR_CameraEnable();
		assert(g_entities[jarScene.cameraNum].s.time == level.time - 2000);
		assert(jarSceneEntryUntil == level.time + 100);
		JAR_CameraDisable();
		assert(!advancing);
	}

	// A guest can trigger the opening before the leader sends a command.
	const int maxclients = level.maxclients;
	level.maxclients = 3;
	usercmd_t cmd = {0};
	JAR_SceneMissionStart(qtrue);
	level.time += 375;
	gentity_t *guest = &g_entities[2];
	const team_t team = guest->client->sess.sessionTeam;
	guest->client->sess.sessionTeam = TEAM_SPECTATOR;
	JAR_SceneInput(guest, &cmd);
	assert(jarWaitForTouch);
	guest->client->sess.sessionTeam = TEAM_FREE;
	guest->r.svFlags |= SVF_BOT;
	JAR_SceneInput(guest, &cmd);
	assert(jarWaitForTouch);
	guest->r.svFlags &= ~SVF_BOT;
	JAR_SceneInput(guest, &cmd);
	assert(!jarWaitForTouch && jarEntryTime == level.time);
	guest->client->sess.sessionTeam = team;
	level.time += 25;
	++level.framenum;
	JAR_CameraEnable();
	assert(g_entities[jarScene.cameraNum].s.time == level.time - 1950);
	assert(advancing && !JAR_SceneAdvancing());
	JAR_CameraDisable();
	assert(!advancing);
	level.maxclients = maxclients;

	JAR_SceneMissionStart(qfalse);
	restoring = qtrue;
	JAR_CameraEnable();
	assert(!advancing && !jarSceneEntryUntil);
	assert(g_entities[jarScene.cameraNum].s.time == level.time);
	JAR_CameraDisable();
	restoring = qfalse;
	JAR_SceneMissionStart(qfalse);
	level.time += 1000;
	JAR_CameraEnable();
	assert(!advancing && !jarSceneEntryUntil);
	assert(g_entities[jarScene.cameraNum].s.time == level.time);
	JAR_CameraDisable();
}

int main(void)
{
	int count;
	Setup();
	ScriptedJump();
	JumpHandoff();
	Shot();
	Movie();
	SpeechAndActors();
	Poses();
	FlightAndVisuals();
	RoffAndSkip();
	Checkpoint();
	HandOffOrders();
	Vote();
	ScriptCadence();
	EntryShot();
	GestureHandoff();
	LookPoints();
	campaign = qfalse;
	count = commands;
	JAR_SceneFrame();
	JAR_SceneJoin(1);
	assert(commands == count);
	return 0;
}
