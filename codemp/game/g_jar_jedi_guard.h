// SPDX-License-Identifier: GPL-2.0-only
// Campaign-specific decisions made by the server's Jedi AI.
#ifndef G_JAR_JEDI_GUARD_H
#define G_JAR_JEDI_GUARD_H

#include "anims.h"
#include "g_jar_campaign_actors.h"
#include "g_jar_campaign_bosses.h"
#include "g_jar_scenes.h"
#include "w_saber.h"
#include "g_jar_jedi_opening.h"

extern qboolean BG_SabersOff(playerState_t *ps);

static inline qboolean JAR_JediCampaignGuard(const gentity_t *self)
{
	return JAR_CampaignActor(self) && JAR_MP_AutonomousNPC(self) &&
		self->health > 0 && self->client->ps.weapon == WP_SABER &&
		!self->client->ps.m_iVehicleNum && self->NPC->controlledTime <= level.time &&
		!self->r.mIsRoffing && self->NPC->jumpState != JS_JUMPING &&
		self->NPC->behaviorState != BS_CINEMATIC && self->NPC->behaviorState != BS_JUMP &&
		!(self->NPC->scriptFlags & (SCF_FORCED_MARCH | SCF_FIRE_WEAPON | SCF_DONT_FIRE)) &&
		!JAR_SceneActive();
}

// The normal MP roll trace checks just the first 64 units. Use the
// direction it chose, then look for support along the crouched path.
// Backward rolls carry farther than forward or lateral rolls in MP.
static inline qboolean JAR_JediRollSupported(gentity_t *self, int anim, const vec3_t first,
	const vec3_t mins, const vec3_t maxs)
{
	if (!JAR_JediCampaignGuard(self) || self->client->ps.groundEntityNum == ENTITYNUM_NONE ||
		trap->ICARUS_IsRunning(self->s.number) ||
		trap->ICARUS_TaskIDPending((sharedEntity_t *)self, TID_MOVE_NAV))
		return qtrue;

	const float *origin = self->client->ps.origin;
	// Round flat travel (270, 206 and 145 units) up to multiples of eight.
	const int reach = anim == BOTH_ROLL_B ? 272 : anim == BOTH_ROLL_F ? 208 : 152;
	const int clip = CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP;
	vec3_t path, end;
	trace_t tr;
	VectorSubtract(first, origin, path);
	VectorMA(origin, reach / 64.0f, path, end);
	trap->Trace(&tr, origin, mins, maxs, end, self->s.number, CONTENTS_SOLID | clip, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || (tr.contents & clip))
		return qfalse;

	// A solid wall limits travel. Check the floor up to it, including
	// gaps before the endpoint. Another fighter cannot bridge a pit.
	VectorSubtract(tr.endpos, origin, path);
	const int samples = (reach + 63) / 64;
	for (int i = 1; i <= samples; ++i) {
		vec3_t top;
		VectorMA(origin, (float)i / samples, path, top);
		VectorCopy(top, end);
		end[2] -= 256;
		trap->Trace(&tr, top, mins, maxs, end, self->s.number, CONTENTS_SOLID, qfalse, 0, 0);
		if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.plane.normal[2] < 0.7f ||
			tr.entityNum < 0 || tr.entityNum > ENTITYNUM_WORLD ||
			(tr.entityNum < ENTITYNUM_WORLD && (g_entities[tr.entityNum].r.svFlags & SVF_GLASS_BRUSH)))
			return qfalse;
	}
	return qtrue;
}

// Both lateral sweeps travel 128 units. Their sign chooses the animation.
// Compare the actual gap from the hull, including on the return sweep.
static inline float JAR_JediWallGap(const trace_t *hit, float sweep, const vec3_t right, qboolean duel)
{
	if (!duel)
		return hit->fraction * sweep;

	if (hit->startsolid || hit->allsolid || hit->fraction >= 1.0f || (hit->contents & CONTENTS_BOTCLIP))
		return fabsf(sweep);
	const float facing = DotProduct(hit->plane.normal, right);
	if ((sweep < 0 ? facing : -facing) <= 0.7f)
		return fabsf(sweep);
	return hit->fraction * fabsf(sweep);
}

static inline qboolean JAR_JediClearSweep(const trace_t *hit, qboolean duel)
{
	return hit->fraction >= 1.0f && (!duel || (!hit->startsolid && !hit->allsolid));
}

// A cartwheel or wall flip writes velocity directly. Checking the jump
// button later cannot stop it. Sweep the hull before committing to the
// launch, using Jedi_CheckJumps' four-second limit and 400-unit drop.
static inline qboolean JAR_JediSideLanding(const gentity_t *self, const vec3_t right, float speed, float lift)
{
	const float gravity = self->client->ps.gravity;
	const float *origin = self->r.currentOrigin;
	// Another party member passing underneath cannot support the landing.
	const int mask = (self->clipmask & ~CONTENTS_BODY) | CONTENTS_BOTCLIP;
	vec3_t last, end;
	VectorCopy(origin, last);
	for (int i = 1; i <= 32; ++i) {
		trace_t hit;
		const float t = i * 0.125f;
		VectorMA(origin, t * speed, right, end);
		end[2] += t * (lift - 0.5f * gravity * t);
		trap->Trace(&hit, last, self->r.mins, self->r.maxs, end, self->s.number, mask, qfalse, 0, 0);
		if (hit.startsolid || hit.allsolid || (hit.contents & CONTENTS_BOTCLIP))
			return qfalse;
		if (hit.fraction < 1.0f) {
			if (hit.plane.normal[2] < 0.7f || origin[2] - hit.endpos[2] > 400)
				return qfalse;
			return hit.entityNum == ENTITYNUM_WORLD || (hit.entityNum >= 0 && hit.entityNum < ENTITYNUM_WORLD &&
				!(g_entities[hit.entityNum].r.svFlags & SVF_GLASS_BRUSH));
		}
		if (origin[2] - end[2] > 400)
			return qfalse;
		VectorCopy(end, last);
	}
	return qfalse;
}

