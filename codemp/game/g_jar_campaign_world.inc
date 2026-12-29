// SPDX-License-Identifier: GPL-2.0-only
// Campaign world persistence, included in g_jar_campaign.c. Saves are
// server-owned. Each restore reconciles a freshly initialized copy of the
// same BSP. Never dump a gentity, NPC object, DLL or VM pointer into a file.
#include "b_local.h"
#include "w_saber.h"
#include "bg_vehicles.h"
#include "g_jar_sandbox.h"
#include "g_jar_scenes.h"
#include "g_jar_campaign_world_private.h"
#include "g_jar_campaign_actors.h"
#include "g_jar_campaign_entities.h"
#include "g_jar_script_jump.h"
#include "g_jar_campaign_world_registry.inc"

#define JAR_CW_MAGIC 0x5743414au /* JACW */

enum { CW_SKIP, CW_MAP, CW_NPC, CW_ITEM, CW_AUX };
enum { CW_KEEP = 1, CW_PROPOSED, CW_RETAIN_UNIT };
typedef struct {
	int slot, children, portals;
	qboolean ordinary, triggered;
} jarCWMap_t;
// Only the original can call its partner. A negative pair identifies
// that partner, even if its original dies or an entity slot is reused.
typedef struct {
	int pair, reserve; // 0 available, -1 deployed or defeated, >0 withdrawn HP
	int baseHealth, fraction; // boss maximum and unrounded share in millionths
} jarEncounter_t;
typedef struct {
	int ordinal, source, child;
	jarEncounter_t fight;
} jarCWIdentity_t;
typedef struct {
	int old, kind, ordinal, source, child, type, item, goal, saber;
	int start, end, current;
} jarCWIndex_t;
typedef struct {
	char classname[MAX_QPATH], npc[MAX_QPATH], brush[MAX_QPATH];
	int spawnflags;
	qboolean vehicle, begun, bmodel;
	vec3_t origin, angles;
	jarCWCast_t cast;
	jarEncounter_t fight;
} jarCWHeader_t;
typedef struct {
	jarCheckpointStream_t io;
	int *slots;
	unsigned offset;
	qboolean apply;
	int timers;
} jarCWContext_t;
typedef struct {
	jarCWContext_t context;
	int slots[MAX_GENTITIES];
	unsigned char reserved[MAX_GENTITIES], represented[MAX_GENTITIES], seen[MAX_GENTITIES];
	int portals[MAX_GENTITIES], children[MAX_GENTITIES];
	int count, railStart, railEnd;
	int sceneSize, scriptSize;
	const unsigned char *scene, *script;
	jarCWIndex_t records[MAX_GENTITIES];
} jarCWPlan_t;

static int jarCWCount;
static unsigned jarCWSignature;
static qboolean jarCWEnabled, jarCWConstructing;
static jarCWMap_t jarCWMap[MAX_GENTITIES];
static jarCWIdentity_t jarCWIdentity[MAX_GENTITIES];

// Only the restored choice duel can arm this retry. Neither the pointers
// nor the allocation epochs belong in a checkpoint.
static struct {
	gentity_t *actor, *marker;
	unsigned actorEpoch, markerEpoch;
	int task;
} jarCWLanding;

qboolean JAR_CW_Recreating(void)
{
	return jarCWConstructing;
}

void JAR_CW_Init(void)
{
	jarCWLanding.actor = NULL;
	jarCWCount = 0;
	jarCWSignature = 2166136261u;
	jarCWEnabled = JAR_CampaignActive();
	jarCWConstructing = qfalse;
	memset(jarCWMap, 0, sizeof(jarCWMap));
	memset(jarCWIdentity, 0, sizeof(jarCWIdentity));
}

static void JAR_CW_Hash(const char *s)
{
	do {
		jarCWSignature = (jarCWSignature ^ (unsigned char)*s) * 16777619u;
	} while (*s++);
}

// Inspect original BSP keys before ICARUS copies the trigger's name to
// the actor. Recompute for every map load, including version 1 restores.
// NPC_targetname, scripts, keys, death targets and other special fields
// deliberately fall outside this list.
static qboolean JAR_CW_OrdinarySpawner(jarCWMap_t *entry)
{
	int i;
	qboolean npc = qfalse;
	for (i = 0; i < level.numSpawnVars; ++i) {
		const char *key = level.spawnVars[i][0], *value = level.spawnVars[i][1];
		if (!Q_stricmp(key, "classname"))
			npc = !Q_stricmpn(value, "NPC_", 4);
		else if (!Q_stricmp(key, "targetname"))
			entry->triggered = VALIDSTRING(value);
		else if (!Q_stricmp(key, "spawnflags")) {
			if (atoi(value) & (SFB_CINEMATIC | SFB_NOTSOLID | SFB_STARTINSOLID))
				return qfalse;
		} else if (Q_stricmp(key, "origin") && Q_stricmp(key, "angle") && Q_stricmp(key, "angles") &&
			Q_stricmp(key, "NPC_type") && Q_stricmp(key, "nodelay") &&
			Q_stricmp(key, "health"))
			return qfalse;
	}
	return npc;
}

void JAR_CW_MapSpawn(gentity_t *entity, qboolean worldScript)
{
	int i, n;
	if (!jarCWEnabled || !level.spawning || jarCWConstructing)
		return;
	n = entity->s.number;
	if (n < MAX_CLIENTS || n >= ENTITYNUM_WORLD || jarCWCount + 1 >= MAX_GENTITIES) {
		jarCWEnabled = qfalse;
		return;
	}
	// Assign before class filters or spawn calls. A removed brush or
	// consumed NPC spawner leaves its ordinal vacant, even on slot reuse.
	jarCWIdentity[n].ordinal = ++jarCWCount;
	jarCWMap[jarCWCount].slot = n;
	JAR_CW_Hash(worldScript ? "world-script" : "bsp-record");
	if (!worldScript) {
		jarCWMap[jarCWCount].ordinary = JAR_CW_OrdinarySpawner(&jarCWMap[jarCWCount]);
		for (i = 0; i < level.numSpawnVars; ++i) {
			JAR_CW_Hash(level.spawnVars[i][0]);
			JAR_CW_Hash(level.spawnVars[i][1]);
		}
	}
}

