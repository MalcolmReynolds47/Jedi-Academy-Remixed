// SPDX-License-Identifier: GPL-2.0-only
// Included once by g_jar_campaign_loadout.inc. This portion can also run
// against a disconnected party member's checkpoint without a client slot.

static const int jarCorePowers[] = {
	FP_LEVITATION, FP_PUSH, FP_PULL, FP_SPEED, FP_SEE,
	FP_SABER_OFFENSE, FP_SABER_DEFENSE, FP_SABERTHROW
};

static int JAR_LO_Clamp(int n, int min, int max)
{
	return n < min ? min : n > max ? max : n;
}

static int JAR_LO_WeaponMask(void)
{
	// Carry authored weapons and picked-up rifles, never mounted emplacements
	// or the Sandbox builder tools. Bit 0 is SP's unarmed state.
	return (1<<WP_EMPLACED_GUN) - 1;
}

static int JAR_LO_KeepVitals(int id)
{
	return id == JAR_CP_HOTH3 || id == JAR_CP_VJUN2 || id == JAR_CP_VJUN3 ||
		id == JAR_CP_TASPIR2 || id == JAR_CP_KOR2;
}

static int JAR_LO_Unarmed(int id)
{
	return id == JAR_CP_ACADEMY1 || id == JAR_CP_T2_DPRED;
}

static int JAR_LO_ForceTotal(const jarCampaignCharacter_t *p)
{
	int count = 0;
	for (int i=0; i<JAR_LO_POWERS; ++i)
		count += p->force[jarMissionPowers[i].id];
	return count;
}

static int JAR_LO_DefaultPower(const jarCampaignCharacter_t *p)
{
	int best = -1, rank = 3;
	for (int i=0; i<JAR_LO_POWERS; ++i) {
		const int n = p->force[jarMissionPowers[i].id];
		if (n < rank) {
			rank = n;
			best = i;
		}
	}
	return best;
}

static void JAR_LO_Side(jarCampaignCharacter_t *p)
{
	int balance = 0;
	for (int i=0; i<JAR_LO_POWERS; ++i)
		balance += (i & 1 ? -1 : 1) * p->force[jarMissionPowers[i].id];
	p->forceSide = balance < 0 ? FORCE_DARKSIDE : FORCE_LIGHTSIDE;
}

static void JAR_LO_Core(jarCampaignCharacter_t *p, int tier)
{
	for (int i=0; i<ARRAY_LEN(jarCorePowers); ++i) {
		const int power = jarCorePowers[i];
		p->force[power] = !tier && power >= FP_SABER_OFFENSE ? 1 : tier;
	}
	p->force[FP_TEAM_HEAL] = p->force[FP_TEAM_FORCE] = 0;
	p->forceRank = tier == 3 ? FORCE_MASTERY_JEDI_MASTER :
		tier == 2 ? FORCE_MASTERY_JEDI : FORCE_MASTERY_PADAWAN;
	p->knownStyles |= 1<<SS_MEDIUM;
	if (tier >= 2 && !(p->knownStyles & ((1<<SS_FAST)|(1<<SS_STRONG))))
		p->knownStyles |= 1<<SS_FAST;
	if (tier >= 3)
		p->knownStyles |= JAR_LO_STYLES | (1<<SS_DUAL) | (1<<SS_STAFF);
	if (p->saberStyle <= SS_NONE || p->saberStyle >= SS_NUM_SABER_STYLES ||
		!(p->knownStyles & (1<<p->saberStyle)))
		p->saberStyle = SS_MEDIUM;
}

static void JAR_LO_DefaultGear(jarCampaignCharacter_t *p, int tier)
{
	if (!JAR_LO_Gear(p->missionGear,tier)) {
		p->missionGear[0] = WP_BLASTER;
		p->missionGear[1] = WP_DISRUPTOR;
		p->missionGear[2] = WP_THERMAL;
	}
}

static void JAR_LO_Equip(jarCampaignCharacter_t *p)
{
	p->weapon = WP_SABER;
	p->weapons = (1u<<WP_SABER) | (1u<<WP_BRYAR_PISTOL);
	p->holdables = 0;
	memset(p->ammo,0,sizeof(p->ammo));
	p->ammo[AMMO_BLASTER] = 100;
	for (int i=0; i<3; ++i) {
		const int w = p->missionGear[i];
		const int index = JAR_LO_Weapon(w,i==2,3);
		if (index >= 0) {
			const int slot = weaponData[w].ammoIndex;
			p->weapons |= 1u<<w;
			// MP's metal bolt pool tops out at 300 instead of SP's 400.
			p->ammo[slot] = JAR_LO_Clamp(jarMissionWeapons[index].ammo,0,ammoData[slot].max);
		}
	}
}

