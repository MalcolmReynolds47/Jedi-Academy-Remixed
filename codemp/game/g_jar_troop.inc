// Troop orders from AI_HazardTrooper.cpp, adapted to server commands. GPL-2.0-only.
// Orders contain positions and generation numbers. They never borrow the
// leader pointer used by escort scripts and player-issued follow orders.
enum { TROOP_CAPACITY = 7 };

static qboolean NPC_TroopMember(gentity_t *actor)
{
	if (!(actor->NPC->scriptFlags & SCF_NO_GROUPS) || !actor->client->ps.weapon)
		return qfalse;
	if (actor->client->NPC_class == CLASS_HAZARD_TROOPER) return qtrue;

	// Only armed infantry using the single-player troop flag. Other
	// controllers (including bounty hunters) also disable ordinary groups.
	if (actor->client->playerTeam != NPCTEAM_ENEMY || actor->localAnimIndex != 0 ||
		actor->client->ps.weapon < WP_BRYAR_PISTOL || actor->client->ps.weapon > WP_ROCKET_LAUNCHER)
		return qfalse;
	switch (actor->client->NPC_class)
	{
	case CLASS_STORMTROOPER: case CLASS_SWAMPTROOPER: case CLASS_COMMANDO:
	case CLASS_IMPERIAL: case CLASS_IMPWORKER: case CLASS_RODIAN:
	case CLASS_TRANDOSHAN: case CLASS_WEEQUAY:
		return qtrue;
	default:
		return qfalse;
	}
}

static qboolean NPC_TroopPeer(gentity_t *actor, gentity_t *other)
{
	if (other == actor || !JAR_MP_AutonomousNPC(other) || other->health <= 0 ||
		other->client->playerTeam != actor->client->playerTeam || other->enemy != actor->enemy ||
		other->client->leader || !NPC_TroopMember(other) ||
		other->NPC->behaviorState != BS_DEFAULT || other->NPC->tempBehavior != BS_DEFAULT ||
		(other->NPC->scriptFlags & (SCF_DONT_FIRE | SCF_FORCED_MARCH | SCF_LOCKED_ENEMY)) ||
		other->NPC->surrenderTime > level.time || other->NPC->charmedTime > level.time ||
		other->client->ps.pm_type != PM_NORMAL || other->client->ps.m_iVehicleNum ||
		trap->ICARUS_IsRunning(other->s.number))
		return qfalse;
	gentity_t *leader;
	float distance;
	return JAR_MP_NPCOrder(other, &leader, &distance) == JAR_NPC_ORDER_AUTONOMOUS;
}

// Only join through a corridor the actor's hull fits through. A second
// team in the next room must not influence the spacing on this side.
static qboolean NPC_TroopConnected(gentity_t *actor, gentity_t *other)
{
	if (DistanceSquared(actor->r.currentOrigin, other->r.currentOrigin) >= 1000 * 1000 ||
		!trap->InPVS(actor->r.currentOrigin, other->r.currentOrigin)) return qfalse;
	trace_t tr;
	vec3_t mins;
	VectorCopy(actor->r.mins, mins);
	mins[2] += STEPSIZE;
	trap->Trace(&tr, actor->r.currentOrigin, mins, actor->r.maxs, other->r.currentOrigin,
		actor->s.number, MASK_SOLID | CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP, qfalse, 0, 0);
	return !tr.startsolid && !tr.allsolid && tr.fraction == 1;
}

static qboolean NPC_TroopPrecedes(const gentity_t *a, const gentity_t *b)
{
	if (a->NPC->rank != b->NPC->rank) return a->NPC->rank > b->NPC->rank;
	return a->s.number < b->s.number;
}

