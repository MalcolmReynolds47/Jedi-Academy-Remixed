// Item stock, one-shot mission devices and shared campaign keys.
#include "jar_mp_controller.h"

static int jarSecrets, jarSecretTotal;

int JAR_CampaignSecretsFound(void) { return jarSecrets; }
void JAR_CampaignRestoreSecrets(int found) { jarSecrets = Com_Clampi(0, jarSecretTotal, found); }

static void JAR_CampaignSecret(gentity_t *self, gentity_t *other, gentity_t *activator) {
	int i;
	if (jarSecrets >= jarSecretTotal || (self->flags & FL_INACTIVE)) return;
	++jarSecrets;
	for (i = 0; i < level.maxclients; ++i) {
		if (JAR_CampaignPlayer(&g_entities[i]))
			G_Sound(&g_entities[i], CHAN_LOCAL, self->noise_index);
	}
	trap->SendServerCommand(-1, va("cp \"Secret area found (%d/%d)\"", jarSecrets, jarSecretTotal));
}

// A dropped key is shared mission inventory, never a normal weapon pickup.
// A key over a pit or an exhausted entity pool must not strand the party.
static void JAR_KeyGrant(gentity_t *player, const char *name) {
	if (!JAR_CampaignKey(name, 1)) return;
	if (player) G_Sound(player, CHAN_AUTO, G_SoundIndex("sound/weapons/key_pkup"));
	trap->SendServerCommand(-1, "cp \"Security key acquired\"");
}

static void JAR_KeyTouch(gentity_t *key, gentity_t *other, trace_t *trace) {
	if (!JAR_CampaignPlayer(other) || !key->touch) return;
	key->touch = NULL;
	JAR_KeyGrant(other, key->message);
	G_FreeEntity(key);
}

static void JAR_PanelUse(gentity_t *panel, gentity_t *other, gentity_t *activator) {
	if (!JAR_CampaignPlayer(activator) || (panel->flags & FL_INACTIVE) ||
		panel->painDebounceTime > level.time) return;
	panel->painDebounceTime = level.time + 850;
	if (VALIDSTRING(panel->message) && !JAR_CampaignKey(panel->message, -1)) {
		G_Sound(panel, CHAN_AUTO, G_SoundIndex("sound/movers/sec_panel_fail"));
		trap->SendServerCommand(activator->s.number, "cp \"Security key required\"");
		if (VALIDSTRING(panel->target2)) G_UseTargets2(panel, activator, panel->target2);
		return;
	}
	panel->r.svFlags &= ~SVF_PLAYER_USABLE;
	panel->use = NULL;
	G_Sound(panel, CHAN_AUTO, G_SoundIndex("sound/movers/sec_panel_pass"));
	G_UseTargets(panel, activator);
}

void JAR_CampaignDropKey(gentity_t *actor) {
	gentity_t *key, *panel = NULL;
	char *name;
	vec3_t start, end, mins = {-4,-4,-3}, maxs = {4,4,3};
	trace_t tr;
	if (!JAR_CampaignActive() || !actor || !actor->NPC || !VALIDSTRING(actor->message)) return;
	name = actor->message;
	while ((panel = G_Find(panel, FOFS(classname), "misc_security_panel")) != NULL) {
		if (panel->use == JAR_PanelUse && VALIDSTRING(panel->message) && !Q_stricmp(name, panel->message)) break;
	}
	if (!panel) return;
	actor->message = NULL;
	VectorCopy(actor->r.currentOrigin, start);
	start[2] += 8;
	VectorCopy(start, end);
	end[2] -= 512;
	trap->Trace(&tr, start, mins, maxs, end, actor->s.number, MASK_SOLID, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || (tr.surfaceFlags & SURF_SKY) ||
		(trap->PointContents(tr.endpos, actor->s.number) & (CONTENTS_LAVA | CONTENTS_SLIME | CONTENTS_NODROP)) ||
		!(key = G_TrySpawn())) {
		JAR_KeyGrant(JAR_CampaignLeader(), name);
		return;
	}
	key->classname = "campaign_security_key";
	key->message = name;
	key->touch = JAR_KeyTouch;
	key->r.contents = CONTENTS_TRIGGER;
	VectorSet(key->r.mins, -16, -16, -10);
	VectorSet(key->r.maxs, 16, 16, 20);
	tr.endpos[2] += 3;
	VectorCopy(tr.endpos, key->s.origin);
	JAR_CampaignModel(key, "models/items/key.md3");
	trap->LinkEntity((sharedEntity_t *)key);
}

