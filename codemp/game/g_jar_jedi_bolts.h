// SPDX-License-Identifier: GPL-2.0-only
// Server-side bolt anticipation, shooter recognition and saber defense.
#pragma once

#include "b_local.h"
#include "g_jar_jedi_guard.h"

typedef struct {
	gentity_t *shot;
	float arrival, distance;
	qboolean checked, eligible;
} jarJediBolt_t;

void DownedSaberThink(gentity_t *saberent);
void DeadSaberThink(gentity_t *saberent);
void saberBackToOwner(gentity_t *saberent);

// SP checks that the incoming saber has a live blade. MP simulates a
// disarmed hilt and a discarded one as bouncing missiles. Neither can
// hit the defender, even when traveling towards them. Live throws and
// recalls have their own checks below.
static inline qboolean JAR_JediLooseHilt(const gentity_t *self, const gentity_t *shot)
{
	return shot->s.eType == ET_MISSILE && shot->s.weapon == WP_SABER &&
		// Expired debris stays linked until its next think frees it.
		(shot->think == DownedSaberThink || shot->think == DeadSaberThink || shot->think == G_FreeEntity) &&
		JAR_CampaignActor(self) && JAR_MP_AutonomousNPC(self);
}

// A return is clear if neither the current heading nor the two
// fighters can close the gap along this axis before the pass.
static inline qboolean JAR_JediReturnClear(const gentity_t *self, const playerState_t *owner,
	const gentity_t *hilt, vec3_t axis, float reach, float seconds)
{
	const float gap = VectorNormalize(axis);
	if (gap <= reach) return qfalse;
	const float drift = fmaxf(0.0f, -DotProduct(hilt->s.pos.trDelta, axis)) +
		fmaxf(0.0f, -DotProduct(owner->velocity, axis)) +
		fmaxf(0.0f, DotProduct(self->client->ps.velocity, axis));
	return gap > reach + drift * seconds;
}

// Called for a verified in-flight saber in its owner's current slot.
// Keep the missile defense separate from the outbound-only evasion roll.
// A nonspinning player recall still has both radius and blade damage.
static inline qboolean JAR_JediReturnMisses(gentity_t *self, const gentity_t *owner,
	const gentity_t *hilt, float sliceRadius)
{
	if (!self->NPC || hilt->think != saberBackToOwner || hilt->s.eType != ET_GENERAL ||
		hilt->s.weapon != WP_SABER || hilt->parent != owner || hilt->r.ownerNum != owner->s.number ||
		owner->s.number < 0 || owner->s.number >= level.maxclients || owner->s.eType != ET_PLAYER ||
		owner->NPC || (owner->r.svFlags & SVF_BOT) || owner->client->ps.m_iVehicleNum ||
		!JAR_JediCampaignGuard(self) || !JAR_JediCanTrackMissile(self) || JAR_MP_ActorControlled(owner))
		return qfalse;

	const playerState_t *ps = &owner->client->ps;
	if (owner->health < 1 || !ps->fd.forcePowerLevel[FP_SABER_OFFENSE] ||
		owner->client->sess.sessionTeam == TEAM_SPECTATOR)
		return qtrue; // saberBackToOwner retires it before the damage check.

	const saberInfo_t *saber = &owner->client->saber[0];
	if (hilt->s.pos.trType != TR_LINEAR || saber->numBlades <= 0 || saber->numBlades > MAX_BLADES)
		return qfalse;

	// Bound every drawn blade through a full spin, even on a multi-blade
	// custom hilt. Allow for the grip and trace box beyond the blade.
	const float body = RadiusFromBounds(self->r.mins, self->r.maxs);
	float reach = sliceRadius;
	for (int i = 0; i < saber->numBlades && ps->saberHolstered < 2; ++i) {
		if (i && ps->saberHolstered && !owner->client->saber[1].model[0]) break;
		const bladeInfo_t *blade = &saber->blade[i];
		const float length = blade->lengthMax + blade->radius + 16.0f;
		// A custom model may place its emitter far from the hilt origin.
		if (blade->storageTime > 0 && (unsigned)level.time - (unsigned)blade->storageTime <= 100 &&
			DistanceSquared(blade->muzzlePoint, self->r.currentOrigin) <= (length + body) * (length + body))
			return qfalse;
		reach = fmaxf(reach, length);
	}
	reach += body;

	vec3_t offset, hand, nearest;
	VectorSubtract(hilt->r.currentOrigin, self->r.currentOrigin, offset);
	const float distance = VectorLength(offset);
	if (distance <= reach) return qfalse;
	VectorSubtract(hilt->pos1, hilt->r.currentOrigin, hand);
	const float lengthSquared = VectorLengthSquared(hand);
	if (lengthSquared <= 32 * 32) return qtrue; // Already in catch range.

	// Test the closest point on the segment first. MP returns at
	// 500 units/s or more.
	const float seconds = (distance + reach) / 500.0f;
	const float t = fmaxf(0.0f, -DotProduct(offset, hand) / lengthSquared);
	VectorMA(offset, fminf(1.0f, t), hand, nearest);
	if (JAR_JediReturnClear(self, ps, hilt, nearest, reach, seconds)) return qtrue;
	if (t <= 1.0f) return qfalse;

	// Beyond the hand, speed along the return can look like drift
	// toward the Jedi. Check the perpendicular gap to the entire line
	// as well. A moving hand or an old heading can still close it.
	VectorMA(offset, t, hand, nearest);
	return JAR_JediReturnClear(self, ps, hilt, nearest, reach, seconds);
}

