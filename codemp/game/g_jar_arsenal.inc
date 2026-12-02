// Server-side firing behavior for the multiplayer sandbox weapons.
// The inventory ID identifies the gun; missiles use native trail and impact IDs.
static gentity_t *ArsenalBolt(gentity_t *owner, vec3_t origin, const vec3_t direction,
                             int speed, int presentation, qboolean alternateFX, int damage, int mod)
{
	gentity_t *bolt = G_TryCreateMissile(origin, direction, speed, 4500, owner, alternateFX);
	if (!bolt) return NULL;
	bolt->classname = "jar_arsenal_bolt";
	bolt->s.weapon = presentation;
	bolt->damage = damage;
	bolt->methodOfDeath = mod;
	bolt->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
	bolt->dflags = DAMAGE_DEATH_KNOCKBACK;
	return bolt;
}

static void ArsenalPrism(gentity_t *owner, qboolean converge)
{
	vec3_t focus;
	VectorMA(muzzle, 480, forward, focus);
	for (int side = -1; side <= 1; ++side) {
		vec3_t origin, direction;
		VectorCopy(muzzle, origin);
		if (converge) {
			VectorMA(origin, side * 18, vright, origin);
			WP_TraceSetStart(owner, origin, vec3_origin, vec3_origin);
			VectorSubtract(focus, origin, direction);
		} else {
			VectorMA(forward, side * 0.16f, vright, direction);
		}
		VectorNormalize(direction);
		ArsenalBolt(owner, origin, direction, 1500, WP_BOWCASTER, qfalse, 12, MOD_BOWCASTER);
	}
}

static void ArsenalBloomBurst(gentity_t *seed)
{
	gentity_t *owner = seed->parent;
	// Native NPCs have a client state but no network connection. The entity
	// generation protects their slots, including reuse between firing and burst.
	if (!owner || !owner->inuse || !owner->client || owner->s.number != seed->r.ownerNum ||
	    JAR_MP_EntityEpoch(owner->s.number) != (unsigned)seed->genericValue2 ||
	    (owner->s.number < MAX_CLIENTS
	        ? (owner->client->pers.connected != CON_CONNECTED ||
	           owner->client->pers.enterTime != seed->genericValue1)
	        : (!owner->NPC || owner->s.eType != ET_NPC))) {
		G_FreeEntity(seed);
		return;
	}
	vec3_t axis, right, vertical;
	VectorCopy(seed->s.pos.trDelta, axis);
	VectorNormalize(axis);
	MakeNormalVectors(axis, right, vertical);
	for (int i = 0; i < 8; ++i) {
		float angle = i * (2.0f * M_PI / 8.0f);
		vec3_t direction;
		VectorMA(axis, 0.65f * cosf(angle), right, direction);
		VectorMA(direction, 0.65f * sinf(angle), vertical, direction);
		VectorNormalize(direction);
		ArsenalBolt(owner, seed->r.currentOrigin, direction, 1250, WP_FLECHETTE, qfalse, 12, MOD_FLECHETTE);
	}
	G_ExplodeMissile(seed);
}

static void ArsenalBeam(int weapon, vec3_t from, vec3_t to)
{
	gentity_t *beam = G_TryMissileEvent(to, EV_DISRUPTOR_MAIN_SHOT);
	if (beam) {
		beam->s.weapon = weapon;
		VectorCopy(from, beam->s.origin2);
	}
}

static void ArsenalTrace(gentity_t *owner, float distance, trace_t *hit)
{
	vec3_t end;
	VectorMA(muzzle, distance, forward, end);
	trap->Trace(hit, muzzle, NULL, NULL, end, owner->s.number, MASK_SHOT, qfalse, 0, 0);
}

// Acquire one fresh, visible actor for the next link. Continue through the
// last impact position, even when that target was destroyed by its hit.
static int ArsenalNextLink(gentity_t *owner, const int *visited, int count, vec3_t from, vec3_t to)
{
	const float reach = 192.0f;
	float nearest = reach * reach;
	int nearby[128], best = ENTITYNUM_NONE;
	vec3_t mins, maxs;
	for (int i = 0; i < 3; ++i) {
		mins[i] = from[i] - reach;
		maxs[i] = from[i] + reach;
	}
	int found = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	for (int i = 0; i < found; ++i) {
		gentity_t *target = &g_entities[nearby[i]];
		if (target == owner || !target->inuse || !target->client || target->health <= 0 ||
		    !target->takedamage || (!g_friendlyFire.integer && OnSameTeam(owner, target))) continue;
		int j;
		for (j = 0; j < count; ++j) {
			if (visited[j] == nearby[i]) break;
		}
		if (j != count) continue;
		float d = DistanceSquared(from, target->r.currentOrigin);
		if (d >= nearest) continue;
		trace_t sight;
		trap->Trace(&sight, from, NULL, NULL, target->r.currentOrigin, visited[count-1], MASK_SHOT, qfalse, 0, 0);
		if (sight.entityNum != nearby[i] && sight.fraction < 1.0f) continue;
		best = nearby[i];
		nearest = d;
		VectorCopy(target->r.currentOrigin, to);
	}
	return best;
}