static void JAR_SpawnPanel(gentity_t *ent) {
	JAR_CampaignModel(ent, "models/map_objects/kejim/sec_panel.md3");
	VectorSet(ent->r.mins, -8, -8, -8);
	VectorSet(ent->r.maxs, 8, 8, 8);
	ent->r.contents = CONTENTS_SOLID;
	ent->r.svFlags |= SVF_PLAYER_USABLE;
	if (ent->spawnflags & 128) ent->flags |= FL_INACTIVE;
	ent->use = JAR_PanelUse;
	G_ModelIndex("models/items/key.md3");
	G_SoundIndex("sound/weapons/key_pkup");
	trap->LinkEntity((sharedEntity_t *)ent);
}

static void JAR_RackStock(gentity_t *rack, const char *name, int count, float right, float height) {
	gitem_t *item = BG_FindItem(name);
	gentity_t *pickup;
	vec3_t side, pos, angles;
	qboolean weapon, medpack, sharedRifle;
	if (!item || !(pickup = G_TrySpawn())) return;
	weapon = item->giType == IT_WEAPON;
	medpack = item->giType == IT_HEALTH;
	pickup->item = item;
	pickup->classname = item->classname;
	pickup->count = count;
	// Dosuun starts everyone unarmed. One touch overlaps all three E-11s.
	// Use normal weapon-stay rules so each teammate gets one rifle and a
	// fourth or late player can still take one from this rack.
	sharedRifle = weapon && item->giTag == WP_BLASTER && rack->spawnflags == 1 &&
		level.maxclients > 1 && !Q_stricmp(level.mapname, "maps/t2_dpred.bsp");
	if (sharedRifle) pickup->wait = 1;
	else pickup->flags = FL_DROPPED_ITEM;
	pickup->s.eType = ET_ITEM;
	pickup->s.modelindex = (int)(item - bg_itemlist);
	pickup->s.modelindex2 = medpack ? G_ModelIndex(JAR_MP_CARGO_DROP_MODEL) : 1;
	if (weapon && !sharedRifle) pickup->s.eFlags |= EF_DROPPEDWEAPON;
	pickup->s.generic1 = JAR_MP_RACK_ITEM_TAG;
	pickup->s.otherEntityNum = rack->s.number;
	pickup->s.groundEntityNum = ENTITYNUM_WORLD;
	pickup->r.contents = CONTENTS_TRIGGER;
	pickup->touch = Touch_Item;
	pickup->physicsBounce = 0.1f;
	VectorSet(pickup->r.mins, -8, -8, -3);
	VectorSet(pickup->r.maxs, 8, 8, 16);
	RegisterItem(item);
	AngleVectors(rack->s.angles, NULL, side, NULL);
	VectorMA(rack->r.currentOrigin, right, side, pos);
	pos[2] += height;
	VectorSet(angles, weapon ? -75 : 0, rack->s.angles[YAW] + (weapon ? 180 : 90), 0);
	VectorCopy(pos, pickup->s.origin);
	G_SetOrigin(pickup, pos);
	G_SetAngles(pickup, angles);
	trap->LinkEntity((sharedEntity_t *)pickup);
}