static int NPC_TroopLine(gentity_t *actor, gentity_t **line)
{
	vec3_t mins, maxs;
	static int nearby[MAX_GENTITIES];
	for (int i = 0; i < 3; ++i)
	{
		mins[i] = actor->r.currentOrigin[i] - 1000;
		maxs[i] = actor->r.currentOrigin[i] + 1000;
	}
	line[0] = actor;
	int size = 1;
	const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	for (int i = 0; i < count; ++i)
	{
		gentity_t *other = &g_entities[nearby[i]];
		if (!NPC_TroopPeer(actor, other) ||
			(size == TROOP_CAPACITY && !NPC_TroopPrecedes(other, line[size - 1])) ||
			!NPC_TroopConnected(actor, other)) continue;

		// Keep only the seven highest-ranked candidates in stable order.
		int slot = size < TROOP_CAPACITY ? size++ : size - 1;
		while (slot > 0 && NPC_TroopPrecedes(other, line[slot - 1]))
		{
			line[slot] = line[slot - 1];
			--slot;
		}
		line[slot] = other;
	}
	return size;
}

// Fill the nearest unclaimed position, as in the single-player orders.
// Entity order breaks ties, but never sends both wings through one another.
static void NPC_TroopStation(gentity_t *actor, gentity_t **line, int size, const vec3_t forward,
	const vec3_t right, float width, vec3_t station)
{
	for (int place = 1; place < size; ++place)
	{
		vec3_t goal;
		VectorMA(station, -75.0f * ((place + 1) / 2), forward, goal);
		VectorMA(goal, place & 1 ? width : -width, right, goal);
		int best = place;
		for (int i = place + 1; i < size; ++i)
			if (DistanceSquared(line[i]->r.currentOrigin, goal) < DistanceSquared(line[best]->r.currentOrigin, goal))
				best = i;
		if (line[best] == actor)
		{
			VectorCopy(goal, station);
			return;
		}
		line[best] = line[place];
	}
}

static void NPC_TroopPlan(gentity_t *actor, qboolean visible)
{
	gNPC_t *ai = actor->NPC;
	const unsigned foe = JAR_MP_EntityEpoch(actor->enemy->s.number);
	if (ai->troop.checkAt > level.time && ai->troop.target == actor->enemy->s.number &&
		ai->troop.targetEpoch == foe) return;
	ai->troop.checkAt = level.time + 525 + actor->s.number % 7 * 23;

	gentity_t *line[TROOP_CAPACITY];
	int size = NPC_TroopLine(actor, line);
	int slot = 0;
	while (slot < size && line[slot] != actor) ++slot;
	if (slot == size)
	{
		// The nearby troop is already full. Fight independently.
		slot = 0;
		size = 1;
		line[0] = actor;
	}
	gentity_t *leader = line[0];
	const unsigned captain = JAR_MP_EntityEpoch(leader->s.number);
	const qboolean changed = ai->troop.commander != leader->s.number ||
		ai->troop.commanderEpoch != captain || ai->troop.target != actor->enemy->s.number ||
		ai->troop.targetEpoch != foe || ai->squad.memberCount != size || ai->squad.rank != slot;
	ai->troop.commander = leader->s.number;
	ai->troop.commanderEpoch = captain;
	ai->troop.target = actor->enemy->s.number;
	ai->troop.targetEpoch = foe;
	ai->squad.memberCount = size;
	ai->squad.rank = slot;
	if (size < 2) return;

	// Re-form on a new contact, after losing sight, or when the target
	// leaves our firing lane. Keep stations fixed while holding the line.
	if (!changed && ai->troop.inSight == visible &&
		DistanceSquared(ai->troop.contact, ai->enemyLastSeenLocation) < 144 * 144) return;
	ai->troop.inSight = visible;
	ai->squad.until = level.time + 4000;
	VectorCopy(actor->r.currentOrigin, ai->troop.lastMove);
	VectorCopy(ai->enemyLastSeenLocation, ai->troop.contact);
	vec3_t forward, right, station;
	VectorSubtract(ai->troop.contact, leader->r.currentOrigin, forward);
	forward[2] = 0;
	const float distance = VectorNormalize(forward);
	VectorSet(right, -forward[1], forward[0], 0);
	const float row = 75;
	const float width = leader->client->NPC_class == CLASS_HAZARD_TROOPER ? 50 : 20;
	const float lead = visible ? fminf((size / 2 + 1) * row, fmaxf(0, distance - 340)) : distance;
	VectorMA(leader->r.currentOrigin, lead, forward, station);
	ai->troop.flank = qfalse;
	if (slot)
		NPC_TroopStation(actor, line, size, forward, right, width, station);
	else if (changed && visible && BG_HasAnimation(actor->localAnimIndex, TORSO_HANDSIGNAL1) &&
		!actor->client->ps.torsoTimer && TIMER_Done(actor, "troopSignal"))
	{
		NPC_SetAnim(actor, SETANIM_TORSO, size > 4 ? TORSO_HANDSIGNAL3 : TORSO_HANDSIGNAL1,
			SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLDLESS);
		TIMER_Set(actor, "troopSignal", 4500);
	}

	trace_t tr;
	trap->Trace(&tr, station, actor->r.mins, actor->r.maxs, station, actor->s.number,
		MASK_SOLID | CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP, qfalse, 0, 0);
	const qboolean blocked = tr.startsolid || tr.allsolid;
	if ((slot >= 4 || blocked) && visible && JAR_NavCover(actor, ai->troop.contact, ai->squad.destination))
		ai->troop.flank = qtrue;
	else if (blocked)
		VectorCopy(actor->r.currentOrigin, ai->squad.destination);
	else
		VectorCopy(station, ai->squad.destination);
}

