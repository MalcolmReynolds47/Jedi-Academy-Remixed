// SPDX-License-Identifier: GPL-2.0-only
// Authored campaign mission props. Keep map callbacks on the original entity
// so ICARUS, targeting and saved references continue using the same identity.

static qboolean JAR_MapShip(const gentity_t *ent, const char *model) {
	return ent->model && !Q_stricmp(ent->model, model) && ent->splashDamage > 0;
}

static void JAR_MapBolt(gentity_t *ship, vec3_t start, vec3_t dir, qboolean bomb) {
	gentity_t *shot = G_TryCreateMissile(start, dir, bomb ? 300 : 3000, 10000, ship, qfalse);
	if (!shot) return;
	shot->classname = bomb ? "campaign_bomb" : "campaign_bolt";
	shot->s.weapon = bomb ? WP_THERMAL : WP_TURRET;
	shot->methodOfDeath = bomb ? MOD_THERMAL : MOD_TURBLAST;
	shot->damage = bomb ? 50 : 30;
	shot->dflags = DAMAGE_NO_KNOCKBACK;
	shot->clipmask = MASK_SHOT;
	shot->passThroughNum = ship->s.number + 1;
	shot->bounceCount = 0;
	if (bomb) {
		shot->s.pos.trType = TR_GRAVITY;
		shot->splashDamage = 100;
		shot->splashRadius = 192;
		shot->splashMethodOfDeath = MOD_THERMAL_SPLASH;
		shot->think = G_ExplodeMissile;
	}
}

static void JAR_MapBomber(gentity_t *self) {
	vec3_t dir, start;
	int i;
	if (!self->takedamage || self->health <= 0) return;
	self->nextthink = level.time + FRAMETIME;
	if (self->attackDebounceTime > level.time || JAR_SceneActive() ||
		(self->s.eFlags & EF_NODRAW) || (self->flags & FL_INACTIVE)) return;
	for (i=0; i<level.maxclients; ++i) {
		gentity_t *p = g_entities+i;
		if (!JAR_CampaignPlayer(p) ||
			DistanceSquared(p->r.currentOrigin, self->r.currentOrigin) >= 1600.0f * 1600.0f) continue;
		// The authored ROFF owns movement. Only emit ordnance here.
		AngleVectors(self->r.currentAngles, dir, NULL, NULL);
		VectorCopy(self->r.currentOrigin, start);
		start[2] -= 30;
		JAR_MapBolt(self, start, dir, qtrue);
		self->attackDebounceTime = level.time + 1000;
		return;
	}
}

static void JAR_MapPain(gentity_t *self, gentity_t *attacker, int damage) {
	unsigned epoch = JAR_MP_EntityEpoch(self->s.number);
	if (self->health <= 0) return;
	if (VALIDSTRING(self->paintarget))
		G_UseTargets2(self, attacker, self->paintarget);
	if (!self->inuse || epoch != JAR_MP_EntityEpoch(self->s.number)) return;
	G_ActivateBehavior(self, BSET_PAIN);
}

static void JAR_MapSwitchPain(gentity_t *self, gentity_t *attacker, int damage) {
	if (self->flags & FL_INACTIVE) return;
	if (VALIDSTRING(self->paintarget))
		G_UseTargets2(self, attacker, self->paintarget);
}

static void JAR_MapDie(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	unsigned epoch = JAR_MP_EntityEpoch(self->s.number);
	vec3_t point, up = {0,0,1};
	qboolean ship;
	if (self->die != JAR_MapDie) return;
	// Disable damage and use before target dispatch and splash. Some fields
	// share counters and several bombs can take splash in the same frame.
	self->die = NULL;
	self->use = NULL;
	self->pain = NULL;
	self->takedamage = qfalse;
	self->health = self->s.loopSound = self->s.frame = 0;
	self->s.userInt1 = 0;
	self->r.svFlags &= ~SVF_PLAYER_USABLE;
	if (self->think == JAR_MapBomber) {
		self->think = NULL;
		self->nextthink = 0;
	}
	VectorCopy(self->r.currentOrigin, point);
	point[2] += (self->r.mins[2] + self->r.maxs[2]) * 0.5f;
	if (!(self->spawnflags & 4)) {
		self->s.solid = self->r.contents = self->clipmask = 0;
	}
	if (self->s.modelindex2 > 0) {
		self->s.modelindex = self->s.modelindex2;
		self->s.modelindex2 = 0;
	} else {
		self->s.eFlags |= EF_NODRAW;
		self->r.svFlags |= SVF_NOCLIENT;
	}
	trap->LinkEntity((sharedEntity_t *)self);
	if (VALIDSTRING(self->target)) G_UseTargets(self, attacker ? attacker : self);
	if (!self->inuse || epoch != JAR_MP_EntityEpoch(self->s.number)) return;
	if (self->spawnflags & 2048) return;
	ship = JAR_MapShip(self,"models/map_objects/ships/tie_fighter.md3") ||
		JAR_MapShip(self,"models/map_objects/ships/tie_bomber.md3");
	G_PlayEffectID(G_EffectIndex(ship ? "explosions/fighter_explosion2" : "chunks/metalexplode"), point, up);
	G_SoundAtLoc(point, CHAN_AUTO, G_SoundIndex(ship ? "sound/weapons/tie_fighter/TIEexplode.wav" :
		"sound/weapons/explosions/cargoexplode.wav"));
	if (self->splashDamage > 0 && self->splashRadius > 0)
		G_RadiusDamage(point, attacker ? attacker : self, self->splashDamage, self->splashRadius, self, NULL, MOD_UNKNOWN);
}

