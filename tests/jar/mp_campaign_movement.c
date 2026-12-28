// SPDX-License-Identifier: GPL-2.0-only
// Exercise the server's production movement hook outside a live game.
#include "game/g_local.h"
#include "game/g_jar_campaign.h"
#include <assert.h>

level_locals_t level;
vmCvar_t g_gravity, g_speed;
static gameImport_t imports;
gameImport_t *trap = &imports;
static gentity_t players[2];
static gclient_t clients[2];
static struct { gentity_t *camera; } jarMonitors[MAX_CLIENTS];
static jarCampaignRandom_t rules;
static const char *name, *checksum;
static qboolean blocked, locked, restoring, waiting, controlled, unmanaged, sandbox;

const jarCampaignRandom_t *JAR_CampaignLiveRules(void) { return &rules; }
const char *JAR_CampaignMapName(void) { return name; }
qboolean JAR_CampaignWaiting(void) { return waiting; }
qboolean JAR_CampaignRestoring(void) { return restoring; }
qboolean JAR_SceneTravelLocked(void) { return locked; }
qboolean JAR_MP_ActorControlled(const gentity_t *ent) { return controlled; }
qboolean JAR_LoadoutManaged(int slot) { return !unmanaged; }
static qboolean JAR_CampaignPlayer(gentity_t *player) { return player && !blocked; }
static int Cvar(const char *key)
{
	if (!strcmp(key, "jar_sandbox")) return sandbox;
	assert(!strcmp(key, "developer"));
	return 0;
}
static void Read(const char *key, char *out, int size)
{
	assert(!strcmp(key, "sv_mapChecksum"));
	snprintf(out, size, "%s", checksum);
}

#include "game/g_jar_campaign_movement.inc"

static void Prepare(const char *map, const char *id, int flags, int seed, int mode)
{
	name = map;
	checksum = id;
	rules.flags = flags;
	rules.seed = seed;
	rules.mode = mode;
	JAR_CampaignPrepareMovement();
}

static void Check(int slot, int gravity, int speed)
{
	playerState_t *ps = &clients[slot].ps;
	ps->speed = ps->basespeed = 250;
	ps->gravity = 800;
	playerState_t expected = *ps;
	expected.speed = expected.basespeed = speed;
	expected.gravity = gravity;
	// A repeated pass on the same snapshot must not compound a roll.
	for (int i = 0; i < 2; ++i) {
		JAR_CampaignPlayerMovement(&players[slot]);
		assert(!memcmp(&expected, ps, sizeof(expected)));
	}
}

