// SPDX-License-Identifier: GPL-2.0-only
// Server-owned campaign encounters. Use the mission's roles, since the
// very same NPC definitions also play allies and non-combat doubles.
qboolean JAR_CampaignIsBoss(const gentity_t *actor)
{
	static const struct { int mission; const char *role; } roles[] = {
		{JAR_CP_HOTH3, "npc_alora"},
		{JAR_CP_T2_DPRED, "rax1"}, {JAR_CP_T2_DPRED, "rax2"}, {JAR_CP_T2_DPRED, "npc_rax"},
		// The first creature comes off the lift. Its replacement spawner
		// gives later creatures a different target name.
		{JAR_CP_T2_RANCOR, "npc_rancor1"}, {JAR_CP_T2_RANCOR, "the_rancor"},
		{JAR_CP_VJUN3, "rosh"}, {JAR_CP_VJUN3, "vil_kothos"}, {JAR_CP_VJUN3, "dasariah_kothos"},
		{JAR_CP_T3_BOUNTY, "bobafett"}, {JAR_CP_T3_STAMP, "beast"},
		{JAR_CP_TASPIR2, "npc_alorals3"}, {JAR_CP_TASPIR2, "npc_alorachoice1"},
		{JAR_CP_KOR2, "npc_tavion_firstboss_LS"}, {JAR_CP_KOR2, "npc_tavion_firstboss_DS"},
		{JAR_CP_KOR2, "boss_kyle"}, {JAR_CP_KOR2, "tavion_ragnos"}
	};
	int i;
	if (!actor || !actor->NPC || !actor->client || !JAR_CampaignActor(actor) ||
		!VALIDSTRING(actor->targetname))
		return qfalse;
	for (i = 0; i < ARRAY_LEN(roles); ++i)
		if (story.current == roles[i].mission && !Q_stricmp(actor->targetname, roles[i].role))
			return qtrue;
	return qfalse;
}

int JAR_CampaignScaleHit(gentity_t *target, gentity_t *attacker, int damage, int flags)
{
	if (!story.active || !target || !Playing(target->s.number) || (flags & DAMAGE_NO_PROTECTION) ||
		JAR_SceneActive() || !JAR_CampaignIsBoss(attacker))
		return damage;
	return CampaignBossDamage(damage, PartySize());
}

static void CampaignScaleBoss(gentity_t *actor, jarEncounter_t *fight, int players)
{
	gclient_t *client = actor->client;
	int previous = client->ps.stats[STAT_MAX_HEALTH];
	int maximum = CampaignBossMaximum(fight, players, previous, &actor->health);
	// The dark finale's Kyle uses an ally .npc definition. Apply the
	// duel allegiance after the camera releases him, including old saves.
	if (story.current == JAR_CP_KOR2 && client->NPC_class == CLASS_KYLE &&
		!Q_stricmp(actor->targetname, "boss_kyle")) {
		if (client->playerTeam == NPCTEAM_PLAYER) {
			client->playerTeam = actor->s.teamowner = NPCTEAM_ENEMY;
			client->enemyTeam = NPCTEAM_PLAYER;
			actor->enemy = NULL;
		}
		// Old checkpoints can already have the right team but still
		// inherit MP's cinematic-only default for the companion.
		if (actor->NPC->defaultBehavior == BS_CINEMATIC && !(actor->spawnflags & SFB_CINEMATIC)) {
			actor->NPC->defaultBehavior = BS_DEFAULT;
			if (actor->NPC->behaviorState == BS_CINEMATIC)
				actor->NPC->behaviorState = BS_DEFAULT;
		}
	}
	if (maximum == previous)
		return;
	client->ps.stats[STAT_HEALTH] = actor->health;
	client->ps.stats[STAT_MAX_HEALTH] = client->pers.maxHealth = maximum;
	if (actor->maxHealth > 0 || actor->s.shouldtarget) {
		actor->maxHealth = maximum;
		G_ScaleNetHealth(actor);
	}
	if (developer.integer)
		trap->Print("Campaign boss %s players %d health %d/%d\n", actor->targetname, players,
			actor->health, maximum);
}

