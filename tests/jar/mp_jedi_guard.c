// SPDX-License-Identifier: GPL-2.0-only
// Exercise the server's campaign guard decisions without loading the game.
#include "game/b_local.h"
#include "game/g_jar_jedi_guard.h"
#include "game/g_jar_jedi_throw.h"
#include "game/g_jar_jedi_lock.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

level_locals_t level;
static gentity_t actor;
static gNPC_t brain;
static gclient_t client;
static qboolean campaign, autonomous, scene;
static gameImport_t imports;
gameImport_t *trap = &imports;
static const gentity_t *inactive, *friendly;

qboolean JAR_CampaignActor(const gentity_t *self) { return campaign && self == &actor; }
qboolean JAR_MP_AutonomousNPC(const gentity_t *self) { return autonomous && self->client && self->NPC; }
qboolean JAR_SceneActive(void) { return scene; }
qboolean NPC_PlayerInPlay(const gentity_t *player) { return player && player != inactive; }
qboolean NPC_ValidEnemyFor(const gentity_t *self, const gentity_t *other)
{
	return (self == &actor || self == &g_entities[MAX_CLIENTS]) && other != friendly;
}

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
	client.ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
	CHECK(JAR_JediPendingContact(&actor));
	campaign = qfalse;
	CHECK(!JAR_JediPendingContact(&actor));
	client.ps.saberBlocked = BLOCKED_PARRY_BROKEN;
	CHECK(JAR_JediPendingContact(&actor));
	client.ps.saberBlocked = BLOCKED_ATK_BOUNCE;
	CHECK(JAR_JediPendingContact(&actor));
	client.ps.saberBlocked = BLOCKED_NONE;
	campaign = qtrue;
	CHECK(!JAR_JediPendingContact(&actor));
	client.ps.torsoAnim = BOTH_TAVION_SCEPTERGROUND;
	client.ps.torsoTimer = 800;
	CHECK(JAR_JediLockedPose(&client.ps));
	client.ps.torsoAnim = BOTH_KYLE_PA_3;
	CHECK(JAR_JediLockedPose(&client.ps));
	client.ps.torsoAnim = BOTH_HANG_ATTACK;
	CHECK(JAR_JediLockedPose(&client.ps));
	client.ps.torsoTimer = 0;
	CHECK(!JAR_JediLockedPose(&client.ps));
	client.ps.torsoAnim = BOTH_STAND1;
	client.ps.torsoTimer = 800;
	CHECK(!JAR_JediLockedPose(&client.ps));
}

static void wallReach(void)
{
	const vec3_t right = {0, 1, 0};
	for (int sign = -1; sign <= 1; sign += 2) {
		const float sweep = 128 * sign;
		trace_t hit = {0};
		hit.plane.normal[1] = -sign;
		const int gaps[] = {0, 16, 24, 32, 33, 96, 128};
		for (int i = 0; i < ARRAY_LEN(gaps); ++i) {
			hit.fraction = gaps[i] / 128.0f;
			CHECK(JAR_JediWallGap(&hit, sweep, right, qtrue) == gaps[i]);
			CHECK(JAR_JediWallGap(&hit, sweep, right, qfalse) == gaps[i] * sign);
			CHECK(JAR_JediClearSweep(&hit, qtrue) == (gaps[i] == 128));
		}
		hit.startsolid = qtrue;
		CHECK(!JAR_JediClearSweep(&hit, qtrue) && JAR_JediClearSweep(&hit, qfalse));
		hit.fraction = 0.125f;
		CHECK(JAR_JediWallGap(&hit, sweep, right, qtrue) > 32);
		hit.startsolid = qfalse;
		hit.allsolid = qtrue;
		CHECK(JAR_JediWallGap(&hit, sweep, right, qtrue) > 32);
		hit.allsolid = qfalse;
		hit.contents = CONTENTS_BOTCLIP;
		CHECK(JAR_JediWallGap(&hit, sweep, right, qtrue) > 32);
		hit.contents = CONTENTS_SOLID;
		CHECK(JAR_JediWallGap(&hit, -sweep, right, qtrue) > 32);
		hit.plane.normal[1] = -sign * 0.6f;
		CHECK(JAR_JediWallGap(&hit, sweep, right, qtrue) > 32);
	}
}

// The launch platform ends after 48 units. Intersect the descending hull
// with a lower shelf, glass or a forbidden volume.
static int shelfDrop, shelfFlags, shelfSide, sweepCount;
static float shelfNormal;
static void traceLanding(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	CHECK(pass == actor.s.number && mins == actor.r.mins && maxs == actor.r.maxs);
	CHECK((mask & CONTENTS_BOTCLIP) && !(mask & CONTENTS_BODY));
	CHECK(++sweepCount <= 32 && (end[1] - start[1]) * shelfSide > 0);
	memset(tr, 0, sizeof(*tr));
	tr->fraction = 1;
	if (shelfFlags & CONTENTS_SOLID) {
		tr->startsolid = qtrue;
	} else if (shelfFlags & CONTENTS_BOTCLIP) {
		tr->contents = CONTENTS_BOTCLIP;
		tr->fraction = 0.5f;
	} else if (end[1] * shelfSide > 48 && end[2] + mins[2] <= -shelfDrop) {
		tr->endpos[2] = actor.r.currentOrigin[2] - shelfDrop;
		tr->fraction = (start[2] - tr->endpos[2]) / (start[2] - end[2]);
		tr->plane.normal[2] = shelfNormal;
		tr->entityNum = 10;
	}
}

static void sideLanding(void)
{
	const vec3_t right = {0, 1, 0};
	imports.Trace = traceLanding;
	actor.s.number = MAX_CLIENTS;
	actor.clipmask = MASK_NPCSOLID;
	VectorSet(actor.r.currentOrigin, 0, 0, 24.125f);
	actor.r.mins[2] = -24;
	client.ps.gravity = DEFAULT_GRAVITY;
	for (shelfSide = -1; shelfSide <= 1; shelfSide += 2) {
		for (int flip = 0; flip < 2; ++flip) {
			const float speed = shelfSide * (flip ? 150 : 200);
			const float lift = flip ? 262.222f : 200;
			shelfFlags = 0;
			shelfNormal = 1;
			const int drops[] = {0, 64, 400, 401, 640};
			for (int i = 0; i < ARRAY_LEN(drops); ++i) {
				shelfDrop = drops[i];
				sweepCount = 0;
				CHECK(JAR_JediSideLanding(&actor, right, speed, lift) == (shelfDrop <= 400));
			}
			shelfDrop = 0;
			client.ps.gravity = 0;
			sweepCount = 0;
			CHECK(!JAR_JediSideLanding(&actor, right, speed, lift) && sweepCount == 32);
			client.ps.gravity = DEFAULT_GRAVITY / 2;
			sweepCount = 0;
			CHECK(JAR_JediSideLanding(&actor, right, speed, lift) && sweepCount > 7);
			client.ps.gravity = DEFAULT_GRAVITY;
			sweepCount = 0;
			shelfFlags = CONTENTS_SOLID;
			CHECK(!JAR_JediSideLanding(&actor, right, speed, lift));
			sweepCount = 0;
			shelfFlags = CONTENTS_BOTCLIP;
			CHECK(!JAR_JediSideLanding(&actor, right, speed, lift));
			shelfFlags = 0;
			sweepCount = 0;
			shelfNormal = 0.4f;
			CHECK(!JAR_JediSideLanding(&actor, right, speed, lift));
			shelfNormal = 1;
			sweepCount = 0;
			g_entities[10].r.svFlags = SVF_GLASS_BRUSH;
			CHECK(!JAR_JediSideLanding(&actor, right, speed, lift));
			g_entities[10].r.svFlags = 0;
		}
		// A butterfly replaces vertical speed but carries the current stride.
		// Keep the same launch over a shallow shelf, in either direction.
		client.ps.gravity = DEFAULT_GRAVITY;
		shelfNormal = 1;
		shelfFlags = 0;
		brain.scriptFlags = 0;
		VectorSet(client.ps.velocity, 12, 165 * shelfSide, -600);
		shelfDrop = 64;
		sweepCount = 0;
		CHECK(JAR_JediButterflyAllowed(&actor, qtrue, 225));
		CHECK(sweepCount > 4);
		CHECK(client.ps.velocity[2] == -600);
		shelfDrop = 640;
		sweepCount = 0;
		CHECK(!JAR_JediButterflyAllowed(&actor, qtrue, 225) && sweepCount > 4);
		sweepCount = 0;
		CHECK(JAR_JediButterflyAllowed(&actor, qfalse, 225) && !sweepCount);
		VectorClear(client.ps.velocity);
		CHECK(JAR_JediButterflyAllowed(&actor, qtrue, 225) && !sweepCount);
		brain.scriptFlags = SCF_NO_ACROBATICS;
		CHECK(!JAR_JediButterflyAllowed(&actor, qtrue, 225) && !sweepCount);
		CHECK(JAR_JediButterflyAllowed(&actor, qfalse, 225) && !sweepCount);
		brain.scriptFlags = 0;
	}
	imports.Trace = NULL;
}

static void direction(void)
{
	const vec3_t right = {0, -1, 0}, fromLeft = {0, -1, 0}, fromRight = {0, 1, 0};
	const vec3_t down = {0, 0, -1}, straight = {-1, 0, 0};
	CHECK(JAR_JediHighGuard(-16, 0, fromLeft, right, qtrue, qtrue) == BLOCKED_UPPER_LEFT);
	CHECK(JAR_JediHighGuard(16, 0, fromRight, right, qtrue, qtrue) == BLOCKED_UPPER_RIGHT);
	CHECK(JAR_JediHighGuard(0, 0, fromLeft, right, qtrue, qtrue) == BLOCKED_UPPER_LEFT);
	CHECK(JAR_JediHighGuard(0, 0, fromRight, right, qtrue, qtrue) == BLOCKED_UPPER_RIGHT);
	CHECK(JAR_JediHighGuard(0, 6, down, right, qtrue, qtrue) == BLOCKED_TOP);
	CHECK(JAR_JediHighGuard(0, 0, straight, right, qtrue, qtrue) == BLOCKED_TOP);
	// Ordinary MP and projectile paths retain their previous branch order.
	for (int s = -18; s <= 18; ++s)
		for (int z = -5; z <= 10; ++z) {
			int previous = (s > 12 || (s > 3 && z < 5)) ? BLOCKED_UPPER_RIGHT :
				(s < -12 || (s < -3 && z < 5)) ? BLOCKED_UPPER_LEFT : BLOCKED_TOP;
			CHECK(JAR_JediHighGuard(s, z, down, right, qtrue, qfalse) == previous);
			CHECK(JAR_JediHighGuard(s, z, fromLeft, right, qtrue, qfalse) == BLOCKED_UPPER_RIGHT);
			CHECK(JAR_JediHighGuard(s, z, fromLeft, right, qfalse, qtrue) == previous);
			CHECK(JAR_JediHighGuard(s, z, fromRight, right, qfalse, qfalse) == previous);
		}
}

static void party(void)
{
	static gentity_t players[2];
	static gclient_t seats[2];
	for (int i = 0; i < 2; ++i) {
		players[i].s.number = i;
		players[i].client = &seats[i];
		seats[i].ps.weapon = WP_SABER;
	}
	for (int i = 0; i < 2; ++i) {
		gentity_t *primary = &players[i], *other = &players[1-i];
		playerState_t *foe = &primary->client->ps;
		playerState_t *swing = &other->client->ps;
		actor.enemy = primary;
		foe->weaponTime = 0;
		level.numPlayingClients = 1;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		level.numPlayingClients = 2;
		CHECK(JAR_JediCanGuardOthers(&actor));
		brain.scriptFlags = SCF_LOCKED_ENEMY;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		brain.scriptFlags = 0;
		client.ps.fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time + 1;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		client.ps.fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time;
		foe->weaponstate = WEAPON_FIRING;
		foe->weaponTime = 150;
		CHECK(JAR_JediFiring(foe) && JAR_JediCanGuardOthers(&actor));
		foe->weapon = WP_BLASTER;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		foe->weapon = WP_SABER;
		foe->saberInFlight = qtrue;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		const int knocked[] = { 0, level.time-1, level.time, level.time+3000 };
		for (int j = 0; j < ARRAY_LEN(knocked); ++j) {
			primary->client->saberKnockedTime = knocked[j];
			foe->saberEntityNum = MAX_CLIENTS+1;
			CHECK(!JAR_JediCanGuardOthers(&actor)); // Real throw or active recall.
			foe->saberEntityNum = 0;
			CHECK(JAR_JediCanGuardOthers(&actor) == (primary->client->saberKnockedTime > 0));
			foe->fd.forcePowersActive = 1 << FP_GRIP;
			CHECK(!JAR_JediCanGuardOthers(&actor));
			foe->fd.forcePowersActive = 0;
		}
		primary->client->saberKnockedTime = 0;
		foe->saberInFlight = qfalse;
		foe->saberLockTime = level.time + 1;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		foe->saberLockTime = 0;
		client.ps.saberEventFlags = SEF_LOCK_WON;
		primary->painDebounceTime = level.time + 1;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		primary->painDebounceTime = level.time;
		CHECK(JAR_JediCanGuardOthers(&actor));
		client.ps.saberEventFlags = 0;
		foe->fd.forcePowersActive = 1 << FP_LIGHTNING;
		CHECK(!JAR_JediCanGuardOthers(&actor));
		foe->fd.forcePowersActive = 0;
		foe->weaponTime = 0;
		CHECK(!JAR_JediFiring(foe));
		CHECK(JAR_JediCanGuardOthers(&actor));

		VectorSet(other->r.currentOrigin, 48, 40, 0);
		swing->weaponstate = WEAPON_FIRING;
		swing->weaponTime = 0;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->weaponTime = 200;
		CHECK(JAR_JediOtherSwing(&actor, other));
		CHECK(!JAR_JediOtherSwing(&actor, primary));
		// A disarmed second player can still swing the left-hand saber.
		swing->saberInFlight = qtrue;
		swing->fd.saberAnimLevel = SS_DUAL;
		swing->saberMove = LS_A_T2B;
		other->client->saber[1].model[0] = 'x';
		CHECK(!JAR_JediOtherSwing(&actor, other));
		other->client->saberKnockedTime = level.time + 3000;
		for (int move = LS_A_TL2BR; move <= LS_A_T2B; ++move) {
			swing->saberMove = move;
			CHECK(JAR_JediOtherSwing(&actor, other));
		}
		swing->saberEntityNum = MAX_CLIENTS + 1;
		CHECK(!JAR_JediOtherSwing(&actor, other)); // Recall or a real throw.
		swing->saberEntityNum = 0;
		swing->saberMove = LS_READY;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->saberMove = LS_A_T2B;
		swing->saberHolstered = 1;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->saberHolstered = 0;
		swing->brokenLimbs = 1 << BROKENLIMB_LARM;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->brokenLimbs = 0;
		swing->fd.saberAnimLevel = SS_STAFF;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->fd.saberAnimLevel = SS_DUAL;
		other->client->saber[1].model[0] = 0;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->fd.saberAnimLevel = SS_NONE;
		swing->saberMove = LS_NONE;
		other->client->saberKnockedTime = 0;
		swing->saberInFlight = qfalse;

		inactive = other;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		inactive = NULL;
		friendly = other;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		friendly = NULL;
		other->r.svFlags = SVF_BOT;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		other->r.svFlags = 0;
		swing->saberLockTime = level.time + 1;
		CHECK(!JAR_JediOtherSwing(&actor, other));
		swing->saberLockTime = 0;
		VectorSet(other->r.currentOrigin, 129, 0, 0);
		CHECK(!JAR_JediOtherSwing(&actor, other));
		VectorSet(other->r.currentOrigin, -48, 0, 0);
		CHECK(!JAR_JediOtherSwing(&actor, other));
		client.ps.viewangles[YAW] = 180;
		CHECK(JAR_JediOtherSwing(&actor, other));
		client.ps.viewangles[YAW] = 0;
		CHECK(actor.enemy == primary);
	}
}