// The defensive butterfly clears upmove and replaces only vertical speed.
// Check the carried horizontal velocity before the animation takes over.
static inline qboolean JAR_JediButterflyAllowed(const gentity_t *self, qboolean duel, float lift)
{
	if (!duel)
		return qtrue;
	if (self->NPC->scriptFlags & SCF_NO_ACROBATICS)
		return qfalse;
	const playerState_t *ps = &self->client->ps;
	const vec3_t travel = {ps->velocity[0], ps->velocity[1], 0};
	if (!travel[0] && !travel[1])
		return qtrue;
	return JAR_JediSideLanding(self, travel, 1.0f, lift);
}

// Both the server contact and its later movement command can meet a
// scripted actor. Never retime a cast, a cinematic or a directed task.
static inline qboolean JAR_JediCanTimeGuard(gentity_t *defender)
{
	const playerState_t *ps = &defender->client->ps;
	if (!JAR_JediCampaignGuard(defender) || ps->pm_type != PM_NORMAL ||
		(defender->r.svFlags & SVF_ICARUS_FREEZE) ||
		(defender->NPC->scriptFlags & SCF_LOCKED_ENEMY) ||
		defender->NPC->tempBehavior != BS_DEFAULT ||
		(defender->NPC->behaviorState != BS_DEFAULT && defender->NPC->behaviorState != BS_FOLLOW_LEADER) ||
		JAR_JediLockedPose(ps) || trap->ICARUS_IsRunning(defender->s.number))
		return qfalse;

	switch (defender->client->NPC_class)
	{
	case CLASS_JEDI: case CLASS_REBORN: case CLASS_SHADOWTROOPER:
	case CLASS_KYLE: case CLASS_LUKE: case CLASS_TAVION: case CLASS_DESANN:
		break;
	default:
		return qfalse;
	}
	static const taskID_t controls[] = { TID_MOVE_NAV, TID_ANGLE_FACE, TID_BSTATE, TID_SHOOT,
		TID_ANIM_LOWER, TID_ANIM_UPPER, TID_ANIM_BOTH };
	for (int i = 0; i < ARRAY_LEN(controls); ++i)
		if (trap->ICARUS_TaskIDPending((sharedEntity_t *)defender, controls[i])) return qfalse;
	return qtrue;
}

// SP plays the Force jump cue at takeoff. A campaign trajectory
// check can still reject the landing or lose the charge before launch.
static inline void JAR_JediJumpPreviewSound(gentity_t *self)
{
	if (!JAR_CampaignActor(self) || !JAR_MP_AutonomousNPC(self))
		WP_ForceJumpSound(self);
}

// A physical clash has already selected a move. PMove must play it
// before another contact can replace its direction and recovery time.
static inline qboolean JAR_JediPendingMove(const gentity_t *self)
{
	return self->client->ps.saberBlocked == BLOCKED_BOUNCE_MOVE && JAR_JediCampaignGuard(self);
}

// Ending the parry against a fallen opponent still starts its cooldown.
// A contact with another blade can be waiting for this frame's PMove.
static inline void JAR_JediVictoryGuard(gentity_t *self)
{
	playerState_t *ps = &self->client->ps;
	if (!TIMER_Done(self, "parryTime"))
	{
		TIMER_Set(self, "parryTime", -1);
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = level.time + 500;
	}
	if (!JAR_JediPendingMove(self))
		ps->saberBlocked = BLOCKED_NONE;
}

// A new grab holsters the saber and replaces the active move. An
// already committed grab continues in Jedi_DuelMove without this roll.
static inline qboolean JAR_JediWantsGrab(gentity_t *self)
{
	return !JAR_JediPendingMove(self) && TIMER_Done(self, "grabEnemyDebounce") && !Q_irand(0, 30);
}

// Speculative parries also yield to the native bounce and broken parry.
static inline qboolean JAR_JediPendingContact(const gentity_t *self)
{
	int block = self->client->ps.saberBlocked;
	return block == BLOCKED_ATK_BOUNCE || block == BLOCKED_PARRY_BROKEN || JAR_JediPendingMove(self);
}

// An ambusher keeps SCF_IGNORE_ALERTS after dropping. Let an actual
// blade or bolt contact continue the fight with the current opponent.
// Keep the order for alerts and target selection.
static inline qboolean JAR_JediFreeToAct(gentity_t *self, qboolean continueFight)
{
	const gNPC_t *info = self->NPC;
	if (info->scriptFlags & SCF_IGNORE_ALERTS)
	{
		if (!continueFight || !(self->spawnflags & JSF_AMBUSH) || self->client->noclip || !self->enemy)
			return qfalse;
		switch (self->client->NPC_class)
		{
		case CLASS_REBORN: case CLASS_SHADOWTROOPER: case CLASS_TAVION: case CLASS_DESANN:
			break;
		default:
			return qfalse;
		}
	}
	if (self->client->playerTeam != NPCTEAM_ENEMY || self->client->enemyTeam != NPCTEAM_PLAYER ||
		self->client->ps.pm_type != PM_NORMAL || (self->client->ps.eFlags2 & EF2_HELD_BY_MONSTER) ||
		self->client->NPC_class == CLASS_SABER_DROID || info->droidCombat ||
		info->behaviorState != BS_DEFAULT || info->tempBehavior != BS_DEFAULT || info->defendEnt ||
		info->confusionTime >= level.time || info->charmedTime > level.time || info->surrenderTime > level.time ||
		!(info->scriptFlags & SCF_LOOK_FOR_ENEMIES) ||
		(info->scriptFlags & SCF_LOCKED_ENEMY) || (self->r.svFlags & SVF_ICARUS_FREEZE) ||
		self->next_roff_time > level.time ||
		self->client->ps.saberLockTime > level.time || JAR_JediLockedPose(&self->client->ps) ||
		trap->ICARUS_IsRunning(self->s.number) ||
		trap->ICARUS_TaskIDPending((sharedEntity_t *)self, TID_MOVE_NAV) ||
		trap->ICARUS_TaskIDPending((sharedEntity_t *)self, TID_ANGLE_FACE))
		return qfalse;
	return qtrue;
}

