// SPDX-License-Identifier: GPL-2.0-only
// Native fixture, game headers and q_math.c. Mocks only the engine boundary
// and underlying MP spawn functions, no game process or renderer.
#include "game/g_local.h"
#include "game/g_jar_campaign.h"
#include "game/g_jar_campaign_world_private.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(1);} } while (0)
enum { DEVICE = MAX_CLIENTS+10, SHOT = DEVICE+1 };
gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;
gameImport_t imports;
gameImport_t *trap = &imports;

static gclient_t actors[MAX_CLIENTS+1];
static gNPC_t npc;
static int campaign, scene, visible, hit, numShots, damage, flags, mod, effects, uses, sounds, activator;
static int targetEvents, hitEvents, models, splashes, reenter, replaced;
static unsigned epoch;
static const char *values[32][2];
static int valueCount;
static gentity_t *object;
static int records[MAX_CLIENTS], nameCount;
static char names[JAR_CS_RECORDS*2][MAX_QPATH];
char *G_NewString(const char *s) {
	CHECK(nameCount < ARRAY_LEN(names) && strlen(s)<MAX_QPATH);
	return strcpy(names[nameCount++],s);
}
int JAR_CampaignRecord(const gentity_t *player) {
	const int n=player->s.number;
	return n>=0 && n<level.maxclients ? records[n] : -1;
}
static void link_ent(sharedEntity_t *e) { e->r.linked = qtrue; }
static void unlink_ent(sharedEntity_t *e) { e->r.linked = qfalse; }
static qboolean pvs(const vec3_t x, const vec3_t y) { return visible; }
static void trace(trace_t *t, const vec3_t a, const vec3_t b, const vec3_t c, const vec3_t d,
                  int pass, int mask, int capsule, int traceFlags, int lod) {
	memset(t,0,sizeof(*t));
	t->fraction = hit == ENTITYNUM_NONE ? 1 : 0.5f;
	t->entityNum = hit;
}