// Synthetic defender at x=0 with 15 units of half-width. Use the same
// four-unit blade hull as the server and allow an intervening obstruction.
enum { DEFENDER = MAX_CLIENTS + 1, GUEST = 1, OTHER = 2, SCREEN = 3 };
static int startBody = ENTITYNUM_NONE, screenX;
static int contact = DEFENDER, coverX, expectThrow, coverChecks;
static gentity_t guest;
static gclient_t guestClient;
static qboolean defenderBox(const vec3_t lo, const vec3_t hi, const sharedEntity_t *ent, int capsule)
{
	CHECK(ent == (const sharedEntity_t *)&actor && !capsule);
	return lo[0] <= 15 && hi[0] >= -15;
}

static void trace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	memset(tr, 0, sizeof(*tr));
	if (flags == JAR_TRACE_SABER_BARRIERS) {
		CHECK(!mins && !maxs && mask == (MASK_SOLID | CONTENTS_SHOTCLIP));
		CHECK(pass == GUEST || pass == OTHER || pass == DEFENDER);
		CHECK(start[0] == (pass == DEFENDER ? 0 : 48));
		++coverChecks;
		tr->fraction = 1;
		tr->entityNum = ENTITYNUM_NONE;
		if (coverX && (start[0]-coverX)*(end[0]-coverX) < 0) {
			tr->fraction = (coverX-start[0])/(end[0]-start[0]);
			tr->entityNum = ENTITYNUM_WORLD;
		}
		return;
	}
	CHECK(!flags && (pass == GUEST || pass == OTHER));
	CHECK(mask == (expectThrow ? MASK_SHOT : MASK_SHOT | CONTENTS_SHOTCLIP));
	if (!mins) {
		CHECK(!maxs && VectorCompare(start, end));
		tr->entityNum = startBody;
		if (startBody == ENTITYNUM_NONE) {
			if (start[0] <= 15) tr->entityNum = DEFENDER;
			else if (screenX && fabsf(start[0] - screenX) <= 15) tr->entityNum = SCREEN;
		}
		tr->allsolid = tr->startsolid = tr->entityNum != ENTITYNUM_NONE;
		tr->fraction = tr->allsolid ? 0 : 1;
		return;
	}
	CHECK(mins[0] == -4 && maxs[0] == 4);
	CHECK(Distance(start, end) <= start[0] + 4.001f);
	tr->entityNum = contact;
	if (startBody != ENTITYNUM_NONE) {
		// The swept trace carries both the initial overlap and a later hit.
		tr->startsolid = qtrue;
		if (VectorCompare(start, end)) {
			tr->allsolid = qtrue;
			tr->entityNum = startBody;
		} else {
			tr->fraction = .8f;
			for (int i = 0; i < 3; ++i)
				tr->endpos[i] = start[i] + tr->fraction * (end[i] - start[i]);
		}
	} else if (start[0] <= 19) {
		tr->allsolid = qtrue;
		tr->startsolid = qtrue;
	} else if (end[0] > 19) {
		tr->fraction = 1;
		tr->entityNum = ENTITYNUM_NONE;
	} else {
		vec3_t travel;
		VectorSubtract(end, start, travel);
		tr->fraction = (19 - start[0]) / travel[0];
		VectorMA(start, tr->fraction, travel, tr->endpos);
	}
}

static qboolean predict(bladeInfo_t *blade, const vec3_t edge, jarJediImpact_t *best)
{
	const vec3_t axis = {0, 0, 24};
	return JAR_JediBladeImpact(&actor, &guest, 0, blade, edge, axis, edge[0], best);
}

static qboolean incomingCut(const gentity_t *attacker, float x, float travel, jarJediImpact_t *best)
{
	const vec3_t axis = {0, 0, 24};
	bladeInfo_t blade = {0};
	blade.storageTime = level.time;
	blade.lengthMax = 40;
	VectorSet(blade.muzzleDir, 0, 1, 0);
	VectorCopy(blade.muzzleDir, blade.muzzleDirOld);
	VectorSet(blade.muzzlePoint, x, 0, 24);
	VectorSet(blade.muzzlePointOld, x + travel, 0, 24);
	return JAR_JediBladeImpact(&actor, attacker, 0, &blade, blade.muzzlePoint, axis, x, best);
}

// Compare the same pair of cuts with the two players in both seat orders.
static void competingSwings(void)
{
	static gentity_t other;
	static gclient_t otherClient;
	const gentity_t *players[] = {&guest, &other};
	other.s.number = OTHER;
	other.client = &otherClient;
	VectorSet(otherClient.ps.origin, 48, 0, 24);
	level.previousTime = level.time - 25;
	for (int winner = 0; winner < 2; ++winner) {
		const gentity_t *challenger = players[1-winner];
		// A reachable primary swing should not hide a much earlier cut.
		jarJediImpact_t pair = {0};
		CHECK(incomingCut(challenger, 49, 6.25f, &pair));
		const float primary = pair.leadMs;
		CHECK(fabsf(primary - 120) < .01f);
		CHECK(incomingCut(players[winner], 22, 6.25f, &pair));
		CHECK(pair.attacker == players[winner] && fabsf(pair.leadMs - 12) < .01f);
		CHECK(JAR_JediEarlierGuard(primary, pair.leadMs));
		CHECK(!JAR_JediEarlierGuard(pair.leadMs, primary));
		// The merged entity depends on which body the server tested first.
		// A cut leaving a teammate must not steal a 12 ms flank guard.
		for (int order = 0; order < 2; ++order) {
			jarJediImpact_t best = pair;
			contact = order ? DEFENDER : SCREEN;
			startBody = SCREEN;
			CHECK(!incomingCut(challenger, 43, 5, &best));
			CHECK(best.attacker == players[winner] && fabsf(best.leadMs - 12) < .01f);
			// A true initial touch still wins if the sweep then hits a teammate.
			startBody = DEFENDER;
			CHECK(incomingCut(challenger, 18, 5, &best));
			CHECK(best.attacker == challenger && best.leadMs == 0 && best.hit[0] == 18);
			contact = DEFENDER;
			startBody = ENTITYNUM_NONE;
		}
		// Two players 33 units apart have a three-unit gap. Their
		// padded boxes overlap, regardless of which body is seen first.
		screenX = 33;
		for (int order = 0; order < 2; ++order) {
			contact = order ? DEFENDER : SCREEN;
			jarJediImpact_t best = pair;
			CHECK(!incomingCut(challenger, 18.5f, 5, &best)); // Inside screen.
			CHECK(best.attacker == players[winner]);
			CHECK(incomingCut(challenger, 16.5f, 5, &best)); // Clear gap.
			CHECK(best.attacker == challenger && best.leadMs == 0);
			CHECK(incomingCut(challenger, 14.5f, 5, &best)); // Inside Jedi.
		}
		contact = DEFENDER;
		screenX = 0;
		for (int touch = 0; touch < 2; ++touch) {
			// The farther cut arrives first (20 vs 40 ms). If both
			// blades already touch, the shorter gap wins instead.
			jarJediImpact_t best = {0};
			const float urgent = touch ? 14 : 31, later = touch ? 17 : 23;
			for (int i = 0; i < 2; ++i) {
				if (i == winner)
					CHECK(incomingCut(players[i], urgent, 15, &best));
				else
					CHECK(incomingCut(players[i], later, 2.5f, &best) == (i == 0));
			}
			CHECK(best.attacker == players[winner] && fabsf(best.leadMs - (touch ? 0 : 20)) < .01f);
			CHECK(!incomingCut(challenger, urgent, 15, &best)); // Exact tie.
			coverX = 36;
			CHECK(!incomingCut(challenger, 10, 5, &best)); // Behind cover.
			CHECK(best.attacker == players[winner]);
			coverX = 0;
		}
	}
	const int frames[] = { 16, 25, 33, 50 };
	for (int i = 0; i < ARRAY_LEN(frames); ++i) {
		const int ms = frames[i];
		level.previousTime = level.time - ms;
		CHECK(!JAR_JediEarlierGuard(0, 0));
		CHECK(!JAR_JediEarlierGuard(ms, 0)); // Same frame.
		CHECK(JAR_JediEarlierGuard(ms + 1, 0));
		CHECK(!JAR_JediEarlierGuard(2 * ms, ms));
		CHECK(JAR_JediEarlierGuard(2 * ms + 1, ms));
		CHECK(!JAR_JediEarlierGuard(3 * ms, ms + 1)); // Both still out of reach.
	}
	level.previousTime = level.time - 25;
}

static void projection(void)
{
	bladeInfo_t blade = {0};
	jarJediImpact_t best = {0};
	const vec3_t edge = {30, 0, 24};
	imports.Trace = trace;
	imports.EntityContact = defenderBox;
	level.maxclients = 4;
	actor.r.linked = qtrue;
	actor.r.contents = CONTENTS_BODY;
	actor.s.number = DEFENDER;
	guest.s.number = GUEST;
	guest.client = &guestClient;
	VectorSet(client.ps.origin, 0, 0, 24);
	VectorSet(guestClient.ps.origin, 48, 0, 24);
	level.previousTime = level.time - 25;
	blade.storageTime = level.time;
	blade.lengthMax = 40;
	VectorSet(blade.muzzlePoint, 30, -40, 24);
	VectorSet(blade.muzzleDir, 0, 1, 0);
	VectorCopy(blade.muzzlePoint, blade.muzzlePointOld);
	CHECK(!predict(&blade, edge, &best)); // No previous direction.
	VectorSet(blade.muzzleDirOld, -.28f, .96f, 0);
	CHECK(!predict(&blade, edge, &best)); // Rotating away.
	VectorSet(blade.muzzleDirOld, .28f, .96f, 0);
	contact = ENTITYNUM_WORLD;
	CHECK(!predict(&blade, edge, &best)); // Wall.
	contact = 0;
	CHECK(!predict(&blade, edge, &best)); // Other player.
	contact = DEFENDER;
	// The projecting tip already crossed a wall before this sample.
	// A second barrier on the defender's side blocks the same approach.
	CHECK(!coverChecks);
	coverX = 34;
	CHECK(!predict(&blade, edge, &best) && coverChecks == 1 && !best.attacker);
	coverX = 17;
	CHECK(!predict(&blade, edge, &best) && coverChecks == 3 && !best.attacker);
	coverX = 34;
	guestClient.ps.saberInFlight = expectThrow = 1;
	CHECK(predict(&blade, edge, &best) && coverChecks == 3); // Throw still independent.
	best.attacker = NULL;
	expectThrow = 0;
	CHECK(!JAR_JediBladeImpact(&actor, &guest, 1, &blade, edge,
		(vec3_t){0,0,24}, edge[0], &best)); // Offhand is still held.
	guestClient.ps.saberInFlight = 0;
	coverX = 0;
	CHECK(predict(&blade, edge, &best)); // Fixed hilt, approaching tip.
	CHECK(best.attacker == &guest && best.dir[0] < -.98f && fabsf(best.hit[0] - 19) < .01f);
	CHECK(fabsf(best.leadMs - 25 * 11 / 11.2f) < .01f);
	CHECK(!predict(&blade, edge, &best)); // Equal contact keeps the first blade.

	VectorSet(blade.muzzlePointOld, 41.2f, -38.4f, 24);
	VectorSet(blade.muzzleDirOld, -.28f, .96f, 0);
	best.attacker = NULL;
	CHECK(!predict(&blade, edge, &best)); // Moving hilt, stationary tip.
	VectorSet(blade.muzzlePoint, 30, 0, 24);
	VectorSet(blade.muzzlePointOld, 41.2f, 1.6f, 24);
	CHECK(predict(&blade, edge, &best)); // Same rotation, now threatened at the hilt.
	blade.muzzlePointOld[0] += 200;
	CHECK(!predict(&blade, edge, &best)); // Teleport discontinuity.
	blade.muzzlePointOld[0] = 50;
	blade.storageTime = level.previousTime - 1;
	CHECK(!predict(&blade, edge, &best)); // Stale sample.

	// A 200 units/sec incoming sweep always reaches the body in 55 ms.
	// Replacing it with 50 units/sec would require 220 ms, beyond the
	// prediction horizon. A second, faster blade wins at every tick rate.
	static const int steps[] = {50, 33, 25, 17, 10};
	blade.storageTime = level.time;
	for (int i = 0; i < 5; ++i) {
		const int ms = steps[i];
		best.attacker = NULL;
		level.previousTime = level.time - ms;
		VectorSet(blade.muzzlePointOld, 30 + .05f * ms, 0, 24);
		CHECK(!predict(&blade, edge, &best));
		blade.muzzlePointOld[0] = 30 + .20f * ms;
		CHECK(predict(&blade, edge, &best));
		CHECK(fabsf(best.leadMs - 55) < .01f);
		blade.muzzlePointOld[0] = 30 + .40f * ms;
		CHECK(predict(&blade, edge, &best));
		CHECK(fabsf(best.leadMs - 27.5f) < .01f);
		blade.muzzlePointOld[0] = 30 + .10f * ms;
		CHECK(!predict(&blade, edge, &best));
	}
	VectorSet(blade.muzzlePoint, 14, 0, 24);
	VectorSet(blade.muzzlePointOld, 18, 0, 24);
	coverX = 36;
	best.attacker = NULL;
	CHECK(!predict(&blade, blade.muzzlePoint, &best)); // Already inside, behind cover.
	coverX = 0;
	CHECK(predict(&blade, blade.muzzlePoint, &best));
	CHECK(best.leadMs == 0 && best.hit[0] == 14);
	competingSwings();
}