static inline qboolean JAR_JediFreeToChoose(gentity_t *self)
{
	return JAR_JediFreeToAct(self, qfalse);
}

// A released ambusher still ignores alerts. Once down and fighting
// a player, guard and taunt normally without acquiring another target.
static inline qboolean JAR_JediCanGuardNow(gentity_t *self)
{
	if (!JAR_JediCanTimeGuard(self)) return qfalse;
	if (!(self->NPC->scriptFlags & SCF_IGNORE_ALERTS))
		return JAR_JediFreeToChoose(self);
	const gentity_t *enemy = self->enemy;
	return !(self->client->ps.pm_flags & PMF_JAR_CEILING_DROP) &&
		NPC_PlayerInPlay(enemy) && !(enemy->r.svFlags & SVF_BOT) &&
		enemy->client->ps.pm_type == PM_NORMAL && NPC_ValidEnemyFor(self, enemy) &&
		JAR_JediFreeToAct(self, qtrue);
}

// SP excludes both the idle gesture and the voice-only taunt while
// wielding either tomb weapon. Leave scripted dialogue to the scene.
static inline qboolean JAR_JediSkipIdleTaunt(gentity_t *self)
{
	return JAR_TombRole(self) && JAR_CampaignIsBoss(self) && JAR_JediCanTimeGuard(self);
}

typedef enum {
	JAR_TAUNT_HOLSTER, JAR_TAUNT_DEFER, JAR_TAUNT_LIT
} jarJediTaunt_t;

// MP's hand gesture skips saber movement, including the countdown that
// lets the next bolt interrupt a taunt. Finish the guard first. SP's
// Jedi_CombatIdle also keeps dual and staff blades lit during a taunt.
static inline jarJediTaunt_t JAR_JediIdleTaunt(gentity_t *self)
{
	if (!JAR_JediCanGuardNow(self))
		return JAR_TAUNT_HOLSTER;
	const playerState_t *ps = &self->client->ps;
	if (ps->weaponTime > 0 || ps->saberBlocked != BLOCKED_NONE ||
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] > level.time)
		return JAR_TAUNT_DEFER;
	const int style = ps->fd.saberAnimLevel;
	return style == SS_DUAL || style == SS_STAFF ? JAR_TAUNT_LIT : JAR_TAUNT_HOLSTER;
}

// The regular missile scan can predict a threat before the NPC can move.
// A released ambusher must already be free to guard a live opponent.
static inline qboolean JAR_JediCanTrackMissile(gentity_t *self)
{
	return self->NPC->scriptFlags & SCF_IGNORE_ALERTS ?
		JAR_JediCanGuardNow(self) : JAR_JediFreeToChoose(self);
}

// MP scans missiles before the Jedi think. SP checks after it. Carry a
// fresh direction to movement only while that same actor can still guard.
static inline qboolean JAR_JediBoltReady(gentity_t *self)
{
	playerState_t *ps = &self->client->ps;
	// PMove holds a taunt at one millisecond until the hand is free.
	// The next movement step drops that hold before weapon processing.
	const qboolean torsoFree = !ps->torsoTimer ||
		(ps->torsoAnim == BOTH_GESTURE1 && ps->torsoTimer == 1);
	return ps->saberBlocked >= BLOCKED_UPPER_RIGHT_PROJ && ps->saberBlocked <= BLOCKED_TOP_PROJ &&
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] > level.time && ps->fd.forcePowerLevel[FP_SABER_DEFENSE] > 0 &&
		(ps->saberMove == LS_READY || (ps->saberMove >= LS_PARRY_UP && ps->saberMove <= LS_REFLECT_LL)) &&
		ps->weaponstate == WEAPON_READY && ps->weaponTime <= 0 && torsoFree && !ps->legsTimer &&
		ps->saberEntityNum && !ps->saberInFlight && ps->saberHolstered < 2 && !ps->duelInProgress &&
		ps->saberLockTime <= level.time && ps->forceHandExtend == HANDEXTEND_NONE &&
		!(ps->eFlags2 & EF2_HELD_BY_MONSTER) && !(self->s.eFlags & EF_NODRAW) && !(self->flags & FL_DONT_SHOOT) &&
		!(ps->saberEventFlags & SEF_LOCK_WON) && !ps->fd.forceGripCripple &&
		!(ps->fd.forcePowersActive & ((1 << FP_LIGHTNING) | (1 << FP_DRAIN) | (1 << FP_PUSH) | (1 << FP_GRIP))) &&
		!PM_InKnockDown(ps) && !JAR_CampaignWaiting() && JAR_JediCanGuardNow(self);
}

static inline void JAR_JediNoteBolt(gentity_t *self, evasionType_t response)
{
	if ((response == EVASION_PARRY || response == EVASION_DUCK_PARRY) && JAR_JediBoltReady(self))
	{
		self->NPC->jarBoltFrame = level.framenum;
		self->NPC->jarBoltBlock = self->client->ps.saberBlocked;
	}
}

