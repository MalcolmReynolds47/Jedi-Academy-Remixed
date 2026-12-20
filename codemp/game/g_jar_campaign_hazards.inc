// Native campaign destructibles, wired trip mines and moving beam hazards.
extern void CreateLaserTrap(gentity_t *laserTrap, vec3_t start, gentity_t *owner);
extern void laserTrapThink(gentity_t *ent);
extern void laserTrapExplode(gentity_t *ent);
extern void laserTrapDelayedExplode(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod);

static void JAR_GasJet(gentity_t *tank) {
	vec3_t spot;
	VectorCopy(tank->r.currentOrigin, spot);
	spot[2] += 50;
	G_PlayEffectID(G_EffectIndex("env/mini_gasjet"), spot, vec3_origin);
	tank->nextthink = level.time + Q_irand(12000, 28000);
}

static void JAR_GasPain(gentity_t *tank, gentity_t *attacker, int damage) {
	vec3_t spot;
	tank->pain = NULL;
	VectorCopy(tank->r.currentOrigin, spot);
	spot[2] += 46;
	G_PlayEffectID(G_EffectIndex("env/mini_flamejet"), spot, vec3_origin);
	spot[2] += 32;
	G_RadiusDamage(spot, tank, 32, 32, tank, NULL, MOD_UNKNOWN);
}

static void JAR_CrateDie(gentity_t *ent, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	vec3_t point;
	unsigned epoch = JAR_MP_EntityEpoch(ent->s.number);
	if (!ent->die) return;
	// Disable callbacks before splash or target activation can recurse.
	ent->die = NULL;
	ent->use = NULL;
	ent->pain = NULL;
	ent->think = NULL;
	ent->takedamage = qfalse;
	ent->nextthink = ent->health = ent->r.contents = 0;
	ent->s.eFlags |= EF_NODRAW;
	trap->UnlinkEntity((sharedEntity_t *)ent);
	VectorCopy(ent->r.currentOrigin, point);
	point[2] += ent->r.maxs[2] * 0.5f;
	G_PlayEffectID(G_EffectIndex("chunks/metalexplode"), point, vec3_origin);
	G_SoundAtLoc(point, CHAN_AUTO, G_SoundIndex("sound/weapons/explosions/cargoexplode.wav"));
	if (ent->splashDamage > 0 && ent->splashRadius > 0)
		G_RadiusDamage(point, attacker ? attacker : ent, ent->splashDamage, ent->splashRadius, ent, NULL, MOD_UNKNOWN);
	if (!ent->inuse || epoch != JAR_MP_EntityEpoch(ent->s.number)) return;
	if (VALIDSTRING(ent->target)) G_UseTargets(ent, attacker ? attacker : ent);
	if (ent->inuse && epoch == JAR_MP_EntityEpoch(ent->s.number)) G_FreeEntity(ent);
}

static void JAR_CrateUse(gentity_t *ent, gentity_t *other, gentity_t *activator) {
	if (!(ent->flags & FL_INACTIVE)) JAR_CrateDie(ent, other, activator, 0, MOD_UNKNOWN);
}

static void JAR_SpawnCrate(gentity_t *ent, qboolean gas) {
	float r = gas ? 4 : 24;
	JAR_CampaignModel(ent, gas ? "models/map_objects/imp_mine/tank.md3" :
		"models/map_objects/nar_shaddar/crate_xplode.md3");
	VectorSet(ent->r.mins, -r, -r, 0);
	VectorSet(ent->r.maxs, r, r, gas ? 40 : 64);
	ent->r.contents = CONTENTS_SOLID;
	if (ent->health <= 0) ent->health = gas ? 20 : 40;
	ent->maxHealth = ent->health;
	ent->s.shouldtarget = qtrue;
	ent->takedamage = qtrue;
	ent->die = JAR_CrateDie;
	ent->use = JAR_CrateUse;
	G_SpawnInt("splashDamage", gas ? "32" : "50", &ent->splashDamage);
	G_SpawnInt("splashRadius", gas ? "48" : "128", &ent->splashRadius);
	if (gas) {
		ent->pain = JAR_GasPain;
		ent->think = JAR_GasJet;
		ent->nextthink = level.time + Q_irand(12000, 28000);
	}
	trap->LinkEntity((sharedEntity_t *)ent);
}

static void JAR_MineExplode(gentity_t *mine) {
	unsigned epoch = JAR_MP_EntityEpoch(mine->s.number);
	mine->use = NULL;
	mine->die = NULL;
	mine->takedamage = qfalse;
	laserTrapExplode(mine);
	if (mine->inuse && epoch == JAR_MP_EntityEpoch(mine->s.number) && VALIDSTRING(mine->target))
		G_UseTargets(mine, mine);
}

static void JAR_MineDie(gentity_t *mine, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	if (mine->think == JAR_MineExplode) return;
	laserTrapDelayedExplode(mine, inflictor, attacker, damage, mod);
	mine->think = JAR_MineExplode;
}

static void JAR_MineThink(gentity_t *mine) {
	laserTrapThink(mine);
	mine->think = mine->think == laserTrapExplode ? JAR_MineExplode : JAR_MineThink;
}

static void JAR_MineToggle(gentity_t *mine, gentity_t *other, gentity_t *activator) {
	if (mine->think == JAR_MineExplode || (mine->flags & FL_INACTIVE)) return;
	if (mine->think == JAR_MineThink) {
		mine->s.eFlags &= ~EF_FIRING;
		mine->s.time = mine->nextthink = mine->s.loopSound = 0;
		mine->think = NULL;
	} else {
		mine->think = JAR_MineThink;
		mine->nextthink = level.time + FRAMETIME;
		mine->s.eFlags &= ~EF_NODRAW;
		mine->r.contents = CONTENTS_SHOTCLIP;
		mine->takedamage = qtrue;
	}
	trap->LinkEntity((sharedEntity_t *)mine);
}

