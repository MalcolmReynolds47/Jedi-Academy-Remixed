// SPDX-License-Identifier: GPL-2.0-only
// Server-only saber flight decisions for campaign opponents.
#ifndef G_JAR_JEDI_THROW_H
#define G_JAR_JEDI_THROW_H

#include "g_local.h"

void saberFirstThrown(gentity_t *saberent);

// MP aliases SES_LEAVING and SES_RETURNING on the wire. The server changes
// the entity's think function on recall or impact, even if the blade keeps
// spinning on its way back. Never follow a former owner's recycled slot.
static inline qboolean JAR_JediOutboundSaber(const gentity_t *owner, const gentity_t *entities)
{
	if (!owner || !owner->inuse || !owner->client || !owner->client->ps.saberInFlight)
		return qfalse;

	const int slot = owner->client->ps.saberEntityNum;
	if (slot < MAX_CLIENTS || slot >= ENTITYNUM_WORLD)
		return qfalse;

	const gentity_t *hilt = &entities[slot];
	return hilt->inuse && hilt->r.ownerNum == owner->s.number && hilt->parent == owner &&
		hilt->s.eType == ET_GENERAL && hilt->s.weapon == WP_SABER && hilt->s.saberInFlight &&
		hilt->think == saberFirstThrown;
}

// SP sets saberEntityDist to this reach on launch. MP leaves it zero
// and steers the blade by aim, without an SP-style homing target.
static inline int JAR_JediThrowReach(int rank)
{
	if (rank == FORCE_LEVEL_1) return 256;
	return rank >= FORCE_LEVEL_2 ? 400 : 0;
}

// SP recalls a rank two throw after three seconds. A master can sustain
// the throw. MP still applies its own force, distance and duration checks.
static inline qboolean JAR_JediHoldThrow(const playerState_t *ps, int now)
{
	const int rank = ps->fd.forcePowerLevel[FP_SABERTHROW];
	return rank >= FORCE_LEVEL_3 || (rank == FORCE_LEVEL_2 &&
		(int64_t)now - ps->saberDidThrowTime <= 3000);
}

// SP Jedi_EvasionSaber tests the normalized approach first. At the
// boundaries, choose the more distant response or leave the roll alone.
static inline int JAR_JediThrowBand(float distance, float approach)
{
	if (approach > 0.5f) {
		if (distance < 100.0f) return 100;
		if (distance < 200.0f) return 200;
	}
	return 0;
}

#endif
