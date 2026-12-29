// SPDX-License-Identifier: GPL-2.0-only
// Run both sides of the MP contact handoff without a renderer. The poses
// stand in for Ghoul2 bolt samples. Use the native move mapping and math.
#ifdef _GAME
#include "game/b_local.h"
#include "game/g_jar_jedi_guard.h"
#include "game/g_jar_campaign.h"
#include "game/g_jar_saber_lock.h"
#else
#include "cgame/cg_local.h"
#endif
#include "game/bg_local.h"
#include "game/w_saber.h"
#include <stdio.h>

static int checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
static qboolean campaign = qtrue;
static pmove_t movement;
pmove_t *pm = &movement;
pml_t pml;
bgEntity_t *pm_entSelf;
saberMoveData_t saberMoveData[LS_MOVE_MAX];
static void Error(int code, const char *message, ...) { abort(); }
static void Print(const char *message, ...) {}
void (*Com_Error)(int, const char *, ...) = Error;
void (*Com_Printf)(const char *, ...) = Print;
static int reactionClip;
saberInfo_t *BG_MySaber(int client, int saber) { CHECK(reactionClip && (client == 1 || client == MAX_CLIENTS)); return NULL; }
qboolean PM_RunningAnim(int anim) { CHECK(reactionClip == anim); return qfalse; }
qboolean PM_WalkingAnim(int anim) { CHECK(reactionClip == anim); return qfalse; }

#ifdef _GAME
gameImport_t *trap;
gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;
qboolean JAR_CampaignActive(void) { return campaign; }
#else
cgs_t cgs;
cg_t cg;
cgameImport_t *trap;
static qboolean olderServer;
void *BG_Alloc(int size) { abort(); return NULL; }
const char *CG_ConfigString(int index)
{
	if (index == CS_GAME_VERSION)
		return campaign && !olderServer ? JAR_COOP_GAME_VERSION : GAME_VERSION;
	CHECK(index == CS_SERVERINFO);
	return campaign ? "\\jar_campaign\\1" : "\\jar_campaign\\0";
}
#endif

#include "game/bg_panimate.c"

// Animation playback is the boundary. A pending move must play once and
// start a fresh hold, regardless of the interrupted attack's remaining time.
static int played;
void PM_SetSaberMove(short move)
{
	CHECK(pm->ps->torsoTimer == 0 && pm->ps->saberMove == move);
	played = move;
	pm->ps->torsoTimer = 230;
}
#include "game/bg_jar_saber_guard.inc"

static void ReleasedPlayerBounce(void)
{
	playerState_t ps = {0};
	ps.saberMove = LS_D1_TL;
	saberMoveData_t saved = saberMoveData[ps.saberMove];
	saberMoveData[ps.saberMove].chain_idle = LS_R_BR2TL;
	saberMoveData[ps.saberMove].chain_attack = LS_T1_TL_TR;
	ps.saberAttackChainCount = 1;
	for (int i = 0; i < MAX_CLIENTS; ++i)
	{
		ps.clientNum = i;
		for (int style = SS_DUAL; style <= SS_STAFF; ++style) {
			ps.fd.saberAnimLevel = style;
			CHECK(PM_StyleGuardAnim(&ps, LS_REFLECT_LL, BOTH_P1_S1_BL) == BOTH_P1_S1_BL);
			CHECK(PM_StyleGuardAnim(&ps, LS_REFLECT_LR, BOTH_P1_S1_BR) ==
				(style == SS_DUAL ? BOTH_P6_S6_BR : BOTH_P7_S7_BR));
		}
		CHECK(PM_ReleasedSaberBounce(&ps) == LS_R_BR2TL);
		CHECK(PM_HeldSaberBounce(&ps, LS_A_TL2BR) == LS_T1_TL_TR);
		ps.saberMove = LS_D1_B_;
		CHECK(PM_ReleasedSaberBounce(&ps) == LS_READY);
		CHECK(ps.saberAttackChainCount == 1);
		ps.saberMove = LS_D1_TL;
	}
	saberMoveData[ps.saberMove] = saved;
}

static void SaberClocks(void)
{
	// Walking off a slope at 24023 with a medium swing used to set the
	// next leg adjustment to 1659244596. Also cover a negative draw.
	const int commands[] = {24023, 37570, 37586, 23998, 24023};
	for (int n = 0; n < ARRAY_LEN(commands); ++n)
	{
		int draw = commands[n];
		campaign = qtrue;
		pml.saberSeed = pm->cmd.serverTime = draw;
		for (int i = 0; i < 8; ++i)
		{
			CHECK(PM_SaberRandom() == Q_random(&draw));
			CHECK(pml.saberSeed == draw && pm->cmd.serverTime == commands[n]);
		}
		campaign = qfalse;
		draw = commands[n];
		CHECK(PM_SaberRandom() == Q_random(&draw));
		CHECK(pm->cmd.serverTime == draw);
#ifndef _GAME
		campaign = olderServer = qtrue;
		draw = pm->cmd.serverTime = commands[n];
		CHECK(PM_SaberRandom() == Q_random(&draw));
		CHECK(pm->cmd.serverTime == draw);
		olderServer = qfalse;
#endif
	}
	campaign = qtrue;
	pm->cmd.serverTime = pml.saberSeed = 0;
}

static void LongChains(void)
{
	playerState_t ps = {0};
	for (int mode = 0; mode < 4; ++mode)
	{
		ps.clientNum = mode == 2 ? MAX_CLIENTS + 1 : 1;
		campaign = mode != 0;
		int limit = mode == 1 ? 15 : 16;
#ifdef _CGAME
		olderServer = mode == 3;
#else
		if (mode == 3) continue;
#endif
		ps.saberAttackChainCount = 0;
		for (int swings = 1; swings <= 64; ++swings)
		{
			++ps.saberAttackChainCount;
			PM_LimitSaberChain(&ps);
			CHECK(ps.saberAttackChainCount == (swings < limit ? swings : limit));
		}
	}
#ifdef _CGAME
	olderServer = qfalse;
#endif
	campaign = qtrue;
}

static void CampaignCombos(void)
{
	playerState_t ps = {0};
	saberInfo_t saber = {0};
	ps.clientNum = 1;
	ps.commandTime = 25000;
	const int angles[] = {0, 45, 90, 135, 180, 215, 270};
	for (int style = SS_FAST; style <= SS_STAFF; ++style)
	for (int count = 0; count <= 15; ++count)
	for (int a = 0; a < ARRAY_LEN(angles); ++a)
	{
		const int angle = angles[a];
		ps.fd.saberAnimLevel = style;
		ps.saberAttackChainCount = count;
		ps.fd.forcePowersActive = 1 << FP_RAGE;
		ps.fd.forceRageRecoveryTime = ps.commandTime + 1;
		saber.maxChain = 1;
		CHECK(PM_CampaignChainDone(&ps, &saber, angle) == (count > 0));
		ps.fd.forceRageRecoveryTime = ps.commandTime;
		CHECK(!PM_CampaignChainDone(&ps, &saber, angle));
		ps.fd.forcePowersActive = 0;
		CHECK(PM_CampaignChainDone(&ps, &saber, angle) == (count >= 1));
		saber.maxChain = -1;
		CHECK(!PM_CampaignChainDone(&ps, &saber, angle));
		saber.maxChain = 17;
		CHECK(PM_CampaignChainDone(&ps, &saber, angle) == (count == 15));
		saber.maxChain = 0;
		const int strongLimit = angle == 180 ? 1 : (angle == 135 || angle == 215 ? 2 : 0);
		for (int seed = 0; seed < 32; ++seed)
		{
			int draw = pml.saberSeed = seed;
			const int mediumLimit = 2 + (int)(4 * Q_random(&draw));
			const int limit = style == SS_STRONG ? strongLimit : style == SS_MEDIUM ? mediumLimit : 15;
			CHECK(PM_CampaignChainDone(&ps, seed & 1 ? &saber : NULL, angle) == (count > limit));
			if (style == SS_STRONG)
			{
				pml.saberSeed = seed;
				CHECK(PM_CampaignChainDone(&ps, NULL, -1) == (count > (mediumLimit - 2) / 2));
			}
		}
	}
}

static void Predictions(void)
{
	playerState_t ps = {0};
	pm->ps = &ps;
	const int recovery[] = { 500, 300, 150, 50 };
	const int commands[] = { 8, 16, 20, 25, 33, 50, 66 };
	for (int rank = 0; rank < 4; ++rank)
	for (int n = 0; n < ARRAY_LEN(commands); ++n)
	for (int move = LS_PARRY_UP; move <= LS_PARRY_LL; ++move)
	{
		ps.clientNum = 3;
#ifdef _GAME
		ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = rank;
#else
		// This field is absent from MP playerState snapshots.
		ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = 0;
#endif
		ps.saberMove = move;
		ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
		ps.torsoTimer = 900;
		ps.weaponTime = recovery[rank] - commands[n];
		const int expected = ps.weaponTime > 0 ? ps.weaponTime : 0;
		PM_ApplySaberContact();
		CHECK(played == move && ps.saberBlocked == BLOCKED_NONE);
		CHECK(ps.weaponTime == expected && ps.torsoTimer >= expected);
	}
	// Native PvP, NPC and rebound animation holds retain their own timing.
	for (int n = 0; n < 3; ++n)
	{
		campaign = n != 0;
		ps.saberMove = n == 2 ? LS_D1_B_ : LS_PARRY_UP;
		ps.clientNum = n == 1 ? MAX_CLIENTS + 7 : 1;
		ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
		ps.weaponTime = 500;
		PM_ApplySaberContact();
		CHECK(ps.weaponTime == 230 && !ps.saberBlocked);
	}
#ifdef _CGAME
	// A legacy host advertises jar_campaign but does not send a timed parry.
	olderServer = qtrue;
	campaign = qtrue;
	ps.clientNum = 1;
	ps.saberMove = LS_PARRY_UP;
	ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
	ps.weaponTime = 500;
	PM_ApplySaberContact();
	CHECK(ps.weaponTime == 230 && !ps.saberBlocked);
	olderServer = qfalse;
#endif
}

static float lockFloor;
static void LockTrace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int skip, int mask)
{
	CHECK(start[2] - end[2] == STEPSIZE + 0.25f);
	CHECK(start[0] == end[0] && start[1] == end[1]);
	memset(tr, 0, sizeof(*tr));
	tr->fraction = fminf(1.0f, lockFloor / (start[2] - end[2]));
	tr->plane.normal[2] = 1.0f;
}

#ifdef _CGAME
static void LockPrediction(void)
{
	const int clips[] = { BOTH_BF1LOCK, BOTH_LK_S_DL_S_L_1 };
	for (int seat = 0; seat < 2; ++seat)
	for (int n = 0; n < ARRAY_LEN(clips); ++n)
	{
		playerState_t lock = {0};
		lock.clientNum = seat;
		lock.saberLockEnemy = MAX_CLIENTS;
		lock.saberLockTime = 5000;
		lock.saberLockFrame = 235;
		lock.saberLockAdvance = qtrue;
		lock.torsoAnim = lock.legsAnim = clips[n];
		lock.torsoTimer = lock.legsTimer = lock.weaponTime = 720;
		lock.velocity[1] = 32;

		// Only the acknowledged local state is available here. The NPC
		// pose can be missing, from a different frame or from a reused slot.
		playerState_t ps = lock, expected = lock;
		expected.torsoTimer = expected.weaponTime = 0;
		for (int replay = 0; replay < 2; ++replay)
		{
			PM_ExpireCampaignLock(&ps, 4999);
			CHECK(PM_PredictCampaignLock(&ps));
			CHECK(!memcmp(&ps, &expected, sizeof(ps)));
		}
		PM_ExpireCampaignLock(&ps, 5000);
		CHECK(!ps.saberLockTime && !ps.saberLockFrame && !ps.saberLockAdvance);
		CHECK(ps.saberLockEnemy == ENTITYNUM_NONE && ps.saberMove == LS_READY);
		CHECK(ps.torsoAnim == BOTH_STAND1 && ps.legsAnim == BOTH_STAND1 && !ps.legsTimer);
		CHECK(!ps.eventSequence && VectorCompare(ps.velocity, lock.velocity));

		// A normal step and a rising fighter keep their pose. A real
		// fall releases locally, even with no predicted NPC available.
		pm->trace = LockTrace;
		for (int gravity = 600; gravity <= 800; gravity += 100) {
			ps = lock;
			ps.gravity = gravity;
			ps.groundEntityNum = ENTITYNUM_NONE;
			lockFloor = STEPSIZE;
			ps.velocity[2] = -200;
			CHECK(PM_PredictCampaignLock(&ps) && ps.saberLockFrame);
			lockFloor = 40;
			ps.velocity[2] = 300;
			CHECK(PM_PredictCampaignLock(&ps) && ps.saberLockFrame);
			ps.velocity[2] = -300;
			ps.groundEntityNum = ENTITYNUM_WORLD;
			CHECK(PM_PredictCampaignLock(&ps) && ps.saberLockFrame);
			ps.groundEntityNum = ENTITYNUM_NONE;
			CHECK(PM_PredictCampaignLock(&ps));
			CHECK(!ps.saberLockTime && !ps.saberLockFrame && ps.saberMove == LS_READY);
			CHECK(ps.velocity[2] == -300 && ps.velocity[1] == 32 && !ps.eventSequence);
		}
		pm->trace = NULL;

		ps = lock;
		ps.torsoAnim = BOTH_PAIN2;
		CHECK(PM_PredictCampaignLock(&ps));
		PM_ExpireCampaignLock(&ps, 5066);
		CHECK(ps.torsoAnim == BOTH_PAIN2 && ps.torsoTimer == 720 && ps.weaponTime == 720);
		CHECK(!ps.saberLockTime && ps.legsAnim == BOTH_STAND1);

		// A missing pose can arrive later. A missing entity number cannot.
		for (int id = ENTITYNUM_WORLD; id <= ENTITYNUM_NONE; ++id)
		{
			ps = lock;
			ps.saberLockEnemy = id;
			PM_ExpireCampaignLock(&ps, 4999);
			CHECK(!ps.saberLockFrame && !ps.saberLockTime && !ps.eventSequence);
		}
		ps = lock;
		ps.saberLockTime = 0;
		PM_ExpireCampaignLock(&ps, 5000);
		CHECK(!ps.saberLockFrame && ps.saberLockEnemy == ENTITYNUM_NONE);

		enum { PRACTICE, OLD_HOST, PVP, DUEL, DUEL_MODE };
		for (int mode = PRACTICE; mode <= DUEL_MODE; ++mode)
		{
			ps = lock;
			campaign = mode != PRACTICE;
			olderServer = mode == OLD_HOST;
			cgs.gametype = mode == DUEL_MODE ? GT_DUEL : GT_FFA;
			ps.duelInProgress = mode == DUEL;
			if (mode == PVP) ps.saberLockEnemy = 1 - seat;
			expected = ps;
			CHECK(!PM_PredictCampaignLock(&ps));
			PM_ExpireCampaignLock(&ps, 5000);
			CHECK(!memcmp(&ps, &expected, sizeof(ps)));
		}
		campaign = qtrue;
		olderServer = qfalse;
		cgs.gametype = GT_FFA;
	}
}
#endif

static void RepeatedReactions(void)
{
	static animation_t clips[MAX_TOTALANIMATIONS];
	static const struct { int style, move, anim, block; } cases[] = {
		{ SS_DUAL, LS_PARRY_UR, BOTH_P6_S6_TR, BLOCKED_BOUNCE_MOVE },
		{ SS_STAFF, LS_PARRY_UR, BOTH_P7_S7_TR, BLOCKED_BOUNCE_MOVE },
		{ SS_DUAL, LS_H1_TR, BOTH_H6_S6_TR, BLOCKED_PARRY_BROKEN },
		{ SS_STAFF, LS_H1_TR, BOTH_H7_S7_TR, BLOCKED_PARRY_BROKEN },
		{ SS_MEDIUM, LS_B1_BR, BOTH_B2_BR___, BLOCKED_BOUNCE_MOVE },
		{ SS_STRONG, LS_D1_BR, BOTH_D3_BR___, BLOCKED_BOUNCE_MOVE }
	};
	// On the command that returns to ready, a part can still display
	// the last clip. A fresh contact must restart it for the full hold.
	for (int i = 0; i < ARRAY_LEN(cases); ++i)
	for (int prior = 0; prior <= (SETANIM_BOTH); ++prior)
	{
		playerState_t ps = {0};
		ps.clientNum = 1;
		ps.weapon = WP_SABER;
		ps.fd.saberAnimLevel = cases[i].style;
		ps.saberBlocked = cases[i].block;
		ps.saberMove = cases[i].move;
		reactionClip = cases[i].anim;
		clips[reactionClip].numFrames = 8;
		clips[reactionClip].frameLerp = 50;
		ps.torsoAnim = prior & SETANIM_TORSO ? reactionClip : BOTH_STAND1;
		ps.legsAnim = prior & SETANIM_LEGS ? reactionClip : BOTH_STAND1;
		int flags = SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_HOLDLESS;
		const qboolean restart = PM_RestartSaberContact(&ps, ps.saberMove, reactionClip);
		CHECK(restart == (prior != 0));
		if (restart) flags |= SETANIM_FLAG_RESTART;
		BG_SetAnim(&ps, clips, SETANIM_BOTH, reactionClip, flags);
		CHECK(ps.torsoTimer == 349 && ps.legsTimer == 349);
		CHECK(ps.torsoFlip == !!(prior & SETANIM_TORSO) && ps.legsFlip == !!(prior & SETANIM_LEGS));
		campaign = qfalse;
		CHECK(!PM_RestartSaberContact(&ps, ps.saberMove, reactionClip));
		campaign = qtrue;
#ifdef _CGAME
		olderServer = qtrue;
		CHECK(!PM_RestartSaberContact(&ps, ps.saberMove, reactionClip));
		olderServer = qfalse;
#endif
		ps.duelInProgress = qtrue;
		CHECK(!PM_RestartSaberContact(&ps, ps.saberMove, reactionClip));
		ps.duelInProgress = qfalse;
		ps.clientNum = MAX_CLIENTS;
		CHECK(!PM_RestartSaberContact(&ps, ps.saberMove, reactionClip));
		ps.clientNum = 1;
		ps.saberBlocked = BLOCKED_NONE;
		CHECK(!PM_RestartSaberContact(&ps, ps.saberMove, reactionClip));
	}
	reactionClip = 0;
}

