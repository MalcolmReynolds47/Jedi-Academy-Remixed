// SPDX-License-Identifier: GPL-2.0-only
// Link the real MP squad controller. The fixture supplies the engine,
// party membership, and the target chosen by the trooper's own perception.
#include "game/b_local.h"
#include "game/g_nav.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

extern void AI_GroupUpdateEnemyLastSeen(AIGroupInfo_t *group, vec3_t spot);
extern void AI_GroupUpdateClearShotTime(AIGroupInfo_t *group);
extern void AI_UpdateGroups(void);

level_locals_t level;
gentity_t g_entities[MAX_GENTITIES];
vmCvar_t d_noGroupAI, d_npcai;
static gameImport_t imports;
gameImport_t *trap = &imports;
static qboolean campaign, autonomous, scene, scripted;
static int pending;
static gclient_t clients[5];
static gNPC_t brains[3];

qboolean JAR_CampaignActor(const gentity_t *self) { return campaign; }
qboolean JAR_MP_AutonomousNPC(const gentity_t *self) { return autonomous; }
qboolean JAR_SceneActive(void) { return scene; }
static qboolean running(int id) { return scripted; }
static qboolean task(sharedEntity_t *ent, int id) { return id == pending; }
qboolean NPC_PlayerInPlay(const gentity_t *p)
{
	return p && p->s.number >= 0 && p->s.number < level.maxclients && p->inuse && p->client && !p->NPC &&
		p->health > 0 && p->client->pers.connected == CON_CONNECTED &&
		p->client->sess.sessionTeam != TEAM_SPECTATOR;
}
qboolean NPC_ValidEnemyFor(const gentity_t *npc, const gentity_t *p) { return !(p->flags & FL_NOTARGET); }
qboolean TIMER_Done(gentity_t *ent, const char *name) { return qtrue; }
int NAV_FindClosestWaypointForEnt(gentity_t *ent, int wp) { return WAYPOINT_NONE; }
void NAV_GetLastMove(navInfo_t *info) { abort(); }
void G_SetEnemy(gentity_t *self, gentity_t *enemy) { abort(); }
qboolean NPC_ClearLOS2(gentity_t *ent, const vec3_t end) { abort(); }
void G_TestLine(vec3_t start, vec3_t end, int color, int time) { abort(); }
void ST_AggressionAdjust(gentity_t *self, int change) { abort(); }
void ST_MarkToCover(gentity_t *self) { abort(); }
void ST_StartFlee(gentity_t *self, gentity_t *enemy, vec3_t point, int danger, int min, int max) { abort(); }

static gentity_t *spawn(int slot, int index)
{
	gentity_t *ent = &g_entities[slot];
	memset(ent, 0, sizeof(*ent));
	ent->inuse = qtrue;
	ent->s.number = slot;
	ent->health = 100;
	ent->client = &clients[index];
	ent->client->pers.connected = CON_CONNECTED;
	ent->client->ps.pm_type = PM_NORMAL;
	ent->r.currentOrigin[0] = 100.0f * (index + 1);
	return ent;
}

static gentity_t *setup(int first, int second, int separate)
{
	memset(&level, 0, sizeof(level));
	memset(g_entities, 0, (MAX_CLIENTS + 3) * sizeof(*g_entities));
	memset(clients, 0, sizeof(clients));
	memset(brains, 0, sizeof(brains));
	level.time = 5000;
	level.maxclients = 8;
	level.numPlayingClients = 2;
	level.num_entities = MAX_CLIENTS + 2 + separate;
	campaign = autonomous = qtrue;
	scene = scripted = qfalse;
	pending = -1;
	gentity_t *old = spawn(first, 0), *next = spawn(second, 1);
	gentity_t *leader = &g_entities[MAX_CLIENTS];
	for (int i = 0; i < 2 + separate; ++i)
	{
		gentity_t *npc = spawn(MAX_CLIENTS + i, i + 2);
		npc->client->playerTeam = NPCTEAM_ENEMY;
		npc->client->ps.weapon = WP_BLASTER;
		npc->NPC = &brains[i];
		npc->NPC->rank = i ? RANK_CREWMAN : RANK_LT;
		npc->NPC->scriptFlags = SCF_LOOK_FOR_ENEMIES;
		npc->NPC->behaviorState = BS_DEFAULT;
		npc->NPC->enemyLastSeenTime = level.time;
		npc->NPC->squadState = i ? SQUAD_STAND_AND_SHOOT : SQUAD_SCOUT;
		npc->enemy = i == 2 ? next : old;
	}
	AI_GetGroup(leader);
	CHECK(brains[0].group && brains[0].group == brains[1].group);
	CHECK(brains[0].group->numGroup == 2 && brains[0].group->commander == leader);
	if (separate)
		AI_GetGroup(leader + 2);
	level.time += 600; // Perception can switch before membership's 2s refresh.
	leader->enemy = next;
	return leader;
}

