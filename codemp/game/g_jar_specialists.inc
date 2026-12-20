// Multiplayer controllers for the retail SP specialists. GPL-2.0-only.
// Included by NPC.c after g_jar_npc_tactics.inc. Keep authoritative actions
// on the server, with weapon fire, saber traces and flight handled by MP.
extern qboolean NPC_FindEnemy(qboolean checkAlerts);
#include "g_jar_campaign_actors.h"

enum { JAR_SHIELD_ON = 0, JAR_SHIELD_OFF = 0x100 };
extern void WP_ActivateSaber(gentity_t *self);
extern void WP_DeactivateSaber(gentity_t *self, qboolean clearLength);

static qboolean NPC_SpecialistHostile(gentity_t *other)
{
	if (!other || !other->client || !NPC_ValidEnemy(other) || (other->flags & FL_DONT_SHOOT))
		return qfalse;
	if (!other->NPC && (other->client->pers.connected != CON_CONNECTED ||
	    (other->client->ps.pm_flags & PMF_FOLLOW)))
		return qfalse;
	if (other->NPC && NPCS.client->playerTeam != NPCTEAM_ENEMY &&
	    (other->NPC->surrenderTime > level.time || (other->NPC->scriptFlags & SCF_FORCED_MARCH)))
		return qfalse;
	return qtrue;
}

// Do not launch victims directly. MP damage handles protection, teams and
// attribution. Only add the shove if the hit went through.
static void NPC_SpecialistHit(gentity_t *other, int damage, float push)
{
	gentity_t *npc = NPCS.NPC;
	if (!NPC_SpecialistHostile(other) || (NPCS.NPCInfo->scriptFlags & SCF_DONT_FIRE) ||
	    !other->takedamage || (other->flags & FL_GODMODE))
		return;
	vec3_t dir, end;
	trace_t trace;
	VectorCopy(other->r.currentOrigin, end);
	trap->Trace(&trace, npc->r.currentOrigin, NULL, NULL, end, npc->s.number, MASK_SHOT, qfalse, 0, 0);
	if (trace.startsolid && NPCS.client->NPC_class == CLASS_SAND_CREATURE)
	{
		// Burrowing intentionally lets a player stand directly over us.
		// The victim's own hull can contain the bite origin. Still require
		// a clear path through solid world geometry and other barriers.
		for (int i = 0; i < 3; ++i)
			if (npc->r.currentOrigin[i] < other->r.absmin[i] ||
			    npc->r.currentOrigin[i] > other->r.absmax[i]) return;
		trap->Trace(&trace,npc->r.currentOrigin,NULL,NULL,end,npc->s.number,
		            MASK_SHOT & ~CONTENTS_BODY,qfalse,0,0);
	}
	if (trace.startsolid || (trace.fraction < 1 && trace.entityNum != other->s.number))
		return;
	VectorSubtract(end, npc->r.currentOrigin, dir);
	dir[2] = 0;
	if (!VectorNormalize(dir))
		dir[0] = 1;
	dir[2] = 0.4f;
	const int health = other->health, armor = other->client->ps.stats[STAT_ARMOR];
	const unsigned epoch = JAR_MP_EntityEpoch(other->s.number);
	G_Damage(other, npc, npc, dir, trace.endpos, damage, DAMAGE_NO_KNOCKBACK, MOD_MELEE);
	if (other->inuse && other->client && epoch == JAR_MP_EntityEpoch(other->s.number) &&
	    !(other->flags & FL_NO_KNOCKBACK) && !other->client->ps.m_iVehicleNum &&
	    (other->health < health || other->client->ps.stats[STAT_ARMOR] < armor))
		G_Throw(other, dir, push);
}

static void NPC_SpecialistApproach(const vec3_t goal, vec3_t heading, float range)
{
	if (!(NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES) ||
	    NPCS.client->ps.groundEntityNum == ENTITYNUM_NONE || range < 1)
		return;
	if (range > 112 && JAR_NavDirection(NPCS.NPC, goal, heading, &NPCS.ucmd))
	{
		if (VectorLengthSquared(heading)) NPC_TacticalWalk(heading);
	}
	else if (range <= 112 && NPCS.NPC->enemy && NPC_ClearLOS4(NPCS.NPC->enemy))
	{
		// Do not let the short-range avoidance probe steer away from a victim.
		NPC_TacticalWalk(heading);
	}
	else
		NPC_TacticalMove(heading, qtrue);
}

