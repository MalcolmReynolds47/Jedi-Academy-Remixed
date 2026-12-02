// Multiplayer sandbox arsenal. Each item owns one native inventory bit.
#pragma once
#include "bg_weapons.h"

// The protocol sends one ownership bit per slot.
typedef char jarWeaponMaskWidth[(WP_NUM_WEAPONS == MAX_WEAPONS && MAX_WEAPONS <= 31) ? 1 : -1];

static inline int JAR_WeaponAppearance(int weapon)
{
	switch (weapon) {
	case WP_PRISM_CARBINE: return WP_BOWCASTER;
	case WP_BANKSHOT_PISTOL: return WP_BRYAR_OLD;
	case WP_BLOOM_LAUNCHER: return WP_FLECHETTE;
	case WP_ARC_RELAY: return WP_DEMP2;
	case WP_VECTOR_DRIVER: return WP_CONCUSSION;
	case WP_GRAVITY_MORTAR:
	case WP_PORTABLE_EMPLACED: return WP_REPEATER;
	case WP_PORTABLE_TURRET: return WP_BLASTER;
	default: return weapon;
	}
}

// Hosted servers can disable the portable items independently, or via their original card's slot.
static inline int JAR_WeaponRuleSlot(int weapon)
{
	if (weapon == WP_PORTABLE_EMPLACED) return WP_EMPLACED_GUN;
	if (weapon == WP_PORTABLE_TURRET) return WP_TURRET;
	return weapon;
}

static inline unsigned JAR_WeaponDisableMask(int weapon)
{
	return (1u << weapon) | (1u << JAR_WeaponRuleSlot(weapon));
}

static inline const char *JAR_WeaponHelp(int weapon)
{
	switch (weapon) {
	case WP_PRISM_CARBINE: return "Prism Carbine | Left: fan of bolts | Right: crossfire at midrange";
	case WP_BANKSHOT_PISTOL: return "Bankshot Pistol | Left: bank off walls | Right: five-bank trick shot";
	case WP_BLOOM_LAUNCHER: return "Bloom Launcher | Left: short airburst | Right: long airburst";
	case WP_ARC_RELAY: return "Arc Relay | Left: chain nearby targets | Right: focused shock";
	case WP_VECTOR_DRIVER: return "Vector Driver | Left: push / vault | Right: pull / grapple";
	case WP_GRAVITY_MORTAR: return "Gravity Mortar | Left: impact shell | Right: skipping fuse shell";
	case WP_PORTABLE_EMPLACED: return "Portable Emplaced Gun | Left: heavy bolt | Right: impact shell";
	case WP_PORTABLE_TURRET: return "Portable Turret Blaster | Left: rapid pulse | Right: twin bolts";
	default: return NULL;
	}
}