#ifdef _GAME
static gclient_t clients[3];
static gNPC_t npc;
static qboolean scene, possessed;
static qboolean authored = qtrue, scripted;
static const char *castTimer;
qboolean TIMER_Done(gentity_t *actor, const char *timer)
{
	CHECK(actor == &g_entities[MAX_CLIENTS]);
	return !castTimer || strcmp(timer, castTimer) != 0;
}
static int pendingTask = -1;
static int otherPower;
vmCvar_t d_JediAI, g_npcspskill, g_saberRealisticCombat, d_saberSPStyleDamage;
qboolean BG_StabDownAnim(int anim);
qboolean BG_SuperBreakWinAnim(int anim);
qboolean BG_SuperBreakLoseAnim(int anim);
int bg_parryDebounce[NUM_FORCE_POWER_LEVELS] = { 500, 300, 150, 50 };
qboolean JAR_MP_AutonomousNPC(const gentity_t *actor) { return actor->NPC && !possessed; }
qboolean JAR_CampaignActor(const gentity_t *actor) { return campaign && authored && actor->NPC; }
qboolean JAR_SceneActive(void) { return scene; }
static qboolean waiting, obstructed;
qboolean JAR_CampaignWaiting(void) { return waiting; }
qboolean G_ClearLOS4(gentity_t *self, gentity_t *target)
{
	CHECK(self == &g_entities[MAX_CLIENTS] && target == &g_entities[0]);
	return !obstructed;
}
qboolean NPC_ValidEnemyFor(const gentity_t *self, const gentity_t *other)
{
	return other->health > 0 && other->client->pers.connected == CON_CONNECTED;
}
qboolean NPC_PlayerInPlay(const gentity_t *actor)
{
	return actor && actor->s.number >= 0 && actor->s.number < level.maxclients && actor->inuse &&
		actor->client && !actor->NPC && actor->health > 0 && actor->client->pers.connected == CON_CONNECTED;
}
static int switches;
void G_SetEnemy(gentity_t *self, gentity_t *enemy)
{
	CHECK(self->enemy && self->enemy != enemy);
	++switches;
	self->enemy = enemy;
}
static qboolean ScriptRunning(int entID) { return scripted; }
static qboolean TaskPending(sharedEntity_t *ent, int task) { return task == pendingTask; }
static qboolean SaberAttacking(gentity_t *actor)
{
	return actor->client->ps.weaponstate == WEAPON_FIRING && !actor->client->ps.saberBlocked;
}
qboolean BG_SabersOff(playerState_t *ps)
{
	const int base = ps->fd.saberAnimLevelBase;
	return ps->saberHolstered >= 2 || (ps->saberHolstered == 1 && base != SS_DUAL && base != SS_STAFF);
}
qboolean WP_SaberBladeUseSecondBladeStyle(saberInfo_t *saber, int blade)
{
	return saber->bladeStyle2Start > 0 && blade >= saber->bladeStyle2Start;
}
static int G_PowerLevelForSaberAnim(gentity_t *actor, int saber, qboolean defending)
{
	CHECK(actor->client == &clients[1] && saber == 0 && defending);
	return otherPower;
}
static int G_KnockawayForParry(int guard)
{
	CHECK(guard == LS_PARRY_UP);
	return LS_K1_T_;
}
static int bodyTarget, bodyTraces, modelTraces;
static qboolean friendly, modelMiss;
qboolean OnSameTeam(gentity_t *a, gentity_t *b) { return friendly; }
static void BodyTrace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	CHECK(pass == MAX_CLIENTS && mask == (MASK_SHOT & ~CONTENTS_LIGHTSABER));
	CHECK(start[2] == 12 && end[0] == 40 && mins[0] == -2 && maxs[0] == 2);
	++bodyTraces;
	tr->entityNum = bodyTarget;
	tr->fraction = .775f;
}
static qboolean G_G2TraceCollide(trace_t *tr, vec3_t start, vec3_t end, vec3_t mins, vec3_t maxs)
{
	++modelTraces;
	if (modelMiss) tr->entityNum = ENTITYNUM_NONE;
	return !modelMiss;
}
// Two slots of w_saber.c's pending damage queue.
#define MAX_SABER_VICTIMS 2
static int numVictims, victimEntityNum[MAX_SABER_VICTIMS], saberKnockbackFlags[MAX_SABER_VICTIMS];
static qboolean victimHitEffectDone[MAX_SABER_VICTIMS], dismemberDmg[MAX_SABER_VICTIMS];
static float totalDmg[MAX_SABER_VICTIMS];
static vec3_t dmgDir[MAX_SABER_VICTIMS], dmgSpot[MAX_SABER_VICTIMS];
#include "game/g_jar_saber_contact.inc"

static void Blade(bladeInfo_t *blade, float x, float y0, float y1, float z,
	float dx, float dy, float dz)
{
	memset(blade, 0, sizeof(*blade));
	blade->storageTime = level.time;
	blade->trail.lastTime = level.time - 25;
	blade->lengthMax = 40;
	VectorSet(blade->muzzlePointOld, x, y0, z);
	VectorSet(blade->muzzlePoint, x, y1, z);
	VectorSet(blade->muzzleDir, dx, dy, dz);
	VectorCopy(blade->muzzleDir, blade->muzzleDirOld);
}

static void SaberDrops(void)
{
	gentity_t actor = {0}, player = {0}, hilt = {0};
	actor.s.number = MAX_CLIENTS;
	actor.s.eType = ET_NPC;
	actor.NPC = &npc;
	actor.client = &clients[0];
	player.s.number = 1;
	player.s.eType = ET_PLAYER;
	player.client = &clients[1];
	hilt.s.number = MAX_CLIENTS + 1;
	hilt.s.weapon = WP_SABER;
	const vec3_t launch = { 2015, -13, 29 };
	// The clear point, the raised point and the owner's fallback have
	// already been chosen by the world's obstruction checks.
	const vec3_t checked[] = { {2165, -13, 29}, {2165, -13, 49}, {2011, 0, 24} };
	for (int side = 0; side < 2; ++side)
	for (int spot = 0; spot < ARRAY_LEN(checked); ++spot)
	{
		gentity_t *owner = side ? &actor : &player;
		gentity_t *blocker = side ? &player : &actor;
		owner->client->ps.saberInFlight = qtrue;
		owner->client->saberStoredIndex = hilt.s.number;
		hilt.parent = owner;
		hilt.r.ownerNum = owner->s.number;
		hilt.s.eType = ET_GENERAL;
		hilt.s.pos.trType = TR_LINEAR;
		VectorCopy(launch, hilt.s.pos.trBase);
		VectorSet(hilt.s.pos.trDelta, side ? -800 : 400, 0, 0);
		VectorCopy(checked[spot], hilt.r.currentOrigin);
		JAR_BeginSaberDrop(&hilt, owner, blocker);
		CHECK(hilt.s.pos.trType == TR_GRAVITY && hilt.s.pos.trTime == level.time);
		CHECK(VectorCompare(hilt.s.pos.trBase, checked[spot]));
		hilt.s.eType = ET_MISSILE;
		CHECK(JAR_SaberDroppedThisFrame(&hilt));
		++level.time;
		CHECK(!JAR_SaberDroppedThisFrame(&hilt));
		--level.time;
	}

	// No change to ordinary MP, player duels, possession or hand disarms.
	hilt.parent = &player;
	hilt.r.ownerNum = player.s.number;
	for (int mode = 0; mode < 6; ++mode)
	{
		campaign = mode != 0;
		authored = mode != 1;
		possessed = mode == 2;
		player.client->ps.saberInFlight = mode != 3;
		gentity_t opponent = player;
		opponent.s.number = 0;
		hilt.s.eType = ET_GENERAL;
		VectorCopy(launch, hilt.s.pos.trBase);
		JAR_BeginSaberDrop(&hilt, &player, mode == 4 ? &player : mode == 5 ? &opponent : &actor);
		hilt.s.eType = ET_MISSILE;
		CHECK(!JAR_SaberDroppedThisFrame(&hilt));
		CHECK(hilt.s.pos.trType == TR_GRAVITY && hilt.s.pos.trTime == level.time - 50);
		CHECK(VectorCompare(hilt.s.pos.trBase, launch));
	}
	memset(clients, 0, sizeof(clients));
}

static void SaberWounds(void)
{
	gentity_t *actor = &g_entities[MAX_CLIENTS], *target = &g_entities[1];
	gNPC_t second = {0};
	const int bosses[] = {CLASS_DESANN, CLASS_TAVION, CLASS_KYLE, CLASS_LUKE, CLASS_SHADOWTROOPER};
	char *names[] = {"Tavion_Scepter", "alora_dual", "alora", "rosh_dark"};
	const int finishers[] = {BOTH_STABDOWN, BOTH_STABDOWN_DUAL, BOTH_STABDOWN_STAFF,
		BOTH_LK_S_DL_S_SB_1_W};
	int clock = level.time;
	actor->s.number = MAX_CLIENTS;
	actor->s.eType = ET_NPC;
	actor->NPC = &npc;
	actor->client = &clients[0];
	actor->client->playerTeam = NPCTEAM_ENEMY;
	actor->client->ps.weapon = WP_SABER;
	target->s.number = 1;
	target->s.eType = ET_PLAYER;
	target->client = &clients[1];
	d_saberSPStyleDamage.integer = 1;

	for (int skill = 0; skill < 4; ++skill)
	{
		const int limit = 7 + skill * 4;
		g_npcspskill.integer = skill;
		for (int i = 0; i < ARRAY_LEN(bosses) + ARRAY_LEN(names); ++i)
		{
			level.time += 100;
			actor->client->NPC_class = i < ARRAY_LEN(bosses) ? bosses[i] : CLASS_REBORN;
			actor->NPC_type = i < ARRAY_LEN(bosses) ? NULL : names[i - ARRAY_LEN(bosses)];
			CHECK(JAR_CampaignSaberWound(actor, target, 2) == 2);
			level.time += 25;
			CHECK(JAR_CampaignSaberWound(actor, target, 80) == limit - 2);
			level.time += 22;
			CHECK(!JAR_CampaignSaberWound(actor, target, 80));
			++level.time;
			CHECK(JAR_CampaignSaberWound(actor, target, 80) == limit);
		}
		actor->NPC_type = "RebornFencer";
		level.time += 50;
		CHECK(JAR_CampaignSaberWound(actor, target, 80) == (skill < 3 ? 30 + 10 * skill : 80));
	}
	g_npcspskill.integer = 0;
	actor->NPC_type = "tavion_scepter";
	level.time += 50;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 7);
	target->s.number = 2;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 7);
	target->s.number = 1;
	CHECK(!JAR_CampaignSaberWound(actor, target, 80));
	actor->NPC = &second;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 7);
	actor->NPC = &npc;
	target->client->respawnTime = ++level.time;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 7);
	target->client->respawnTime = 0;

	// Check both limits independently. A seat outside the campaign or
	// the live server keeps ordinary damage and spends no wound budget.
	CHECK(ARRAY_LEN(npc.jarSaberWound) == JAR_CS_PLAYERS);
	const int capacity = level.maxclients;
	level.maxclients = MAX_CLIENTS;
	for (int seat = -1; seat < MAX_CLIENTS; ++seat)
	{
		if (seat >= 0 && seat < JAR_CS_PLAYERS) continue;
		target->s.number = seat;
		CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	}
	target->s.number = JAR_CS_PLAYERS - 1;
	level.maxclients = JAR_CS_PLAYERS - 1;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	level.maxclients = capacity;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 7);
	target->s.number = 1;
	CHECK(!JAR_CampaignSaberWound(actor, target, 80));

	// Each control hits the already exhausted slot, with damage intact.
	for (int i = 0; i < ARRAY_LEN(finishers); ++i)
	{
		actor->client->ps.torsoAnim = finishers[i];
		CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	}
	actor->client->ps.torsoAnim = 0;
	// A launched hilt can enter the blade and proximity paths in either
	// order. Reversing the two hits cannot buy the throw another 30.
	gentity_t *hilt = &g_entities[MAX_CLIENTS + 2];
	actor->client->ps.saberEntityNum = MAX_CLIENTS + 2;
	actor->client->ps.saberInFlight = qtrue;
	hilt->inuse = hilt->s.saberInFlight = qtrue;
	CHECK(!JAR_CampaignSafeReturn(actor, target, 0));
	level.time += 50;
	CHECK(JAR_CampaignSaberWound(actor, target, 2) == 2);
	CHECK(JAR_CampaignSaberWound(actor, target, 30) == 5);
	level.time += 50;
	CHECK(JAR_CampaignSaberWound(actor, target, 30) == 7);
	CHECK(!JAR_CampaignSaberWound(actor, target, 78));
	hilt->s.saberInFlight = qfalse;
	CHECK(JAR_CampaignSafeReturn(actor, target, 0));
	CHECK(!JAR_CampaignSafeReturn(actor, target, 1));
	// The owner's other saber remains a held cut during a throw or
	// disarm, regardless of what the player in slot zero is doing.
	for (int k = 0; k < 2; ++k)
	{
		gentity_t *user = k ? target : actor;
		gentity_t *victim = k ? actor : target;
		playerState_t saved = user->client->ps;
		playerState_t *ps = &user->client->ps;
		char model = user->client->saber[1].model[0];
		user->client->saber[1].model[0] = 'x';
		ps->saberInFlight = qtrue;
		ps->weapon = WP_SABER;
		ps->saberEntityNum = MAX_CLIENTS + 2;
		CHECK(!JAR_HeldCampaignOffhand(user, 0, victim, ENTITYNUM_WORLD));
		CHECK(JAR_HeldCampaignOffhand(user, 1, victim, ENTITYNUM_WORLD));
		ps->saberEntityNum = 0;
		CHECK(JAR_HeldCampaignOffhand(user, 1, NULL, victim->s.number));
		CHECK(!JAR_HeldCampaignOffhand(user, 1, NULL, ENTITYNUM_NONE));
		ps->saberHolstered = 1;
		CHECK(!JAR_HeldCampaignOffhand(user, 1, victim, ENTITYNUM_WORLD));
		ps->saberHolstered = 0;
		ps->brokenLimbs = 1 << BROKENLIMB_LARM;
		CHECK(!JAR_HeldCampaignOffhand(user, 1, victim, ENTITYNUM_WORLD));
		ps->brokenLimbs = 0;
		campaign = qfalse;
		CHECK(!JAR_HeldCampaignOffhand(user, 1, victim, ENTITYNUM_WORLD));
		campaign = qtrue;
		user->client->saber[1].model[0] = model;
		*ps = saved;
	}
	actor->client->saber[0].saberFlags |= SFL_RETURN_DAMAGE;
	CHECK(!JAR_CampaignSafeReturn(actor, target, 0));
	actor->client->saber[0].saberFlags &= ~SFL_RETURN_DAMAGE;
	campaign = qfalse;
	CHECK(!JAR_CampaignSafeReturn(actor, target, 0));
	CHECK(JAR_CampaignSaberWound(actor, target, 78) == 78);
	campaign = qtrue;
	actor->s.eType = ET_PLAYER;
	CHECK(!JAR_CampaignSafeReturn(actor, target, 0));
	actor->s.eType = ET_NPC;
	actor->client->ps.saberEntityNum = 0;
	CHECK(!JAR_CampaignSafeReturn(actor, target, 0));
	actor->client->ps.saberInFlight = qfalse;
	memset(hilt, 0, sizeof(*hilt));
	g_saberRealisticCombat.integer = 1;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	g_saberRealisticCombat.integer = d_saberSPStyleDamage.integer = 0;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	d_saberSPStyleDamage.integer = 1;
	actor->client->playerTeam = NPCTEAM_PLAYER;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	actor->client->playerTeam = NPCTEAM_ENEMY;
	actor->s.eType = ET_PLAYER;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	actor->s.eType = ET_NPC;
	target->s.eType = ET_NPC;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	target->s.eType = ET_PLAYER;
	target->s.number = level.maxclients;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	target->s.number = 1;
	possessed = qtrue;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	possessed = qfalse;
	campaign = qfalse;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	campaign = qtrue;
	authored = qfalse;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 80);
	authored = qtrue;
	CHECK(!JAR_CampaignSaberWound(actor, target, 80));
	// Same 300 ms of continuous contact under the server's integer clocks.
	for (int fps = 20; fps <= 60; fps += 20)
	{
		int sum = 0, start = level.time + 100;
		for (int frame = 0; frame < fps * 3 / 10; ++frame)
		{
			level.time = start + frame * (1000 / fps);
			sum += JAR_CampaignSaberWound(actor, target, 90);
		}
		CHECK(sum == 6 * 7);
	}
	// An older world clock must not inherit the later wound.
	level.time = clock;
	CHECK(JAR_CampaignSaberWound(actor, target, 80) == 7);
	memset(actor, 0, sizeof(*actor));
	memset(target, 0, sizeof(*target));
	memset(clients, 0, sizeof(clients));
	memset(&npc, 0, sizeof(npc));
	d_saberSPStyleDamage.integer = 0;
}

static void TurnedJedi(void)
{
	gentity_t *jedi = &g_entities[MAX_CLIENTS];
	enum { HOSTILE, ALLY, OTHER_CLASS, NONPARTY, CHARMED, RUNTIME, POSSESSED, SCENE, DROID, INELIGIBLE, FFA, NPC_PAIR, CASES };
	for (int seat = 0; seat < level.maxclients; ++seat)
	{
		gentity_t *player = &g_entities[seat];
		for (int test = HOSTILE; test < CASES; ++test)
		{
			memset(jedi, 0, sizeof(*jedi));
			memset(player, 0, sizeof(*player));
			memset(clients, 0, sizeof(clients));
			memset(&npc, 0, sizeof(npc));
			jedi->s.number = MAX_CLIENTS;
			jedi->s.eType = ET_NPC;
			jedi->inuse = player->inuse = qtrue;
			jedi->health = 100;
			jedi->NPC = &npc;
			jedi->client = &clients[0];
			jedi->client->NPC_class = test == OTHER_CLASS ? CLASS_STORMTROOPER : CLASS_JEDI;
			jedi->client->playerTeam = NPCTEAM_PLAYER;
			jedi->client->enemyTeam = test == ALLY ? NPCTEAM_ENEMY : NPCTEAM_PLAYER;
			jedi->client->ps.weapon = WP_SABER;
			npc.charmedTime = test == CHARMED ? level.time + 10 : 0;
			npc.droidCombat = test == DROID;
			player->s.number = seat;
			player->s.eType = test == NPC_PAIR ? ET_NPC : ET_PLAYER;
			player->client = &clients[1];
			player->client->playerTeam = NPCTEAM_PLAYER;
			player->client->pers.connected = test == NONPARTY ? CON_DISCONNECTED : CON_CONNECTED;
			player->health = test == INELIGIBLE ? 0 : 100;
			authored = test != RUNTIME;
			possessed = test == POSSESSED;
			scene = test == SCENE;
			campaign = test != FFA;
			d_saberSPStyleDamage.integer = 1;
			g_npcspskill.integer = 1;
			CHECK(JAR_SaberAllies(jedi, player) == (test != HOSTILE));
			CHECK(JAR_SaberAllies(player, jedi) == (test != HOSTILE));
			CHECK(JAR_OpposingSaberPair(jedi, player) == (test == HOSTILE));
			CHECK(JAR_OpposingSaberPair(player, jedi) == (test == HOSTILE));
			CHECK(JAR_CampaignSaberWound(jedi, player, 90) == (test == HOSTILE ? 40 : 90));
			CHECK(JAR_CampaignSaberWound(jedi, player, 2) == (test == HOSTILE ? 0 : 2));
			CHECK(JAR_CampaignSaberWound(player, jedi, 90) == 90);
			jedi->client->ps.saberEntityNum = MAX_CLIENTS + 2;
			jedi->client->ps.saberInFlight = qtrue;
			g_entities[MAX_CLIENTS + 2].inuse = qtrue;
			CHECK(JAR_CampaignSafeReturn(jedi, player, 0) == (test == HOSTILE));
			CHECK(!JAR_CampaignSafeReturn(jedi, player, 1));
			g_entities[MAX_CLIENTS + 2].inuse = qfalse;
		}
		memset(player, 0, sizeof(*player));
	}
	memset(jedi, 0, sizeof(*jedi));
	memset(clients, 0, sizeof(clients));
	memset(&npc, 0, sizeof(npc));
	possessed = scene = qfalse;
	campaign = authored = qtrue;
	d_saberSPStyleDamage.integer = g_npcspskill.integer = 0;
}