static void NPC_AssassinShield(qboolean visible)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	if (ps->stats[STAT_ARMOR] < 250)
		++ps->stats[STAT_ARMOR];

	// Two seconds of exposed fire between protected approaches.
	if (visible && ps->stats[STAT_ARMOR] > 100 && TIMER_Done(npc, "shieldCycle"))
	{
		TIMER_Set(npc, "shieldOpen", 2000);
		TIMER_Set(npc, "shieldCycle", Q_irand(4000, 5000));
	}
	const qboolean defend = ps->stats[STAT_ARMOR] > 100 && TIMER_Done(npc, "shieldOpen");
	if (!!(npc->flags & FL_SHIELDED) != defend)
	{
		if (defend) npc->flags |= FL_SHIELDED;
		else npc->flags &= ~FL_SHIELDED;
		NPC_SetSurfaceOnOff(npc, "force_shield_off", defend ? JAR_SHIELD_ON : JAR_SHIELD_OFF);
	}

	if (!defend || !TIMER_Done(npc, "shieldPush") || (NPCS.NPCInfo->scriptFlags & SCF_DONT_FIRE))
		return;
	TIMER_Set(npc, "shieldPush", 300);
	vec3_t mins, maxs;
	static int nearby[MAX_GENTITIES];
	for (int i = 0; i < 3; ++i)
	{
		mins[i] = npc->r.currentOrigin[i] - 75;
		maxs[i] = npc->r.currentOrigin[i] + 75;
	}
	const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	for (int i = 0; i < count; ++i)
	{
		gentity_t *other = &g_entities[nearby[i]];
		if (other->client && DistanceSquared(npc->r.currentOrigin, other->r.currentOrigin) <= 75 * 75)
			NPC_SpecialistHit(other, 8, 70);
	}
}

// Form two fire teams by alternating nearby squad members in entity order.
// Even when the target is occluded, the free team can advance to the last
// report. A trooper never treats a squadmate's eyes as a clear firing lane.
static qboolean NPC_HazardCover(void)
{
	gentity_t *npc = NPCS.NPC;
	vec3_t mins, maxs;
	static int nearby[MAX_GENTITIES];
	int mates = 0, ahead = 0;
	for (int i = 0; i < 3; ++i)
	{
		mins[i] = npc->r.currentOrigin[i] - 640;
		maxs[i] = npc->r.currentOrigin[i] + 640;
	}
	const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	for (int i = 0; i < count; ++i)
	{
		gentity_t *ally = &g_entities[nearby[i]];
		if (ally == npc || !ally->inuse || !ally->NPC || !ally->client || ally->health <= 0 ||
		    ally->client->NPC_class != CLASS_HAZARD_TROOPER ||
		    ally->client->playerTeam != NPCS.client->playerTeam || ally->enemy != npc->enemy ||
		    !trap->InPVS(npc->r.currentOrigin, ally->r.currentOrigin))
			continue;
		++mates;
		if (ally->s.number < npc->s.number) ++ahead;
	}
	return mates && ((level.time / 3200 + ahead) & 1) == 0;
}

static void NPC_HazardPosture(qboolean kneel, qboolean shooting)
{
	playerState_t *ps = &NPCS.client->ps;
	if (kneel)
	{
		NPCS.ucmd.upmove = -127;
		if (ps->legsAnim != BOTH_STAND_TO_KNEEL && ps->legsAnim != BOTH_KNEELATTACK)
			NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_STAND_TO_KNEEL, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
		else if (shooting && !ps->legsTimer)
			NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_KNEELATTACK,
			            SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_RESTART);
	}
	else if (ps->legsAnim == BOTH_STAND_TO_KNEEL || ps->legsAnim == BOTH_KNEELATTACK)
		NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_KNEEL_TO_STAND, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
}

