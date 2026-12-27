// SPDX-License-Identifier: GPL-2.0-only
// Included by g_spawn.c. Decide before the normal item spawn so registration,
// pickup events, sharing and checkpoint identity all see the same native item.
extern int G_ItemDisabled(gitem_t *item);

typedef struct {
	const char *name;
	itemType_t type;
	int tag, group;
} jarPickup_t;

// Preserve the order of the SP v1 catalog. MP lacks item_bacta. A zero
// group is a destination in the wide pool only, never a source to rewrite.
static const jarPickup_t jarPickups[] = {
	{"weapon_blaster_pistol", IT_WEAPON, WP_BRYAR_PISTOL, JAR_CR_WEAPONS},
	{"weapon_blaster", IT_WEAPON, WP_BLASTER, JAR_CR_WEAPONS},
	{"weapon_bowcaster", IT_WEAPON, WP_BOWCASTER, JAR_CR_WEAPONS},
	{"weapon_repeater", IT_WEAPON, WP_REPEATER, JAR_CR_WEAPONS},
	{"weapon_flechette", IT_WEAPON, WP_FLECHETTE, JAR_CR_WEAPONS},
	{"weapon_concussion_rifle", IT_WEAPON, WP_CONCUSSION, JAR_CR_WEAPONS},
	{"ammo_blaster", IT_AMMO, AMMO_BLASTER, JAR_CR_AMMO},
	{"ammo_metallic_bolts", IT_AMMO, AMMO_METAL_BOLTS, JAR_CR_AMMO},
	{"item_medpak_instant", IT_HEALTH, 0, JAR_CR_SUPPLIES},
	{"item_shield_sm_instant", IT_ARMOR, 1, JAR_CR_SUPPLIES},
	{"item_shield_lrg_instant", IT_ARMOR, 2, JAR_CR_SUPPLIES},
	{"weapon_disruptor", IT_WEAPON, WP_DISRUPTOR, 0},
	{"weapon_demp2", IT_WEAPON, WP_DEMP2, 0},
	{"weapon_rocket_launcher", IT_WEAPON, WP_ROCKET_LAUNCHER, 0},
	{"weapon_thermal", IT_WEAPON, WP_THERMAL, 0},
	{"weapon_trip_mine", IT_WEAPON, WP_TRIP_MINE, 0},
	{"weapon_det_pack", IT_WEAPON, WP_DET_PACK, 0},
	{"ammo_powercell", IT_AMMO, AMMO_POWERCELL, 0},
	{"ammo_rockets", IT_AMMO, AMMO_ROCKETS, 0}
};

static gitem_t *jarPickupItems[ARRAY_LEN(jarPickups)];
static int jarPickupGroups, jarPickupTrace;

static int JAR_PU_Gun(const jarPickup_t *p)
{
	return p->type == IT_WEAPON && (p->group == JAR_CR_WEAPONS ||
		p->tag == WP_DISRUPTOR || p->tag == WP_DEMP2 || p->tag == WP_ROCKET_LAUNCHER);
}

static gitem_t *JAR_PU_Item(const jarPickup_t *p)
{
	gitem_t *item = BG_FindItem(p->name);
	if (!item || strcmp(item->classname,p->name) || item->giType != p->type ||
		item->giTag != p->tag || item->quantity <= 0 ||
		!item->world_model[0] || !item->world_model[0][0]) return NULL;
	if (p->type == IT_WEAPON ? !JAR_MP_WeaponAllowed(item) : G_ItemDisabled(item)) return NULL;
	return item;
}