static qboolean CampaignFighter(const gentity_t *actor, qboolean triggered, qboolean returning)
{
	const gentity_t *enemy = actor->enemy;
	const gclient_t *client = actor->client;
	int i;
	if (!VALIDSTRING(actor->NPC_type) || !actor->takedamage || !(actor->r.contents & CONTENTS_BODY) ||
		(actor->flags & (FL_GODMODE | FL_UNDYING | FL_NOTARGET | FL_DONT_SHOOT)) ||
		(actor->s.eFlags & EF_NODRAW) || (actor->r.svFlags & SVF_ICARUS_FREEZE) ||
		client->ps.m_iVehicleNum || client->ps.weapon == WP_NONE || client->ps.weapon == WP_EMPLACED_GUN ||
		client->ps.groundEntityNum == ENTITYNUM_NONE || actor->NPC->behaviorState == BS_CINEMATIC ||
		(actor->NPC->scriptFlags & (SCF_FORCED_MARCH | SCF_DONT_FIRE | SCF_LOCKED_ENEMY)) ||
		trap->ICARUS_IsRunning(actor->s.number))
		return qfalse;
	// A patrol can spend several seconds investigating before it
	// identifies anyone. Size that encounter on approach without
	// revealing a player or adding to a companion's separate duel.
	if (enemy && (!Playing(enemy->s.number) || !Standing(enemy->s.number)))
		return qfalse;
	const qboolean patrol = !enemy && !triggered;
	// A returning party can be at the far edge of the same fight.
	// Allow for a squad's spread when recalling surviving reserves.
	const int range = returning ? 2048 : 1536;
	if (patrol && !(actor->NPC->scriptFlags & SCF_LOOK_FOR_ENEMIES))
		return qfalse;
	for (i = 0; i < level.maxclients; ++i) {
		if (!Standing(i) || DistanceSquared(actor->r.currentOrigin, level.clients[i].ps.origin) >= range * range)
			continue;
		if (!patrol || (NPC_ValidEnemyFor(actor, &g_entities[i]) &&
			trap->InPVS(actor->r.currentOrigin, level.clients[i].ps.origin)))
			break;
	}
	if (i == level.maxclients)
		return qfalse;
	// SP gives these two hostile tribes TEAM_FREE.
	if (client->playerTeam != NPCTEAM_ENEMY &&
		!(client->playerTeam == NPCTEAM_FREE &&
		  (client->NPC_class == CLASS_TUSKEN || client->NPC_class == CLASS_NOGHRI)))
		return qfalse;
	switch (client->NPC_class) {
	case CLASS_STORMTROOPER: case CLASS_IMPERIAL: case CLASS_WEEQUAY: case CLASS_GRAN:
	case CLASS_TRANDOSHAN: case CLASS_RODIAN: case CLASS_REBORN: case CLASS_SHADOWTROOPER:
	case CLASS_HAZARD_TROOPER: case CLASS_ROCKETTROOPER: case CLASS_ASSASSIN_DROID:
	case CLASS_NOGHRI: case CLASS_TUSKEN: case CLASS_SABOTEUR:
		return qtrue;
	default:
		return qfalse;
	}
}

// Prefer ground outside all player views. At long range an arriving
// squad can also enter from behind the original's position. Never remove
// a visible fighter or one in reach of a player.
static int CampaignExposure(const vec3_t point, int ignore)
{
	int i, result = 0;
	for (i = 0; i < level.maxclients; ++i) {
		vec3_t eye, dir, forward, end;
		float distance;
		trace_t trace;
		if (!Playing(i))
			continue;
		VectorCopy(level.clients[i].ps.origin, eye);
		eye[2] += level.clients[i].ps.viewheight;
		VectorCopy(point, end);
		end[2] += 24;
		VectorSubtract(end, eye, dir);
		distance = VectorNormalize(dir);
		if (distance < 192)
			return 2;
		AngleVectors(level.clients[i].ps.viewangles, forward, NULL, NULL);
		if (DotProduct(dir, forward) < -0.15f || !trap->InPVS(eye, end))
			continue;
		trap->Trace(&trace, eye, NULL, NULL, end, i, MASK_SOLID, qfalse, 0, 0);
		if (trace.fraction < 1 && trace.entityNum != ignore)
			continue;
		if (distance < 640)
			return 2;
		result = 1;
	}
	return result;
}