// Use native PM_JETPACK and its gravity, thrust, cap and collision responses.
// A blocked ceiling or an expired sortie returns the trooper to ground AI.
static qboolean NPC_RocketFlight(qboolean visible, const vec3_t heading, float range)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	const qboolean pursue = !!(NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES);
	if (NPCS.client->jetPackOn && (!pursue || TIMER_Done(npc, "jetFlight") ||
	    (!visible && level.time - NPCS.NPCInfo->enemyLastSeenTime > 1000)))
	{
		Jetpack_Off(npc);
		TIMER_Set(npc, "jetRest", Q_irand(2200, 3800));
		return qfalse;
	}
	if (!NPCS.client->jetPackOn && (!visible || !pursue || !TIMER_Done(npc, "jetRest") ||
	    ps->groundEntityNum == ENTITYNUM_NONE))
		return qfalse;

	vec3_t end;
	trace_t tr;
	VectorCopy(npc->r.currentOrigin, end);
	end[2] += NPCS.client->jetPackOn ? 48 : 112;
	trap->Trace(&tr, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number,
	            npc->clipmask, qfalse, 0, 0);
	const qboolean room = !tr.startsolid && tr.fraction == 1;
	if (!NPCS.client->jetPackOn)
	{
		if (!room)
		{
			TIMER_Set(npc, "jetRest", 700);
			return qfalse;
		}
		Jetpack_On(npc);
		if (!NPCS.client->jetPackOn) return qfalse;
		TIMER_Set(npc, "jetFlight", Q_irand(3500, 5800));
		TIMER_Set(npc, "jetSweeps", 6000);
	}
	const float wanted = NPCS.NPCInfo->enemyLastSeenLocation[2] + 136;
	if (room && npc->r.currentOrigin[2] + ps->velocity[2] * 0.25f < wanted)
		NPCS.ucmd.upmove = 127;

	// Alternate left/right sweeps, closing long distances or backing out of splash range.
	// Start with a full sweep. A global clock can reverse the first
	// strafe immediately after ignition and cancel most of the flight.
	const int elapsed = 6000 - (TIMER_Get(npc, "jetSweeps") - level.time);
	const int pass = elapsed >= 0 && elapsed < 6000 ? elapsed / 1500 : 0;
	float side = ((npc->s.number + pass) & 1) ? 1.0f : -1.0f;
	float advance = range < 300 ? -1.0f : (range > 620 ? 1.0f : 0.0f);
	for (int attempt = 0; attempt < 2; ++attempt, side = -side)
	{
		vec3_t sweep = {heading[0] * advance - heading[1] * side,
		                heading[1] * advance + heading[0] * side, 0};
		VectorNormalize(sweep);
		VectorMA(npc->r.currentOrigin, 80, sweep, end);
		trap->Trace(&tr, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number,
		            npc->clipmask, qfalse, 0, 0);
		if (tr.startsolid || tr.fraction < 1) continue;
		NPC_TacticalWalk(sweep);
		break;
	}
	return qtrue;
}