static void recovery(void)
{
	static const int normal[] = {400, 200, 100};
	client.NPC_class = CLASS_REBORN;
	CHECK(!JAR_JediFastGuard(&actor));
	// The retail single-hilt definition is a Reborn lieutenant. Solo
	// only gives the paired-hilt definition the special Alora class.
	actor.NPC_type = "ALORA";
	brain.rank = RANK_LT;
	CHECK(!JAR_JediFastGuard(&actor));
	for (int skill = 0; skill < 3; ++skill) {
		for (int seed = 0; seed < 96; ++seed) {
			Rand_Init(seed * 2029);
			int expected = Q_irand(0, 2) ? normal[skill] : normal[skill] / 2;
			const int next = Q_irand(0, 32767);
			Rand_Init(seed * 2029);
			CHECK(JAR_JediGuardTime(&actor, EVASION_PARRY, skill) == expected);
			CHECK(Q_irand(0, 32767) == next);
		}
	}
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
	playerState_t flight = {0};
	flight.torsoTimer = flight.legsTimer = 2300;
	flight.legsAnim = flight.torsoAnim = BOTH_BUTTERFLY_LEFT;
	CHECK(JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qtrue));
	CHECK(!JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qfalse));
	CHECK(!JAR_JediButterflyStarted(&flight, EVASION_JUMP, qtrue));
	flight.legsAnim = BOTH_BUTTERFLY_RIGHT;
	CHECK(!JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qtrue));
	flight.torsoAnim = flight.legsAnim;
	CHECK(JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qtrue));
	flight.legsTimer = 0;
	CHECK(!JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qtrue));
	flight.legsTimer = 100;
	flight.torsoTimer = -1;
	CHECK(!JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qtrue));
	flight.legsAnim = flight.torsoAnim = BOTH_ROLL_F;
	flight.torsoTimer = 100;
	CHECK(!JAR_JediButterflyStarted(&flight, EVASION_CARTWHEEL, qtrue));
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

void saberFirstThrown(gentity_t *hilt) { (void)hilt; }
// Give the two test callbacks distinct bodies even under linker folding.
static void returning(gentity_t *hilt) { hilt->s.saberInFlight = qfalse; }

static void throws(void)
{
	static gentity_t entities[MAX_CLIENTS + 1];
	gentity_t *owner = &entities[1], *hilt = &entities[MAX_CLIENTS];
	static gclient_t thrower;
	owner->s.number = 1;
	owner->client = &thrower;
	owner->inuse = qtrue;
	thrower.ps.saberInFlight = qtrue;
	thrower.ps.saberEntityNum = MAX_CLIENTS;
	thrower.ps.saberEntityState = SES_LEAVING;
	hilt->r.ownerNum = 1;
	hilt->parent = owner;
	hilt->s.eType = ET_GENERAL;
	hilt->s.weapon = WP_SABER;
	hilt->inuse = hilt->s.saberInFlight = qtrue;
	hilt->think = saberFirstThrown;
	CHECK(JAR_JediOutboundSaber(owner, entities));

	// Same network state on impact, including a damaging spin on return.
	thrower.ps.saberEntityState = SES_RETURNING;
	hilt->think = returning;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->s.saberInFlight = qfalse;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->think = saberFirstThrown;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->s.saberInFlight = qtrue;
	hilt->s.eType = ET_MISSILE;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->s.eType = ET_GENERAL;
	hilt->s.weapon = WP_BLASTER;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->s.weapon = WP_SABER;
	hilt->parent = &entities[0];
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->parent = owner;
	hilt->r.ownerNum = 0;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->r.ownerNum = 1;
	hilt->inuse = qfalse;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	hilt->inuse = qtrue;
	thrower.ps.saberInFlight = qfalse;
	CHECK(!JAR_JediOutboundSaber(owner, entities));
	thrower.ps.saberInFlight = qtrue;
	CHECK(JAR_JediOutboundSaber(owner, entities));
	const int badSlots[] = {-1, 0, MAX_CLIENTS - 1, ENTITYNUM_WORLD, ENTITYNUM_NONE};
	for (int i = 0; i < ARRAY_LEN(badSlots); ++i) {
		thrower.ps.saberEntityNum = badSlots[i];
		CHECK(!JAR_JediOutboundSaber(owner, entities));
	}

	CHECK(JAR_JediThrowReach(FORCE_LEVEL_0) == 0);
	CHECK(JAR_JediThrowReach(FORCE_LEVEL_1) == 256);
	CHECK(JAR_JediThrowReach(FORCE_LEVEL_2) == 400);
	CHECK(JAR_JediThrowReach(FORCE_LEVEL_3) == 400);
	thrower.ps.saberDidThrowTime = 1999;
	thrower.ps.fd.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_1;
	CHECK(!JAR_JediHoldThrow(&thrower.ps, 2000));
	thrower.ps.fd.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
	CHECK(JAR_JediHoldThrow(&thrower.ps, 4999));
	CHECK(!JAR_JediHoldThrow(&thrower.ps, 5000));
	thrower.ps.fd.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_3;
	CHECK(JAR_JediHoldThrow(&thrower.ps, 5000));

	CHECK(JAR_JediThrowBand(32, -1) == 0);
	CHECK(JAR_JediThrowBand(32, 0) == 0);
	CHECK(JAR_JediThrowBand(32, 0.5f) == 0);
	CHECK(JAR_JediThrowBand(99.99f, 0.5001f) == 100);
	CHECK(JAR_JediThrowBand(100, 1) == 200);
	CHECK(JAR_JediThrowBand(199.99f, 1) == 200);
	CHECK(JAR_JediThrowBand(200, 1) == 0);
}

// Exercise the server's decision with a visible attacker and clear floor.
npcStatic_t NPCS;
vmCvar_t d_JediAI, d_saberSPStyleDamage, g_saberRealisticCombat, pmove_fixed, pmove_msec;
bgLoadedAnim_t bgAllAnims[MAX_ANIM_FILES];
static animation_t stabAnimations[MAX_TOTALANIMATIONS];

int BG_AnimLength(int index, animNumber_t anim)
{
	CHECK(index == 0 && bgAllAnims[index].anims == stabAnimations && anim == BOTH_ROLL_STAB);
	return stabAnimations[anim].numFrames * abs(stabAnimations[anim].frameLerp);
}

static int rolls, timers, cooldown, moveback, sounds;
static int checks, blockedProbe, strafe;
static qboolean unsafeJump, grabBusy;
qboolean NPC_ClearLOS4(gentity_t *other) { return other == &guest; }
qboolean InFront(vec3_t spot, vec3_t from, vec3_t angles, float threshold) { return qtrue; }
qboolean NPC_MoveDirClear(int forward, int right, qboolean reset)
{
	return ++checks != blockedProbe;
}
qboolean PM_InKnockDown(playerState_t *ps)
{
	return ps->legsAnim == BOTH_KNOCKDOWN4 || (ps->legsAnim == BOTH_GETUP4 && ps->legsTimer);
}
qboolean BG_InRoll(playerState_t *ps, int anim) { return qfalse; }
qboolean BG_InSpecialJump(int anim) { return anim == BOTH_CARTWHEEL_LEFT || anim == BOTH_WALL_FLIP_RIGHT; }
qboolean BG_SabersOff(playerState_t *ps)
{
	const int base = ps->fd.saberAnimLevelBase;
	return ps->saberHolstered >= 2 || (ps->saberHolstered == 1 && base != SS_DUAL && base != SS_STAFF);
}
qboolean JAR_CampaignIsBoss(const gentity_t *self)
{
	return campaign && self->targetname &&
		(!strcmp(self->targetname, "npc_alora") || !strcmp(self->targetname, "rosh") ||
		 !strcmp(self->targetname, "npc_tavion_firstboss_LS") ||
		 !strcmp(self->targetname, "npc_tavion_firstboss_DS") || !strcmp(self->targetname, "tavion_ragnos"));
}
qboolean WP_ForcePowerUsable(gentity_t *self, forcePowers_t power) { return qtrue; }
float WP_SaberLength(gentity_t *self) { return 40; }
static const char *heldTimer;
qboolean TIMER_Done(gentity_t *self, const char *name)
{
	if (heldTimer && !strcmp(heldTimer, name)) return qfalse;
	return !grabBusy || strcmp(name, "grabEnemyDebounce");
}
void TIMER_Set(gentity_t *self, const char *name, int duration)
{
	++timers;
	if (duration > 0 && !strcmp(name, "strafeLeft")) strafe = -1;
	if (duration > 0 && !strcmp(name, "strafeRight")) strafe = 1;
	if (!strcmp(name, "moveback")) moveback = duration;
	if (!strcmp(name, "specialEvasion")) cooldown = duration;
}
void NPC_SetAnim(gentity_t *self, int parts, int anim, int flags)
{
	self->client->ps.legsAnim = self->client->ps.torsoAnim = anim;
}
void G_AddEvent(gentity_t *self, int event, int parm)
{
	CHECK(event == EV_ROLL);
	++rolls;
}
void WP_ForceJumpSound(gentity_t *self) { ++sounds; }
static void Jedi_CheckJumps(void)
{
	if (client.ps.fd.forceJumpCharge) {
		JAR_JediJumpPreviewSound(&actor);
		if (client.ps.velocity[2] < -30) client.ps.velocity[2] = -30;
	}
	if (unsafeJump) {
		client.ps.fd.forceJumpCharge = 0;
		NPCS.ucmd.upmove = 0;
	}
}

#include "game/g_jar_jedi_evasion.inc"

static void approach(int anim, int side)
{
	memset(&actor, 0, sizeof(actor));
	memset(&guest, 0, sizeof(guest));
	memset(&guestClient, 0, sizeof(guestClient));
	memset(&brain, 0, sizeof(brain));
	memset(&client, 0, sizeof(client));
	memset(&NPCS, 0, sizeof(NPCS));
	level.time = 5000;
	autonomous = campaign = qtrue;
	scene = qfalse;
	inactive = NULL;
	NPCS.NPC = &actor;
	NPCS.NPCInfo = actor.NPC = &brain;
	NPCS.client = actor.client = &client;
	actor.enemy = &guest;
	actor.health = 100;
	guest.client = &guestClient;
	guestClient.pers.cmd.buttons = BUTTON_ATTACK;
	guestClient.ps.torsoAnim = guestClient.ps.legsAnim = anim;
	guestClient.ps.torsoTimer = guestClient.ps.legsTimer = anim == BOTH_ROLL_STAB ? 600 : 225;
	if (anim == BOTH_ROLL_STAB) guestClient.ps.saberMove = LS_ROLL_STAB;
	bgAllAnims[0].anims = stabAnimations;
	stabAnimations[BOTH_ROLL_STAB].numFrames = 18;
	stabAnimations[BOTH_ROLL_STAB].frameLerp = 50;
	d_saberSPStyleDamage.integer = 1;
	g_saberRealisticCombat.integer = 0;
	guestClient.ps.weapon = client.ps.weapon = WP_SABER;
	guest.r.maxs[0] = actor.r.maxs[0] = 15;
	client.NPC_class = CLASS_SHADOWTROOPER;
	client.ps.groundEntityNum = ENTITYNUM_WORLD;
	client.ps.viewangles[YAW] = 180;
	VectorSet(client.ps.origin, 65, side * 18, 0);
	client.ps.saberMove = LS_PARRY_UR;
	client.ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
	cooldown = timers = rolls = moveback = sounds = 0;
	checks = blockedProbe = strafe = 0;
	unsafeJump = qfalse;
}

static qboolean runningScript;
static int pendingTask = -1;
static qboolean scriptRunning(int entity) { return runningScript; }
static qboolean taskPending(sharedEntity_t *entity, int task) { return task == pendingTask; }

static qboolean waiting;
qboolean JAR_CampaignWaiting(void) { return waiting; }

static void lowParry(void)
{
	approach(BOTH_STAND1, 0);
	playerState_t *ps = &client.ps;
	usercmd_t *cmd = &NPCS.ucmd;
	ps->saberMove = LS_READY;
	ps->saberBlocked = BLOCKED_NONE;
	actor.s.groundEntityNum = ENTITYNUM_WORLD;
	cmd->upmove = 127;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_JUMP_PARRY);
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qfalse) == EVASION_PARRY);
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_NONE, qtrue) == EVASION_PARRY);
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_PARRY);
	ps->pm_flags = PMF_JUMP_HELD;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_PARRY);
	ps->pm_flags = 0;
	ps->legsAnim = BOTH_KNOCKDOWN4;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_PARRY);
	ps->legsAnim = BOTH_STAND1;
	ps->saberMove = LS_A_LUNGE;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_PARRY);
	ps->saberMove = LS_A_JUMP_T__B_;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_PARRY);
	ps->saberMove = LS_READY;
	usercmd_t other = *cmd;
	CHECK(Jedi_LowParry(&actor, &other, EVASION_JUMP, qtrue) == EVASION_PARRY);
	unsafeJump = qtrue;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_PARRY && !cmd->upmove);
	unsafeJump = qfalse;
	ps->fd.forceJumpCharge = 320;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_JUMP, qtrue) == EVASION_PARRY);
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_FJUMP);
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qfalse) == EVASION_PARRY);
	ps->pm_flags = PMF_JUMP_HELD;
	cmd->upmove = 127;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_PARRY);
	cmd->upmove = 0;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_FJUMP);
	ps->pm_flags = 0;
	ps->fd.forcePowerDuration[FP_LEVITATION] = level.time + 1;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_PARRY);
	ps->fd.forcePowerDuration[FP_LEVITATION] = level.time;
	actor.s.groundEntityNum = ENTITYNUM_NONE;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_PARRY);
	actor.s.groundEntityNum = ENTITYNUM_WORLD;
	unsafeJump = qtrue;
	ps->velocity[2] = -55;
	CHECK(Jedi_LowParry(&actor, cmd, EVASION_FJUMP, qtrue) == EVASION_PARRY);
	CHECK(!ps->fd.forceJumpCharge && ps->velocity[2] == -55 && sounds == 0);
	unsafeJump = qfalse;
}

static void victoryGuard(void)
{
	enum { EXPIRED, HELD, FORECAST, ORDINARY_MP, CONTROLLED, SCENE };
	for (int test = EXPIRED; test <= SCENE; ++test)
	{
		approach(BOTH_STAND1, 0);
		playerState_t *ps = &client.ps;
		guest.health = -7;
		guest.enemy = &actor;
		ps->saberMove = LS_D1_TL;
		ps->weaponTime = 134;
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time + 15;
		heldTimer = test == EXPIRED ? NULL : "parryTime";
		if (test == FORECAST) ps->saberBlocked = BLOCKED_UPPER_RIGHT;
		if (test == ORDINARY_MP) campaign = qfalse;
		if (test == CONTROLLED) autonomous = qfalse;
		if (test == SCENE) scene = qtrue;
		JAR_JediVictoryGuard(&actor);
		CHECK(ps->saberBlocked == (test == EXPIRED || test == HELD ? BLOCKED_BOUNCE_MOVE : BLOCKED_NONE));
		CHECK(ps->saberMove == LS_D1_TL && ps->weaponTime == 134);
		CHECK(timers == (test != EXPIRED));
		CHECK(ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] == level.time + (test == EXPIRED ? 15 : 500));
		CHECK(actor.enemy == &guest);
	}
	heldTimer = NULL;
	scene = qfalse;
}