static inline qboolean JAR_JediPendingBolt(gentity_t *self)
{
	return self->NPC && self->NPC->jarBoltFrame == level.framenum &&
		self->NPC->jarBoltBlock == self->client->ps.saberBlocked && JAR_JediBoltReady(self);
}

#define JAR_JEDI_AMBUSH_RADIUS 384

// The first periodic search can run a single think after the drop starts.
// A distant bystander should not take the place of the player who spotted
// the Jedi. Leave close threats, attacks and loss of sight to normal AI.
static inline qboolean JAR_JediKeepDropTarget(gentity_t *self, const gentity_t *choice)
{
	gentity_t *current = self->enemy;
	if (!(self->client->ps.pm_flags & PMF_JAR_CEILING_DROP) || choice == current ||
		!NPC_PlayerInPlay(choice) || !NPC_PlayerInPlay(current) ||
		((choice->r.svFlags | current->r.svFlags) & SVF_BOT) ||
		(choice->client->ps.eFlags & (EF_FIRING | EF_ALT_FIRING)) || choice->client->ps.saberInFlight ||
		(choice->client->ps.fd.forcePowersActive & ((1 << FP_GRIP) | (1 << FP_DRAIN) | (1 << FP_LIGHTNING))) ||
		DistanceHorizontalSquared(self->r.currentOrigin, choice->r.currentOrigin) <=
			JAR_JEDI_AMBUSH_RADIUS * JAR_JEDI_AMBUSH_RADIUS)
		return qfalse;
	return JAR_JediCampaignGuard(self) && JAR_JediFreeToAct(self, qtrue) &&
		current->client->ps.pm_type == PM_NORMAL && !(current->client->ps.pm_flags & PMF_FOLLOW) &&
		!(current->s.eFlags & EF_NODRAW) && !(current->flags & FL_DONT_SHOOT) && current->client->hiddenDist <= 0 &&
		NPC_ValidEnemyFor(self, current) && NPC_Noticeable(current) &&
		trap->InPVS(self->r.currentOrigin, current->r.currentOrigin) && G_ClearLOS4(self, current);
}

// Reassess at the usual Jedi think interval. SP's NPC_PickEnemy skips
// lastEnemy to avoid switching back and forth. In co-op that can be
// the only player still in sight after the current opponent goes down.
static inline gentity_t *JAR_JediRecheckOpponent(void)
{
	gentity_t *self = NPCS.NPC, *current = self->enemy;
	const gNPC_t *info = NPCS.NPCInfo;
	const qboolean search = info->confusionTime < level.time;
	self->enemy = NULL;
	gentity_t *choice = NPC_CheckEnemy(search, qfalse, qfalse);
	self->enemy = current;
	if (choice && JAR_JediKeepDropTarget(self, choice)) return current;
	if (choice || !search || !JAR_JediCampaignGuard(self)) return choice;

	// Require two distinct human opponents. The current one may already
	// have left, so the number of connected players alone is insufficient.
	gentity_t *previous = self->lastEnemy;
	if (!current || !previous || current == previous || current->s.number < 0 ||
		current->s.number >= level.maxclients || current != &g_entities[current->s.number] ||
		!current->client || current->NPC ||
		((current->r.svFlags | previous->r.svFlags) & SVF_BOT) ||
		!NPC_PlayerInPlay(previous) || previous != &g_entities[previous->s.number] ||
		previous->client->ps.pm_type != PM_NORMAL ||
		(previous->client->ps.pm_flags & PMF_FOLLOW) || (previous->s.eFlags & EF_NODRAW) ||
		(previous->flags & FL_DONT_SHOOT) || previous->client->hiddenDist > 0)
		return NULL;

	// Match the default saber user's native closest-visible-enemy checks.
	if (!JAR_JediFreeToChoose(self) || !NPC_ValidEnemyFor(self, previous) || !NPC_Noticeable(previous) ||
		!trap->InPVS(previous->r.currentOrigin, self->r.currentOrigin) ||
		NPC_CheckVisibility(previous, CHECK_360 | CHECK_VISRANGE | CHECK_FOV) < VIS_FOV)
		return NULL;
	return previous;
}

static inline qboolean JAR_JediFiring(const playerState_t *ps)
{
	return ps->weaponTime > 0 && ps->weaponstate == WEAPON_FIRING;
}

// Preserve scripted duels, thrown sabers, gunfire and Force attacks.
// A held saber takes priority only if its swing will reach the defender.
static inline qboolean JAR_JediCanGuardOthers(const gentity_t *self)
{
	if (level.numPlayingClients < 2 || !JAR_JediCampaignGuard(self) ||
		(self->NPC->scriptFlags & SCF_LOCKED_ENEMY) || self->NPC->charmedTime > level.time ||
		!NPC_PlayerInPlay(self->enemy) || (self->enemy->r.svFlags & SVF_BOT) ||
		!NPC_ValidEnemyFor(self, self->enemy))
		return qfalse;
	const playerState_t *ps = &self->client->ps;
	const playerState_t *foe = &self->enemy->client->ps;
	// MP leaves saberInFlight set after a disarm. A dropped hilt has no
	// blade and cannot hit this Jedi. On recall, DownedSaberThink restores
	// the slot before the saber can deal damage or draw a guard again.
	const qboolean loose = !foe->saberEntityNum && self->enemy->client->saberKnockedTime > 0;
	return !ps->saberInFlight && ps->saberHolstered < 2 && ps->saberBlocked == BLOCKED_NONE &&
		ps->forceHandExtend == HANDEXTEND_NONE && ps->saberLockTime <= level.time &&
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] <= level.time &&
		!JAR_JediPressingWin(self) &&
		(!foe->saberInFlight || loose) && foe->saberLockTime <= level.time &&
		(foe->weapon == WP_SABER || !JAR_JediFiring(foe)) &&
		!(foe->fd.forcePowersActive & ((1 << FP_LIGHTNING) | (1 << FP_GRIP) | (1 << FP_DRAIN)));
}