// These are all four attack clips actually present on the droid skeleton.
// Setting a native move lets MP blade traces, deflections and parries decide
// contact. No extra proximity damage is applied for this actor.
static void NPC_DroidBlade(qboolean visible, vec3_t heading, float range)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	npc->NPC->droidCombat = qtrue;
	if (ps->saberInFlight || ps->saberLockTime > level.time)
		return;
	if (!npc->enemy)
	{
		if (!ps->saberHolstered && !ps->weaponTime && TIMER_Done(npc, "inactiveDelay"))
		{
			WP_DeactivateSaber(npc, qfalse);
			NPC_SetAnim(npc, SETANIM_BOTH, BOTH_TURNOFF, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
		}
		return;
	}

	// G_SetEnemy may have ignited the saber already. The model still
	// has to unfold before its first swing, just like NPC_BSSD_Default.
	const qboolean wake = ps->saberHolstered || (TIMER_Done(npc, "inactiveDelay") &&
		(ps->legsAnim == BOTH_STAND1 || ps->legsAnim == BOTH_TURNOFF));
	TIMER_Set(npc, "inactiveDelay", Q_irand(2000, 4000));
	if (wake)
	{
		if (ps->saberHolstered) WP_ActivateSaber(npc);
		NPC_SetAnim(npc, SETANIM_BOTH, BOTH_TURNON, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
		ps->weaponTime = ps->legsTimer;
		return;
	}
	// Only the strong horizontal swing can continue while chasing.
	if (ps->saberBlocked || (ps->weaponTime > 0 && ps->legsAnim != BOTH_A3__L__R))
		return;
	const qboolean inReach = visible && DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) <= 64*64 &&
		InFOV3(npc->enemy->r.currentOrigin, npc->r.currentOrigin, ps->viewangles, 90, 45);
	if (!inReach || range >= npc->r.maxs[0] + npc->enemy->r.maxs[0] + 32)
	{
		NPC_SpecialistApproach(NPCS.NPCInfo->enemyLastSeenLocation, heading, range);
		if (NPCS.ucmd.forwardmove || NPCS.ucmd.rightmove)
			TIMER_Set(npc, "bladeRecovery", ps->weaponTime);
	}

	if (!inReach || ps->weaponTime > 0 || !TIMER_Done(npc, "bladeRecovery"))
		return;
	static const struct { int anim, move, style; } attacks[] = {
		{BOTH_A2_TR_BL, LS_A_TR2BL, SS_MEDIUM}, {BOTH_A1_BL_TR, LS_A_BL2TR, SS_FAST},
		{BOTH_A1__L__R, LS_A_L2R, SS_FAST}, {BOTH_A3__L__R, LS_A_L2R, SS_STRONG}
	};
	const qboolean training = ps->fd.forcePowerLevel[FP_SABER_OFFENSE] <= 1;
	int pick = training ? Q_irand(1, 2) : Q_irand(0, 3);
	ps->fd.saberAnimLevel = attacks[pick].style;
	ps->saberMove = attacks[pick].move;
	ps->saberBlocking = saberMoveData[ps->saberMove].blocking;
	NPC_SetAnim(npc, SETANIM_BOTH, attacks[pick].anim,
	            SETANIM_FLAG_HOLD | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART);
	ps->weaponTime = ps->torsoTimer = ps->legsTimer;
	ps->weaponstate = WEAPON_FIRING;
	int delay = Q_irand(0, 1000);
	if (NPCS.NPCInfo->rank <= RANK_CREWMAN)
		delay += Q_irand(0, (3 - Com_Clampi(0, 3, g_npcspskill.integer)) * 2) * 500;
	TIMER_Set(npc, "bladeRecovery", ps->weaponTime + delay);
}

static void NPC_TuskenStaff(qboolean visible, vec3_t heading, float range)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	const float dz = fabsf(npc->enemy->r.currentOrigin[2] - npc->r.currentOrigin[2]);
	vec3_t look;
	AngleVectors(ps->viewangles, look, NULL, NULL);
	const qboolean inFront = DotProduct(look, heading) > 0.55f;
	const qboolean lunging = ps->torsoAnim == BOTH_TUSKENLUNGE1;
	if (TIMER_Done2(npc, "staffStrike", qtrue))
	{
		// Resolve once, during the swing. A sidestep or intervening wall
		// between wind-up and impact is a real dodge.
		if (visible && inFront && dz < 48 && range <= (lunging ? 90 : 74) &&
		    (lunging || (ps->torsoAnim >= BOTH_TUSKENATTACK1 && ps->torsoAnim <= BOTH_TUSKENATTACK3)))
		{
			G_Sound(npc, CHAN_WEAPON, G_SoundIndex(va("sound/weapons/tusken_staff/stickhit%d.mp3", Q_irand(1, 4))));
			NPC_SpecialistHit(npc->enemy, lunging ? 30 : Q_irand(16, 24), lunging ? 52 : 24);
		}
		return;
	}
	if (ps->weaponTime > 0)
	{
		if (lunging && TIMER_Exists(npc, "staffStrike") && visible && range > 56)
			NPC_SpecialistApproach(npc->enemy->r.currentOrigin, heading, range);
		return;
	}
	if (!visible || range > 108 || dz > 48 || (range > 64 && !TIMER_Done(npc, "staffRecovery")))
	{
		NPC_SpecialistApproach(NPCS.NPCInfo->enemyLastSeenLocation, heading, range);
		return;
	}
	if (!inFront || !TIMER_Done(npc, "staffRecovery")) return;
	const int anim = range > 64 ? BOTH_TUSKENLUNGE1 : Q_irand(BOTH_TUSKENATTACK1, BOTH_TUSKENATTACK3);
	NPC_SetAnim(npc, SETANIM_BOTH, anim, SETANIM_FLAG_HOLD | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART);
	ps->weaponTime = ps->torsoTimer;
	TIMER_Set(npc, "staffStrike", ps->weaponTime * 2 / 5);
	TIMER_Set(npc, "staffRecovery", ps->weaponTime + Q_irand(200, 500));
	G_Sound(npc, CHAN_WEAPON, G_SoundIndex(va("sound/weapons/tusken_staff/swing%d.mp3", Q_irand(1, 4))));
}