static void boltGuard(void)
{
	imports.ICARUS_IsRunning = scriptRunning;
	imports.ICARUS_TaskIDPending = taskPending;
	for (int block = BLOCKED_UPPER_RIGHT_PROJ; block <= BLOCKED_TOP_PROJ; ++block)
	{
		approach(BOTH_STAND1, 0);
		playerState_t *ps = &client.ps;
		client.playerTeam = NPCTEAM_ENEMY;
		client.enemyTeam = NPCTEAM_PLAYER;
		brain.scriptFlags = SCF_LOOK_FOR_ENEMIES;
		ps->saberEntityNum = 300;
		ps->fd.forcePowerLevel[FP_SABER_DEFENSE] = 3;
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time + 200;
		ps->saberBlocked = block;
		CHECK(!JAR_JediPendingBolt(&actor)); // Physical impact or restored stale flag.
		JAR_JediNoteBolt(&actor, EVASION_DODGE);
		CHECK(!JAR_JediPendingBolt(&actor));
		JAR_JediNoteBolt(&actor, EVASION_DUCK_PARRY);
		CHECK(JAR_JediPendingBolt(&actor));
		brain.scriptFlags |= SCF_IGNORE_ALERTS;
		CHECK(!JAR_JediPendingBolt(&actor));
		actor.spawnflags |= JSF_AMBUSH;
		CHECK(JAR_JediPendingBolt(&actor) && !JAR_JediFreeToChoose(&actor));
		inactive = &guest;
		CHECK(!JAR_JediPendingBolt(&actor));
		inactive = NULL;
		actor.spawnflags &= ~JSF_AMBUSH;
		brain.scriptFlags &= ~SCF_IGNORE_ALERTS;
		waiting = qtrue;
		CHECK(!JAR_JediPendingBolt(&actor));
		waiting = qfalse;
		brain.charmedTime = level.time + 1;
		CHECK(!JAR_JediPendingBolt(&actor));
		brain.charmedTime = 0;
		ps->fd.forcePowersActive = 1 << FP_LIGHTNING;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->fd.forcePowersActive = 0;
		ps->saberEventFlags = SEF_LOCK_WON;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->saberEventFlags = 0;
		ps->saberBlocked = BLOCKED_BOUNCE_MOVE;
		CHECK(!JAR_JediPendingBolt(&actor) && JAR_JediPendingContact(&actor));
		ps->saberBlocked = block == BLOCKED_TOP_PROJ ? BLOCKED_LOWER_RIGHT_PROJ : BLOCKED_TOP_PROJ;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->saberBlocked = block;
		pendingTask = TID_ANIM_UPPER;
		CHECK(!JAR_JediPendingBolt(&actor));
		pendingTask = -1;
		actor.r.svFlags = SVF_ICARUS_FREEZE;
		CHECK(!JAR_JediPendingBolt(&actor));
		actor.r.svFlags = 0;
		ps->saberMove = LS_A_TL2BR;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->saberMove = LS_REFLECT_UR;
		CHECK(JAR_JediPendingBolt(&actor));
		ps->torsoTimer = 1;
		CHECK(!JAR_JediPendingBolt(&actor));
		// A drawn blade can interrupt a taunt. A gesture still in progress,
		// an unrelated pose or an actual recovery must not qualify.
		brain.jarBoltBlock = BLOCKED_NONE;
		ps->torsoAnim = BOTH_GESTURE1;
		ps->forceHandExtend = HANDEXTEND_JEDITAUNT;
		ps->saberHolstered = 2;
		JAR_JediNoteBolt(&actor, EVASION_PARRY);
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->saberHolstered = 0;
		JAR_JediNoteBolt(&actor, EVASION_PARRY);
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->forceHandExtend = HANDEXTEND_NONE;
		CHECK(!JAR_JediPendingBolt(&actor));
		JAR_JediNoteBolt(&actor, EVASION_PARRY);
		CHECK(JAR_JediPendingBolt(&actor) && ps->torsoTimer == 1);
		ps->torsoTimer = 2;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->torsoTimer = 1;
		ps->legsTimer = 1;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->legsTimer = 0;
		ps->fd.forceGripCripple = qtrue;
		CHECK(!JAR_JediPendingBolt(&actor));
		ps->fd.forceGripCripple = qfalse;
		ps->torsoTimer = 0;
		++level.framenum;
		CHECK(!JAR_JediPendingBolt(&actor));
		JAR_JediNoteBolt(&actor, EVASION_PARRY);
		CHECK(JAR_JediPendingBolt(&actor));
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time;
		CHECK(!JAR_JediPendingBolt(&actor));
	}
}

static void idleTaunt(void)
{
	imports.ICARUS_IsRunning = scriptRunning;
	imports.ICARUS_TaskIDPending = taskPending;
	approach(BOTH_STAND1, 0);
	playerState_t *ps = &client.ps;
	client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_PLAYER;
	brain.scriptFlags = SCF_LOOK_FOR_ENEMIES;
	ps->saberEntityNum = 300;
	ps->fd.saberAnimLevel = SS_MEDIUM;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_DEFER); // Physical parry.
	ps->saberMove = LS_READY;
	ps->saberBlocked = BLOCKED_TOP_PROJ;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_DEFER); // Incoming bolt.
	ps->saberBlocked = BLOCKED_NONE;
	ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time + 1;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_DEFER);
	ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time;
	ps->saberMove = LS_REFLECT_LL;
	ps->weaponTime = 1;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_DEFER);
	ps->weaponTime = 0;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
	ps->fd.saberAnimLevel = SS_STAFF;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_LIT);
	ps->fd.saberAnimLevel = SS_DUAL;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_LIT);
	ps->weaponTime = 100;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_DEFER);
	pendingTask = TID_ANIM_UPPER;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
	pendingTask = -1;
	runningScript = qtrue;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
	runningScript = qfalse;
	autonomous = qfalse;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
	autonomous = qtrue;
	campaign = qfalse;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
	campaign = qtrue;

	// The ceiling order survives landing. Only a released guard in
	// combat with a live player gets the usual campaign taunt rules.
	client.NPC_class = CLASS_REBORN;
	brain.scriptFlags |= SCF_IGNORE_ALERTS;
	ps->weaponTime = 0;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
	actor.spawnflags |= JSF_AMBUSH;
	for (int style = SS_DUAL; style <= SS_STAFF; ++style)
	{
		ps->fd.saberAnimLevel = style;
		ps->pm_flags |= PMF_JAR_CEILING_DROP;
		CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
		ps->pm_flags &= ~PMF_JAR_CEILING_DROP;
		inactive = &guest;
		CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
		inactive = NULL;
		guest.r.svFlags = SVF_BOT;
		CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
		guest.r.svFlags = 0;
		runningScript = qtrue;
		CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
		runningScript = qfalse;
		CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_LIT && !JAR_JediFreeToChoose(&actor));
		ps->saberBlocked = BLOCKED_TOP_PROJ;
		CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_DEFER);
		ps->saberBlocked = BLOCKED_NONE;
	}
	ps->fd.saberAnimLevel = SS_MEDIUM;
	CHECK(JAR_JediIdleTaunt(&actor) == JAR_TAUNT_HOLSTER);
}

static void tombTaunts(void)
{
	imports.ICARUS_IsRunning = scriptRunning;
	imports.ICARUS_TaskIDPending = taskPending;
	approach(BOTH_STAND1, 0);
	client.NPC_class = CLASS_REBORN;
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.saberMove = LS_READY;
	actor.NPC_type = "tavion_scepter";
	CHECK(!JAR_JediSkipIdleTaunt(&actor));
	actor.targetname = "npc_tavion_firstboss_LS";
	CHECK(JAR_TombRole(&actor) == JAR_TOMB_SCEPTER && JAR_JediSkipIdleTaunt(&actor));
	actor.targetname = "npc_tavion_firstboss_DS";
	CHECK(JAR_TombRole(&actor) == JAR_TOMB_SCEPTER && JAR_JediSkipIdleTaunt(&actor));
	actor.targetname = "tavion_ragnos";
	CHECK(!JAR_JediSkipIdleTaunt(&actor)); // Wrong weapon for this role.
	client.NPC_class = CLASS_DESANN;
	actor.NPC_type = "tavion_sith_sword";
	CHECK(JAR_TombRole(&actor) == JAR_TOMB_SWORD && JAR_JediSkipIdleTaunt(&actor));
	autonomous = qfalse;
	CHECK(!JAR_JediSkipIdleTaunt(&actor));
	autonomous = qtrue;
	campaign = qfalse;
	CHECK(!JAR_JediSkipIdleTaunt(&actor));
	campaign = qtrue;
	scene = qtrue;
	CHECK(!JAR_JediSkipIdleTaunt(&actor));
	scene = qfalse;
	pendingTask = TID_ANIM_BOTH;
	CHECK(!JAR_JediSkipIdleTaunt(&actor));
	pendingTask = -1;
	actor.targetname = "npc_alora";
	CHECK(!JAR_JediSkipIdleTaunt(&actor));
}

static void shortParry(void)
{
	imports.ICARUS_IsRunning = scriptRunning;
	imports.ICARUS_TaskIDPending = taskPending;
	approach(BOTH_STAND1, 0);
	client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_PLAYER;
	client.ps.saberEntityNum = 300;
	client.ps.saberBlocked = BLOCKED_NONE;
	brain.scriptFlags = SCF_LOOK_FOR_ENEMIES;
	level.previousTime = level.time - 16;
	brain.nextBStateThink = level.time + 2;
	client.ps.weaponTime = 10;
	CHECK(JAR_JediParryExpires(&actor));
	CHECK(brain.nextBStateThink == level.time + 2 && client.ps.weaponTime == 10);
	client.ps.weaponTime = 17;
	CHECK(!JAR_JediParryExpires(&actor));
	client.ps.weaponTime = 16;
	brain.nextBStateThink = level.time + 17;
	CHECK(!JAR_JediParryExpires(&actor));
	brain.nextBStateThink = level.time + 16;
	CHECK(JAR_JediParryExpires(&actor));
	client.ps.saberMove = LS_REFLECT_LL;
	CHECK(!JAR_JediParryExpires(&actor));
	client.ps.saberMove = LS_PARRY_LL;
	client.ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
	CHECK(!JAR_JediParryExpires(&actor));
	client.ps.saberBlocked = BLOCKED_NONE;
	client.NPC_class = CLASS_REBORN;
	CHECK(!JAR_JediParryExpires(&actor));

	// The junior lieutenant can draw a 50 ms parry while still on the
	// 100 ms schedule. Do not change its ordinary guard or Speed rules.
	brain.rank = RANK_LT_JG;
	CHECK(!JAR_JediFastGuard(&actor));
	for (int frame = 8; frame <= 66; ++frame) {
		level.previousTime = level.time - frame;
		brain.nextBStateThink = level.time + FRAMETIME - frame;
		client.ps.weaponTime = frame + 1;
		CHECK(!JAR_JediParryExpires(&actor));
		client.ps.weaponTime = frame;
		CHECK(JAR_JediParryExpires(&actor));
		CHECK(brain.nextBStateThink == level.time + FRAMETIME - frame && client.ps.weaponTime == frame);
		++brain.nextBStateThink;
		CHECK(!JAR_JediParryExpires(&actor));
	}
	level.previousTime = level.time - 25;
	brain.nextBStateThink = level.time + 50;
	client.ps.weaponTime = 25;
	CHECK(JAR_JediParryExpires(&actor));
	pendingTask = TID_MOVE_NAV;
	CHECK(!JAR_JediParryExpires(&actor));
	pendingTask = -1;
	campaign = qfalse;
	CHECK(!JAR_JediParryExpires(&actor));
	campaign = qtrue;
	brain.rank = RANK_LT;
	CHECK(!JAR_JediParryExpires(&actor));
	level.previousTime = level.time - 16;
	brain.nextBStateThink = level.time + 16;
	client.ps.weaponTime = 16;
	actor.NPC_type = "alora_dual";
	CHECK(JAR_JediParryExpires(&actor));
	scene = qtrue;
	CHECK(!JAR_JediParryExpires(&actor));
	scene = qfalse;
	waiting = qtrue;
	CHECK(!JAR_JediParryExpires(&actor));
	waiting = qfalse;
	campaign = qfalse;
	CHECK(!JAR_JediParryExpires(&actor));
	campaign = qtrue;
}

