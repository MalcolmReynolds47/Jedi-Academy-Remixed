// Restored mech services shared by native NPC, cleanup and weapon callers.
// GPL-2.0-only.
#pragma once
void NPC_GalakMech_ClearBeam(gentity_t *self);
void NPC_GalakMech_UpdateMuzzle(gentity_t *self);

enum {
 JAR_GALAK_NPC_ID = 38088277,
 GALAK_SHIELD_HEALTH = 500,
 GENERATOR_HEALTH = 25,
 GALAK_GENERATOR_BROKEN = GENERATOR_HEALTH + 1,
 GALAK_MAX_RECHARGES = 12,
 GALAK_RECHARGE_STEP_MS = 5000
};

// All zeroes mean the normal fresh-spawn state, including for legacy saves.
typedef struct {
 unsigned short armorLost, rechargeMs;
 byte generatorDamage, recharges;
} jarGalakShieldState_t;

static inline void GalakUnshieldedBounds(vec3_t mins, vec3_t maxs) {
 VectorSet(mins, -20, -20, -24);
 VectorSet(maxs, 20, 20, 64);
}