int JAR_CW_MapOrdinal(const gentity_t *entity)
{
	int n;
	if (!jarCWEnabled || !level.spawning || level.mBSPInstanceDepth || jarCWConstructing ||
		!entity || !entity->inuse)
		return 0;
	n = entity->s.number;
	if (n < MAX_CLIENTS || n >= ENTITYNUM_WORLD || entity != &g_entities[n])
		return 0;
	return jarCWIdentity[n].ordinal;
}

void JAR_CW_ActorSpawn(gentity_t *spawner, gentity_t *actor)
{
	int source;
	jarCWIdentity_t *id;
	if (!jarCWEnabled || jarCWConstructing)
		return;
	source = jarCWIdentity[spawner->s.number].ordinal;
	if (!source)
		return;
	id = &jarCWIdentity[actor->s.number];
	id->source = source;
	id->child = ++jarCWMap[source].children;
}

void JAR_CW_Forget(gentity_t *entity)
{
	jarCWIdentity_t *id;
	if (!jarCWEnabled || entity->s.number < MAX_CLIENTS || entity->s.number >= ENTITYNUM_WORLD)
		return;
	id = &jarCWIdentity[entity->s.number];
	if (id->ordinal && jarCWMap[id->ordinal].slot == entity->s.number)
		jarCWMap[id->ordinal].slot = -1;
	memset(id, 0, sizeof(*id));
}

void JAR_CW_Portal(gentity_t *entity, qboolean open)
{
	if (jarCWEnabled && entity->s.number >= MAX_CLIENTS && entity->s.number < ENTITYNUM_WORLD) {
		int ordinal = jarCWIdentity[entity->s.number].ordinal;
		if (ordinal) {
			int *depth = &jarCWMap[ordinal].portals;
			if (open)
				++*depth;
			else if (*depth > 0)
				--*depth;
		}
	}
	trap->AdjustAreaPortalState((sharedEntity_t *)entity, open);
}

static int JAR_CW_Kind(gentity_t *ent)
{
	const char *name = ent->classname;
	if (!ent->inuse || ent->s.number < MAX_CLIENTS || ent->s.number >= ENTITYNUM_WORLD)
		return CW_SKIP;
	if (ent->freeAfterEvent || ent->s.eType >= ET_EVENTS || ent->s.eType == ET_MISSILE ||
		ent->isSaberEntity || !VALIDSTRING(name))
		return CW_SKIP;
	if (jarCWIdentity[ent->s.number].ordinal)
		return CW_MAP;
	if (ent->s.eType == ET_NPC && ent->client && ent->NPC)
		return CW_NPC;
	if (ent->s.eType == ET_ITEM && ent->item)
		return CW_ITEM;
	// Non-map helpers are rebuilt from explicit, engine-native types.
	// Goal and saber slots are owned by the native NPC constructor.
	if (!ent->client && !ent->NPC && !ent->ghoul2 && !ent->r.bmodel &&
		(!Q_stricmp(name, "campaign_security_key") || !Q_stricmp(name, "trigger_door") ||
		(!Q_stricmp(name, "noclass") && !ent->neverFree &&
			(ent->think || ent->touch || ent->use || ent->script_targetname))))
		return CW_AUX;
	return CW_SKIP;
}

static int JAR_CW_Bound(gentity_t *entity, int kind, const jarCWCallback_t *binding, qboolean set)
{
#define CW_CASE(field) case JAR_CW_##field: \
	if (set) entity->field = binding ? binding->fn.field : NULL; \
	return entity->field == (binding ? binding->fn.field : NULL);
	switch (kind) {
		JAR_CW_CALLBACKS(CW_CASE)
	default: return 0;
	}
#undef CW_CASE
}

static int JAR_CW_Callbacks(jarCWContext_t *c, gentity_t *entity)
{
	jarCheckpointStream_t *s = &c->io;
	int i, kind;
	for (kind = 0; kind < JAR_CW_CALLBACK_COUNT; ++kind) {
		int code = s->src ? JAR_CKGet(s) : 0;
		const jarCWCallback_t *match = NULL;
		if (!s->ok)
			return 0;
		if (s->src ? code != 0 : !JAR_CW_Bound(entity, kind, NULL, qfalse)) {
			for (i = 0; !match && i < (int)ARRAY_LEN(jarCWCallbacks); ++i) {
				const jarCWCallback_t *b;
				for (b = jarCWCallbacks[i]; b->code; ++b) {
					if (b->kind == kind && (s->src ? b->code == code :
						JAR_CW_Bound(entity, kind, b, qfalse))) {
						match = b;
						break;
					}
				}
			}
			if (!match) {
				if (!s->src)
					trap->Print("Campaign save declined for %s %d, unregistered callback kind %d.\n",
						entity->classname, entity->s.number, kind);
				return 0;
			}
		}
		if (s->src)
			JAR_CW_Bound(entity, kind, match, qtrue);
		else
			JAR_CKPut(s, match ? match->code : 0);
	}
	return s->ok;
}

extern void bottom_die(gentity_t *, gentity_t *, gentity_t *, int, int);
extern void turretG2_set_models(gentity_t *, qboolean);