// A retreat or rising jump lowers effective defense. Do not promote a
// campaign novice from absorption to an aimed return when it reaches zero.
// Preserve the longer cooldown and MP's physical blade rule at native rank 0.
static inline qboolean JAR_JediAbsorbBolt(const gentity_t *self, int effective)
{
	return effective == FORCE_LEVEL_1 || (effective == FORCE_LEVEL_0 &&
		self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE] == FORCE_LEVEL_1 &&
		self->health > 0 && self->client->ps.weapon == WP_SABER &&
		JAR_CampaignActor(self) && JAR_MP_AutonomousNPC(self));
}

// Only ordinary direct party shots participate in campaign bolt decisions.
static inline qboolean JAR_JediPartyBolt(const gentity_t *self, const gentity_t *shot)
{
	if (!self->NPC || shot->s.eType != ET_MISSILE || shot->s.pos.trType != TR_LINEAR ||
		shot->r.ownerNum < 0 || shot->r.ownerNum >= level.maxclients || shot->jarShooterSource || shot->target_ent ||
		shot->splashDamage || shot->passThroughNum)
		return qfalse;
	switch (shot->s.weapon) {
	case WP_BLASTER:
	case WP_BRYAR_PISTOL:
	case WP_BOWCASTER:
	case WP_REPEATER:
	case WP_FLECHETTE:
	case WP_DEMP2:
		break;
	default:
		return qfalse;
	}
	const gentity_t *owner = &g_entities[shot->r.ownerNum];
	return owner->client && !owner->NPC && !(owner->r.svFlags & SVF_BOT) && !owner->client->ps.m_iVehicleNum;
}

