// SPDX-License-Identifier: GPL-2.0-only
// Exercise the server's campaign guard decisions without loading the game.
#include "game/b_local.h"
#include "game/g_jar_jedi_guard.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

level_locals_t level;
static gentity_t actor;
static gNPC_t brain;
static gclient_t client;
static qboolean campaign, autonomous, scene;

qboolean JAR_CampaignActor(const gentity_t *self) { return campaign && self == &actor; }
qboolean JAR_MP_AutonomousNPC(const gentity_t *self) { return autonomous && self->client && self->NPC; }
qboolean JAR_SceneActive(void) { return scene; }

static void eligibility(void)
{
	level.time = 5000;
	actor.client = &client;
	actor.NPC = &brain;
	actor.health = 100;
	client.ps.weapon = WP_SABER;
	autonomous = qtrue;
	CHECK(!JAR_JediCampaignGuard(&actor)); // Ordinary MP spawner.
	campaign = qtrue;
	CHECK(JAR_JediCampaignGuard(&actor));
	autonomous = qfalse;
	CHECK(!JAR_JediCampaignGuard(&actor));
	autonomous = qtrue;
	scene = qtrue;
	CHECK(!JAR_JediCampaignGuard(&actor));
	scene = qfalse;
	brain.behaviorState = BS_CINEMATIC;
	CHECK(!JAR_JediCampaignGuard(&actor));
	brain.behaviorState = BS_JUMP;
	CHECK(!JAR_JediCampaignGuard(&actor));
	brain.behaviorState = BS_DEFAULT;
	brain.jumpState = JS_JUMPING;
	CHECK(!JAR_JediCampaignGuard(&actor));
	brain.jumpState = JS_WAITING;
	brain.controlledTime = level.time + 1;
	CHECK(!JAR_JediCampaignGuard(&actor));
	brain.controlledTime = level.time;
	brain.scriptFlags = SCF_DONT_FIRE;
	CHECK(!JAR_JediCampaignGuard(&actor));
	brain.scriptFlags = 0;
	client.ps.weapon = WP_BLASTER;
	CHECK(!JAR_JediCampaignGuard(&actor));
	client.ps.weapon = WP_SABER;
	CHECK(JAR_JediCampaignGuard(&actor));
}

static void recovery(void)
{
	static const int normal[] = {400, 200, 100};
	client.NPC_class = CLASS_REBORN;
	CHECK(!JAR_JediFastGuard(&actor));
	actor.NPC_type = "Alora_dual";
	CHECK(JAR_JediFastGuard(&actor));
	for (int skill = 0; skill < 3; ++skill) {
		int quick = normal[skill] / 2;
		CHECK(JAR_JediGuardTime(&actor, EVASION_PARRY, skill) == quick);
		CHECK(JAR_JediGuardTime(&actor, EVASION_DUCK_PARRY, skill) == quick + 250);
		CHECK(JAR_JediGuardTime(&actor, EVASION_JUMP, skill) == quick + 400);
		CHECK(JAR_JediGuardTime(&actor, EVASION_JUMP_PARRY, skill) == quick + 400);
		CHECK(JAR_JediGuardTime(&actor, EVASION_FJUMP, skill) == quick + 300);
		CHECK(JAR_JediGuardTime(&actor, EVASION_OTHER, skill) == quick + 50);
	}
	actor.NPC_type = NULL;
	client.NPC_class = CLASS_SHADOWTROOPER;
	CHECK(JAR_JediGuardTime(&actor, EVASION_PARRY, 1) == 100);
	client.NPC_class = CLASS_TAVION;
	CHECK(JAR_JediGuardTime(&actor, EVASION_PARRY, 2) == 50);
	client.ps.torsoTimer = 726;
	CHECK(JAR_JediGuardTime(&actor, EVASION_DODGE, 2) == 726);
	CHECK(JAR_JediGuardTime(&actor, EVASION_CARTWHEEL, 2) == 726);
	client.ps.torsoTimer = -1;
	CHECK(JAR_JediGuardTime(&actor, EVASION_DODGE, 2) == 0);
	client.ps.torsoTimer = INT_MAX;
	CHECK(JAR_JediGuardTime(&actor, EVASION_CARTWHEEL, 2) == 2000);
	CHECK(JAR_JediGuardDuration((int64_t)INT_MIN - level.time) == 0);
	CHECK(JAR_JediGuardDuration((int64_t)INT_MAX - level.time) == 2000);
	CHECK(JAR_JediGuardDuration(1600) == 1600);
	client.NPC_class = CLASS_REBORN;
	for (int i = 0; i < 32; ++i) {
		brain.rank = RANK_CREWMAN;
		CHECK(JAR_JediGuardTime(&actor, EVASION_DUCK, 1) == 450);
		int delay = JAR_JediGuardTime(&actor, EVASION_DUCK_PARRY, 1);
		CHECK(delay == 450 || delay == 650);
		brain.rank = RANK_CIVILIAN;
		delay = JAR_JediGuardTime(&actor, EVASION_PARRY, 0);
		CHECK(delay == 400 || delay == 800 || delay == 1200);
		brain.rank = RANK_LT_JG;
		delay = JAR_JediGuardTime(&actor, EVASION_JUMP_PARRY, 2);
		CHECK(delay == 450 || delay == 500);
		client.ps.saberInFlight = qtrue;
		delay = JAR_JediGuardTime(&actor, EVASION_DUCK, 0);
		CHECK(delay == 50 || delay == 100 || delay == 150);
		client.ps.saberInFlight = qfalse;
	}
}

int main(void)
{
	eligibility();
	recovery();
	return 0;
}