static void parryCounter(void)
{
	imports.ICARUS_IsRunning = scriptRunning;
	imports.ICARUS_TaskIDPending = taskPending;
	approach(BOTH_STAND1, 0);
	client.playerTeam = NPCTEAM_ENEMY;
	client.ps.saberEntityNum = 300;
	client.saber[0].model[0] = 's';
	client.saber[0].numBlades = 1;
	CHECK(!JAR_JediQuickCounter(&actor, 0)); // The pending blade contact has priority.
	client.ps.saberBlocked = BLOCKED_NONE;
	CHECK(JAR_JediQuickCounter(&actor, 63));
	CHECK(!JAR_JediQuickCounter(&actor, 64));
	// The legs impose a new weapon delay during special jumps. At
	// 60 Hz a normal 50 ms think can miss the end of the parry.
	const int frames[] = {16, 25, 33, 50};
	for (int i = 0; i < ARRAY_LEN(frames); ++i) {
		const int frame = frames[i];
		level.previousTime = level.time - frame;
		client.ps.legsAnim = i & 1 ? BOTH_CARTWHEEL_LEFT : BOTH_WALL_FLIP_RIGHT;
		client.ps.legsTimer = 900;
		client.ps.weaponTime = 900 - frame;
		brain.nextBStateThink = level.time + 50;
		CHECK(JAR_JediWaitForCounter(&actor));
		CHECK(brain.nextBStateThink == level.time + 50 && client.ps.weaponTime == 900 - frame);
		client.ps.legsTimer = 2 * frame + 6;
		CHECK(JAR_JediWaitForCounter(&actor));
		CHECK(brain.nextBStateThink == level.time + 6);
		client.ps.legsTimer = 2 * frame;
		CHECK(!JAR_JediWaitForCounter(&actor) && brain.nextBStateThink == level.time + 6);
	}
	// Check every partial last step against the actual order of
	// dropping legsTimer, raising weaponTime and spending it.
	pmove_fixed.integer = 1;
	for (int frame = 8; frame <= 66; ++frame) {
		level.previousTime = level.time - frame;
		for (int step = 8; step <= 33; ++step) {
			pmove_msec.integer = step;
			int last = 0;
			for (int elapsed = 0; elapsed < frame; elapsed += step) {
				const int msec = frame - elapsed < step ? frame - elapsed : step;
				if (last < elapsed + 2 * msec)
					last = elapsed + 2 * msec;
			}
			brain.nextBStateThink = level.time + 50;
			client.ps.legsTimer = last + 1;
			CHECK(JAR_JediWaitForCounter(&actor) && brain.nextBStateThink == level.time + 1);
			client.ps.legsTimer = last;
			CHECK(!JAR_JediWaitForCounter(&actor));
		}
	}
	pmove_fixed.integer = 0;
	pmove_msec.integer = 8;
	client.pers.pmoveFixed = qtrue;
	level.previousTime = level.time - 25;
	client.ps.legsTimer = 50;
	brain.nextBStateThink = level.time + 50;
	CHECK(JAR_JediWaitForCounter(&actor) && brain.nextBStateThink == level.time + 18);
	client.pers.pmoveFixed = qfalse;
	CHECK(!JAR_JediWaitForCounter(&actor));
	level.previousTime = level.time - 50;
	client.ps.legsTimer = 105;
	brain.nextBStateThink = level.time + 50;
	campaign = qfalse;
	CHECK(!JAR_JediWaitForCounter(&actor));
	campaign = qtrue;
	scene = qtrue;
	CHECK(!JAR_JediWaitForCounter(&actor));
	scene = qfalse;
	pendingTask = TID_MOVE_NAV;
	CHECK(!JAR_JediWaitForCounter(&actor));
	pendingTask = -1;
	client.ps.legsAnim = BOTH_JUMP1;
	CHECK(!JAR_JediWaitForCounter(&actor) && brain.nextBStateThink == level.time + 50);
	client.ps.legsTimer = client.ps.legsAnim = client.ps.weaponTime = 0;
	brain.nextBStateThink = 0;
	CHECK(JAR_JediCanSwitchToFast(&actor));
	client.saber[0].numBlades = 2;
	CHECK(JAR_JediQuickCounter(&actor, -5) && !JAR_JediCanSwitchToFast(&actor));
	client.saber[0].numBlades = 1;
	client.saber[0].stylesForbidden = 1 << SS_FAST;
	CHECK(!JAR_JediCanSwitchToFast(&actor));
	client.saber[0].stylesForbidden = 0;
	client.NPC_class = CLASS_REBORN;
	actor.NPC_type = "alora";
	CHECK(!JAR_JediQuickCounter(&actor, 5));
	actor.NPC_type = "ALORA_DUAL";
	client.saber[1].model[0] = 's';
	CHECK(JAR_JediQuickCounter(&actor, 5) && !JAR_JediCanSwitchToFast(&actor));
#define DEFER(field, value) do { field = value; CHECK(!JAR_JediQuickCounter(&actor, 0)); field = 0; } while (0)
	DEFER(client.ps.saberBlocked, BLOCKED_PARRY_BROKEN);
	DEFER(client.ps.saberBlocked, BLOCKED_TOP);
	DEFER(client.ps.saberInFlight, qtrue);
	DEFER(client.ps.saberHolstered, 1);
	DEFER(client.ps.forceHandExtend, HANDEXTEND_FORCEPUSH);
	DEFER(client.ps.weaponstate, WEAPON_DROPPING);
	DEFER(client.ps.weaponstate, WEAPON_RAISING);
	DEFER(client.ps.duelInProgress, qtrue);
	DEFER(client.ps.saberLockTime, level.time + 1);
	DEFER(client.ps.legsAnim, BOTH_KNOCKDOWN4);
	client.ps.torsoTimer = 300;
	DEFER(client.ps.torsoAnim, BOTH_CWCIRCLEBREAK);
	DEFER(guestClient.ps.duelInProgress, qtrue);
	DEFER(guestClient.ps.saberLockTime, level.time + 1);
	DEFER(guestClient.ps.pm_type, PM_SPECTATOR);
	DEFER(guest.r.svFlags, SVF_BOT);
	DEFER(guest.s.eFlags, EF_NODRAW);
	DEFER(guest.flags, FL_DONT_SHOOT);
	DEFER(brain.charmedTime, level.time + 1);
	DEFER(brain.scriptFlags, SCF_LOCKED_ENEMY);
	DEFER(brain.scriptFlags, SCF_DONT_FIRE);
	DEFER(runningScript, qtrue);
	DEFER(scene, qtrue);
	DEFER(inactive, &guest);
	DEFER(friendly, &guest);
#undef DEFER
	pendingTask = TID_ANIM_UPPER;
	CHECK(!JAR_JediQuickCounter(&actor, 0));
	pendingTask = -1;
	CHECK(JAR_JediQuickCounter(&actor, 0));
	campaign = qfalse;
	CHECK(!JAR_JediQuickCounter(&actor, 0));
	campaign = qtrue;
}

// Roll along Y, with an optional hole between two walkable ledges.
static float rollEdge, rollGap, rollWall;
static int rollClip;
static void traceRoll(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
	CHECK(pass == actor.s.number && !(mask & CONTENTS_BODY));
	CHECK(mins[2] == -6 && maxs[2] == 16);
	memset(tr, 0, sizeof(*tr));
	VectorCopy(end, tr->endpos);
	tr->fraction = 1;
	++sweepCount;
	if (start[2] == end[2]) {
		CHECK(mask & CONTENTS_BOTCLIP);
		if (rollWall && fabsf(end[1]) > rollWall) {
			tr->fraction = rollWall / fabsf(end[1]);
			tr->endpos[1] = end[1] * tr->fraction;
			tr->contents = rollClip;
		}
		return;
	}
	CHECK(mask == CONTENTS_SOLID && start[2] - end[2] == 256);
	if (fabsf(start[1]) > rollEdge || (rollGap && fabsf(fabsf(start[1]) - rollGap) < 24))
		return;
	tr->fraction = 0.25f;
	tr->plane.normal[2] = shelfNormal;
	tr->entityNum = 10;
}

static void rollSupport(void)
{
	const vec3_t mins = {-15, -15, -6}, maxs = {15, 15, 16};
	const vec3_t first = {0, 64, 24}, back = {0, -64, 24};
	approach(BOTH_STAND1, 0);
	imports.Trace = traceRoll;
	imports.ICARUS_IsRunning = scriptRunning;
	imports.ICARUS_TaskIDPending = taskPending;
	VectorSet(client.ps.origin, 0, 0, 24);
	client.NPC_class = CLASS_KYLE;
	brain.behaviorState = BS_FOLLOW_LEADER;
	brain.tempBehavior = BS_HUNT_AND_KILL;
	shelfNormal = 1;
	sweepCount = 0;
	rollEdge = 280;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_B, back, mins, maxs));
	rollEdge = 222;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_B, back, mins, maxs));
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	rollGap = 104;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	rollGap = 0;
	rollEdge = 174;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	rollEdge = 152;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_L, first, mins, maxs));
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_R, back, mins, maxs));
	rollEdge = 140;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_L, first, mins, maxs));
	rollWall = 130;
	rollClip = CONTENTS_SOLID;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	rollClip = CONTENTS_BOTCLIP;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	rollWall = 0;
	rollEdge = 200;
	g_entities[10].r.svFlags = SVF_GLASS_BRUSH;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_R, back, mins, maxs));
	g_entities[10].r.svFlags = 0;
	shelfNormal = 0.4f;
	CHECK(!JAR_JediRollSupported(&actor, BOTH_ROLL_R, back, mins, maxs));
	sweepCount = 0;
	pendingTask = TID_MOVE_NAV;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	pendingTask = -1;
	runningScript = qtrue;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	runningScript = qfalse;
	client.ps.groundEntityNum = ENTITYNUM_NONE;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	client.ps.groundEntityNum = ENTITYNUM_WORLD;
	campaign = qfalse;
	CHECK(JAR_JediRollSupported(&actor, BOTH_ROLL_F, first, mins, maxs));
	campaign = qtrue;
	CHECK(!sweepCount);
	imports.Trace = NULL;
}

static void butterflyRole(void)
{
	approach(BOTH_STAND1, 0);
	client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_PLAYER;
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.saberEntityNum = 300;
	client.ps.saberMove = LS_READY;
	brain.scriptFlags = SCF_LOOK_FOR_ENEMIES;
	level.maxclients = 2;
	waiting = qfalse;
	for (int seat = 0; seat < 2; ++seat) {
		guest.s.number = seat;
		client.NPC_class = CLASS_SHADOWTROOPER;
		actor.NPC_type = "ShadowTrooper";
		CHECK(JAR_JediButterflyRole(&actor, qtrue));
		CHECK(!JAR_JediButterflyRole(&actor, qfalse));
		client.NPC_class = CLASS_REBORN;
		actor.NPC_type = "alora";
		CHECK(!JAR_JediButterflyRole(&actor, qtrue));
		actor.NPC_type = "ALORA_DUAL";
		CHECK(JAR_JediButterflyRole(&actor, qtrue));
		CHECK(!JAR_JediButterflyRole(&actor, qfalse));
	}

#define EXCLUDE(field, value, normal) do { field = value; CHECK(!JAR_JediButterflyRole(&actor, qtrue)); field = normal; } while (0)
	EXCLUDE(guest.r.svFlags, SVF_BOT, 0);
	EXCLUDE(inactive, &guest, NULL);
	EXCLUDE(friendly, &guest, NULL);
	EXCLUDE(client.ps.saberBlocked, BLOCKED_BOUNCE_MOVE, BLOCKED_NONE);
	EXCLUDE(client.ps.saberLockTime, level.time + 1, 0);
	EXCLUDE(client.ps.fd.forcePowersActive, 1 << FP_RAGE, 0);
	EXCLUDE(client.ps.fd.forceRageRecoveryTime, level.time, 0);
	EXCLUDE(brain.scriptFlags, SCF_LOOK_FOR_ENEMIES | SCF_NO_ACROBATICS, SCF_LOOK_FOR_ENEMIES);
	EXCLUDE(brain.behaviorState, BS_CINEMATIC, BS_DEFAULT);
	EXCLUDE(pendingTask, TID_MOVE_NAV, -1);
	EXCLUDE(runningScript, qtrue, qfalse);
	EXCLUDE(scene, qtrue, qfalse);
	EXCLUDE(waiting, qtrue, qfalse);
	EXCLUDE(campaign, qfalse, qtrue);
#undef EXCLUDE
	CHECK(JAR_JediButterflyRole(&actor, qtrue));
	// Native MP gives Tavion her own roll even outside campaign play.
	client.NPC_class = CLASS_TAVION;
	actor.NPC_type = NULL;
	campaign = qfalse;
	CHECK(JAR_JediButterflyRole(&actor, qfalse));
	campaign = qtrue;
}

static void matchSpeed(void)
{
	approach(BOTH_STAND1, 0);
	const int speed = 1 << FP_SPEED;
	client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_PLAYER;
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.saberEntityNum = 300;
	client.ps.fd.forcePowersKnown = speed;
	client.ps.fd.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_3;
	brain.scriptFlags = SCF_LOOK_FOR_ENEMIES;
	level.maxclients = 2;
	waiting = qfalse;
	for (int seat = 0; seat < 2; ++seat) {
		guest.s.number = seat;
		client.NPC_class = CLASS_SHADOWTROOPER;
		actor.NPC_type = "ShadowTrooper";
		guestClient.ps.fd.forcePowersActive = 1 << FP_SEE;
		CHECK(!JAR_JediMatchSpeed(&actor, qfalse));
		CHECK(!JAR_JediMatchSpeed(&actor, qtrue));
		guestClient.ps.fd.forcePowersActive |= speed;
		CHECK(JAR_JediMatchSpeed(&actor, qfalse));
		client.NPC_class = CLASS_REBORN;
		actor.NPC_type = "alora";
		CHECK(!JAR_JediMatchSpeed(&actor, qfalse));
		actor.NPC_type = "ALORA_DUAL";
		CHECK(JAR_JediMatchSpeed(&actor, qfalse));
		client.ps.fd.forcePowersActive = speed;
		CHECK(!JAR_JediMatchSpeed(&actor, qfalse));
		CHECK(!JAR_JediMatchSpeed(&actor, qtrue)); // A second cast would cancel it.
		client.ps.fd.forcePowersActive = 0;
	}
#define EXCLUDE(field, value, normal) do { field = value; CHECK(!JAR_JediMatchSpeed(&actor, qfalse)); field = normal; } while (0)
	EXCLUDE(client.ps.fd.forcePowersKnown, 0, speed);
	EXCLUDE(client.ps.fd.forcePowerLevel[FP_SPEED], 0, FORCE_LEVEL_3);
	EXCLUDE(guest.s.number, MAX_CLIENTS, 1);
	EXCLUDE(guest.r.svFlags, SVF_BOT, 0);
	EXCLUDE(inactive, &guest, NULL);
	EXCLUDE(friendly, &guest, NULL);
	EXCLUDE(guestClient.ps.pm_type, PM_SPECTATOR, PM_NORMAL);
	EXCLUDE(brain.scriptFlags, SCF_LOCKED_ENEMY, SCF_LOOK_FOR_ENEMIES);
	EXCLUDE(pendingTask, TID_ANIM_LOWER, -1);
	EXCLUDE(runningScript, qtrue, qfalse);
	EXCLUDE(scene, qtrue, qfalse);
	EXCLUDE(waiting, qtrue, qfalse);
	EXCLUDE(actor.enemy, NULL, &guest);
#undef EXCLUDE
	CHECK(JAR_JediMatchSpeed(&actor, qfalse));
	campaign = qfalse;
	CHECK(!JAR_JediMatchSpeed(&actor, qfalse));
	CHECK(JAR_JediMatchSpeed(&actor, qtrue)); // Native MP rank or Tavion.
	campaign = qtrue;
}

static void attackOffset(void)
{
	approach(BOTH_STAND1, 0);
	client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_PLAYER;
	client.NPC_class = CLASS_REBORN;
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.saberEntityNum = 300;
	brain.scriptFlags = SCF_LOOK_FOR_ENEMIES;
	actor.spawnflags = JSF_AMBUSH;
	level.maxclients = 2;
	waiting = qfalse;
	// Identical duels near opposite map corners. The teammate on
	// the other side must have no influence on this step.
	for (int seat = 0; seat < 2; ++seat) {
		actor.enemy = &g_entities[seat];
		*actor.enemy = guest;
		actor.enemy->s.number = seat;
		for (int shift = -2048; shift <= 2048; shift += 2048) {
			VectorSet(actor.r.currentOrigin, shift, -shift, 384);
			for (int yaw = 0; yaw < 360; yaw += 45) {
				vec3_t forward, right, center;
				actor.r.currentAngles[YAW] = yaw;
				AngleVectors(actor.r.currentAngles, forward, right, NULL);
				VectorMA(actor.r.currentOrigin, 48, forward, center);
				for (int side = -12; side <= 12; side += 24) {
					VectorMA(center, side, right, actor.enemy->r.currentOrigin);
					VectorMA(center, -side, right, g_entities[1-seat].r.currentOrigin);
					CHECK(fabsf(JAR_JediAttackOffset(&actor) - side) < 0.001f);
				}
			}
		}
		brain.scriptFlags |= SCF_IGNORE_ALERTS; // Released ambusher.
	}
	// Only change autonomous attacks against a live party member.
	VectorClear(actor.r.currentAngles);
	VectorSet(actor.r.currentOrigin, 40, 1000, 0);
	VectorSet(actor.enemy->r.currentOrigin, 88, 988, 0);
	CHECK(JAR_JediAttackOffset(&actor) == 12);
#define ORIGINAL() CHECK(JAR_JediAttackOffset(&actor) == -988)
	campaign = qfalse;
	ORIGINAL();
	campaign = qtrue;
	actor.client->noclip = qtrue;
	ORIGINAL();
	actor.client->noclip = qfalse;
	brain.scriptFlags |= SCF_LOCKED_ENEMY;
	ORIGINAL();
	brain.scriptFlags &= ~SCF_LOCKED_ENEMY;
	inactive = actor.enemy;
	ORIGINAL();
	inactive = NULL;
	actor.enemy->r.svFlags = SVF_BOT;
	ORIGINAL();
	actor.enemy->r.svFlags = 0;
	waiting = qtrue;
	ORIGINAL();
	waiting = qfalse;
	pendingTask = TID_MOVE_NAV;
	ORIGINAL();
	pendingTask = -1;
#undef ORIGINAL
	CHECK(JAR_JediAttackOffset(&actor) == 12);
	memset(g_entities, 0, 2 * sizeof(*g_entities));
}

