// SPDX-License-Identifier: GPL-2.0-only
// Server-only campaign payload selection. The MP weapon event, muzzle and
// inventory remain the held gun's. Missiles and beams use their native IDs.
typedef struct {
	const char *name;
	int weapon;
	qboolean alternate;
	int tier;
} jarCampaignShot_t;

// Stable SP identities. Both MP pistols emit the same Bryar missile. Include
// it once, and cap disruptor charge below piercing and disintegration.
static const jarCampaignShot_t campaignShots[] = {
	{"blaster-pistol-primary", WP_BRYAR_PISTOL, qfalse, 0},
	{"blaster-pistol-charged-1", WP_BRYAR_PISTOL, qtrue, 1},
	{"blaster-pistol-charged-2", WP_BRYAR_PISTOL, qtrue, 2},
	{"blaster-pistol-charged-3", WP_BRYAR_PISTOL, qtrue, 3},
	{"blaster-pistol-charged-4", WP_BRYAR_PISTOL, qtrue, 4},
	{"blaster-pistol-charged-5", WP_BRYAR_PISTOL, qtrue, 5},
	{"blaster-primary", WP_BLASTER, qfalse, 0},
	{"blaster-alt", WP_BLASTER, qtrue, 0},
	{"bowcaster-volley-1", WP_BOWCASTER, qfalse, 1},
	{"bowcaster-volley-3", WP_BOWCASTER, qfalse, 3},
	{"bowcaster-volley-5", WP_BOWCASTER, qfalse, 5},
	{"bowcaster-bounce", WP_BOWCASTER, qtrue, 0},
	{"repeater-bolt", WP_REPEATER, qfalse, 0},
	{"demp-bolt", WP_DEMP2, qfalse, 0},
	{"flechette-scatter", WP_FLECHETTE, qfalse, 0},
	{"disruptor-beam", WP_DISRUPTOR, qfalse, 0},
	{"disruptor-charged-beam-1", WP_DISRUPTOR, qtrue, 1},
	{"disruptor-charged-beam-2", WP_DISRUPTOR, qtrue, 2},
	{"disruptor-charged-beam-3", WP_DISRUPTOR, qtrue, 3},
	{"disruptor-charged-beam-4", WP_DISRUPTOR, qtrue, 4}
};

static struct {
	const jarCampaignShot_t *pool[ARRAY_LEN(campaignShots)];
	gitem_t *items[WP_NUM_WEAPONS];
	unsigned count, offset, stride;
	int trace;
} campaignFire;

static const char *CampaignShotSource(int weapon, qboolean alt)
{
	// Keep explosives, mine placement/detonation, ion pulses and guided
	// fire available for their authored uses. Never borrow a rocket lock.
	switch (weapon) {
	case WP_BRYAR_PISTOL: return alt ? "WP_BLASTER_PISTOL/alternate" : "WP_BLASTER_PISTOL/primary";
	case WP_BRYAR_OLD:    return alt ? "WP_BRYAR_PISTOL/alternate" : "WP_BRYAR_PISTOL/primary";
	case WP_BLASTER:      return alt ? "WP_BLASTER/alternate" : "WP_BLASTER/primary";
	case WP_BOWCASTER:    return alt ? "WP_BOWCASTER/alternate" : "WP_BOWCASTER/primary";
	case WP_DISRUPTOR:    return alt ? "WP_DISRUPTOR/alternate" : "WP_DISRUPTOR/primary";
	case WP_REPEATER:     return alt ? NULL : "WP_REPEATER/primary";
	case WP_DEMP2:        return alt ? NULL : "WP_DEMP2/primary";
	case WP_FLECHETTE:    return alt ? NULL : "WP_FLECHETTE/primary";
	default:              return NULL;
	}
}

static unsigned CampaignShotGCD(unsigned a, unsigned b)
{
	while (b) {
		const unsigned remainder = a % b;
		a = b;
		b = remainder;
	}
	return a;
}

