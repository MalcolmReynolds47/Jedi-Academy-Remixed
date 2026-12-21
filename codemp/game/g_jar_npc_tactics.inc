// Multiplayer sandbox behavior for unscripted ground NPCs.
extern void G_UcmdMoveForDir(gentity_t *self, usercmd_t *cmd, vec3_t direction);

extern qboolean NPC_FindEnemy(qboolean checkAlerts);
extern qboolean PM_InKnockDown(playerState_t *ps);

#include "jar_mp_npc_loadout.h"
#include "g_jar_navigation.h"
#include "jar_mp_context.h"

static qboolean NPC_SafeTacticalStep(const vec3_t direction, trace_t *obstacle)
{
	const gentity_t *npc = NPCS.NPC;
	vec3_t mins, end, ground, sample;
	trace_t trace;
	VectorCopy(npc->r.mins, mins);
	mins[2] += 18.0f; // Native step height.
	VectorMA(npc->r.currentOrigin, 64.0f, direction, end);
	trap->Trace(obstacle, npc->r.currentOrigin, mins, npc->r.maxs, end,
	            npc->s.number, npc->clipmask, qfalse, 0, 0);
	if (obstacle->startsolid || obstacle->allsolid || obstacle->fraction < 1.0f)
		return qfalse;

	for (int distance = 32; distance <= 64; distance += 32)
	{
		VectorMA(npc->r.currentOrigin, distance, direction, sample);
		VectorCopy(sample, ground);
		ground[2] += npc->r.mins[2] - 36.0f;
		trap->Trace(&trace, sample, NULL, NULL, ground, npc->s.number,
		            MASK_SOLID, qfalse, 0, 0);
		if (trace.startsolid || trace.fraction == 1.0f || trace.plane.normal[2] < 0.7f)
			return qfalse;
	}
	return qtrue;
}

static void NPC_TacticalWalk(vec3_t direction)
{
	NPCS.NPCInfo->combatMove = qtrue;
	NPCS.client->ps.speed = NPCS.NPCInfo->stats.runSpeed;
	G_UcmdMoveForDir(NPCS.NPC, &NPCS.ucmd, direction);
}

static qboolean NPC_FollowAlongWall(const vec3_t heading, const trace_t *wall)
{
	if (wall->fraction == 1.0f || wall->startsolid || wall->allsolid ||
	    fabsf(wall->plane.normal[2]) >= 0.7f || wall->entityNum == ENTITYNUM_NONE ||
	    (wall->entityNum != ENTITYNUM_WORLD && g_entities[wall->entityNum].client))
		return qfalse;

	vec3_t tangent = {-wall->plane.normal[1],wall->plane.normal[0],0};
	VectorNormalize(tangent);
	gNPC_t *info = NPCS.NPCInfo;
	int side = info->sandboxFollowSide;
	if (!side || level.time >= info->sandboxFollowSideUntil)
	{
		const float bias = DotProduct(tangent, heading);
		side = fabsf(bias) > .1f ? (bias > 0 ? 1 : -1) : (NPCS.NPC->s.number & 1 ? 1 : -1);
	}
	VectorScale(tangent, side, tangent);
	trace_t step;
	if (!NPC_SafeTacticalStep(tangent, &step))
	{
		// An uneven face can need clearance before the follower can pass.
		tangent[0] += .4f * wall->plane.normal[0];
		tangent[1] += .4f * wall->plane.normal[1];
		VectorNormalize(tangent);
		if (!NPC_SafeTacticalStep(tangent, &step))
			return qfalse;
	}
	// Adjacent props can form one wall. Keep the same side through the
	// seams and short clear steps, even when the owner is behind the NPC.
	info->sandboxFollowSide = side;
	info->sandboxFollowSideUntil = level.time + 1000;
	NPC_TacticalWalk(tangent);
	return qtrue;
}

static qboolean NPC_TacticalMove(const vec3_t heading, qboolean following)
{
	// Keep the same preferred side when repeatedly negotiating an obstruction.
	const float side = NPCS.NPC->s.number & 1 ? 1.0f : -1.0f;
	const float turns[] = {0, 35 * side, -35 * side, 75 * side, -75 * side, 90 * side, -90 * side};
	for (unsigned i = 0; i < ARRAY_LEN(turns); ++i)
	{
		vec3_t direction;
		RotatePointAroundVector(direction, (vec3_t){0, 0, 1}, heading, turns[i]);
		trace_t step;
		if (NPC_SafeTacticalStep(direction, &step))
		{
			NPC_TacticalWalk(direction);
			return qtrue;
		}
		if (!i && following && NPC_FollowAlongWall(heading, &step))
			return qtrue;
	}
	return qfalse;
}