static void Crossings(void)
{
	gclient_t *defender = &clients[1];
	bladeInfo_t cut;
	jarBladeContact_t hit;
	saberInfo_t *guard = defender->saber;
	guard->model[0] = 'a';
	guard->numBlades = 1;
	Blade(&cut, 0, -24, 24, 20, 1, 0, 0);
	Blade(&guard->blade[0], 24, 0, 0, 0, 0, 0, 1);
	CHECK(JAR_BladeContact(&cut, defender, &hit));
	CHECK(fabsf(hit.time - 1.0f/3) < 0.005f);
	CHECK(fabsf(hit.position[0] - 24) < 0.01f && fabsf(hit.position[1] + 4) < 0.1f);
	CHECK(hit.motion[0][1] == 48 && hit.axis[1][2] == 1 && fabsf(hit.normal[1] + 1) < .00001f);
	// Overlapping swept faces, but always moving 16 units apart.
	Blade(&guard->blade[0], 24, -8, 40, 0, 0, 0, 1);
	CHECK(!JAR_BladeContact(&cut, defender, &hit));
	// A later slot can meet the cut first. Respect staff and offhand toggles.
	Blade(&guard->blade[0], 24, 17, 17, 0, 0, 0, 1);
	Blade(&guard->blade[1], 24, 0, 0, 0, 0, 0, 1);
	guard->numBlades = 2;
	CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.blade == 1);
	defender->ps.saberHolstered = 1;
	CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.blade == 0);
	guard->numBlades = 1;
	guard[1].model[0] = 'b';
	guard[1].numBlades = 1;
	guard[1].blade[0] = guard->blade[1];
	CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.saber == 0);
	defender->ps.saberHolstered = 0;
	CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.saber == 1);
	// A valid offhand still guards when the primary sample goes stale.
	guard->blade[0].storageTime -= 101;
	CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.saber == 1);
	guard->blade[0].storageTime = level.time;
	defender->ps.brokenLimbs = (1 << BROKENLIMB_LARM);
	CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.saber == 0);
	defender->ps.brokenLimbs = 0;
	guard[1].model[0] = 0;
	guard->blade[0].storageTime -= 101;
	CHECK(!JAR_BladeContact(&cut, defender, &hit) && !hit.passedGuard);
	guard->blade[0].storageTime = level.time+1;
	CHECK(!JAR_BladeContact(&cut, defender, &hit));
	// A first or post-teleport sample cannot sweep through the old pose.
	Blade(&guard->blade[0], 24, 0, 0, 0, 0, 0, 1);
	cut.trail.lastTime = 0;
	CHECK(!JAR_BladeContact(&cut, defender, &hit));
	Blade(&cut, 0, -200, 24, 20, 1, 0, 0);
	CHECK(!JAR_BladeContact(&cut, defender, &hit));
	// Rotation drives the impact even when the hilt never moves.
	Blade(&cut, 0, 0, 0, 20, 0, 1, 0);
	VectorSet(cut.muzzleDirOld, 1, 0, 0);
	CHECK(JAR_BladeContact(&cut, defender, &hit));
	CHECK(!hit.time && !hit.motion[0][0] && fabsf(hit.motion[0][1] - 12*M_PI) < .001f);
	// There is no reliable sweep plane for a half-turn between poses.
	VectorSet(cut.muzzleDir, -1, 0, 0);
	CHECK(!JAR_BladeContact(&cut, defender, &hit));
	// Parallel static blades should yield a finite contact and a usable normal.
	Blade(&cut, 0, 0, 0, 20, 1, 0, 0);
	Blade(&guard->blade[0], 20, 0, 0, 20, 1, 0, 0);
	CHECK(JAR_BladeContact(&cut, defender, &hit) && VectorLengthSquared(hit.normal) > .99f);
	Blade(&guard->blade[0], 20, 9, 9, 20, 1, 0, 0);
	CHECK(!JAR_BladeContact(&cut, defender, &hit) && !hit.passedGuard);
	g_npcspskill.integer = 1;
	CHECK(JAR_BladeContact(&cut, defender, &hit));
	g_saberRealisticCombat.integer = 1;
	CHECK(!JAR_BladeContact(&cut, defender, &hit) && hit.passedGuard);
	g_saberRealisticCombat.integer = g_npcspskill.integer = 0;
}

static void BladeSurfaces(void)
{
	const int full = MASK_PLAYERSOLID | MASK_SHOT | CONTENTS_LIGHTSABER;
	const int story = CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_CORPSE |
		CONTENTS_TERRAIN | CONTENTS_SHOTCLIP | CONTENTS_LIGHTSABER;
	const int restricted[] = { 0, CONTENTS_LIGHTSABER, MASK_SHOT, MASK_SOLID };
	campaign = qfalse;
	CHECK(JAR_SaberTraceMask(full) == full);
	campaign = qtrue;
	CHECK(JAR_SaberTraceMask(full) == story);
	// Korriban encloses its two saber targets in a movement-only brush.
	CHECK(!(JAR_SaberTraceMask(full) & CONTENTS_PLAYERCLIP));
	CHECK(JAR_SaberTraceMask(full) & (CONTENTS_PLAYERCLIP | CONTENTS_SHOTCLIP));
	CHECK(JAR_SaberTraceMask(full) & CONTENTS_SOLID);
	CHECK(JAR_SaberTraceMask(full) & CONTENTS_SHOTCLIP);
	for (int i = 0; i < ARRAY_LEN(restricted); ++i)
		CHECK(JAR_SaberTraceMask(restricted[i]) == restricted[i]);
}

static void FastSweeps(void)
{
	const vec3_t start = {13, -26, 52};
	const vec3_t directions[] = {{1, 0, 0}, {0, -1, 0}, {0, .6f, -.8f}, {-.8f, 0, .6f}};
	const float distances[] = {0, 4, 12, 16, 17, 24, 32, 48, 64};
	for (int active = 0; active <= 1; ++active)
	for (int thrown = 0; thrown <= 1; ++thrown)
	for (int n = 0; n < ARRAY_LEN(directions); ++n)
	for (int i = 0; i < ARRAY_LEN(distances); ++i)
	{
		vec3_t end, result, expected, direction;
		campaign = active;
		VectorMA(start, distances[i], directions[n], end);
		VectorSubtract(end, start, direction);
		VectorNormalize(direction);
		VectorMA(start, 16, direction, expected);
		JAR_SaberTraceEnd(start, end, 16, thrown, result);
		if (active && !thrown && distances[i] > 16)
			CHECK(VectorCompare(result, end));
		else
			CHECK(VectorCompare(result, expected) || (active && !thrown &&
				distances[i] == 16 && Distance(result, end) < .0001f));
	}
	campaign = qtrue;
}

static void BladeHistory(void)
{
	gclient_t actor = {0}, defender = {0};
	bladeInfo_t cut, *guard = &defender.saber[0].blade[0];
	jarBladeContact_t hit;
	vec3_t end = { 40, 24, 20 };
	defender.saber[0].model[0] = 's';
	defender.saber[0].numBlades = 1;
	Blade(guard, 24, 0, 0, 0, 0, 0, 1);
	const int previous = level.previousTime;
	const int delays[] = { 25, 50, 100, 101, 0, -25 };
	for (int i = 0; i < ARRAY_LEN(delays); ++i)
	{
		level.previousTime = actor.lastSaberStorageTime = level.time - delays[i];
		CHECK(JAR_SaberPreviousFrame(&actor) == (delays[i] > 0 && delays[i] <= 100));
	}

	// The same displacement in a late frame is a valid cut. A missing
	// actor update, a new occupant, or a teleport breaks both histories.
	level.previousTime = level.time - 50;
	enum { Cut, Teleport, Caught, Skipped, Respawn, LockPose, Inactive, Cases };
	for (int i = Cut; i < Cases; ++i)
	{
		Blade(&cut, 0, -24, 24, 20, 1, 0, 0);
		cut.storageTime = cut.trail.lastTime = actor.lastSaberStorageTime = level.previousTime;
		if (i == Caught) VectorSet(cut.muzzleDirOld, 0, 1, 0);
		VectorCopy(cut.muzzlePointOld, cut.trail.base);
		VectorMA(cut.trail.base, 40, cut.muzzleDirOld, cut.trail.tip);
		actor.ps.eFlags = i == Teleport ? EF_TELEPORT_BIT : 0;
		actor.lastSaberInFlight = i == Caught;
		if (i == Skipped) actor.lastSaberStorageTime -= 25;
		if (i == Respawn) actor.lastSaberStorageTime = 0;
		if (i == LockPose || i == Inactive) cut.storageTime -= 25;
		if (i == Inactive) cut.trail.lastTime -= 25;
		const qboolean live = JAR_SaberPreviousFrame(&actor) && !JAR_SaberReturned(&actor);
		CHECK(JAR_ResetBladeTrail(&cut, end, live) == (i != Cut));
		CHECK(cut.trail.base[1] == (i == Cut ? -24 : 24) && cut.trail.tip[1] == cut.trail.base[1]);
		CHECK(cut.muzzlePointOld[1] == cut.trail.base[1] && cut.muzzleDirOld[0] == 1);
		cut.storageTime = level.time;
		CHECK(JAR_BladeContact(&cut, &defender, &hit) == (i == Cut));
	}
	actor.ps.saberInFlight = qtrue;
	CHECK(!JAR_SaberReturned(&actor));
	actor.lastSaberInFlight = qtrue;
	CHECK(!JAR_SaberReturned(&actor));

	// Attackers are processed in entity order. The defender can move
	// between samples before its saber box is relinked at the new pose.
	Blade(&cut, 0, -24, 24, 20, 1, 0, 0);
	guard->storageTime = defender.lastSaberStorageTime = level.previousTime;
	CHECK(JAR_BladeContact(&cut, &defender, &hit));
	guard->storageTime -= 25;
	CHECK(!JAR_BladeContact(&cut, &defender, &hit));
	guard->storageTime = level.previousTime;
	defender.ps.eFlags ^= EF_TELEPORT_BIT;
	CHECK(!JAR_BladeContact(&cut, &defender, &hit) && !hit.passedGuard);
	defender.lastSaberTeleportBit = EF_TELEPORT_BIT;
	guard->storageTime = level.time;
	CHECK(JAR_BladeContact(&cut, &defender, &hit));
	level.previousTime = previous;
}

static void InitialOverlap(void)
{
	// The angled blade is already touching the cut. A vertical blade
	// seven units away is inside the same reach but has a different recoil.
	gclient_t *defender = &clients[1];
	bladeInfo_t cut, direct, nearBlade;
	jarBladeContact_t hit;
	playerState_t attacker = {0};
	attacker.saberMove = LS_A_TL2BR;
	Blade(&cut, 0, -12, 12, 12, 1, 0, 0);
	Blade(&direct, 32, -24, -24, 0, 0, .70710678f, .70710678f);
	Blade(&nearBlade, 32, -5, -5, 0, 0, 0, 1);
	for (int dual = 0; dual < 2; ++dual)
	{
		memset(defender, 0, sizeof(*defender));
		saberInfo_t *hilt = defender->saber;
		hilt[0].model[0] = 'a';
		hilt[0].numBlades = dual ? 1 : 2;
		if (dual) hilt[1] = hilt[0];
		bladeInfo_t *first = &hilt[0].blade[0];
		bladeInfo_t *second = dual ? &hilt[1].blade[0] : &hilt[0].blade[1];
		for (int swap = 0; swap < 2; ++swap)
		{
			*first = swap ? direct : nearBlade;
			*second = swap ? nearBlade : direct;
			CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.time == 0);
			CHECK(&hilt[hit.saber].blade[hit.blade] == (swap ? first : second));
			CHECK(JAR_SaberRebound(&attacker, hit.motion[0], hit.axis[1]) == LS_D1_TR);
		}
		*first = *second = nearBlade;
		CHECK(JAR_BladeContact(&cut, defender, &hit) && hit.saber == 0 && hit.blade == 0);
		Blade(second, 32, -7, -7, 0, 0, 0, 1);
		CHECK(JAR_BladeContact(&cut, defender, &hit) && &hilt[hit.saber].blade[hit.blade] == second);
	}
}

static void SwingArcs(void)
{
	// A horizontal cut rotates through a vertical defender. Solve for
	// first contact against the blade interior or its rounded tip.
	gclient_t *defender = &clients[1];
	memset(defender, 0, sizeof(*defender));
	defender->saber[0].model[0] = 'a';
	defender->saber[0].numBlades = 1;
	const float reach = 8, length = 40;
	for (int degrees = 15; degrees <= 150; degrees += 15)
	{
		const float arc = degrees * M_PI/180, half = arc/2;
		bladeInfo_t cut;
		Blade(&cut, 0, 0, 0, 20, cosf(half), sinf(half), 0);
		VectorSet(cut.muzzleDirOld, cosf(half), -sinf(half), 0);
		for (float r = 19.75f; r < 50; r += 2)
		{
			jarBladeContact_t hit;
			Blade(&defender->saber[0].blade[0], r, 0, 0, 0, 0, 0, 1);
			const qboolean contact = JAR_BladeContact(&cut, defender, &hit);
			CHECK(contact == (r < length + reach));
			if (!contact) continue;
			const float angle = r*r < length*length + reach*reach ? asinf(reach/r) :
				acosf((r*r + length*length - reach*reach)/(2*length*r));
			const float time = fmaxf(0, (half - angle)/arc);
			CHECK(fabsf(hit.time - time) < .0025f);
			CHECK(fabsf(DotProduct(hit.motion[0], hit.axis[0])) < .001f);
			CHECK(hit.motion[0][1] > 0);
		}
	}
}

static void GrazingCuts(void)
{
	// Close the guard by just 0.01 unit between two otherwise clear
	// samples. For a translating or rotating tip and a vertical opponent,
	// the first touch has a closed-form time. Keep the near misses clear.
	gclient_t *defender = &clients[1];
	memset(defender, 0, sizeof(*defender));
	defender->saber[0].model[0] = 'a';
	defender->saber[0].numBlades = 1;
	for (int mode = 0; mode < 4; ++mode)
	{
		const float reach = 6 + 2*mode;
		g_saberRealisticCombat.integer = !mode;
		g_npcspskill.integer = mode ? mode - 1 : 0;
		for (int kind = 0; kind < 2; ++kind)
		for (int step = 1; step <= 11; ++step)
		{
			const float phase = step/12.0f, arc = M_PI*0.75f;
			bladeInfo_t cut;
			if (kind)
			{
				Blade(&cut, 0, 0, 0, 20, cosf(arc*(1-phase)), sinf(arc*(1-phase)), 0);
				VectorSet(cut.muzzleDirOld, cosf(arc*phase), -sinf(arc*phase), 0);
			}
			else
				Blade(&cut, 0, -45*phase, 45*(1-phase), 20, 1, 0, 0);
			const float r = 40 + reach - 0.01f;
			const float angle = acosf((r*r + 40*40 - reach*reach)/(80*r));
			const float offset = sqrtf(reach*reach - (r - 40)*(r - 40));
			jarBladeContact_t hit;
			Blade(&defender->saber[0].blade[0], r, 0, 0, 0, 0, 0, 1);
			CHECK(JAR_BladeContact(&cut, defender, &hit));
			CHECK(fabsf(hit.time - (phase - (kind ? angle/arc : offset/45))) < .001f);
			CHECK(hit.motion[0][1] > 0 && fabsf(hit.axis[0][2]) < .001f);
			Blade(&defender->saber[0].blade[0], r + .02f, 0, 0, 0, 0, 0, 1);
			CHECK(!JAR_BladeContact(&cut, defender, &hit));
		}
	}
	g_saberRealisticCombat.integer = g_npcspskill.integer = 0;
}

static void MissileGuardDirections(void)
{
	for (int jedi = 0; jedi <= 1; ++jedi)
	{
		gentity_t *self = &g_entities[jedi ? MAX_CLIENTS : 1];
		memset(self, 0, sizeof(*self));
		memset(clients, 0, sizeof(clients));
		memset(&npc, 0, sizeof(npc));
		self->inuse = qtrue;
		self->health = 100;
		self->s.number = jedi ? MAX_CLIENTS : 1;
		self->s.eType = jedi ? ET_NPC : ET_PLAYER;
		self->NPC = jedi ? &npc : NULL;
		self->client = &clients[0];
		self->client->pers.connected = CON_CONNECTED;
		playerState_t *ps = &self->client->ps;
		ps->weapon = WP_SABER;
		ps->origin[2] = 0.4f;
		vec3_t point;
		for (int eye = 12; eye <= 26; eye += 14)
		for (int side = -1; side <= 1; side += 2)
		{
			ps->viewheight = eye;
			const float z = ps->origin[2] + eye;
			VectorSet(point, 30, -6 * side, z - 3);
			CHECK(JAR_CampaignMissileGuard(self, point) == BLOCKED_TOP_PROJ);
			point[2] = z - 5;
			CHECK(JAR_CampaignMissileGuard(self, point) ==
				(side > 0 ? BLOCKED_UPPER_RIGHT_PROJ : BLOCKED_UPPER_LEFT_PROJ));
			point[1] = 0;
			point[2] = z - 21;
			CHECK(JAR_CampaignMissileGuard(self, point) == BLOCKED_TOP_PROJ);
			point[1] = -6 * side;
			point[2] = z - 22;
			CHECK(JAR_CampaignMissileGuard(self, point) ==
				(side > 0 ? BLOCKED_LOWER_RIGHT_PROJ : BLOCKED_LOWER_LEFT_PROJ));
		}
		scene = qtrue;
		CHECK(JAR_CampaignMissileGuard(self, point) == BLOCKED_NONE);
		scene = campaign = qfalse;
		CHECK(JAR_CampaignMissileGuard(self, point) == BLOCKED_NONE);
		campaign = qtrue;
		ps->duelInProgress = qtrue;
		CHECK(JAR_CampaignMissileGuard(self, point) == BLOCKED_NONE);
		ps->duelInProgress = qfalse;
		if (jedi) authored = qfalse;
		else self->r.svFlags |= SVF_BOT;
		CHECK(JAR_CampaignMissileGuard(self, point) == BLOCKED_NONE);
		authored = qtrue;
		memset(self, 0, sizeof(*self));
	}
	memset(clients, 0, sizeof(clients));
}

