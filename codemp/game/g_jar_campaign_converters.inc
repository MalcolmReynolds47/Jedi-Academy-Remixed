// SPDX-License-Identifier: GPL-2.0-only
// Story floor units sit on their authored base. MP's dropped, rechargeable
// stations have different bounds and game type restrictions.
static void JAR_ConverterStop(gentity_t *self) {
	self->s.loopSound = 0;
	self->nextthink = 0;
	self->think = NULL;
}

static void JAR_ConverterUse(gentity_t *self, gentity_t *other, gentity_t *player) {
	static const int pools[] = { AMMO_BLASTER, AMMO_POWERCELL, AMMO_METAL_BOLTS };
	playerState_t *ps;
	int amount, i;
	qboolean full = qtrue;
	const qboolean shield = !Q_stricmp(self->classname, "misc_shield_floor_unit");
	if (!player || !JAR_CampaignPlayer(player) || (self->flags & FL_INACTIVE) ||
		self->setTime > level.time || self->count <= 0) return;

	ps = &player->client->ps;
	amount = self->count < 4 ? self->count : 4;
	if (shield) {
		const int missing = 100 - ps->stats[STAT_ARMOR];
		if (missing <= 0) return;
		if (amount > missing) amount = missing;
		ps->stats[STAT_ARMOR] += amount;
		full = ps->stats[STAT_ARMOR] == 100;
	} else {
		// A single portion supplies all three energy weapons together.
		qboolean used = qfalse;
		for (i = 0; i < ARRAY_LEN(pools); ++i) {
			const int pool = pools[i], missing = ammoData[pool].max - ps->ammo[pool];
			if (missing <= 0) continue;
			used = qtrue;
			ps->ammo[pool] += missing < amount ? missing : amount;
			if (missing > amount) full = qfalse;
		}
		if (!used) return;
	}

	self->count -= amount;
	if (!self->count || full) {
		JAR_ConverterStop(self);
		self->setTime = level.time + 1000;
		if (!self->count) {
			self->s.frame = 1;
			G_Sound(self, CHAN_AUTO, G_SoundIndex(shield ?
				"sound/interface/shieldcon_empty" : "sound/interface/ammocon_empty"));
		} else {
			G_Sound(self, CHAN_AUTO, G_SoundIndex(shield ?
				"sound/interface/shieldcon_done" : "sound/interface/ammocon_done"));
		}
		return;
	}
	self->setTime = level.time + 100;
	self->s.loopSound = self->noise_index;
	self->think = JAR_ConverterStop;
	self->nextthink = level.time + 500;
}

static qboolean JAR_SpawnConverter(gentity_t *ent) {
	const qboolean shield = !Q_stricmp(ent->classname, "misc_shield_floor_unit");
	if ((!shield && Q_stricmp(ent->classname, "misc_ammo_floor_unit")) ||
		level.mBSPInstanceDepth || VALIDSTRING(ent->target) || VALIDSTRING(ent->targetname) ||
		VALIDSTRING(ent->behaviorSet[BSET_USE])) return qfalse;
	G_SpawnInt("count", "0", &ent->count);
	if (!ent->count) ent->count = 100 - 25 * Com_Clampi(0, 2, g_npcspskill.integer);
	JAR_CampaignModel(ent, shield ? "models/items/a_shield_converter.md3" : "models/items/a_pwr_converter.md3");
	ent->noise_index = G_SoundIndex(shield ? "sound/interface/shieldcon_run" : "sound/interface/ammocon_run");
	ent->s.eFlags |= EF_SHADER_ANIM;
	ent->r.svFlags |= SVF_PLAYER_USABLE;
	ent->r.contents = CONTENTS_SOLID;
	ent->clipmask = MASK_SOLID;
	ent->takedamage = qfalse;
	VectorSet(ent->r.mins, -16, -16, 0);
	VectorSet(ent->r.maxs, 16, 16, 32);
	ent->use = JAR_ConverterUse;
	trap->LinkEntity((sharedEntity_t *)ent);
	return qtrue;
}

qboolean JAR_CampaignFloorUnit(const gentity_t *ent) {
	return ent->use == JAR_ConverterUse && ent->count > 0;
}