// SP steering has a local evade fallback. On an MP map without authored
// cover, take a tested step away from the hazard, never toward a failed goal.
qboolean NPC_EscapeDanger(void)
{
	gentity_t *self = NPCS.NPC;
	gNPC_t *info = self->NPC;
	if (info->tempBehavior != BS_FLEE || !JAR_MP_AutonomousNPC(self) ||
		trap->ICARUS_TaskIDPending((sharedEntity_t *)self, TID_MOVE_NAV))
		return qfalse;
	if (self->client->ps.groundEntityNum == ENTITYNUM_NONE ||
		self->painDebounceTime > level.time || self->client->ps.pm_type != PM_NORMAL)
		return qtrue;
	vec3_t away;
	VectorSubtract(self->r.currentOrigin, info->investigateGoal, away);
	away[2] = 0;
	const float distance = VectorNormalize(away);
	if (distance < 1)
		VectorSet(away, 1, 0, 0);
	qboolean moving = qfalse;
	if (info->goalEntity && info->goalEntity->inuse && info->goalRadius &&
		info->goalEntity == info->tempGoal)
	{
		gentity_t *goal = info->goalEntity;
		if (NAV_HitNavGoal(self->r.currentOrigin, self->r.mins, self->r.maxs,
			goal->r.currentOrigin, info->goalRadius, qfalse))
			return qtrue;
		moving = NPC_MoveToGoal(qtrue);
	}
	if (!moving && distance < 400)
		moving = NPC_TacticalMove(away, qfalse);
	if (moving)
	{
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		info->desiredYaw = vectoyaw(self->client->ps.moveDir);
		info->desiredPitch = 0;
	}
	else if (self->enemy && NPC_ValidEnemy(self->enemy))
		NPC_FaceEnemy(qtrue);
	return qtrue;
}

#define NPC_DEFAULT_FOLLOW_DISTANCE 112.0f

static qboolean NPC_FollowSandboxLeader(gentity_t *leader, float standoff, qboolean brake)
{
	vec3_t heading;
	VectorSubtract(leader->r.currentOrigin, NPCS.NPC->r.currentOrigin, heading);
	heading[2] = 0;
	const float remaining = VectorNormalize(heading) - standoff;
	if (remaining <= 0.0f && fabsf(leader->r.currentOrigin[2]-NPCS.NPC->r.currentOrigin[2]) <= 48)
		return qfalse;
	if (brake && remaining > 0.0f)
	{
		// Commands can be replayed until the next AI think. Coast through the
		// final fraction of a stride and let native ground friction stop us.
		const float stride = DotProduct(NPCS.client->ps.velocity, heading) * (FRAMETIME * 0.001f);
		if (remaining <= fmaxf(stride, 2.0f))
			return qfalse;
		// Keep the slowdown zone at least two full running strides
		// deep. Measuring it from walking velocity alone can trigger
		// a last sprint past the requested follow distance.
		const float runStride = NPCS.NPCInfo->stats.runSpeed * (FRAMETIME * 0.001f);
		if (remaining < fmaxf(2.0f * fmaxf(runStride, stride), 32.0f))
			NPCS.ucmd.buttons |= BUTTON_WALKING;
	}
	if (NPCS.client->ps.groundEntityNum == ENTITYNUM_NONE)
		return qtrue;
	if (JAR_NavDirection(NPCS.NPC, leader->r.currentOrigin, heading, &NPCS.ucmd))
	{
		if (VectorLengthSquared(heading)) NPC_TacticalWalk(heading);
		NPC_FaceEntity(leader, qfalse);
		return qtrue;
	}
	if (NPC_TacticalMove(heading, qtrue) || !trap->Nav_GetNumNodes())
	{
		NPC_FaceEntity(leader, qfalse);
		return qtrue;
	}

	gentity_t *savedGoal = NPCS.NPCInfo->goalEntity;
	NPCS.NPCInfo->goalEntity = leader;
	NPC_MoveToGoal(qtrue);
	NPCS.NPCInfo->goalEntity = savedGoal;
	NPC_UpdateAngles(qtrue, qtrue);
	return qtrue;
}