static void Directions(void)
{
	playerState_t ps = {0};
	ps.saberMove = LS_A_TL2BR;
	saberMoveData[LS_A_TL2BR].startQuad = Q_TL;
	const vec3_t axis = { 1, 0, 0 };
	const int moves[3][3] = { {LS_D1_BL, LS_D1_B_, LS_D1_BR},
		{LS_D1__L, LS_D1_T_, LS_D1__R}, {LS_D1_TL, LS_D1_T_, LS_D1_TR} };
	for (int y = -1; y <= 1; ++y)
	for (int z = -1; z <= 1; ++z)
	{
		const vec3_t motion = { 1, y, -z };
		ps.viewangles[YAW] = 0;
		CHECK(JAR_SaberRebound(&ps, motion, axis) == moves[z+1][y+1]);
		ps.viewangles[YAW] = 180;
		CHECK(JAR_SaberRebound(&ps, motion, axis) == moves[z+1][1-y]);
	}
	// A sliding cut has zero projection across the opposing blade. SP
	// uses the top deflection when neither side has a direction. Rounding
	// a diagonal unit vector must not introduce a sideways reaction.
	for (int x = -1; x <= 1; ++x)
	for (int y = -1; y <= 1; ++y)
	for (int z = -1; z <= 1; ++z)
	{
		vec3_t blade = { x, y, z };
		if (!VectorNormalize(blade)) continue;
		for (int forward = -1; forward <= 1; forward += 2)
		{
			const vec3_t along = { forward*x, forward*y, forward*z };
			for (int yaw = 0; yaw < 360; yaw += 45)
			{
				ps.viewangles[YAW] = yaw;
				CHECK(JAR_SaberRebound(&ps, along, blade) == LS_D1_T_);
			}
		}
	}
	ps.viewangles[YAW] = 0;
	// Slight but measurable travel across the blade still picks a side.
	const vec3_t right = {1, .002f, 0}, left = {1, -.002f, 0};
	CHECK(JAR_SaberRebound(&ps, right, axis) == LS_D1__R);
	CHECK(JAR_SaberRebound(&ps, left, axis) == LS_D1__L);
	const vec3_t perpendicular = {0, 1, 0}, still = {0};
	CHECK(JAR_SaberRebound(&ps, perpendicular, axis) == LS_B1_TL);
	CHECK(JAR_SaberRebound(&ps, still, axis) == LS_B1_TL);
	ps.viewangles[YAW] = 0;
	for (int eye = 12; eye <= 26; eye += 14)
	{
		ps.viewheight = eye;
		vec3_t point = { 30, 6, eye - 4 };
		CHECK(JAR_SaberGuard(&ps, point) == LS_PARRY_UP);
		point[2] = eye - 5;
		CHECK(JAR_SaberGuard(&ps, point) == LS_PARRY_UL);
		point[1] *= -1;
		CHECK(JAR_SaberGuard(&ps, point) == LS_PARRY_UR);
		point[2] = eye - 22;
		CHECK(JAR_SaberGuard(&ps, point) == LS_PARRY_LR);
		point[1] *= -1;
		CHECK(JAR_SaberGuard(&ps, point) == LS_PARRY_LL);
	}
	// SP compares a float rightdot against decimal double constants.
	// The closest floats above each cutoff are already side parries.
	for (int sign = -1; sign <= 1; sign += 2)
	{
		const int upper = sign > 0 ? LS_PARRY_UL : LS_PARRY_UR;
		const int lower = sign > 0 ? LS_PARRY_LL : LS_PARRY_LR;
		ps.viewheight = DEFAULT_VIEWHEIGHT;
		ps.origin[2] = 0;
		for (int high = 0; high <= 1; ++high)
		{
			const float y = high ? 3 : 1;
			vec3_t point = { high ? 9.539392f : 9.949874f, sign * y, ps.viewheight - (high ? 0 : 8) };
			CHECK(JAR_SaberGuard(&ps, point) == upper);
			point[1] = sign * (y - .00001f);
			CHECK(JAR_SaberGuard(&ps, point) == LS_PARRY_UP);
			point[1] = sign * (y + .00001f);
			CHECK(JAR_SaberGuard(&ps, point) == upper);
		}

		// Compute the world eye before taking the height difference, even
		// when the actor stands at a fractional map coordinate.
		ps.origin[2] = .4f;
		const float eye = ps.origin[2] + ps.viewheight;
		vec3_t edge = { 30, 6 * sign, eye - 5 };
		CHECK(JAR_SaberGuard(&ps, edge) == upper);
		edge[2] += .00001f;
		CHECK(JAR_SaberGuard(&ps, edge) == LS_PARRY_UP);
		edge[2] = eye - 22;
		CHECK(JAR_SaberGuard(&ps, edge) == lower);
		edge[2] += .00001f;
		CHECK(JAR_SaberGuard(&ps, edge) == upper);
	}
}

// A vertical plane between the two actors. Only a confirmed impact
// should ask whether the point can be reached from each side.
static int barrierQueries, barrierEntity;
static float barrierX, barrierHeight[2];
static void BarrierTrace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	CHECK(!mins && !maxs && !capsule && !lod && flags == JAR_TRACE_SABER_BARRIERS);
	CHECK(mask == (MASK_SOLID | CONTENTS_SHOTCLIP));
	CHECK(pass == MAX_CLIENTS || pass == 1);
	CHECK(start[0] == (pass == 1 ? 48 : 0));
	barrierHeight[pass == 1] = start[2];
	++barrierQueries;
	memset(tr, 0, sizeof(*tr));
	tr->fraction = 1;
	tr->entityNum = ENTITYNUM_NONE;
	if (start[0] == barrierX)
		tr->startsolid = qtrue;
	else if ((start[0] - barrierX) * (end[0] - barrierX) < 0)
	{
		tr->fraction = (barrierX - start[0]) / (end[0] - start[0]);
		tr->entityNum = barrierEntity;
	}
}

static void BladeBarriers(void)
{
	gameImport_t imports = {0}, *saved = trap;
	trap = &imports;
	trap->Trace = BarrierTrace;
	gentity_t a = {0}, d = {0};
	memset(clients, 0, sizeof(clients));
	a.client = &clients[0];
	a.s.number = MAX_CLIENTS;
	d.client = &clients[1];
	d.s.number = 1;
	VectorSet(a.client->ps.origin, 0, 0, 24);
	VectorSet(d.client->ps.origin, 48, 0, 24);
	a.client->ps.viewheight = 12;
	d.client->ps.viewheight = 26;
	trace_t hit = {0};
	hit.entityNum = d.s.number;
	VectorSet(hit.endpos, 32, 0, 44);
	barrierQueries = 0;
	barrierEntity = ENTITYNUM_WORLD;
	barrierX = 12;
	campaign = qfalse;
	CHECK(!JAR_SaberObstructed(&a, 0, &hit, NULL));
	campaign = qtrue;
	a.client->ps.saberInFlight = 1;
	CHECK(!JAR_SaberObstructed(&a, 0, &hit, NULL) && !barrierQueries);
	CHECK(JAR_SaberObstructed(&a, 1, &hit, NULL) && barrierQueries == 1);
	a.client->ps.saberInFlight = 0;
	// A shield or door can take the cut. It still protects the body
	// behind it, even when the hand animation crossed the surface.
	a.client->saber[0].blade[0].muzzlePoint[0] = 16;
	barrierEntity = 95;
	CHECK(JAR_SaberObstructed(&a, 0, &hit, NULL) && barrierHeight[0] == 36);
	hit.entityNum = barrierEntity;
	CHECK(!JAR_SaberObstructed(&a, 0, &hit, NULL));
	hit.entityNum = d.s.number;
	hit.endpos[0] = 8;
	CHECK(!JAR_SaberObstructed(&a, 0, &hit, NULL));
	hit.entityNum = a.s.number;
	CHECK(JAR_SaberObstructed(&d, 0, &hit, NULL) && barrierHeight[1] == 44);
	barrierX = 0;
	hit.entityNum = d.s.number;
	CHECK(JAR_SaberObstructed(&a, 0, &hit, NULL));

	// The attacking cut reaches this parry but the defending blade
	// projects through a wall. Both stances must reach the meeting point.
	barrierX = 40;
	barrierEntity = ENTITYNUM_WORLD;
	hit.entityNum = 91;
	bladeInfo_t cut;
	jarBladeContact_t contact;
	d.client->saber[0].model[0] = 'a';
	d.client->saber[0].numBlades = 1;
	Blade(&cut, 0, -24, 24, 32, 1, 0, 0);
	Blade(&d.client->saber[0].blade[0], 24, 0, 0, 0, 0, 0, 1);
	CHECK(JAR_BladeContact(&cut, d.client, &contact));
	VectorCopy(contact.position, hit.endpos);
	CHECK(JAR_SaberObstructed(&a, 0, &hit, &d));
	CHECK(barrierHeight[0] == 32 && barrierHeight[1] == 32);
	d.client->ps.saberInFlight = 1;
	CHECK(!JAR_SaberObstructed(&a, 0, &hit, &d));
	d.client->ps.saberInFlight = 0;
	barrierX = 50;
	hit.endpos[2] = 10;
	CHECK(!JAR_SaberObstructed(&a, 0, &hit, &d));
	CHECK(barrierHeight[0] == 24 && barrierHeight[1] == 24);
	trap = saved;
}