int Q_stricmp(const char *a, const char *b) {
#ifdef _WIN32
	return _stricmp(a,b);
#else
	return strcasecmp(a,b);
#endif
}
static void kv(const char *key, const char *val) {
	CHECK(valueCount < 32);
	values[valueCount][0]=key;
	values[valueCount++][1]=val;
}
qboolean G_SpawnString(const char *key,const char *fallback,char **out) {
	for (int i=0;i<valueCount;++i) {
		if (!Q_stricmp(values[i][0],key)) {
			*out=(char *)values[i][1];
			return qtrue;
		}
	}
	*out=(char *)fallback;
	return qfalse;
}
qboolean G_SpawnFloat(const char *key,const char *fallback,float *out) {
	char *s;
	int found=G_SpawnString(key,fallback,&s);
	*out=(float)atof(s);
	return found;
}
qboolean G_SpawnVector(const char *key,const char *fallback,float *out) {
	char *s;
	int found=G_SpawnString(key,fallback,&s);
	CHECK(sscanf(s,"%f %f %f",out,out+1,out+2)==3);
	return found;
}
qboolean G_SpawnInt(const char *key,const char *fallback,int *out) {
	char *s;
	int found=G_SpawnString(key,fallback,&s);
	*out=atoi(s);
	return found;
}
qboolean JAR_CampaignActive(void) { return campaign; }
qboolean JAR_SceneActive(void) { return scene; }
qboolean JAR_CampaignSpawnEntity(gentity_t *e) { return qtrue; }
static qboolean JAR_CampaignPlayer(gentity_t *p) {
	return p->client && p->s.number < level.maxclients && p->inuse && p->health > 0 &&
	       p->client->sess.sessionTeam != TEAM_SPECTATOR && p->client->ps.pm_type == PM_NORMAL;
}
unsigned JAR_MP_EntityEpoch(int slot) { return epoch; }
void G_SetOrigin(gentity_t *e,vec3_t pos) { VectorCopy(pos,e->r.currentOrigin); }
void G_SoundAtLoc(vec3_t pos,int channel,int index) { ++sounds; }
int G_SoundIndex(const char *path) { return 3; }
int G_EffectIndex(const char *path) { return 4; }
int G_ModelIndex(const char *path) { ++models;return 42; }
void G_Sound(gentity_t *actor,int channel,int idx) { ++sounds; }
gentity_t *G_PlayEffectID(int fx,vec3_t origin,vec3_t normal) { ++effects;return NULL; }
qboolean G_RadiusDamage(vec3_t pos,gentity_t *a,float dmg,float radius,gentity_t *ignore,gentity_t *shot,int kind) {
	++splashes;
	return qtrue;
}
void G_Damage(gentity_t *victim,gentity_t *inf,gentity_t *a,vec3_t dir,vec3_t point,int d,int f,int m) {
	damage+=d;
	flags=f;
	mod=m;
}
void G_UseTargets(gentity_t *e,gentity_t *p) {
	++targetEvents;
	activator=p?p->s.number:-1;
	if (reenter && e->use) e->use(e,p,p);
	if (replaced) ++epoch;
}
void G_UseTargets2(gentity_t *e,gentity_t *p,const char *key) {
	++hitEvents;
	if (replaced) ++epoch;
}
qboolean G_ActivateBehavior(gentity_t *e,int b) {
	if (b==BSET_USE) ++uses;
	if (replaced) ++epoch;
	return qtrue;
}
void G_ExplodeMissile(gentity_t *e) {}
gentity_t *G_TryCreateMissile(vec3_t p,const vec3_t d,float speed,int life,gentity_t *e,qboolean alt) {
	gentity_t *shot=g_entities+SHOT+numShots++;
	VectorCopy(p,shot->s.origin);
	VectorScale(d,speed,shot->s.pos.trDelta);
	return shot;
}
void SP_misc_model_breakable(gentity_t *e) {
	e->r.contents=(e->spawnflags&1)?CONTENTS_SOLID:(e->health?CONTENTS_SHOTCLIP:0);
	if (e->spawnflags&128) e->r.svFlags|=SVF_PLAYER_USABLE;
}
void SP_func_door(gentity_t *e) {e->s.eType=ET_MOVER;}
void SP_func_static(gentity_t *e) {e->s.eType=ET_MOVER;}
void SP_func_usable(gentity_t *e) {e->s.eType=ET_MOVER;}
void SP_func_breakable(gentity_t *e) {e->s.eType=ET_MOVER;}
void SP_trigger_push(gentity_t *e) {if (e->spawnflags&4) e->speed=1000;}
void SP_trigger_hurt(gentity_t *e) {e->r.linked=!(e->spawnflags&1);}
void SP_trigger_multiple(gentity_t *e) {}
void SP_trigger_once(gentity_t *e) {}
void hurt_use(gentity_t *e,gentity_t *o,gentity_t *p) {e->r.linked=!e->r.linked;}
#include "game/g_jar_campaign_puzzles.inc"

vmCvar_t g_npcspskill;
ammoData_t ammoData[AMMO_MAX];
static void JAR_CampaignModel(gentity_t *e, const char *model) {
	e->s.modelindex = G_ModelIndex(model);
	G_SetOrigin(e, e->s.origin);
}
#include "game/g_jar_campaign_converters.inc"

static gentity_t *reset(char *name, int spawnflags) {
	TIMER_Clear();
	nameCount=0;
	for(int i=0;i<MAX_CLIENTS;++i) records[i]=i;
	memset(g_entities,0,sizeof(gentity_t)*(SHOT+8));
	memset(actors,0,sizeof(actors));
	level.maxclients=MAX_CLIENTS;
	level.time=1000;
	level.spawning=1;
	level.mBSPInstanceDepth=0;
	for(int i=0;i<=MAX_CLIENTS;i++) {
		gentity_t *p=g_entities+i;
		p->s.number=i;p->inuse=1;p->health=100;p->client=actors+i;p->takedamage=1;
		p->client->ps.viewheight=20;
		p->client->ps.groundEntityNum=ENTITYNUM_WORLD;
		if(i==MAX_CLIENTS)p->NPC=&npc;
	}
	campaign=visible=1;
	valueCount=scene=damage=flags=mod=numShots=effects=uses=sounds=activator=0;
	targetEvents=hitEvents=models=splashes=reenter=replaced=0;
	hit=ENTITYNUM_NONE;
	object=g_entities+DEVICE;
	object->s.number=DEVICE;
	object->inuse=1;
	object->classname=name;
	object->spawnflags=spawnflags;
	return object;
}