static qboolean NPC_TacticalAim(const vec3_t target)
{
	vec3_t muzzle, direction, angles;
	// The Disruptor traces from the eyes. A muzzle bolt can sit below the
	// eyes on nonhuman skeletons, causing every scoped shot to sail high.
	if (NPCS.client->ps.weapon == WP_DISRUPTOR)
	{
		VectorCopy(NPCS.client->ps.origin,muzzle);
		muzzle[2] += NPCS.client->ps.viewheight;
	}
	else
		CalcEntitySpot(NPCS.NPC, SPOT_WEAPON, muzzle);
	VectorSubtract(target, muzzle, direction);
	vectoangles(direction, angles);
	NPCS.NPCInfo->desiredPitch = angles[PITCH];
	NPCS.NPCInfo->desiredYaw = angles[YAW];
	NPC_UpdateAngles(qtrue, qtrue);

	// Check the aim that this command will actually use for the shot.
	const playerState_t *ps = &NPCS.client->ps;
	const float pitch = SHORT2ANGLE(NPCS.ucmd.angles[PITCH] + ps->delta_angles[PITCH]);
	const float yaw = SHORT2ANGLE(NPCS.ucmd.angles[YAW] + ps->delta_angles[YAW]);
	const float tolerance = atan2f(8.0f, VectorLength(direction)) * (180.0f / (float)M_PI);
	return fabsf(AngleDelta(angles[PITCH], pitch)) <= tolerance &&
	       fabsf(AngleDelta(angles[YAW], yaw)) <= tolerance;
}

#include "g_jar_squad.inc"

// Let the native stormtrooper controller choose its behavior, including
// patrol perception, reaction time, ducking, squad commands and fire mode.
// Supplement it with reports and local steering where no authored route
// is available. Neither an alert nor a radio contact is a visible target.
static void NPC_Infantry(void)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *info = NPCS.NPCInfo;
	const playerState_t *ps = &npc->client->ps;
	const qboolean patrol = JAR_MP_AutonomousNPC(npc) && npc->localAnimIndex <= 1 &&
		JAR_MP_NPCWeaponIndex(ps->weapon) >= 0 && (info->scriptFlags & SCF_LOOK_FOR_ENEMIES) &&
		!(info->scriptFlags & (SCF_IGNORE_ALERTS | SCF_DONT_FIRE | SCF_FORCED_MARCH | SCF_FIRE_WEAPON |
			SCF_LOCKED_ENEMY)) && !(ps->eFlags2 & EF2_HELD_BY_MONSTER) &&
		info->charmedTime <= level.time && info->confusionTime <= level.time &&
		info->surrenderTime <= level.time && info->controlledTime <= level.time &&
		!ps->m_iVehicleNum && ps->pm_type == PM_NORMAL && !trap->ICARUS_IsRunning(npc->s.number) &&
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_MOVE_NAV) &&
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_ANGLE_FACE);
	if (patrol)
	{
		NPC_CheckPlayerDistanceIf(NPC_ST_Identifies);
		NPC_SquadUpdate();
	}
	if (NPCS.client->NPC_class == CLASS_NOGHRI && NPC_NoghriStaff(npc))
		return;
	NPC_BSST_Default();
	if (!patrol || npc->painDebounceTime > level.time || PM_InKnockDown(&npc->client->ps) ||
		ps->fd.forceGripBeingGripped > level.time || npc->next_roff_time > level.time)
		return;
	if (!npc->enemy)
	{
		if (!info->goalEntity && !NPCS.ucmd.forwardmove && !NPCS.ucmd.rightmove)
			NPC_SquadSearch();
		return;
	}
	if (!NPC_ValidEnemy(npc->enemy))
		return;
	const qboolean visible = NPC_Noticeable(npc->enemy) && NPC_ClearLOS4(npc->enemy);
	if (visible)
	{
		VectorCopy(npc->enemy->r.currentOrigin, info->enemyLastSeenLocation);
		info->enemyLastSeenTime = info->squad.sightAt = level.time;
		info->squad.contactAt = 0;
	}
	if (!(info->scriptFlags & SCF_CHASE_ENEMIES) || ps->groundEntityNum == ENTITYNUM_NONE ||
		!TIMER_Done(npc, "flee") || !TIMER_Done(npc, "interrogating") || NPCS.ucmd.upmove > 0 ||
		(!visible && (!info->squad.sightAt || level.time - info->squad.sightAt > 5000)))
		return;
	vec3_t aim, heading;
	VectorCopy(info->enemyLastSeenLocation, aim);
	VectorSubtract(aim, npc->r.currentOrigin, heading);
	heading[2] = 0;
	const float distance = VectorNormalize(heading);
	if (distance < 1 || (distance >= 160 && (NPCS.ucmd.forwardmove || NPCS.ucmd.rightmove)))
		return;
	const qboolean clearShot = visible && NPC_ShotEntity(npc->enemy, NULL) == npc->enemy->s.number;
	if (NPC_SquadManeuver(aim, heading, distance, visible, clearShot))
		return;
	if (!info->goalEntity && !level.numCombatPoints && distance > (clearShot ? 448 : 56))
		NPC_SquadApproach(aim, clearShot ? 448 : 56);
}