static inline qboolean JAR_JediOtherSwing(const gentity_t *self, const gentity_t *other)
{
	if (other == self->enemy || !NPC_PlayerInPlay(other) || (other->r.svFlags & SVF_BOT) ||
		!NPC_ValidEnemyFor(self, other))
		return qfalse;
	const playerState_t *foe = &other->client->ps;
	if (foe->weapon != WP_SABER || !JAR_JediFiring(foe) || foe->saberLockTime > level.time)
		return qfalse;

	// Losing the right hilt still permits a dual wielder to cut with
	// the left. Admit only ordinary swings while the primary is down.
	// Jedi_FindSaberSwing skips that hilt and checks the other blade.
	if (foe->saberInFlight && (foe->saberEntityNum || other->client->saberKnockedTime <= 0 ||
		foe->fd.saberAnimLevel != SS_DUAL || foe->saberHolstered ||
		(foe->brokenLimbs & (1 << BROKENLIMB_LARM)) || !other->client->saber[1].model[0] ||
		foe->saberMove < LS_A_TL2BR || foe->saberMove > LS_A_T2B))
		return qfalse;

	// Within reach and inside a 120 degree field of view. A player
	// flanking the duelist from behind can still surprise them.
	vec3_t delta, forward;
	VectorSubtract(other->r.currentOrigin, self->r.currentOrigin, delta);
	if (VectorNormalize(delta) > 128.0f) return qfalse;
	AngleVectors(self->client->ps.viewangles, forward, NULL, NULL);
	return DotProduct(delta, forward) >= 0.5f;
}

// Preserve the conventional MP and projectile choices. For horizontal
// campaign cuts, use the side of impact first, then the direction from
// which the blade crossed the centre of the guard.
static inline int JAR_JediHighGuard(float side, float height, const vec3_t dir, const vec3_t right,
	qboolean melee, qboolean campaign)
{
	const qboolean sweep = melee && fabsf(dir[2]) < 0.25f;
	if (sweep && !campaign) return BLOCKED_UPPER_RIGHT;
	const float threshold = sweep || height < 5 ? 3.0f : 12.0f;
	if (side > threshold) return BLOCKED_UPPER_RIGHT;
	if (side < -threshold) return BLOCKED_UPPER_LEFT;
	if (sweep) {
		const float from = -DotProduct(dir, right);
		if (from > 0.25f) return BLOCKED_UPPER_RIGHT;
		if (from < -0.25f) return BLOCKED_UPPER_LEFT;
	}
	return BLOCKED_TOP;
}

// An animated hand or blade can already project through a wall.
// For both an anticipated guard and a real hit, check the route from
// inside each stance to the contact. A strike can still hit the wall.
static inline qboolean JAR_SaberBarrier(const gentity_t *actor, const trace_t *hit)
{
	const playerState_t *ps = &actor->client->ps;
	vec3_t start;
	VectorCopy(ps->origin, start);
	start[2] += fmaxf(0, fminf(ps->viewheight, hit->endpos[2] - start[2]));
	trace_t path;
	trap->Trace(&path, start, NULL, NULL, hit->endpos, actor->s.number,
		MASK_SOLID | CONTENTS_SHOTCLIP, qfalse, JAR_TRACE_SABER_BARRIERS, 0);
	// A first impact on a shield or a breakable still damages that surface.
	return path.entityNum != hit->entityNum && (path.fraction < 1 || path.startsolid || path.allsolid);
}

typedef struct {
	const gentity_t *attacker;
	vec3_t hit, dir;
	float leadMs, gap;
} jarJediImpact_t;

