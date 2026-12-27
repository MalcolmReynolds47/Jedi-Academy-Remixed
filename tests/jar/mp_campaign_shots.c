// SPDX-License-Identifier: GPL-2.0-only
// Production server shot selection with two synthetic campaign seats.
#include "game/g_local.h"
#include "game/g_jar_campaign.h"
#include <assert.h>

level_locals_t level;
static gameImport_t imports;
gameImport_t *trap = &imports;
gitem_t bg_itemlist[WP_NUM_WEAPONS];
int bg_numItems = WP_NUM_WEAPONS;
gentity_t g_entities[MAX_GENTITIES];
static gentity_t *const players = g_entities;
static gclient_t clients[2];
static jarCampaignRandom_t settings;
static unsigned registered, disabled;
static uint32_t sequence;
static const char *mission;
static qboolean campaign, waiting, restoring, scene, controlled, full;

const jarCampaignRandom_t *JAR_CampaignRandom(void) { return campaign ? &settings : NULL; }
const char *JAR_CampaignMapName(void) { return mission; }
int JAR_CampaignRecord(const gentity_t *player)
{
	if (!campaign || !player || !player->inuse || player->s.number < 0 ||
		player->s.number >= level.maxclients || player != &players[player->s.number] ||
		!player->client || player->client->pers.connected != CON_CONNECTED)
		return -1;
	return player->s.number;
}
qboolean JAR_CampaignProtectAllySplash(const gentity_t *target, int mod)
{
	return campaign && target == &g_entities[MAX_CLIENTS+1] && mod == MOD_ROCKET_SPLASH;
}
uint32_t JAR_CampaignNextShot(void) { assert(settings.mode); return sequence++; }
qboolean JAR_CampaignWaiting(void) { return waiting; }
qboolean JAR_CampaignRestoring(void) { return restoring; }
qboolean JAR_SceneActive(void) { return scene; }
qboolean JAR_MP_ActorControlled(const gentity_t *ent) { return controlled; }
qboolean JAR_LoadoutManaged(int slot) { return slot == 0 || slot == 1; }
qboolean G_HasFreeEntitySlots(int needed)
{
	assert(needed >= JAR_MP_ENTITY_RESERVE + 5);
	return full ? qfalse : qtrue;
}
qboolean JAR_MP_WeaponAllowed(gitem_t *item)
{
	assert(item->giTag > 0 && item->giTag < WP_NUM_WEAPONS);
	return (disabled & (1u << item->giTag)) ? qfalse : qtrue;
}
void RegisterItem(gitem_t *item)
{
	assert(JAR_MP_WeaponAllowed(item) && !(registered & (1u << item->giTag)));
	registered |= 1u << item->giTag;
}
static int CvarInt(const char *name) { assert(!strcmp(name, "developer")); return 0; }

#include "game/g_jar_campaign_shots.inc"

static void Prepare(const char *name, int flags, int seed, int mode)
{
	mission = name;
	settings.flags = flags;
	settings.seed = seed;
	settings.mode = mode;
	registered = 0;
	JAR_CampaignPrepareShots();
}

static const jarCampaignShot_t *Fire(int seat, int weapon, qboolean alternate)
{
	gentity_t *ent = &players[seat];
	ent->s.weapon = ent->client->ps.weapon = weapon;
	const playerState_t before = ent->client->ps;
	const jarCampaignShot_t *shot = CampaignShot(ent, alternate);
	assert(!memcmp(&before, &ent->client->ps, sizeof(before)) && ent->s.weapon == weapon);
	if (shot) {
		assert(registered & (1u << shot->weapon));
		assert(!(disabled & (1u << shot->weapon)));
	}
	return shot;
}

static void Expect(int seat, int weapon, qboolean alt, const char *name)
{
	const jarCampaignShot_t *shot = Fire(seat, weapon, alt);
	assert(shot && !strcmp(shot->name, name));
}

static void ProtectedShots(void)
{
	static const char *const maps[] = {
		"academy1", "academy6", "yavin1", "yavin1b", "yavin2", "t1_inter", "t2_dpred", "mp/ffa3"
	};
	for (int i = 0; i < ARRAY_LEN(maps); ++i) {
		Prepare(maps[i], JAR_CR_SHOTS, 73, 1);
		assert(!registered && !Fire(0, WP_BLASTER, qfalse));
	}
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 1);
	assert(campaignFire.count == 20);
	for (int w = 0; w < WP_NUM_WEAPONS; ++w) {
		if (w == WP_BRYAR_PISTOL || w == WP_BRYAR_OLD || w == WP_BLASTER ||
			w == WP_DISRUPTOR || w == WP_BOWCASTER) continue;
		if (w != WP_REPEATER && w != WP_DEMP2 && w != WP_FLECHETTE)
			assert(!Fire(0, w, qfalse));
		assert(!Fire(0, w, qtrue));
	}
	assert(!Fire(0, WP_DISRUPTOR, qtrue)); // no scope
	assert(!Fire(0, -1, qfalse) && !Fire(0, WP_NUM_WEAPONS, qfalse));

	gentity_t *p = &players[0];
	p->s.weapon = p->client->ps.weapon = WP_BLASTER;