static qboolean CampaignPartnerSpot(gentity_t *actor, vec3_t spot)
{
	const int mask = MASK_NPCSOLID | CONTENTS_BOTCLIP | CONTENTS_PLAYERCLIP |
		CONTENTS_LAVA | CONTENTS_SLIME | CONTENTS_WATER;
	const vec3_t mins = {-18, -18, -24}, maxs = {18, 18, 42};
	const float offsets[] = {0, 45, -45, 85, -85, 135, -135};
	vec3_t start, away, angles;
	int i;
	qboolean fallback = qfalse;
	VectorCopy(actor->r.currentOrigin, start);
	if (actor->enemy) {
		VectorSubtract(start, actor->enemy->r.currentOrigin, away);
	} else {
		AngleVectors(actor->client->ps.viewangles, away, NULL, NULL);
		VectorScale(away, -1, away);
	}
	start[2] += STEPSIZE;
	for (i = 0; i < 2 * ARRAY_LEN(offsets); ++i) {
		int j, count, exposure, hits[64];
		vec3_t dir, end, floor, low, high;
		trace_t trace;
		int side = i % ARRAY_LEN(offsets);
		VectorSet(angles, 0, vectoyaw(away) + offsets[side], 0);
		AngleVectors(angles, dir, NULL, NULL);
		VectorMA(start, i < ARRAY_LEN(offsets) ? 160 : 84, dir, end);
		trap->Trace(&trace, start, mins, maxs, end, actor->s.number, mask, qfalse, 0, 0);
		if (trace.startsolid || trace.allsolid || trace.fraction < 1)
			continue;
		VectorCopy(end, floor);
		floor[2] -= 2 * STEPSIZE;
		trap->Trace(&trace, end, mins, maxs, floor, actor->s.number, mask, qfalse, 0, 0);
		if (trace.startsolid || trace.allsolid || trace.fraction == 1 || trace.plane.normal[2] < 0.8f ||
			trace.entityNum != ENTITYNUM_WORLD || !(trace.contents & CONTENTS_SOLID) ||
			(trace.contents & (mask & ~CONTENTS_SOLID)))
			continue;
		VectorCopy(trace.endpos, end);
		end[2] += 1;
		VectorAdd(end, mins, low);
		VectorAdd(end, maxs, high);
		count = trap->EntitiesInBox(low, high, hits, ARRAY_LEN(hits));
		for (j = 0; j < count; ++j) {
			gentity_t *other = &g_entities[hits[j]];
			// Large brush models often surround walkable space. Test
			// actual contact before treating a bounding box as a wall.
			if (other->client || ((other->r.contents & (CONTENTS_TRIGGER | mask)) &&
				trap->EntityContact(low, high, (sharedEntity_t *)other, qfalse)))
				break;
		}
		if (j < count || count == ARRAY_LEN(hits))
			continue;
		exposure = CampaignExposure(end, ENTITYNUM_NONE);
		if (!exposure) {
			VectorCopy(end, spot);
			return qtrue;
		}
		if (!fallback && exposure == 1 && side <= 2) {
			VectorCopy(end, spot);
			fallback = qtrue;
		}
	}
	return fallback;
}

static void CampaignWithdraw(gentity_t *actor)
{
	gentity_t *goal = actor->NPC->tempGoal;
	int point = actor->NPC->combatPoint;
	if (point >= 0 && point < level.numCombatPoints)
		NPC_FreeCombatPoint(point, qfalse);
	if (goal && goal->inuse && goal->parent == actor) {
		actor->NPC->tempGoal = NULL;
		G_FreeEntity(goal);
	}
	TIMER_Clear2(actor);
	G_FreeEntity(actor);
}