static void UncoveredBody(gentity_t *a, gentity_t *d)
{
	static gameImport_t imports;
	trap = &imports;
	trap->Trace = BodyTrace;
	gentity_t *box = &g_entities[d->client->ps.saberEntityNum];
	box->inuse = d->inuse = d->takedamage = qtrue;
	box->r.contents = CONTENTS_LIGHTSABER;
	box->r.ownerNum = d->s.number;
	trace_t tr = {0};
	tr.entityNum = d->client->ps.saberEntityNum;
	tr.fraction = .5f;
	CHECK(JAR_SaberTraceOwner(&tr) == d && JAR_SaberExchange(a, d, 1, 0));
	campaign = qfalse;
	CHECK(!JAR_SaberExchange(a, d, 1, 0));
	campaign = qtrue;

	// The cut crosses an empty corner of a diagonal blade's box.
	jarBladeContact_t hit;
	bladeInfo_t cut;
	Blade(&cut, 0, 0, 0, 12, 1, 0, 0);
	d->client->saber[0].model[0] = 'a';
	d->client->saber[0].numBlades = 1;
	Blade(&d->client->saber[0].blade[0], 22, -3, -3, -15, 0, .70710678f, .70710678f);
	CHECK(!JAR_BladeContact(&cut, d->client, &hit) && hit.passedGuard);
	g_npcspskill.integer = 2;
	CHECK(!JAR_BladeContact(&cut, d->client, &hit) && !hit.passedGuard);
	g_npcspskill.integer = 0;

	const int mask = MASK_SHOT | CONTENTS_LIGHTSABER;
	vec3_t start = {0,0,12}, end = {40,0,12}, mins = {-2,-2,-2}, maxs = {2,2,2};
	jarSaberSurface_t surface = {0};
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	a->client->playerTeam = NPCTEAM_ENEMY;
	d->client->playerTeam = NPCTEAM_PLAYER;
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,CONTENTS_LIGHTSABER,start,end,mins,maxs,&surface));
	friendly = qtrue;
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	friendly = qfalse;
	CHECK(!bodyTraces);
	bodyTarget = ENTITYNUM_WORLD;
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	bodyTarget = 2;
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	CHECK(!modelTraces);
	bodyTarget = d->s.number;
	modelMiss = qtrue;
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	modelMiss = qfalse;
	CHECK(JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	CHECK(tr.fraction == .775f && bodyTraces == 4 && modelTraces == 2);
	// An uncovered hit must still reach a player after a scripted turn.
	a->client->playerTeam = NPCTEAM_PLAYER;
	a->client->NPC_class = CLASS_JEDI;
	d->client->pers.connected = CON_CONNECTED;
	a->client->enemyTeam = NPCTEAM_ENEMY;
	CHECK(!JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	a->client->enemyTeam = NPCTEAM_PLAYER;
	CHECK(JAR_SaberBodyTrace(a,d,&tr,mask,start,end,mins,maxs,&surface));
	CHECK(tr.fraction == .775f && bodyTraces == 5 && modelTraces == 3);
	a->client->playerTeam = NPCTEAM_ENEMY;
	a->client->enemyTeam = NPCTEAM_FREE;
	a->client->NPC_class = CLASS_NONE;
	d->client->pers.connected = CON_DISCONNECTED;
}

// Use both command orders, including several commands in a single server
// frame. Only a fresh press may advance the lock. Force Push owns the queue.
static void LockPressure(gentity_t *actor)
{
	gclient_t *c = actor->client;
	playerState_t *ps = &c->ps;
	const qboolean jedi = actor->NPC != NULL;
	const int start = level.time;
	pmove_t step = {0};
	step.ps = ps;
	step.cmd.serverTime = start;
	step.cmd.buttons = BUTTON_ATTACK;
	const gclient_t original = *c;
	char *names[] = {"Reborn", "rosh_dark", "Alora", "RebornMaster", "kyle_boss", "Luke"};
	const int classes[] = {CLASS_REBORN, CLASS_REBORN, CLASS_REBORN, CLASS_SHADOWTROOPER, CLASS_KYLE, CLASS_LUKE};
	for (int who = 0; who < (jedi ? ARRAY_LEN(names) : 1); ++who)
	for (int rank = 1; rank <= 3; ++rank)
	for (int skill = 0; skill <= 3; ++skill)
	for (int weapon = 0; weapon < 4; ++weapon)
	for (int rage = 0; rage < 3; ++rage)
	{
		c->NPC_class = classes[who];
		actor->NPC_type = jedi ? names[who] : NULL;
		ps->fd.forcePowerLevel[FP_SABER_OFFENSE] = rank;
		ps->fd.saberAnimLevel = SS_STRONG;
		ps->fd.forcePowersActive = rage == 2 ? (1 << FP_RAGE) : 0;
		ps->fd.forcePowerLevel[FP_RAGE] = 2;
		ps->fd.forceRageRecoveryTime = start + (rage != 0);
		c->saber[0].saberFlags = weapon == 1 ? SFL_TWO_HANDED : 0;
		c->saber[1].model[0] = weapon >= 2 ? 'x' : 0;
		c->saber[1].lockBonus = 1;
		ps->saberHolstered = weapon == 3;
		g_npcspskill.integer = skill;
		const int seed = 1 + (skill + 4 * (who + rank * 7)) * 193 + weapon * 42 + rage;
		Rand_Init(seed);
		int expected = (who == 5 ? 5 : rank) + Q_irand(0, skill);
		if (!jedi) expected += Q_irand(0, 1);
		else if (who == 2) expected += Q_irand(-1, 1);
		else if (who == 1 || who == 3 || who == 4) expected += Q_irand(0, 2);
		expected += weapon == 2 ? 2 : weapon == 1;
		expected += rage == 2 ? 2 : rage == 1 ? -1 : 0;
		const int next = Q_irand(0, 32767);
		Rand_Init(seed);
		level.time = start;
		step.jarLockStrength = ps->saberLockHitCheckTime = ps->saberLockHitIncrementTime = 0;
		ps->saberLockAdvance = qfalse;
		c->buttons = 0;
		CHECK(JAR_CampaignLockInput(actor, &step));
		CHECK(step.jarLockStrength == (expected > 0 ? expected : 0));
		CHECK(ps->saberLockAdvance == (expected > 0) && !ps->saberLockHits);
		CHECK(ps->saberLockHitIncrementTime == start);
		ps->saberLockAdvance = qfalse;
		step.jarLockStrength = 0;
		CHECK(JAR_CampaignLockInput(actor, &step) && !ps->saberLockAdvance);
		c->buttons = BUTTON_ATTACK;
		for (int i = 1; i < 5; ++i) {
			level.time += 25;
			CHECK(JAR_CampaignLockInput(actor, &step) && !ps->saberLockAdvance);
		}
		CHECK(!step.jarLockStrength && Q_irand(0, 32767) == next);
	}

	// A release and tap can share a server frame. A held attack cannot
	// suppress or multiply the remaining two Force Push advances.
	*c = original;
	actor->NPC_type = NULL;
	g_npcspskill.integer = 0;
	ps->fd.forcePowerLevel[FP_SABER_OFFENSE] = 3;
	step.cmd.buttons = 0;
	CHECK(JAR_CampaignLockInput(actor, &step) && !ps->saberLockAdvance);
	step.cmd.buttons = BUTTON_ATTACK | BUTTON_TALK;
	CHECK(JAR_CampaignLockInput(actor, &step) && !ps->saberLockAdvance);
	ps->saberLockHits = 2;
	step.cmd.buttons = BUTTON_ATTACK;
	CHECK(JAR_CampaignLockInput(actor, &step) && ps->saberLockAdvance);
	CHECK(step.jarLockStrength >= 3 && ps->saberLockHits == 2);
	c->buttons = BUTTON_ATTACK;
	for (int i = 0; i < 3; ++i) {
		ps->saberLockAdvance = qfalse;
		step.jarLockStrength = 0;
		level.time += 25;
		CHECK(JAR_CampaignLockInput(actor, &step) && ps->saberLockAdvance == (i < 2));
		CHECK(!step.jarLockStrength && ps->saberLockHits == (i == 0));
	}
	level.time = start;
	*c = original;
}

static void InterruptPair(gentity_t *first, gentity_t *second)
{
	const playerState_t beforeFirst = first->client->ps, beforeSecond = second->client->ps;
	for (int i = 0; i < 2; ++i) {
		playerState_t *a = &first->client->ps, *b = &second->client->ps;
		playerState_t *falling = i ? b : a;
		*a = beforeFirst;
		*b = beforeSecond;
		falling->groundEntityNum = ENTITYNUM_NONE;
		falling->gravity = 800;
		falling->velocity[2] = -200;
		// The pre-move check cannot know the floor under the next command.
		JAR_CheckCampaignLock(first);
		CHECK(a->saberLockFrame && b->saberLockFrame);
		pmove_t step = {0};
		step.trace = LockTrace;
		step.ps = falling;
		playerState_t *other = i ? a : b;
		lockFloor = STEPSIZE;
		CHECK(!JAR_ReleaseInterruptedLock(falling, other, &step));
		lockFloor = 40;
		const playerState_t startA = *a, startB = *b;
		campaign = qfalse;
		JAR_CheckCampaignLock(first);
		CHECK(!JAR_ReleaseInterruptedLock(falling, other, &step));
		campaign = qtrue;
		possessed = qtrue;
		JAR_CheckCampaignLock(first);
		CHECK(!JAR_ReleaseInterruptedLock(falling, other, &step));
		possessed = qfalse;
		CHECK(!memcmp(a, &startA, sizeof(*a)) && !memcmp(b, &startB, sizeof(*b)));

		// This also runs right after physics, before any lock advances.
		CHECK(JAR_ReleaseInterruptedLock(falling, other, &step));
		CHECK(!a->saberLockTime && !b->saberLockTime && !a->saberLockFrame && !b->saberLockFrame);
		CHECK(a->saberLockEnemy == ENTITYNUM_NONE && b->saberLockEnemy == ENTITYNUM_NONE);
		CHECK(VectorCompare(a->velocity, startA.velocity) && VectorCompare(b->velocity, startB.velocity));
		CHECK(a->eventSequence == startA.eventSequence && b->eventSequence == startB.eventSequence);
	}
	for (int mode = 0; mode < 4; ++mode) {
		playerState_t *a = &first->client->ps, *b = &second->client->ps;
		playerState_t *hit = mode & 1 ? b : a;
		*a = beforeFirst;
		*b = beforeSecond;
		if (mode < 2) {
			hit->torsoAnim = BOTH_PAIN1;
			hit->torsoTimer = hit->weaponTime = 315;
		} else {
			hit->saberLockFrame = 0;
		}
		VectorSet(a->velocity, 1, 2, 3);
		VectorSet(b->velocity, 3, 2, 1);
		const playerState_t savedA = *a, savedB = *b;
		possessed = qtrue;
		JAR_CheckCampaignLock(first);
		possessed = qfalse;
		campaign = qfalse;
		JAR_CheckCampaignLock(first);
		campaign = qtrue;
		CHECK(!memcmp(a, &savedA, sizeof(*a)) && !memcmp(b, &savedB, sizeof(*b)));

		// Both timers and opponents still match. Never resolve the
		// interrupted clip as an offset into the lock break table.
		JAR_CheckCampaignLock(first);
		CHECK(!a->saberLockTime && !a->saberLockFrame && a->saberLockEnemy == ENTITYNUM_NONE);
		CHECK(!memcmp(b, &savedB, sizeof(*b)));
		JAR_CheckCampaignLock(second);
		CHECK(!b->saberLockTime && !b->saberLockFrame && b->saberLockEnemy == ENTITYNUM_NONE);
		CHECK(VectorCompare(a->velocity, savedA.velocity) && VectorCompare(b->velocity, savedB.velocity));
		CHECK(a->eventSequence == savedA.eventSequence && b->eventSequence == savedB.eventSequence);
		if (mode < 2)
			CHECK(hit->torsoAnim == BOTH_PAIN1 && hit->weaponTime == 315 && hit->torsoTimer == 315);
		else
			CHECK(a->torsoAnim == BOTH_STAND1 && b->torsoAnim == BOTH_STAND1);
	}
	first->client->ps = beforeFirst;
	second->client->ps = beforeSecond;
}

static void SharedLock(void)
{
	gentity_t *first = &g_entities[0], *other = &g_entities[1], *jedi = &g_entities[MAX_CLIENTS];
	gentity_t *actors[] = { first, other, jedi };
	memset(clients, 0, sizeof(clients));
	memset(&npc, 0, sizeof(npc));
	for (int i = 0; i < ARRAY_LEN(actors); ++i)
	{
		gentity_t *actor = actors[i];
		memset(actor, 0, sizeof(*actor));
		actor->s.number = actor == jedi ? MAX_CLIENTS : i;
		actor->s.eType = actor == jedi ? ET_NPC : ET_PLAYER;
		actor->inuse = qtrue;
		actor->client = &clients[i];
		actor->client->ps.clientNum = actor->s.number;
		actor->client->pers.connected = CON_CONNECTED;
		actor->health = 100;
	}
	jedi->NPC = &npc;
	playerState_t *a = &first->client->ps, *d = &jedi->client->ps;
	CHECK(!JAR_CampaignLockContact(first, jedi));
	a->saberLockEnemy = jedi->s.number;
	d->saberLockEnemy = first->s.number;
	a->saberLockTime = d->saberLockTime = level.time + 10000;
	// The next trace can be from either side, from the same swing, or
	// from a second human cutting across their teammate's blade.
	CHECK(JAR_CampaignLockContact(other, jedi));
	CHECK(JAR_CampaignLockContact(jedi, other));
	CHECK(JAR_CampaignLockContact(first, jedi));
	CHECK(JAR_CampaignLockContact(other, first));
	campaign = qfalse;
	CHECK(!JAR_CampaignLockContact(other, jedi) && !JAR_CampaignLockContact(other, first));
	campaign = qtrue;
	possessed = qtrue;
	CHECK(!JAR_CampaignLockContact(other, jedi) && !JAR_CampaignLockContact(other, first));
	possessed = qfalse;
	a->saberLockTime = d->saberLockTime = level.time;
	CHECK(!JAR_CampaignLockContact(first, jedi));
	// A friendly duel uses the original human-versus-human rules.
	a->saberLockTime = other->client->ps.saberLockTime = level.time + 10000;
	a->saberLockEnemy = other->s.number;
	other->client->ps.saberLockEnemy = first->s.number;
	CHECK(!JAR_CampaignLockContact(first, other));
	a->duelInProgress = other->client->ps.duelInProgress = qtrue;
	CHECK(!JAR_CampaignLockContact(first, other));
	a->duelInProgress = other->client->ps.duelInProgress = qfalse;
	first->client->pers.cmd.serverTime = level.time;
	a->torsoAnim = other->client->ps.torsoAnim = BOTH_BF1LOCK;
	a->saberLockFrame = other->client->ps.saberLockFrame = 235;
	CHECK(!JAR_KeepSaberLockPose(first) && !JAR_KeepSaberLockPose(other));
	pmove_t duel = {0};
	duel.cmd.buttons = BUTTON_ATTACK;
	CHECK(!JAR_CampaignLockInput(first, &duel) && !JAR_CampaignLockInput(other, &duel));
	CHECK(!a->saberLockAdvance && !other->client->ps.saberLockAdvance && !duel.jarLockStrength);
	first->client->pers.cmd.serverTime = a->saberLockTime;
	JAR_CheckCampaignLock(first);
	CHECK(a->saberLockTime && a->saberLockEnemy == other->s.number);

	// Either actor can reach the command deadline one server tick early.
	// The first release cannot shove or otherwise modify the partner.
	for (int n = 0; n < 2; ++n)
	{
		gentity_t *actor = n ? jedi : first, *partner = n ? first : jedi;
		a->saberLockEnemy = jedi->s.number;
		d->saberLockEnemy = first->s.number;
		a->saberLockTime = d->saberLockTime = level.time + 25;
		a->saberLockFrame = d->saberLockFrame = 235;
		a->torsoAnim = n ? BOTH_BF1LOCK : BOTH_CWCIRCLELOCK;
		d->torsoAnim = n ? BOTH_BF2LOCK : BOTH_CCWCIRCLELOCK;
		a->legsAnim = d->legsAnim = BOTH_STAND2;
		actor->client->pers.cmd.serverTime = level.time + 24;
		partner->client->pers.cmd.serverTime = level.time;
		JAR_CheckCampaignLock(actor);
		CHECK(a->saberLockFrame && d->saberLockFrame);
		CHECK(!PM_PredictCampaignLock(&actor->client->ps));
		// A standing lower body with expired timers permits an idle after
		// five seconds. Preserve the forced torso frame on either fighter.
		CHECK(JAR_KeepSaberLockPose(actor) && JAR_KeepSaberLockPose(partner));
		InterruptPair(actor, partner);
		a->saberLockTime = d->saberLockTime = level.time + 10000;
		LockPressure(actor);
		a->saberLockTime = d->saberLockTime = level.time + 25;
		possessed = qtrue;
		CHECK(!JAR_KeepSaberLockPose(actor));
		CHECK(!JAR_CampaignLockInput(actor, &duel));
		possessed = qfalse;
		campaign = qfalse;
		CHECK(!JAR_KeepSaberLockPose(actor));
		CHECK(!JAR_CampaignLockInput(actor, &duel));
		campaign = qtrue;
		playerState_t before = partner->client->ps;
		partner->client->ps.duelInProgress = qtrue;
		CHECK(!JAR_KeepSaberLockPose(actor));
		partner->client->ps = before;
		partner->client->ps.torsoAnim = BOTH_PAIN2;
		CHECK(!JAR_KeepSaberLockPose(actor));
		partner->client->ps = before;
		partner->client->ps.saberLockEnemy = other->s.number;
		CHECK(!JAR_KeepSaberLockPose(actor));
		partner->client->ps = before;
		++actor->client->pers.cmd.serverTime;
		CHECK(!JAR_KeepSaberLockPose(actor));
		campaign = qfalse;
		JAR_CheckCampaignLock(actor);
		CHECK(a->saberLockFrame && d->saberLockFrame);
		campaign = qtrue;
		JAR_CheckCampaignLock(actor);
		CHECK(!actor->client->ps.saberLockFrame && actor->client->ps.torsoAnim == BOTH_STAND1);
		CHECK(!memcmp(&partner->client->ps, &before, sizeof(before)));
		JAR_CheckCampaignLock(partner);
		CHECK(!partner->client->ps.saberLockFrame && partner->client->ps.torsoAnim == BOTH_STAND1);
	}
}

static void CommittedCasts(void)
{
	static gameImport_t imports;
	trap = &imports;
	trap->ICARUS_IsRunning = ScriptRunning;
	trap->ICARUS_TaskIDPending = TaskPending;
	gentity_t *a = &g_entities[1], *d = &g_entities[MAX_CLIENTS];
	memset(clients, 0, sizeof(clients));
	memset(a, 0, sizeof(*a));
	memset(d, 0, sizeof(*d));
	memset(&npc, 0, sizeof(npc));
	a->s.eType = ET_PLAYER;
	a->s.number = 1;
	d->s.eType = ET_NPC;
	d->s.number = MAX_CLIENTS;
	d->NPC = &npc;
	a->client = &clients[0];
	d->client = &clients[1];
	a->health = d->health = 100;
	a->inuse = d->inuse = qtrue;
	playerState_t *attack = &a->client->ps, *guard = &d->client->ps;
	attack->weapon = guard->weapon = WP_SABER;
	attack->saberEntityNum = 90;
	guard->saberEntityNum = 91;
	guard->saberMove = LS_READY;
	guard->fd.forcePowerLevel[FP_SABER_DEFENSE] = 3;
	attack->weaponstate = WEAPON_FIRING;
	d->client->saber[0].model[0] = 'a';
	d->client->saber[0].numBlades = 1;
	bladeInfo_t *blade = d->client->saber[0].blade, cut;
	jarBladeContact_t hit;
	Blade(&cut, 0, -12, 12, 36, 1, 0, 0);
	const int poses[] = { BOTH_TAVION_SCEPTERGROUND, BOTH_SCEPTER_START, BOTH_SCEPTER_HOLD,
		BOTH_SCEPTER_STOP, BOTH_TAVION_SWORDPOWER };
	const int holds[] = { 2750, 1200, 2200, 500, 4050 };
	for (int i = 0; i < ARRAY_LEN(poses); ++i)
	{
		guard->legsAnim = guard->torsoAnim = poses[i];
		guard->legsTimer = guard->torsoTimer = holds[i] + FRAMETIME;
		guard->weaponTime = holds[i];
		castTimer = NULL;
		CHECK(!JAR_CommittedTombCast(d));
		castTimer = i == 4 ? "jarScepterCast" : "jarSwordHeal";
		CHECK(!JAR_CommittedTombCast(d));
		castTimer = i == 4 ? "jarSwordHeal" : "jarScepterCast";
		campaign = qfalse;
		CHECK(!JAR_CommittedTombCast(d));
		campaign = qtrue;
		scene = qtrue;
		CHECK(!JAR_CommittedTombCast(d));
		scene = qfalse;
		authored = qfalse;
		CHECK(!JAR_CommittedTombCast(d));
		authored = qtrue;
		possessed = qtrue;
		CHECK(!JAR_CommittedTombCast(d));
		possessed = qfalse;
		CHECK(JAR_CommittedTombCast(d));
		// An eight-unit near miss is inside normal parry reach. During a
		// cast, leave an opening for the separate same-owner body trace.
		Blade(blade, 32, 0, 0, 44, 0, 0, 1);
		CHECK(JAR_BladeContact(&cut, d->client, &hit));
		CHECK(!JAR_BladeContactRange(&cut, d->client, &hit, qtrue));
		Blade(blade, 32, 0, 0, 0, 0, 0, 1);
		CHECK(JAR_BladeContactRange(&cut, d->client, &hit, qtrue));
		for (int power = 1; power <= 2; ++power)
		{
			attack->saberMove = LS_A_TL2BR;
			attack->saberBlocked = BLOCKED_NONE;
			CHECK(JAR_SaberExchange(a, d, power, 0));
			numVictims = 0;
			JAR_BeginSaberBlade(a);
			numVictims = 1;
			victimEntityNum[0] = d->s.number;
			JAR_SaberResolve(a, d, power, 0, 0, &hit);
			CHECK(attack->saberBlocked == BLOCKED_BOUNCE_MOVE && victimEntityNum[0] == ENTITYNUM_NONE);
			CHECK(guard->saberMove == LS_READY && !guard->saberBlocked && !guard->saberEventFlags);
			CHECK(guard->weaponTime == holds[i] && guard->torsoTimer == holds[i] + FRAMETIME);
			CHECK(guard->torsoAnim == poses[i] && !guard->fd.forcePowerDebounce[FP_SABER_DEFENSE]);
		}
	}
	// That animation on a runtime NPC retains ordinary MP contact rules.
	authored = qfalse;
	attack->saberMove = LS_A_TL2BR;
	attack->saberBlocked = BLOCKED_NONE;
	CHECK(JAR_SaberExchange(a, d, 1, 0));
	JAR_SaberResolve(a, d, 1, 0, 0, &hit);
	CHECK(guard->saberBlocked == BLOCKED_BOUNCE_MOVE && PM_SaberInParry(guard->saberMove));
	authored = qtrue;
	castTimer = NULL;
	numVictims = 0;
}

static qboolean crowdedGuards;
static int guardQueries;

static int GuardBoxes(const vec3_t mins, const vec3_t maxs, int *list, int count)
{
	CHECK(count >= 2 && mins[0] < 28 && maxs[0] > 28);
	++guardQueries;
	if (crowdedGuards) return count;
	list[0] = 92;
	list[1] = 91;
	return 2;
}

static void GuardWall(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	// Both defenders stand on the far side of the test plane.
	BarrierTrace(tr, start, mins, maxs, end, pass == 3 ? 1 : pass, mask, capsule, flags, lod);
}

static void BystanderHits(gentity_t *a, gentity_t *d, gentity_t *other, const jarBladeContact_t *hit)
{
	// Use the same physical parry with a second player in the sweep.
	bladeInfo_t *cut = &a->client->saber[0].blade[0];
	playerState_t *ps = &a->client->ps;
	const int damage = d_saberSPStyleDamage.integer;
	d_saberSPStyleDamage.integer = 1;
	d->client->pers.connected = other->client->pers.connected = CON_CONNECTED;
	other->client->ps.weapon = WP_BLASTER;
	jarSaberHits_t order;
	CHECK(!JAR_StartSaberHits(&order, a, cut)); // trail disagrees with previous pose
	VectorCopy(cut->muzzlePointOld, cut->trail.base);
	VectorMA(cut->trail.base, cut->lengthMax, cut->muzzleDirOld, cut->trail.tip);
	cut->trail.tip[0]--;
	CHECK(!JAR_StartSaberHits(&order, a, cut));
	cut->trail.tip[0]++;
	VectorSet(cut->muzzleDir, -1, 0.0005f, 0);
	CHECK(!JAR_StartSaberHits(&order, a, cut));
	VectorSet(cut->muzzleDir, 1, 0, 0);
	ps->saberInFlight = qtrue;
	CHECK(!JAR_StartSaberHits(&order, a, cut));
	ps->saberInFlight = qfalse;
	enum { LATE, TIE, MODEL, TURN, PRIOR_BLADE, EARLY, MIXED, START, BEYOND, WIN, BOT, ALLY, LEGACY, CASES };
	enum { PARRY, TURNED_PARRY, LOCK_NEIGHBOR, LOCK_PARTNER };
	for (int mode = PARRY; mode <= LOCK_PARTNER; ++mode)
	for (int test = 0; test < CASES; ++test)
	{
		const qboolean lock = mode >= LOCK_NEIGHBOR;
		if (lock && test == WIN) continue;
		a->client->playerTeam = mode == TURNED_PARRY ? NPCTEAM_PLAYER : NPCTEAM_ENEMY;
		a->client->enemyTeam = test == ALLY ? NPCTEAM_ENEMY : NPCTEAM_PLAYER;
		gentity_t *victim = mode == LOCK_PARTNER ? d : other;
		ps->saberMove = LS_A_TL2BR;
		ps->saberBlocked = BLOCKED_NONE;
		ps->saberEventFlags = 0;
		CHECK(JAR_StartSaberHits(&order, a, cut));
		numVictims = test == PRIOR_BLADE;
		victimEntityNum[0] = victim->s.number;
		victimHitEffectDone[0] = test == PRIOR_BLADE;
		totalDmg[0] = test == PRIOR_BLADE ? 3 : 0;
		victim->client->g2LastSurfaceHit = 7;
		victim->client->g2LastSurfaceTime = level.time - 1;
		if (test == PRIOR_BLADE) ps->saberEventFlags = SEF_HITOBJECT;
		JAR_BeginSaberBlade(a);
		numVictims = 1;
		totalDmg[0] += 18;
		ps->saberEventFlags |= SEF_HITOBJECT;
		victim->client->g2LastSurfaceHit = 9;
		victim->client->g2LastSurfaceTime = level.time;
		// An eight-unit motion can use a sixteen-unit box trace. Use
		// the actual model impact, even if the hull was entered earlier.
		const vec3_t start = {0, 0, 0}, end = {0, 8, 0};
		trace_t tr = {0};
		tr.fraction = 0.1f;
		tr.startsolid = test == START || test == MODEL;
		tr.endpos[1] = test == TIE ? 8 * hit->time : test == EARLY ? 1 : test == BEYOND ? 9 : 4;
		if (test == TURN)
		{
			order.from = 0.33f;
			order.to = 0.66f;
			tr.endpos[1] = 2;
		}
		jarSaberSurface_t surface = { 7, level.time - 1, test == MODEL };
		JAR_RecordSaberHit(&order, 0, &tr, start, end, &surface);
		if (test == TURN) CHECK(fabsf(order.first[0] - 0.4125f) < 0.00001f);
		if (test == MIXED)
		{
			tr.endpos[1] = 1;
			JAR_RecordSaberHit(&order, 0, &tr, start, end, &surface);
			tr.endpos[1] = 5;
			JAR_RecordSaberHit(&order, 0, &tr, start, end, &surface);
		}
		// A successful lock exits the attack branch with no bounce.
		if (!lock && test != WIN) JAR_SaberResolve(a, d, 1, 0, 0, hit);
		if (test == BOT) victim->r.svFlags |= SVF_BOT;
		if (test == ALLY) a->client->playerTeam = NPCTEAM_PLAYER;
		JAR_StopSaberHits(a, d, test == LEGACY ? NULL : &order, hit->time, lock);
		if (lock) CHECK(ps->saberMove == LS_A_TL2BR && ps->saberBlocked == BLOCKED_NONE);
		CHECK((victimEntityNum[0] == ENTITYNUM_NONE) == (test <= TURN));
		CHECK(!!(ps->saberEventFlags & SEF_HITOBJECT) == (test > TURN));
		if (test == PRIOR_BLADE) CHECK(totalDmg[0] == 3);
		if (test == PRIOR_BLADE || test == MODEL)
		{
			CHECK(victim->client->g2LastSurfaceHit == 7);
			CHECK(victim->client->g2LastSurfaceTime == level.time - 1);
		}
		if (test > PRIOR_BLADE) CHECK(totalDmg[0] == 18);
		a->client->playerTeam = NPCTEAM_ENEMY;
		victim->r.svFlags &= ~SVF_BOT;
	}
	numVictims = 0;
	d_saberSPStyleDamage.integer = damage;
}

static void TracedGuards(gentity_t *a, gentity_t *second, gentity_t *fourth)
{
	// The x=24 trace hits a guard before the x=32 sample is visited.
	// In swing time the outer player can be first. Also check a cut
	// against a cut, where a weaker swing cannot stop the attack.
	const int damage = d_saberSPStyleDamage.integer, skill = g_npcspskill.integer;
	const int savedPower = otherPower;
	d_saberSPStyleDamage.integer = 1;
	g_npcspskill.integer = 0;
	second->client->pers.connected = fourth->client->pers.connected = CON_CONNECTED;
	enum { TIP, REACH, TIE, LATER, OVERLAP, ABSENT, EQUAL_CUT, WEAK_CUT, CASES };
	for (int test = 0; test < CASES; ++test)
	{
		gentity_t *traced = test < EQUAL_CUT ? second : fourth;
		gentity_t *outer = traced == second ? fourth : second;
		playerState_t *ps = &outer->client->ps;
		const int y = test == TIE ? 6 : test == LATER ? 10 : test == OVERLAP ? -20 : -8;
		Blade(traced->client->saber[0].blade, 24, 8, 8, 0, 0, 0, 1);
		Blade(outer->client->saber[0].blade, 32, y, y, test == REACH ? 19 : 0, 0, 0, 1);
		if (test == ABSENT) outer->client->pers.connected = CON_DISCONNECTED;
		if (test >= EQUAL_CUT)
		{
			ps->saberMove = LS_A_TL2BR;
			ps->weaponstate = WEAPON_FIRING;
			otherPower = test == EQUAL_CUT ? 1 : 0;
		}
		jarBladeContact_t hit;
		CHECK(JAR_BladeContact(a->client->saber[0].blade, traced->client, &hit));
		CHECK(fabsf(hit.time - 0.5f) < 0.001f);
		const jarBladeContact_t direct = hit;
		gentity_t *guard = JAR_MissedSaberGuard(a, 0, 0, 1, traced, &hit);
		if (test == TIP || test == EQUAL_CUT)
		{
			CHECK(guard == outer);
			CHECK(fabsf(hit.time - 8.0f / 44) < 0.001f && fabsf(hit.position[0] - 32) < 0.001f);
		}
		else
			CHECK(!guard && hit.time == direct.time && VectorCompare(hit.position, direct.position));
		outer->client->pers.connected = CON_CONNECTED;
		ps->saberMove = LS_READY;
		ps->weaponstate = WEAPON_READY;
	}
	d_saberSPStyleDamage.integer = damage;
	g_npcspskill.integer = skill;
	otherPower = savedPower;
	Blade(second->client->saber[0].blade, 28, 0, 0, 0, 0, 0, 1);
	Blade(fourth->client->saber[0].blade, 28, 0, 0, 0, 0, 0, 1);
}

static void MissedGuards(void)
{
	// The vertical blade at x=28 fits between the regular x=24,32
	// damage samples even with their two-unit radius.
	gameImport_t imports = {0}, *saved = trap;
	imports.Trace = GuardWall;
	imports.EntitiesInBox = GuardBoxes;
	trap = &imports;
	const int previous = level.previousTime;
	level.previousTime = level.time - 25;
	memset(clients, 0, sizeof(clients));
	memset(&npc, 0, sizeof(npc));
	const int fighters[] = { MAX_CLIENTS, 1, 3 };
	for (int i = 0; i < ARRAY_LEN(fighters); ++i)
	{
		const int num = fighters[i];
		gentity_t *actor = &g_entities[num];
		memset(actor, 0, sizeof(*actor));
		actor->s.number = num;
		actor->s.eType = i ? ET_PLAYER : ET_NPC;
		actor->inuse = qtrue;
		actor->health = 100;
		actor->NPC = i ? NULL : &npc;
		gclient_t *cl = actor->client = &clients[i];
		cl->playerTeam = i ? NPCTEAM_PLAYER : NPCTEAM_ENEMY;
		cl->ps.clientNum = num;
		cl->ps.weapon = WP_SABER;
		cl->ps.saberMove = i ? LS_READY : LS_A_TL2BR;
		cl->ps.weaponstate = i ? WEAPON_READY : WEAPON_FIRING;
		cl->ps.saberEntityNum = 90 + i;
		cl->ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = 2;
		cl->ps.origin[0] = i ? 48 : 0;
		cl->saber[0].model[0] = 's';
		cl->saber[0].numBlades = 1;
		gentity_t *box = &g_entities[90 + i];
		memset(box, 0, sizeof(*box));
		box->s.number = 90 + i;
		box->r.contents = CONTENTS_LIGHTSABER;
		box->inuse = box->r.linked = qtrue;
		box->r.ownerNum = num;
	}
	gentity_t *a = &g_entities[MAX_CLIENTS], *d = &g_entities[1];
	bladeInfo_t *first = &clients[1].saber[0].blade[0];
	bladeInfo_t *other = &clients[2].saber[0].blade[0];
	jarBladeContact_t hit;
	Blade(&clients[0].saber[0].blade[0], 0, -22, 22, 12, 1, 0, 0);
	Blade(first, 28, 0, 0, 0, 0, 0, 1);
	Blade(other, 28, 0, 0, 0, 0, 0, 1);
	g_entities[92].r.contents = 0;
	barrierEntity = ENTITYNUM_WORLD;
	barrierX = 60;
	CHECK(JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit) == d);
	CHECK(fabsf(hit.time - 16.0f / 44) < .001f && fabsf(hit.position[0] - 28) < .001f);
	crowdedGuards = qtrue;
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	crowdedGuards = qfalse;
	d->client->ps.saberEntityNum = 93;
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	d->client->ps.saberEntityNum = 91;
	bladeInfo_t *cut = &clients[0].saber[0].blade[0];
	// Do not replay a previous impact or search across a discontinuity.
	Blade(cut, 0, -5, 22, 12, 1, 0, 0);
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	guardQueries = 0;
	Blade(cut, 0, -43, 22, 12, 1, 0, 0);
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	Blade(cut, 0, -22, 22, 12, 1, 0, 0);
	cut->trail.lastTime = 0;
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	CHECK(guardQueries == 0);
	cut->trail.lastTime = level.previousTime;
	barrierX = 12;
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	barrierX = 40;
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	barrierX = 60;
	Blade(first, 28, 0, 0, 19, 0, 0, 1);
	CHECK(!JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit));
	Blade(first, 28, 0, 0, 0, 0, 0, 1);
	g_entities[92].r.contents = CONTENTS_LIGHTSABER;
	// Both guards are reachable. Prefer first impact over list order.
	// Use the same view and vertical plane for both candidates.
	Blade(other, 28, 8, 8, 0, 0, 0, 1);
	CHECK(JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit) == d);
	Blade(other, 28, -8, -8, 0, 0, 0, 1);
	CHECK(JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit) == &g_entities[3]);
	Blade(other, 28, 0, 0, 0, 0, 0, 1);
	CHECK(JAR_MissedSaberGuard(a, 0, 0, 1, NULL, &hit) == d);
	TracedGuards(a, d, &g_entities[3]);
	// The same sweep must stop on the first guarding player after the
	// scripted Korriban betrayal, even though the Jedi keeps its faction.
	a->client->NPC_class = CLASS_JEDI;
	a->client->playerTeam = a->client->enemyTeam = NPCTEAM_PLAYER;
	TracedGuards(a, d, &g_entities[3]);
	BystanderHits(a, d, &g_entities[3], &hit);
	level.previousTime = previous;
	trap = saved;
}

