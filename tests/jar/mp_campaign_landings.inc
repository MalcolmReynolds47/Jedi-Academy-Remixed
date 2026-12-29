// SPDX-License-Identifier: GPL-2.0-only
// Flat-floor engine fixture for the actual join, revive and catch-up search.
static vec3_t playerMins = {-15,-15,DEFAULT_MINS_2}, playerMaxs = {15,15,DEFAULT_MAXS_2};
static vec3_t hazard;
static int liquid, wholeFloor, blockedRing, clipWall;
static gentity_t *reservedCast;
static int castChecks;
static int cabin, floorEntity;

qboolean JAR_CampaignActor(const gentity_t *actor) {
	++castChecks;
	return actor == reservedCast;
}
int TAG_GetOrigin2(const char *owner, const char *name, vec3_t point) { return 0; }
void JAR_CampaignPlace(gentity_t *player, const vec3_t at, const vec3_t angles) {
	VectorCopy(at,player->client->ps.origin);
}
#include "game/g_jar_shared_spawn.inc"

// A low hazard touches the feet but does not reach the origin. Its brush
// bounds include other clear positions, so a box query alone is insufficient.
static qboolean landingContact(const vec3_t low, const vec3_t high, const sharedEntity_t *e, int capsule) {
	if (blockedRing) {
		const float x = (low[0]+high[0])*.5f, y = (low[1]+high[1])*.5f;
		return x*x+y*y < 120*120;
	}
	return wholeFloor || (low[2] < 3 && high[2] > 0 &&
		low[0] < hazard[0]+2 && high[0] > hazard[0]-2 && low[1] < hazard[1]+2 && high[1] > hazard[1]-2);
}

static int landingHits(const vec3_t low, const vec3_t high, int *list, int capacity) {
	if (liquid || !object->r.linked) return 0;
	list[0] = object->s.number;
	return 1;
}

static int landingPoint(const vec3_t at, int skip) {
	return landingContact(at,at,NULL,0) ? liquid : 0;
}

static void landingTrace(trace_t *t, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int skip, int mask, int capsule, int flags, int lod) {
	memset(t,0,sizeof(*t));
	t->fraction = 1;
	VectorCopy(end,t->endpos);
	if (!mins) {
		if (clipWall && (mask & CONTENTS_PLAYERCLIP)) t->fraction = .5f;
		return;
	}
	if (end[2] < start[2]) {
		t->fraction = (start[2]+mins[2]) / (start[2]-end[2]);
		t->endpos[2] = -mins[2];
		t->plane.normal[2] = 1;
		t->entityNum = floorEntity;
		if (cabin && (fabsf(start[0]) > cabin || fabsf(start[1]) > cabin ||
		    fabsf(start[0]) + fabsf(start[1]) > cabin + 14))
			t->startsolid = t->allsolid = qtrue;
	} else if (mask & liquid) {
		vec3_t low, high;
		VectorAdd(start,mins,low);
		VectorAdd(start,maxs,high);
		t->startsolid = landingContact(low,high,NULL,0);
	}
}

static void testCaptiveLandings(const int *hazards, int count) {
	gentity_t *beast = g_entities+MAX_CLIENTS, *guest = g_entities+1;
	VectorSet(beast->r.currentOrigin,0,0,48);
	beast->r.mins[2] = -48;
	beast->r.maxs[0] = 61;
	VectorCopy(playerMins,guest->r.mins);
	VectorCopy(playerMaxs,guest->r.maxs);
	guest->clipmask = MASK_PLAYERSOLID;
	vec3_t at, low, high;
	for (int h=0; h<count; ++h) {
		liquid = hazards[h];
		for (int yaw=0; yaw<360; yaw+=45) {
			beast->client->ps.viewangles[YAW] = yaw;
			VectorSet(hazard,cosf(DEG2RAD(yaw))*100,sinf(DEG2RAD(yaw))*100,0);
			VectorSet(guest->client->ps.origin,hazard[0],hazard[1],80);
			CHECK(G_MonsterLanding(beast,guest,at));
			VectorAdd(at,playerMins,low);
			VectorAdd(at,playerMaxs,high);
			CHECK(!landingContact(low,high,NULL,0));
		}
	}
	liquid = 0;
	blockedRing = 1;
	CHECK(G_MonsterLanding(beast,guest,at) && VectorLength(at)>120);
	blockedRing = 0;
	object->flags |= FL_INACTIVE;
	VectorSet(actors[0].ps.origin,hazard[0],hazard[1],24);
	CHECK(G_MonsterLanding(beast,guest,at) && Distance(at,actors[0].ps.origin)>32);
	clipWall = 1;
	CHECK(!G_MonsterLanding(beast,guest,at));
	clipWall = 0;
	object->flags &= ~FL_INACTIVE;
	wholeFloor = 1;
	VectorSet(at,10,20,30);
	CHECK(!G_MonsterLanding(beast,guest,at) && at[0]==10 && at[1]==20 && at[2]==30);
	campaign = 0;
	CHECK(G_MonsterLanding(beast,guest,at) && fabsf(at[0]-hazard[0])<.01f);
	campaign = 1;
	wholeFloor = 0;
	VectorSet(actors[0].ps.origin,0,0,24);
	VectorSet(actors[1].ps.origin,0,0,24);
}