int main(void)
{
	const char *fatal = "1064867863", *sour = "-1948688952";
	const char *hoth = "1744995921";
	const char *byss = "-255305515", *bounty = "-993458320";
	imports.Cvar_VariableIntegerValue = Cvar;
	imports.Cvar_VariableStringBuffer = Read;
	level.gametype = GT_FFA;
	level.maxclients = 2;
	g_speed.value = 250;
	g_gravity.value = 800;
	for (int i=0; i<2; ++i) {
		players[i].s.number = clients[i].ps.clientNum = i;
		players[i].s.eType = ET_PLAYER;
		players[i].client = &clients[i];
		clients[i].bodyGrabIndex = ENTITYNUM_NONE;
		clients[i].ps.velocity[2] = 270;
		clients[i].ps.fd.forcePowersActive = 1 << FP_SPEED;
	}
	// SP live-cvars-v1 and the first live-cvars-reroll-v1 per map.
	Prepare("t1_fatal", fatal, 0, 0, 0);
	assert(JAR_CampaignMovementSupported());
	Check(0, 800, 250);
	Prepare("t1_fatal", "0", JAR_CR_MOVEMENT, 73, 0);
	assert(!JAR_CampaignMovementSupported());
	Check(1, 800, 250);
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 73, 0);
	Check(0, 690, 286); Check(1, 690, 286);
	Prepare("t1_sour", sour, JAR_CR_MOVEMENT, 73, 0);
	Check(1, 690, 286); Check(0, 690, 286);
	Prepare("t1_sour", sour, JAR_CR_MOVEMENT, 73, 1);
	Check(0, 606, 294);
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 73, 1);
	Check(1, 686, 306);
	Prepare("t3_byss", byss, JAR_CR_MOVEMENT, 73, 1);
	Check(0, 644, 303); Check(1, 644, 303);
	// Entering a turret suspends the roll for its operator only.
	jarMonitors[0].camera = &players[0];
	Check(0, 800, 250); Check(1, 644, 303);
	jarMonitors[0].camera = NULL;
	Check(0, 644, 303);
	Prepare("t3_bounty", bounty, JAR_CR_MOVEMENT, 73, 1);
	Check(1, 780, 274); Check(0, 780, 274);
	Prepare("hoth3", hoth, JAR_CR_MOVEMENT, 10186, 1);
	Check(0, 600, 313); Check(1, 600, 313);
	Prepare("hoth3", hoth, 0, 10186, 1); Check(0, 800, 250);
	Prepare("hoth3", hoth, JAR_CR_DEFAULT, 73, 0); Check(1, 800, 250);
	Prepare("hoth3", "", JAR_CR_MOVEMENT, 10186, 1); Check(0, 800, 250);
	Prepare("t3_byss", byss, JAR_CR_MOVEMENT, 6923, 1);
	Check(0, 600, 313); Check(1, 600, 313);
	Prepare("t3_bounty", bounty, JAR_CR_MOVEMENT, 11995, 1);
	Check(0, 600, 313); Check(1, 600, 313);
	Prepare("t3_byss", byss, 0, 0, 0); Check(0, 800, 250);
	Prepare("t3_bounty", bounty, JAR_CR_DEFAULT, 73, 0); Check(1, 800, 250);
	Prepare("t1_fatal", fatal, JAR_CR_GRAVITY, 73, 0); Check(0, 690, 250);
	Prepare("t1_fatal", fatal, JAR_CR_SPEED, 73, 0); Check(0, 800, 286);
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, INT_MAX, 1); Check(0, 608, 290);
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 0, 0); Check(0, 716, 268);
	Prepare("t1_fatal", fatal, 0, 0, 0); Check(0, 800, 250);
	Prepare("t1_fatal", fatal, JAR_CR_DEFAULT, 73, 0); Check(0, 800, 250);
	Prepare("t1_fatal", sour, JAR_CR_MOVEMENT, 73, 0); Check(0, 800, 250);
	Prepare("t1_sour", "", JAR_CR_MOVEMENT, 73, 0); Check(0, 800, 250);
	const struct { int id; const char *checksum; } stock[] = {
		{ JAR_CP_T1_FATAL, fatal }, { JAR_CP_T1_SOUR, sour },
		{ JAR_CP_HOTH3, hoth }, { JAR_CP_T3_BYSS, byss }, { JAR_CP_T3_BOUNTY, bounty }
	};
	for (int id=0; id<JAR_CP_COUNT; ++id) {
		for (size_t i=0; i<ARRAY_LEN(stock); ++i) {
			Prepare(JAR_CP_MapName(id), stock[i].checksum, JAR_CR_MOVEMENT, 73, 0);
			if (id == stock[i].id) Check(0, 690, 286);
			else Check(0, 800, 250);
		}
	}
	level.gametype = GT_DUEL;
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 73, 0); Check(0, 800, 250);
	level.gametype = GT_FFA;
	level.maxclients = 1;
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 73, 0); Check(0, 800, 250);
	level.maxclients = 4;
	sandbox = qtrue;
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 73, 0); Check(0, 800, 250);
	sandbox = qfalse;
	Prepare("t1_fatal", fatal, JAR_CR_MOVEMENT, 73, 0);
	gentity_t *p = &players[0];
	playerState_t *ps = &clients[0].ps;
#define EXCLUDE(field, value, reset) do { field = value; Check(0, 800, 250); field = reset; } while (0)
	EXCLUDE(blocked, qtrue, qfalse);
	EXCLUDE(locked, qtrue, qfalse);
	EXCLUDE(restoring, qtrue, qfalse);
	EXCLUDE(waiting, qtrue, qfalse);
	EXCLUDE(controlled, qtrue, qfalse);
	EXCLUDE(unmanaged, qtrue, qfalse);
	EXCLUDE(p->r.svFlags, SVF_BOT, 0);
	EXCLUDE(p->s.eType, ET_NPC, ET_PLAYER);
	EXCLUDE(p->client->bodyGrabIndex, 20, ENTITYNUM_NONE);
	EXCLUDE(p->client->ewebIndex, 5, 0);
	EXCLUDE(jarMonitors[0].camera, p, NULL);
	EXCLUDE(ps->duelInProgress, qtrue, qfalse);
	EXCLUDE(ps->pm_flags, PMF_FOLLOW, 0);
	EXCLUDE(ps->m_iVehicleNum, 17, 0);
	EXCLUDE(ps->emplacedIndex, 12, 0);
	EXCLUDE(ps->eFlags2, EF2_HELD_BY_MONSTER, 0);
	EXCLUDE(ps->eFlags2, EF2_SHIP_DEATH, 0);
	EXCLUDE(ps->stats[STAT_JAR_ACTOR_GRAVITY], 1, 0);
	EXCLUDE(ps->stats[STAT_JAR_ACTOR_FRICTION], 1, 0);
#undef EXCLUDE
	Check(0, 690, 286);
	assert(g_gravity.value == 800 && g_speed.value == 250);
	g_gravity.value = 640; Check(0, 800, 286);
	g_speed.value = 280; Check(0, 800, 250);
	g_gravity.value = 800; Check(0, 690, 250);
	g_speed.value = 250;
	ps->gravity = 0;
	ps->speed = ps->basespeed = 55;
	JAR_CampaignPlayerMovement(p);
	assert(ps->gravity == 0 && ps->speed == 55 && ps->basespeed == 55);
	for (int seed = 0; seed < 1024; ++seed) {
		Prepare("t1_fatal", fatal, JAR_CR_MASK, seed, seed & 1);
		assert(campaignMovement.gravity >= 600 && campaignMovement.gravity <= 800);
		assert(campaignMovement.speed >= 250 && campaignMovement.speed <= 313);
	}
	return 0;
}