#define EXCLUDE(field, value, reset) do { field = value; assert(!CampaignShot(p, qfalse)); field = reset; } while (0)
	EXCLUDE(p->s.number, 2, 0);
	EXCLUDE(p->s.eType, ET_NPC, ET_PLAYER);
	EXCLUDE(p->s.weapon, WP_MELEE, WP_BLASTER);
	EXCLUDE(p->r.svFlags, SVF_BOT, 0);
	EXCLUDE(p->health, 0, 100);
	EXCLUDE(p->client->pers.connected, CON_CONNECTING, CON_CONNECTED);
	EXCLUDE(p->client->sess.sessionTeam, TEAM_SPECTATOR, TEAM_FREE);
	EXCLUDE(p->client->ps.duelInProgress, qtrue, qfalse);
	EXCLUDE(p->client->ps.pm_type, PM_DEAD, PM_NORMAL);
	EXCLUDE(p->client->ps.m_iVehicleNum, 19, 0);
	EXCLUDE(p->client->ps.emplacedIndex, 30, 0);
	EXCLUDE(p->client->ewebIndex, 30, 0);
	EXCLUDE(p->client->ps.eFlags2, EF2_HELD_BY_MONSTER, 0);
	EXCLUDE(scene, qtrue, qfalse);
	EXCLUDE(controlled, qtrue, qfalse);
	EXCLUDE(waiting, qtrue, qfalse);
	EXCLUDE(restoring, qtrue, qfalse);
	EXCLUDE(full, qtrue, qfalse);
	EXCLUDE(campaign, qfalse, qtrue);
#undef EXCLUDE
	assert(sequence == 0);
}

static void FixedShots(void)
{
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 0);
	Expect(0, WP_BLASTER, qfalse, "disruptor-charged-beam-3");
	Expect(1, WP_BLASTER, qtrue, "bowcaster-bounce");
	Expect(1, WP_BRYAR_PISTOL, qfalse, "bowcaster-volley-3");
	Expect(0, WP_BRYAR_OLD, qtrue, "flechette-scatter");
	clients[1].ps.zoomMode = 1;
	Expect(1, WP_DISRUPTOR, qtrue, "bowcaster-volley-5");
	clients[1].ps.zoomMode = 0;
	for (unsigned i = 0; i < campaignFire.count / 2; ++i) {
		unsigned j = campaignFire.count - i - 1;
		const jarCampaignShot_t *tmp = campaignFire.pool[i];
		campaignFire.pool[i] = campaignFire.pool[j];
		campaignFire.pool[j] = tmp;
	}
	clients[1].ps.weaponChargeTime += 888;
	Expect(1, WP_BLASTER, qfalse, "disruptor-charged-beam-3");
	Prepare("hoth3", JAR_CR_SHOTS, 73, 0);
	Expect(1, WP_BLASTER, qfalse, "disruptor-charged-beam-3");
	Prepare("hoth3", JAR_CR_SHOTS, 74, 0);
	Expect(0, WP_BLASTER, qfalse, "repeater-bolt");
	Prepare("t3_bounty", JAR_CR_SHOTS, 2147483647, 0);
	Expect(0, WP_BLASTER, qfalse, "blaster-pistol-charged-5");
	assert(sequence == 0);
}

static void RerollShots(void)
{
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 1);
	Expect(1, WP_BLASTER, qfalse, "bowcaster-volley-3");
	Expect(0, WP_BRYAR_PISTOL, qtrue, "blaster-primary");
	assert(!Fire(1, WP_DET_PACK, qtrue));
	Expect(1, WP_BLASTER, qtrue, "blaster-pistol-charged-3");
	const uint32_t bookmark = sequence;
	const jarCampaignShot_t *expected = Fire(0, WP_DEMP2, qfalse);
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 1);
	sequence = bookmark;
	assert(expected && expected == Fire(1, WP_REPEATER, qfalse));
	sequence = UINT32_MAX;
	Expect(1, WP_BLASTER, qfalse, "blaster-pistol-charged-4");
	assert(!sequence);

	for (int seed = 0; seed < 64; ++seed) {
		disabled = (seed & 1 ? 1u << WP_DISRUPTOR : 0) |
			(seed & 2 ? 1u << WP_BOWCASTER : 0) | (seed & 4 ? 1u << WP_BRYAR_PISTOL : 0);
		Prepare("t3_byss", JAR_CR_SHOTS, seed, 1);
		assert(campaignFire.count && !(registered & disabled));
		unsigned seen = 0;
		for (unsigned n = 0; n < campaignFire.count; ++n) {
			const jarCampaignShot_t *shot = Fire(n % 2, WP_BLASTER, qfalse);
			assert(shot);
			const unsigned bit = 1u << (shot - campaignShots);
			assert(!(seen & bit));
			seen |= bit;
		}
	}
	const uint32_t held = sequence;
	assert(!Fire(0, WP_DISRUPTOR, qfalse));
	disabled = ~0u;
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 1);
	assert(!registered && !Fire(1, WP_BLASTER, qfalse) && sequence == held);
	disabled = 0;
}