static void testConverters(void) {
	gentity_t *a = g_entities, *b = a + 1, *e;
	playerState_t *ps = &actors[0].ps;
	for (int skill = 0; skill <= 3; ++skill) {
		g_npcspskill.integer = skill;
		e = reset("misc_shield_floor_unit", 0);
		e->s.origin[2] = 5056;
		CHECK(JAR_SpawnConverter(e) && e->r.linked && !e->takedamage);
		CHECK(e->count == (skill == 0 ? 100 : skill == 1 ? 75 : 50));
		CHECK(e->r.contents == CONTENTS_SOLID && e->r.mins[2] == 0 && e->r.maxs[2] == 32);
		CHECK(e->r.currentOrigin[2] == 5056 && (e->r.svFlags & SVF_PLAYER_USABLE));
	}
	e = reset("misc_shield_floor_unit", 0);
	kv("count", "9");
	CHECK(JAR_SpawnConverter(e) && e->count == 9);
	e->use(e, a, NULL);
	e->use(e, a, a + MAX_CLIENTS);
	b->client->sess.sessionTeam = TEAM_SPECTATOR;
	e->use(e, a, b);
	CHECK(e->count == 9 && !e->s.loopSound);
	b->client->sess.sessionTeam = TEAM_FREE;
	e->use(e, a, b);
	e->use(e, a, a);
	CHECK(e->count == 5 && actors[1].ps.stats[STAT_ARMOR] == 4 && !ps->stats[STAT_ARMOR]);
	CHECK(e->think && e->s.loopSound && e->nextthink == level.time + 500);
	level.time = e->nextthink;
	e->think(e);
	CHECK(!e->think && !e->s.loopSound && e->count == 5);
	ps->stats[STAT_ARMOR] = 100;
	e->use(e, a, a);
	CHECK(e->count == 5);
	ps->stats[STAT_ARMOR] = 98;
	e->use(e, a, a);
	CHECK(e->count == 3 && ps->stats[STAT_ARMOR] == 100 && !e->s.loopSound && sounds == 1);
	level.time += 1000;
	e->use(e, b, b);
	CHECK(e->count == 0 && actors[1].ps.stats[STAT_ARMOR] == 7 && e->s.frame == 1 && sounds == 2);
	level.time += 60000;
	e->use(e, b, b);
	CHECK(e->count == 0 && sounds == 2 && !e->think);

	e = reset("misc_ammo_floor_unit", 0);
	kv("count", "5");
	CHECK(JAR_SpawnConverter(e) && e->count == 5);
	ammoData[AMMO_BLASTER].max = ammoData[AMMO_POWERCELL].max = ammoData[AMMO_METAL_BOLTS].max = 300;
	ps->ammo[AMMO_BLASTER] = 298;
	ps->ammo[AMMO_METAL_BOLTS] = 301;
	e->use(e, a, a);
	CHECK(e->count == 1 && ps->ammo[AMMO_BLASTER] == 300 && ps->ammo[AMMO_POWERCELL] == 4);
	CHECK(ps->ammo[AMMO_METAL_BOLTS] == 301 && !ps->ammo[AMMO_ROCKETS] && !ps->ammo[AMMO_THERMAL]);
	level.time += 100;
	ps->ammo[AMMO_POWERCELL] = 300;
	e->use(e, a, a);
	CHECK(e->count == 1);
	e->use(e, a, b);
	CHECK(!e->count && e->s.frame == 1 && !e->s.loopSound && !e->think);
	CHECK(actors[1].ps.ammo[AMMO_METAL_BOLTS] == 1 && actors[1].ps.ammo[AMMO_BLASTER] == 1);
	e = reset("misc_ammo_floor_unit", 0);
	e->targetname = "scripted";
	CHECK(!JAR_SpawnConverter(e));
	e = reset("misc_model_ammo_power_converter", 0);
	CHECK(!JAR_SpawnConverter(e));
}