static void testLandings(void) {
	gentity_t *e = reset("trigger_hurt",42);
	e->damage = 5000;
	CHECK(JAR_CampaignPuzzleSpawn(e));
	e->r.contents = CONTENTS_TRIGGER;
	level.maxclients = 4;
	level.num_entities = DEVICE+1;
	level.mapname[0] = 0;
	imports.Trace = landingTrace;
	imports.PointContents = landingPoint;
	imports.EntitiesInBox = landingHits;
	imports.EntityContact = landingContact;
	for (int n=0; n<4; ++n) {
		actors[n].pers.connected = CON_CONNECTED;
		VectorSet(actors[n].ps.origin,0,0,24);
	}
	const int hazards[] = {0,CONTENTS_LAVA,CONTENTS_SLIME};
	floorEntity = ENTITYNUM_WORLD;
	testCaptiveLandings(hazards,ARRAY_LEN(hazards));
	for (int h=0; h<ARRAY_LEN(hazards); ++h) {
		liquid = hazards[h];
		for (int yaw=0; yaw<360; yaw+=45) {
			const float angle = DEG2RAD(yaw+180);
			VectorSet(hazard,cosf(angle)*48,sinf(angle)*48,24.25f);
			for (int seat=1; seat<4; ++seat) {
				vec3_t at = {0,0,24}, low, high;
				CHECK(JAR_SharedStart(g_entities+seat,at,yaw,g_entities));
				VectorAdd(at,playerMins,low);
				VectorAdd(at,playerMaxs,high);
				CHECK(!landingContact(low,high,NULL,0));
			}
		}
	}
	liquid = 0;
	wholeFloor = 1;
	vec3_t at = {0,0,24};
	// An unsafe floor should not scan the cast, but the same delayed
	// spawner must still reserve its mark once the hazard is disabled.
	reservedCast = g_entities + level.num_entities;
	reservedCast->s.number = level.num_entities++;
	reservedCast->inuse = qtrue;
	reservedCast->NPC_type = "guard";
	VectorSet(reservedCast->s.origin,-48,0,24);
	castChecks = 0;
	CHECK(!JAR_SharedStart(g_entities+1,at,0,g_entities));
	CHECK(VectorCompare(at,actors[0].ps.origin) && !castChecks);
	e->flags |= FL_INACTIVE;
	CHECK(JAR_SharedStart(g_entities+1,at,0,g_entities));
	CHECK(castChecks && (fabsf(at[0]+48)>=40 || fabsf(at[1])>=40));
	reservedCast->NPC_type = NULL;
	reservedCast = NULL;
	castChecks = 0;
	VectorCopy(actors[0].ps.origin,at);
	CHECK(JAR_SharedStart(g_entities+1,at,0,g_entities) && fabsf(at[0]+48)<.01f);
	CHECK(!castChecks);
	e->flags &= ~FL_INACTIVE;
	VectorCopy(actors[0].ps.origin,at);
	e->NPC_targetname = "patrol";
	CHECK(JAR_SharedStart(g_entities+1,at,0,g_entities));
	e->NPC_targetname = NULL;
	VectorCopy(actors[0].ps.origin,at);
	e->touch = NULL;
	CHECK(JAR_SharedStart(g_entities+1,at,0,g_entities));
	e->touch = JAR_MapHurt;
	// Rejoining a centered rider in a narrow car. There is room beside
	// them, but the normal 48-unit formation intersects the shaft wall.
	floorEntity = level.num_entities++;
	gentity_t *lift = &g_entities[floorEntity];
	lift->s.number = floorEntity;
	lift->s.eType = ET_MOVER;
	lift->inuse = lift->r.bmodel = lift->r.linked = qtrue;
	actors[0].ps.groundEntityNum = floorEntity;
	cabin = 43;
	vec3_t seat;
	VectorCopy(actors[0].ps.origin,seat);
	CHECK(!JAR_SharedStart(g_entities+1,seat,0,g_entities)); // whole floor still hazardous
	wholeFloor = 0;
	for (int yaw=0; yaw<360; yaw+=15) {
		VectorCopy(actors[0].ps.origin,seat);
		CHECK(JAR_SharedStart(g_entities+1,seat,yaw,g_entities));
		CHECK(fabsf(seat[0]) >= 32 || fabsf(seat[1]) >= 32);
		CHECK(fabsf(seat[0]) <= cabin && fabsf(seat[1]) <= cabin && seat[2] < 24.25f);
	}
	cabin = 31;
	VectorCopy(actors[0].ps.origin,seat);
	CHECK(!JAR_SharedStart(g_entities+1,seat,0,g_entities));
	cabin = 43;
	lift->r.linked = qfalse;
	CHECK(!JAR_SharedStart(g_entities+1,seat,0,g_entities));
	lift->r.linked = qtrue;
	floorEntity = ENTITYNUM_WORLD;
	CHECK(!JAR_SharedStart(g_entities+1,seat,0,g_entities));
	cabin = 0;
	actors[0].ps.groundEntityNum = ENTITYNUM_WORLD;
	wholeFloor = 1;
	// Keep exact authored cutscene marks and Sandbox placement intact.
	CHECK(JAR_SharedStart(g_entities+1,at,0,NULL));
	campaign = 0;
	VectorCopy(actors[0].ps.origin,at);
	CHECK(JAR_SharedStart(g_entities+1,at,0,g_entities));
	CHECK(!damage && !targetEvents);
}