static void JAR_SpawnRack(gentity_t *ent, qboolean ammo) {
	static const struct {
		int flag;
		const char *ammo, *gun;
		int ammoCount, gunCount;
		float height;
	} slots[] = {
		{1, "ammo_blaster", "weapon_blaster", 25, 15, 23},
		{2, "ammo_metallic_bolts", "weapon_repeater", 100, 100, 24.5f},
		{32, "ammo_powercell", NULL, 100, 0, 0},
		{4, "ammo_rockets", "weapon_rocket_launcher", 4, 4, 25.5f}
	};
	int ids[4], n = 0, gun = -1, flags = ent->spawnflags, i, s;
	vec3_t forward, right;
	float half = ammo ? 14.0f : 16.0f;
	JAR_CampaignModel(ent, ammo ? "models/map_objects/kejim/weaponsrung.md3" :
		"models/map_objects/kejim/weaponsrack.md3");
	if (!G_SpawnVector("mins", "0 0 0", ent->r.mins) ||
		!G_SpawnVector("maxs", "0 0 0", ent->r.maxs)) {
		AngleVectors(ent->s.angles, forward, right, NULL);
		for (i = 0; i < 2; ++i) {
			ent->r.maxs[i] = fabsf(forward[i]) * 6.5f + fabsf(right[i]) * half;
			ent->r.mins[i] = -ent->r.maxs[i];
		}
		ent->r.mins[2] = 0;
		ent->r.maxs[2] = 47;
	}
	ent->r.contents = CONTENTS_SOLID;
	trap->LinkEntity((sharedEntity_t *)ent);
	if (!(flags & (ammo ? 39 : 7))) flags |= 1;
	for (i = 0; i < ARRAY_LEN(slots); ++i) {
		if (!(flags & slots[i].flag) || (!ammo && !slots[i].gun)) continue;
		if (gun < 0 && slots[i].gun) gun = i;
		ids[n++] = i;
	}
	if (!ammo || !(flags & 64)) while (n && n < 3) { ids[n] = ids[0]; ++n; }
	for (i = 0; i < n && i < 3; ++i) {
		s = ids[i];
		if (ammo) JAR_RackStock(ent, slots[s].ammo, slots[s].ammoCount, (i - 1) * 8.0f, 7);
		else JAR_RackStock(ent, slots[s].gun, slots[s].gunCount, (i - 1) * 9.0f, slots[s].height);
	}
	if (ammo && (flags & 8) && gun >= 0)
		JAR_RackStock(ent, slots[gun].gun, slots[gun].gunCount, 7, slots[gun].height + 2.5f);
	if (ammo && (flags & 16)) JAR_RackStock(ent, "item_medpak_instant", 20, -6, 24);
}

static void JAR_WedgeAnimate(gentity_t *self) {
	if (!Q_stricmp(self->classname, "misc_model_beacon")) {
		if (++self->s.frame > 60) self->s.frame = 31;
		if (self->s.frame >= 30) self->s.loopSound = self->noise_index;
	} else if (++self->s.frame >= 8) {
		self->think = NULL;
		return;
	}
	self->nextthink = level.time + 50;
}

static void JAR_WedgeUse(gentity_t *self, gentity_t *other, gentity_t *activator) {
	qboolean bomb = !Q_stricmp(self->classname, "misc_model_bomb_planted");
	if (self->flags & FL_INACTIVE) return;
	if (bomb && !self->count) return;
	if (self->count == 1) {
		self->count = self->s.loopSound = 0;
		if (bomb) {
			self->r.svFlags &= ~SVF_PLAYER_USABLE;
			self->use = NULL;
			self->s.frame = 0;
			self->think = JAR_WedgeAnimate;
			self->nextthink = level.time + 50;
			G_Sound(self, CHAN_AUTO, G_SoundIndex("sound/weapons/overchargeend"));
			G_UseTargets(self, activator);
			return;
		}
		self->s.eFlags |= EF_NODRAW;
		self->r.contents = self->nextthink = 0;
		self->think = NULL;
	} else {
		self->s.eFlags &= ~EF_NODRAW;
		self->r.contents = CONTENTS_SOLID;
		self->count = 1;
		self->s.frame = 0;
		if (bomb) {
			self->r.svFlags |= SVF_PLAYER_USABLE;
			self->s.loopSound = self->noise_index;
		} else {
			self->think = JAR_WedgeAnimate;
			self->nextthink = level.time + 50;
		}
	}
	trap->LinkEntity((sharedEntity_t *)self);
}

static void JAR_SpawnWedge(gentity_t *ent, qboolean bomb) {
	int sight;
	JAR_CampaignModel(ent, bomb ? "models/map_objects/factory/bomb_new_deact.md3" :
		"models/map_objects/wedge/beacon.md3");
	VectorSet(ent->r.mins, -16, -16, 0);
	VectorSet(ent->r.maxs, 16, 16, bomb ? 70 : 24);
	ent->noise_index = G_SoundIndex("sound/interface/ammocon_run");
	ent->use = JAR_WedgeUse;
	ent->count = bomb ? 2 : 0;
	ent->s.eFlags |= EF_NODRAW;
	if (G_SpawnInt("forcevisible", "0", &sight) && sight) {
		ent->r.svFlags |= SVF_BROADCAST;
		ent->s.shouldtarget = qtrue;
	}
	if (VALIDSTRING(ent->targetname)) trap->LinkEntity((sharedEntity_t *)ent);
	else JAR_WedgeUse(ent, NULL, NULL);
}