static void testModels(void) {
	gentity_t *p=g_entities;
	gentity_t *e=reset("misc_model_breakable",193);
	e->model="models/map_objects/imperial/switch.md3";
	e->behaviorSet[BSET_USE]="common/switch_once";
	e->target="bomb_runner";
	kv("forcevisible","1");
	kv("mins","-10 -12 -14");
	kv("maxs","12 14 17");
	kv("modelscale_vec","1 2 3");
	CHECK(JAR_CampaignPuzzleSpawn(e));
	CHECK(e->use && e->r.linked && (e->r.svFlags&SVF_PLAYER_USABLE) && (e->r.svFlags&SVF_BROADCAST));
	CHECK(e->s.userInt1 && e->s.userInt2 && e->s.origin2[2]==3 && e->s.origin[2]==28);
	CHECK(e->r.mins[0]==-10 && e->r.mins[1]==-24 && e->r.maxs[2]==51);
	e->use(e,p,p);
	CHECK(uses==1 && !effects && !targetEvents && e->use && e->r.contents);
	e=reset("misc_model_breakable",192);
	e->behaviorSet[BSET_USE]="common/switch_once";
	CHECK(JAR_CampaignPuzzleSpawn(e));
	CHECK(e->r.contents==CONTENTS_ITEM);
	e=reset("misc_model_breakable",4160);
	CHECK(JAR_CampaignPuzzleSpawn(e));
	CHECK(!e->count && (e->s.eFlags&EF_NODRAW));
	e->use(e,p,p);
	CHECK(e->count && !(e->s.eFlags&EF_NODRAW));
	e=reset("misc_model_breakable",5);
	e->model="models/map_objects/factory/emod_big.md3";
	e->health=70;
	e->target="runner";
	e->paintarget="hit";
	kv("splashDamage","777");
	kv("splashRadius","567");
	CHECK(JAR_CampaignPuzzleSpawn(e) && e->takedamage && e->pain);
	e->pain(e,p,10);
	CHECK(hitEvents==1 && e->s.modelindex2==42);
	reenter=1;
	e->die(e,p,p,70,MOD_UNKNOWN);
	CHECK(!e->takedamage && !e->use && !e->die && e->r.contents && e->s.modelindex==42);
	CHECK(targetEvents==1 && effects==1 && splashes==1);
	JAR_MapDie(e,p,p,70,MOD_UNKNOWN);
	CHECK(targetEvents==1 && effects==1 && splashes==1);
	e=reset("misc_model_breakable",9);
	e->target="count_tiesdead";
	e->model="models/map_objects/ships/tie_fighter.md3";
	e->health=50;
	kv("splashDamage","100");
	CHECK(JAR_CampaignPuzzleSpawn(e));
	e->use(e,p,p);
	CHECK(numShots==2 && g_entities[SHOT].damage==30 && !targetEvents);
	CHECK(g_entities[SHOT].s.origin[1] == -g_entities[SHOT+1].s.origin[1]);
	e->die(e,p,p,50,MOD_UNKNOWN);
	CHECK(targetEvents==1 && !e->r.contents && (e->s.eFlags&EF_NODRAW));
	e=reset("misc_model_breakable",9);
	e->model="models/map_objects/ships/tie_bomber.md3";
	e->health=150;
	kv("splashDamage","200");
	CHECK(JAR_CampaignPuzzleSpawn(e) && e->think && e->r.maxs[2]==80);
	CHECK(e->flags&FL_DMG_BY_HEAVY_WEAP_ONLY);
	e->think(e);
	CHECK(!numShots);
	level.time+=1001;
	scene=1;
	e->think(e);
	CHECK(!numShots);
	scene=0;
	e->think(e);
	CHECK(numShots==1 && g_entities[SHOT].s.pos.trType==TR_GRAVITY && g_entities[SHOT].splashRadius);
	e->think(e);
	CHECK(numShots==1);
	level.time+=1001;
	e->think(e);
	CHECK(numShots==2);
	e=reset("misc_model_breakable",1);
	e->target="some_counter";
	CHECK(JAR_CampaignPuzzleSpawn(e));
	replaced=1;
	e->use(e,p,p);
	CHECK(!targetEvents && !effects);
}