static void JAR_PU_Prepare(void)
{
	const jarCampaignRandom_t *r = JAR_CampaignRandom();
	memset(jarPickupItems,0,sizeof(jarPickupItems));
	jarPickupGroups = jarPickupTrace = 0;
	if (!r || !(r->flags & (JAR_CR_PICKUPS | JAR_CR_ARSENAL))) return;

	const int id = JAR_CP_MapId(JAR_CampaignMapName());
	if (id >= JAR_CP_HOTH2 && id < JAR_CP_YAVIN1 &&
		id != JAR_CP_T1_INTER && id != JAR_CP_T2_DPRED)
		jarPickupGroups = r->flags & JAR_CR_PICKUPS;
	jarPickupTrace = trap->Cvar_VariableIntegerValue("developer") > 0;
	for (int i=0; i<ARRAY_LEN(jarPickups); ++i) {
		const jarPickup_t *p = &jarPickups[i];
		gitem_t *item = JAR_PU_Item(p);
		if (!item) continue;
		jarPickupItems[i] = item;
		// Also cover gear carried between chapters and late arrivals.
		if ((r->flags & JAR_CR_ARSENAL) && JAR_PU_Gun(p)) RegisterItem(item);
	}
}

static int JAR_PU_Choose(const jarCampaignRandom_t *r, const char *map, int ordinal,
	const char *domain, const char *source, const int *pool, int count)
{
	const uint32_t decision = JAR_CR_Decision(r,map,ordinal,domain,source);
	if (r->mode) return (int)(decision % (uint32_t)count);
	int best = 0;
	uint32_t high = 0;
	for (int n=0; n<count; ++n) {
		const char *name = jarPickups[pool[n]].name;
		const uint32_t score = JAR_CR_Score(decision,name);
		if (score > high || (score == high && strcmp(name,jarPickups[pool[best]].name) < 0)) {
			best = n;
			high = score;
		}
	}
	return best;
}

static uint32_t JAR_PU_Arsenal(int destination, const jarCampaignRandom_t *r, gitem_t *const *cache)
{
	static const char *const keys[] = {"player/slot-1","player/slot-2","player/slot-3"};
	const char *map = JAR_CP_MapName(destination);
	uint32_t result = 0;
	int pool[ARRAY_LEN(jarPickups)], count = 0;
	if (!r || !(r->flags & JAR_CR_ARSENAL) || !*map || destination == JAR_CP_T2_DPRED ||
		!(JAR_CP_Map(destination)->flags & JAR_CP_WEAPONS)) return 0;
	for (int i=0; i<ARRAY_LEN(jarPickups); ++i)
		if (JAR_PU_Gun(&jarPickups[i]) && (cache ? cache[i] : JAR_PU_Item(&jarPickups[i])))
			pool[count++] = i;
	for (int slot=0; slot<ARRAY_LEN(keys) && count; ++slot) {
		const int choice = JAR_PU_Choose(r,map,slot+1,"arsenal-v1",
			r->mode ? "player" : keys[slot],pool,count);
		result |= 1u << jarPickups[pool[choice]].tag;
		pool[choice] = pool[--count];
	}
	return result;
}

uint32_t JAR_CampaignArsenal(int destination)
{
	return JAR_PU_Arsenal(destination,JAR_CampaignRandom(),jarPickupItems);
}

// A restart can enable the arsenal on a map whose pickup cache is empty.
// Check eligibility without registering items or changing the live map.
uint32_t JAR_CampaignArsenalFor(int destination, const jarCampaignRandom_t *rules)
{
	return JAR_PU_Arsenal(destination,rules,NULL);
}

static int JAR_PU_Ordinary(const gentity_t *ent, int wide)
{
	static const char *const fields[] = {"classname","origin","angle","angles","notsingle","spawnflags"};
	int seen = 0, flags = 0;
	if (ent->flags || ent->count || ent->target || ent->targetname || ent->target2 ||
		ent->target3 || ent->target4 || ent->team || ent->script_targetname ||
		ent->NPC_targetname || ent->NPC_type || ent->model || ent->model2) return 0;
	for (int b=0; b<NUM_BSETS; ++b) if (ent->behaviorSet[b]) return 0;
	// Keep even empty target/script keys and unknown mapper extensions intact.
	for (int i=0; i<level.numSpawnVars; ++i) {
		const char *key = level.spawnVars[i][0], *value = level.spawnVars[i][1];
		int k;
		for (k=0; k<ARRAY_LEN(fields); ++k) if (!Q_stricmp(key,fields[k])) break;
		if (k == ARRAY_LEN(fields) || (seen & (1<<k))) return 0;
		seen |= 1<<k;
		if (k == 0 && strcmp(value,ent->classname)) return 0;
		if (k == 5 && !JAR_CR_Number(value,&flags)) return 0;
	}
	return (seen & 3) == 3 && flags == ent->spawnflags && !(flags & ~(wide ? 256|512|1024 : 0));
}