static void openingDistance(void)
{
	approach(BOTH_STAND1, 0);
	client.playerTeam = NPCTEAM_ENEMY;
	client.NPC_class = CLASS_REBORN;
	brain.rank = RANK_LT_JG;
	brain.stats.aggression = 4;
	brain.stats.runSpeed = 200;
	brain.scriptFlags = SCF_CHASE_ENEMIES;
	client.ps.saberMove = LS_READY;
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.saberEntityNum = 300;
	client.saber[0].numBlades = 1;
	client.saber[0].model[0] = 's';
	guestClient.ps.saberEntityNum = 301;
	guestClient.ps.groundEntityNum = ENTITYNUM_WORLD;
	level.maxclients = 2;
	g_entities[1] = guest;
	g_entities[1].s.number = 1;
	actor.enemy = &g_entities[1];
	g_entities[0].r.currentOrigin[0] = 200;
	usercmd_t cmd = {0};
	// Same 300 ms prediction and integer gap as Jedi_AttackDecide.
	for (int length = 32; length <= 48; length += 8) {
		client.saber[0].blade[0].lengthMax = length;
		for (int distance = 50; distance <= 200; ++distance) {
			actor.enemy->r.currentOrigin[0] = distance;
			for (int speed = -80; speed <= 80; speed += 40) {
				guestClient.ps.velocity[0] = speed;
				const int gap = (int)(distance + 0.3f * speed - (length + 15 * 1.5f + 16));
				const qboolean wait = speed >= 0 && distance > length + 72 && gap > 32 && gap < 64;
				CHECK(JAR_JediOpeningStep(&actor, &cmd, gap) == wait);
				client.ps.velocity[0] = 120;
				CHECK(!JAR_JediOpeningStep(&actor, &cmd, gap));
				client.ps.velocity[0] = 0;
			}
		}
	}
	guestClient.ps.velocity[0] = 0;
	actor.enemy->r.currentOrigin[0] = 123;
	client.saber[0].blade[0].lengthMax = 32;
#define STEP() JAR_JediOpeningStep(&actor, &cmd, 52)
	CHECK(STEP());
#define KEEP(field, value, restore) do { field = value; CHECK(!STEP()); field = restore; CHECK(STEP()); } while (0)
	KEEP(cmd.forwardmove, 127, 0);
	KEEP(cmd.rightmove, -127, 0);
	KEEP(cmd.upmove, 127, 0);
	KEEP(client.ps.saberMove, LS_PARRY_UR, LS_READY);
	KEEP(client.ps.saberMove, LS_A_T2B, LS_READY);
	KEEP(client.ps.saberBlocked, BLOCKED_TOP, BLOCKED_NONE);
	KEEP(client.ps.saberEventFlags, SEF_LOCK_WON, 0);
	KEEP(client.ps.weaponTime, 150, 0);
	KEEP(client.ps.fd.forceJumpCharge, 40, 0);
	KEEP(client.ps.groundEntityNum, ENTITYNUM_NONE, ENTITYNUM_WORLD);
	KEEP(client.saber[0].numBlades, 2, 1);
	KEEP(client.saber[1].model[0], 's', 0);
	KEEP(guestClient.ps.weapon, WP_BLASTER, WP_SABER);
	KEEP(guestClient.ps.saberInFlight, qtrue, qfalse);
	KEEP(guestClient.ps.saberHolstered, 2, 0);
	guestClient.ps.saberHolstered = 1;
	guestClient.ps.fd.saberAnimLevelBase = SS_FAST;
	CHECK(!STEP());
	guestClient.ps.fd.saberAnimLevelBase = SS_DUAL;
	CHECK(STEP());
	guestClient.ps.fd.saberAnimLevelBase = SS_STAFF;
	CHECK(STEP());
	KEEP(guestClient.ps.saberInFlight, qtrue, qfalse);
	KEEP(guestClient.ps.saberHolstered, 2, 1);
	guestClient.ps.saberHolstered = 0;
	guestClient.ps.fd.saberAnimLevelBase = SS_NONE;
	KEEP(guestClient.ps.groundEntityNum, ENTITYNUM_NONE, ENTITYNUM_WORLD);
	KEEP(guestClient.ps.duelInProgress, qtrue, qfalse);
	KEEP(guestClient.ps.legsAnim, BOTH_KNOCKDOWN4, BOTH_STAND1);
	KEEP(guestClient.ps.forceHandExtend, HANDEXTEND_FORCEPUSH, HANDEXTEND_NONE);
	KEEP(brain.rank, RANK_LT, RANK_LT_JG);
	KEEP(brain.stats.aggression, 6, 4);
	KEEP(brain.stats.aggression, 3, 4);
	KEEP(brain.stats.runSpeed, 0, 200);
	KEEP(brain.behaviorState, BS_FOLLOW_LEADER, BS_DEFAULT);
	KEEP(brain.goalEntity, &g_entities[0], NULL);
	KEEP(brain.aiFlags, NPCAI_BLOCKED, 0);
	KEEP(brain.shotTime, level.time + 1, 0);
	KEEP(cmd.buttons, BUTTON_FORCEGRIP, 0);
	KEEP(client.ps.fd.forcePowersActive, 1 << FP_DRAIN, 0);
	KEEP(client.ps.fd.forcePowersActive, 1 << FP_HEAL, 0);
	KEEP(heldTimer, "movenone", NULL);
	KEEP(heldTimer, "strafeRight", NULL);
	KEEP(heldTimer, "duck", NULL);
	KEEP(brain.attackHoldTime, level.time + 1, 0);
	KEEP(actor.behaviorSet[BSET_ATTACK], "test", NULL);
	KEEP(brain.scriptFlags, 0, SCF_CHASE_ENEMIES);
	KEEP(brain.scriptFlags, SCF_CHASE_ENEMIES | SCF_LOCKED_ENEMY, SCF_CHASE_ENEMIES);
	KEEP(runningScript, qtrue, qfalse);
	KEEP(scene, qtrue, qfalse);
	KEEP(client.playerTeam, NPCTEAM_PLAYER, NPCTEAM_ENEMY);
	KEEP(autonomous, qfalse, qtrue);
	KEEP(campaign, qfalse, qtrue);
	KEEP(g_entities[0].r.currentOrigin[0], 160, 200);
#undef KEEP
	g_entities[0].r.currentOrigin[0] = 40;
	inactive = &g_entities[0];
	CHECK(STEP());
	inactive = NULL;
	CHECK(!STEP());
#undef STEP
	memset(&g_entities[0], 0, 2 * sizeof(g_entities[0]));
	level.maxclients = 0;
}

static void specialRanks(void)
{
	static const struct { char *name, *role; int kind; qboolean expert; } fighters[] = {
		{ "alora", "npc_alora", CLASS_REBORN, qfalse },
		{ "rosh_dark", "rosh", CLASS_REBORN, qfalse },
		{ "alora_dual", "npc_alorals3", CLASS_REBORN, qtrue },
		{ "tavion_scepter", NULL, CLASS_TAVION, qtrue },
		{ "ShadowTrooper", NULL, CLASS_SHADOWTROOPER, qtrue },
		{ "RebornMaster", NULL, CLASS_REBORN, qfalse }
	};
	const int moves[] = { BOTH_SPINATTACK6, BOTH_SPINATTACK7, BOTH_ROLL_F, BOTH_ROLL_STAB };
	for (int i = 0; i < ARRAY_LEN(fighters); ++i)
	for (int j = 0; j < ARRAY_LEN(moves); ++j) {
		int attempts = 0;
		for (int seed = 1; seed <= 64; ++seed) {
			approach(moves[j], 1);
			actor.s.eType = ET_NPC;
			actor.NPC_type = fighters[i].name;
			actor.targetname = fighters[i].role;
			client.NPC_class = fighters[i].kind;
			brain.rank = RANK_LT;
			client.ps.saberBlocked = BLOCKED_NONE;
			Rand_Init(seed * 2029);
			const qboolean expected = fighters[i].expert ||
				Q_irand(j < 2 ? 0 : -3, RANK_LT) > RANK_LT_JG;
			Rand_Init(seed * 2029);
			CHECK(Jedi_EvadeSpecial() == expected);
			if (!expected) CHECK(!timers && !rolls && !cooldown);
			attempts += expected;
		}
		CHECK(attempts && (attempts == 64) == fighters[i].expert);
	}
	approach(BOTH_SPINATTACK6, 1);
	campaign = qfalse;
	actor.NPC_type = "alora";
	client.NPC_class = CLASS_REBORN;
	brain.rank = RANK_CIVILIAN;
	client.ps.saberBlocked = BLOCKED_NONE;
	CHECK(Jedi_EvadeSpecial()); // Ordinary MP uses the original name check.
}

static void evadeSpecial(void)
{
	for (int side = -1; side <= 1; side += 2) {
		// The other player's blade has already selected a directional guard.
		approach(BOTH_ROLL_F, side);
		CHECK(!Jedi_EvadeSpecial());
		CHECK(client.ps.saberMove == LS_PARRY_UR && client.ps.saberBlocked == BLOCKED_BOUNCE_MOVE);
		CHECK(!rolls && !timers && !NPCS.ucmd.rightmove && !NPCS.ucmd.upmove);

		// After PMove consumes the guard, either side can roll normally.
		client.ps.saberBlocked = BLOCKED_NONE;
		CHECK(Jedi_EvadeSpecial() && rolls == 1 && cooldown == 3000);
		CHECK(client.ps.saberMove == LS_NONE && NPCS.ucmd.rightmove == side * 127);
		CHECK(client.ps.legsAnim == (side < 0 ? BOTH_ROLL_L : BOTH_ROLL_R));

		approach(BOTH_ROLL_F, side);
		campaign = qfalse;
		CHECK(Jedi_EvadeSpecial() && rolls == 1 && client.ps.saberMove == LS_NONE);

		approach(BOTH_ROLL_F, side);
		brain.scriptFlags = SCF_NO_ACROBATICS;
		CHECK(Jedi_EvadeSpecial() && !rolls && NPCS.ucmd.rightmove == side * 127);
		CHECK(client.ps.saberMove == LS_PARRY_UR);

		approach(BOTH_ROLL_F, side);
		client.ps.weaponTime = 1;
		CHECK(Jedi_EvadeSpecial() && !rolls && NPCS.ucmd.rightmove == side * 127);
		CHECK(client.ps.saberMove == LS_PARRY_UR);

		approach(BOTH_ROLL_STAB, side);
		CHECK(Jedi_EvadeSpecial() && NPCS.ucmd.upmove > 0 && !rolls);
		CHECK(client.ps.saberMove == LS_PARRY_UR);
		approach(side < 0 ? BOTH_SPINATTACK6 : BOTH_SPINATTACK7, side);
		CHECK(Jedi_EvadeSpecial() && NPCS.ucmd.forwardmove < 0 && !rolls);
		CHECK(client.ps.saberMove == LS_PARRY_UR);
	}
}

static void rearApproach(int side)
{
	approach(BOTH_ROLL_F, side);
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.viewangles[YAW] = 0;
	Rand_Init(172);
}

static void rollDirection(void)
{
	for (int side = -1; side <= 1; side += 2) {
		rearApproach(side);
		campaign = qfalse;
		CHECK(Jedi_EvadeSpecial() && rolls == 1 && NPCS.ucmd.rightmove == 127 * side && checks == 1);
		const int next = Q_irand(0, 32767);

		// Check both sides in the actor's frame at different world headings.
		for (int yaw = 0; yaw < 360; yaw += 90) {
			rearApproach(side);
			guestClient.ps.viewangles[YAW] = client.ps.viewangles[YAW] = yaw;
			vec3_t forward, right;
			AngleVectors(client.ps.viewangles, forward, right, NULL);
			VectorScale(forward, 65, client.ps.origin);
			VectorMA(client.ps.origin, -18 * side, right, client.ps.origin);
			CHECK(Jedi_EvadeSpecial() && rolls == 1 && cooldown == 3000);
			CHECK(strafe == -side && NPCS.ucmd.rightmove == strafe * 127);
			CHECK(client.ps.legsAnim == (strafe < 0 ? BOTH_ROLL_L : BOTH_ROLL_R));
			CHECK(DotProduct(client.ps.origin, right) * NPCS.ucmd.rightmove > 0);
			CHECK(Q_irand(0, 32767) == next);
		}

		// Preserve the original exit if any check of the alternative fails.
		for (int probe = 2; probe <= 6; ++probe) {
			rearApproach(side);
			blockedProbe = probe;
			CHECK(Jedi_EvadeSpecial() && checks == probe && rolls == 1 && strafe == side);
		}

		for (int mode = 0; mode < 9; ++mode) {
			rearApproach(side);
			if (mode == 0) client.ps.viewangles[YAW] = -45 * side; // oblique
			if (mode == 1) client.ps.viewangles[YAW] = 20 * side; // moving away
			if (mode == 2) client.ps.origin[1] = 12 * side; // already in the lane
			if (mode == 3) brain.scriptFlags = SCF_DONT_FIRE;
			if (mode == 4) client.ps.fd.forceJumpCharge = 320;
			if (mode == 5) NPCS.ucmd.upmove = 127;
			if (mode == 6) brain.scriptFlags = SCF_NO_ACROBATICS;
			if (mode == 7) client.ps.weaponTime = 1;
			if (mode == 8) client.ps.fd.forcePowersActive = 1 << FP_SPEED;
			CHECK(Jedi_EvadeSpecial() && strafe == side && checks == 1);
			CHECK(rolls == (mode != 6 && mode != 7) && Q_irand(0, 32767) == next);
		}
	}
}