static void testForce(void) {
	gentity_t *p=g_entities;
	gentity_t *e=reset("func_static",33);
	CHECK(JAR_CampaignPuzzleSpawn(e) && JAR_CampaignSolitary(e));
	hit=DEVICE;
	CHECK(JAR_CampaignForceAim(p,0,1024)==e);
	CHECK(!JAR_CampaignForceAim(p,1,1024));
	e->flags|=FL_INACTIVE;
	CHECK(!JAR_CampaignForceAim(p,0,1024));
	e->flags=0;
	hit=ENTITYNUM_WORLD;
	CHECK(!JAR_CampaignForceAim(p,0,1024));
	hit=DEVICE;
	campaign=0;
	CHECK(!JAR_CampaignSolitary(e) && !JAR_CampaignForceAim(p,0,1024));
	e=reset("trigger_visible",2);
	kv("fov","25");
	VectorSet(e->s.origin,400,0,20);
	CHECK(JAR_CampaignPuzzleSpawn(e) && e->think);
	e->think(e);
	CHECK(!targetEvents);
	actors[1].ps.fd.forcePowersActive=1<<FP_SEE;
	actors[1].ps.viewangles[YAW]=90;
	e->think(e);
	CHECK(!targetEvents);
	actors[1].ps.viewangles[YAW]=0;
	hit=ENTITYNUM_WORLD;
	e->think(e);
	CHECK(!targetEvents);
	hit=ENTITYNUM_NONE;
	visible=0;
	e->think(e);
	CHECK(!targetEvents);
	visible=1;
	e->think(e);
	CHECK(activator==1 && targetEvents==1 && !e->think && !e->r.linked);
	e=reset("trigger_visible",129);
	hit=ENTITYNUM_WORLD;
	VectorSet(e->s.origin,100,0,20);
	CHECK(JAR_CampaignPuzzleSpawn(e));
	e->think(e);
	CHECK(!targetEvents);
	e->flags&=~FL_INACTIVE;
	e->think(e);
	CHECK(targetEvents==1);
}

static void testVolumes(void) {
	gentity_t *e=reset("trigger_push",49);
	e->speed=224;
	e->wait=0.1f;
	VectorSet(e->s.origin2,-5760,408,1616);
	CHECK(JAR_CampaignPuzzleSpawn(e) && e->touch && (e->r.svFlags&SVF_NOCLIENT));
	for(int n=0;n<MAX_CLIENTS;++n) {
		gentity_t *p=g_entities+n;
		VectorSet(p->client->ps.origin,-5700,408+5*n,1616);
		p->client->ps.groundEntityNum=ENTITYNUM_NONE;
		e->touch(e,p,NULL);
		CHECK(!VectorLengthSquared(p->client->ps.velocity));
		p->client->ps.groundEntityNum=ENTITYNUM_WORLD;
		e->touch(e,p,NULL);
		CHECK(fabsf(VectorLength(p->client->ps.velocity)-224)<0.001f);
		VectorClear(p->client->ps.velocity);
		e->touch(e,p,NULL);
		CHECK(!VectorLengthSquared(p->client->ps.velocity));
	}
	e->touch(e,g_entities+MAX_CLIENTS,NULL);
	CHECK(!VectorLengthSquared(actors[MAX_CLIENTS].ps.velocity));
	e=reset("trigger_push",2104);
	e->speed=184;
	VectorSet(e->s.origin2,-3808,4272,1544);
	CHECK(JAR_CampaignPuzzleSpawn(e));
	e->touch(e,g_entities,NULL);
	CHECK(!VectorLengthSquared(actors[0].ps.velocity));
	e->touch(e,g_entities+MAX_CLIENTS,NULL);
	CHECK(fabsf(VectorLength(actors[MAX_CLIENTS].ps.velocity)-184)<0.001f);
	for(int i=1;i<=10;++i) {
		e=reset("trigger_push",20);
		e->speed=(float)i;
		VectorSet(e->s.origin2,512,1728,-344);
		CHECK(JAR_CampaignPuzzleSpawn(e));
		e->touch(e,g_entities,NULL);
		CHECK(fabsf(VectorLength(actors[0].ps.velocity)-i)<0.001f);
	}
	e=reset("trigger_hurt",65);
	e->targetname="electric";
	e->damage=21;
	kv("delay",".5");
	CHECK(JAR_CampaignPuzzleSpawn(e) && e->delay==500 && e->use && !e->r.linked);
	e->use(e,NULL,NULL);
	CHECK(e->r.linked);
	for(int step=0;step<=5;step++) {
		for(int i=0;i<MAX_CLIENTS;++i) {
			int before=damage;
			e->touch(e,g_entities+i,NULL);
			e->touch(e,g_entities+i,NULL);
			CHECK(damage-before==step*21/5);
			if(step) CHECK(actors[i].ps.electrifyTime==level.time+1000);
		}
		level.time+=100;
	}
	int before=damage;
	level.time+=300;
	e->touch(e,g_entities,NULL);
	CHECK(damage==before);
	e=reset("trigger_hurt",42);
	e->damage=5000;
	CHECK(JAR_CampaignPuzzleSpawn(e));
	e->touch(e,g_entities+MAX_CLIENTS,NULL);
	CHECK(!damage);
	e->touch(e,g_entities,NULL);
	CHECK(damage==5000 && mod==MOD_FALLING && (flags&DAMAGE_NO_PROTECTION) && (flags&DAMAGE_NO_ARMOR));
}