static void switchPlayers(int first, int second, int separate)
{
	gentity_t *leader = setup(first, second, separate);
	AIGroupInfo_t *old = brains[0].group;
	CHECK(old->memberValidateTime > level.time);
	AI_GetGroup(leader);
	AIGroupInfo_t *next = brains[0].group;
	CHECK(next && next != old && next->enemy == leader->enemy);
	CHECK(next->numGroup == 1 + separate && next->commander == leader);
	CHECK(!separate || next == brains[2].group);
	CHECK(old->commander == leader + 1 && old->numGroup == 1 && old == brains[1].group);
	CHECK(!old->numState[SQUAD_SCOUT] && next->numState[SQUAD_SCOUT] == 1);
	AI_GroupUpdateEnemyLastSeen(next, leader->enemy->r.currentOrigin);
	AI_GroupUpdateClearShotTime(next);
	CHECK(old->enemyLastSeenPos[0] == 100 && old->lastSeenEnemyTime == 5000 && old->lastClearShotTime == 5000);
	CHECK(next->enemyLastSeenPos[0] == 200 && next->lastSeenEnemyTime == 5600 && next->lastClearShotTime == 5600);
	AI_UpdateGroups();
	level.time += 600;
	leader->enemy = &g_entities[first];
	AI_GetGroup(leader);
	CHECK(brains[0].group == old && old->numGroup == 2 && old->numState[SQUAD_SCOUT] == 1);
	CHECK(next->numGroup == separate && next->numState[SQUAD_SCOUT] == 0);
}

static void down(gentity_t *player)
{
	player->health = 0;
	player->client->ps.pm_type = PM_DEAD;
}

static gentity_t *fallenNPC(void)
{
	gentity_t *actor = spawn(level.num_entities++, 4);
	actor->NPC = &brains[2];
	actor->client->playerTeam = NPCTEAM_PLAYER;
	down(actor);
	return actor;
}

enum loss { FELL, SHOT_BY_SQUAD, DISCONNECTED };

static void survivor(int first, int second, enum loss reason)
{
	gentity_t *troopers = setup(first, second, 0);
	gentity_t *lost = &g_entities[first], *survivor = &g_entities[second];
	AIGroupInfo_t *old = brains[0].group;
	if (reason == DISCONNECTED)
	{
		lost->inuse = qfalse;
		lost->client->pers.connected = CON_DISCONNECTED;
		level.numPlayingClients = 1;
	}
	else
	{
		down(lost);
		if (reason == SHOT_BY_SQUAD)
			old->enemy = NULL; // player_die
	}
	troopers[1].enemy = survivor;
	const int start = level.time;
	for (int ms = 0; ms <= 1500; ms += 25)
	{
		level.time = start + ms;
		if (ms == 1250 && reason != DISCONNECTED)
		{
			lost->health = 50;
			lost->client->ps.pm_type = PM_NORMAL;
		}
		AI_UpdateGroups();
		if (ms % 100) continue;
		for (int i = 0; i < 2; ++i)
		{
			AI_GetGroup(&troopers[i]);
			CHECK(brains[i].group && brains[i].group->enemy == survivor && troopers[i].enemy == survivor);
			AI_GroupUpdateEnemyLastSeen(brains[i].group, survivor->r.currentOrigin);
			AI_GroupUpdateClearShotTime(brains[i].group);
		}
		CHECK(brains[0].group == brains[1].group && brains[0].group->numGroup == 2);
	}
}