static void rollStabWindow(void)
{
	for (int grounded = 0; grounded <= 1; ++grounded) {
		for (int elapsed = 399; elapsed <= 401; ++elapsed) {
			approach(BOTH_ROLL_STAB, 1);
			guestClient.ps.torsoTimer = 900 - elapsed;
			if (grounded) brain.scriptFlags = SCF_NO_ACROBATICS;
			CHECK(Jedi_EvadeSpecial() == (elapsed <= 400));
			if (elapsed > 400)
				CHECK(!timers && !NPCS.ucmd.upmove && !NPCS.ucmd.rightmove);
			else if (grounded)
				CHECK(!rolls && NPCS.ucmd.rightmove && cooldown == 3000);
			else
				CHECK(NPCS.ucmd.upmove > 0 && cooldown == 2000);
		}
	}

	// PMove can return to ready while the old torso pose is still visible.
	approach(BOTH_ROLL_STAB, 1);
	guestClient.ps.torsoTimer = 0;
	guestClient.ps.saberMove = LS_READY;
	CHECK(!Jedi_EvadeSpecial() && !timers);

	// Other animation sets need their own elapsed time, not a fixed timer.
	approach(BOTH_ROLL_STAB, 1);
	stabAnimations[BOTH_ROLL_STAB].numFrames = 22;
	CHECK(!Jedi_EvadeSpecial());
	bgAllAnims[0].anims = NULL;
	CHECK(Jedi_EvadeSpecial());

	// Alternate damage rules and ordinary MP keep their original response.
	for (int mode = 0; mode < 4; ++mode) {
		approach(BOTH_ROLL_STAB, 1);
		guestClient.ps.torsoTimer = 200;
		if (mode == 0) campaign = qfalse;
		if (mode == 1) d_saberSPStyleDamage.integer = 0;
		if (mode == 2) g_saberRealisticCombat.integer = 1;
		if (mode == 3) guestClient.ps.saberInFlight = qtrue;
		CHECK(Jedi_EvadeSpecial() && NPCS.ucmd.upmove > 0);
	}
}

static void jumpApproach(int seed)
{
	approach(BOTH_ROLL_STAB, 1);
	client.ps.saberBlocked = BLOCKED_NONE;
	client.ps.saberMove = LS_READY;
	client.ps.fd.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_1;
	client.ps.velocity[2] = -60;
	client.ps.moveDir[1] = 1;
	NPCS.ucmd.rightmove = 64;
	NPCS.ucmd.buttons = BUTTON_WALKING;
	Rand_Init(seed * 12345 + 11);
}

static void evadeJump(void)
{
	int backwards = 0;
	for (int seed = 0; seed < 24; ++seed) {
		// A safe landing keeps the original retreat, cooldown and RNG.
		jumpApproach(seed);
		campaign = qfalse;
		CHECK(Jedi_EvadeSpecial() && cooldown == 3000 && sounds == 1);
		const int duration = moveback, count = timers, next = Q_irand(0, 32767);
		const usercmd_t accepted = NPCS.ucmd;
		if (moveback) ++backwards;

		jumpApproach(seed);
		CHECK(Jedi_EvadeSpecial() && cooldown == 3000 && !sounds);
		CHECK(client.ps.fd.forceJumpCharge == 320 && client.ps.velocity[2] == -30);
		CHECK(!client.ps.moveDir[1] && NPCS.ucmd.forwardmove == accepted.forwardmove);
		CHECK(NPCS.ucmd.buttons == accepted.buttons && !NPCS.ucmd.rightmove && !NPCS.ucmd.upmove);
		CHECK(moveback == duration && timers == count && Q_irand(0, 32767) == next);

		jumpApproach(seed);
		unsafeJump = qtrue;
		CHECK(!Jedi_EvadeSpecial());
		CHECK(!sounds && !timers && !client.ps.fd.forceJumpCharge && !NPCS.ucmd.upmove);
		CHECK(!NPCS.ucmd.forwardmove && NPCS.ucmd.rightmove == 64 && NPCS.ucmd.buttons == BUTTON_WALKING);
		CHECK(client.ps.velocity[2] == -60 && client.ps.moveDir[1] == 1);
		CHECK(Q_irand(0, 32767) == next);
	}
	CHECK(backwards > 0 && backwards < 24);

	// The same preview runs for ordinary jumps and script-constrained AI.
	jumpApproach(0);
	brain.scriptFlags = SCF_DONT_FIRE;
	JAR_JediJumpPreviewSound(&actor);
	CHECK(!sounds);
	autonomous = qfalse;
	JAR_JediJumpPreviewSound(&actor);
	CHECK(sounds == 1);
	autonomous = qtrue;
}

static void bossGrab(void)
{
	approach(BOTH_STAND1, 1);
	client.NPC_class = CLASS_KYLE;
	int attempts = 0;
	for (int i = 0; i < 128; ++i) {
		const int seed = i * 12345 + 11;
		Rand_Init(seed);
		const int first = Q_irand(0, 30);
		const int second = Q_irand(0, 30);
		if (!first) ++attempts;

		// A queued contact and a running cooldown both defer the draw.
		Rand_Init(seed);
		campaign = qtrue;
		client.ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
		CHECK(!JAR_JediWantsGrab(&actor));
		client.ps.saberBlocked = BLOCKED_NONE;
		grabBusy = qtrue;
		CHECK(!JAR_JediWantsGrab(&actor));
		grabBusy = qfalse;
		CHECK(JAR_JediWantsGrab(&actor) == !first && Q_irand(0, 30) == second);

		Rand_Init(seed);
		campaign = qfalse;
		client.ps.saberBlocked = BLOCKED_BOUNCE_MOVE;
		CHECK(JAR_JediWantsGrab(&actor) == !first && Q_irand(0, 30) == second);
	}
	CHECK(attempts > 0 && attempts < 128);
}

static void lockRoles(void)
{
	gentity_t fighter = {0};
	fighter.s.eType = ET_NPC;
	fighter.client = &client;
	fighter.NPC = &brain;
	const int bosses[] = {CLASS_DESANN, CLASS_TAVION, CLASS_LUKE, CLASS_KYLE};
	for (int i = 0; i < ARRAY_LEN(bosses); ++i) {
		client.NPC_class = bosses[i];
		CHECK(JAR_LockBoss(&fighter) && !JAR_LockSubboss(&fighter));
	}
	client.NPC_class = CLASS_SHADOWTROOPER;
	CHECK(!JAR_LockBoss(&fighter) && !JAR_LockSubboss(&fighter));
	client.NPC_class = CLASS_REBORN;
	char *names[] = {"Yoda", "tavion_scepter", "ALORA_DUAL", "Alora", "rosh_dark", "rebornmaster"};
	for (int i = 0; i < ARRAY_LEN(names); ++i) {
		fighter.NPC_type = names[i];
		CHECK(JAR_LockBoss(&fighter) == (i < 3));
		CHECK(JAR_LockSubboss(&fighter) == (i == 3 || i == 4));
	}
	client.NPC_class = CLASS_KYLE;
	fighter.NPC_type = "alora";
	CHECK(JAR_LockBoss(&fighter) && !JAR_LockSubboss(&fighter));
	fighter.s.eType = ET_PLAYER;
	CHECK(!JAR_LockBoss(&fighter) && !JAR_LockSubboss(&fighter));
	fighter.s.eType = ET_NPC;
	fighter.NPC = NULL;
	CHECK(!JAR_LockBoss(&fighter) && !JAR_LockSubboss(&fighter));
}

gentity_t g_entities[MAX_GENTITIES];
qboolean JAR_CampaignActive(void) { return campaign; }
qboolean BG_InSaberLock(int anim) { return anim == BOTH_BF1LOCK; }

static gentity_t *lockPair(int seat)
{
	static gclient_t player;
	gentity_t *self = &g_entities[MAX_CLIENTS], *other = &g_entities[seat];
	*self = (gentity_t){0};
	*other = (gentity_t){0};
	client = player = (gclient_t){0};
	brain = (gNPC_t){0};
	self->s.number = client.ps.clientNum = MAX_CLIENTS;
	other->s.number = player.ps.clientNum = seat;
	other->s.eType = ET_PLAYER;
	self->s.eType = ET_NPC;
	self->NPC = &brain;
	self->client = &client;
	other->client = &player;
	self->inuse = other->inuse = campaign = autonomous = qtrue;
	scene = qfalse;
	self->health = other->health = 100;
	level.maxclients = 4;
	level.time = 5000;
	player.pers.connected = CON_CONNECTED;
	client.ps.weapon = player.ps.weapon = WP_SABER;
	client.ps.torsoAnim = player.ps.torsoAnim = BOTH_BF1LOCK;
	client.ps.saberLockTime = player.ps.saberLockTime = level.time + 10000;
	client.ps.saberLockFrame = player.ps.saberLockFrame = 200;
	client.ps.saberLockEnemy = seat;
	player.ps.saberLockEnemy = MAX_CLIENTS;
	return self;
}

static gentity_t *winningPair(int seat)
{
	gentity_t *self = lockPair(seat);
	inactive = friendly = NULL;
	self->enemy = &g_entities[seat];
	gclient_t *other = self->enemy->client;
	other->pers.enterTime = 100;
	other->ps.persistant[PERS_SPAWN_COUNT] = 3;
	other->respawnTime = 200;
	client.ps.saberEventFlags = SEF_PARRIED;
	return self;
}

qboolean BG_SuperBreakWinAnim(int anim) { return anim == BOTH_LK_S_S_S_SB_1_W; }

qboolean BG_SaberLockBreakAnim(int anim)
{
	return anim == BOTH_CWCIRCLEBREAK || BG_SuperBreakWinAnim(anim) || anim == BOTH_LK_S_S_S_SB_1_L;
}

static void droidLock(void)
{
	for (int seat = 0; seat < 4; ++seat) {
		gentity_t *self = winningPair(seat), *player = self->enemy;
		client.ps.saberLockTime = player->client->ps.saberLockTime = 0;
		client.ps.saberLockFrame = player->client->ps.saberLockFrame = 0;
		player->client->ps.torsoAnim = BOTH_A2_T__B_;
		client.ps.torsoAnim = BOTH_A3__L__R;
		client.NPC_class = CLASS_SABER_DROID;
		CHECK(JAR_CampaignPreventsLock(self, player));
		CHECK(JAR_CampaignPreventsLock(player, self));
		campaign = qfalse;
		CHECK(!JAR_CampaignPreventsLock(self, player));
		campaign = qtrue;
		autonomous = qfalse;
		CHECK(!JAR_CampaignPreventsLock(player, self));
		autonomous = qtrue;
		client.NPC_class = CLASS_REBORN;
		CHECK(!JAR_CampaignPreventsLock(self, player));
	}
}

static void nextLock(void)
{
	static gclient_t idle;
	for (int seat = 0; seat < 4; ++seat) {
		gentity_t *self = winningPair(seat), *player = self->enemy;
		gentity_t *guest = &g_entities[(seat + 1) % 4];
		*guest = *player;
		idle = *player->client;
		guest->client = &idle;
		guest->s.number = idle.ps.clientNum = (seat + 1) % 4;
		CHECK(!JAR_CampaignPreventsLock(self, player));
		player->client->ps.torsoTimer = 750;
		JAR_AwardJediOpening(self, player);
		// Spending the attacking advantage cannot immediately put
		// the defeated player into a second lock.
		JAR_EndJediOpening(self);
		level.time += 2249;
		CHECK(JAR_CampaignPreventsLock(self, player) && JAR_CampaignPreventsLock(player, self));
		CHECK(!JAR_CampaignPreventsLock(self, guest));
		CHECK(!JAR_CampaignPreventsLock(guest, player));
		campaign = qfalse;
		CHECK(!JAR_CampaignPreventsLock(player, self));
		campaign = qtrue;
		autonomous = qfalse;
		CHECK(!JAR_CampaignPreventsLock(player, self));
		autonomous = qtrue;
		player->client->ps.duelInProgress = qtrue;
		CHECK(!JAR_CampaignPreventsLock(player, self));
		player->client->ps.duelInProgress = qfalse;
		player->r.svFlags |= SVF_BOT;
		CHECK(!JAR_CampaignPreventsLock(player, self));
		player->r.svFlags &= ~SVF_BOT;
		++level.time;
		CHECK(!JAR_CampaignPreventsLock(player, self));

		client.ps.torsoTimer = 1200;
		JAR_JediLostLock(self);
		level.time += 2699;
		CHECK(JAR_CampaignPreventsLock(self, player) && JAR_CampaignPreventsLock(guest, self));
		++level.time;
		CHECK(!JAR_CampaignPreventsLock(self, player));
		for (int i = 0; i < 2; ++i) {
			playerState_t *ps = i ? &client.ps : &player->client->ps;
			const int poses[] = { BOTH_KYLE_PA_1, BOTH_TAVION_SWORDPOWER, BOTH_CWCIRCLEBREAK,
				BOTH_LK_S_S_S_SB_1_W, BOTH_LK_S_S_S_SB_1_L };
			for (int j = 0; j < ARRAY_LEN(poses); ++j) {
				ps->torsoAnim = poses[j];
				ps->torsoTimer = 1;
				CHECK(JAR_CampaignPreventsLock(self, player));
				ps->torsoTimer = 0;
				CHECK(!JAR_CampaignPreventsLock(self, player));
			}
			ps->torsoAnim = BOTH_A2_STABBACK1;
			ps->torsoTimer = 301;
			CHECK(JAR_CampaignPreventsLock(player, self));
			ps->torsoTimer = 300;
			CHECK(!JAR_CampaignPreventsLock(player, self));
			// MP stays down until the pose changes, even at zero.
			ps->legsAnim = BOTH_KNOCKDOWN4;
			ps->legsTimer = 1;
			CHECK(JAR_CampaignPreventsLock(self, player));
			ps->legsTimer = 0;
			CHECK(JAR_CampaignPreventsLock(self, player));
			ps->legsAnim = BOTH_GETUP4;
			ps->legsTimer = 1;
			CHECK(JAR_CampaignPreventsLock(self, player));
			ps->legsTimer = 0;
			CHECK(!JAR_CampaignPreventsLock(self, player));
		}
	}
}

static void breakPose(void)
{
	for (int rank = RANK_CIVILIAN; rank <= RANK_CAPTAIN; ++rank) {
		for (int ground = 0; ground <= 1; ++ground) {
			gentity_t *self = winningPair(0);
			usercmd_t cmd = {0};
			client.ps.saberLockTime = self->enemy->client->ps.saberLockTime = 0;
			client.ps.torsoAnim = BOTH_LK_S_S_S_SB_1_W;
			client.ps.torsoTimer = 1;
			client.ps.groundEntityNum = ground ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
			VectorSet(client.ps.velocity, 5, 12, 30);
			VectorSet(client.ps.moveDir, 1, 0, 0);
			cmd.forwardmove = cmd.upmove = cmd.rightmove = 127;
			cmd.buttons = BUTTON_ATTACK | BUTTON_WALKING;
			brain.rank = rank;
			brain.attackHoldTime = level.time + 100;
			CHECK(!JAR_JediFinishingBreak(self, &cmd));
			JAR_AwardJediOpening(self, self->enemy);
			CHECK(JAR_JediFinishingBreak(self, &cmd));
			CHECK(!cmd.forwardmove && !cmd.rightmove && !cmd.upmove);
			CHECK(cmd.buttons == BUTTON_WALKING && !brain.attackHoldTime);
			CHECK(client.ps.velocity[2] == (ground ? 0 : 30) && !client.ps.moveDir[0]);
			CHECK(JAR_JediWonLock(self));
			client.ps.torsoTimer = 0;
			CHECK(!JAR_JediFinishingBreak(self, &cmd) && JAR_JediWonLock(self));
			client.ps.torsoTimer = 1;
			client.ps.torsoAnim = BOTH_PAIN2;
			CHECK(!JAR_JediFinishingBreak(self, &cmd));
		}
	}
}