// Each blade bolt is updated once per server frame. Predict the same
// point along the blade in both samples. A rotating tip can be dangerous
// even when its hilt is stationary, and vice versa.
static inline qboolean JAR_JediBladeImpact(const gentity_t *defender, const gentity_t *attacker,
	int saber, const bladeInfo_t *blade,
	const vec3_t edge, const vec3_t axis, float gap, jarJediImpact_t *best)
{
	if (level.previousTime <= 0 || level.time <= level.previousTime ||
		blade->storageTime < level.previousTime || blade->storageTime > level.time ||
		VectorLengthSquared(blade->muzzleDirOld) < 0.5f ||
		DistanceSquared(blade->muzzlePoint, blade->muzzlePointOld) > 128 * 128)
		return qfalse;
	const int frame = level.time - level.previousTime;
	if (frame > 100) return qfalse;

	vec3_t previous, dir, toSelf, end;
	const float along = fminf(blade->lengthMax, Distance(edge, blade->muzzlePoint));
	VectorMA(blade->muzzlePointOld, along, blade->muzzleDirOld, previous);
	VectorSubtract(edge, previous, dir);
	const float speed = VectorNormalize(dir) / frame;
	VectorSubtract(axis, edge, toSelf);
	if (speed < 0.01f || DotProduct(dir, toSelf) < 0.2f * gap)
		return qfalse;

	// Limit linear extrapolation to a short part of the swing and stop
	// at intervening geometry or bodies. Only the defender is a hit.
	const float reach = fminf(150.0f * speed, gap + 4.0f);
	const vec3_t mins = {-4,-4,-4}, maxs = {4,4,4};
	trace_t tr;
	VectorMA(edge, reach, dir, end);
	const qboolean held = saber || !attacker->client->ps.saberInFlight;
	const int mask = held ? MASK_SHOT | CONTENTS_SHOTCLIP : MASK_SHOT;
	trap->Trace(&tr, edge, mins, maxs, end, attacker->s.number, mask, qfalse, 0, 0);
	const qboolean touching = tr.startsolid || tr.allsolid;
	if (touching) {
		// The four-unit box can straddle two fighters. A blade inside
		// either body takes precedence over the prediction margin.
		trace_t tip;
		trap->Trace(&tip, edge, NULL, NULL, edge, attacker->s.number, mask, qfalse, 0, 0);
		if (tip.startsolid || tip.allsolid)
			tr = tip;
		else if ((!tr.allsolid && tr.fraction < 1.0f) ||
			(tr.entityNum >= 0 && tr.entityNum < level.maxclients)) {
			// In the gap, test this defender alone. A merged sweep can
			// carry startsolid from a player and a later hit on the Jedi.
			vec3_t lo, hi;
			VectorAdd(edge, mins, lo);
			VectorAdd(edge, maxs, hi);
			if (!defender->r.linked || !(defender->r.contents & mask) ||
				!trap->EntityContact(lo, hi, (const sharedEntity_t *)defender, qfalse))
				return qfalse;
			tr.entityNum = defender->s.number;
		}
	}
	if (tr.entityNum != defender->s.number || (!touching && tr.fraction >= 1.0f))
		return qfalse;

	// Compare incoming blades across hilts and players. Break ties by
	// distance, then keep the first equally urgent contact.
	const float lead = touching ? 0 : tr.fraction * reach / speed;
	if (best->attacker && (lead > best->leadMs || (lead == best->leadMs && gap >= best->gap)))
		return qfalse;
	if (touching) VectorCopy(edge, tr.endpos);
	if (held && (JAR_SaberBarrier(attacker, &tr) || JAR_SaberBarrier(defender, &tr)))
		return qfalse;
	VectorCopy(dir, best->dir);
	VectorCopy(tr.endpos, best->hit);
	best->leadMs = lead;
	best->gap = gap;
	best->attacker = attacker;
	return qtrue;
}

// Keep facing the current opponent in a close race. Only spend this
// guard on a different swing if it can land within the next blade sample
// and the original cut will still be more than a sample behind it.
static inline qboolean JAR_JediEarlierGuard(float primary, float other)
{
	const int frame = level.time - level.previousTime;
	return other <= frame && other + frame < primary;
}

// The single-hilt Alora is a Reborn lieutenant in the solo NPC file.
// Only the dual definition uses CLASS_ALORA, mapped to Reborn in MP.
static inline qboolean JAR_JediFastGuard(const gentity_t *self)
{
	return self->client->NPC_class == CLASS_TAVION || self->client->NPC_class == CLASS_SHADOWTROOPER ||
		(self->NPC_type && !Q_stricmp(self->NPC_type, "alora_dual"));
}

static inline qboolean JAR_JediFreeToFightPlayer(gentity_t *self)
{
	const playerState_t *ps = &self->client->ps;
	const gentity_t *enemy = self->enemy;
	if (ps->saberBlocked != BLOCKED_NONE || !JAR_JediCanTimeGuard(self) ||
		self->client->playerTeam != NPCTEAM_ENEMY || self->NPC->charmedTime > level.time ||
		!ps->saberEntityNum || ps->saberInFlight || ps->saberHolstered || ps->forceHandExtend != HANDEXTEND_NONE ||
		ps->weaponstate == WEAPON_RAISING || ps->weaponstate == WEAPON_DROPPING ||
		JAR_JediCommittedPose(&self->client->ps) || ps->saberLockTime > level.time || ps->duelInProgress ||
		!NPC_PlayerInPlay(enemy) || (enemy->r.svFlags & SVF_BOT) || (enemy->flags & FL_DONT_SHOOT) ||
		(enemy->s.eFlags & EF_NODRAW) || !NPC_ValidEnemyFor(self, enemy))
		return qfalse;
	const playerState_t *foe = &enemy->client->ps;
	return foe->pm_type == PM_NORMAL && !foe->duelInProgress && foe->saberLockTime <= level.time;
}

// Keep Tavion's native roll. In a free campaign duel SP also gives this
// low-cut escape to shadowtroopers and the paired-hilt Alora. Filter the
// extra roles before drawing any random numbers for them.
static inline qboolean JAR_JediButterflyRole(gentity_t *self, qboolean duel)
{
	if (self->client->NPC_class == CLASS_TAVION)
		return qtrue;
	const playerState_t *ps = &self->client->ps;
	return duel && JAR_JediFastGuard(self) && !(self->NPC->scriptFlags & SCF_NO_ACROBATICS) &&
		ps->fd.forceRageRecoveryTime < level.time && !(ps->fd.forcePowersActive & (1 << FP_RAGE)) &&
		JAR_JediFreeToFightPlayer(self) && JAR_JediFreeToAct(self, qtrue) && !JAR_CampaignWaiting();
}

// NPC_SetAnim can decline a requested move. Only a butterfly that took
// both channels owns the response and its animation-based guard delay.
static inline qboolean JAR_JediButterflyStarted(const playerState_t *ps, evasionType_t jump, qboolean duel)
{
	return duel && jump == EVASION_CARTWHEEL && ps->torsoTimer > 0 && ps->legsTimer > 0 &&
		ps->legsAnim == ps->torsoAnim &&
		(ps->legsAnim == BOTH_BUTTERFLY_LEFT || ps->legsAnim == BOTH_BUTTERFLY_RIGHT);
}