static void JAR_MapUse(gentity_t *self, gentity_t *other, gentity_t *activator) {
	unsigned epoch = JAR_MP_EntityEpoch(self->s.number);
	if (!self->use || (self->flags & FL_INACTIVE)) return;
	// The Byss wave script fires both guns by using each moving TIE.
	if (JAR_MapShip(self,"models/map_objects/ships/tie_fighter.md3")) {
		vec3_t dir, right, start;
		int side;
		if (self->health <= 0) return;
		AngleVectors(self->r.currentAngles, dir, right, NULL);
		for (side = -1; side <= 1; side += 2) {
			VectorMA(self->r.currentOrigin, side * 15.0f, right, start);
			start[2] -= 30;
			JAR_MapBolt(self, start, dir, qfalse);
		}
		return;
	}
	if (!self->count && (self->spawnflags & 4096)) {
		self->count = 1;
		self->r.svFlags &= ~SVF_NOCLIENT;
		self->s.eFlags &= ~EF_NODRAW;
		self->r.contents = self->genericValue8;
		trap->LinkEntity((sharedEntity_t *)self);
	}
	G_ActivateBehavior(self, BSET_USE);
	if (!self->inuse || epoch != JAR_MP_EntityEpoch(self->s.number)) return;
	if (!(self->spawnflags & 64))
		JAR_MapDie(self, other, activator, self->health, MOD_UNKNOWN);
}

static void JAR_MapModel(gentity_t *e) {
	int i;
	vec3_t scale;
	float uniform;
	const qboolean bomber = e->model && !Q_stricmp(e->model,"models/map_objects/ships/tie_bomber.md3");
	// MP otherwise defaults every one of these to a 32-unit cube. Read
	// the authored local bounds before the native gravity / drop trace.
	G_SpawnVector("mins", "-16 -16 -16", e->r.mins);
	G_SpawnVector("maxs", "16 16 16", e->r.maxs);
	if (bomber) {
		VectorSet(e->r.mins,-80,-80,-80);
		VectorSet(e->r.maxs,80,80,80);
	}
	if (!G_SpawnVector("modelscale_vec","1 1 1",scale)) {
		G_SpawnFloat("modelscale","1",&uniform);
		VectorSet(scale, uniform, uniform, uniform);
	}
	for (i=0; i<3; ++i) {
		if (scale[i] <= 0 || scale[i] > 64) scale[i] = 1;
		if (i == 2) e->s.origin[2] += e->r.mins[2] * (1 - scale[2]);
		e->r.mins[i] *= scale[i];
		e->r.maxs[i] *= scale[i];
	}
	SP_misc_model_breakable(e);
	if (!e->inuse) return;
	if (scale[0] != 1 || scale[1] != 1 || scale[2] != 1) {
		e->s.userInt2 = 1;
		VectorCopy(scale,e->s.origin2);
	}
	G_SpawnInt("splashDamage","0",&e->splashDamage);
	G_SpawnInt("splashRadius","0",&e->splashRadius);
	e->use = JAR_MapUse;
	e->die = JAR_MapDie;
	e->count = 1;
	if (e->health > 0) {
		e->takedamage = qtrue;
		e->pain = JAR_MapPain;
		// The eight fuel tanks are the campaign props with
		// a retail damage variant. Do not register speculative filenames.
		if (!(e->spawnflags & 8) && !Q_stricmp(e->model, "models/map_objects/factory/emod_big.md3"))
			e->s.modelindex2 = G_ModelIndex("models/map_objects/factory/emod_big_d1.md3");
	}
	if ((e->spawnflags & 128) && !e->r.contents && e->behaviorSet[BSET_USE])
		e->r.contents = CONTENTS_ITEM;
	if (e->spawnflags & 4096) {
		e->genericValue8 = e->r.contents;
		e->s.solid = e->r.contents = e->clipmask = e->count = 0;
		e->r.svFlags |= SVF_NOCLIENT;
		e->s.eFlags |= EF_NODRAW;
	}
	if (bomber && e->health > 0) {
		e->flags |= FL_DMG_BY_HEAVY_WEAP_ONLY;
		e->think = JAR_MapBomber;
		e->nextthink = level.time + FRAMETIME;
		e->attackDebounceTime = level.time + 1000;
	}
	trap->LinkEntity((sharedEntity_t *)e);
}