// A close shove is one contact a quarter of the way through the swing.
// Recheck the victim and the line between the bodies at impact time.
static qboolean NPC_TroopShove(gentity_t *actor, qboolean visible, float range)
{
	gNPC_t *ai = actor->NPC;
	playerState_t *ps = &actor->client->ps;
	gentity_t *foe = actor->enemy;
	if (ps->legsAnim == BOTH_MELEE1 && ps->legsTimer > 0)
	{
		if (ai->troop.shoveAt && level.time >= ai->troop.shoveAt)
		{
			ai->troop.shoveAt = 0;
			vec3_t dir;
			VectorSubtract(foe->r.currentOrigin, actor->r.currentOrigin, dir);
			if (visible && VectorNormalize(dir) < 100 && foe->s.number == ai->troop.shoveTarget &&
				JAR_MP_EntityEpoch(foe->s.number) == ai->troop.shoveEpoch &&
				!(foe->flags & (FL_NO_KNOCKBACK | FL_GODMODE)) && foe->takedamage &&
				!foe->client->ps.m_iVehicleNum && !JAR_CampaignProtect(foe, actor, MOD_MELEE, 0))
			{
				trace_t trace;
				trap->Trace(&trace, actor->r.currentOrigin, NULL, NULL, foe->r.currentOrigin,
					actor->s.number, MASK_SHOT, qfalse, 0, 0);
				if (!trace.startsolid && trace.entityNum == foe->s.number)
					G_Throw(foe, dir, 200);
			}
		}
		return qtrue;
	}
	ai->troop.shoveAt = 0;
	if (!visible || range >= 55 || fabsf(actor->r.currentOrigin[2] - foe->r.currentOrigin[2]) > 48 ||
		!InFront(foe->r.currentOrigin, actor->r.currentOrigin, ps->viewangles, .65f) ||
		!BG_HasAnimation(actor->localAnimIndex, BOTH_MELEE1)) return qfalse;
	NPC_SetAnim(actor, SETANIM_BOTH, BOTH_MELEE1,
		SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_RESTART);
	ai->troop.shoveTarget = foe->s.number;
	ai->troop.shoveEpoch = JAR_MP_EntityEpoch(foe->s.number);
	ai->troop.shoveAt = level.time + ps->legsTimer / 4;
	return qtrue;
}

static void NPC_TroopPosture(qboolean kneel, qboolean shooting)
{
	playerState_t *ps = &NPCS.client->ps;
	if (kneel)
	{
		NPCS.ucmd.upmove = -127;
		if (NPCS.client->NPC_class != CLASS_HAZARD_TROOPER) return;
		if (ps->legsAnim != BOTH_STAND_TO_KNEEL && ps->legsAnim != BOTH_KNEELATTACK)
			NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_STAND_TO_KNEEL, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
		else if (shooting && !ps->legsTimer)
			NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_KNEELATTACK,
			            SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_RESTART);
	}
	else if (ps->legsAnim == BOTH_STAND_TO_KNEEL || ps->legsAnim == BOTH_KNEELATTACK)
		NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_KNEEL_TO_STAND, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
}