static void NPC_TuskenRifle(qboolean canFire, float range)
{
	playerState_t *ps = &NPCS.client->ps;
	gNPC_t *info = NPCS.NPCInfo;
	if (!canFire)
	{
		NPC_CeaseOrderedAttack();
		ps->zoomMode = ps->zoomLocked = 0;
		return;
	}
	if (ps->weaponstate == WEAPON_CHARGING_ALT)
	{
		// NPC_CheckAttackHold presses until expiry, then Pmove releases
		// the charged shot. Losing the lane above cancels it instead.
		return;
	}
	if (ps->weaponTime > 0 || info->shotTime > level.time) return;
	ps->zoomMode = ps->zoomLocked = range > 320;
	WeaponThink(qtrue);
	if (ps->zoomMode && (NPCS.ucmd.buttons & BUTTON_ATTACK))
	{
		info->attackHoldTime = level.time + Q_irand(650, 950);
		info->shotTime = info->attackHoldTime + 1250;
	}
}

static void NPC_SandSignal(void)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *info = NPCS.NPCInfo;
	if (!TIMER_Done(npc, "sandListen")) return;
	TIMER_Set(npc, "sandListen", 180);

	// Sound draws the creature toward the noise, never toward an unseen
	// owner's current position. Ignore airborne or stationary footsteps.
	gentity_t *best = NULL;
	float score = 0;
	vec3_t position, mins, maxs;
	const float radius = fminf(info->stats.earshot, 1536);
	if (!(info->scriptFlags & SCF_IGNORE_ALERTS))
	{
		const int index = NPC_CheckAlertEvents(qfalse, qtrue, -1, qtrue, AEL_MINOR);
		if (index >= 0)
		{
			const alertEvent_t *sound = &level.alertEvents[index];
			if (NPC_SpecialistHostile(sound->owner) && level.time - sound->timestamp <= 500 &&
			    JAR_CampaignActorInTurf(npc, sound->position))
			{
				best = sound->owner;
				VectorCopy(sound->position, position);
				score = 0.4f + 0.2f * sound->level;
			}
		}
	}
	if (radius > 0)
	{
		VectorSet(mins, npc->r.currentOrigin[0] - radius, npc->r.currentOrigin[1] - radius, npc->r.currentOrigin[2] - 128);
		VectorSet(maxs, npc->r.currentOrigin[0] + radius, npc->r.currentOrigin[1] + radius, npc->r.currentOrigin[2] + 128);
		static int nearby[MAX_GENTITIES];
		const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
		for (int i = 0; i < count; ++i)
		{
			gentity_t *other = &g_entities[nearby[i]];
			if (!NPC_SpecialistHostile(other) || other->client->ps.groundEntityNum == ENTITYNUM_NONE ||
			    other->client->NPC_class == CLASS_SAND_CREATURE)
				continue;
			const float speed = VectorLength(other->client->ps.velocity);
			const float distance = Distance(npc->r.currentOrigin, other->r.currentOrigin);
			if (speed < 32 || distance > radius || !JAR_CampaignActorInTurf(npc, other->r.currentOrigin)) continue;
			const float weight = speed / (96 + distance);
			if (weight <= score) continue;
			best = other;
			VectorCopy(other->r.currentOrigin, position);
			score = weight;
		}
	}
	if (best)
	{
		if (npc->enemy != best) G_SetEnemy(npc, best);
		info->enemyLastSeenTime = level.time;
		VectorCopy(position, info->enemyLastSeenLocation);
	}
}

static void NPC_SandSurface(qboolean breach)
{
	gentity_t *npc = NPCS.NPC;
	if (breach)
	{
		if (!(NPCS.client->ps.eFlags & EF_NODRAW)) return;
		NPCS.client->ps.eFlags &= ~EF_NODRAW;
		npc->s.eFlags &= ~EF_NODRAW;
		// Do not entomb a player standing over the burrow.
		trace_t tr;
		trap->Trace(&tr, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, npc->r.currentOrigin,
		            npc->s.number, MASK_NPCSOLID, qfalse, 0, 0);
		npc->r.contents = tr.startsolid ? CONTENTS_CORPSE : CONTENTS_BODY;
	}
	else
	{
		if (NPCS.client->ps.eFlags & EF_NODRAW) return;
		NPCS.client->ps.eFlags |= EF_NODRAW;
		npc->s.eFlags |= EF_NODRAW;
		npc->r.contents = 0;
	}
	trap->LinkEntity((sharedEntity_t *)npc);
}