// Return true when this is a party bolt and the normal distance-only
// candidate scan should skip it, including a near miss or an ion bolt.
static inline qboolean JAR_JediTrackBolt(gentity_t *self, gentity_t *shot,
	float distance, float radius, jarJediBolt_t *best)
{
	if (!JAR_JediPartyBolt(self, shot)) return qfalse;
	if (!best->checked) {
		best->checked = qtrue;
		best->eligible = JAR_JediCampaignGuard(self) && JAR_JediCanTrackMissile(self);
	}
	if (!best->eligible) return qfalse;
	if (shot->s.weapon == WP_DEMP2 || !(shot->clipmask & CONTENTS_LIGHTSABER))
		return qtrue;

	// Use the emitted projectile's hull, mask and flight path. A clear
	// line to the Jedi's head says nothing about where a stray shot goes.
	const float speed = VectorLength(shot->s.pos.trDelta);
	if (speed <= 0) return qtrue;
	vec3_t end, travel;
	trace_t tr;
	VectorMA(shot->r.currentOrigin, radius / speed, shot->s.pos.trDelta, end);
	trap->Trace(&tr, shot->r.currentOrigin, shot->r.mins, shot->r.maxs, end,
		shot->r.ownerNum, shot->clipmask, qfalse, 0, 0);
	const int saber = self->client->ps.saberEntityNum;
	if (tr.fraction >= 1 || (tr.entityNum != self->s.number &&
		(saber <= 0 || saber >= ENTITYNUM_WORLD || tr.entityNum != saber)))
		return qtrue;

	// Some missiles have already run this frame. Compare projected hits
	// from their trajectory timestamps, independent of entity-list order.
	VectorSubtract(tr.endpos, shot->s.pos.trBase, travel);
	const float arrival = shot->s.pos.trTime - level.time +
		1000.0f * DotProduct(travel, shot->s.pos.trDelta) / (speed * speed);
	if (!best->shot || arrival < best->arrival ||
		(arrival == best->arrival && shot->s.number < best->shot->s.number)) {
		best->shot = shot;
		best->arrival = arrival;
		best->distance = distance;
	}
	return qtrue;
}

static inline qboolean JAR_JediCanTargetShooter(const gentity_t *self, const gentity_t *owner)
{
	// Keep a live opponent. A bolt already in flight is still a threat
	// after its owner goes down, but the owner is no longer a target.
	gentity_t *current = self->enemy;
	if (current && (current->NPC || !current->client || current->s.number < 0 ||
		current->s.number >= level.maxclients || NPC_PlayerInPlay(current)))
		return qfalse;
	return NPC_PlayerInPlay(owner) && owner->client->ps.pm_type == PM_NORMAL &&
		!(owner->client->ps.pm_flags & PMF_FOLLOW) && !(owner->s.eFlags & EF_NODRAW) &&
		!(owner->flags & FL_DONT_SHOOT) && NPC_ValidEnemyFor(self, owner);
}

static inline gentity_t *JAR_JediBoltShooter(gentity_t *self, const gentity_t *shot)
{
	gentity_t *owner = &g_entities[shot->r.ownerNum];
	return JAR_JediCanTargetShooter(self, owner) ? owner : NULL;
}

// A disruptor beam has no missile to notice and a successful defense
// causes no pain alert. Match SP's dodge response after an actual defense,
// even if the player fired the beam from another gun.
static inline void JAR_JediDefendedBeam(gentity_t *self, gentity_t *shooter)
{
	if (self->NPC && shooter->s.eType == ET_PLAYER && !(shooter->r.svFlags & SVF_BOT) &&
		JAR_JediCampaignGuard(self) && !JAR_MP_ActorControlled(shooter) &&
		JAR_JediCanTargetShooter(self, shooter) && !shooter->client->ps.m_iVehicleNum &&
		JAR_JediFreeToChoose(self))
		G_SetEnemy(self, shooter);
}

// A skilled saber user can send an incoming bolt at the opponent they are
// already fighting. Do not retarget the AI or redirect a scripted attack.
static inline qboolean JAR_JediReturnVisible(const gentity_t *self, const gentity_t *target,
	const vec3_t forward, const gentity_t **blocker)
{
	if (!NPC_PlayerInPlay(target) || target->s.eType != ET_PLAYER || (target->r.svFlags & SVF_BOT) ||
		target->client->ps.pm_type != PM_NORMAL || (target->client->ps.pm_flags & PMF_FOLLOW) ||
		target->client->ps.m_iVehicleNum || target->client->ps.duelInProgress ||
		(target->s.eFlags & EF_NODRAW) || (target->flags & FL_DONT_SHOOT) || target->client->hiddenDist > 0 ||
		target->client->ps.powerups[PW_CLOAKED] > level.time || JAR_MP_ActorControlled(target) ||
		!NPC_ValidEnemyFor(self, target)) return qfalse;

	vec3_t dir;
	VectorSubtract(target->r.currentOrigin, self->r.currentOrigin, dir);
	if (!VectorNormalize(dir) || DotProduct(dir, forward) < 0.3f ||
		!trap->InPVS(target->r.currentOrigin, self->r.currentOrigin)) return qfalse;
	trace_t tr;
	trap->Trace(&tr, self->r.currentOrigin, NULL, NULL, target->r.currentOrigin,
		self->s.number, MASK_SHOT, qfalse, 0, 0);
	if (tr.allsolid || tr.startsolid) return qfalse;
	if (tr.fraction == 1.0f || tr.entityNum == target->s.number) return qtrue;
	if (blocker && tr.entityNum >= 0 && tr.entityNum < level.maxclients)
		*blocker = &g_entities[tr.entityNum];
	return qfalse;
}