// Old ceiling turrets saved only the Hoth base. Its upper gun was a
// transient entity. Keep the fresh single-piece gun, including its bolt,
// bounds and callbacks, and carry over the surviving fraction of health.
static void JAR_CW_RestoreTurret(gentity_t *e, const gentity_t *fresh)
{
	if (e->die == bottom_die) {
		const int hp = e->think && e->use && e->takedamage ? e->health : 0;
		// Byss sets the same health on both models. Only Vjun inherited
		// the ground cannon's 3000 HP default in older checkpoints.
		const int full = !Q_stricmp(level.mapname, "maps/t3_byss.bsp") ? fresh->health : 3000;
		*e = *fresh;
		if (hp <= 0)
			e->health = 0;
		else if (hp < full)
			e->health = (hp * fresh->health + full - 1) / full;
	}
	// The fresh map still owns the animated model even for a saved wreck.
	// Retire it silently, without replaying targets, damage or the explosion.
	if (e->health <= 0) {
		e->use = NULL;
		e->die = NULL;
		e->pain = NULL;
		e->enemy = NULL;
		e->takedamage = e->s.shouldtarget = qfalse;
		e->s.weapon = e->s.loopSound = e->s.health = e->health = 0;
		e->s.frame = 1;
		turretG2_set_models(e, qtrue);
	}
}

#include "g_jar_campaign_world_fields.inc"

extern void NPC_Begin(gentity_t *entity);

static int JAR_CW_Item(const gitem_t *item)
{
	int i;
	if (!item)
		return 0;
	for (i = 1; i < bg_numItems; ++i)
		if (item == &bg_itemlist[i])
			return i;
	return -1;
}

static int JAR_CW_Saber(gentity_t *actor)
{
	int n = actor->client->ps.saberEntityNum;
	if (n <= 0)
		n = actor->client->saberStoredIndex;
	return n >= MAX_CLIENTS && n < level.num_entities && g_entities[n].inuse &&
		g_entities[n].r.ownerNum == actor->s.number ? n : -1;
}

static int JAR_CW_Header(jarCWContext_t *c, jarCWIndex_t *r, jarCWHeader_t *h, gentity_t *e)
{
	jarCWCast_t *cast = &h->cast;
	memset(h, 0, sizeof(*h));
	if (!c->io.src) {
		const jarCWIdentity_t *id = &jarCWIdentity[e->s.number];
		r->old = e->s.number;
		r->kind = JAR_CW_Kind(e);
		r->ordinal = id->ordinal;
		r->source = id->source;
		r->child = id->child;
		h->fight = id->fight;
		r->type = e->s.eType;
		r->item = JAR_CW_Item(e->item);
		r->goal = r->saber = -1;
		if (!VALIDSTRING(e->classname) || strlen(e->classname) >= sizeof(h->classname) ||
			(e->NPC_type && strlen(e->NPC_type) >= sizeof(h->npc)))
			return 0;
		Q_strncpyz(h->classname, e->classname, sizeof(h->classname));
		if (e->NPC_type)
			Q_strncpyz(h->npc, e->NPC_type, sizeof(h->npc));
		h->bmodel = e->r.bmodel;
		if (h->bmodel && e->model)
			Q_strncpyz(h->brush, e->model, sizeof(h->brush));
		h->spawnflags = e->spawnflags;
		JAR_CW_ReadCast(e, cast);
		if (r->kind == CW_NPC) {
			r->goal = JAR_CW_Slot(e->NPC->tempGoal);
			r->saber = JAR_CW_Saber(e);
			h->vehicle = e->m_pVehicle ? qtrue : qfalse;
			h->begun = e->think != NPC_Begin ? qtrue : qfalse;
			VectorCopy(e->r.currentOrigin, h->origin);
			VectorCopy(e->r.currentAngles, h->angles);
		}
	}
	CW_N(r->old, MAX_CLIENTS, ENTITYNUM_WORLD - 1);
	CW_N(r->kind, CW_MAP, CW_AUX);
	CW_N(r->ordinal, 0, jarCWCount);
	CW_N(r->source, 0, jarCWCount);
	CW_N(r->child, 0, 0x7ffffffe);
	CW_N(r->type, 0, ET_EVENTS - 1);
	CW_N(r->item, 0, bg_numItems - 1);
	CW_BUF(h->classname);
	CW_BUF(h->npc);
	CW_BIT(h->bmodel);
	if (h->bmodel)
		CW_BUF(h->brush);
	CW_INT(h->spawnflags);
	CW_BIT(cast->authored);
	if (cast->authored) {
		CW_BIT(cast->performer);
		CW_BIT(cast->ready);
		CW_BIT(cast->unarmed);
		CW_BIT(cast->noDelay);
		CW_FLOAT(cast->turf);
		CW_VECTOR(cast->home);
		CW_BUF(cast->cameraGroup);
	}
	if (r->kind == CW_NPC) {
		const char *p;
		if (!c->io.src || JAR_CKGet32(c->io.src + 4) >= 2) {
			CW_N(h->fight.pair, -0x7ffffffe, 0x7ffffffe);
			CW_N(h->fight.reserve, -1, 1000000);
			CW_N(h->fight.baseHealth, 0, 1000000);
			CW_N(h->fight.fraction, 0, 1000000);
			if ((h->fight.pair <= 0 && h->fight.reserve) ||
				(h->fight.pair && (h->fight.baseHealth || !cast->authored)) ||
				(h->fight.pair < 0 && r->source) ||
				(h->fight.pair > 0 && !jarCWMap[r->source].ordinary))
				return 0;
		}
		CW_N(r->goal, -1, ENTITYNUM_WORLD - 1);
		CW_N(r->saber, -1, ENTITYNUM_WORLD - 1);
		CW_BIT(h->vehicle);
		CW_BIT(h->begun);
		CW_VECTOR(h->origin);
		CW_VECTOR(h->angles);
		if (r->type != ET_NPC || !h->npc[0] || Q_stricmp(h->classname, "NPC") ||
			(r->goal >= 0 && r->goal < MAX_CLIENTS) || (r->saber >= 0 && r->saber < MAX_CLIENTS))
			return 0;
		for (p = h->npc; *p; ++p) {
			if ((*p < 'a' || *p > 'z') && (*p < 'A' || *p > 'Z') &&
				(*p < '0' || *p > '9') && *p != '_' && *p != '-')
				return 0;
		}
	} else {
		r->goal = r->saber = -1;
		if (r->source || r->child || r->type == ET_NPC)
			return 0;
	}
	if (!c->io.ok || !h->classname[0] || (r->kind == CW_MAP) != !!r->ordinal ||
		(h->bmodel && r->kind != CW_MAP) || (!!r->child != !!r->source))
		return 0;
	if (r->kind == CW_ITEM && (!r->item || r->type != ET_ITEM ||
		!bg_itemlist[r->item].classname || Q_stricmp(h->classname, bg_itemlist[r->item].classname)))
		return 0;
	if (r->kind == CW_AUX && Q_stricmp(h->classname, "campaign_security_key") &&
		Q_stricmp(h->classname, "trigger_door") && Q_stricmp(h->classname, "noclass"))
		return 0;
	return 1;
}