static qboolean CampaignReinforce(gentity_t *actor, jarEncounter_t *fight)
{
	gentity_t *partner;
	vec3_t spot, angles, dir;
	if (!CampaignPartnerSpot(actor, spot))
		return qfalse;
	VectorSet(angles, 0, actor->client->ps.viewangles[YAW], 0);
	if (actor->enemy) {
		VectorSubtract(actor->enemy->r.currentOrigin, spot, dir);
		angles[YAW] = vectoyaw(dir);
	}
	partner = JAR_CW_Reinforcement(actor->NPC_type, spot, angles);
	if (!partner)
		return qfalse;
	if (partner->think == NPC_Begin || partner->health <= 0 || !JAR_CampaignActor(partner)) {
		CampaignWithdraw(partner);
		return qfalse;
	}
	jarCWIdentity[partner->s.number].fight.pair = -fight->pair;
	if (fight->reserve > 0 && fight->reserve < partner->health)
		partner->health = partner->client->ps.stats[STAT_HEALTH] = fight->reserve;
	fight->reserve = -1;
	if (actor->enemy)
		G_SetEnemy(partner, actor->enemy);
	if (developer.integer)
		trap->Print("Campaign reinforcement %d joined %d pair %d\n", partner->s.number, actor->s.number, fight->pair);
	return qtrue;
}

static void EncounterFrame(int players)
{
	const int end = level.num_entities;
	int i, n, partners = 0, candidates = 0;
	if (!players || (story.encounterPlayers == players && level.time < story.encounterAt))
		return;
	story.encounterPlayers = players;
	story.encounterAt = level.time + 150;
	// Reconcile restored pairs before assigning a number to new actors.
	for (i = MAX_CLIENTS; i < end; ++i) {
		gentity_t *actor = &g_entities[i];
		jarEncounter_t *fight = &jarCWIdentity[i].fight;
		if (abs(fight->pair) > story.encounterSerial)
			story.encounterSerial = abs(fight->pair);
		if (!actor->inuse || actor->s.eType != ET_NPC || actor->health <= 0 ||
			!actor->client || !actor->NPC || actor->think == NPC_Begin || !JAR_CampaignActor(actor))
			continue;
		if (JAR_CampaignIsBoss(actor)) {
			CampaignScaleBoss(actor, fight, players);
			continue;
		}
		if (fight->pair >= 0)
			continue;
		if (!CampaignWantsPartner(fight->pair, players) && !actor->client->ps.m_iVehicleNum &&
			!actor->client->ps.heldByClient && !(actor->client->ps.eFlags2 & EF2_HELD_BY_MONSTER) &&
			actor->client->beingThrown <= level.time && actor->client->doingThrow <= level.time &&
			actor->client->ps.fd.forceGripBeingGripped <= level.time &&
			actor->client->ps.saberLockTime <= level.time && !actor->client->ps.saberInFlight &&
			!CampaignExposure(actor->r.currentOrigin, i)) {
			for (n = MAX_CLIENTS; n < end; ++n)
				if (jarCWIdentity[n].fight.pair == -fight->pair) {
					jarCWIdentity[n].fight.reserve = actor->health;
					break;
				}
			if (developer.integer)
				trap->Print("Campaign reinforcement %d withdrew pair %d\n", i, -fight->pair);
			CampaignWithdraw(actor);
		} else
			++partners;
	}
	if (players == 1 || partners >= 16 || !G_HasFreeEntitySlots(JAR_MP_ENTITY_RESERVE + 8))
		return;
	// Bound collision queries even during a large ambush. Rotate the
	// starting slot so a blocked corridor cannot starve another squad.
	for (n = MAX_CLIENTS; n < end; ++n) {
		jarCWIdentity_t *id;
		gentity_t *actor;
		if (story.encounterCursor < MAX_CLIENTS || story.encounterCursor >= end)
			story.encounterCursor = MAX_CLIENTS;
		i = story.encounterCursor++;
		id = &jarCWIdentity[i];
		actor = &g_entities[i];
		if (!id->source || !jarCWMap[id->source].ordinary || id->fight.reserve < 0 ||
			!actor->inuse || !actor->NPC || !actor->client || actor->health <= 0 ||
			!JAR_CampaignActor(actor) || JAR_CampaignIsBoss(actor) ||
			!CampaignFighter(actor, jarCWMap[id->source].triggered, id->fight.reserve > 0))
			continue;
		if (!id->fight.pair) {
			if (story.encounterSerial >= 0x7ffffffe)
				return;
			id->fight.pair = ++story.encounterSerial;
		}
		if (CampaignWantsPartner(id->fight.pair, players) &&
			(CampaignReinforce(actor, &id->fight) || ++candidates >= 2))
			break;
	}
}