static void JAR_LO_ClearWeapons(jarCampaignCharacter_t *p)
{
	p->weapon = WP_NONE;
	p->weapons = 1u << WP_NONE;
	p->holdables = 0;
	memset(p->ammo,0,sizeof(p->ammo));
}

static void JAR_LO_AddGuns(jarCampaignCharacter_t *p, uint32_t bonus)
{
	for (int w=1; bonus && w<WP_EMPLACED_GUN; ++w) {
		if (!(bonus & (1u<<w))) continue;
		const int slot = weaponData[w].ammoIndex;
		if (slot <= AMMO_NONE || slot >= AMMO_MAX) continue;
		p->weapons |= 1u<<w;
		p->ammo[slot] = ammoData[slot].max;
	}
}

static void JAR_LO_BonusGuns(jarCampaignCharacter_t *p, int id)
{
	// Late joiners in a continuous mission start with the same roll as the
	// original party. Returning players keep their actual remaining ammo.
	switch (id) {
	case JAR_CP_HOTH3: id = JAR_CP_HOTH2; break;
	case JAR_CP_VJUN2: case JAR_CP_VJUN3: id = JAR_CP_VJUN1; break;
	case JAR_CP_TASPIR2: case JAR_CP_KOR1: case JAR_CP_KOR2: id = JAR_CP_TASPIR1; break;
	}
	JAR_LO_AddGuns(p,JAR_CampaignArsenal(id));
}

// The caller owns an entry copy, before committing its new rules. Rebuild
// from the selected kit because a bonus can share a gun or an ammo pool
// with the player's choice. Never replay a transition or a Force award.
void JAR_LoadoutRestartArsenal(jarCampaignSave_t *entry, const jarCampaignRandom_t *rules)
{
	if (!entry || entry->worldBytes || entry->worldVersion ||
		entry->records < 1 || entry->records > JAR_CS_RECORDS ||
		!JAR_CR_Valid(&entry->random) || !JAR_CR_Valid(rules) ||
		JAR_CR_Same(&entry->random,rules)) return;
	const int id = entry->progress.current;
	const jarCampaignMap_t *map = JAR_CP_Map(id);
	if (!map || !(map->flags & JAR_CP_WEAPONS) || JAR_LO_Unarmed(id)) return;
	const uint32_t prior = JAR_CampaignArsenalFor(id,&entry->random);
	const uint32_t next = JAR_CampaignArsenalFor(id,rules);
	if (prior == next) return;
	for (int i=0; i<entry->records; ++i) {
		jarCampaignCharacter_t *p = &entry->character[i];
		if (p->missionSerial != id+1 || !JAR_LO_Gear(p->missionGear,JAR_LO_Tier(id))) continue;
		jarCampaignCharacter_t kit = *p;
		JAR_LO_Equip(&kit);
		JAR_LO_AddGuns(&kit,prior);
		// Custom inventories, earned pickups and spent ammo have no reliable
		// provenance. Leave those records intact, including offline members.
		if (kit.weapons != p->weapons || memcmp(kit.ammo,p->ammo,sizeof(kit.ammo)) ||
			p->weapon <= WP_NONE || p->weapon >= WP_EMPLACED_GUN ||
			!(p->weapons & (1u<<p->weapon))) continue;
		JAR_LO_Equip(&kit);
		JAR_LO_AddGuns(&kit,next);
		p->weapons = kit.weapons;
		memcpy(p->ammo,kit.ammo,sizeof(p->ammo));
		if (!(p->weapons & (1u<<p->weapon))) p->weapon = kit.weapon;
	}
}

