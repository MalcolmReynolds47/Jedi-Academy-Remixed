// Handheld guns supported by the multiplayer humanoid combat AI.
#pragma once
#include "bg_weapons.h"

enum { JAR_NPC_FIRE_NATIVE, JAR_NPC_FIRE_PRIMARY, JAR_NPC_FIRE_ALTERNATE };

typedef struct {
	int weapon;
	const char *label;
} jarMPNPCWeapon_t;

static const jarMPNPCWeapon_t jarMPNPCWeapons[] = {
	{ WP_BRYAR_PISTOL, "Blaster Pistol" },
	{ WP_BRYAR_OLD, "Bryar Pistol" },
	{ WP_BLASTER, "E-11 Blaster" },
	{ WP_DISRUPTOR, "Disruptor Rifle" },
	{ WP_BOWCASTER, "Bowcaster" },
	{ WP_REPEATER, "Heavy Repeater" },
	{ WP_DEMP2, "DEMP2" },
	{ WP_FLECHETTE, "Flechette Gun" },
	{ WP_ROCKET_LAUNCHER, "Rocket Launcher" },
	{ WP_CONCUSSION, "Concussion Rifle" },
	{ WP_PRISM_CARBINE, "Prism Carbine" },
	{ WP_BANKSHOT_PISTOL, "Bankshot Pistol" },
	{ WP_BLOOM_LAUNCHER, "Bloom Launcher" },
	{ WP_ARC_RELAY, "Arc Relay" },
	{ WP_VECTOR_DRIVER, "Vector Driver" },
	{ WP_GRAVITY_MORTAR, "Gravity Mortar" },
	{ WP_PORTABLE_EMPLACED, "Emplaced Gun" },
	{ WP_PORTABLE_TURRET, "Turret Blaster" }
};

#define JAR_MP_NPC_WEAPON_COUNT ((int)(sizeof(jarMPNPCWeapons) / sizeof(jarMPNPCWeapons[0])))

static inline int JAR_MP_NPCWeaponIndex(int weapon)
{
	for (int i = 0; i < JAR_MP_NPC_WEAPON_COUNT; ++i) {
		if (jarMPNPCWeapons[i].weapon == weapon) return i;
	}
	return -1;
}