static void DepartedShots(void)
{
	gentity_t *shot = &g_entities[MAX_CLIENTS], *npc = shot + 1;
	shot->inuse = qtrue;
	for (int seat = 0; seat < 2; ++seat) {
		gentity_t *owner = &players[seat], *target = &players[1-seat];
		shot->parent = owner;
		shot->r.ownerNum = seat;
		shot->s.eType = ET_MISSILE;
		shot->s.weapon = WP_BLASTER;
		shot->methodOfDeath = MOD_BLASTER;
		// A connected pair still uses the normal campaign protection.
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_BLASTER, qfalse));
		owner->inuse = qfalse;
		owner->client->pers.connected = CON_DISCONNECTED;
		assert(JAR_CampaignDepartedShot(target, owner, shot, MOD_BLASTER, qfalse));
		assert(!JAR_CampaignDepartedShot(target, owner, NULL, MOD_BLASTER, qfalse));
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_TELEFRAG, qfalse));
		assert(!JAR_CampaignDepartedShot(owner, owner, shot, MOD_BLASTER, qfalse));
		assert(!JAR_CampaignDepartedShot(npc, owner, shot, MOD_BLASTER, qfalse));
		shot->jarShooterSource = 1;
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_BLASTER, qfalse));
		shot->jarShooterSource = 0;
		owner->r.svFlags = SVF_BOT;
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_BLASTER, qfalse));
		owner->r.svFlags = 0;

		owner->inuse = qtrue;
		owner->client->pers.connected = CON_CONNECTING;
		shot->s.weapon = WP_REPEATER;
		shot->methodOfDeath = MOD_REPEATER;
		shot->r.ownerNum = MAX_CLIENTS+1;
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_REPEATER, qfalse));
		shot->r.ownerNum = seat;
		shot->parent = npc;
		assert(JAR_CampaignDepartedShot(target, owner, shot, MOD_REPEATER, qfalse));

		shot->s.weapon = WP_ROCKET_LAUNCHER;
		shot->splashMethodOfDeath = MOD_ROCKET_SPLASH;
		shot->s.eType = ET_GENERAL;
		shot->freeAfterEvent = qtrue;
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		assert(!JAR_CampaignDepartedShot(npc, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		shot->parent = owner;
		assert(JAR_CampaignDepartedShot(target, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		assert(JAR_CampaignDepartedShot(npc, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		owner->client->ps.m_iVehicleNum = 77;
		assert(!JAR_CampaignDepartedShot(npc, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		owner->client->ps.m_iVehicleNum = 0;
		campaign = qfalse;
		assert(!JAR_CampaignDepartedShot(npc, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		campaign = qtrue;
		shot->freeAfterEvent = qfalse;
		assert(!JAR_CampaignDepartedShot(target, owner, shot, MOD_ROCKET_SPLASH, qtrue));
		owner->client->pers.connected = CON_CONNECTED;
	}
}

int main(void)
{
	imports.Cvar_VariableIntegerValue = CvarInt;
	for (int w = 1; w < WP_NUM_WEAPONS; ++w) {
		bg_itemlist[w].classname = "test";
		bg_itemlist[w].world_model[0] = "model";
		bg_itemlist[w].giType = IT_WEAPON;
		bg_itemlist[w].giTag = w;
	}
	level.maxclients = 2;
	for (int i = 0; i < level.maxclients; ++i) {
		players[i].s.number = i;
		players[i].s.eType = ET_PLAYER;
		players[i].inuse = qtrue;
		players[i].health = 100;
		players[i].client = &clients[i];
		clients[i].pers.connected = CON_CONNECTED;
		clients[i].ps.weaponTime = 198;
		clients[i].ps.weaponChargeTime = 1124;
		clients[i].ps.ammo[AMMO_BLASTER] = 94;
		clients[i].ps.rocketLockIndex = 45;
	}
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 1);
	assert(!registered && !Fire(0, WP_BLASTER, qtrue));
	campaign = qtrue;
	Prepare("t1_fatal", JAR_CR_DEFAULT, 73, 1);
	assert(!registered && !Fire(0, WP_BLASTER, qfalse));
	DepartedShots();
	ProtectedShots();
	FixedShots();
	RerollShots();
	Prepare("t1_fatal", JAR_CR_SHOTS, 73, 0);
	campaign = qfalse;
	Prepare("mp/ffa3", 0, 0, 0);
	assert(!registered && !Fire(0, WP_BLASTER, qfalse));
	return 0;
}
