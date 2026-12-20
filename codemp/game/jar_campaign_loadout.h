// SPDX-License-Identifier: GPL-2.0-only
// Shared mission equipment rules. MP weapon and Force IDs differ from SP.
#ifndef JAR_CAMPAIGN_LOADOUT_H
#define JAR_CAMPAIGN_LOADOUT_H

#include "jar_campaign_progression.h"

enum {
	JAR_LO_GUNS = 8, JAR_LO_BOMBS = 3, JAR_LO_POWERS = 8,
	JAR_LO_FIELDS = 21, JAR_LO_PACKET = 192,
	JAR_LO_STYLES = (1<<SS_FAST) | (1<<SS_MEDIUM) | (1<<SS_STRONG)
};

typedef struct {
	int id, tier, ammo;
	const char *name;
} jarMissionWeapon_t;

static const jarMissionWeapon_t jarMissionWeapons[] = {
	{WP_BLASTER, 1, 300, "Blaster rifle"},
	{WP_DISRUPTOR, 1, 300, "Disruptor"},
	{WP_BOWCASTER, 1, 300, "Bowcaster"},
	{WP_DEMP2, 1, 300, "DEMP 2"},
	{WP_REPEATER, 2, 400, "Repeater"},
	{WP_FLECHETTE, 2, 400, "Flechette"},
	{WP_CONCUSSION, 3, 400, "Concussion"},
	{WP_ROCKET_LAUNCHER, 3, 10, "Rocket launcher"},
	{WP_THERMAL, 1, 10, "Thermal detonator"},
	{WP_DET_PACK, 1, 5, "Det pack"},
	{WP_TRIP_MINE, 1, 5, "Trip mine"}
};

static const struct { int id; const char *name; } jarMissionPowers[] = {
	{FP_HEAL, "Heal"}, {FP_DRAIN, "Drain"},
	{FP_TELEPATHY, "Mind trick"}, {FP_GRIP, "Grip"},
	{FP_PROTECT, "Protect"}, {FP_LIGHTNING, "Lightning"},
	{FP_ABSORB, "Absorb"}, {FP_RAGE, "Rage"}
};

typedef struct {
	int gear[3];                  // Two MP weapon IDs and one throwable.
	int power, style, useProfile; // Power menu index and MP stance ID.
} jarMissionPick_t;

typedef struct {
	int serial, map, flags, tier, known, ready, core;
	jarMissionPick_t pick;
	int ranks[JAR_LO_POWERS];
} jarMissionOffer_t;

static inline int JAR_LO_Tier(int id)
{
	const jarCampaignMap_t *map = JAR_CP_Map(id);
	if (!map)
		return 0;
	if (map->tier)
		return map->tier;
	switch (id) {
	case JAR_CP_YAVIN1: case JAR_CP_YAVIN1B: case JAR_CP_ACADEMY1:
		return 0;
	case JAR_CP_YAVIN2: case JAR_CP_ACADEMY2:
	case JAR_CP_HOTH2: case JAR_CP_HOTH3: case JAR_CP_ACADEMY3:
		return 1;
	case JAR_CP_ACADEMY4: case JAR_CP_VJUN1: case JAR_CP_VJUN2:
	case JAR_CP_VJUN3: case JAR_CP_ACADEMY5:
		return 2;
	default:
		return 3;
	}
}

static inline int JAR_LO_Weapon(int weapon, int bomb, int tier)
{
	const int first = bomb ? JAR_LO_GUNS : 0;
	const int last = bomb ? JAR_LO_GUNS + JAR_LO_BOMBS : JAR_LO_GUNS;
	for (int i=first; i<last; ++i)
		if (jarMissionWeapons[i].id == weapon && tier >= jarMissionWeapons[i].tier)
			return i;
	return -1;
}

static inline int JAR_LO_Gear(const int gear[3], int tier)
{
	return gear[0] != gear[1] && JAR_LO_Weapon(gear[0],0,tier) >= 0 &&
		JAR_LO_Weapon(gear[1],0,tier) >= 0 && JAR_LO_Weapon(gear[2],1,tier) >= 0;
}

static inline int JAR_LO_AvailableStyles(int flags, int known)
{
	// At Academy 3 a new single-saber stance is learned. At Academy 5
	// the remaining stance unlocks alongside the dual and staff options.
	if (flags & (JAR_CP_SABER_STYLE | JAR_CP_NEW_SABER)) {
		const int remaining = JAR_LO_STYLES & ~known;
		if (remaining)
			return remaining;
	}
	return known & JAR_LO_STYLES;
}

static inline int JAR_LO_ValidPick(const jarMissionOffer_t *o, const jarMissionPick_t *p)
{
	if (p->useProfile < 0 || p->useProfile > 1)
		return 0;
	if (o->flags & JAR_CP_WEAPONS) {
		if (!JAR_LO_Gear(p->gear,o->tier))
			return 0;
	} else if (p->gear[0] || p->gear[1] || p->gear[2]) {
		return 0;
	}
	if (o->flags & JAR_CP_FORCE_POINT) {
		if (p->power < 0 || p->power >= JAR_LO_POWERS || o->ranks[p->power] >= 3)
			return 0;
	} else if (p->power != 0) {
		return 0;
	}
	return p->style >= SS_FAST && p->style <= SS_STRONG &&
		(JAR_LO_AvailableStyles(o->flags,o->known) & (1<<p->style)) != 0;
}

// Fixed decimal fields only. No cvar names, item paths or player IDs are
// accepted from another machine.
static inline int JAR_LO_Read(const char *text, int *values, int count)
{
	if (!text || !values || count < 1 || count > JAR_LO_FIELDS)
		return 0;
	for (int i=0; i<count; ++i) {
		int value = 0, digits = 0;
		while (*text >= '0' && *text <= '9') {
			if (++digits > 9)
				return 0;
			value = value*10 + *text++ - '0';
		}
		if (!digits || (i+1<count && *text++ != ' '))
			return 0;
		values[i] = value;
	}
	return *text == '\0';
}

static inline int JAR_LO_Decode(const char *text, jarMissionOffer_t *o)
{
	int n[JAR_LO_FIELDS];
	if (!JAR_LO_Read(text,n,JAR_LO_FIELDS) || !JAR_CP_Map(n[1]) ||
		n[2] > 15 || n[3] > 3 || n[4] > 255 || n[5] > 1 || n[6] > 3)
		return 0;
	o->serial = n[0];
	o->map = n[1];
	o->flags = n[2];
	o->tier = n[3];
	o->known = n[4];
	o->ready = n[5];
	o->core = n[6];
	for (int i=0; i<3; ++i)
		o->pick.gear[i] = n[7+i];
	o->pick.power = n[10];
	o->pick.style = n[11];
	o->pick.useProfile = n[12];
	for (int i=0; i<JAR_LO_POWERS; ++i) {
		if (n[13+i] > 3)
			return 0;
		o->ranks[i] = n[13+i];
	}
	if (o->serial && (o->flags & ~JAR_CP_Map(o->map)->flags))
		return 0;
	return JAR_LO_ValidPick(o,&o->pick);
}
#endif