static int JAR_CW_Record(jarCWContext_t *c, jarCWIndex_t *r, const jarCWHeader_t *h, gentity_t *e)
{
	gentity_t shadow = {0}, goal = {0};
	const gentity_t *turret = NULL;
	gclient_t client = {0};
	gNPC_t npc = {0};
	Vehicle_t vehicle = {0};
	if (c->io.src && !c->apply) {
		e = &shadow;
		e->r.bmodel = h->bmodel;
		e->client = &client;
		e->NPC = &npc;
		e->NPC->tempGoal = &goal;
		e->m_pVehicle = &vehicle;
	} else if (c->apply) {
		trap->UnlinkEntity((sharedEntity_t *)e);
		if (r->kind == CW_MAP && e->s.modelGhoul2 && !Q_stricmp(h->classname, "misc_turret")) {
			shadow = *e;
			turret = &shadow;
		}
		e->classname = JAR_CW_Copy(h->classname, e->classname);
		e->NPC_type = JAR_CW_Copy(h->npc, e->NPC_type);
		e->spawnflags = h->spawnflags;
		e->s.eType = r->type;
		e->item = r->item ? &bg_itemlist[r->item] : NULL;
		if (e->item)
			RegisterItem(e->item);
		e->s.event = e->s.eventParm = e->eventTime = 0;
		JAR_CW_WriteCast(e, &h->cast);
	}
	if (!JAR_CW_EntityFields(c, e, r->type, turret) || !JAR_CW_Timers(&c->io, e, &c->timers, c->apply))
		return 0;
	if (r->kind == CW_NPC) {
		if (!e->client || !e->NPC || (h->vehicle && !e->m_pVehicle) ||
			(r->goal >= 0 && !e->NPC->tempGoal))
			return 0;
		if (!JAR_CW_PlayerFields(c, e->client) ||
			!JAR_CW_NPCFields(c, e->NPC, r->goal < 0 ? NULL : e->NPC->tempGoal) ||
			(h->vehicle && !JAR_CW_VehicleFields(c, e->m_pVehicle)))
			return 0;
		if (c->apply) {
			playerState_t *ps = &e->client->ps;
			// Older saber rolls could put a random value in the saved foot
			// placement deadline. A normal step schedules at most 100 ms.
			if (ps->slopeRecalcTime > level.time &&
				(int64_t)ps->slopeRecalcTime > (int64_t)ps->commandTime + 100)
				ps->slopeRecalcTime = 0;
			// Contact budgets and pending bolt guards belong to the live world.
			memset(e->NPC->jarSaberWound, 0, sizeof(e->NPC->jarSaberWound));
			e->NPC->jarBoltBlock = BLOCKED_NONE;
			e->NPC->jarBoltFrame = 0;
			// The opening after a lock win belongs to the two fighters
			// in that encounter, even if the saved lock has already ended.
			JAR_EndJediOpening(e);
			// A lock belongs to a live target epoch. Require a fresh
			// decision after restoring, even if the slot was reused.
			if (e->client->NPC_class == CLASS_ROCKETTROOPER && ps->weapon == WP_ROCKET_LAUNCHER &&
				ps->weaponstate == WEAPON_CHARGING_ALT)
			{
				e->NPC->attackHoldTime = e->NPC->jetLockTarget = 0;
				ps->weaponstate = WEAPON_READY;
				ps->weaponChargeTime = ps->weaponChargeSubtractTime = 0;
				BG_ClearRocketLock(ps);
			}
			NPC_RestoreSurfaces(e);
			e->client->ps.clientNum = e->s.clientNum = e->s.number;
			e->s.m_iVehicleNum = e->client->ps.m_iVehicleNum;
			// Only two NPC records can carry both sides of a lock. Neither a
			// returning player nor a substitute inherits that interaction.
			if ((ps->saberLockTime || ps->saberLockFrame) &&
				(ps->saberLockEnemy < MAX_CLIENTS || ps->saberLockEnemy >= ENTITYNUM_WORLD)) {
				JAR_ReleaseSaberLock(e->client);
				e->s.torsoAnim = ps->torsoAnim;
				e->s.legsAnim = ps->legsAnim;
				e->s.saberMove = ps->saberMove;
				e->s.forceFrame = 0;
			}
			e->s.saberInFlight = qfalse;
			e->s.saberEntityNum = e->client->ps.saberEntityNum;
			if (e->m_pVehicle) {
				gentity_t *pilot = (gentity_t *)e->m_pVehicle->m_pPilot;
				// Boarding links both owners for movement prediction. The
				// vehicle encodes pilot slot + 1, unlike the rider's raw slot.
				if (pilot && pilot->client) {
					pilot->s.m_iVehicleNum = pilot->client->ps.m_iVehicleNum = e->s.number;
					pilot->r.ownerNum = pilot->s.owner = e->s.number;
					e->r.ownerNum = e->s.owner = pilot->s.number;
					e->s.m_iVehicleNum = e->client->ps.m_iVehicleNum = pilot->s.number + 1;
				} else {
					e->s.m_iVehicleNum = e->client->ps.m_iVehicleNum = 0;
				}
			}
		}
	}
	return c->io.ok;
}