static inline qboolean JAR_JediMatchSpeed(gentity_t *self, qboolean native)
{
	const gentity_t *enemy = self->enemy;
	const playerState_t *ps = &self->client->ps;
	const int speed = 1 << FP_SPEED;
	if (!enemy || enemy->s.number < 0 || enemy->s.number >= MAX_CLIENTS || !enemy->client ||
		!(enemy->client->ps.fd.forcePowersActive & speed) || (ps->fd.forcePowersActive & speed))
		return qfalse;
	if (native) return qtrue;

	// SP gives shadowtroopers and dual Alora the same opportunity as
	// Tavion, even on easy. Only answer the fighter we already face.
	return JAR_JediFastGuard(self) && (ps->fd.forcePowersKnown & speed) &&
		ps->fd.forcePowerLevel[FP_SPEED] > 0 && JAR_JediFreeToFightPlayer(self) &&
		JAR_JediFreeToAct(self, qtrue) && !JAR_CampaignWaiting();
}

static inline float JAR_JediAttackOffset(gentity_t *self)
{
	// Both original games subtract angles from a world position here.
	// In a free campaign duel measure from the Jedi, wherever the
	// encounter takes place. Keep the old choice for scripted actors.
	const qboolean duel = JAR_JediFreeToFightPlayer(self) &&
		JAR_JediFreeToAct(self, qtrue) && !JAR_CampaignWaiting();
	const float *from = duel ? self->r.currentOrigin : self->r.currentAngles;
	vec3_t right, toEnemy;
	AngleVectors(self->r.currentAngles, NULL, right, NULL);
	VectorSubtract(self->enemy->r.currentOrigin, from, toEnemy);
	return DotProduct(right, toEnemy);
}

// SP Jedi_AttackDecide lets the shadowtroopers and dual Alora attack
// straight out of a parry or knockaway. In a party the blade we just
// turned aside can belong to someone other than our current target.
static inline qboolean JAR_JediQuickCounter(gentity_t *self, int enemyDistance)
{
	const int kind = self->client->NPC_class;
	return enemyDistance < 64 && (kind == CLASS_SHADOWTROOPER || kind == CLASS_REBORN) &&
		JAR_JediFastGuard(self) && JAR_JediFreeToFightPlayer(self);
}

// Use the last steering frame of a short parry for a scheduled
// counter. NPC_Think still advances the original decision deadline.
static inline qboolean JAR_JediParryExpires(gentity_t *self)
{
	const playerState_t *ps = &self->client->ps;
	const int frame = level.time - level.previousTime;
	if (ps->saberMove < LS_PARRY_UP || ps->saberMove > LS_PARRY_LL ||
		ps->weaponTime <= 0 || ps->weaponTime > frame || self->NPC->nextBStateThink <= level.time)
		return qfalse;

	// A Reborn fencer can roll a 50 ms recovery on a 100 ms decision
	// interval. Even the first steering frame may be its last chance
	// when movement is subdivided. Leave longer scripted delays alone.
	const int until = self->NPC->nextBStateThink - level.time;
	if (JAR_JediFastGuard(self)) {
		if (until > frame)
			return qfalse;
	} else if (self->client->NPC_class != CLASS_REBORN || self->NPC->rank != RANK_LT_JG ||
		until > FRAMETIME - frame)
		return qfalse;

	return JAR_JediFreeToFightPlayer(self) && JAR_JediFreeToAct(self, qtrue) && !JAR_CampaignWaiting();
}

// PM_DropTimers first shortens the jump. PM_Weapon then raises the
// weapon delay to the remaining leg time before the saber spends the
// same step. An earlier attack would run the attack behavior without
// starting a swing. Bring the next decision forward if otherwise only
// a steering frame would see the parry become available.
static inline qboolean JAR_JediWaitForCounter(gentity_t *self)
{
	const playerState_t *ps = &self->client->ps;
	const int frame = level.time - level.previousTime;
	if (frame <= 0 || ps->legsTimer <= frame || !BG_InSpecialJump(ps->legsAnim) ||
		!JAR_JediFreeToFightPlayer(self))
		return qfalse;

	// Pmove may split this frame. Each step can start a swing with
	// up to one step of leg time left at its end. The latest opening
	// comes from the last full step or the shorter final step.
	const int step = (pmove_fixed.integer || self->client->pers.pmoveFixed) ? pmove_msec.integer : 66;
	int window = frame * 2;
	if (step > 0 && step < frame) {
		const int tail = frame % step;
		window = frame + (tail > step - tail ? tail : step - tail);
	}
	const int wait = ps->legsTimer - window;
	if (wait <= 0)
		return qfalse;
	if (wait < self->NPC->nextBStateThink - level.time)
		self->NPC->nextBStateThink = level.time + wait;
	return qtrue;
}

