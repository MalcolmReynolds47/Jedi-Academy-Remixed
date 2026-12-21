// Rocket trooper tactics from AI_RocketTrooper.cpp. GPL-2.0-only.
// Use native MP movement and weapons to keep collisions, animations
// and prediction on the same command path as the other combatants.

// RT_FireDecide gives one attack in seven a guided wind-up. Keep
// the selected opponent across decisions, including client slot zero.
static void NPC_RocketShot(qboolean canFire)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	playerState_t *ps = &NPCS.client->ps;
	if (!canFire)
	{
		NPC_CeaseOrderedAttack();
		return;
	}
	const qboolean inRange = DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) <= 2048 * 2048;
	if (ai->jetLockTarget)
	{
		if (ai->jetLockTarget != npc->enemy->s.number + 1 ||
			ai->jetLockEpoch != JAR_MP_EntityEpoch(npc->enemy->s.number) ||
			ps->weaponstate != WEAPON_CHARGING_ALT || !inRange)
		{
			NPC_CeaseOrderedAttack();
			return;
		}
		NPCS.ucmd.weapon = ps->weapon;
		if (ai->attackHoldTime > level.time)
			return; // NPC_CheckAttackHold keeps the secondary trigger down.

		// Single-player locks onto the selected enemy. The player
		// crosshair trace can miss it while the trooper is strafing.
		ps->rocketLockIndex = npc->enemy->s.number;
		ps->rocketLockTime = ps->weaponChargeTime;
		ai->jetLockTarget = 0;
		ai->attackHoldTime = 0;
		return; // Pmove fires on release.
	}

	if (ps->weaponTime > 0 || ai->shotTime > level.time) return;
	WeaponThink(qtrue);
	if ((NPCS.ucmd.buttons & BUTTON_ATTACK) && inRange && !Q_irand(0, 6))
	{
		ai->jetLockTarget = npc->enemy->s.number + 1;
		ai->jetLockEpoch = JAR_MP_EntityEpoch(npc->enemy->s.number);
		ai->attackHoldTime = level.time + Q_irand(1000, 3000);
		ai->shotTime = ai->attackHoldTime + Q_irand(1000, 3000);
		NPCS.ucmd.buttons &= ~BUTTON_ATTACK;
		NPCS.ucmd.buttons |= BUTTON_ALT_ATTACK;
	}
}

static qboolean NPC_JetClear(const vec3_t end)
{
	gentity_t *npc = NPCS.NPC;
	trace_t tr;
	trap->Trace(&tr, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number,
		npc->clipmask, qfalse, 0, 0);
	return !tr.startsolid && !tr.allsolid && tr.fraction == 1;
}

static void NPC_JetStrafe(const vec3_t heading, float range)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	vec3_t right, forward, angles = {0, npc->enemy->client->ps.viewangles[YAW], 0};
	AngleVectors(angles, forward, right, NULL);
	const float side = Q_irand(0, 1) ? 1.0f : -1.0f;
	vec3_t end;
	// Cross toward the target's flank when there is room, otherwise
	// make a shorter lateral burst relative to our own line of fire.
	if (range > 300 && Q_flrand(0, 1) < 0.7f)
	{
		for (int i = 0; i < 2; ++i)
		{
			VectorMA(ai->enemyLastSeenLocation, (i ? -side : side) * 400, right, end);
			VectorMA(end, Q_flrand(-25, 25), forward, end);
			end[2] = npc->r.currentOrigin[2];
			if (DistanceHorizontalSquared(end, npc->r.currentOrigin) < 120 * 120 || !NPC_JetClear(end))
				continue;
			vec3_t burst;
			VectorSubtract(end, npc->r.currentOrigin, burst);
			const float speed = fminf(VectorNormalize(burst), Q_flrand(220, 260));
			VectorMA(npc->client->ps.velocity, speed, burst, npc->client->ps.velocity);
			VectorCopy(end, ai->squad.destination);
			ai->squad.action = JAR_AI_FLANK;
			TIMER_Set(npc, "jetStrafe", Q_irand(2500, 3000));
			return;
		}
	}

	VectorSet(right, heading[1], -heading[0], 0);
	for (int i = 0; i < 2; ++i)
	{
		VectorMA(npc->r.currentOrigin, (i ? -side : side) * 200, right, end);
		if (!NPC_JetClear(end)) continue;
		const float speed = (i ? -side : side) * Q_flrand(40, 80);
		VectorMA(npc->client->ps.velocity, speed, right, npc->client->ps.velocity);
		VectorCopy(end, ai->squad.destination);
		ai->squad.action = JAR_AI_FLANK;
		TIMER_Set(npc, "jetStrafe", Q_irand(1000, 1500));
		return;
	}
	ai->squad.action = JAR_AI_GUARD;
	TIMER_Set(npc, "jetStrafe", 500);
}