static int JAR_CW_Nested(jarCheckpointStream_t *s, int (*save)(void *, int))
{
	int n = save(NULL, 0);
	JAR_CKPut(s, n);
	if (!s->ok || n <= 0 || n > s->size - s->pos)
		return 0;
	if (s->dst && save(s->dst + s->pos, n) != n)
		return 0;
	s->pos += n;
	return 1;
}

static int JAR_CW_Map(jarCWContext_t *c)
{
	char name[MAX_QPATH] = "", checksum[48] = "";
	char expected[MAX_QPATH], mounted[48];
	unsigned signature = jarCWSignature;
	int count = jarCWCount, clock = level.time;
	trap->Cvar_VariableStringBuffer("mapname", expected, sizeof(expected));
	trap->Cvar_VariableStringBuffer("sv_mapChecksum", mounted, sizeof(mounted));
	if (!c->io.src) {
		Q_strncpyz(name, expected, sizeof(name));
		Q_strncpyz(checksum, mounted, sizeof(checksum));
	}
	CW_BUF(name);
	CW_BUF(checksum);
	CW_INT(signature);
	CW_INT(count);
	CW_INT(clock);
	if (!c->io.ok || !name[0] || Q_stricmp(name, expected) || strcmp(checksum, mounted) ||
		signature != jarCWSignature || count != jarCWCount)
		return 0;
	c->offset = (unsigned)level.time - (unsigned)clock;
	return 1;
}

int JAR_CW_Save(void *out, int capacity)
{
	jarCWContext_t stream = {0}, *c = &stream;
	int i, count = 0, size;
	if (!jarCWEnabled || !JAR_CampaignActive() || level.spawning || jarCWConstructing ||
		level.num_entities > ENTITYNUM_WORLD || !trap->JAR_ICARUSSave)
		return 0;
	JAR_CKBegin(&c->io, out, capacity);
	if (!JAR_CW_Map(c))
		return 0;
	for (i = 1; i <= jarCWCount; ++i) {
		JAR_CKPut(&c->io, jarCWMap[i].children);
		JAR_CKPut(&c->io, jarCWMap[i].portals);
	}
	for (i = MAX_CLIENTS; i < level.num_entities; ++i)
		if (JAR_CW_Kind(&g_entities[i]))
			++count;
	JAR_CKPut(&c->io, count);
	for (i = MAX_CLIENTS; i < level.num_entities; ++i) {
		gentity_t *e = &g_entities[i];
		jarCWIndex_t index = {0};
		jarCWHeader_t header;
		if (!JAR_CW_Kind(e))
			continue;
		if (e->s.number != i || !JAR_CW_Header(c, &index, &header, e) ||
			!JAR_CW_Record(c, &index, &header, e)) {
			trap->Print("Campaign checkpoint could not capture entity %d (%s).\n",
				i, e->classname ? e->classname : "unnamed");
			return 0;
		}
	}
	if (!JAR_CW_Rails(&c->io, NULL, 0, qfalse) ||
		!JAR_CW_Nested(&c->io, JAR_SceneSave) ||
		!JAR_CW_Nested(&c->io, trap->JAR_ICARUSSave))
		return 0;
	size = JAR_CKFinish(&c->io, JAR_CW_MAGIC, JAR_CW_VERSION);
	if (out && size && !JAR_CW_Restore(out, size, NULL, 0, qfalse))
		return 0;
	return size;
}

static int JAR_CW_PreparePlayers(jarCWPlan_t *plan, const int *map, int count)
{
	unsigned char assigned[MAX_CLIENTS] = {0};
	int i;
	if (count < 0 || count > MAX_CLIENTS)
		return 0;
	for (i = 0; i < MAX_GENTITIES; ++i) {
		plan->slots[i] = -1;
		if (i < MAX_CLIENTS || (i < level.num_entities && g_entities[i].inuse &&
			JAR_CW_Kind(&g_entities[i]) == CW_SKIP))
			plan->reserved[i] = CW_KEEP;
	}
	for (i = 0; i < MAX_CLIENTS; ++i) {
		int n = map ? (i < count ? map[i] : -1) :
			(i < level.maxclients && g_entities[i].inuse && g_entities[i].client ? i : -1);
		if (n == -1)
			continue;
		if (n < 0 || n >= level.maxclients || assigned[n] ||
			!g_entities[n].inuse || !g_entities[n].client)
			return 0;
		plan->slots[i] = n;
		assigned[n] = 1;
	}
	return 1;
}

static int JAR_CW_MatchActor(const jarCWPlan_t *plan, const jarCWIndex_t *r, const jarCWHeader_t *h)
{
	int i;
	if (!r->source)
		return -1;
	for (i = MAX_CLIENTS; i < level.num_entities; ++i) {
		const jarCWIdentity_t *id = &jarCWIdentity[i];
		gentity_t *e = &g_entities[i];
		if (id->source != r->source || id->child != r->child || plan->reserved[i] ||
			JAR_CW_Kind(e) != CW_NPC || !e->NPC_type || Q_stricmp(e->NPC_type, h->npc))
			continue;
		if (!!e->m_pVehicle == !!h->vehicle && (h->begun || e->think == NPC_Begin) &&
			(r->goal < 0 || e->NPC->tempGoal))
			return i;
	}
	return -1;
}

static int JAR_CW_Seen(jarCWPlan_t *plan, int old)
{
	if (old == -1)
		return 1;
	if (old < MAX_CLIENTS || old >= ENTITYNUM_WORLD || plan->seen[old])
		return 0;
	plan->seen[old] = 1;
	return 1;
}