static void JAR_PU_Spawn(gentity_t *ent)
{
	if (!jarPickupGroups || !ent->classname) return;
	const jarCampaignRandom_t *r = JAR_CampaignRandom();
	if (!r) return;
	const int wide = r->flags & JAR_CR_WIDE;
	for (int i=0; i<ARRAY_LEN(jarPickups); ++i) {
		const jarPickup_t *source = &jarPickups[i];
		// Preserve every direct medpack. A fixed shield-only mapping could
		// otherwise remove all healing from the entire party's route.
		if (!(source->group & jarPickupGroups) || source->type == IT_HEALTH ||
			!jarPickupItems[i] || strcmp(ent->classname,source->name)) continue;
		const int ordinal = JAR_CW_MapOrdinal(ent);
		if (ordinal <= 0 || !JAR_PU_Ordinary(ent,wide)) return;
		int pool[ARRAY_LEN(jarPickups)], count = 0;
		for (int k=0; k<ARRAY_LEN(jarPickups); ++k)
			if (jarPickupItems[k] && (wide ? k != i : jarPickups[k].group == source->group))
				pool[count++] = k;
		if (!count) return;
		const char *domain = wide ? "wide-pickups-v1" : source->group == JAR_CR_AMMO ? "ammo" :
			source->group == JAR_CR_WEAPONS ? "weapons" : "supplies";
		const char *map = JAR_CampaignMapName();
		const int next = pool[JAR_PU_Choose(r,map,ordinal,domain,source->name,pool,count)];
		if (next != i) {
			ent->classname = jarPickupItems[next]->classname;
			if (level.maxclients > 1 && JAR_PU_Gun(&jarPickups[next]))
				ent->jarRefillWeapon = jarPickups[next].tag;
		}
		if (jarPickupTrace)
			trap->Print("Campaign pickup map %s ordinal %d source %s choice %s\n",
				map,ordinal,source->name,ent->classname);
		return;
	}
}

// The whole party can own a rolled gun, including the compulsory pistol.
// Match solo ammo eligibility only for these replacements. A weapon that
// stays on the floor would otherwise pay out every frame.
qboolean JAR_CampaignCanRefillWeapon(const gentity_t *item, const gentity_t *player)
{
	const int gun = item->jarRefillWeapon;
	if (!gun || !JAR_CampaignRandom() || level.maxclients < 2 || level.gametype != GT_FFA ||
		g_weaponRespawn.integer <= 0 || item->wait || item->random || item->count ||
		item->item->giType != IT_WEAPON || item->item->giTag != gun ||
		player->s.eType != ET_PLAYER || player->NPC || (player->r.svFlags & SVF_BOT) ||
		player->client->sess.sessionTeam == TEAM_SPECTATOR)
		return qfalse;
	const playerState_t *ps = &player->client->ps;
	const int pool = weaponData[gun].ammoIndex;
	if (!(ps->stats[STAT_WEAPONS] & (1u<<gun)) || ps->ammo[pool] < 0 ||
		ps->ammo[pool] >= ammoData[pool].max)
		return qfalse;

	// Bypass only weapon-stay on a local copy. Keep duel and character
	// restrictions and use the original entity for pickup and respawn.
	entityState_t test = item->s;
	test.eFlags |= EF_DROPPEDWEAPON;
	return BG_CanItemBeGrabbed(level.gametype,&test,ps);
}
