// SPDX-License-Identifier: GPL-2.0-only
#include "game/g_local.h"
#include "game/g_jar_campaign.h"
#include "game/g_jar_campaign_world.h"
#include <assert.h>

level_locals_t level;
static gameImport_t api;
gameImport_t *trap = &api;
static jarCampaignRandom_t settings;
static int ordinal, blocked;
static unsigned registered;
static const char *map;
static gentity_t placement;
vmCvar_t g_weaponRespawn;
weaponData_t weaponData[WP_NUM_WEAPONS];
ammoData_t ammoData[AMMO_MAX];

qboolean BG_CanItemBeGrabbed(int gametype,const entityState_t *item,const playerState_t *ps)
{
	// The second check may bypass weapon-stay but must honor the native result.
	assert(gametype == GT_FFA && (item->eFlags & EF_DROPPEDWEAPON));
	return ps->duelInProgress || ps->trueJedi ? qfalse : qtrue;
}

const jarCampaignRandom_t *JAR_CampaignRandom(void) { return settings.flags ? &settings : NULL; }
const char *JAR_CampaignMapName(void) { return map; }
int JAR_CW_MapOrdinal(const gentity_t *ent) { return ordinal; }
static int Cvar(const char *name) { assert(!strcmp(name,"developer")); return 0; }

#include "game/g_jar_campaign_pickups.inc"
static gitem_t definitions[ARRAY_LEN(jarPickups)];
gitem_t *BG_FindItem(const char *name)
{
	for (int i=0; i<ARRAY_LEN(definitions); ++i)
		if (definitions[i].classname && !strcmp(name,definitions[i].classname)) return &definitions[i];
	return NULL;
}
int G_ItemDisabled(gitem_t *item) { return blocked == item-definitions; }
qboolean JAR_MP_WeaponAllowed(gitem_t *item) { return G_ItemDisabled(item) ? qfalse : qtrue; }
void RegisterItem(gitem_t *item)
{
	assert(item->giType == IT_WEAPON && JAR_MP_WeaponAllowed(item));
	registered |= 1u<<item->giTag;
}
static void Prepare(const char *name, int flags, int seed, int mode)
{
	map = name;
	settings.flags = flags;
	settings.seed = seed;
	settings.mode = mode;
	registered = 0;
	JAR_PU_Prepare();
}
static char *Spawn(char *name, int n, const char *extra, char *value, int flags)
{
	gentity_t ent = {0};
	ordinal = n;
	ent.classname = name;
	ent.spawnflags = flags;
	level.numSpawnVars = extra ? 3 : 2;
	level.spawnVars[0][0] = "classname";
	level.spawnVars[0][1] = name;
	level.spawnVars[1][0] = "origin";
	level.spawnVars[1][1] = "80 -80 42";
	level.spawnVars[2][0] = (char *)extra;
	level.spawnVars[2][1] = value;
	JAR_PU_Spawn(&ent);
	placement = ent;
	return ent.classname;
}
static const char *Pick(char *name, int n) { return Spawn(name,n,NULL,NULL,0); }
static unsigned Bits(unsigned n)
{
	unsigned count = 0;
	for (; n; n &= n-1) ++count;
	return count;
}
static void Refills(void)
{
	gclient_t client = {0};
	gentity_t player = {0};
	player.client = &client;
	player.s.eType = ET_PLAYER;
	const int gun = WP_BRYAR_PISTOL;
	client.ps.stats[STAT_WEAPONS] = 1u<<gun;
	weaponData[gun].ammoIndex = AMMO_BLASTER;
	ammoData[AMMO_BLASTER].max = 300;
	g_weaponRespawn.integer = 5;
	level.gametype = GT_FFA;
	level.maxclients = 2;
	char *shield = "item_shield_lrg_instant";

	// Actual placement on the train. Even a fresh party already has a pistol.
	Prepare("t1_rail",JAR_CR_DEFAULT|JAR_CR_WIDE,73,1);
	assert(!strcmp(Pick(shield,40),"weapon_blaster_pistol") && placement.jarRefillWeapon == gun);
	placement.item = BG_FindItem(placement.classname);
	assert(JAR_CampaignCanRefillWeapon(&placement,&player));
	assert(!placement.s.eFlags && !client.ps.ammo[AMMO_BLASTER]);
	client.ps.ammo[AMMO_BLASTER] = 300;
	assert(!JAR_CampaignCanRefillWeapon(&placement,&player));
	client.ps.ammo[AMMO_BLASTER] = 299;
	assert(JAR_CampaignCanRefillWeapon(&placement,&player));
	client.ps.duelInProgress = qtrue;
	assert(!JAR_CampaignCanRefillWeapon(&placement,&player));
	client.ps.duelInProgress = qfalse;
	client.ps.stats[STAT_WEAPONS] = 0;
	assert(!JAR_CampaignCanRefillWeapon(&placement,&player));
	client.ps.stats[STAT_WEAPONS] = 1u<<gun;
	g_weaponRespawn.integer = 0;
	assert(!JAR_CampaignCanRefillWeapon(&placement,&player));
	g_weaponRespawn.integer = 5;
	Prepare("t1_rail",0,0,0);
	assert(!JAR_CampaignCanRefillWeapon(&placement,&player));
	assert(Pick(shield,40) == shield && !placement.jarRefillWeapon);

	Prepare("t1_rail",JAR_CR_DEFAULT|JAR_CR_WIDE,73,1);
	assert(!strcmp(Pick("item_shield_sm_instant",6),"weapon_thermal") && !placement.jarRefillWeapon);
	assert(Spawn(shield,40,"targetname","scripted",0) == shield && !placement.jarRefillWeapon);
	level.maxclients = 1;
	assert(!strcmp(Pick(shield,40),"weapon_blaster_pistol") && !placement.jarRefillWeapon);
}

