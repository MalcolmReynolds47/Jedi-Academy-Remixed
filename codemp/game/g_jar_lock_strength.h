// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_LOCK_STRENGTH_H
#define G_JAR_LOCK_STRENGTH_H

#include <limits.h>

// One SP G_SaberLockStrength roll per attack press. MP already applies
// Enlightenment to the active Force ranks of each player independently.
static inline int JAR_LockStrength(const gentity_t *actor, int commandTime, int skill,
	qboolean boss, qboolean subboss)
{
	const gclient_t *c = actor->client;
	const forcedata_t *fd = &c->ps.fd;
	int64_t strength = c->saber[0].lockBonus;
	if (c->saber[0].saberFlags & SFL_TWO_HANDED)
		++strength;
	if (c->saber[1].model[0] && !c->ps.saberHolstered)
		strength += 1LL + c->saber[1].lockBonus;
	if (fd->forcePowersActive & (1 << FP_RAGE))
		strength += fd->forcePowerLevel[FP_RAGE];
	else if (fd->forceRageRecoveryTime > commandTime)
		--strength;

	const int roll = Q_irand(0, skill);
	if (actor->s.number < MAX_CLIENTS)
		strength += fd->forcePowerLevel[FP_SABER_OFFENSE] + roll + Q_irand(0, 1);
	else if (c->NPC_class == CLASS_DESANN || c->NPC_class == CLASS_LUKE)
		strength += 5 + roll;
	else {
		strength += fd->forcePowerLevel[FP_SABER_OFFENSE] + roll;
		if (actor->NPC) {
			if (boss || c->NPC_class == CLASS_SHADOWTROOPER)
				strength += Q_irand(0, 2);
			else if (subboss)
				strength += Q_irand(-1, 1);
		}
	}
	// A custom hilt can specify a much larger bonus than a lock clip.
	return strength > SHRT_MAX ? SHRT_MAX : strength < SHRT_MIN ? SHRT_MIN : (int)strength;
}

#endif