static void Exchange(void)
{
	gentity_t *a = &g_entities[MAX_CLIENTS], *d = &g_entities[1];
	playerState_t *attack = &clients[0].ps, *guard = &clients[1].ps;
	memset(clients, 0, sizeof(clients));
	a->s.eType = ET_NPC;
	a->s.number = MAX_CLIENTS;
	a->NPC = &npc;
	d->s.eType = ET_PLAYER;
	d->s.number = 1;
	a->client = &clients[0];
	d->client = &clients[1];
	a->health = d->health = 100;
	attack->weapon = guard->weapon = WP_SABER;
	attack->saberEntityNum = 90;
	guard->saberEntityNum = 91;
	attack->weaponstate = WEAPON_FIRING;
	attack->saberMove = LS_A_TL2BR;
	guard->saberMove = LS_READY;
	guard->fd.forcePowerLevel[FP_SABER_DEFENSE] = 3;
	CHECK(JAR_SaberExchange(a,d,2, 0));
	UncoveredBody(a,d);
	CHECK(!JAR_SaberExchange(a,d,3, 0));
	campaign = qfalse;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	campaign = qtrue;
	scene = qtrue;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	scene = qfalse;
	possessed = qtrue;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	possessed = qfalse;
	a->s.eType = ET_PLAYER;
	a->s.number = 0;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	a->s.eType = ET_NPC;
	a->s.number = MAX_CLIENTS;
	guard->saberInFlight = 1;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	guard->saberInFlight = 0;
	guard->saberLockTime = level.time+1;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	guard->saberLockTime = 0;
	guard->legsAnim = BOTH_KNOCKDOWN1;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	guard->legsAnim = BOTH_STAND1;
	attack->saberMove = LS_A_LUNGE;
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	attack->saberMove = LS_A_TL2BR;
	jarBladeContact_t hit = {0};
	VectorSet(hit.axis[0], 1, 0, 0);
	VectorSet(hit.axis[1], 0, 0, 1);
	VectorSet(hit.motion[0], 0, 1, 0);
	VectorSet(hit.motion[1], 0, -1, 0);
	// An early body trace on the guarded target must not inflict damage
	// or signal a hit. Keep an independent hit from this same sweep.
	a->enemy = d;
	g_entities[2].client = d->client;
	JAR_BeginSaberBlade(a);
	numVictims = 2;
	victimEntityNum[0] = d->s.number;
	victimEntityNum[1] = 2;
	totalDmg[0] = 7;
	totalDmg[1] = 3;
	attack->saberEventFlags |= SEF_HITENEMY | SEF_HITOBJECT;
	JAR_SaberResolve(a, d, 1, 0, 0, &hit);
	CHECK(victimEntityNum[0] == ENTITYNUM_NONE && victimEntityNum[1] == 2 && totalDmg[1] == 3);
	CHECK(!(attack->saberEventFlags & SEF_HITENEMY) && (attack->saberEventFlags & SEF_HITOBJECT));
	CHECK(attack->saberMove == LS_B1_TL && attack->saberBlocked == BLOCKED_BOUNCE_MOVE);
	CHECK(guard->saberMove == LS_PARRY_UP && guard->saberBlocked == BLOCKED_BOUNCE_MOVE);
	CHECK(!JAR_JediPendingMove(d)); // A player keeps ordinary MP bolt reactions.
	CHECK(guard->weaponTime == 50 && (guard->saberEventFlags & SEF_PARRIED));
	CHECK(!guard->fd.forcePowerDebounce[FP_SABER_DEFENSE]);
	CHECK(!JAR_SaberExchange(a,d,1, 0));
	// A trained defender already covering that side can knock the cut away.
	attack->saberMove = LS_A_TL2BR;
	attack->saberBlocked = guard->saberBlocked = BLOCKED_NONE;
	// Keep the first hilt's damage, point, flags and completed effect.
	numVictims = 1;
	victimEntityNum[0] = d->s.number;
	victimHitEffectDone[0] = qtrue;
	totalDmg[0] = 7;
	saberKnockbackFlags[0] = DAMAGE_SABER_KNOCKBACK1;
	attack->saberEventFlags |= SEF_HITENEMY;
	JAR_BeginSaberBlade(a);
	totalDmg[0] += 12;
	dismemberDmg[0] = qtrue;
	saberKnockbackFlags[0] |= DAMAGE_SABER_KNOCKBACK2;
	dmgDir[0][0] = dmgSpot[0][1] = 1;
	JAR_SaberResolve(a, d, 1, 1, 0, &hit);
	CHECK(victimEntityNum[0] == d->s.number && totalDmg[0] == 7 && victimHitEffectDone[0]);
	CHECK(!dismemberDmg[0] && saberKnockbackFlags[0] == DAMAGE_SABER_KNOCKBACK1);
	CHECK(!dmgDir[0][0] && !dmgSpot[0][1] && (attack->saberEventFlags & SEF_HITENEMY));
	CHECK(attack->saberMove == LS_V1_TL && guard->saberMove == LS_K1_T_);
	victimHitEffectDone[0] = qfalse;
	g_saberRealisticCombat.integer = 2;
	JAR_CancelParriedDamage(a,d);
	CHECK(victimEntityNum[0] == d->s.number);
	g_saberRealisticCombat.integer = 0;
	// Both orders of the contest, including the MP unreachable tie and -1.
	for (int gap = -2; gap <= 2; ++gap)
	{
		attack->saberMove = guard->saberMove = LS_A_TL2BR;
		attack->saberBlocked = guard->saberBlocked = BLOCKED_NONE;
		guard->weaponstate = WEAPON_FIRING;
		otherPower = 2;
		attack->fd.forcePowerLevel[FP_SABER_OFFENSE] = gap > 0 ? gap : 0;
		guard->fd.forcePowerLevel[FP_SABER_OFFENSE] = gap < 0 ? -gap : 0;
		CHECK(JAR_SaberExchange(a,d,2, 0));
		numVictims = 0;
		JAR_BeginSaberBlade(a);
		numVictims = 1;
		victimEntityNum[0] = d->s.number;
		JAR_SaberResolve(a,d,2,0,0,&hit);
		CHECK(victimEntityNum[0] == (gap > 0 ? d->s.number : ENTITYNUM_NONE));
		CHECK(attack->saberMove == (gap < -1 ? LS_V1_TL : gap <= 0 ? LS_B1_TL : LS_A_TL2BR));
		CHECK(guard->saberMove == (gap > 1 ? LS_V1_TL : gap >= 0 ? LS_B1_TL : LS_A_TL2BR));
	}
}

static int logLines;
static char contactLog[2][2048];

static void LogContact(const char *format, ...)
{
	CHECK(logLines < ARRAY_LEN(contactLog));
	va_list args;
	va_start(args, format);
	const int size = vsnprintf(contactLog[logLines], sizeof(contactLog[0]), format, args);
	va_end(args);
	CHECK(size > 0 && size < sizeof(contactLog[0]) && contactLog[logLines][size - 1] == '\n');
	++logLines;
}

// Enable the extra record only on request. Replaying the same contact
// with either level of diagnostics must preserve both players' reactions.
static void ContactDiagnostics(gentity_t *a, gentity_t *d, const jarBladeContact_t *hit,
	qboolean recovered, float expected)
{
	gameImport_t imports = {0}, *saved = trap;
	imports.Print = LogContact;
	trap = &imports;
	const playerState_t startA = a->client->ps, startD = d->client->ps;
	playerState_t afterA, afterD;
	for (int mode = 0; mode <= 2; ++mode)
	{
		a->client->ps = startA;
		d->client->ps = startD;
		logLines = 0;
		d_JediAI.integer = mode;
		JAR_BeginSaberBlade(a);
		JAR_SaberResolve(a, d, 1, 0, 0, hit);
		CHECK(logLines == mode);
		if (!mode)
		{
			afterA = a->client->ps;
			afterD = d->client->ps;
			continue;
		}
		CHECK(!memcmp(&afterA, &a->client->ps, sizeof(afterA)));
		CHECK(!memcmp(&afterD, &d->client->ps, sizeof(afterD)));
		CHECK(!strncmp(contactLog[0], "Jedi contact ", 13));
	}
	d_JediAI.integer = 0;
	trap = saved;

	int time, previous, used;
	float fraction;
	vec3_t point, normal;
	CHECK(sscanf(contactLog[1], "Jedi blade v1 at %d prev %d t %f point %f %f %f normal %f %f %f recovered %d",
		&time, &previous, &fraction, &point[0], &point[1], &point[2], &normal[0], &normal[1], &normal[2], &used) == 10);
	CHECK(time == level.time && previous == level.previousTime && fraction == hit->time && used == recovered);
	CHECK(VectorCompare(point, hit->position) && VectorCompare(normal, hit->normal));
	const char *first = strstr(contactLog[1], " a 1:0:0 type ");
	const char *second = strstr(contactLog[1], " d ");
	CHECK(first && second && first < second && strstr(first, " motion 0 36 0 axis 1 0 0 "));
	int entity, type, before, after;
	CHECK(sscanf(second, " d %d:0:1 type %d move %d>%d", &entity, &type, &before, &after) == 4);
	CHECK(entity == d->s.number && type == ET_NPC && before == startD.saberMove && after == afterD.saberMove);
	const char *motion = strstr(second, " motion ");
	vec3_t v, axis;
	CHECK(motion && sscanf(motion, " motion %f %f %f axis %f %f %f",
		&v[0], &v[1], &v[2], &axis[0], &axis[1], &axis[2]) == 6);
	CHECK(v[0] == expected && !v[1] && v[2] == expected && VectorCompare(axis, hit->axis[1]));
}

// A player can hit the NPC before its next blade update. Only the
// defender's recoil should use its last measured cut. Keep the earlier
// pose fixed when testing whether and where the two blades meet.
static void MovingDefender(void)
{
	gentity_t *a = &g_entities[1], *d = &g_entities[MAX_CLIENTS];
	const int previous = level.previousTime;
	const int rates[] = {20, 30, 40, 60};
	enum { Current, Previous, Rotating, Still, Stale, NoAxis, Displaced, Reversed, Cases };
	numVictims = 0;
	otherPower = 1;
	g_npcspskill.integer = 1;
	saberMoveData[LS_A_TL2BR].startQuad = Q_TL;
	for (int r = 0; r < ARRAY_LEN(rates); ++r)
	for (int test = 0; test < Cases; ++test)
	for (int gap = -1; gap <= 2; ++gap)
	{
		level.previousTime = level.time - 1000 / rates[r];
		memset(a, 0, sizeof(*a));
		memset(d, 0, sizeof(*d));
		memset(clients, 0, sizeof(clients));
		memset(&npc, 0, sizeof(npc));
		a->s.number = 1;
		a->s.eType = ET_PLAYER;
		a->client = &clients[0];
		d->s.number = MAX_CLIENTS;
		d->s.eType = ET_NPC;
		d->client = &clients[1];
		d->NPC = &npc;
		a->health = d->health = 100;
		playerState_t *attack = &a->client->ps, *guard = &d->client->ps;
		attack->weapon = guard->weapon = WP_SABER;
		attack->saberEntityNum = 90;
		guard->saberEntityNum = 91;
		attack->weaponstate = guard->weaponstate = WEAPON_FIRING;
		attack->saberMove = guard->saberMove = LS_A_TL2BR;
		attack->fd.forcePowerLevel[FP_SABER_OFFENSE] = 1 + gap;
		guard->fd.forcePowerLevel[FP_SABER_OFFENSE] = 1;
		bladeInfo_t *cut = &a->client->saber[0].blade[0];
		Blade(cut, 0, -18, 18, 20, 1, 0, 0);
		cut->trail.lastTime = level.previousTime;
		saberInfo_t *staff = &d->client->saber[0];
		staff->model[0] = 's';
		staff->numBlades = 2;
		Blade(&staff->blade[0], 20, 32, 32, 0, 0, 0, 1);
		bladeInfo_t *blade = &staff->blade[1];
		Blade(blade, 20, 0, 0, 0, 0, 0, 1);
		const int sample = test == Current ? level.time : level.previousTime;
		d->client->lastSaberStorageTime = sample;
		blade->storageTime = blade->trail.lastTime = sample;
		staff->blade[0].storageTime = sample;
		if (test == Current)
			VectorSet(blade->muzzlePoint, 24, 0, 4);
		else if (test == Rotating)
			VectorSet(blade->muzzleDirOld, -.2f, .2f, sqrtf(.92f));
		else if (test != Still)
			VectorSet(blade->muzzlePointOld, 16, 0, -4);
		if (test == Stale) --blade->trail.lastTime;
		if (test == NoAxis) VectorClear(blade->muzzleDirOld);
		if (test == Displaced) blade->muzzlePointOld[0] -= 80;
		if (test == Reversed) blade->muzzleDirOld[2] = -1;

		CHECK(JAR_SaberExchange(a, d, 1, 0));
		jarBladeContact_t hit = {0};
		CHECK(JAR_BladeContact(cut, d->client, &hit));
		CHECK(hit.saber == 0 && hit.blade == 1 && fabsf(hit.time - 8.0f/36) < .001f);
		if (test != Current)
			CHECK(VectorCompare(hit.motion[1], vec3_origin) && hit.position[0] == 20);
		if (r == 0 && gap == 0 && (test == Current || test == Previous || test == Stale))
			ContactDiagnostics(a, d, &hit, test == Previous, test == Stale ? 0 : 4);
		else
		{
			JAR_BeginSaberBlade(a);
			JAR_SaberResolve(a, d, 1, 0, 0, &hit);
		}
		const int rebound = test == Current || test == Previous ? LS_D1_B_ :
			test == Rotating ? LS_D1__L : LS_B1_TL;
		CHECK(guard->saberMove == (gap < 0 ? LS_A_TL2BR : gap > 1 ? LS_V1_TL : rebound));
		CHECK(guard->saberBlocked == (gap < 0 ? BLOCKED_NONE : BLOCKED_BOUNCE_MOVE));
		CHECK(attack->saberMove == (gap > 0 ? LS_A_TL2BR : LS_B1_TL));
	}
	level.previousTime = previous;
}