static void NPC_SandHunter(qboolean locked)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	gNPC_t *info = NPCS.NPCInfo;
	vec3_t up = {0, 0, 1}, sand;
	VectorCopy(npc->r.currentOrigin, sand);
	sand[2] += npc->r.mins[2] + 3;
	npc->s.loopSound = 0;
	if (!TIMER_Done(npc, "sandBreach"))
	{
		if (TIMER_Done2(npc, "sandBite", qtrue) && NPC_SpecialistHostile(npc->enemy) &&
		    DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) < 110 * 110)
		{
			G_Sound(npc, CHAN_BODY, G_SoundIndex("sound/chars/sand_creature/bite.mp3"));
			NPC_SpecialistHit(npc->enemy, 65, 78);
		}
		return;
	}
	NPC_SandSurface(qfalse);
	// An authored sand trap follows its assigned victim even at rest.
	// Do not replace the target with a louder bystander or drop the lock.
	if (locked)
	{
		if (!NPC_SpecialistHostile(npc->enemy) || !JAR_CampaignActorInTurf(npc, npc->enemy->r.currentOrigin))
			return;
		info->enemyLastSeenTime = level.time;
		VectorCopy(npc->enemy->r.currentOrigin, info->enemyLastSeenLocation);
	}
	else if (info->scriptFlags & SCF_LOOK_FOR_ENEMIES)
		NPC_SandSignal();
	if (!NPC_SpecialistHostile(npc->enemy) || !info->enemyLastSeenTime ||
	    !JAR_CampaignActorInTurf(npc, info->enemyLastSeenLocation) ||
	    level.time - info->enemyLastSeenTime > 4500)
	{
		if (npc->enemy) G_ClearEnemy(npc);
		if (TIMER_Done(npc, "sandVoice"))
		{
			G_Sound(npc, CHAN_VOICE, G_SoundIndex(va("sound/chars/sand_creature/voice%d.mp3", Q_irand(1, 3))));
			TIMER_Set(npc, "sandVoice", Q_irand(3500, 9000));
		}
		return;
	}

	vec3_t heading;
	VectorSubtract(info->enemyLastSeenLocation, npc->r.currentOrigin, heading);
	heading[2] = 0;
	const float range = VectorNormalize(heading);
	info->desiredYaw = vectoyaw(heading);
	NPC_UpdateAngles(qtrue, qtrue);
	if (ps->groundEntityNum == ENTITYNUM_NONE) return;
	if (range <= 92 && TIMER_Done(npc, "sandRest") &&
	    DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) < 100 * 100 &&
	    NPC_ClearLOS4(npc->enemy))
	{
		NPC_SandSurface(qtrue);
		NPC_SetAnim(npc, SETANIM_BOTH, BOTH_ATTACK1, SETANIM_FLAG_HOLD | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART);
		const int duration = ps->legsTimer > 800 ? ps->legsTimer : 2000;
		TIMER_Set(npc, "sandBreach", duration);
		TIMER_Set(npc, "sandBite", duration / 4);
		TIMER_Set(npc, "sandRest", duration + 1300);
		G_PlayEffectID(G_EffectIndex("env/sand_move_breach"), sand, up);
		G_Sound(npc, CHAN_BODY, G_SoundIndex("sound/chars/sand_creature/surface1.mp3"));
		return;
	}
	if (range < 32 || !(info->scriptFlags & SCF_CHASE_ENEMIES)) return;
	NPC_SpecialistApproach(info->enemyLastSeenLocation, heading, range);
	if (TIMER_Done(npc, "sandTrail"))
	{
		G_PlayEffectID(G_EffectIndex("env/sand_move"), sand, up);
		TIMER_Set(npc, "sandTrail", 150);
	}
	npc->s.loopSound = G_SoundIndex("sound/chars/sand_creature/slither.wav");
}

