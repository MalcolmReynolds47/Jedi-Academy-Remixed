// SPDX-License-Identifier: GPL-2.0-only
// Exercise the native game checkpoint and timer code with deterministic
// actor factories, VM imports and a synthetic BSP. No game process or assets.
#include "qcommon/q_shared.h"
#include "game/bg_public.h"
#include "game/b_local.h"
#include "game/w_saber.h"
#include "game/bg_vehicles.h"
#include "game/g_jar_campaign_world_private.h"
#include "game/g_jar_sandbox.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;
static gameImport_t imports;
gameImport_t *trap = &imports;
gitem_t bg_itemlist[3];
int bg_numItems = 3;

static qboolean enabled = qtrue;
static unsigned epochs[MAX_GENTITIES];
static unsigned char arena[65536];
static int used, portals, callbacks, spawned, began, commandOrder;
static char mapName[64] = "test_mission";
static char checksum[64] = "12345";
static gclient_t players[2], actors[8];
static gNPC_t brains[8];
static Vehicle_t vehicles[8];

qboolean JAR_CampaignActive(void) { return enabled; }
unsigned JAR_MP_EntityEpoch(int n) { return epochs[n]; }
static void Fatal(int code, const char *text, ...) { exit(2); }
static void Print(const char *text, ...) {
	va_list ap;
	va_start(ap, text);
	vfprintf(stderr, text, ap);
	va_end(ap);
}
void (QDECL *Com_Error)(int code, const char *text, ...) = Fatal;
void (QDECL *Com_Printf)(const char *text, ...) = Print;