// Two opponents reach the same stationary blade before the defender's
// next Pmove. Each sweep has already put a body hit in its own queue.
static void SimultaneousCuts(void)
{
	static gameImport_t imports;
	trap = &imports;
	trap->ICARUS_IsRunning = ScriptRunning;
	trap->ICARUS_TaskIDPending = TaskPending;
	memset(&npc, 0, sizeof(npc));
	saberMoveData[LS_A_TL2BR].startQuad = Q_TL;
	g_npcspskill.integer = 0;
	for (int jedi = 0; jedi < 2; ++jedi)
	for (int rank = 1; rank <= 3; ++rank)
	for (int opposite = 0; opposite < 2; ++opposite)
	{
		const int target = jedi ? MAX_CLIENTS : 1;
		gentity_t *d = &g_entities[target];
		memset(clients, 0, sizeof(clients));
		memset(d, 0, sizeof(*d));
		d->s.number = target;
		d->s.eType = jedi ? ET_NPC : ET_PLAYER;
		d->NPC = jedi ? &npc : NULL;
		d->client = &clients[1];
		d->client->NPC_class = CLASS_JEDI;
		d->health = 100;
		d->client->saber[0].model[0] = 'a';
		d->client->saber[0].numBlades = 1;
		Blade(&d->client->saber[0].blade[0], 32, 0, 0, 0, 0, 0, 1);
		playerState_t *guard = &d->client->ps;
		guard->clientNum = target;
		guard->weapon = WP_SABER;
		guard->saberEntityNum = 91;
		guard->saberMove = LS_READY;
		guard->fd.forcePowerLevel[FP_SABER_DEFENSE] = rank;
		guard->viewheight = 26;
		guard->origin[0] = 16;
		int deadline = 0;
		for (int n = 0; n < 2; ++n)
		{
			const int id = jedi ? n : MAX_CLIENTS + n;
			gentity_t *a = &g_entities[id];
			memset(a, 0, sizeof(*a));
			a->s.number = id;
			a->s.eType = jedi ? ET_PLAYER : ET_NPC;
			a->NPC = jedi ? NULL : &npc;
			a->client = &clients[n*2];
			a->health = 100;
			playerState_t *cut = &a->client->ps;
			cut->clientNum = id;
			cut->weapon = WP_SABER;
			cut->saberEntityNum = 90 + n*2;
			cut->weaponstate = WEAPON_FIRING;
			cut->saberMove = LS_A_TL2BR;
			bladeInfo_t *blade = &a->client->saber[0].blade[0];
			const int side = n && opposite ? -1 : 1;
			Blade(blade, 0, -12*side, 12*side, 12, 1, 0, 0);
			jarBladeContact_t hit;
			CHECK(JAR_BladeContact(blade, d->client, &hit));
			CHECK(JAR_SaberGuard(guard, hit.position) == (side > 0 ? LS_PARRY_UR : LS_PARRY_UL));
			CHECK(JAR_SaberExchange(a, d, 1, 0));
			CHECK(JAR_SaberExchange(a, d, 2, 0) == (rank >= 2));
			CHECK(!JAR_SaberExchange(a, d, 3, 0));
			if (n)
			{
				guard->saberBlocked = BLOCKED_PARRY_BROKEN;
				CHECK(!JAR_SaberExchange(a, d, 1, 0));
				guard->saberBlocked = BLOCKED_BOUNCE_MOVE;
				guard->saberMove = LS_K1_T_;
				CHECK(!JAR_SaberExchange(a, d, 1, 0));
				guard->saberMove = LS_PARRY_UR;
			}
			numVictims = 0;
			JAR_BeginSaberBlade(a);
			numVictims = 1;
			victimEntityNum[0] = target;
			victimHitEffectDone[0] = qfalse;
			totalDmg[0] = 3;
			JAR_SaberResolve(a, d, 1, 0, 0, &hit);
			CHECK(victimEntityNum[0] == ENTITYNUM_NONE);
			CHECK(cut->saberMove == LS_B1_TL && cut->saberBlocked == BLOCKED_BOUNCE_MOVE);
			CHECK(guard->saberMove == LS_PARRY_UR && guard->saberBlocked == BLOCKED_BOUNCE_MOVE);
			CHECK(guard->weaponTime == (jedi ? 0 : bg_parryDebounce[rank]));
			if (!n) deadline = guard->fd.forcePowerDebounce[FP_SABER_DEFENSE];
			CHECK((deadline > level.time) == jedi && guard->fd.forcePowerDebounce[FP_SABER_DEFENSE] == deadline);
		}
	}
}

// The blade in the left hand can still be parried while the right
// hilt is away. SP clears that blade's damage without playing a
// deflection, breaking a parry or recalling the missing hilt.
static void OffhandParries(void)
{
	static gameImport_t imports;
	trap = &imports;
	trap->ICARUS_IsRunning = ScriptRunning;
	trap->ICARUS_TaskIDPending = TaskPending;
	memset(&npc, 0, sizeof(npc));
	d_saberSPStyleDamage.integer = 1;
	for (int seat = 0; seat < JAR_CS_PLAYERS; ++seat)
	for (int jedi = 0; jedi < 2; ++jedi)
	for (int loose = 0; loose < 2; ++loose)
	for (int side = -1; side <= 1; side += 2)
	for (int mode = 0; mode < 3; ++mode)
	for (int power = 1; power <= 2; ++power)
	{
		memset(clients, 0, sizeof(clients));
		gentity_t *player = &g_entities[seat], *enemy = &g_entities[MAX_CLIENTS];
		memset(player, 0, sizeof(*player));
		memset(enemy, 0, sizeof(*enemy));
		player->s.number = seat;
		player->s.eType = ET_PLAYER;
		player->client = &clients[0];
		enemy->s.number = MAX_CLIENTS;
		enemy->s.eType = ET_NPC;
		enemy->client = &clients[1];
		enemy->client->playerTeam = NPCTEAM_ENEMY;
		enemy->client->NPC_class = CLASS_JEDI;
		enemy->NPC = &npc;
		gentity_t *a = jedi ? player : enemy, *d = jedi ? enemy : player;
		a->health = d->health = 100;
		playerState_t *cut = &a->client->ps, *guard = &d->client->ps;
		cut->clientNum = a->s.number;
		guard->clientNum = d->s.number;
		cut->weapon = guard->weapon = WP_SABER;
		cut->saberMove = LS_A_TL2BR;
		cut->weaponstate = WEAPON_FIRING;
		cut->saberInFlight = qtrue;
		cut->saberEntityNum = loose ? 0 : 90;
		guard->saberEntityNum = 91;
		guard->fd.forcePowerLevel[FP_SABER_DEFENSE] = 3;
		guard->viewheight = 26;
		guard->origin[0] = 16;
		a->client->saber[1].model[0] = d->client->saber[0].model[0] = 's';
		a->client->saber[1].numBlades = d->client->saber[0].numBlades = 1;
		bladeInfo_t *blade = &a->client->saber[1].blade[0];
		Blade(blade, 0, -12*side, 12*side, 12, 1, 0, 0);
		Blade(&d->client->saber[0].blade[0], 32, 0, 0, 0, 0, 0, 1);
		jarBladeContact_t hit;
		CHECK(JAR_BladeContact(blade, d->client, &hit));
		const int direction = side > 0 ? LS_PARRY_UR : LS_PARRY_UL;
		CHECK(JAR_SaberGuard(guard, hit.position) == direction);
		guard->saberMove = LS_A_TL2BR;
		guard->weaponstate = WEAPON_FIRING;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		guard->weaponstate = WEAPON_READY;
		guard->saberMove = LS_READY;
		CHECK(!JAR_SaberExchange(a, d, power, 0));
		CHECK(!JAR_SaberExchange(a, d, 3, 1));
		campaign = qfalse;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		campaign = qtrue;
		// These cases keep their original multiplayer handling.
		authored = qfalse;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		authored = qtrue;
		player->r.svFlags |= SVF_BOT;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		player->r.svFlags &= ~SVF_BOT;
		g_saberRealisticCombat.integer = 1;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		g_saberRealisticCombat.integer = 0;
		cut->saberHolstered = 1;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		cut->saberHolstered = 0;
		cut->brokenLimbs = (1 << BROKENLIMB_LARM);
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		cut->brokenLimbs = 0;
		guard->saberInFlight = qtrue;
		CHECK(!JAR_SaberExchange(a, d, power, 1));
		guard->saberInFlight = qfalse;
		if (mode == 1)
		{
			guard->saberMove = direction;
			guard->weaponTime = 130;
		}
		else if (mode == 2)
		{
			guard->saberMove = LS_PARRY_UP;
			guard->saberBlocked = BLOCKED_BOUNCE_MOVE;
		}
		CHECK(JAR_SaberExchange(a, d, power, 1));
		numVictims = 0;
		JAR_BeginSaberBlade(a);
		numVictims = 1;
		victimEntityNum[0] = d->s.number;
		victimHitEffectDone[0] = qfalse;
		totalDmg[0] = 12;
		JAR_SaberResolve(a, d, power, 1, 0, &hit);
		CHECK(victimEntityNum[0] == ENTITYNUM_NONE);
		CHECK(cut->saberMove == LS_A_TL2BR && !cut->saberBlocked && !cut->saberEventFlags);
		CHECK(cut->saberInFlight && cut->saberEntityNum == (loose ? 0 : 90));
		CHECK(guard->saberEventFlags == SEF_PARRIED);
		CHECK(guard->saberMove == (mode == 2 ? LS_PARRY_UP : direction));
		CHECK(guard->saberBlocked == (mode == 1 ? BLOCKED_NONE : BLOCKED_BOUNCE_MOVE));
		if (mode == 1) CHECK(guard->weaponTime == 130);

		// The held cut has no recoil. Its intermediate samples can
		// still reach the defender before the next solo damage tick.
		const int start = level.time;
		for (int dt = 0; dt <= 50; ++dt)
		{
			level.time = start + dt;
			CHECK(JAR_OffhandCovered(a, d, 1, 0) == (dt < 48));
			CHECK(!JAR_OffhandCovered(a, d, 0, 0));
			CHECK(!JAR_OffhandCovered(a, d, 1, 1));
			CHECK(!JAR_OffhandCovered(d, a, 1, 0));
		}
		level.time = start + 25;
		cut->saberMove = LS_A_T2B;
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		cut->saberMove = LS_A_TL2BR;
		cut->torsoFlip = qtrue;
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		cut->torsoFlip = qfalse;
		cut->saberInFlight = qfalse;
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		cut->saberInFlight = qtrue;
		player->client->respawnTime = level.time;
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		player->client->respawnTime = 0;
		player->s.number = (seat + 1) % JAR_CS_PLAYERS;
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		const int capacity = level.maxclients;
		level.maxclients = MAX_CLIENTS;
		const int outside[] = {-1, JAR_CS_PLAYERS, MAX_CLIENTS - 1};
		for (int i = 0; i < ARRAY_LEN(outside); ++i)
		{
			player->s.number = outside[i];
			CHECK(!JAR_SaberExchange(a, d, power, 1));
			CHECK(!JAR_OffhandRecord(a, d));
			CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		}
		level.maxclients = capacity;
		player->s.number = seat;
		campaign = qfalse;
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		campaign = qtrue;
		CHECK(JAR_OffhandCovered(a, d, 1, 0));
		memset(npc.jarSaberWound, 0, sizeof(npc.jarSaberWound));
		CHECK(!JAR_OffhandCovered(a, d, 1, 0));
		level.time = start;
	}
	numVictims = 0;
	d_saberSPStyleDamage.integer = 0;
}

static void JediRebound(void)
{
	static gameImport_t imports;
	trap = &imports;
	imports.ICARUS_IsRunning = ScriptRunning;
	imports.ICARUS_TaskIDPending = TaskPending;
	gentity_t *self = &g_entities[MAX_CLIENTS], *foe = &g_entities[0];
	enum { LIVE, PRESSURE, DROPPED, DUAL_PRIMARY, STAFF_PRIMARY, MATCH_STRAFE, NEAR_STRAFE,
		OFF, SINGLE_OFF, THROWN, SIDE_EXIT, RISE, CROSS,
		HANGING, QUIET, DIRECTED, WRONG_CLASS, SCRIPTED_DROP,
		CONTROLLED, SCRIPT, BUSY, SCENE, OTHER, DUEL, FLIGHT, DROID, LEGACY,
		WAITING, BLOCKED, FAR, BEHIND, LOST, DEAD, DISARMED, FORCE, PAIN, EXHAUSTED,
		LIMIT, REUSED, RETREAT, ESCAPE, CAST, STALE, STOPPED, COUNT };
	for (int test = 0; test < COUNT; ++test)
	{
		memset(self, 0, sizeof(*self));
		memset(foe, 0, sizeof(*foe));
		memset(&npc, 0, sizeof(npc));
		memset(clients, 0, sizeof(clients));
		self->inuse = foe->inuse = qtrue;
		self->s.eType = ET_NPC;
		self->s.number = MAX_CLIENTS;
		self->health = 100;
		self->client = &clients[1];
		self->NPC = &npc;
		self->enemy = test == LOST ? NULL : foe;
		self->client->NPC_class = test == DROID ? CLASS_SABER_DROID : CLASS_REBORN;
		self->client->playerTeam = NPCTEAM_ENEMY;
		self->client->enemyTeam = NPCTEAM_PLAYER;
		self->client->saber[0].blade[0].lengthMax = 40;
		self->client->saber[0].maxChain = test == LIMIT ? 1 : 2;
		self->painDebounceTime = test == PAIN ? level.time + 1 : 0;
		npc.scriptFlags = SCF_LOOK_FOR_ENEMIES | (test == STOPPED ? SCF_DONT_FIRE : 0);
		if (test == DROPPED || (test >= HANGING && test <= SCRIPTED_DROP))
		{
			npc.scriptFlags |= SCF_IGNORE_ALERTS;
			if (test != QUIET) self->spawnflags |= JSF_AMBUSH;
			if (test == DIRECTED) npc.scriptFlags |= SCF_LOCKED_ENEMY;
			if (test == WRONG_CLASS) self->client->NPC_class = CLASS_KYLE;
			self->client->noclip = test == HANGING;
		}
		foe->s.eType = ET_PLAYER;
		foe->health = test == DEAD ? 0 : 100;
		foe->client = &clients[0];
		foe->client->pers.connected = CON_CONNECTED;
		foe->client->ps.weapon = test == DISARMED ? WP_BLASTER : WP_SABER;
		foe->client->ps.saberEntityNum = 66;
		foe->client->ps.fd.saberAnimLevelBase = test == STAFF_PRIMARY ? SS_STAFF :
			test == SINGLE_OFF ? SS_FAST : SS_DUAL;
		foe->client->ps.saberHolstered = test == OFF ? 2 :
			(test == DUAL_PRIMARY || test == STAFF_PRIMARY || test == SINGLE_OFF || test == THROWN);
		foe->client->ps.saberInFlight = test == THROWN;
		foe->r.currentOrigin[0] = test == FAR ? 320 : test == BEHIND ? -42 : 52;
		playerState_t *ps = &self->client->ps;
		ps->clientNum = MAX_CLIENTS;
		ps->weapon = WP_SABER;
		ps->fd.saberAnimLevel = SS_FAST;
		ps->saberEntityNum = 67;
		ps->saberBlocked = test == STALE ? BLOCKED_TOP : BLOCKED_NONE;
		ps->saberInFlight = test == FLIGHT;
		ps->duelInProgress = test == DUEL;
		ps->fd.forceRageRecoveryTime = test == EXHAUSTED ? ps->commandTime + 1 : 0;
		ps->fd.forcePowersActive = test == CAST ? 1 << FP_DRAIN : 0;
		// Backpedalling is common at contact. One fighter can break
		// away, or both can move together and stay blade to blade.
		pm->cmd.forwardmove = test == RETREAT || test == PRESSURE ? -127 : 0;
		ps->velocity[0] = pm->cmd.forwardmove ? -240 : 0;
		foe->client->ps.velocity[0] = test == ESCAPE ? 240 : test == PRESSURE ? -240 : 0;
		// The same radial speed can describe a close exchange or a
		// full-speed dodge beyond the tip before the next cut starts.
		if (test == MATCH_STRAFE || test == NEAR_STRAFE || test == SIDE_EXIT)
			foe->client->ps.velocity[1] = test == NEAR_STRAFE ? 180 : 250;
		if (test == MATCH_STRAFE) ps->velocity[1] = 250;
		if (test == RISE) foe->client->ps.velocity[2] = 320;
		if (test == CROSS)
		{
			ps->velocity[1] = -140;
			foe->client->ps.velocity[1] = 140;
		}
		pm->cmd.buttons = test == FORCE ? BUTTON_FORCEGRIP : 0;
		waiting = test == WAITING;
		obstructed = test == BLOCKED;
		authored = test != OTHER;
		possessed = test == CONTROLLED;
		scripted = test == SCRIPT;
		pendingTask = test == BUSY || test == SCRIPTED_DROP ? TID_ANIM_UPPER : -1;
		scene = test == SCENE;
		campaign = test != LEGACY;
		// A selected straight bounce must reach PM_ApplySaberContact.
		// Keep the original attack handler for all other contacts.
		if (test == LIVE) {
			for (int bounce = LS_B1_BR; bounce <= LS_B1_BL; ++bounce) {
				ps->saberMove = bounce;
				CHECK(JAR_StraightBounceBlock(self, foe, LS_A_BL2TR) == BLOCKED_BOUNCE_MOVE);
				CHECK(ps->saberMove == bounce && !ps->saberBlocked);
			}
			CHECK(JAR_StraightBounceBlock(self, foe, LS_STABDOWN) == BLOCKED_ATK_BOUNCE);
			CHECK(JAR_StraightBounceBlock(self, foe, LS_R_BL2TR) == BLOCKED_ATK_BOUNCE);
			ps->saberMove = LS_D1_B_;
			CHECK(JAR_StraightBounceBlock(self, foe, LS_A_BL2TR) == BLOCKED_ATK_BOUNCE);
			ps->saberMove = LS_B1_BL;
			ps->saberLockTime = level.time + 1;
			CHECK(JAR_StraightBounceBlock(self, foe, LS_A_BL2TR) == BLOCKED_ATK_BOUNCE);
			ps->saberLockTime = 0;
			CHECK(JAR_StraightBounceBlock(foe, self, LS_A_BL2TR) == BLOCKED_ATK_BOUNCE);
		}
		if (test == OFF || test == SINGLE_OFF || test == THROWN || test == DIRECTED ||
			test == CONTROLLED || test == SCRIPT || test == BUSY || test == SCENE || test == OTHER ||
			test == DUEL || test == FLIGHT || test == DROID || test == LEGACY || test == WAITING ||
			test == DEAD || test == DISARMED || test == STALE || test == STOPPED) {
			ps->saberMove = LS_B1_T_;
			CHECK(JAR_StraightBounceBlock(self, foe, LS_A_BL2TR) == BLOCKED_ATK_BOUNCE);
		}
		// The old alert order must still prevent a change of focus.
		if (test == DROPPED) CHECK(!JAR_JediFreeToChoose(self));
		playerState_t copy = *ps;
		if (test == REUSED) ps = &copy;
		for (int move = LS_B1_BR; move <= LS_D1_B_; ++move)
		{
			ps->saberMove = move;
			ps->saberAttackChainCount = 1;
			saberMoveData_t saved = saberMoveData[move];
			saberMoveData[move].chain_idle = LS_R_BL2TR;
			saberMoveData[move].chain_attack = LS_T1_T__BL;
			pml.saberSeed = 1103;
			// A held attack gets its own kata check in PM_WeaponLightsaber.
			// Do not consume the limit or the random stream here.
			// Bottom deflection is outside the held-input replacement path.
			const qboolean bottom = move == LS_D1_B_;
			const qboolean keep = !bottom && (test <= NEAR_STRAFE || test == EXHAUSTED || test == LIMIT);
			CHECK(PM_HeldSaberBounce(ps, LS_A_TR2BL) == (keep ? LS_A_TR2BL : LS_T1_T__BL));
			CHECK(PM_HeldSaberBounce(ps, LS_T1_TR_BR) == (keep ? LS_T1_TR_BR : LS_T1_T__BL));
			CHECK(PM_HeldSaberBounce(ps, LS_NONE) == LS_T1_T__BL);
			CHECK(PM_HeldSaberBounce(ps, LS_STABDOWN) == LS_T1_T__BL);
			CHECK(ps->saberAttackChainCount == 1 && pml.saberSeed == 1103);
			const int follow = bottom ? LS_T1_BR_BL : LS_T1_T__BL;
			const int idle = bottom ? LS_READY : LS_R_BL2TR;
			CHECK(PM_ReleasedSaberBounce(ps) == (test <= NEAR_STRAFE ? follow : idle));
			CHECK(ps->saberAttackChainCount == (test <= NEAR_STRAFE ? 2 : 1));
			CHECK(pml.saberSeed == 1103);
			saberMoveData[move] = saved;
		}
	}
	pm->cmd.forwardmove = pm->cmd.buttons = 0;
	waiting = obstructed = possessed = scripted = scene = qfalse;
	authored = campaign = qtrue;
	pendingTask = -1;
}