static qboolean NPC_RunJARSpecialist(void)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *info = NPCS.NPCInfo;
	playerState_t *ps = &NPCS.client->ps;
	const int kind = NPCS.client->NPC_class;
	if (kind < CLASS_ASSASSIN_DROID || kind > CLASS_TUSKEN || !JAR_MP_AutonomousNPC(npc))
		return qfalse;

	// A locked target alone should not disable the campaign burrow and bite.
	const qboolean sandTrap = kind == CLASS_SAND_CREATURE && JAR_CampaignActor(npc) && NPC_KeepsScriptEnemy(npc);
	const qboolean bladeTarget = kind == CLASS_SABER_DROID && NPC_KeepsScriptEnemy(npc) &&
		NPC_SpecialistHostile(npc->enemy);
	if (NPCS.client->leader || npc->next_roff_time > level.time || ps->m_iVehicleNum ||
	    ps->emplacedIndex || info->controlledTime > level.time || info->charmedTime > level.time ||
	    info->surrenderTime > level.time || npc->waterlevel > 1 ||
	    (info->scriptFlags & (SCF_FORCED_MARCH | SCF_FIRE_WEAPON | SCF_ALT_FIRE |
	                          SCF_LEAN_LEFT | SCF_LEAN_RIGHT)) ||
	    ((info->scriptFlags & SCF_LOCKED_ENEMY) && !sandTrap && !bladeTarget) ||
	    (NPCS.client->playerTeam == NPCTEAM_NEUTRAL && !JAR_MP_NPCTargetTeamAssigned(npc)) ||
	    (ps->pm_type != PM_NORMAL && !(kind == CLASS_ROCKETTROOPER && ps->pm_type == PM_JETPACK)) ||
	    (ps->eFlags2 & EF2_HELD_BY_MONSTER) || ps->fd.forceGripBeingGripped > level.time ||
	    trap->ICARUS_IsRunning(npc->s.number) ||
	    trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_MOVE_NAV) ||
	    trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_ANGLE_FACE) ||
	    trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_SHOOT))
	{
		if (kind == CLASS_ROCKETTROOPER) Jetpack_Off(npc);
		if (kind == CLASS_SAND_CREATURE && TIMER_Exists(npc, "sandListen")) NPC_SandSurface(qtrue);
		if (kind == CLASS_ASSASSIN_DROID && (npc->flags & FL_SHIELDED))
		{
			npc->flags &= ~FL_SHIELDED;
			NPC_SetSurfaceOnOff(npc, "force_shield_off", JAR_SHIELD_OFF);
		}
		return qfalse;
	}

	if (npc->painDebounceTime > level.time || PM_InKnockDown(ps) ||
	    (ps->pm_flags & PMF_TIME_KNOCKBACK) || (info->scriptFlags & SCF_DONT_FIRE))
	{
		NPC_CeaseOrderedAttack();
		TIMER_Remove(npc, "staffStrike");
		TIMER_Remove(npc, "sandBite");
		if (kind == CLASS_ROCKETTROOPER) Jetpack_Off(npc);
		if (kind == CLASS_SAND_CREATURE) NPC_SandSurface(qtrue);
		return qtrue;
	}

	if (kind == CLASS_SAND_CREATURE)
	{
		NPC_SandHunter(sandTrap);
		return qtrue;
	}
	if ((kind == CLASS_SABER_DROID && ps->weapon != WP_SABER) ||
	    (kind == CLASS_TUSKEN && ps->weapon != WP_MELEE && ps->weapon != WP_DISRUPTOR))
		return qfalse;

	if (!bladeTarget && (!NPC_SpecialistHostile(npc->enemy) ||
	    DistanceSquared(npc->r.currentOrigin, npc->enemy->r.currentOrigin) >
	        info->stats.visrange * info->stats.visrange * 2.25f))
	{
		if (npc->enemy) G_ClearEnemy(npc);
		TIMER_Remove(npc, "staffStrike");
		if (info->scriptFlags & SCF_LOOK_FOR_ENEMIES)
			NPC_FindEnemy(!(info->scriptFlags & SCF_IGNORE_ALERTS));
		if (npc->enemy && !NPC_SpecialistHostile(npc->enemy)) G_ClearEnemy(npc);
	}
	if (!bladeTarget) NPC_CheckPlayerDistance();
	const qboolean visible = npc->enemy && NPC_Noticeable(npc->enemy) && NPC_ClearLOS4(npc->enemy);
	if (visible)
	{
		info->enemyLastSeenTime = level.time;
		VectorCopy(npc->enemy->r.currentOrigin, info->enemyLastSeenLocation);
	}
	else if (!bladeTarget && npc->enemy && (!info->enemyLastSeenTime || level.time - info->enemyLastSeenTime > 4500))
		G_ClearEnemy(npc);
	if (bladeTarget && !visible && !info->enemyLastSeenTime)
	{
		NPC_CeaseOrderedAttack();
		return qtrue;
	}

	if (kind == CLASS_ASSASSIN_DROID) NPC_AssassinShield(visible);
	if (!npc->enemy || !NPC_SpecialistHostile(npc->enemy))
	{
		NPC_CeaseOrderedAttack();
		if (kind == CLASS_HAZARD_TROOPER) NPC_HazardPosture(qfalse, qfalse);
		if (kind == CLASS_ROCKETTROOPER) Jetpack_Off(npc);
		if (kind == CLASS_SABER_DROID) NPC_DroidBlade(qfalse, NULL, 0);
		if (kind == CLASS_TUSKEN && ps->weapon == WP_DISRUPTOR) NPC_TuskenRifle(qfalse, 0);
		return qtrue;
	}

	vec3_t heading, aim;
	VectorSubtract(info->enemyLastSeenLocation, npc->r.currentOrigin, heading);
	heading[2] = 0;
	const float range = VectorNormalize(heading);
	if (visible) CalcEntitySpot(npc->enemy, SPOT_CHEST, aim);
	else VectorCopy(info->enemyLastSeenLocation, aim);
	if (kind == CLASS_SABER_DROID)
	{
		// Turn head to head. A weapon muzzle offset at melee range
		// makes the blade pass to the side of a stationary opponent.
		if (visible) NPC_FaceEnemy(qtrue);
		else NPC_FacePosition(aim, qtrue);
		NPC_DroidBlade(visible, heading, range);
		return qtrue;
	}
	const qboolean facing = NPC_TacticalAim(aim);
	if (kind == CLASS_TUSKEN && ps->weapon == WP_MELEE)
	{
		NPC_TuskenStaff(visible, heading, range);
		return qtrue;
	}

	const qboolean heavy = ps->weapon == WP_ROCKET_LAUNCHER || ps->weapon == WP_CONCUSSION;
	const qboolean sniper = kind == CLASS_TUSKEN && ps->weapon == WP_DISRUPTOR;
	const qboolean clear = visible && NPC_ShotEntity(npc->enemy, NULL) == npc->enemy->s.number;
	const qboolean canFire = clear && facing && !(npc->flags & FL_SHIELDED) && (!heavy || range >= 256);
	if (sniper)
		NPC_TuskenRifle(canFire, range);
	else if (canFire)
		WeaponThink(qtrue);
	else
		NPC_CeaseOrderedAttack();

	if (kind == CLASS_ROCKETTROOPER && NPC_RocketFlight(visible, heading, range))
		return qtrue;
	if (ps->groundEntityNum == ENTITYNUM_NONE) return qtrue;

	const float standoff = sniper ? 1100 : kind == CLASS_HAZARD_TROOPER ? 340 : 400;
	const float retreat = heavy ? 288 : sniper ? 256 : 128;
	const qboolean brace = kind == CLASS_HAZARD_TROOPER && clear && range >= retreat &&
	                       (range <= standoff || NPC_HazardCover());
	if (kind == CLASS_HAZARD_TROOPER)
		NPC_HazardPosture(brace, !!(NPCS.ucmd.buttons & BUTTON_ATTACK));
	if (brace || !(info->scriptFlags & SCF_CHASE_ENEMIES) ||
	    (sniper && (ps->weaponstate == WEAPON_CHARGING_ALT || info->attackHoldTime > level.time)))
		return qtrue;
	if (visible && range < retreat)
	{
		VectorScale(heading, -1, heading);
		NPC_TacticalMove(heading, qfalse);
	}
	else if (visible && !clear && range < 720)
	{
		const float side = npc->s.number & 1 ? 1.0f : -1.0f;
		vec3_t step = {-heading[1] * side, heading[0] * side, 0};
		NPC_TacticalMove(step, qfalse);
	}
	else if (!clear || range > standoff)
		NPC_SpecialistApproach(info->enemyLastSeenLocation, heading, range);
	return qtrue;
}