// Called only on an eligible block. The caller keeps MP's movement
// penalty, blade hits at rank zero, thrown sabers and Force pushes.
static inline const gentity_t *JAR_JediReturnTarget(gentity_t *self, const gentity_t *shot,
	const vec3_t forward)
{
	const playerState_t *ps = &self->client->ps;
	if (!JAR_JediPartyBolt(self, shot) || shot->s.weapon == WP_DEMP2 || !(shot->clipmask & CONTENTS_LIGHTSABER) ||
		!self->enemy || !ps->saberEntityNum || ps->saberHolstered >= 2 || ps->saberInFlight || ps->duelInProgress)
		return NULL;
	const gentity_t *shooter = &g_entities[shot->r.ownerNum];
	if (shot->parent != shooter || !NPC_PlayerInPlay(shooter) || shooter->client->ps.pm_type != PM_NORMAL ||
		shooter->client->ps.duelInProgress || JAR_MP_ActorControlled(shooter) ||
		!JAR_JediCampaignGuard(self) || !JAR_JediFreeToAct(self, qtrue)) return NULL;

	// A physical saber hit may come from behind. Like SP, aim only
	// on frontal contact. Keep the ordinary MP response otherwise.
	vec3_t point;
	VectorCopy(shot->r.currentOrigin, point);
	if (!InFront(point, self->r.currentOrigin, self->client->ps.viewangles, SABER_REFLECT_MISSILE_CONE))
		return NULL;

	// A released ambusher still ignores alerts. Only allow a clear
	// return to the current enemy while that order is in effect.
	const qboolean currentOnly = (self->NPC->scriptFlags & SCF_IGNORE_ALERTS) != 0;
	// In a staggered party, the player covering the current enemy can
	// also be screened. Follow each obstruction until we have a clear
	// shot, spending at most one trace per seat on this line.
	const gentity_t *best = self->enemy;
	for (int remaining = level.maxclients; ; --remaining) {
		const gentity_t *blocker = NULL;
		if (JAR_JediReturnVisible(self, best, forward, &blocker)) break;
		if (currentOnly || !blocker || remaining <= 1) return NULL;
		best = blocker;
	}

	// SP gives a held rank-two saber one chance in four to aim. Only
	// roll after finding a clear target so excluded shots keep MP's RNG.
	if (ps->fd.forcePowerLevel[FP_SABER_DEFENSE] == FORCE_LEVEL_2 && Q_irand(0, 3))
		return NULL;

	// SP prefers the current enemy on three rolls in four. For the other
	// roll use the closest visible player in the cone, independent of slot.
	if (!currentOnly && !Q_irand(0, 3)) {
		float distance = DistanceSquared(best->r.currentOrigin, self->r.currentOrigin);
		for (int i = 0; i < level.maxclients; ++i) {
			const gentity_t *other = &g_entities[i];
			if (other == self->enemy || !NPC_PlayerInPlay(other)) continue;
			const float d = DistanceSquared(other->r.currentOrigin, self->r.currentOrigin);
			if (d < distance && d <= 1024 * 1024 && JAR_JediReturnVisible(self, other, forward, NULL)) {
				best = other;
				distance = d;
			}
		}
	}
	return best;
}