static void JAR_SpawnMine(gentity_t *mine) {
	vec3_t forward, end, angles;
	trace_t tr;
	char *classname = mine->classname;
	AngleVectors(mine->s.angles, forward, NULL, NULL);
	VectorMA(mine->s.origin, 128, forward, end);
	trap->Trace(&tr, mine->s.origin, NULL, NULL, end, mine->s.number, MASK_SHOT, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || tr.fraction >= 1) {
		// A malformed placement shouldn't abort the map or block a mine counter.
		trap->Print("Campaign trip mine %d has no mounting surface, using its authored origin\n", mine->s.number);
		VectorCopy(mine->s.origin, tr.endpos);
		VectorNegate(forward, tr.plane.normal);
	}
	RegisterItem(BG_FindItemForWeapon(WP_TRIP_MINE));
	CreateLaserTrap(mine, tr.endpos, mine);
	mine->classname = classname;
	mine->s.genericenemyindex = 0;
	mine->r.ownerNum = ENTITYNUM_NONE;
	mine->count = 1;
	mine->health = 5;
	mine->r.contents = CONTENTS_SHOTCLIP;
	mine->takedamage = qtrue;
	mine->die = JAR_MineDie;
	mine->touch = NULL;
	mine->think = NULL;
	mine->nextthink = 0;
	mine->use = VALIDSTRING(mine->targetname) ? JAR_MineToggle : NULL;
	if (mine->spawnflags & 2) mine->r.svFlags |= SVF_BROADCAST;
	VectorSet(mine->r.mins, -3, -3, -3);
	VectorSet(mine->r.maxs, 3, 3, 3);
	VectorMA(tr.endpos, 0.5f, tr.plane.normal, tr.endpos);
	G_SetOrigin(mine, tr.endpos);
	VectorCopy(tr.plane.normal, mine->s.pos.trDelta);
	VectorCopy(tr.plane.normal, mine->movedir);
	VectorCopy(tr.plane.normal, mine->pos1);
	vectoangles(tr.plane.normal, angles);
	mine->s.apos.trType = TR_STATIONARY;
	VectorClear(mine->s.apos.trDelta);
	G_SetAngles(mine, angles);
	if (mine->use && (mine->spawnflags & 4)) {
		mine->s.eFlags |= EF_NODRAW;
		mine->r.contents = 0;
		mine->takedamage = qfalse;
	}
	if (!mine->use || (mine->spawnflags & 1)) JAR_MineToggle(mine, NULL, NULL);
	else trap->LinkEntity((sharedEntity_t *)mine);
}

static void JAR_BeamThink(gentity_t *beam) {
	vec3_t aim, dir;
	trace_t tr;
	int i;
	if ((beam->flags & FL_INACTIVE) || !JAR_DeviceTarget(beam, aim)) {
		trap->UnlinkEntity((sharedEntity_t *)beam);
		beam->nextthink = level.time + 250;
		return;
	}
	VectorSubtract(aim, beam->r.currentOrigin, dir);
	VectorNormalize(dir);
	trap->Trace(&tr, beam->r.currentOrigin, NULL, NULL, aim, beam->s.number, MASK_SHOT, qfalse, 0, 0);
	if (beam->spawnflags & 2) VectorCopy(aim, beam->s.origin2);
	else VectorCopy(tr.endpos, beam->s.origin2);
	// Reach both endpoints' visibility clusters, including moving targets.
	for (i = 0; i < 3; ++i) {
		float d = beam->s.origin2[i] - beam->r.currentOrigin[i];
		beam->r.mins[i] = fminf(0, d) - 4;
		beam->r.maxs[i] = fmaxf(0, d) + 4;
	}
	trap->LinkEntity((sharedEntity_t *)beam);
	beam->nextthink = level.time + 100;
	if (!(beam->spawnflags & 16) && tr.fraction < 1)
		G_PlayEffectID(beam->noise_index, tr.endpos, tr.plane.normal);
	if (tr.fraction < 1 && tr.entityNum >= 0 && tr.entityNum < ENTITYNUM_WORLD &&
		g_entities[tr.entityNum].takedamage && beam->damage > 0)
		G_Damage(&g_entities[tr.entityNum], beam, beam, dir, tr.endpos, beam->damage,
			(beam->spawnflags & 4) ? DAMAGE_NO_KNOCKBACK : 0, MOD_TARGET_LASER);
}

static void JAR_BeamUse(gentity_t *beam, gentity_t *other, gentity_t *activator) {
	if (beam->nextthink) {
		beam->nextthink = 0;
		trap->UnlinkEntity((sharedEntity_t *)beam);
	} else beam->nextthink = level.time + 1;
}

static void JAR_SpawnBeam(gentity_t *ent) {
	int damage;
	G_SetOrigin(ent, ent->s.origin);
	ent->s.eType = ET_BEAM;
	ent->think = JAR_BeamThink;
	ent->use = JAR_BeamUse;
	if (G_SpawnInt("damage", "0", &damage)) ent->damage = damage;
	if (!(ent->spawnflags & 16)) ent->noise_index = G_EffectIndex("env/targ_beam_impact");
	if (!(ent->spawnflags & 1)) ent->nextthink = level.time + 100;
}
