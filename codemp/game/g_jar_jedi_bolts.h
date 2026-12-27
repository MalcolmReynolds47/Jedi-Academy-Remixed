// SPDX-License-Identifier: GPL-2.0-only
// Server-side anticipation and shooter recognition. Normal weapon code
// still resolves each hit.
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

// SP checks that the incoming saber has a live blade. MP simulates a
// disarmed hilt and a discarded one as bouncing missiles. Neither can
// hit the defender, even when traveling towards them. Keep both live
// throws and recalls in the proximity scan.
static inline qboolean JAR_JediLooseHilt(const gentity_t *self, const gentity_t *shot)
{
	return shot->s.eType == ET_MISSILE && shot->s.weapon == WP_SABER &&
		// Expired debris stays linked until its next think frees it.
		(shot->think == DownedSaberThink || shot->think == DeadSaberThink || shot->think == G_FreeEntity) &&
		JAR_CampaignActor(self) && JAR_MP_AutonomousNPC(self);
}

// Return true when this is a party bolt and the normal distance-only
// candidate scan should skip it, including a near miss or an ion bolt.
static inline qboolean JAR_JediTrackBolt(gentity_t *self, gentity_t *shot,
	float distance, float radius, jarJediBolt_t *best)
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
	if (!owner->client || owner->NPC || (owner->r.svFlags & SVF_BOT) ||
		owner->client->ps.m_iVehicleNum)
		return qfalse;
	if (!best->checked) {
		best->checked = qtrue;
		best->eligible = JAR_JediCampaignGuard(self) && JAR_JediFreeToChoose(self);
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