char *QDECL va(const char *fmt, ...)
{
	static char value[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(value, sizeof(value), fmt, ap);
	va_end(ap);
	return value;
}

int QDECL Com_sprintf(char *out, int size, const char *fmt, ...)
{
	int n;
	va_list ap;
	va_start(ap, fmt);
	n = vsnprintf(out, size, fmt, ap);
	va_end(ap);
	return n;
}

static void Config(int n, char *out, int size)
{
	const char *name = n == CS_MODELS + 25 ? "models/thing.md3" :
		n == CS_SOUNDS + 14 ? "sound/item.wav" : "";
	Q_strncpyz(out, name, size);
}
static void GetString(const char *name, char *out, int size)
{
	Q_strncpyz(out, !strcmp(name, "mapname") ? mapName : checksum, size);
}
static void Portal(sharedEntity_t *e, qboolean open)
{
	CHECK(e->r.bmodel);
	portals += open ? 1 : -1;
}
static void Unlink(sharedEntity_t *e) { e->r.linked = qfalse; }
static void Link(sharedEntity_t *e) { e->r.linked = qtrue; }
void *G_Alloc(int bytes)
{
	void *p = arena + used;
	used += (bytes + 7) & ~7;
	CHECK(used <= sizeof(arena));
	return p;
}
char *G_NewString(const char *text)
{
	char *p = G_Alloc((int)strlen(text) + 1);
	return strcpy(p, text);
}
int G_ModelIndex(const char *name) { return !strcmp(name, "models/thing.md3") ? 55 : 20; }
int G_SoundIndex(const char *name) { return !strcmp(name, "sound/item.wav") ? 44 : 12; }
void RegisterItem(gitem_t *item) { CHECK(item == &bg_itemlist[1]); }
void G_SetOrigin(gentity_t *e, vec3_t origin)
{
	VectorCopy(origin, e->s.pos.trBase);
	VectorCopy(origin, e->r.currentOrigin);
}
void G_SetAngles(gentity_t *e, vec3_t angles) { VectorCopy(angles, e->r.currentAngles); }
qboolean G_SpawnInt(const char *key, const char *defaultString, int *out) { return qfalse; }
qboolean G_SpawnFloat(const char *key, const char *defaultString, float *out) { return qfalse; }
void BG_ClearRocketLock(playerState_t *ps)
{
	ps->rocketLockIndex = ENTITYNUM_NONE;
	ps->rocketLockTime = -1;
	ps->rocketLastValidTime = ps->rocketTargetTime = 0;
}
void BG_EvaluateTrajectory(const trajectory_t *t, int atTime, vec3_t p) { VectorCopy(t->trBase, p); }

gentity_t *G_TrySpawn(void)
{
	int i;
	for (i = MAX_CLIENTS; i < MAX_CLIENTS + 100; ++i) {
		gentity_t *e = &g_entities[i];
		if (e->inuse)
			continue;
		memset(e, 0, sizeof(*e));
		e->s.number = i;
		e->r.ownerNum = ENTITYNUM_NONE;
		e->inuse = qtrue;
		e->classname = "noclass";
		++epochs[i];
		if (level.num_entities <= i)
			level.num_entities = i + 1;
		return e;
	}
	return NULL;
}
void G_FreeEntity(gentity_t *e)
{
	CHECK(e->inuse && e->s.number >= MAX_CLIENTS);
	JAR_CW_Forget(e);
	TIMER_Clear2(e);
	e->inuse = qfalse;
}

static void Think(gentity_t *e) { ++callbacks; }
static void Reached(gentity_t *e) { ++callbacks; }
static void Blocked(gentity_t *e, gentity_t *by) { ++callbacks; }
static void Touch(gentity_t *e, gentity_t *other, trace_t *trace) { ++callbacks; }
static void Use(gentity_t *e, gentity_t *other, gentity_t *activator) { ++callbacks; }
static void Pain(gentity_t *e, gentity_t *other, int damage) { ++callbacks; }
static void Die(gentity_t *e, gentity_t *inflictor, gentity_t *attacker, int dmg, int mod) { ++callbacks; }
static void Unknown(gentity_t *e) { CHECK(0); }

const jarCWCallback_t JAR_CW_Callbacks_g_spawn[] = {
	JAR_CW_BIND(1, think, Think), JAR_CW_BIND(2, reached, Reached),
	JAR_CW_BIND(3, blocked, Blocked), JAR_CW_BIND(4, touch, Touch),
	JAR_CW_BIND(5, use, Use), JAR_CW_BIND(6, pain, Pain), JAR_CW_BIND(7, die, Die), {0}
};
const jarCWCallback_t JAR_CW_Callbacks_g_jar_campaign[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_target[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_trigger[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_mover[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_misc[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_items[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_weapon[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_ICARUScb[] = {{0}};
static int retiredTurrets;
void bottom_die(gentity_t *e, gentity_t *inflictor, gentity_t *attacker, int dmg, int mod) { CHECK(0); }
void turretG2_set_models(gentity_t *e, qboolean dying)
{
	CHECK(dying && e->s.modelGhoul2);
	e->s.modelGhoul2 = 0;
	++retiredTurrets;
}
const jarCWCallback_t JAR_CW_Callbacks_g_turret[] = {JAR_CW_BIND(1006, die, bottom_die), {0}};
const jarCWCallback_t JAR_CW_Callbacks_g_turret_G2[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_NPC_spawn[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_NPC[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_NPC_AI_Sentry[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_NPC_behavior[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_combat[] = {{0}};
const jarCWCallback_t JAR_CW_Callbacks_g_object[] = {{0}};

#include "game/g_jar_campaign_rail.inc"
static struct { gentity_t *camera; } jarMonitors[MAX_CLIENTS];
static void JAR_ReleaseMonitor(int n, qboolean fire)
{
	CHECK(!fire);
	jarMonitors[n].camera = NULL;
}
#include "game/g_jar_campaign_world_rail.inc"

typedef struct {
	unsigned epoch;
	qboolean authored, performer, ready, unarmed, noDelay, hardOnly;
	float turf;
	vec3_t home;
	const char *cameraGroup;
} jarCastMember_t;
static jarCastMember_t jarCast[MAX_GENTITIES];
qboolean JAR_CampaignActor(const gentity_t *actor)
{
	int n = actor->s.number;
	return jarCast[n].authored && epochs[n] == jarCast[n].epoch ? qtrue : qfalse;
}
#ifndef NSF_DROP_TO_FLOOR
#define NSF_DROP_TO_FLOOR 1
#endif
static void NPC_Spawn(gentity_t *e, gentity_t *b, gentity_t *a) {}
void NPC_Begin(gentity_t *e)
{
	CHECK(JAR_CW_Recreating());
	++began;
	e->think = Think;
}
static gentity_t *NPC_Spawn_Do(gentity_t *source)
{
	gentity_t *actor = G_TrySpawn();
	gentity_t *goal = G_TrySpawn();
	CHECK(actor && goal && spawned < ARRAY_LEN(actors));
	actor->ghoul2 = actor;
	actor->NPC = &brains[spawned];
	actor->client = &actors[spawned];
	actor->classname = "NPC";
	actor->NPC_type = G_NewString(source->NPC_type);
	if (!strcmp(actor->NPC_type, "test_enemy"))
		actor->client->NPC_class = CLASS_ROCKETTROOPER;
	actor->s.eType = ET_NPC;
	actor->NPC->tempGoal = goal;
	goal->classname = "NPC_goal";
	goal->parent = actor;
	if (!strcmp(source->classname, "NPC_Vehicle"))
		actor->m_pVehicle = &vehicles[spawned];
	JAR_CW_ActorSpawn(source, actor);
	++spawned;
	return actor;
}
#include "game/g_jar_campaign_world_actor.inc"

static int oldActor;
qboolean JAR_SceneTemporaryPoint(int n)
{
	return g_entities[n].classname && !strcmp(g_entities[n].classname, "info_notnull") ? qtrue : qfalse;
}
int JAR_SceneSave(void *out, int capacity)
{
	if (out) {
		if (capacity < 8)
			return 0;
		memcpy(out, "SCENE123", 8);
	}
	return 8;
}
qboolean JAR_SceneLoad(const void *data, int bytes, const int *map, int count, qboolean validate)
{
	if (bytes != 8 || memcmp(data, "SCENE123", 8) || count != MAX_GENTITIES || map[oldActor] < 0)
		return qfalse;
	if (!validate) {
		CHECK(commandOrder == 0 && g_entities[map[oldActor]].NPC);
		++commandOrder;
	}
	return qtrue;
}
static int ScriptSave(void *out, int capacity)
{
	if (out) {
		if (capacity < 8)
			return 0;
		memcpy(out, "ICARUS12", 8);
	}
	return 8;
}
static qboolean ScriptLoad(const void *data, int bytes, const int *map, int count, qboolean validate)
{
	if (bytes != 8 || memcmp(data, "ICARUS12", 8) || count != MAX_GENTITIES || map[oldActor] < 0)
		return qfalse;
	if (!validate) {
		CHECK(commandOrder == 1 && g_entities[map[oldActor]].NPC);
		++commandOrder;
	}
	return qtrue;
}

// The deterministic world fixture has no movement module.
#include "game/anims.h"
int BG_InGrappleMove(int anim) { return anim == BOTH_PLAYER_PA_1 ? 3 : 0; }
qboolean BG_InSaberLock(int anim) { return anim == BOTH_BF1LOCK || anim == BOTH_LK_S_DL_S_L_1; }
#include "game/g_jar_saber_lock.h"
qboolean JAR_MP_AutonomousNPC(const gentity_t *e) { return e->NPC && e->inuse; }
#include "game/g_jar_party_grapple.inc"
#include "../../shared/qcommon/jar_galak_surfaces.h"
const char *bgToggleableSurfaces[BG_NUM_TOGGLEABLE_SURFACES] = { "helmet", "head" };
#define TURN_ON 0
#define TURN_OFF 0x100
#include "game/g_npc_surfaces.inc"
static int restoredSurfaces;
static qboolean SetSurface(void *model, const char *name, int flags)
{
	gentity_t *actor = (gentity_t *)model;
	CHECK(actor && !strcmp(actor->NPC_type, "test_enemy"));
	if (!strcmp(name, "helmet") && flags == TURN_OFF)
		restoredSurfaces |= 1;
	else if (!strcmp(name, "head") && flags == TURN_ON)
		restoredSurfaces |= 2;
	else
		CHECK(0);
	return qtrue;
}

static qboolean blockedCeiling, scriptedCeiling;
qboolean JAR_CampaignAmbusher(gentity_t *actor)
{
	return actor->client && actor->client->noclip && (actor->spawnflags & JSF_AMBUSH);
}
void NPC_SetAnim(gentity_t *e, int type, int anim, int priority)
{
	CHECK(type == SETANIM_BOTH && anim == BOTH_CEILING_CLING);
	e->client->ps.torsoAnim = e->client->ps.legsAnim = anim;
}
static qboolean runningScene(int id) { return scriptedCeiling; }
static qboolean travelLocked;
qboolean JAR_SceneTravelLocked(void) { return travelLocked; }
int TAG_GetOrigin2(const char *owner, const char *name, vec3_t origin)
{
	if (owner || Q_stricmp(name, "aloraChoiceNav1")) return 0;
	VectorSet(origin, 64, 16, 32);
	return 1;
}
static qboolean pendingTask(sharedEntity_t *ent, int id) { return ent->taskID[id] >= 0; }
static void completeTask(sharedEntity_t *ent, int id)
{
	CHECK(id == TID_MOVE_NAV && ent->taskID[id] == 54);
	ent->taskID[id] = -1;
}
static void ceilingTrace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	CHECK(start[2] == 224 && VectorCompare(start, end) && pass == MAX_CLIENTS);
	memset(tr, 0, sizeof(*tr));
	tr->fraction = 1;
	tr->startsolid = blockedCeiling;
}

qboolean JAR_CampaignFloorUnit(const gentity_t *e)
{
	return e->use == Use && (!strcmp(e->classname, "misc_shield_floor_unit") ||
		!strcmp(e->classname, "misc_ammo_floor_unit"));
}
#include "game/g_jar_campaign_world.inc"
#include "game/g_jar_campaign_balance.inc"
#include "game/g_jar_bast_ascent.h"

qboolean NPC_PlayerInPlay(const gentity_t *ent)
{
	return ent && ent->s.number >= 0 && ent->s.number < level.maxclients && ent->inuse && ent->health > 0;
}

// A narrow ring, a shaft and two raised landings. Keep the collision
// fixtures independent of the retail map and the navigation graph.
static int ascentBlock, ascentSegments;
static void ascentTrace(trace_t *tr, const vec3_t from, const vec3_t mins, const vec3_t maxs,
	const vec3_t to, int pass, int mask, int capsule, int flags, int lod)
{
	CHECK(pass == MAX_CLIENTS && !capsule && !flags);
	memset(tr, 0, sizeof(*tr));
	tr->fraction = 1;
	if (!mins) {
		const float x = from[0]-512, y = from[1]-1024, radius = x*x+y*y;
		CHECK(mask == CONTENTS_SOLID && !maxs);
		if (radius < 300*300 || radius > 442*442) return;
	} else if (from[0] == to[0] && from[1] == to[1]) {
		CHECK(mask == MASK_NPCSOLID);
		if (ascentBlock == 1) return;
		VectorCopy(to, tr->endpos);
		tr->endpos[2] += 16;
	} else {
		CHECK(mask & CONTENTS_BODY);
		if (++ascentSegments == 9 && ascentBlock == 2) tr->fraction = .4f;
		if (ascentBlock == 3 && from[1] > 878 && to[1] < 878 &&
			from[0] + (to[0]-from[0])*(878-from[1])/(to[1]-from[1]) < 825)
			tr->fraction = .5f;
		return;
	}
	tr->fraction = .5f;
	tr->entityNum = ENTITYNUM_WORLD;
	tr->plane.normal[2] = 1;
}

static void upperGenerator(void)
{
	gentity_t actor = {0};
	gclient_t client = {0};
	vec3_t dir, mark = {648, 680, 5088};
	actor.s.number = MAX_CLIENTS;
	actor.client = &client;
	actor.r.mins[2] = -24;
	imports.Trace = ascentTrace;
	VectorSet(actor.r.currentOrigin, 368, 1352, 5080);
	CHECK(!JAR_BastLane(&actor, mark, dir));
	for (int step = 0; step < 90 && DistanceSquared(actor.r.currentOrigin, mark) > 28*28; ++step) {
		CHECK(JAR_BastRing(&actor, mark, dir));
		CHECK(!dir[2] && fabsf(VectorLength(dir)-1) < .001f);
		VectorMA(actor.r.currentOrigin, 20, dir, actor.r.currentOrigin);
	}
	CHECK(DistanceSquared(actor.r.currentOrigin, mark) <= 28*28);

	// The inside of a support can block every long chord at once.
	VectorSet(actor.r.currentOrigin, 801, 911, 5080);
	ascentBlock = 3;
	CHECK(JAR_BastRing(&actor, mark, dir) && dir[0] > .6f);
	ascentBlock = 0;

	VectorSet(actor.r.currentOrigin, 642, 676, 5080);
	VectorSet(mark, 788, 936, 5276);
	CHECK(!JAR_BastFlight(&actor, mark, 5392, dir));
	client.ps.gravity = 800;
	for (int blocked = 0; blocked < 3; ++blocked) {
		ascentSegments = 0;
		ascentBlock = blocked;
		CHECK(JAR_BastFlight(&actor, mark, 5392, dir) == !blocked);
		CHECK(ascentSegments == (blocked == 0 ? 20 : blocked == 1 ? 0 : 9));
	}
	ascentBlock = 0;
	VectorSet(actor.r.currentOrigin, 787, 937, 5272);
	VectorSet(mark, 940, 1156, 5532);
	CHECK(JAR_BastFlight(&actor, mark, 5608, dir));
	const float seconds = (mark[0]-actor.r.currentOrigin[0])/dir[0];
	CHECK(seconds > 1 && seconds < 2 && dir[2] > 0);
	CHECK(fabsf(actor.r.currentOrigin[1]+dir[1]*seconds-mark[1]) < .01f);
	CHECK(fabsf(actor.r.currentOrigin[2]+dir[2]*seconds-400*seconds*seconds-5528) < .01f);
	imports.Trace = ceilingTrace;
}

static void restoredAlora(void)
{
	static gentity_t actor, goal;
	static gclient_t client;
	static gNPC_t npc;
	enum { CHASE, MARKER, CLEARED, NEW_GOAL, SCRIPT, SCENE, BUSY, JUMP, AIRBORNE, NO_ENEMY,
		LOCKED, FROZEN, DIFFERENT_TAG, WRONG_MAP, WRONG_ACTOR, UNAFFILIATED };
	level.maxclients = 2;
	for (int i = 0; i < level.maxclients; ++i) {
		g_entities[i].s.number = i;
		g_entities[i].client = &players[i];
		g_entities[i].inuse = qtrue;
		g_entities[i].health = 100;
	}
	for (int mode = CHASE; mode <= UNAFFILIATED; ++mode) {
		JAR_CW_Init();
		memset(&actor, 0, sizeof(actor));
		memset(&npc, 0, sizeof(npc));
		memset(actor.taskID, -1, sizeof(actor.taskID));
		actor.client = &client;
		actor.NPC = &npc;
		actor.s.number = MAX_CLIENTS;
		actor.s.eType = ET_NPC;
		actor.health = 100;
		actor.inuse = actor.r.linked = qtrue;
		client.ps.groundEntityNum = mode == AIRBORNE ? ENTITYNUM_NONE : ENTITYNUM_WORLD;
		actor.enemy = mode == NO_ENEMY ? NULL : g_entities;
		actor.targetname = mode == WRONG_ACTOR ? "npc_alorals3" : "npc_aloraChoice1";
		npc.goalEntity = mode == MARKER ? &goal : mode == CLEARED ? NULL :
			mode == NEW_GOAL ? &g_entities[1] : actor.enemy;
		npc.tempGoal = &goal;
		npc.aiFlags = NPCAI_MOVING;
		npc.goalTime = 123;
		goal.inuse = qtrue;
		goal.flags = FL_NAVGOAL;
		VectorSet(goal.r.currentOrigin, 64, 16, mode == DIFFERENT_TAG ? 33 : 32);
		actor.taskID[TID_MOVE_NAV] = 54;
		actor.taskID[TID_CHAN_VOICE] = 55;
		jarCast[MAX_CLIENTS].authored = mode != UNAFFILIATED;
		jarCast[MAX_CLIENTS].epoch = epochs[MAX_CLIENTS];
		Q_strncpyz(level.mapname, mode == WRONG_MAP ? "maps/vjun2.bsp" : "maps/taspir2.bsp", sizeof(level.mapname));
		if (mode == JUMP) npc.jumpState = JS_JUMPING;
		if (mode == BUSY) npc.tempBehavior = BS_CINEMATIC;
		if (mode == FROZEN) actor.r.svFlags |= SVF_ICARUS_FREEZE;
		if (mode == LOCKED) npc.scriptFlags |= SCF_LOCKED_ENEMY;
		scriptedCeiling = mode == SCRIPT;
		travelLocked = mode == SCENE;
		gentity_t *before = npc.goalEntity;
		JAR_CW_ResumeAlora(&actor);
		CHECK(actor.taskID[TID_MOVE_NAV] == (mode <= CLEARED ? -1 : 54));
		CHECK(actor.taskID[TID_CHAN_VOICE] == 55);
		if (mode == MARKER) {
			CHECK(!npc.goalEntity && !(npc.aiFlags & NPCAI_MOVING));
		} else {
			CHECK(npc.goalEntity == before && npc.goalTime == 123 && (npc.aiFlags & NPCAI_MOVING));
		}
	}
	level.mapname[0] = 0;
}

// An older checkpoint can be between combat jumps, without a current
// player, or both. Neither condition alone permits completing the task.
static void delayedAlora(void)
{
	static gclient_t client;
	static gNPC_t npc;
	gentity_t *actor = &g_entities[MAX_CLIENTS], *goal = actor + 1;
	enum { AIR_ONLY, NO_TARGET, LAND_FIRST, TARGET_FIRST, DOWNED, REPLACED_TASK, REPLACED_GOAL,
		NEW_DESTINATION, REUSED_ACTOR, REUSED_GOAL, MOVED_TAG, NEW_SCRIPT, NEW_SCENE,
		NEW_LOCK, FROZEN, TRUE_JUMP, OTHER_MAP, OTHER_ACTOR, NO_NAV, DEAD, NEW_BEHAVIOR,
		FACE_ORDER, DEFEND_ORDER, NPC_TARGET, MARKER_FREED, RESET, NO_RESTORE };
	int recovered = 0;
	for (int mode = AIR_ONLY; mode <= NO_RESTORE; ++mode) {
		JAR_CW_Init();
		memset(actor, 0, sizeof(*actor));
		memset(goal, 0, sizeof(*goal));
		memset(&npc, 0, sizeof(npc));
		memset(&client, 0, sizeof(client));
		memset(actor->taskID, -1, sizeof(actor->taskID));
		level.maxclients = 2;
		level.num_entities = MAX_CLIENTS + 3;
		Q_strncpyz(level.mapname, "maps/taspir2.bsp", sizeof(level.mapname));
		actor->s.number = MAX_CLIENTS;
		actor->s.eType = ET_NPC;
		actor->inuse = actor->r.linked = qtrue;
		actor->client = &client;
		actor->health = 100;
		actor->NPC = &npc;
		actor->targetname = "npc_aloraChoice1";
		actor->taskID[TID_MOVE_NAV] = 54;
		actor->taskID[TID_CHAN_VOICE] = 55;
		jarCast[MAX_CLIENTS].authored = qtrue;
		jarCast[MAX_CLIENTS].epoch = epochs[MAX_CLIENTS];
		goal->inuse = qtrue;
		goal->s.number = MAX_CLIENTS + 1;
		goal->flags = FL_NAVGOAL;
		VectorSet(goal->r.currentOrigin, 64, 16, 32);
		npc.tempGoal = goal;
		npc.aiFlags = NPCAI_MOVING;
		npc.goalTime = 123;
		client.ps.groundEntityNum = mode == NO_TARGET ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
		if (mode == AIR_ONLY) actor->enemy = npc.goalEntity = g_entities;
		if (mode != NO_RESTORE) JAR_CW_ResumeAlora(actor);
		CHECK(actor->taskID[TID_MOVE_NAV] == 54);
		if (mode == LAND_FIRST) client.ps.groundEntityNum = ENTITYNUM_WORLD;
		if (mode == TARGET_FIRST) actor->enemy = &g_entities[1];
		if (mode == DOWNED) {
			client.ps.groundEntityNum = ENTITYNUM_WORLD;
			actor->enemy = g_entities;
			g_entities[0].health = 0;
		}
		if (mode == REPLACED_TASK) actor->taskID[TID_MOVE_NAV] = 56;
		if (mode == REPLACED_GOAL) {
			goal[1] = *goal;
			goal[1].s.number++;
			npc.tempGoal = goal + 1;
		}
		if (mode == NEW_DESTINATION) npc.goalEntity = goal + 1;
		if (mode == REUSED_ACTOR) jarCast[MAX_CLIENTS].epoch = ++epochs[MAX_CLIENTS];
		if (mode == REUSED_GOAL) ++epochs[MAX_CLIENTS + 1];
		if (mode == MOVED_TAG) ++goal->r.currentOrigin[2];
		if (mode == NEW_SCRIPT) scriptedCeiling = qtrue;
		if (mode == NEW_SCENE) travelLocked = qtrue;
		if (mode == NEW_LOCK) npc.scriptFlags = SCF_LOCKED_ENEMY;
		if (mode == FROZEN) actor->r.svFlags |= SVF_ICARUS_FREEZE;
		if (mode == TRUE_JUMP) npc.behaviorState = BS_JUMP;
		if (mode == OTHER_MAP) Q_strncpyz(level.mapname, "maps/vjun2.bsp", sizeof(level.mapname));
		if (mode == OTHER_ACTOR) actor->targetname = "npc_tempKyle";
		if (mode == NO_NAV) goal->flags = 0;
		if (mode == DEAD) actor->health = 0;
		if (mode == NEW_BEHAVIOR) actor->taskID[TID_BSTATE] = 56;
		if (mode == FACE_ORDER) actor->taskID[TID_ANGLE_FACE] = 56;
		if (mode == DEFEND_ORDER) npc.defendEnt = g_entities;
		if (mode == NPC_TARGET) actor->enemy = goal;
		if (mode == MARKER_FREED) goal->inuse = qfalse;
		if (mode == RESET) JAR_CW_Init();
		JAR_CW_RetryAlora();
		CHECK(actor->taskID[TID_MOVE_NAV] == (mode == REPLACED_TASK ? 56 : 54));

		// Returning to the same apparent state cannot rearm a cancelled retry.
		travelLocked = scriptedCeiling = qfalse;
		Q_strncpyz(level.mapname, "maps/taspir2.bsp", sizeof(level.mapname));
		actor->targetname = "npc_aloraChoice1";
		actor->health = 100;
		actor->r.svFlags = 0;
		g_entities[0].health = 100;
		goal->inuse = qtrue;
		npc.defendEnt = NULL;
		actor->taskID[TID_BSTATE] = actor->taskID[TID_ANGLE_FACE] = -1;
		actor->taskID[TID_MOVE_NAV] = 54;
		npc.scriptFlags = 0;
		npc.behaviorState = BS_DEFAULT;
		npc.tempGoal = goal;
		goal->flags = FL_NAVGOAL;
		goal->r.currentOrigin[2] = 32;
		client.ps.groundEntityNum = ENTITYNUM_WORLD;
		actor->enemy = &g_entities[mode & 1];
		npc.goalEntity = mode == NO_TARGET ? NULL : actor->enemy;
		JAR_CW_RetryAlora();
		if (mode <= DOWNED) {
			if (actor->taskID[TID_MOVE_NAV] == -1) ++recovered;
			else fprintf(stderr, "Missed restored landing case %d\n", mode);
		} else CHECK(actor->taskID[TID_MOVE_NAV] == 54);
		CHECK(actor->taskID[TID_CHAN_VOICE] == 55);
		CHECK(npc.goalEntity == (mode == NO_TARGET ? NULL : actor->enemy));
		CHECK(npc.goalTime == 123 && (npc.aiFlags & NPCAI_MOVING));
		actor->taskID[TID_MOVE_NAV] = 54;
		JAR_CW_RetryAlora();
		CHECK(actor->taskID[TID_MOVE_NAV] == 54);
	}
	CHECK(recovered == 5);
	level.mapname[0] = 0;
}

static void waitingCeilingGuard(void)
{
	static gentity_t actor;
	static gclient_t client;
	static gNPC_t npc;
	enum { FALLEN, SAVED, BLOCKED, SCRIPTED, SPOTTED, RELEASED, SHIFTED, MOVED,
		DROPPING, FROZEN, DIRECTED, SCENE };
	for (int mode = FALLEN; mode <= SCENE; ++mode) {
		jarCWCast_t cast = {0};
		memset(&actor, 0, sizeof(actor));
		memset(&client, 0, sizeof(client));
		memset(&npc, 0, sizeof(npc));
		actor.client = &client;
		actor.NPC = &npc;
		actor.s.number = MAX_CLIENTS;
		actor.r.linked = qtrue;
		actor.spawnflags = JSF_AMBUSH;
		if (mode == FROZEN) actor.r.svFlags |= SVF_ICARUS_FREEZE;
		if (mode == DIRECTED) npc.scriptFlags |= SCF_LOCKED_ENEMY;
		actor.enemy = mode == SPOTTED ? g_entities : NULL;
		client.noclip = mode != RELEASED;
		client.ps.saberHolstered = 2;
		if (mode == DROPPING) client.ps.pm_flags |= PMF_JAR_CEILING_DROP;
		cast.authored = cast.ready = qtrue;
		cast.performer = mode == SCENE;
		VectorSet(cast.home, 128, 96, 224);
		JAR_CW_WriteCast(&actor, &cast);
		VectorCopy(cast.home, actor.s.origin);
		if (mode == MOVED) actor.s.origin[0] += 64;
		VectorSet(actor.r.mins, -16, -16, -24);
		VectorSet(actor.r.maxs, 16, 16, 40);
		VectorSet(client.ps.origin, 128, mode == SHIFTED ? 196 : 110, 24);
		if (mode == SAVED) VectorCopy(cast.home, client.ps.origin);
		G_SetOrigin(&actor, client.ps.origin);
		client.ps.velocity[2] = -120;
		client.ps.groundEntityNum = ENTITYNUM_WORLD;
		client.ps.viewheight = 24;
		blockedCeiling = mode == BLOCKED;
		scriptedCeiling = mode == SCRIPTED;
		playerState_t before = client.ps;
		JAR_CW_ResumeAmbusher(&actor);
		CHECK(actor.r.linked);
		if (mode == FALLEN) {
			CHECK(VectorCompare(client.ps.origin, cast.home) && VectorCompare(actor.s.pos.trBase, cast.home));
			CHECK(VectorCompare(actor.r.currentOrigin, cast.home) && client.renderInfo.eyePoint[2] == 248);
			CHECK(!client.ps.velocity[2] && client.ps.groundEntityNum == ENTITYNUM_NONE);
			CHECK(actor.s.legsAnim == BOTH_CEILING_CLING && actor.s.torsoAnim == BOTH_CEILING_CLING);
		} else {
			CHECK(!memcmp(&client.ps, &before, sizeof(before)));
			CHECK(VectorCompare(actor.r.currentOrigin, before.origin));
		}
	}
	memset(&jarCast[MAX_CLIENTS], 0, sizeof(jarCast[MAX_CLIENTS]));
}

static void restoredSpawnerDifficulty(void)
{
	static gentity_t spawner;
	jarCWCast_t saved = {0};
	jarCastMember_t *m = &jarCast[MAX_CLIENTS];
	spawner.s.number = MAX_CLIENTS;
	m->epoch = epochs[MAX_CLIENTS];
	m->authored = m->hardOnly = qtrue;
	JAR_CW_ReadCast(&spawner, &saved);
	CHECK(saved.authored);
	JAR_CW_WriteCast(&spawner, &saved);
	CHECK(m->hardOnly);
	// A new occupant must not inherit the last spawner's difficulty.
	++epochs[MAX_CLIENTS];
	JAR_CW_WriteCast(&spawner, &saved);
	CHECK(m->authored && !m->hardOnly);
	memset(m, 0, sizeof(*m));
}

static void campaignDifficulty(void)
{
	int i, p, hp = 421, max = 500;
	jarEncounter_t boss = {0};
	jarCWMap_t wave = {0};
	level.numSpawnVars = 2;
	level.spawnVars[0][0] = "classname";
	level.spawnVars[0][1] = "NPC_Stormtrooper";
	level.spawnVars[1][0] = "targetname";
	level.spawnVars[1][1] = "enter_room";
	CHECK(JAR_CW_OrdinarySpawner(&wave) && wave.triggered);
	level.spawnVars[1][0] = "NPC_targetname";
	CHECK(!JAR_CW_OrdinarySpawner(&wave));
	level.spawnVars[1][0] = "deathscript";
	CHECK(!JAR_CW_OrdinarySpawner(&wave));
	level.spawnVars[1][0] = "spawnflags";
	level.spawnVars[1][1] = "33";
	CHECK(!JAR_CW_OrdinarySpawner(&wave));
	level.numSpawnVars = 0;
	for (i = 0; i < 100; ++i) {
		for (p = 1; p <= 4; ++p) {
			int pair, count = 0;
			max = CampaignBossMaximum(&boss, p, max, &hp);
			CHECK(max == 500 + (p - 1) * 175);
			CHECK(hp == (421 * max + 250) / 500);
			CHECK(CampaignBossDamage(50, p) == 50 + (p - 1) * 5);
			for (pair = 1; pair <= 12; ++pair) {
				count += CampaignWantsPartner(pair, p);
				CHECK(CampaignWantsPartner(pair, p) == CampaignWantsPartner(-pair, p));
			}
			CHECK(count == 4 * (p - 1));
		}
	}
	CHECK(CampaignBossDamage(10000, 4) == 10000);
	hp = 205;
	max = CampaignBossMaximum(&boss, 1, max, &hp);
	CHECK(hp == 100 && max == 500);
	hp = 2;
	max = CampaignBossMaximum(&boss, 4, max, &hp);
	CHECK(max == 1025 && hp == 4);
	max = CampaignBossMaximum(&boss, 1, max, &hp);
	CHECK(max == 500 && hp == 2);
	hp = 1;
	CHECK(CampaignBossMaximum(&boss, 4, max, &hp) == 1025 && hp == 1);
	hp = 0;
	CHECK(CampaignBossMaximum(&boss, 4, max, &hp) == max && !hp);
}

static gentity_t *door, *spawner, *wall, *pickup, *rail, *counter;
static int unitOccupied, unitChecks;
static int unitBox(const vec3_t low, const vec3_t high, int *list, int limit)
{
	CHECK(commandOrder == 2 && low[2] == 1024 && high[2] == 1056 && limit > 2);
	++unitChecks;
	list[0] = door->s.number;
	list[1] = 1;
	return unitOccupied ? 2 : 1;
}
static qboolean unitContact(const vec3_t low, const vec3_t high, const sharedEntity_t *other, int capsule)
{
	CHECK(other == (sharedEntity_t *)door);
	return qfalse;
}

static gentity_t *mapEntity(char *name, char *model)
{
	gentity_t *e = G_TrySpawn();
	level.numSpawnVars = 1;
	level.spawnVars[0][0] = "classname";
	level.spawnVars[0][1] = name;
	JAR_CW_MapSpawn(e, qfalse);
	e->classname = name;
	e->model = model;
	e->r.bmodel = model ? qtrue : qfalse;
	e->r.linked = qtrue;
	return e;
}
static void baseMap(int time, int extra)
{
	int i;
	level.time = time;
	level.maxclients = 2;
	level.num_entities = MAX_CLIENTS;
	memset(g_entities, 0, (MAX_CLIENTS + 100) * sizeof(*g_entities));
	memset(jarCast, 0, sizeof(jarCast));
	memset(&jarRail, 0, sizeof(jarRail));
	restoredSurfaces = 0;
	memset(actors, 0, sizeof(actors));
	memset(vehicles, 0, sizeof(vehicles));
	memset(brains, 0, sizeof(brains));
	memset(players, 0, sizeof(players));
	TIMER_Clear();
	used = spawned = began = portals = callbacks = commandOrder = 0;
	for (i = 0; i < 2; ++i) {
		g_entities[i].client = &players[i];
		g_entities[i].s.number = i;
		g_entities[i].inuse = qtrue;
	}
	JAR_CW_Init();
	for (i = 0; i < extra; ++i)
		G_TrySpawn()->classname = "unrelated";
	level.spawning = qtrue;
	door = mapEntity("func_door", "*1");
	door->s.eType = ET_MOVER;
	door->health = 100;
	spawner = mapEntity("NPC_spawner", NULL);
	spawner->NPC_type = "test_enemy";
	wall = mapEntity("func_breakable", "*2");
	pickup = mapEntity("item_shield", NULL);
	// The second and fourth BSP entries keep their identities with unrelated
	// helpers allocated first, including when rebuilding a saved world.
	CHECK(JAR_CW_MapOrdinal(spawner) == 2 && JAR_CW_MapOrdinal(pickup) == 4);
	CHECK(!JAR_CW_MapOrdinal(NULL) && !JAR_CW_MapOrdinal(&g_entities[0]));
	if (extra) CHECK(!JAR_CW_MapOrdinal(&g_entities[MAX_CLIENTS]));
	level.mBSPInstanceDepth = 1;
	CHECK(!JAR_CW_MapOrdinal(pickup));
	level.mBSPInstanceDepth = 0;
	pickup->item = &bg_itemlist[1];
	pickup->s.eType = ET_ITEM;
	pickup->s.modelindex = 1;
	pickup->touch = Touch;
	mapEntity("info_notnull", NULL)->r.svFlags = SVF_BROADCAST;
	counter = mapEntity("target_counter", NULL);
	counter->count = 3;
	counter->use = Use;
	rail = mapEntity("rail_mover", "*3");
	rail->s.eType = ET_MOVER;
	jarRail.trackCount = jarRail.moverCount = 1;
	jarRail.movers[0].entity = rail;
	jarRail.movers[0].epoch = JAR_MP_EntityEpoch(rail->s.number);
	jarRail.movers[0].track = &jarRail.tracks[0];
	jarRail.ready = qtrue;
	// The old MP filter discarded this shield before the checkpoint.
	gentity_t *shield = mapEntity("misc_shield_floor_unit", NULL);
	shield->use = Use;
	shield->count = 75;
	shield->r.currentOrigin[2] = 1024;
	shield->r.maxs[2] = 32;
	gentity_t *ammo = mapEntity("misc_ammo_floor_unit", NULL);
	ammo->use = Use;
	ammo->count = 75;
	level.spawning = qfalse;
	CHECK(!JAR_CW_MapOrdinal(spawner));
}

static gentity_t *findEntity(const char *className, const char *actorType)
{
	int i;
	for (i = MAX_CLIENTS; i < level.num_entities; ++i) {
		gentity_t *e = &g_entities[i];
		if (e->inuse && !strcmp(e->classname, className) &&
			(!actorType || (e->NPC_type && !strcmp(e->NPC_type, actorType))))
			return e;
	}
	return NULL;
}

static void changeWorld(void)
{
	gentity_t *actor, *key, *item, *vehicle, *seat;
	jarCWCast_t cast = {0};
	G_FreeEntity(findEntity("misc_shield_floor_unit", NULL));
	findEntity("misc_ammo_floor_unit", NULL)->count = 0;
	findEntity("misc_ammo_floor_unit", NULL)->s.frame = 1;
	door->health = 45;
	door->r.contents = CONTENTS_SOLID;
	door->s.pos.trTime = level.time - 300;
	door->s.pos.trType = TR_LINEAR_STOP;
	door->s.pos.trDuration = 1000;
	door->s.pos.trDelta[1] = 90;
	door->r.currentOrigin[1] = 27;
	door->moverState = MOVER_1TO2;
	door->nextthink = level.time + 700;
	door->target = "counter";
	door->target_ent = counter;
	door->activator = &g_entities[0];
	door->think = Think;
	door->reached = Reached;
	door->blocked = Blocked;
	door->touch = Touch;
	door->use = Use;
	door->pain = Pain;
	door->die = Die;
	door->noise_index = 14;
	counter->count = 1;
	counter->flags |= FL_INACTIVE;
	counter->attackDebounceTime = level.time + 100;
	counter->genericValue7 = 522;
	pickup->s.eFlags |= EF_NODRAW;
	pickup->r.linked = qfalse;
	pickup->touch = NULL;
	pickup->think = Think;
	pickup->nextthink = level.time + 5000;
	JAR_CW_Portal(door, qtrue);
	JAR_CW_Portal(wall, qtrue);
	G_FreeEntity(wall);
	// Reuse the destroyed wall's slot. Its ordinal must stay dead.
	key = G_TrySpawn();
	CHECK(key == wall);
	key->classname = "campaign_security_key";
	key->s.modelindex = 25;
	key->message = "panelKey";
	key->touch = Touch;
	key->r.contents = CONTENTS_TRIGGER;
	key->r.linked = qtrue;
	actor = NPC_Spawn_Do(spawner);
	oldActor = actor->s.number;
	// The fourth player leaves after a wound in the tomb. Saving just
	// the rounded 634/680 would grant the boss a point on their return.
	jarEncounter_t *fight = &jarCWIdentity[oldActor].fight;
	int hp = 400;
	int maximum = CampaignBossMaximum(fight, 4, 400, &hp);
	CHECK(maximum == 820 && hp == 820);
	hp = 764;
	maximum = CampaignBossMaximum(fight, 3, maximum, &hp);
	CHECK(maximum == 680 && hp == 634);
	actor->client->ps.stats[STAT_MAX_HEALTH] = maximum;
	actor->health = actor->client->ps.stats[STAT_HEALTH] = hp;
	// Save an active lock on player zero. The two returning players
	// exchange seats on restore. No shot may follow the recycled slot.
	actor->s.weapon = actor->client->ps.weapon = WP_ROCKET_LAUNCHER;
	actor->client->ps.weaponstate = WEAPON_CHARGING_ALT;
	actor->client->ps.weaponChargeTime = level.time - 700;
	actor->client->ps.rocketLockIndex = 0;
	actor->NPC->attackHoldTime = level.time + 800;
	actor->NPC->jetLockTarget = 1;
	actor->s.surfacesOff = 1;
	actor->s.surfacesOn = 2;
	actor->client->ps.stats[STAT_ARMOR] = 27;
	actor->client->ps.ammo[1] = 61;
	actor->client->ps.velocity[1] = -160;
	actor->client->ps.torsoTimer = 300;
	actor->client->ps.commandTime = level.time;
	actor->client->ps.slopeRecalcTime = 1659244596; // Legacy swing at 24023 ms.
	actor->client->ps.fd.forcePowerDuration[1] = level.time + 1200;
	actor->client->ps.fd.forcePowerLevel[1] = 2;
	actor->client->ps.origin[0] = actor->r.currentOrigin[0] = 124;
	actor->enemy = &g_entities[0];
	actor->client->leader = &g_entities[1];
	actor->NPC->goalEntity = actor->NPC->tempGoal;
	actor->NPC->tempGoal->r.currentOrigin[0] = 950;
	actor->NPC->watchTarget = door;
	actor->NPC->behaviorState = BS_FOLLOW_LEADER;
	actor->NPC->scriptFlags = 211;
	actor->NPC->stats.aim = 4;
	actor->NPC->nextBStateThink = level.time + 150;
	actor->think = Think;
	actor->r.linked = qtrue;
	actor->targetname = "partner";
	cast.authored = cast.performer = cast.ready = qtrue;
	cast.turf = 450;
	cast.home[0] = 201;
	strcpy(cast.cameraGroup, "shot");
	JAR_CW_WriteCast(actor, &cast);
	TIMER_Set(actor, "attack", 420);
	TIMER_Set(actor, "expired", -50);
	G_FreeEntity(spawner);
	item = G_TrySpawn();
	CHECK(item == spawner);
	level.spawning = qtrue;
	CHECK(!JAR_CW_MapOrdinal(item));
	level.spawning = qfalse;
	item->classname = bg_itemlist[1].classname;
	item->s.eType = ET_ITEM;
	item->s.modelindex = 1;
	item->s.modelindex2 = 25;
	item->s.otherEntityNum = counter->s.number;
	item->item = &bg_itemlist[1];
	item->count = 111;
	item->touch = Touch;
	seat = G_TrySpawn();
	seat->classname = "NPC_Vehicle";
	seat->NPC_type = "test_vehicle";
	vehicle = NPC_Spawn_Do(seat);
	vehicle->m_pVehicle->m_pPilot = (bgEntity_t *)&g_entities[1];
	vehicle->m_pVehicle->m_iShields = 340;
	vehicle->m_pVehicle->m_iArmor = 99;
	vehicle->health = 520;
	vehicle->client->ps.commandTime = level.time;
	vehicle->client->ps.slopeRecalcTime = level.time + 100;
	G_FreeEntity(seat);
	jarRail.tracks[0].busy[0] = level.time + 500;
	jarRail.tracks[0].next = level.time + 90;
	jarRail.tracks[0].locked = qtrue;
	jarRail.movers[0].active = qtrue;
	jarRail.movers[0].heard[0] = 1;
}

static void verifyWorld(int restoredTime)
{
	gentity_t *actor = findEntity("NPC", "test_enemy");
	gentity_t *vehicle = findEntity("NPC", "test_vehicle");
	gentity_t *key = findEntity("campaign_security_key", NULL);
	gentity_t *item = NULL;
	int i;
	jarCWCast_t cast;
	CHECK(portals == 2 && !jarMonitors[1].camera);
	CHECK(!findEntity("func_breakable", NULL) && !findEntity("NPC_spawner", NULL));
	CHECK(door->health == 45 && door->moverState == MOVER_1TO2);
	CHECK(door->s.pos.trTime == restoredTime - 300 && door->s.pos.trDuration == 1000);
	CHECK(door->s.pos.trDelta[1] == 90 && door->r.currentOrigin[1] == 27);
	CHECK(door->nextthink == restoredTime + 700 && door->noise_index == 44);
	CHECK(!strcmp(door->target, "counter") && door->target_ent == counter && door->activator == &g_entities[1]);
	CHECK(door->think == Think && door->reached == Reached && door->blocked == Blocked);
	CHECK(door->touch == Touch && door->use == Use && door->pain == Pain && door->die == Die);
	CHECK(!callbacks);
	CHECK(!findEntity("info_notnull", NULL)->r.linked && !findEntity("info_notnull", NULL)->r.svFlags);
	door->think(door);
	door->reached(door);
	door->blocked(door, counter);
	door->touch(door, counter, NULL);
	door->use(door, counter, NULL);
	door->pain(door, counter, 1);
	door->die(door, counter, NULL, 1, 2);
	CHECK(callbacks == 7 && counter->count == 1 && (counter->flags & FL_INACTIVE));
	CHECK(counter->attackDebounceTime == restoredTime + 100 && counter->genericValue7 == 522);
	CHECK(pickup->s.eFlags & EF_NODRAW);
	CHECK(!pickup->r.linked && !pickup->touch && pickup->nextthink == restoredTime + 5000);
	CHECK(actor && actor->s.number != oldActor && actor->think == Think && actor->health == 634);
	CHECK(restoredSurfaces == 3 && actor->s.surfacesOff == 1 && actor->s.surfacesOn == 2);
	CHECK(actor->client->ps.weapon == WP_ROCKET_LAUNCHER);
	CHECK(actor->client->ps.weaponstate == WEAPON_READY && !actor->client->ps.weaponChargeTime);
	CHECK(actor->client->ps.rocketLockIndex == ENTITYNUM_NONE);
	CHECK(!actor->NPC->attackHoldTime && !actor->NPC->jetLockTarget);
	jarEncounter_t fight = jarCWIdentity[actor->s.number].fight;
	int hp = actor->health;
	int maximum = actor->client->ps.stats[STAT_MAX_HEALTH];
	CHECK(fight.baseHealth == 400 && fight.fraction == 931707);
	CHECK(maximum == 680 && actor->client->ps.stats[STAT_HEALTH] == hp);
	CHECK(CampaignBossMaximum(&fight, 4, maximum, &hp) == 820 && hp == 764);
	CHECK(actor->client->ps.stats[STAT_ARMOR] == 27 && actor->client->ps.ammo[1] == 61);
	CHECK(actor->client->ps.velocity[1] == -160 && actor->client->ps.torsoTimer == 300);
	CHECK(actor->client->ps.commandTime == restoredTime && !actor->client->ps.slopeRecalcTime);
	CHECK(actor->client->ps.fd.forcePowerDuration[1] == restoredTime + 1200);
	CHECK(actor->client->ps.fd.forcePowerLevel[1] == 2);
	CHECK(actor->client->ps.origin[0] == 124 && actor->client->ps.clientNum == actor->s.number);
	CHECK(actor->enemy == &g_entities[1] && actor->client->leader == &g_entities[0]);
	CHECK(actor->NPC->goalEntity == actor->NPC->tempGoal && actor->NPC->tempGoal->parent == actor);
	CHECK(actor->NPC->goalEntity->r.currentOrigin[0] == 950 && actor->NPC->watchTarget == door);
	CHECK(actor->NPC->behaviorState == BS_FOLLOW_LEADER && actor->NPC->scriptFlags == 211);
	CHECK(actor->NPC->nextBStateThink == restoredTime + 150 && actor->NPC->stats.aim == 4);
	CHECK(TIMER_Get(actor, "attack") == restoredTime + 420 && TIMER_Done(actor, "expired"));
	JAR_CW_ReadCast(actor, &cast);
	CHECK(cast.authored && cast.ready && cast.performer && cast.home[0] == 201 && !strcmp(cast.cameraGroup, "shot"));
	CHECK(vehicle && vehicle->m_pVehicle->m_pPilot == (bgEntity_t *)&g_entities[0]);
	CHECK(vehicle->m_pVehicle->m_iArmor == 99 && vehicle->m_pVehicle->m_iShields == 340);
	CHECK(vehicle->client->ps.slopeRecalcTime == restoredTime + 100);
	CHECK(players[0].ps.m_iVehicleNum == vehicle->s.number);
	CHECK(key && key->s.modelindex == 55 && key->touch == Touch && key->r.linked);
	CHECK(!strcmp(key->message, "panelKey"));
	for (i = MAX_CLIENTS; i < level.num_entities; ++i)
		if (g_entities[i].inuse && g_entities[i].item && &g_entities[i] != pickup)
			item = &g_entities[i];
	CHECK(item && item->item == &bg_itemlist[1] && item->count == 111 && item->touch == Touch);
	CHECK(item->s.otherEntityNum == counter->s.number && item->s.modelindex2 == 55);
	CHECK(door->s.owner == 0 && door->s.otherEntityNum == 0);
	CHECK(jarRail.tracks[0].busy[0] == restoredTime + 500 && jarRail.tracks[0].locked);
	CHECK(jarRail.tracks[0].next == restoredTime + 90 && jarRail.movers[0].active);
	CHECK(jarRail.movers[0].heard[1] && !jarRail.movers[0].heard[0]);
	CHECK(commandOrder == 2 && began == 2 && !JAR_CW_Recreating());
}

static void interruptedGrapple(void)
{
	gclient_t client = {0};
	client.grappleState = 2;
	client.grappleIndex = MAX_CLIENTS;
	client.ps.stats[STAT_HEALTH] = 61;
	client.ps.torsoAnim = BOTH_PLAYER_PA_1;
	client.ps.torsoTimer = client.ps.weaponTime = 900;
	ReleasePartyGrapple(&client);
	CHECK(!client.grappleState && client.grappleIndex == ENTITYNUM_NONE);
	CHECK(client.ps.torsoAnim == BOTH_STAND1 && client.ps.legsAnim == BOTH_STAND1);
	CHECK(!client.ps.weaponTime && !client.ps.torsoTimer && client.ps.stats[STAT_HEALTH] == 61);
	client.ps.weaponTime = 370;
	ReleasePartyGrapple(&client);
	CHECK(client.ps.weaponTime == 370);
}

static gentity_t *mapTurret(qboolean legacy, int health)
{
	level.spawning = qtrue;
	gentity_t *e = mapEntity("misc_turret", NULL);
	level.spawning = qfalse;
	e->s.modelGhoul2 = !legacy;
	e->r.mins[2] = legacy ? 0 : -30;
	e->r.maxs[2] = legacy ? 128 : 0;
	e->health = health;
	e->damage = legacy ? 100 : 5;
	e->takedamage = legacy || health > 0;
	e->s.weapon = health > 0 ? WP_TURRET : WP_NONE;
	e->die = legacy ? bottom_die : health > 0 ? Die : NULL;
	e->think = Think;
	e->use = health > 0 ? Use : NULL;
	return e;
}

static void ceilingTurrets(qboolean byss)
{
	Q_strncpyz(level.mapname, byss ? "maps/t3_byss.bsp" : "maps/vjun3.bsp", sizeof(level.mapname));
	// Byss supplies base health. Vjun used the old ground cannon default.
	const int full = byss ? 100 : 3000;
	retiredTurrets = 0;
	int map[] = {1, 0};
	baseMap(8000, 0);
	changeWorld();
	mapTurret(qtrue, full / 2);
	// Destroying the upper half only cleared think/use on the old base.
	mapTurret(qtrue, full)->think = NULL;
	mapTurret(qfalse, 37);
	mapTurret(qfalse, 0);
	mapTurret(qtrue, full);
	const int n = JAR_CW_Save(NULL, 0);
	CHECK(n > 0);
	unsigned char *bytes = malloc(n);
	CHECK(bytes && JAR_CW_Save(bytes, n) == n);
	baseMap(100, 6);
	gentity_t *turrets[4];
	for (int i = 0; i < 4; ++i)
		turrets[i] = mapTurret(qfalse, 100);
	gentity_t *excluded = mapTurret(qfalse, 100);
	excluded->r.svFlags = SVF_NOCLIENT;
	excluded->r.linked = excluded->takedamage = qfalse;
	excluded->think = NULL;
	excluded->use = NULL;
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qfalse));
	CHECK(!retiredTurrets && turrets[0]->health == 100 && !excluded->r.linked);
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qtrue));
	free(bytes);
	CHECK(turrets[0]->health == 50 && turrets[2]->health == 37);
	for (int i = 0; i < 4; ++i) {
		const gentity_t *e = turrets[i];
		CHECK(e->inuse && e->r.linked && e->r.mins[2] == -30 && !e->r.maxs[2] && e->damage == 5);
		if (i & 1) {
			CHECK(!e->health && !e->takedamage && !e->s.modelGhoul2 && !e->s.weapon && !e->use && !e->die);
		} else {
			CHECK(e->takedamage && e->s.modelGhoul2 && e->s.weapon == WP_TURRET && e->use == Use && e->die == Die);
		}
	}
	CHECK(excluded->health == 100 && !excluded->r.linked && !excluded->takedamage && !excluded->think && !excluded->use);
	CHECK(retiredTurrets == 2 && !callbacks);
	level.mapname[0] = 0;
}

static void completedSaberLock(void)
{
	// The NPC won against player zero, then the party saved. On restore
	// the player is in seat one. Keep ordinary saber events without
	// granting an opening against whoever is in the old seat.
	int map[] = {1, 0};
	baseMap(8000, 0);
	changeWorld();
	gentity_t *actor = &g_entities[oldActor];
	playerState_t *ps = &actor->client->ps;
	actor->s.weapon = ps->weapon = WP_SABER;
	ps->saberLockTime = ps->saberLockFrame = 0;
	ps->saberEventFlags = SEF_LOCK_WON | SEF_PARRIED;
	actor->NPC->jarOpening.seat = 1;
	actor->NPC->jarBoltFrame = 123;
	actor->NPC->jarBoltBlock = BLOCKED_TOP_PROJ;
	const int n = JAR_CW_Save(NULL, 0);
	CHECK(n > 0);
	unsigned char *bytes = malloc(n);
	CHECK(bytes && JAR_CW_Save(bytes, n) == n);
	baseMap(100, 6);
	// Even a reused brain from this frame must discard its forecast.
	brains[0].jarBoltFrame = level.framenum;
	brains[0].jarBoltBlock = BLOCKED_UPPER_LEFT_PROJ;
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qfalse));
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qtrue));
	free(bytes);
	actor = findEntity("NPC", "test_enemy");
	CHECK(actor && actor->enemy == &g_entities[1]);
	CHECK(!actor->NPC->jarBoltFrame && !actor->NPC->jarBoltBlock);
	CHECK(actor->client->ps.saberEventFlags == SEF_PARRIED && !actor->NPC->jarOpening.seat);
}

static void interruptedSaberLock(void)
{
	int map[] = {1, 0};
	baseMap(8000, 0);
	changeWorld();
	gentity_t *actor = &g_entities[oldActor];
	playerState_t *ps = &actor->client->ps;
	actor->s.weapon = ps->weapon = WP_SABER;
	ps->weaponstate = WEAPON_FIRING;
	ps->saberLockTime = level.time + 9800;
	ps->saberLockEnemy = 0;
	ps->saberLockFrame = 3113;
	actor->NPC->jarOpening.seat = 1;
	ps->saberLockHits = 2;
	ps->saberLockHitCheckTime = level.time;
	ps->legsAnim = ps->torsoAnim = BOTH_BF1LOCK;
	ps->legsTimer = ps->torsoTimer = ps->weaponTime = 720;
	int n = JAR_CW_Save(NULL, 0);
	CHECK(n > 0);
	unsigned char *bytes = malloc(n);
	CHECK(bytes && JAR_CW_Save(bytes, n) == n);
	baseMap(100, 6);
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qtrue));
	free(bytes);
	actor = findEntity("NPC", "test_enemy");
	CHECK(actor && actor->enemy == &g_entities[1]);
	ps = &actor->client->ps;
	CHECK(!actor->NPC->jarOpening.seat);
	CHECK(ps->saberLockEnemy == ENTITYNUM_NONE && !ps->saberLockTime && !ps->saberLockFrame);
	CHECK(!ps->saberLockHits && !ps->saberLockHitCheckTime && !ps->weaponTime);
	CHECK(ps->weaponstate == WEAPON_READY && ps->saberMove == LS_READY);
	CHECK(ps->legsAnim == BOTH_STAND1 && ps->torsoAnim == BOTH_STAND1);
	CHECK(!ps->legsTimer && !ps->torsoTimer && ps->velocity[1] == -160);
	CHECK(!actor->s.forceFrame && actor->s.saberMove == LS_READY);

	// A valid pair can continue to push. A stale side may never break
	// another fight, even when the new partner has the same deadline.
	gentity_t *player = &g_entities[0];
	player->health = 100;
	player->client->pers.connected = CON_CONNECTED;
	playerState_t *foe = &player->client->ps;
	ps->saberLockTime = foe->saberLockTime = level.time + 5000;
	ps->saberLockFrame = foe->saberLockFrame = 3000;
	ps->saberLockEnemy = 0;
	foe->saberLockEnemy = actor->s.number;
	foe->legsAnim = foe->torsoAnim = ps->legsAnim = ps->torsoAnim = BOTH_LK_S_DL_S_L_1;
	JAR_CheckCampaignLock(actor);
	JAR_CheckCampaignLock(player);
	CHECK(ps->saberLockFrame && foe->saberLockFrame);
	// A live timer cannot turn an interrupted pose into a new break
	// animation. Reuse a restored NPC in its remapped slot.
	playerState_t intact = *foe;
	foe->torsoAnim = BOTH_PAIN2;
	foe->torsoTimer = foe->weaponTime = 250;
	playerState_t current = *ps;
	JAR_CheckCampaignLock(player);
	CHECK(!foe->saberLockTime && !foe->saberLockFrame && foe->torsoAnim == BOTH_PAIN2);
	CHECK(foe->weaponTime == 250 && !memcmp(ps, &current, sizeof(current)));
	*foe = intact;
	foe->saberLockEnemy = actor->s.number + 1;
	playerState_t before = *foe;
	enabled = qfalse;
	JAR_CheckCampaignLock(actor);
	CHECK(ps->saberLockFrame == 3000);
	enabled = qtrue;
	JAR_CheckCampaignLock(actor);
	CHECK(!ps->saberLockFrame && !ps->saberLockTime && ps->torsoAnim == BOTH_STAND1);
	CHECK(!memcmp(foe, &before, sizeof(before)));

	// Preserve a real pain animation that has superseded one track.
	foe->saberLockEnemy = ENTITYNUM_NONE;
	foe->torsoAnim = BOTH_PAIN2;
	foe->torsoTimer = foe->weaponTime = 250;
	JAR_CheckCampaignLock(player);
	CHECK(!foe->saberLockTime && !foe->saberLockFrame && foe->legsAnim == BOTH_STAND1);
	CHECK(foe->torsoAnim == BOTH_PAIN2 && foe->weaponTime == 250 && foe->torsoTimer == 250);
}

int main(void)
{
	interruptedGrapple();
	restoredSpawnerDifficulty();
	campaignDifficulty();
	int n, map[] = {1, 0}, duplicate[] = {1, 1};
	unsigned char *bytes;
	imports.Print = Print;
	imports.G2API_SetSurfaceOnOff = SetSurface;
	imports.Cvar_VariableStringBuffer = GetString;
	imports.GetConfigstring = Config;
	imports.AdjustAreaPortalState = Portal;
	imports.LinkEntity = Link;
	imports.UnlinkEntity = Unlink;
	imports.JAR_ICARUSSave = ScriptSave;
	imports.JAR_ICARUSLoad = ScriptLoad;
	imports.Trace = ceilingTrace;
	imports.ICARUS_IsRunning = runningScene;
	imports.ICARUS_TaskIDPending = pendingTask;
	imports.ICARUS_TaskIDComplete = completeTask;
	upperGenerator();
	restoredAlora();
	delayedAlora();
	waitingCeilingGuard();
	bg_itemlist[1].classname = "item_shield";
	imports.EntitiesInBox = unitBox;
	imports.EntityContact = unitContact;
	interruptedSaberLock();
	completedSaberLock();
	ceilingTurrets(qfalse);
	ceilingTurrets(qtrue);
	unitChecks = 0;
	baseMap(8000, 0);
	changeWorld();
	n = JAR_CW_Save(NULL, 0);
	CHECK(n > 1000);
	bytes = malloc(n);
	CHECK(bytes && !JAR_CW_Save(bytes, n - 1));
	CHECK(JAR_CW_Save(bytes, n) == n);
	door->think = Unknown;
	CHECK(!JAR_CW_Save(NULL, 0));
	door->think = Think;
	CHECK(!callbacks && portals == 2);
	baseMap(100, 6);
	jarMonitors[1].camera = counter;
	enabled = qfalse;
	CHECK(!JAR_CW_Save(NULL, 0) && !JAR_CW_Restore(bytes, n, map, 2, qfalse));
	enabled = qtrue;
	CHECK(!JAR_CW_Restore(bytes, n - 1, map, 2, qtrue));
	bytes[n - 1] ^= 1;
	CHECK(!JAR_CW_Restore(bytes, n, map, 2, qtrue));
	bytes[n - 1] ^= 1;
	strcpy(mapName, "different");
	CHECK(!JAR_CW_Restore(bytes, n, map, 2, qtrue));
	strcpy(mapName, "test_mission");
	strcpy(checksum, "222");
	CHECK(!JAR_CW_Restore(bytes, n, map, 2, qtrue));
	strcpy(checksum, "12345");
	door->model = "*77";
	CHECK(!JAR_CW_Restore(bytes, n, map, 2, qtrue));
	door->model = "*1";
	CHECK(!JAR_CW_Restore(bytes, n, duplicate, 2, qtrue));
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qfalse));
	CHECK(!restoredSurfaces);
	CHECK(!used && !spawned && !began && !portals && !commandOrder);
	CHECK(door->health == 100 && wall->inuse && jarMonitors[1].camera == counter);
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qtrue));
	verifyWorld(100);
	gentity_t *shield = findEntity("misc_shield_floor_unit", NULL);
	gentity_t *ammo = findEntity("misc_ammo_floor_unit", NULL);
	CHECK(unitChecks == 1 && shield && shield->count == 75 && shield->r.linked);
	CHECK(ammo && !ammo->count && ammo->s.frame == 1);
	unitOccupied = 1;
	baseMap(45000, 11);
	CHECK(JAR_CW_Restore(bytes, n, map, 2, qtrue));
	verifyWorld(45000);
	CHECK(unitChecks == 2 && !findEntity("misc_shield_floor_unit", NULL));
	CHECK(!findEntity("misc_ammo_floor_unit", NULL)->count);
	free(bytes);
	return 0;
}