static qboolean NPC_SandboxTactics(qboolean holdPosition)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *info = NPCS.NPCInfo;
	const playerState_t *ps = &NPCS.client->ps;
	if (!JAR_MP_AutonomousNPC(npc) || npc->localAnimIndex > 1 ||
	    (NPCS.client->playerTeam == NPCTEAM_NEUTRAL && !JAR_MP_NPCTargetTeamAssigned(npc)) ||
	    NPCS.client->NPC_class == CLASS_BOBAFETT || npc->next_roff_time > level.time ||
	    (info->scriptFlags & (SCF_FORCED_MARCH | SCF_FIRE_WEAPON | SCF_ALT_FIRE | SCF_LOCKED_ENEMY)) ||
	    info->charmedTime > level.time || info->surrenderTime > level.time ||
	    info->controlledTime > level.time || info->confusionTime > level.time ||
	    (npc->r.svFlags & SVF_ICARUS_FREEZE) || (ps->eFlags2 & EF2_HELD_BY_MONSTER) ||
	    ps->fd.forceGripBeingGripped > level.time || trap->ICARUS_IsRunning(npc->s.number) ||
	    trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_MOVE_NAV) ||
	    trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_ANGLE_FACE) ||
	    ps->pm_type != PM_NORMAL || ps->m_iVehicleNum || npc->waterlevel > 1)
		return qfalse;

	gentity_t *leader = holdPosition ? NULL : JAR_MP_NPCLeader(npc);
	if (!holdPosition && !leader)
		return qfalse;
	const qboolean firearm = JAR_MP_NPCWeaponIndex(ps->weapon) >= 0;
	const qboolean meleeGuard = holdPosition && (ps->weapon == WP_SABER || ps->weapon == WP_MELEE || ps->weapon == WP_STUN_BATON);
	if (!firearm && !leader && !meleeGuard)
		return qfalse;

	const qboolean patrol = !holdPosition && firearm &&
	                         (info->scriptFlags & SCF_LOOK_FOR_ENEMIES) &&
	                         !(info->scriptFlags & (SCF_DONT_FIRE|SCF_IGNORE_ALERTS));
	const float pursuitRange = info->stats.visrange * 1.5f;
	if (!NPC_ValidEnemy(npc->enemy) ||
	    DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) > pursuitRange * pursuitRange)
	{
		G_ClearEnemy(npc);
		if ((info->scriptFlags & SCF_LOOK_FOR_ENEMIES) && !(info->scriptFlags & SCF_DONT_FIRE))
			NPC_FindEnemy(!patrol && (info->scriptFlags & SCF_IGNORE_ALERTS) == 0);
	}

	// Patrols investigate reported positions. Avoid the stock alert path
	// that assigns a squadmate's enemy even when it cannot be seen.
	if (patrol)
	{
		NPC_CheckPlayerDistance();
		NPC_SquadUpdate();
	}
	if (!npc->enemy)
	{
		if (patrol && NPC_SquadSearch()) return qtrue;
		if (!leader)
			return patrol;
		if (ps->groundEntityNum != ENTITYNUM_NONE)
			NPC_FollowSandboxLeader(leader, NPC_DEFAULT_FOLLOW_DISTANCE, qfalse);
		return qtrue;
	}
	if (!firearm && !meleeGuard)
		return qfalse;
	if (npc->painDebounceTime > level.time || PM_InKnockDown(&npc->client->ps))
		return qtrue;

	const qboolean visible = NPC_Noticeable(npc->enemy) && NPC_ClearLOS4(npc->enemy);
	if (visible)
	{
		VectorCopy(npc->enemy->r.currentOrigin, info->enemyLastSeenLocation);
		info->enemyLastSeenTime = level.time;
		info->squad.sightAt = level.time;
		info->squad.contactAt = 0;
	}
	else if (!info->enemyLastSeenTime || level.time - info->enemyLastSeenTime > 5000)
	{
		G_ClearEnemy(npc);
		return qtrue;
	}

	const qboolean clearShot = visible && NPC_ShotEntity(npc->enemy, NULL) == npc->enemy->s.number;
	vec3_t aim, heading;
	if (visible)
		CalcEntitySpot(npc->enemy, SPOT_CHEST, aim);
	else
		VectorCopy(info->enemyLastSeenLocation, aim);
	const qboolean facing = NPC_TacticalAim(aim);
	const qboolean inReach = !meleeGuard || DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) <= 64.0f * 64.0f;
	if (clearShot && facing && inReach && !(info->scriptFlags & SCF_DONT_FIRE))
		WeaponThink(qtrue);
	else
		info->attackHoldTime = 0;

	if (holdPosition || !(info->scriptFlags & SCF_CHASE_ENEMIES) || ps->groundEntityNum == ENTITYNUM_NONE)
		return qtrue;

	VectorSubtract(aim, npc->r.currentOrigin, heading);
	heading[2] = 0;
	const float distance = VectorNormalize(heading);
	if (patrol && NPC_SquadManeuver(aim,heading,distance,visible,clearShot)) return qtrue;
	if (visible && distance < 160.0f)
		VectorScale(heading, -1.0f, heading);
	else if (visible && !clearShot && distance <= 448.0f)
	{
		const float side = npc->s.number & 1 ? 1.0f : -1.0f;
		const float x = heading[0];
		VectorSet(heading, -heading[1] * side, x * side, 0);
	}
	else if (clearShot && distance <= 448.0f)
		return qtrue;
	if ((!visible || distance > 448) && JAR_NavDirection(npc, visible ? npc->enemy->r.currentOrigin : aim, heading, &NPCS.ucmd))
	{
		if (VectorLengthSquared(heading)) NPC_TacticalWalk(heading);
	}
	else if (distance > 1.0f)
		NPC_TacticalMove(heading, qfalse);
	return qtrue;
}