static void NPC_TroopFight(qboolean visible, qboolean facing, const vec3_t heading, float range, qboolean heavy)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	playerState_t *ps = &NPCS.client->ps;
	NPC_TroopPlan(npc, visible);
	if (ps->groundEntityNum != ENTITYNUM_NONE && NPC_TroopShove(npc, visible, range))
	{
		NPC_CeaseOrderedAttack();
		ai->squad.action = JAR_AI_GUARD;
		return;
	}

	const int hit = visible ? NPC_ShotEntity(npc->enemy, NULL) : ENTITYNUM_NONE;
	const qboolean clear = hit == npc->enemy->s.number;
	const qboolean canMove = (ai->scriptFlags & SCF_CHASE_ENEMIES) && ps->groundEntityNum != ENTITYNUM_NONE;
	const qboolean line = ai->squad.memberCount > 1;
	const qboolean retreat = visible && range < (heavy ? 288 : 128);
	if (line && DistanceHorizontalSquared(npc->r.currentOrigin, ai->troop.lastMove) > 24 * 24)
	{
		VectorCopy(npc->r.currentOrigin, ai->troop.lastMove);
		ai->squad.until = level.time + 4000;
	}
	// Do not leave a gunner unable to fire when a teammate or moving
	// object has occupied its requested station for several seconds.
	const qboolean marching = line && canMove && !retreat && ai->squad.until > level.time &&
		DistanceHorizontalSquared(npc->r.currentOrigin, ai->squad.destination) > 18 * 18;
	const qboolean shooting = clear && facing && (!heavy || range >= 256);

	// A rear gunner requests a kneel from a stationary friendly blocker.
	// The blocker decides on its own turn. Never fire through the blocker.
	if (facing && hit >= MAX_CLIENTS && hit < ENTITYNUM_WORLD && !clear &&
		NPC_TroopPeer(npc, &g_entities[hit]))
	{
		gentity_t *ally = &g_entities[hit];
		if (VectorLengthSquared(ally->client->ps.velocity) < 1 && TIMER_Done(ally, "troopDuck"))
			TIMER_Set(ally, "troopDuck", Q_irand(3000, 6000));
	}
	if (shooting && !marching) WeaponThink(qtrue);
	else NPC_CeaseOrderedAttack();
	const qboolean kneel = !marching && !retreat && visible && ps->groundEntityNum != ENTITYNUM_NONE &&
		((clear && (line || range <= 340)) || !TIMER_Done(npc, "troopDuck"));
	NPC_TroopPosture(kneel, !!(NPCS.ucmd.buttons & BUTTON_ATTACK));

	if (retreat && canMove)
	{
		vec3_t away;
		VectorScale(heading, -1, away);
		ai->squad.action = JAR_AI_WITHDRAW;
		NPC_TacticalMove(away, qfalse);
	}
	else if (marching)
	{
		ai->squad.action = ai->troop.flank ? JAR_AI_FLANK : JAR_AI_ADVANCE;
		if (!NPC_SquadApproach(ai->squad.destination, 18))
			VectorCopy(npc->r.currentOrigin, ai->squad.destination);
	}
	else if (!kneel && visible && !clear && canMove && range < 720)
	{
		const float side = npc->s.number & 1 ? 1.0f : -1.0f;
		vec3_t step = {-heading[1] * side, heading[0] * side, 0};
		ai->squad.action = JAR_AI_FLANK;
		NPC_TacticalMove(step, qfalse);
	}
	else if (!line && canMove && !kneel && (!clear || range > 340))
	{
		vec3_t dir;
		VectorCopy(heading, dir);
		ai->squad.action = JAR_AI_ADVANCE;
		NPC_SpecialistApproach(ai->enemyLastSeenLocation, dir, range);
	}
	else
		ai->squad.action = kneel ? JAR_AI_COVER : JAR_AI_GUARD;
}