static void testWiring(void) {
	gentity_t *e=reset("func_usable",16);
	e->health=120000;
	e->paintarget="target1Runner";
	e->model2="models/map_objects/danger/ship_item01.md3";
	kv("modelangles","0 180 0");
	CHECK(JAR_CampaignPuzzleSpawn(e));
	CHECK(e->s.userInt3 && e->s.angles2[YAW]==180);
	CHECK(e->genericValue4==1 && e->pain);
	e->pain(e,g_entities,5);
	CHECK(hitEvents==1 && !uses);
	e=reset("func_breakable",16);
	kv("delay",".67");
	CHECK(JAR_CampaignPuzzleSpawn(e) && JAR_CampaignBlastDelay(e)==670);
	campaign=0;
	CHECK(!JAR_CampaignBlastDelay(e));
	e=reset("trigger_once",1);
	kv("delay","1.1");
	CHECK(JAR_CampaignPuzzleSpawn(e) && e->delay==1100);
	for(int i=0;i<1000;i++) {
		e=reset("trigger_multiple",1);
		char text[32];
		sprintf(text,"0.%03d",i);
		kv("delay",text);
		CHECK(JAR_CampaignPuzzleSpawn(e) && e->delay==i);
	}
	// Only Zonju's limited-pilot triggers consume this key. Its opening
	// route allows two riders, later canyons allow three.
	for (int limit=2;limit<=3;++limit) {
		e=reset("trigger_multiple",33);
		memcpy(level.mapname,"maps/t2_trip.bsp",sizeof("maps/t2_trip.bsp"));
		kv("max_pilots",limit==2?"2":"3");
		CHECK(JAR_CampaignPuzzleSpawn(e) && e->genericValue15==limit);
	}
	e=reset("trigger_multiple",1);
	kv("max_pilots","3");
	CHECK(JAR_CampaignPuzzleSpawn(e) && !e->genericValue15);
	level.mapname[0]=0;
	e=reset("trigger_multiple",33);
	kv("max_pilots","3");
	CHECK(JAR_CampaignPuzzleSpawn(e) && !e->genericValue15);
	e=reset("trigger_visible",0);
	campaign=0;
	CHECK(!JAR_CampaignPuzzleSpawn(e));
	campaign=1;
	level.spawning=0;
	CHECK(!JAR_CampaignPuzzleSpawn(e));
	level.spawning=1;
	level.mBSPInstanceDepth=1;
	CHECK(!JAR_CampaignPuzzleSpawn(e));
	e=reset("target_location",0);
	CHECK(!JAR_CampaignPuzzleSpawn(e));
}

#include "mp_campaign_ramps.inc"
#include "mp_campaign_landings.inc"

int main(void) {
	imports.LinkEntity=link_ent;
	imports.UnlinkEntity=unlink_ent;
	imports.Trace=trace;
	imports.InPVS=pvs;
	testConverters();
	testModels();
	testForce();
	testVolumes();
	testRamps();
	testWiring();
	testLandings();
	printf("Campaign puzzle checks passed (%u)\n",checks);
	return 0;
}