static int JAR_CW_Match(jarCWPlan_t *plan, jarCWIndex_t *r, const jarCWHeader_t *h)
{
	int n = -1;
	if (!JAR_CW_Seen(plan, r->old) || !JAR_CW_Seen(plan, r->goal) ||
		!JAR_CW_Seen(plan, r->saber))
		return 0;
	if (r->kind == CW_MAP) {
		gentity_t *e;
		n = jarCWMap[r->ordinal].slot;
		if (n < MAX_CLIENTS || n >= level.num_entities || plan->represented[r->ordinal])
			return 0;
		e = &g_entities[n];
		if (!e->inuse || e->s.number != n || jarCWIdentity[n].ordinal != r->ordinal ||
			!e->classname || Q_stricmp(e->classname, h->classname) || e->r.bmodel != h->bmodel ||
			(h->brush[0] && (!e->model || Q_stricmp(e->model, h->brush))))
			return 0;
		plan->represented[r->ordinal] = 1;
	} else if (r->kind == CW_NPC) {
		if (r->child > plan->children[r->source])
			return 0;
		n = JAR_CW_MatchActor(plan, r, h);
	}
	r->current = n;
	if (n >= 0) {
		if (plan->reserved[n])
			return 0;
		plan->reserved[n] = CW_KEEP;
		plan->slots[r->old] = n;
		if (r->goal >= 0)
			plan->slots[r->goal] = JAR_CW_Slot(g_entities[n].NPC->tempGoal);
		if (r->saber >= 0)
			plan->slots[r->saber] = JAR_CW_Saber(&g_entities[n]);
	}
	return 1;
}

// Give the VM a complete proposed mapping without spawning anything.
// G_TrySpawn chooses the actual slots later, at which point both nested
// archives are checked again against the final live assignments.
static int JAR_CW_Propose(jarCWPlan_t *plan)
{
	const int end = ENTITYNUM_MAX_NORMAL - JAR_MP_ENTITY_RESERVE;
	int i, n = MAX_CLIENTS, spare = 0;
	// Older MP spawners dropped some campaign floor units entirely. These
	// static units stay in the world even when empty, so a saved record
	// always wins. Never displace an entity required by the checkpoint.
	for (i = MAX_CLIENTS; i < ENTITYNUM_WORLD; ++i) {
		if (i < end && !plan->reserved[i]) ++spare;
		if (plan->seen[i] && plan->slots[i] < 0) --spare;
	}
	for (i = MAX_CLIENTS; i < level.num_entities && spare > 0; ++i) {
		if (!plan->reserved[i] && jarCWIdentity[i].ordinal &&
			!plan->represented[jarCWIdentity[i].ordinal] && g_entities[i].inuse &&
			g_entities[i].r.linked && JAR_CampaignFloorUnit(&g_entities[i])) {
			plan->reserved[i] = CW_RETAIN_UNIT;
			--spare;
		}
	}
	for (i = MAX_CLIENTS; i < ENTITYNUM_WORLD; ++i) {
		if (!plan->seen[i] || plan->slots[i] >= 0)
			continue;
		while (n < end && plan->reserved[n])
			++n;
		if (n >= end)
			return 0;
		plan->slots[i] = n;
		plan->reserved[n++] = CW_PROPOSED;
	}
	return 1;
}

static int JAR_CW_Prepare(jarCWPlan_t *plan, const void *data, int length, const int *clientMap, int clientCount)
{
	jarCWContext_t *c = &plan->context;
	jarCheckpointStream_t *s = &c->io;
	int i, previous = -1;
	c->slots = plan->slots;
	if ((!JAR_CKOpen(s, data, length, JAR_CW_MAGIC, JAR_CW_VERSION) &&
		!JAR_CKOpen(s, data, length, JAR_CW_MAGIC, 1)) ||
		!JAR_CW_Map(c) || !JAR_CW_PreparePlayers(plan, clientMap, clientCount))
		return 0;
	for (i = 1; i <= jarCWCount; ++i) {
		plan->children[i] = JAR_CKCount(s, 0x7ffffffe);
		plan->portals[i] = JAR_CKCount(s, 1024);
		if (!s->ok || (plan->portals[i] != jarCWMap[i].portals &&
			(jarCWMap[i].slot < MAX_CLIENTS || jarCWMap[i].slot >= level.num_entities ||
			!g_entities[jarCWMap[i].slot].inuse || !g_entities[jarCWMap[i].slot].r.bmodel)))
			return 0;
	}
	plan->count = JAR_CKCount(s, ENTITYNUM_WORLD - MAX_CLIENTS);
	for (i = 0; i < plan->count; ++i) {
		jarCWIndex_t *r = &plan->records[i];
		jarCWHeader_t h;
		r->start = s->pos;
		if (!JAR_CW_Header(c, r, &h, NULL) || r->old <= previous ||
			!JAR_CW_Match(plan, r, &h) || !JAR_CW_Record(c, r, &h, NULL))
			return 0;
		previous = r->old;
		r->end = s->pos;
	}
	if (!s->ok || !JAR_CW_Propose(plan))
		return 0;
	plan->railStart = s->pos;
	if (!JAR_CW_Rails(s, c->slots, c->offset, qfalse))
		return 0;
	plan->railEnd = s->pos;
	plan->sceneSize = JAR_CKCount(s, JAR_CHECKPOINT_BLOB_MAX);
	plan->scene = JAR_CKRead(s, plan->sceneSize);
	plan->scriptSize = JAR_CKCount(s, JAR_CHECKPOINT_BLOB_MAX);
	plan->script = JAR_CKRead(s, plan->scriptSize);
	return s->ok && s->pos == s->size && plan->sceneSize && plan->scriptSize &&
		JAR_SceneLoad(plan->scene, plan->sceneSize, c->slots, MAX_GENTITIES, qtrue) &&
		trap->JAR_ICARUSLoad(plan->script, plan->scriptSize, c->slots, MAX_GENTITIES, qtrue);
}

static void JAR_CW_Discard(gentity_t *entity)
{
	if (entity->NPC && entity->NPC->tempGoal) {
		gentity_t *goal = entity->NPC->tempGoal;
		if (goal->inuse && goal->parent == entity) {
			entity->NPC->tempGoal = NULL;
			G_FreeEntity(goal);
		}
	}
	entity->neverFree = qfalse;
	G_FreeEntity(entity);
}