// SP Jedi_SetEnemyInfo excludes a predicted gap over 32 and under 64.
// Only adjust an ordinary opening at rest. Preserve approaches, combos,
// counters and the higher ranks' chance to turn an attack into a kata.
static inline qboolean JAR_JediOpeningStep(gentity_t *self, const usercmd_t *cmd, int gap)
{
	const playerState_t *ps = &self->client->ps;
	const gNPC_t *info = self->NPC;
	if (gap <= 32 || gap >= 64 || self->client->NPC_class != CLASS_REBORN ||
		!info || info->rank >= RANK_LT || ps->saberMove != LS_READY || ps->weaponTime ||
		cmd->forwardmove || cmd->rightmove || cmd->upmove || VectorLengthSquared(ps->velocity) ||
		ps->groundEntityNum == ENTITYNUM_NONE || ps->fd.forceJumpCharge || (ps->saberEventFlags & SEF_LOCK_WON))
		return qfalse;

	// At aggression 4 or 5 Jedi_CombatDistance holds position. Keep every
	// other range decision, including a retreat or an active Force attack.
	const int orders = SCF_CROUCHED | SCF_LEAN_LEFT | SCF_LEAN_RIGHT | SCF_ALT_FIRE | SCF_IGNORE_ALERTS;
	const int attacks = BUTTON_ATTACK | BUTTON_ALT_ATTACK | BUTTON_FORCEGRIP | BUTTON_FORCE_DRAIN | BUTTON_FORCE_LIGHTNING;
	if (info->stats.aggression < 4 || info->stats.aggression > 5 || info->stats.runSpeed <= 0 ||
		info->behaviorState != BS_DEFAULT || (info->aiFlags & NPCAI_BLOCKED) ||
		(info->goalEntity && info->goalEntity != self->enemy) || !(info->scriptFlags & SCF_CHASE_ENEMIES) ||
		(info->scriptFlags & orders) || self->behaviorSet[BSET_ATTACK] || self->painDebounceTime > level.time ||
		info->shotTime > level.time || info->attackHoldTime > level.time || (cmd->buttons & attacks) ||
		(ps->fd.forcePowersActive & ((1<<FP_DRAIN) | (1<<FP_GRIP) | (1<<FP_HEAL) | (1<<FP_LIGHTNING))) ||
		!JAR_JediFreeToFightPlayer(self))
		return qfalse;

	const gentity_t *enemy = self->enemy;
	const playerState_t *foe = &enemy->client->ps;
	const saberInfo_t *saber = &self->client->saber[0];
	// A dual or staff user can keep the primary blade lit.
	if (foe->weapon != WP_SABER || !foe->saberEntityNum || BG_SabersOff(&enemy->client->ps) || foe->saberInFlight ||
		foe->groundEntityNum == ENTITYNUM_NONE || foe->m_iVehicleNum || foe->forceHandExtend != HANDEXTEND_NONE ||
		JAR_JediCommittedPose(&enemy->client->ps) || saber->numBlades != 1 || self->client->saber[1].model[0])
		return qfalse;

	// MP predicts 300 ms ahead. A retreating player might still be in
	// reach right now. Use at least the solo fighter's 16-unit radius.
	vec3_t delta;
	VectorSubtract(enemy->r.currentOrigin, self->r.currentOrigin, delta);
	const float reach = saber->blade[0].lengthMax + fmaxf(16, self->r.maxs[0]) * 1.5f + 16 + 32;
	if (VectorLengthSquared(delta) <= reach * reach || DotProduct(delta, foe->velocity) < 0)
		return qfalse;

	// Movement timers have already run. Do not override a reserved pause.
	static const char *const timers[] = { "movenone", "movecenter", "strafeLeft", "strafeRight", "duck" };
	for (int i = 0; i < ARRAY_LEN(timers); ++i)
		if (!TIMER_Done(self, timers[i])) return qfalse;

	// Another member of the party may be in position to meet this cut.
	for (int i = 0; i < level.maxclients; ++i) {
		const gentity_t *other = &g_entities[i];
		if (other != enemy && NPC_PlayerInPlay(other) &&
			DistanceSquared(other->r.currentOrigin, self->r.currentOrigin) <= 160 * 160)
			return qfalse;
	}
	return qtrue;
}

static inline qboolean JAR_JediCanSwitchToFast(const gentity_t *self)
{
	const saberInfo_t *saber = &self->client->saber[0];
	return saber->model[0] && saber->numBlades == 1 && !self->client->saber[1].model[0] &&
		!(saber->saberFlags & SFL_TWO_HANDED) && !(saber->stylesForbidden & (1 << SS_FAST));
}

// Timers can be expired or held indefinitely. The slowest ordinary guard
// takes 1600 ms (a civilian jump parry on easy). Leave room for a longer
// dodge animation without passing a sentinel or huge range to Q_irand.
static inline int JAR_JediGuardDuration(int64_t milliseconds)
{
	return milliseconds <= 0 ? 0 : milliseconds > 2000 ? 2000 : (int)milliseconds;
}

// Follow the active path in SP Jedi_ReCalcParryTime. Even on hard, moving
// the body to evade a low cut takes longer than moving the guard alone.
static inline int JAR_JediGuardTime(const gentity_t *self, evasionType_t evasion, int skill)
{
	if (evasion == EVASION_DODGE || evasion == EVASION_CARTWHEEL)
		return JAR_JediGuardDuration(self->client->ps.torsoTimer);
	if (self->client->ps.saberInFlight)
		return 50 * Q_irand(1, 3);

	int delay = skill <= 0 ? 400 : skill == 1 ? 200 : 100;
	const int rank = self->NPC->rank;
	if (JAR_JediFastGuard(self))
		delay /= 2;
	else if (rank >= RANK_LT_JG) {
		if (!Q_irand(0, 2))
			delay /= 2;
	} else if (rank == RANK_CIVILIAN)
		delay *= Q_irand(1, 3);
	else if (rank != RANK_CREWMAN || evasion == EVASION_PARRY ||
		evasion == EVASION_DUCK_PARRY || evasion == EVASION_JUMP_PARRY)
		delay *= Q_irand(1, 2);

	switch (evasion) {
	case EVASION_DUCK:
	case EVASION_DUCK_PARRY: return delay + 250;
	case EVASION_JUMP:
	case EVASION_JUMP_PARRY: return delay + 400;
	case EVASION_FJUMP: return delay + 300;
	case EVASION_OTHER: return delay + 50;
	default: return delay;
	}
}

#endif