static void exclusions(void)
{
	gentity_t *npc;
#define KEEP(change) do { npc = setup(0, 1, 0); change; AI_GetGroup(npc); \
	CHECK(brains[0].group == brains[1].group && brains[1].group->numGroup == 2); } while (0)
	KEEP(campaign = qfalse);
	KEEP(autonomous = qfalse);
	KEEP(scene = qtrue);
	KEEP(scripted = qtrue);
	KEEP(pending = TID_MOVE_NAV);
	KEEP(pending = TID_ANGLE_FACE);
	KEEP(npc->NPC->behaviorState = BS_CINEMATIC);
	KEEP(npc->NPC->tempBehavior = BS_FLEE);
	KEEP(npc->NPC->scriptFlags |= SCF_LOCKED_ENEMY);
	KEEP(npc->NPC->scriptFlags |= SCF_DONT_FIRE);
	KEEP(npc->NPC->scriptFlags |= SCF_FIRE_WEAPON);
	KEEP(npc->NPC->scriptFlags |= SCF_FORCED_MARCH);
	KEEP(npc->NPC->controlledTime = level.time + 1);
	KEEP(npc->r.mIsRoffing = qtrue);
	KEEP(npc->r.svFlags |= SVF_ICARUS_FREEZE);
	KEEP(npc->client->ps.m_iVehicleNum = 1);
	KEEP(npc->client->ps.weapon = WP_SABER);
	KEEP(npc->enemy->r.svFlags |= SVF_BOT);
	KEEP(g_entities[0].r.svFlags |= SVF_BOT);
	KEEP(npc->enemy->client->sess.sessionTeam = TEAM_SPECTATOR);
	KEEP(npc->enemy->client->pers.connected = CON_CONNECTING);
	KEEP(npc->enemy->flags |= FL_NOTARGET);
	KEEP(npc->enemy->flags |= FL_DONT_SHOOT);
	KEEP(npc->enemy->client->ps.pm_type = PM_FREEZE);
	KEEP(npc->enemy->s.eFlags |= EF_NODRAW);
	KEEP(npc->enemy = &g_entities[0]);
	KEEP(npc->enemy = npc + 1);
	KEEP(npc->enemy = NULL);
	KEEP(level.numPlayingClients = 1);
	KEEP(npc->client->playerTeam = NPCTEAM_NEUTRAL);
	KEEP(npc->client->playerTeam = NPCTEAM_PLAYER);
	KEEP(npc->NPC->group->enemy = NULL);
	KEEP(npc->NPC->group->enemy = NULL; level.numPlayingClients = 1);
	KEEP(down(&g_entities[0]); campaign = qfalse);
	KEEP(down(&g_entities[0]); npc->NPC->scriptFlags |= SCF_LOCKED_ENEMY);
	KEEP(down(&g_entities[0]); g_entities[0].r.svFlags |= SVF_BOT);
	KEEP(down(&g_entities[0]); g_entities[0].client->sess.sessionTeam = TEAM_SPECTATOR);
	KEEP(down(&g_entities[0]); npc->NPC->group->enemy = NULL; npc->NPC->group->lastSeenEnemyTime = 0);
	KEEP(down(&g_entities[0]); npc->NPC->group->enemy = NULL; npc->NPC->group->lastClearShotTime = 0);
	KEEP(down(&g_entities[0]); npc->NPC->group->enemy = NULL; g_entities[0].r.svFlags |= SVF_BOT);
	KEEP(npc->NPC->group->enemy = fallenNPC());
	KEEP(npc->NPC->group->enemy = fallenNPC(); down(&g_entities[0]));
	KEEP(npc->NPC->group->enemy = NULL; fallenNPC());
#undef KEEP
}

static void loneTrooper(void)
{
	gentity_t *npc = setup(0, 1, 0);
	npc[1].health = 0;
	AI_UpdateGroups();
	CHECK(brains[0].group->numGroup == 1);
	AI_GetGroup(npc);
	AIGroupInfo_t *group = brains[0].group;
	CHECK(group && group->numGroup == 1 && group->commander == npc);
	CHECK(group->enemy == npc->enemy && group->numState[SQUAD_SCOUT] == 1);
}

int main(void)
{
	imports.ICARUS_IsRunning = running;
	imports.ICARUS_TaskIDPending = task;
	for (int separate = 0; separate <= 1; ++separate)
	{
		switchPlayers(0, 1, separate);
		switchPlayers(1, 0, separate);
		switchPlayers(2, 7, separate);
		switchPlayers(7, 2, separate);
	}
	loneTrooper();
	for (int i = 0; i < 2; ++i)
	{
		survivor(i, 1 - i, FELL);
		survivor(i, 1 - i, SHOT_BY_SQUAD);
		survivor(i, 1 - i, DISCONNECTED);
	}
	exclusions();
	return 0;
}