static void NPC_CeaseOrderedAttack(void)
{
	playerState_t *ps = &NPCS.client->ps;
	if (NPCS.NPCInfo->jetLockTarget)
	{
		NPCS.NPCInfo->jetLockTarget = 0;
		BG_ClearRocketLock(ps);
	}
	NPCS.NPCInfo->attackHoldTime = 0;
	NPCS.ucmd.buttons &= ~(BUTTON_ATTACK | BUTTON_ALT_ATTACK);
	// Merely releasing a charged trigger would fire one unwanted shot.
	if (ps->weaponstate == WEAPON_CHARGING || ps->weaponstate == WEAPON_CHARGING_ALT)
	{
		ps->weaponstate = WEAPON_READY;
		ps->weaponChargeTime = ps->weaponChargeSubtractTime = 0;
	}
}

static qboolean NPC_RunSandboxOrdersAndTactics(int behavior)
{
	gentity_t *npc = NPCS.NPC, *leader = NULL;
	float standoff = 0;
	const int order = JAR_MP_NPCOrder(npc, &leader, &standoff);
	if (order == JAR_NPC_ORDER_AUTONOMOUS)
		return behavior == BS_DEFAULT && NPC_SandboxTactics(qfalse);
	// A stored order can be suspended while a native script owns the actor.
	// Fall through to the native controller, including its default-state AI.
	if (!JAR_MP_NPCOrderEligible(npc))
		return qfalse;

	const playerState_t *ps = &npc->client->ps;
	if (order == JAR_NPC_ORDER_FOLLOW && leader && ps->groundEntityNum != ENTITYNUM_NONE &&
	    ps->forceHandExtend == HANDEXTEND_NONE && !PM_InKnockDown(&npc->client->ps) &&
	    npc->painDebounceTime <= level.time && !(ps->pm_flags & PMF_TIME_KNOCKBACK))
	{
		if (!NPC_FollowSandboxLeader(leader, standoff > 0 ? standoff : NPC_DEFAULT_FOLLOW_DISTANCE, qtrue) &&
		    NPC_SandboxTactics(qtrue))
			return qtrue;
	}
	NPC_CeaseOrderedAttack();
	return qtrue;
}