static int JAR_CW_ClearFresh(jarCWPlan_t *plan)
{
	int i;
	JAR_CW_CloseMonitors();
	// Portal counts belong to the BSP's collision areas, not to a mover
	// slot. Reconcile them before freeing any destroyed door or wall.
	for (i = 1; i <= jarCWCount; ++i) {
		jarCWMap_t *m = &jarCWMap[i];
		while (m->portals != plan->portals[i]) {
			int step = m->portals < plan->portals[i] ? 1 : -1;
			trap->AdjustAreaPortalState((sharedEntity_t *)&g_entities[m->slot], step > 0 ? qtrue : qfalse);
			m->portals += step;
		}
		m->children = plan->children[i];
	}
	for (i = MAX_CLIENTS; i < level.num_entities; ++i) {
		if (plan->reserved[i] == CW_RETAIN_UNIT) {
			trap->UnlinkEntity((sharedEntity_t *)&g_entities[i]);
		} else if (plan->reserved[i] != CW_KEEP && JAR_CW_Kind(&g_entities[i]) != CW_SKIP) {
			JAR_CW_Discard(&g_entities[i]);
			if (g_entities[i].inuse)
				return 0;
		}
	}
	return 1;
}

static int JAR_CW_Construct(jarCWPlan_t *plan)
{
	int i;
	jarCWContext_t *c = &plan->context;
	for (i = 0; i < plan->count; ++i) {
		jarCWIndex_t *r = &plan->records[i];
		jarCWHeader_t h;
		gentity_t *e = r->current >= 0 ? &g_entities[r->current] : NULL;
		c->io.pos = r->start;
		if (!JAR_CW_Header(c, r, &h, NULL))
			return 0;
		if (r->kind == CW_NPC) {
			if (!e)
				e = JAR_CW_NewActor(h.npc, &h.cast, h.spawnflags, h.origin, h.angles, h.vehicle, h.begun);
			else if (e->think == NPC_Begin && h.begun)
				NPC_Begin(e);
			if (!e || !e->inuse || !e->client || !e->NPC ||
				(h.vehicle && !e->m_pVehicle))
				return 0;
			if (r->goal >= 0) {
				int goal = JAR_CW_Slot(e->NPC->tempGoal);
				if (goal < MAX_CLIENTS || goal >= level.num_entities || !g_entities[goal].inuse)
					return 0;
				plan->slots[r->goal] = goal;
			}
			if (r->saber >= 0)
				plan->slots[r->saber] = JAR_CW_Saber(e);
			jarCWIdentity[e->s.number].source = r->source;
			jarCWIdentity[e->s.number].child = r->child;
			jarCWIdentity[e->s.number].fight = h.fight;
		} else if (!e && r->kind != CW_MAP) {
			e = G_TrySpawn();
		}
		if (!e || !e->inuse)
			return 0;
		r->current = plan->slots[r->old] = e->s.number;
	}
	return 1;
}

static qboolean JAR_CW_AloraTask(gentity_t *actor)
{
	return actor->s.eType == ET_NPC && actor->r.linked && actor->health > 0 && actor->NPC && actor->client &&
		actor->NPC->jumpState == JS_WAITING && actor->NPC->tempBehavior == BS_DEFAULT &&
		!(actor->r.svFlags & SVF_ICARUS_FREEZE) && !(actor->NPC->scriptFlags & SCF_LOCKED_ENEMY) &&
		!actor->NPC->defendEnt && JAR_CampaignActor(actor) && JAR_MP_AutonomousNPC(actor) &&
		!JAR_SceneTravelLocked() && JAR_AloraLandingTask(actor, qtrue) && actor->NPC->tempGoal->inuse &&
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_BSTATE) &&
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, TID_ANGLE_FACE);
}

static void JAR_CW_RetryAlora(void)
{
	gentity_t *actor = jarCWLanding.actor;
	if (!actor)
		return;
	// A new order or a recycled slot ends the retry, even if a similar
	// task later takes the same route. A live player chase is preserved.
	if (JAR_MP_EntityEpoch(actor->s.number) != jarCWLanding.actorEpoch ||
		actor->taskID[TID_MOVE_NAV] != jarCWLanding.task || !JAR_CW_AloraTask(actor) ||
		actor->NPC->tempGoal != jarCWLanding.marker ||
		JAR_MP_EntityEpoch(jarCWLanding.marker->s.number) != jarCWLanding.markerEpoch) {
		jarCWLanding.actor = NULL;
		return;
	}
	if (actor->client->ps.groundEntityNum == ENTITYNUM_NONE || !NPC_PlayerInPlay(actor->enemy))
		return;
	jarCWLanding.actor = NULL;
	JAR_CompleteAloraLanding(actor);
}

static void JAR_CW_ResumeAlora(gentity_t *actor)
{
	// Older saves already consumed the scripted jump. A subsequent
	// combat jump or a missing party member can defer the handoff.
	if (!JAR_CW_AloraTask(actor))
		return;
	jarCWLanding.actor = actor;
	jarCWLanding.marker = actor->NPC->tempGoal;
	jarCWLanding.actorEpoch = JAR_MP_EntityEpoch(actor->s.number);
	jarCWLanding.markerEpoch = JAR_MP_EntityEpoch(jarCWLanding.marker->s.number);
	jarCWLanding.task = actor->taskID[TID_MOVE_NAV];
	JAR_CW_RetryAlora();
}