static void JAR_LO_SetupOffer(const jarCampaignCharacter_t *p, int id,
	int serial, jarMissionOffer_t *o)
{
	const jarCampaignMap_t *map = JAR_CP_Map(id);
	memset(o,0,sizeof(*o));
	o->map = id;
	o->serial = serial;
	o->flags = serial ? map->flags : 0;
	o->known = (p->knownStyles | (1<<SS_MEDIUM)) & 255;
	o->tier = JAR_LO_Tier(id);
	o->core = p->force[FP_LEVITATION];
	if (!serial && JAR_LO_Gear(p->missionGear,3)) {
		o->flags = JAR_CP_WEAPONS;
		o->tier = JAR_LO_Clamp(o->tier,1,3);
	}
	if (o->flags & JAR_CP_WEAPONS) {
		jarCampaignCharacter_t gear = *p;
		JAR_LO_DefaultGear(&gear,o->tier);
		memcpy(o->pick.gear,gear.missionGear,sizeof(o->pick.gear));
	}
	if (o->flags & JAR_CP_FORCE_POINT) {
		const int best = JAR_LO_DefaultPower(p);
		if (best < 0 || p->missionSerial == id+1)
			o->flags &= ~JAR_CP_FORCE_POINT;
		else
			o->pick.power = best;
	}
	for (int i=0; i<JAR_LO_POWERS; ++i)
		o->ranks[i] = p->force[jarMissionPowers[i].id];
	const int allowed = JAR_LO_AvailableStyles(o->flags,o->known);
	o->pick.style = p->saberStyle;
	if (p->saberStyle < SS_FAST || p->saberStyle > SS_STRONG || !(allowed & (1<<p->saberStyle)))
		o->pick.style = (allowed & (1<<SS_MEDIUM)) ? SS_MEDIUM :
			(allowed & (1<<SS_FAST)) ? SS_FAST : SS_STRONG;
}

static void JAR_LO_Enter(jarCampaignCharacter_t *p, int id, int fresh)
{
	const int tier = JAR_LO_Tier(id);
	const int weapons = JAR_CP_Map(id)->flags & JAR_CP_WEAPONS;
	p->maxHealth = 100;
	if (!JAR_LO_KeepVitals(id) || p->health <= 0 || fresh)
		p->health = p->armor = p->maxHealth;
	JAR_LO_Core(p,tier);
	if (weapons || (fresh && (JAR_LO_KeepVitals(id) || id == JAR_CP_KOR1))) {
		JAR_LO_DefaultGear(p,tier);
		JAR_LO_Equip(p);
		if (!JAR_LO_Unarmed(id)) JAR_LO_BonusGuns(p,id);
	}
	if (JAR_LO_Unarmed(id)) {
		// Keep the player's choice for later offers, never supply it in
		// the Dosuun prison or at the opening Academy ceremony.
		JAR_LO_ClearWeapons(p);
	} else if (id == JAR_CP_YAVIN2 || !(p->weapons & ~1u)) {
		p->weapon = WP_SABER;
		p->weapons = 1u<<WP_SABER;
	}
	p->missionSerial = id+1;
	JAR_LO_Side(p);
}

static void JAR_LO_ApplyChoice(jarCampaignCharacter_t *p, const jarMissionOffer_t *o)
{
	const jarMissionPick_t *pick = &o->pick;
	if (o->flags & JAR_CP_WEAPONS)
		memcpy(p->missionGear,pick->gear,sizeof(p->missionGear));
	if (o->flags & JAR_CP_FORCE_POINT) {
		const int power = jarMissionPowers[pick->power].id;
		if (p->missionSerial != o->map+1 && p->force[power] < 3)
			++p->force[power];
	}
	p->knownStyles |= 1<<pick->style;
	p->saberStyle = pick->style;
	if (o->flags & (JAR_CP_SABER_STYLE|JAR_CP_NEW_SABER)) {
		// These two offers are on *leaving* their Academy maps. Equipment
		// and health remain unchanged until a destination is selected.
		JAR_LO_Core(p,o->map == JAR_CP_ACADEMY3 ? 2 : 3);
		return;
	}
	JAR_LO_Enter(p,o->map,0);
}

qboolean JAR_LoadoutTransition(jarCampaignCharacter_t *profile, int destination)
{
	const jarCampaignMap_t *map = JAR_CP_Map(destination);
	jarMissionOffer_t offer;
	if (!profile || !map)
		return qfalse;
	if (profile->missionSerial == destination+1)
		return qtrue;
	if (map->flags & JAR_CP_WEAPONS) {
		JAR_LO_SetupOffer(profile,destination,1,&offer);
		if (!JAR_LO_ValidPick(&offer,&offer.pick))
			return qfalse;
		JAR_LO_ApplyChoice(profile,&offer);
	} else {
		JAR_LO_Enter(profile,destination,0);
	}
	return qtrue;
}