int main(void)
{
	char *gun = "weapon_blaster", *health = "item_medpak_instant";
	const char *protectedKeys[] = {"target","script_targetname","model","spawnscript",
		"count","wait","random","targetname","team","classname","origin","angle_override"};
	api.Cvar_VariableIntegerValue = Cvar;
	blocked = -1;
	for (int i=0; i<ARRAY_LEN(definitions); ++i) {
		definitions[i].classname = (char *)jarPickups[i].name;
		definitions[i].giType = jarPickups[i].type;
		definitions[i].giTag = jarPickups[i].tag;
		definitions[i].quantity = 1;
		definitions[i].world_model[0] = "test";
	}
	// The starting preset can keep the source. Only shields can roll into
	// medpacks here. Changing the seed never removes an existing medpack.
	char *small = "item_shield_sm_instant", *large = "item_shield_lrg_instant";
	Prepare("t1_rail",JAR_CR_DEFAULT,1,0);
	assert(Pick(small,1) == small && Pick(large,2) == large && Pick(health,3) == health);
	Prepare("t1_rail",JAR_CR_SUPPLIES,7,0);
	assert(!strcmp(Pick(small,1),health) && !strcmp(Pick(large,2),health));
	assert(Pick(health,3) == health && Pick(gun,4) == gun);
	Prepare("hoth3",JAR_CR_DEFAULT,7,0);
	assert(!strcmp(Pick(small,41),health) && !strcmp(Pick(large,42),health));
	Prepare("hoth3",0,7,0);
	assert(Pick(small,41) == small && Pick(large,42) == large);
	// Preview a changed arsenal while the live map has no randomization.
	const jarCampaignRandom_t roll = {JAR_CR_DEFAULT,73,0};
	const unsigned guns73 = (1u<<WP_DEMP2)|(1u<<WP_ROCKET_LAUNCHER)|(1u<<WP_CONCUSSION);
	Prepare("t1_rail",0,0,0);
	assert(JAR_CampaignArsenalFor(JAR_CP_T1_RAIL,&roll) == guns73);
	assert(!registered && !JAR_CampaignArsenal(JAR_CP_T1_RAIL) && Pick(gun,22) == gun);
	for (int i=0; i<ARRAY_LEN(jarPickupItems); ++i) assert(!jarPickupItems[i]);
	Prepare("t1_rail",JAR_CR_DEFAULT,73,0);
	assert(Bits(registered) == 9);
	assert(JAR_CampaignArsenal(JAR_CP_T1_RAIL) == guns73);
	const jarCampaignRandom_t off = {0};
	assert(!JAR_CampaignArsenalFor(JAR_CP_T1_RAIL,&off));
	assert(!JAR_CampaignArsenalFor(JAR_CP_T2_DPRED,&roll));
	assert(JAR_CampaignArsenal(JAR_CP_T1_RAIL) == guns73);
	assert(!strcmp(Pick(gun,22),"weapon_concussion_rifle"));
	assert(Pick(gun,0) == gun && Pick(health,1) == health);
	assert(Spawn(gun,1,"spawnflags","256",256) == gun);
	for (int i=0; i<ARRAY_LEN(protectedKeys); ++i)
		assert(Spawn(gun,1,protectedKeys[i],"",0) == gun);
	for (int i=0; i<JAR_CP_COUNT; ++i) {
		Prepare(JAR_CP_MapName(i),JAR_CR_DEFAULT,73,0);
		if (i <= JAR_CP_ACADEMY6 || i >= JAR_CP_YAVIN1 || i == JAR_CP_T2_DPRED || i == JAR_CP_T1_INTER)
			assert(Pick(gun,23) == gun && !JAR_CampaignArsenal(i));
		else assert(!strcmp(Pick(gun,23),"weapon_concussion_rifle"));
	}
	Prepare("t3_rift",JAR_CR_DEFAULT,74,0);
	assert(JAR_CampaignArsenal(JAR_CP_T3_RIFT) ==
		((1u<<WP_DISRUPTOR)|(1u<<WP_BOWCASTER)|(1u<<WP_BLASTER)));
	Prepare("hoth2",JAR_CR_AMMO,73,0);
	assert(!registered && Pick(gun,1) == gun && !JAR_CampaignArsenal(JAR_CP_HOTH2));
	for (int mode=0; mode<2; ++mode) for (int seed=0; seed<2048; ++seed) {
		Prepare("t1_sour",JAR_CR_DEFAULT | JAR_CR_WIDE,seed,mode);
		const char *a = Pick(gun,17);
		assert(strcmp(a,gun) && !strcmp(a,Pick(gun,17)));
		assert(Pick(health,17) == health && !strcmp(Pick("item_security_key",17),"item_security_key"));
		assert(Spawn(gun,17,"spawnflags","-1",0) == gun);
		assert(Spawn(gun,17,"spawnflags","0a",0) == gun);
		assert(Spawn(gun,17,"spawnflags","1024",0) == gun);
		assert(!strcmp(Spawn(gun,17,"spawnflags","1024",1024),a));
		assert(Spawn(gun,17,"spawnflags","1",1) == gun);
		const unsigned guns = JAR_CampaignArsenal(JAR_CP_T1_SOUR);
		assert(Bits(guns) == 3 && !(guns & ~registered));
		assert(JAR_CampaignArsenalFor(JAR_CP_T1_SOUR,&settings) == guns);
		Prepare("hoth3",JAR_CR_DEFAULT | JAR_CR_WIDE,seed,mode);
		assert(guns == JAR_CampaignArsenal(JAR_CP_T1_SOUR));
		if (!mode) assert(!strcmp(a,Pick(gun,44)));
	}
	Refills();
	blocked = 5;
	const unsigned restricted = JAR_CampaignArsenalFor(JAR_CP_T1_RAIL,&roll);
	assert(!(restricted & (1u<<WP_CONCUSSION)));
	Prepare("t1_rail",JAR_CR_DEFAULT,73,0);
	assert(restricted == JAR_CampaignArsenal(JAR_CP_T1_RAIL));
	assert(strcmp(Pick(gun,22),"weapon_concussion_rifle") && !(registered & (1u<<WP_CONCUSSION)));
	blocked = 1;
	Prepare("t1_rail",JAR_CR_DEFAULT,73,0);
	assert(Pick(gun,22) == gun);
	blocked = -1;
	definitions[1].giTag = WP_SABER;
	Prepare("t1_rail",JAR_CR_DEFAULT,73,0);
	assert(Pick(gun,22) == gun && !(registered & (1u<<WP_SABER)));
	Prepare("t1_rail",0,0,0);
	assert(Pick(gun,22) == gun && !registered && !JAR_CampaignArsenal(JAR_CP_T1_RAIL));
	return 0;
}