void JAR_CampaignPrepareShots(void)
{
	const jarCampaignRandom_t *r = JAR_CampaignRandom();
	memset(&campaignFire, 0, sizeof(campaignFire));
	if (!r || !(r->flags & JAR_CR_SHOTS)) return;

	const int id = JAR_CP_MapId(JAR_CampaignMapName());
	if (id == JAR_CP_INVALID || (id >= JAR_CP_ACADEMY1 && id <= JAR_CP_ACADEMY6) ||
		id == JAR_CP_T1_INTER || id == JAR_CP_T2_DPRED ||
		id == JAR_CP_YAVIN1 || id == JAR_CP_YAVIN1B || id == JAR_CP_YAVIN2)
		return;

	// This runs after campaign save selection and before SaveRegisteredItems.
	// Late joiners receive all usable missile and beam resources in CS_ITEMS.
	for (int i = 1; i < bg_numItems && bg_itemlist[i].classname; ++i) {
		gitem_t *item = &bg_itemlist[i];
		if (item->giType == IT_WEAPON && CampaignShotSource(item->giTag, qfalse) &&
			VALIDSTRING(item->world_model[0]) && JAR_MP_WeaponAllowed(item))
			campaignFire.items[item->giTag] = item;
	}
	for (unsigned i = 0; i < ARRAY_LEN(campaignShots); ++i) {
		const jarCampaignShot_t *shot = &campaignShots[i];
		gitem_t *item = campaignFire.items[shot->weapon];
		if (!item) continue;
		if (!i || shot->weapon != campaignShots[i-1].weapon) RegisterItem(item);
		campaignFire.pool[campaignFire.count++] = shot;
	}
	const unsigned count = campaignFire.count;
	if (!count) return;
	if (r->mode) {
		// Match SP's all-projectiles-v2 permutation. One party sequence,
		// serialized in the save, traverses the entire enabled pool.
		campaignFire.offset = JAR_CR_Decision(r, "", 0, "all-projectiles-v2", "offset") % count;
		unsigned step = 1 + JAR_CR_Decision(r, "", 0, "all-projectiles-v2", "stride") % count;
		while (CampaignShotGCD(step, count) != 1) step = step == count ? 1 : step + 1;
		campaignFire.stride = step;
	}
	campaignFire.trace = trap->Cvar_VariableIntegerValue("developer") > 0;
	if (campaignFire.trace)
		trap->Print("Campaign shot catalog seed=%i mode=%i variants=%u\n", r->seed, r->mode, count);
}

static const jarCampaignShot_t *CampaignShot(const gentity_t *ent, qboolean alt)
{
	if (!campaignFire.count || !ent || !ent->inuse || !ent->client || ent->NPC ||
		ent->s.number < 0 || ent->s.number >= level.maxclients || ent->s.eType != ET_PLAYER ||
		ent->health <= 0 || ent->r.svFlags & SVF_BOT || ent->client->pers.connected != CON_CONNECTED ||
		ent->client->sess.sessionTeam == TEAM_SPECTATOR || ent->client->ewebIndex ||
		JAR_CampaignWaiting() || JAR_CampaignRestoring() || JAR_SceneActive() ||
		!JAR_LoadoutManaged(ent->s.number) || JAR_MP_ActorControlled(ent))
		return NULL;

	const playerState_t *ps = &ent->client->ps;
	const char *source = CampaignShotSource(ps->weapon, alt);
	if (!source || !campaignFire.items[ps->weapon] || ps->weapon != ent->s.weapon ||
		ps->pm_type != PM_NORMAL || ps->duelInProgress || ps->m_iVehicleNum || ps->emplacedIndex ||
		ps->eFlags2 & EF2_HELD_BY_MONSTER || (ps->weapon == WP_DISRUPTOR && alt && ps->zoomMode != 1) ||
		!G_HasFreeEntitySlots(JAR_MP_ENTITY_RESERVE + 8))
		return NULL;

	const jarCampaignRandom_t *r = JAR_CampaignRandom();
	if (!r || !(r->flags & JAR_CR_SHOTS)) return NULL;
	uint32_t sequence = 0;
	const jarCampaignShot_t *chosen = campaignFire.pool[0];
	if (r->mode) {
		sequence = JAR_CampaignNextShot();
		const unsigned count = campaignFire.count;
		chosen = campaignFire.pool[(campaignFire.offset + (sequence % count) * campaignFire.stride) % count];
	} else {
		const uint32_t key = JAR_CR_Decision(r, "", 0, "projectiles-v1", source);
		uint32_t best = JAR_CR_Score(key, chosen->name);
		for (unsigned i = 1; i < campaignFire.count; ++i) {
			const jarCampaignShot_t *candidate = campaignFire.pool[i];
			const uint32_t score = JAR_CR_Score(key, candidate->name);
			if (score > best || (score == best && strcmp(candidate->name, chosen->name) < 0)) {
				best = score;
				chosen = candidate;
			}
		}
	}
	if (campaignFire.trace)
		trap->Print("Campaign shot player=%i mode=%i sequence=%u source=%s chosen=%s\n",
			ent->s.number, r->mode, (unsigned)sequence, source, chosen->name);
	return chosen;
}