static void RepeatJediParry(void)
{
	// On the first ready command the torso can still display the last
	// guard with no time left. Another player's cut selects it again.
	static animation_t clips[MAX_TOTALANIMATIONS];
	static gameImport_t imports;
	trap = &imports;
	imports.ICARUS_IsRunning = ScriptRunning;
	imports.ICARUS_TaskIDPending = TaskPending;
	gentity_t *d = &g_entities[MAX_CLIENTS];
	enum { LIVE, CONTROLLED, SCRIPT, PENDING, SCENE, UNAUTHORED, LOCK, FLIGHT,
		OTHER_WEAPON, BUSY, NOT_QUEUED, OTHER_ACTOR, LEGACY, COUNT };
	for (int style = SS_DUAL; style <= SS_STAFF; ++style)
	for (int test = 0; test < COUNT; ++test) {
		memset(d, 0, sizeof(*d));
		memset(&npc, 0, sizeof(npc));
		memset(&clients[1], 0, sizeof(clients[1]));
		d->s.number = MAX_CLIENTS;
		d->s.eType = ET_NPC;
		d->health = 100;
		d->inuse = qtrue;
		d->client = &clients[1];
		d->NPC = &npc;
		d->client->NPC_class = CLASS_REBORN;
		playerState_t *ps = &d->client->ps;
		ps->clientNum = d->s.number;
		ps->weapon = test == OTHER_WEAPON ? WP_BLASTER : WP_SABER;
		ps->fd.saberAnimLevel = style;
		ps->saberBlocked = test == NOT_QUEUED ? BLOCKED_NONE : BLOCKED_BOUNCE_MOVE;
		ps->saberMove = LS_PARRY_UP;
		ps->saberLockTime = test == LOCK ? level.time + 1 : 0;
		ps->saberInFlight = test == FLIGHT;
		if (test == BUSY) npc.scriptFlags = SCF_DONT_FIRE;
		authored = test != UNAUTHORED;
		possessed = test == CONTROLLED;
		scripted = test == SCRIPT;
		pendingTask = test == PENDING ? TID_ANIM_UPPER : -1;
		scene = test == SCENE;
		campaign = test != LEGACY;
		ps->torsoAnim = reactionClip = style == SS_DUAL ? BOTH_P6_S6_T_ : BOTH_P7_S7_T_;
		clips[reactionClip].numFrames = 2;
		clips[reactionClip].frameLerp = 50;
		playerState_t copy = *ps;
		if (test == OTHER_ACTOR) ps = &copy;
		qboolean restart = PM_RestartSaberContact(ps, ps->saberMove, reactionClip);
		CHECK(restart == (test == LIVE));
		if (restart) {
			BG_SetAnim(ps, clips, SETANIM_TORSO, reactionClip,
				SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_HOLDLESS | SETANIM_FLAG_RESTART);
			CHECK(ps->torsoFlip && ps->torsoTimer == 49);
		}

		// The AI can select a direction before either blade touches.
		// A ready move may still be showing the last parry's clip.
		ps->torsoTimer = ps->torsoFlip = 0;
		ps->saberBlocked = test == NOT_QUEUED ? BLOCKED_TOP_PROJ : BLOCKED_TOP;
		for (int ready = 0; ready < 2; ++ready) {
			ps->saberMove = ready ? LS_READY : LS_PARRY_UP;
			CHECK(PM_CampaignSwingGuard(ps) == (test == LIVE ? d : NULL));
			CHECK(PM_RestartSaberContact(ps, LS_PARRY_UP, reactionClip) == (test == LIVE));
			CHECK(!PM_RestartSaberContact(ps, LS_PARRY_UP, BOTH_STAND1));
		}
		ps->saberMove = LS_A_TL2BR;
		CHECK(!PM_CampaignSwingGuard(ps));
		CHECK(!PM_RestartSaberContact(ps, LS_PARRY_UP, reactionClip));

		// Check the final reflection separately from the lower-left parry.
		// Both prediction and a physical hit can select it.
		const int low = style == SS_DUAL ? BOTH_P6_S6_BL : BOTH_P7_S7_BL;
		CHECK(PM_StyleGuardAnim(ps, LS_PARRY_LL, BOTH_P1_S1_BL) == low);
		CHECK(PM_StyleGuardAnim(ps, LS_REFLECT_LL, BOTH_P1_S1_BL) ==
			(test == LIVE || test == NOT_QUEUED ? low : BOTH_P1_S1_BL));

		// A physical impact can leave the same flag as a prediction.
		// Only the forecast on this actor and frame can renew a clip.
		npc.scriptFlags |= SCF_LOOK_FOR_ENEMIES;
		d->client->playerTeam = NPCTEAM_ENEMY;
		d->client->enemyTeam = NPCTEAM_PLAYER;
		ps->saberEntityNum = 300;
		ps->fd.forcePowerLevel[FP_SABER_DEFENSE] = 3;
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time + 100;
		ps->saberMove = LS_REFLECT_UP;
		ps->saberBlocked = BLOCKED_TOP_PROJ;
		CHECK(!PM_CampaignBoltGuard(ps));
		if (test != NOT_QUEUED) JAR_JediNoteBolt(d, EVASION_PARRY);
		CHECK(PM_CampaignBoltGuard(ps) == (test == LIVE ? d : NULL));
		CHECK(PM_RestartSaberContact(ps, LS_REFLECT_UP, reactionClip) == (test == LIVE));
		CHECK(!PM_RestartSaberContact(ps, LS_REFLECT_UP, BOTH_STAND1));
		++level.framenum;
		CHECK(!PM_CampaignBoltGuard(ps));
		CHECK(!PM_RestartSaberContact(ps, LS_REFLECT_UP, reactionClip));
	}
	reactionClip = 0;
	campaign = qtrue;
}

// A forecast is not a parry. Only switch an autonomous duelist's attention
// after the second player's blade actually meets its guard.
static void ParriedOpponent(void)
{
	static gameImport_t imports;
	trap = &imports;
	trap->ICARUS_IsRunning = ScriptRunning;
	trap->ICARUS_TaskIDPending = TaskPending;
	jarBladeContact_t hit = {0};
	VectorSet(hit.axis[0], 1, 0, 0);
	VectorSet(hit.axis[1], 0, 0, 1);
	VectorSet(hit.motion[0], 0, 1, 0);
	numVictims = 0;
	enum { READY, QUEUED, COVERING, CURRENT, NO_FOCUS, ORDERED, SCRIPT, TASK, CHARMED,
		FROZEN, CINEMATIC, ALLY, BOT, LEAVING, PROTECTED, RUNTIME, CASES };
	for (int seat = 0; seat < JAR_CS_PLAYERS; ++seat)
	for (int test = 0; test < CASES; ++test)
	{
		gentity_t *a = &g_entities[seat], *d = &g_entities[MAX_CLIENTS];
		gentity_t *other = &g_entities[(seat + 1) % JAR_CS_PLAYERS];
		memset(clients, 0, sizeof(clients));
		memset(&npc, 0, sizeof(npc));
		gentity_t *actors[] = { a, d, other };
		for (int i = 0; i < ARRAY_LEN(actors); ++i)
		{
			gentity_t *actor = actors[i];
			memset(actor, 0, sizeof(*actor));
			actor->s.number = (int)(actor - g_entities);
			actor->s.eType = actor == d ? ET_NPC : ET_PLAYER;
			actor->inuse = qtrue;
			actor->health = 100;
			actor->client = &clients[i];
			clients[i].pers.connected = CON_CONNECTED;
			clients[i].playerTeam = actor == d ? NPCTEAM_ENEMY : NPCTEAM_PLAYER;
			clients[i].ps.clientNum = actor->s.number;
			clients[i].ps.weapon = WP_SABER;
			clients[i].ps.saberEntityNum = 90 + i;
		}
		d->NPC = &npc;
		npc.scriptFlags = SCF_LOOK_FOR_ENEMIES;
		npc.behaviorState = npc.tempBehavior = BS_DEFAULT;
		d->client->enemyTeam = NPCTEAM_PLAYER;
		d->client->NPC_class = CLASS_REBORN;
		d->enemy = test == CURRENT ? a : test == NO_FOCUS ? NULL : other;
		gentity_t *original = d->enemy;
		gentity_t *prior = test == QUEUED ? &g_entities[(seat + 2) % JAR_CS_PLAYERS] : a;
		d->lastEnemy = prior;
		a->client->ps.weaponstate = WEAPON_FIRING;
		a->client->ps.saberMove = LS_A_TL2BR;
		playerState_t *guard = &d->client->ps;
		guard->saberMove = test == COVERING ? LS_PARRY_UP : test == QUEUED ? LS_PARRY_UL : LS_READY;
		guard->weaponTime = test == COVERING ? 100 : 0;
		guard->saberBlocked = test == QUEUED ? BLOCKED_BOUNCE_MOVE : BLOCKED_NONE;
		guard->fd.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
		if (test == ORDERED) npc.scriptFlags |= SCF_LOCKED_ENEMY;
		if (test == CHARMED) npc.charmedTime = level.time + 1;
		if (test == FROZEN) d->r.svFlags |= SVF_ICARUS_FREEZE;
		if (test == CINEMATIC) npc.behaviorState = BS_CINEMATIC;
		if (test == ALLY) d->client->playerTeam = NPCTEAM_PLAYER;
		if (test == BOT) a->r.svFlags |= SVF_BOT;
		if (test == LEAVING) a->client->pers.connected = CON_DISCONNECTED;
		if (test == PROTECTED) a->flags |= FL_DONT_SHOOT;
		scripted = test == SCRIPT;
		pendingTask = test == TASK ? TID_ANGLE_FACE : -1;
		authored = test != RUNTIME;
		switches = 0;
		CHECK(JAR_SaberExchange(a, d, 1, 0) && d->enemy == original && !switches);
		JAR_SaberResolve(a, d, 1, 0, 0, &hit);
		CHECK(guard->saberEventFlags & SEF_PARRIED);
		CHECK(switches == (test <= COVERING));
		CHECK(d->enemy == (test <= COVERING ? a : original));
		CHECK(d->lastEnemy == (test <= COVERING && prior == a ? NULL : prior));
		if (test == QUEUED) CHECK(guard->saberMove == LS_PARRY_UL);
	}
	scripted = qfalse;
	authored = qtrue;
	pendingTask = -1;
}

static void JediRecovery(void)
{
	static gameImport_t imports;
	trap = &imports;
	trap->ICARUS_IsRunning = ScriptRunning;
	trap->ICARUS_TaskIDPending = TaskPending;
	jarBladeContact_t hit = {0};
	VectorSet(hit.axis[0], 1, 0, 0);
	VectorSet(hit.axis[1], 0, 0, 1);
	VectorSet(hit.motion[0], 0, 1, 0);
	numVictims = 0;
	enum { FIRST, SHORTER, LONGER, QUEUED, TURNING, COUNTER, OTHER_CLASS,
		RUNTIME_SPAWN, LOCKED, FROZEN, CINEMATIC, SCRIPTING, NAVIGATING, SCENARIOS };
	for (int ally = 0; ally < 2; ++ally)
	for (int skill = 0; skill < 3; ++skill)
	for (int test = 0; test < SCENARIOS; ++test)
	{
		gentity_t *a = &g_entities[ally ? MAX_CLIENTS + 1 : 1], *d = &g_entities[MAX_CLIENTS];
		memset(a, 0, sizeof(*a));
		memset(d, 0, sizeof(*d));
		memset(clients, 0, sizeof(clients));
		memset(&npc, 0, sizeof(npc));
		a->s.eType = ally ? ET_NPC : ET_PLAYER;
		a->s.number = ally ? MAX_CLIENTS + 1 : 1;
		if (ally) a->NPC = &npc;
		d->s.eType = ET_NPC;
		d->s.number = MAX_CLIENTS;
		d->NPC = &npc;
		a->client = &clients[0];
		d->client = &clients[1];
		a->health = d->health = 100;
		a->client->playerTeam = ally ? NPCTEAM_ENEMY : NPCTEAM_PLAYER;
		d->client->playerTeam = ally ? NPCTEAM_PLAYER : NPCTEAM_ENEMY;
		d->client->NPC_class = ally ? CLASS_JEDI : CLASS_REBORN;
		npc.behaviorState = ally ? BS_FOLLOW_LEADER : BS_DEFAULT;
		npc.rank = RANK_CREWMAN;
		g_npcspskill.integer = skill;
		playerState_t *attack = &a->client->ps, *guard = &d->client->ps;
		attack->weapon = guard->weapon = WP_SABER;
		attack->saberEntityNum = 90;
		guard->saberEntityNum = 91;
		attack->weaponstate = WEAPON_FIRING;
		attack->saberMove = LS_A_TL2BR;
		guard->clientNum = d->s.number;
		guard->saberMove = LS_READY;
		guard->fd.forcePowerLevel[FP_SABER_DEFENSE] = 3;
		int *deadline = &guard->fd.forcePowerDebounce[FP_SABER_DEFENSE];
		*deadline = test == FIRST ? 0 : level.time + (test == LONGER ? 1200 : 25);
		int expected = *deadline;
		if (test == QUEUED) guard->saberBlocked = BLOCKED_UPPER_LEFT;
		if (test == TURNING) guard->saberMove = LS_PARRY_UL;
		if (test == COUNTER) { guard->saberMove = LS_PARRY_UP; guard->weaponTime = 100; }
		if (test == OTHER_CLASS) d->client->NPC_class = CLASS_STORMTROOPER;
		if (test == LOCKED) npc.scriptFlags = SCF_LOCKED_ENEMY;
		if (test == FROZEN) d->r.svFlags = SVF_ICARUS_FREEZE;
		if (test == CINEMATIC) npc.behaviorState = BS_CINEMATIC;
		authored = test != RUNTIME_SPAWN;
		scripted = test == SCRIPTING;
		pendingTask = test == NAVIGATING ? TID_MOVE_NAV : -1;

		campaign = qfalse;
		CHECK(!JAR_SaberExchange(a, d, 1, 0));
		campaign = qtrue;

		if (test == FIRST)
		{
			// A bolt that arrived first keeps the usual projectile pose.
			guard->saberBlocked = BLOCKED_UPPER_RIGHT_PROJ;
			CHECK(!JAR_JediPendingMove(d) && !JAR_SaberExchange(a, d, 1, 0));
			guard->saberBlocked = BLOCKED_NONE;
			CHECK(!JAR_JediPendingMove(d));
		}

		// Only a fresh contact rolls the AI's defense cooldown here.
		// The weapon gets a separate roll when movement plays the guard.
		Rand_Init(1225);
		if (test == FIRST || test == SHORTER || test == LONGER)
		{
			const int until = level.time + (400 >> skill) * Q_irand(1, 2);
			if (expected < until) expected = until;
		}
		const int next = Q_irand(0, 32767);
		Rand_Init(1225);
		CHECK(JAR_SaberExchange(a, d, 1, 0));
		JAR_BeginSaberBlade(a);
		JAR_SaberResolve(a, d, 1, 0, 0, &hit);
		CHECK(guard->saberBlocked == BLOCKED_BOUNCE_MOVE);
		CHECK(guard->saberMove == (test == COUNTER ? LS_K1_T_ : LS_PARRY_UP));
		CHECK(*deadline == expected && Q_irand(0, 32767) == next);
		if (test == FIRST)
		{
			// A later bolt must leave this parry for the next NPC command.
			CHECK(JAR_JediPendingMove(d) && JAR_JediPendingContact(d));
			possessed = qtrue;
			CHECK(!JAR_JediPendingMove(d));
			possessed = qfalse;
			campaign = qfalse;
			CHECK(!JAR_JediPendingMove(d));
			campaign = qtrue;
		}
		if (test == RUNTIME_SPAWN || test == CINEMATIC)
			CHECK(!JAR_JediPendingMove(d));
		// The animation stub supplies a 230 ms hold. A normal campaign
		// parry uses the solo crewman's weapon delay, even when the
		// previous Force cooldown was longer or the guard changed side.
		const int seed = 1179 + test * 263;
		Rand_Init(seed);
		int weapon = 230;
		if (test == FIRST || test == SHORTER || test == LONGER || test == QUEUED || test == TURNING)
			weapon = (400 >> skill) * Q_irand(1, 2);
		const int following = Q_irand(0, 32767);
		Rand_Init(seed);
		pm->ps = guard;
		PM_ApplySaberContact();
		CHECK(!JAR_JediPendingMove(d));
		CHECK(guard->weaponTime == weapon && guard->torsoTimer == 230);
		CHECK(!guard->saberBlocked && *deadline == expected && Q_irand(0, 32767) == following);
	}
	authored = qtrue;
	scripted = qfalse;
	pendingTask = -1;
}
#endif

int main(void)
{
#ifdef _GAME
	level.maxclients = JAR_CS_PLAYERS;
	level.time = 1000;
	SaberDrops();
	SaberWounds();
	TurnedJedi();
	Crossings();
	BladeSurfaces();
	FastSweeps();
	BladeHistory();
	InitialOverlap();
	SwingArcs();
	GrazingCuts();
	Directions();
	MissileGuardDirections();
	BladeBarriers();
	Exchange();
	MovingDefender();
	JediRecovery();
	ParriedOpponent();
	RepeatJediParry();
	SimultaneousCuts();
	OffhandParries();
	CommittedCasts();
	SharedLock();
	MissedGuards();
	JediRebound();
#else
	cgs.gametype = GT_FFA;
	LockPrediction();
#endif
	SaberClocks();
	LongChains();
	CampaignCombos();
	Predictions();
	RepeatedReactions();
	ReleasedPlayerBounce();
	printf("%d saber checks passed\n", checks);
	return 0;
}