static void ArsenalArc(gentity_t *owner, qboolean focused)
{
	trace_t hit;
	vec3_t from, to;
	int visited[3];
	ArsenalTrace(owner, focused ? 2048 : 1024, &hit);
	VectorCopy(muzzle, from);
	VectorCopy(hit.endpos, to);
	int targetNum = hit.entityNum;
	for (int i = 0; i < (focused ? 1 : 3); ++i) {
		ArsenalBeam(WP_ARC_RELAY, from, to);
		if (targetNum >= ENTITYNUM_WORLD) break;
		gentity_t *target = &g_entities[targetNum];
		if (!target->inuse || !target->takedamage ||
		    (target->client && !g_friendlyFire.integer && OnSameTeam(owner, target))) break;
		vec3_t direction;
		VectorSubtract(to, from, direction);
		VectorNormalize(direction);
		visited[i] = targetNum;
		VectorCopy(to, from);
		G_Damage(target, owner, owner, direction, to, focused ? 40 : 28 - i * 6, DAMAGE_NORMAL, MOD_DEMP2);
		if (focused || i + 1 == ARRAY_LEN(visited)) break;
		targetNum = ArsenalNextLink(owner, visited, i + 1, from, to);
		if (targetNum == ENTITYNUM_NONE) break;
	}
}

static void ArsenalVector(gentity_t *owner, qboolean pull)
{
	trace_t hit;
	vec3_t impulse;
	ArsenalTrace(owner, 740, &hit);
	ArsenalBeam(WP_VECTOR_DRIVER, muzzle, hit.endpos);
	if (hit.fraction == 1 || hit.startsolid || (hit.surfaceFlags & SURF_NOIMPACT)) return;
	VectorScale(forward, pull ? -1.0f : 1.0f, impulse);
	if (hit.entityNum < ENTITYNUM_WORLD && g_entities[hit.entityNum].takedamage) {
		G_Damage(&g_entities[hit.entityNum], owner, owner, impulse, hit.endpos, 32, DAMAGE_NORMAL, MOD_CONC_ALT);
	} else {
		// A fixed surface takes the reaction impulse instead. Limit repeated
		// acceleration along this line, preserving existing lateral motion.
		float speed = -DotProduct(owner->client->ps.velocity, impulse);
		float boost = Com_Clamp(0.0f, 340.0f, 700.0f - speed);
		VectorMA(owner->client->ps.velocity, -boost, impulse, owner->client->ps.velocity);
	}
}

static void ArsenalFire(gentity_t *owner, qboolean alt)
{
	gentity_t *shot;
	WP_TraceSetStart(owner, muzzle, vec3_origin, vec3_origin);
	switch (owner->s.weapon) {
	case WP_PRISM_CARBINE:
		ArsenalPrism(owner, alt);
		break;
	case WP_BANKSHOT_PISTOL:
		shot = ArsenalBolt(owner, muzzle, forward, alt ? 980 : 1600, WP_BRYAR_PISTOL, qfalse, alt ? 35 : 18, MOD_BRYAR_PISTOL);
		if (shot) {
			shot->flags |= FL_BOUNCE;
			shot->bounceCount = alt ? 5 : 1;
		}
		break;
	case WP_BLOOM_LAUNCHER:
		shot = ArsenalBolt(owner, muzzle, forward, 780, WP_FLECHETTE, qfalse, 34, MOD_FLECHETTE);
		if (shot) {
			shot->think = ArsenalBloomBurst;
			shot->nextthink = level.time + (alt ? 720 : 230);
			shot->genericValue1 = owner->client->pers.enterTime;
			shot->genericValue2 = (int)JAR_MP_EntityEpoch(owner->s.number);
		}
		break;
	case WP_ARC_RELAY:
		ArsenalArc(owner, alt);
		break;
	case WP_VECTOR_DRIVER:
		ArsenalVector(owner, alt);
		break;
	case WP_PORTABLE_EMPLACED:
		if (alt) {
			shot = ArsenalBolt(owner, muzzle, forward, 1100, WP_REPEATER, qtrue, 42, MOD_REPEATER_ALT);
			if (shot) {
				shot->s.pos.trType = TR_GRAVITY;
				shot->s.pos.trDelta[2] += 100;
				shot->splashDamage = 35;
				shot->splashRadius = 88;
				shot->splashMethodOfDeath = MOD_REPEATER_ALT_SPLASH;
			}
		} else {
			ArsenalBolt(owner, muzzle, forward, 1900, WP_TURRET, qfalse, 28, MOD_REPEATER);
		}
		break;
	case WP_PORTABLE_TURRET:
		if (alt) {
			for (int side = -1; side <= 1; side += 2) {
				vec3_t emitter;
				VectorMA(muzzle, side * 7, vright, emitter);
				WP_TraceSetStart(owner, emitter, vec3_origin, vec3_origin);
				ArsenalBolt(owner, emitter, forward, 2150, WP_TURRET, qfalse, 16, MOD_SENTRY);
			}
		} else {
			ArsenalBolt(owner, muzzle, forward, 2350, WP_TURRET, qfalse, 17, MOD_SENTRY);
		}
		break;
	case WP_GRAVITY_MORTAR:
		shot = ArsenalBolt(owner, muzzle, forward, alt ? 720 : 920, WP_REPEATER, qtrue, 48, MOD_REPEATER_ALT);
		if (shot) {
			shot->s.pos.trType = TR_GRAVITY;
			shot->s.pos.trDelta[2] += alt ? 110 : 260;
			shot->splashDamage = 45;
			shot->splashRadius = 115;
			shot->splashMethodOfDeath = MOD_REPEATER_ALT_SPLASH;
			shot->think = G_ExplodeMissile;
			shot->nextthink = level.time + (alt ? 1250 : 3200);
			if (alt) {
				shot->flags |= FL_BOUNCE_HALF;
				shot->bounceCount = 4;
			}
		}
		break;
	}
}