static void lostOpening(void)
{
	const int poses[] = {-1, 0, 300, 500, 750, 952, 1200};
	for (int seat = 0; seat < 4; ++seat) {
		for (int i = 0; i < ARRAY_LEN(poses); ++i) {
			gentity_t *self = winningPair(seat);
			gentity_t *player = self->enemy;
			const int expected = level.time + Q_max(0, poses[i]) + 500;
			CHECK(JAR_JediLockDuelist(&client.ps, &player->client->ps, qtrue) == self);
			client.ps.torsoTimer = poses[i];
			brain.attackHoldTime = level.time + 250;
			JAR_JediLostLock(self);
			CHECK(self->painDebounceTime == expected && !brain.attackHoldTime);
			CHECK(!player->painDebounceTime && !brain.jarOpening.seat);
			self->painDebounceTime = expected + 20;
			JAR_JediLostLock(self);
			CHECK(self->painDebounceTime == expected + 20);
			level.time = INT_MAX - 100;
			JAR_JediLostLock(self);
			CHECK(self->painDebounceTime == INT_MAX);
		}
	}
}

static void finishingOdds(void)
{
	gentity_t *self = winningPair(0);
	for (int role = 0; role < 6; ++role) {
		self->NPC_type = role == 3 ? "Alora" : role == 5 ? "rosh_dark" : "RebornMaster";
		client.NPC_class = role == 2 ? CLASS_KYLE : role == 4 ? CLASS_SHADOWTROOPER : CLASS_REBORN;
		for (int strength = 0; strength <= 9; ++strength) {
			for (int i = 0; i < 256; ++i) {
				const int seed = 8421 * i + 1;
				Rand_Init(seed);
				int special = Q_irand(0, 7) < strength;
				if (special && role >= 2 && Q_irand(0, 4))
					special = 0;
				const int next = Q_irand(0, 30000);
				Rand_Init(seed);
				CHECK(JAR_JediSuperBreak(role ? self : NULL, strength) == special);
				CHECK(Q_irand(0, 30000) == next);
			}
		}
	}
}

static void collateralLock(void)
{
	static gclient_t host;
	for (int a = 0; a < 4; ++a) {
		for (int b = 0; b < 4; ++b) {
			if (a == b) continue;
			gentity_t *self = winningPair(a);
			gentity_t *other = self->enemy;
			gentity_t *target = &g_entities[b];
			*target = *other;
			host = *other->client;
			target->client = &host;
			target->s.number = host.ps.clientNum = b;
			host.ps.saberLockTime = host.ps.saberLockFrame = 0;
			self->enemy = target;
			// Decide recovery from the actual pair. No follow-up on
			// the player who was never in the lock.
			CHECK(JAR_JediLockDuelist(&client.ps, &other->client->ps, qtrue) == self);
			CHECK(!JAR_JediLockDuelist(&client.ps, &host.ps, qtrue));
			other->client->ps.torsoTimer = 750;
			JAR_AwardJediOpening(self, other);
			CHECK(JAR_CampaignPreventsLock(other, self));
			CHECK(!JAR_CampaignPreventsLock(target, self));
			CHECK(other->client->jarNextSaberLock == level.time + 2250 && !host.jarNextSaberLock);
			CHECK(self->enemy == target && !JAR_JediWonLock(self) && !brain.jarOpening.seat);
			CHECK(client.ps.saberEventFlags == SEF_PARRIED);
			self->enemy = other;
			CHECK(!JAR_JediWonLock(self));
		}
	}
}

static void lockOpening(void)
{
	for (int seat = 0; seat < 4; ++seat) {
		gentity_t *self = winningPair(seat);
		gentity_t *other = self->enemy;
		playerState_t *foe = &other->client->ps;
		CHECK(!JAR_JediLockDuelist(&client.ps, foe, qfalse));
		CHECK(!JAR_JediLockDuelist(foe, &client.ps, qtrue));
		CHECK(!JAR_JediLockDuelist(&client.ps, &client.ps, qtrue));
		self->enemy = NULL;
		CHECK(JAR_JediLockDuelist(&client.ps, foe, qtrue) == self);
		JAR_AwardJediOpening(self, other);
		CHECK(other->client->jarNextSaberLock == level.time + 1500);
		CHECK(!JAR_JediWonLock(self) && !brain.jarOpening.seat);
		self->enemy = other;
		CHECK(JAR_JediLockDuelist(&client.ps, foe, qtrue) == self);
		CHECK(!client.ps.saberLockHits);
		client.ps.saberLockTime = foe->saberLockTime = 0;
		const int poses[] = {-1, 0, 1, 575, 1200};
		for (int i = 0; i < ARRAY_LEN(poses); ++i) {
			foe->torsoTimer = poses[i];
			const int start = level.time;
			const int ready = start + Q_max(0, poses[i]) + 500;
			other->painDebounceTime = 0;
			JAR_AwardJediOpening(self, other);
			CHECK(!other->painDebounceTime && brain.jarOpening.seat == seat + 1);
			CHECK(JAR_JediPressingWin(self));
			level.time = ready - 1;
			CHECK(JAR_JediPressingWin(self));
			// Another party member hits the loser, extending pain.
			other->painDebounceTime = ready + 4000;
			level.time = ready;
			CHECK(!JAR_JediPressingWin(self) && JAR_JediWonLock(self));
			level.time = ready + 2000;
			CHECK(JAR_JediWonLock(self));
			++level.time;
			CHECK(!JAR_JediWonLock(self) && !brain.jarOpening.seat);
			CHECK(client.ps.saberEventFlags == SEF_PARRIED);
		}

		// End the advantage before any attack, guard or movement decision.
		for (int mode = 0; mode < 18; ++mode) {
			self = winningPair(seat);
			JAR_AwardJediOpening(self, other);
			client.ps.saberLockTime = foe->saberLockTime = 0;
			switch (mode) {
			case 0: self->enemy = &g_entities[(seat + 1) % 4]; break;
			case 1: ++other->client->pers.enterTime; break;
			case 2: ++foe->persistant[PERS_SPAWN_COUNT]; break;
			case 3: other->client->respawnTime = level.time + 1; break;
			case 4: other->r.svFlags |= SVF_BOT; break;
			case 5: inactive = other; break;
			case 6: friendly = other; break;
			case 7: client.ps.saberInFlight = qtrue; break;
			case 8: brain.scriptFlags |= SCF_DONT_FIRE; break;
			case 9: autonomous = qfalse; break;
			case 10: scene = qtrue; break;
			case 11: --level.time; break;
			case 12: client.ps.duelInProgress = qtrue; break;
			case 13: foe->duelInProgress = qtrue; break;
			case 14: foe->saberLockTime = level.time + 200; break;
			case 15: client.ps.saberLockTime = level.time + 200; break;
			case 16: campaign = qfalse; break;
			case 17: JAR_CancelJediOpening(self); break;
			}
			CHECK(!JAR_JediPressingWin(self) && !JAR_JediWonLock(self));
			CHECK(!brain.jarOpening.seat && client.ps.saberEventFlags == SEF_PARRIED);
		}
		for (int mode = 0; mode < 9; ++mode) {
			self = winningPair(seat);
			switch (mode) {
			case 0: other->r.svFlags |= SVF_BOT; break;
			case 1: foe->duelInProgress = qtrue; break;
			case 2: brain.controlledTime = level.time + 1; break;
			case 3: inactive = other; break;
			case 4: friendly = other; break;
			case 5: scene = qtrue; break;
			case 6: campaign = qfalse; break;
			case 7: autonomous = qfalse; break;
			case 8: --foe->saberLockTime; break;
			}
			CHECK(!JAR_JediLockDuelist(&client.ps, foe, qtrue));
		}
	}

	gentity_t *self = winningPair(0);
	brain.rank = RANK_CAPTAIN;
	client.NPC_class = CLASS_SHADOWTROOPER;
	JAR_AwardJediOpening(self, self->enemy);
	CHECK(JAR_JediFollowChance(self) == 5);
	client.NPC_class = CLASS_REBORN;
	CHECK(JAR_JediFollowChance(self) == RANK_CAPTAIN);
	self->NPC_type = "Alora";
	brain.rank = RANK_LT;
	CHECK(JAR_JediFollowChance(self) == RANK_LT);
	brain.rank = RANK_CAPTAIN;
	self->NPC_type = "alora_dual";
	CHECK(JAR_JediFollowChance(self) == 20);
	JAR_EndJediOpening(self);
	CHECK(client.ps.saberEventFlags == SEF_PARRIED);
	client.ps.saberEventFlags |= SEF_LOCK_WON;
	JAR_CancelJediOpening(self);
	CHECK(JAR_JediWonLock(self) && JAR_JediFollowChance(self) == RANK_CAPTAIN);
	client.NPC_class = CLASS_TAVION;
	CHECK(JAR_JediFollowChance(self) == 10);
}

static void lockOdds(gentity_t *self, int difficulty, float chance, int role, qboolean solo)
{
	vmCvar_t skill = {0};
	skill.integer = difficulty;
	skill.value = (float)difficulty;
	CHECK(JAR_JediPlayerLock(self) == solo);
	for (int i = 0; i < 128; ++i) {
		const int seed = i * 12345 + 11;
		Rand_Init(seed);
		const int bonus = role > 0 ? Q_irand(0, 2) : role < 0 ? Q_irand(-1, 1) : 0;
		const int roll = Q_flrand(-4.0f, chance + bonus) >= 0.0f;
		const int next = Q_irand(0, 30000);
		for (int held = 0; held <= 1; ++held) {
			usercmd_t cmd = {0};
			cmd.buttons = BUTTON_WALKING;
			client.buttons = held ? BUTTON_ATTACK : 0;
			brain.attackHoldTime = level.time + 1;
			Rand_Init(seed);
			JAR_JediLockAttack(self, &cmd, &skill);
			const int attack = roll && !(solo && held);
			CHECK(cmd.buttons == (BUTTON_WALKING | (attack ? BUTTON_ATTACK : 0)));
			CHECK(brain.attackHoldTime == (solo ? 0 : level.time + 1));
			CHECK(Q_irand(0, 30000) == next);
		}
	}
}

static void lockTaps(void)
{
	for (int seat = 0; seat < 4; ++seat) {
		gentity_t *self = lockPair(seat);
		CHECK(!JAR_CampaignActor(self)); // A spawned replacement can lock too.
		client.NPC_class = CLASS_REBORN;
		brain.rank = RANK_CAPTAIN;
		lockOdds(self, 2, 4.5f, 0, qtrue);
		self->NPC_type = "alora";
		brain.rank = RANK_LT;
		lockOdds(self, 0, 2, -1, qtrue);
		lockOdds(self, 1, 3, -1, qtrue);
		lockOdds(self, 2, 3, -1, qtrue);
		brain.rank = RANK_CAPTAIN;
		self->NPC_type = "alora_dual";
		lockOdds(self, 2, 4, 1, qtrue);
		self->NPC_type = "rosh_dark";
		lockOdds(self, 0, 3.5f, -1, qtrue);
		self->NPC_type = "Yoda";
		lockOdds(self, 0, 3, 1, qtrue);
		self->NPC_type = NULL;
		client.NPC_class = CLASS_SHADOWTROOPER;
		lockOdds(self, 2, 4, 0, qtrue);
		client.NPC_class = CLASS_KYLE;
		lockOdds(self, 1, 4.5f, 1, qtrue);
		self->spawnflags = 1;
		lockOdds(self, 1, 3, 1, qtrue);

		// Original MP rank odds, button behavior and random stream.
		campaign = qfalse;
		lockOdds(self, 1, 4.5f, 0, qfalse);
		campaign = qtrue;
		autonomous = qfalse;
		lockOdds(self, 1, 4.5f, 0, qfalse);
		autonomous = qtrue;
		brain.scriptFlags = SCF_FIRE_WEAPON;
		lockOdds(self, 1, 4.5f, 0, qfalse);
		brain.scriptFlags = 0;
		g_entities[seat].r.svFlags = SVF_BOT;
		CHECK(!JAR_JediPlayerLock(self));
		g_entities[seat].r.svFlags = 0;
		g_entities[seat].client->ps.saberLockEnemy = ENTITYNUM_NONE;
		CHECK(!JAR_JediPlayerLock(self));
	}
	gentity_t *self = lockPair(MAX_CLIENTS + 1);
	g_entities[MAX_CLIENTS + 1].s.eType = ET_NPC;
	client.NPC_class = CLASS_DESANN;
	lockOdds(self, 0, 3, 0, qfalse);
}

static void lockCadence(void)
{
	const int rates[] = {20, 30, 40, 60};
	gentity_t *self = lockPair(1);
	const int start = level.time;
	brain.nextBStateThink = start + FRAMETIME / 2;
	CHECK(!JAR_JediLockHeld(self)); // No press yet.
	client.ps.saberLockHitIncrementTime = start - 1;
	CHECK(!JAR_JediLockHeld(self)); // Last lock.
	client.ps.saberLockHitIncrementTime = start + 1;
	CHECK(!JAR_JediLockHeld(self));
	client.ps.saberLockHitIncrementTime = start;

	// Clear the input as a movement-only frame does. Try each possible
	// millisecond of lateness at the initial decision.
	for (int i = 0; i < ARRAY_LEN(rates); ++i) {
		const int hz = rates[i];
		for (int late = 0; late * hz < 1000; ++late) {
			for (int interval = 50; interval <= 100; interval += 50) {
				brain.nextBStateThink = start - late + interval;
				int choices = 0;
				for (int tick = 1; tick <= hz / 2 && choices < 2; ++tick) {
					level.time = start + tick * 1000 / hz;
					if (brain.nextBStateThink > level.time) continue;
					brain.nextBStateThink += interval;
					CHECK(JAR_JediLockHeld(self) == (interval == 50 && !choices));
					++choices;
				}
				CHECK(choices == 2);
			}
		}
	}
}

int main(void)
{
	throws();
	eligibility();
	recovery();
	wallReach();
	direction();
	party();
	projection();
	lowParry();
	victoryGuard();
	boltGuard();
	idleTaunt();
	tombTaunts();
	shortParry();
	parryCounter();
	butterflyRole();
	matchSpeed();
	attackOffset();
	openingDistance();
	specialRanks();
	evadeSpecial();
	rollDirection();
	rollStabWindow();
	evadeJump();
	bossGrab();
	lockRoles();
	lockTaps();
	lockCadence();
	lockOpening();
	breakPose();
	finishingOdds();
	lostOpening();
	nextLock();
	collateralLock();
	droidLock();
	sideLanding();
	rollSupport();
	return 0;
}