static void JAR_CW_ResumeAmbusher(gentity_t *actor)
{
	// Older saves can have a still-holstered, noclip Jedi on the floor.
	// Recover only a vertical fall from the recorded spawn. A brush or
	// sloped ledge can have nudged the actor sideways by up to its width.
	if (!actor->r.linked || actor->enemy || (actor->r.svFlags & SVF_ICARUS_FREEZE) ||
		!JAR_CampaignAmbusher(actor))
		return;
	playerState_t *ps = &actor->client->ps;
	if (ps->saberHolstered != 2 || (ps->pm_flags & PMF_JAR_CEILING_DROP) ||
		(actor->NPC->scriptFlags & SCF_LOCKED_ENEMY) || actor->NPC->behaviorState != BS_DEFAULT ||
		actor->NPC->tempBehavior != BS_DEFAULT ||
		trap->ICARUS_IsRunning(actor->s.number))
		return;
	jarCWCast_t cast;
	JAR_CW_ReadCast(actor, &cast);
	if (!cast.ready || cast.performer || !VectorCompare(cast.home, actor->s.origin))
		return;
	vec3_t delta, size;
	VectorSubtract(cast.home, ps->origin, delta);
	VectorSubtract(actor->r.maxs, actor->r.mins, size);
	if (delta[2] <= size[2] || fabsf(delta[0]) > size[0] || fabsf(delta[1]) > size[1])
		return;

	trace_t tr;
	trap->Trace(&tr, cast.home, actor->r.mins, actor->r.maxs, cast.home,
		actor->s.number, MASK_NPCSOLID, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || tr.fraction < 1)
		return;
	trap->UnlinkEntity((sharedEntity_t *)actor);
	G_SetOrigin(actor, cast.home);
	VectorCopy(cast.home, ps->origin);
	VectorClear(ps->velocity);
	ps->groundEntityNum = actor->s.groundEntityNum = ENTITYNUM_NONE;
	VectorCopy(cast.home, actor->client->renderInfo.eyePoint);
	actor->client->renderInfo.eyePoint[2] += ps->viewheight;
	NPC_SetAnim(actor, SETANIM_BOTH, BOTH_CEILING_CLING, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
	actor->s.torsoAnim = ps->torsoAnim;
	actor->s.legsAnim = ps->legsAnim;
	trap->LinkEntity((sharedEntity_t *)actor);
}

static int JAR_CW_Apply(jarCWPlan_t *plan)
{
	jarCWContext_t *c = &plan->context;
	int i;
	jarCWLanding.actor = NULL;
	if (!JAR_CW_ClearFresh(plan) || !JAR_CW_Construct(plan))
		return 0;
	c->apply = qtrue;
	c->timers = 0;
	for (i = 0; i < plan->count; ++i) {
		jarCWIndex_t *r = &plan->records[i];
		jarCWHeader_t h;
		c->io.pos = r->start;
		if (!JAR_CW_Header(c, r, &h, NULL) ||
			!JAR_CW_Record(c, r, &h, &g_entities[r->current]) || c->io.pos != r->end)
			return 0;
	}
	c->io.pos = plan->railStart;
	if (!JAR_CW_Rails(&c->io, c->slots, c->offset, qtrue) || c->io.pos != plan->railEnd)
		return 0;
	if (!JAR_SceneLoad(plan->scene, plan->sceneSize, c->slots, MAX_GENTITIES, qfalse))
		return 0;
	if (!trap->JAR_ICARUSLoad(plan->script, plan->scriptSize, c->slots, MAX_GENTITIES, qfalse))
		return 0;
	// A returning player, NPC or mover may occupy the old gap. Leave it
	// clear in that case, including on subsequent restores at this spot.
	for (i = MAX_CLIENTS; i < level.num_entities; ++i) {
		gentity_t *unit = &g_entities[i];
		int hits[64], count, j;
		vec3_t low, high;
		if (plan->reserved[i] != CW_RETAIN_UNIT || !unit->inuse || !JAR_CampaignFloorUnit(unit)) continue;
		// The base intentionally touches the BSP floor. Only test dynamic
		// occupants. Large brush bounds alone do not imply contact.
		VectorAdd(unit->r.currentOrigin, unit->r.mins, low);
		VectorAdd(unit->r.currentOrigin, unit->r.maxs, high);
		count = trap->EntitiesInBox(low, high, hits, ARRAY_LEN(hits));
		for (j = 0; j < count; ++j) {
			gentity_t *other = &g_entities[hits[j]];
			if (other->client || ((other->r.contents & MASK_PLAYERSOLID) &&
				trap->EntityContact(low, high, (sharedEntity_t *)other, qfalse)))
				break;
		}
		if (j < count || count == ARRAY_LEN(hits))
			JAR_CW_Discard(unit);
		else
			trap->LinkEntity((sharedEntity_t *)unit);
	}
	// Check occupancy and script ownership only after the entire world
	// is back in place. Preflight and the on-disk generation stay intact.
	for (i = 0; i < plan->count; ++i) {
		const jarCWIndex_t *r = &plan->records[i];
		if (r->kind == CW_NPC) {
			JAR_CW_ResumeAmbusher(&g_entities[r->current]);
			JAR_CW_ResumeAlora(&g_entities[r->current]);
		}
	}
	return 1;
}

int JAR_CW_Restore(const void *data, int length, const int *clientMap, int clientCount, qboolean apply)
{
	jarCWPlan_t *plan;
	int ok;
	if (!jarCWEnabled || !JAR_CampaignActive() || level.spawning || jarCWConstructing ||
		level.num_entities > ENTITYNUM_WORLD || !trap->JAR_ICARUSLoad ||
		length < JAR_CHECKPOINT_HEADER || length > JAR_CHECKPOINT_BLOB_MAX)
		return 0;
	plan = (jarCWPlan_t *)calloc(1, sizeof(*plan));
	if (!plan)
		return 0;
	ok = JAR_CW_Prepare(plan, data, length, clientMap, clientCount);
	if (ok && apply) {
		// The caller has restarted the BSP. If the native allocator or an
		// actor constructor fails here, abandon this fresh world and keep
		// the previous on-disk generation. Never resume a partial restore.
		jarCWConstructing = qtrue;
		ok = JAR_CW_Apply(plan);
		jarCWConstructing = qfalse;
	}
	free(plan);
	return ok;
}

#undef CW_INT
#undef CW_N
#undef CW_BIT
#undef CW_FLOAT
#undef CW_VECTOR
#undef CW_TIME
#undef CW_STAMP
#undef CW_BUF
#undef CW_STR
#undef CW_PTR
#undef CW_NUM
#undef CW_MODEL
#undef CW_SOUND
#undef JAR_CW_MAGIC