static void NPC_JetHeight(qboolean visible, float range)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	const playerState_t *ps = &NPCS.client->ps;
	vec3_t end;
	VectorCopy(npc->r.currentOrigin, end);
	end[2] += 48;
	if (!NPC_JetClear(end)) return;

	float ground = ai->enemyLastSeenLocation[2];
	if (visible)
	{
		const playerState_t *target = &npc->enemy->client->ps;
		if (target->groundEntityNum == ENTITYNUM_NONE && (target->fd.forcePowersActive & (1 << FP_LEVITATION)))
			ground = target->fd.forceJumpZStart;
	}

	// Avoid chasing a Force jump. As the pilot closes, lower the ceiling
	// above the target and vary hover height at one to three second intervals.
	if (visible && TIMER_Done(npc, "heightChange"))
	{
		ai->jetHover = Q_flrand(0.5f * npc->enemy->r.maxs[2], npc->enemy->r.maxs[2] + 8);
		TIMER_Set(npc, "heightChange", Q_irand(1000, 3000));
	}
	const float cap = 64.0f + 200.0f * fminf(range / 512.0f, 1.0f);
	const float wanted = ground + fminf(cap, 64.0f + ai->jetHover);
	if (npc->r.currentOrigin[2] + ps->velocity[2] * 0.25f < wanted)
		NPCS.ucmd.upmove = 127;
}

static qboolean NPC_RocketFlight(qboolean visible, const vec3_t heading, float range)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	playerState_t *ps = &NPCS.client->ps;
	const qboolean pursue = !!(ai->scriptFlags & SCF_CHASE_ENEMIES);
	// Officers can stay in the air while engaging. Recruits land to
	// recharge between passes. Losing sight ends either pursuit.
	const qboolean land = ai->rank < RANK_LT && TIMER_Done(npc, "jetFlight");
	if (NPCS.client->jetPackOn && (!pursue || land || ps->jetpackFuel < 5 ||
		(!visible && level.time - ai->enemyLastSeenTime > 1000)))
	{
		Jetpack_Off(npc);
		TIMER_Set(npc, "jetRest", Q_irand(1000, 5000));
		return qfalse;
	}
	vec3_t end;
	if (!NPCS.client->jetPackOn)
	{
		if (!visible || !pursue || !TIMER_Done(npc, "jetRest") ||
			ps->groundEntityNum == ENTITYNUM_NONE || ps->jetpackFuel < 5)
			return qfalse;
		VectorCopy(npc->r.currentOrigin, end);
		end[2] += 112;
		if (!NPC_JetClear(end))
		{
			TIMER_Set(npc, "jetRest", 700);
			return qfalse;
		}
		Jetpack_On(npc);
		if (!NPCS.client->jetPackOn) return qfalse;
		TIMER_Set(npc, "jetFlight", Q_irand(3500, 5800));
		TIMER_Set(npc, "heightChange", 2400);
		ai->jetHover = 72;
		TIMER_Remove(npc, "jetStrafe");
	}
	// The SP pilot bleeds horizontal speed on each AI decision. Without
	// this, air acceleration carries it past its flank and out of the fight.
	for (int i = 0; i < 2; ++i)
	{
		ps->velocity[i] *= 0.7f;
		if (fabsf(ps->velocity[i]) < 1) ps->velocity[i] = 0;
	}
	if (visible && TIMER_Done(npc, "jetStrafe")) NPC_JetStrafe(heading, range);
	NPC_JetHeight(visible, range);

	vec3_t direction;
	if (visible && range < 280)
	{
		VectorScale(heading, -1, direction);
		ai->squad.action = JAR_AI_WITHDRAW;
	}
	else if (visible && ai->squad.action == JAR_AI_FLANK)
	{
		VectorSubtract(ai->squad.destination, npc->r.currentOrigin, direction);
		direction[2] = 0;
		if (VectorNormalize(direction) < 52)
		{
			ai->squad.action = JAR_AI_GUARD;
			return qtrue;
		}
	}
	else if (range > 512 || (!visible && range > 256))
	{
		VectorCopy(heading, direction);
		ai->squad.action = JAR_AI_ADVANCE;
	}
	else return qtrue;

	VectorMA(npc->r.currentOrigin, 80, direction, end);
	if (NPC_JetClear(end))
	{
		const float approach = 50 + 10 * Com_Clampi(0, 2, g_npcspskill.integer);
		if (ai->squad.action == JAR_AI_WITHDRAW || ai->squad.action == JAR_AI_ADVANCE)
			VectorMA(ps->velocity, approach, direction, ps->velocity);
		NPC_TacticalWalk(direction);
	}
	else if (ai->squad.action == JAR_AI_FLANK)
	{
		ai->squad.action = JAR_AI_GUARD;
		TIMER_Set(npc, "jetStrafe", 350);
	}
	return qtrue;
}
