// SPDX-License-Identifier: GPL-2.0-only
// Included by w_saber.c. Resolve ordinary campaign cuts against a live
// opponent's blade. The server already has a broad-phase saber entity hit.
#include "b_local.h"
#include "g_jar_jedi_guard.h"

typedef struct {
	vec3_t base, baseDelta, direction, tangent;
	float length, arc, travel;
} jarBladeSweep_t;

typedef struct {
	float time;
	vec3_t position, normal;
	vec3_t axis[2], motion[2];
	int saber, blade;
	qboolean passedGuard;
} jarBladeContact_t;

// SP's NPC_spawn boss and sub-boss flags are absent from MP. Some named
// opponents share the same class as ordinary Reborn.
static qboolean JAR_SaberBoss(const gentity_t *actor)
{
	switch (actor->client->NPC_class)
	{
	case CLASS_DESANN: case CLASS_TAVION: case CLASS_LUKE: case CLASS_KYLE:
	case CLASS_SHADOWTROOPER:
		return qtrue;
	default:
		return actor->NPC_type && (!Q_stricmp(actor->NPC_type, "tavion_scepter") ||
			!Q_stricmp(actor->NPC_type, "alora_dual") || !Q_stricmp(actor->NPC_type, "alora") ||
			!Q_stricmp(actor->NPC_type, "rosh_dark"));
	}
}

// Korriban orders otherwise allied Jedi to attack the player. G_SetEnemy
// changes their enemy team without changing their faction. Use the same
// hostility check as the AI on either side of a blade trace. Keep the SP
// restriction on starting a saber lock between members of one faction.
static qboolean JAR_TurnedJedi(const gentity_t *jedi, const gentity_t *player)
{
	return jedi->s.eType == ET_NPC && player->s.eType == ET_PLAYER && !player->NPC &&
		jedi->client->NPC_class == CLASS_JEDI && jedi->client->playerTeam == NPCTEAM_PLAYER &&
		jedi->client->enemyTeam == NPCTEAM_PLAYER && player->client->playerTeam == NPCTEAM_PLAYER &&
		JAR_CampaignActor(jedi) && JAR_MP_AutonomousNPC(jedi) && !JAR_SceneActive() &&
		!jedi->NPC->droidCombat && jedi->NPC->charmedTime <= level.time &&
		NPC_ValidEnemyFor(jedi, player);
}

static qboolean JAR_SaberAllies(const gentity_t *first, const gentity_t *second)
{
	if (first->client->playerTeam != second->client->playerTeam)
		return qfalse;
	return first->s.eType == ET_NPC ? !JAR_TurnedJedi(first, second) : !JAR_TurnedJedi(second, first);
}

static qboolean JAR_SaberPartySeat(int seat)
{
	return seat >= 0 && seat < JAR_CS_PLAYERS && seat < level.maxclients;
}

static qboolean JAR_CampaignSaberTarget(const gentity_t *actor, const gentity_t *victim)
{
	return actor->s.eType == ET_NPC && victim->s.eType == ET_PLAYER && victim->client &&
		JAR_SaberPartySeat(victim->s.number) &&
		JAR_CampaignActor(actor) && JAR_MP_AutonomousNPC(actor) && !actor->NPC->droidCombat &&
		(actor->client->playerTeam == NPCTEAM_ENEMY || JAR_TurnedJedi(actor, victim)) &&
		d_saberSPStyleDamage.integer && !g_saberRealisticCombat.integer;
}

// Only hilt zero leaves the hand. After a disarm its entity number
// becomes zero, which is also a real player slot. Never use that
// player's throw state to rate a cut with the other blade.
static qboolean JAR_HeldCampaignOffhand(const gentity_t *actor, int saberNum,
	const gentity_t *guard, int hit)
{
	const playerState_t *ps = &actor->client->ps;
	if (saberNum != 1 || !actor->client->saber[1].model[0] ||
		ps->weapon != WP_SABER || ps->saberHolstered || ps->duelInProgress ||
		(ps->brokenLimbs & (1 << BROKENLIMB_LARM)) || !JAR_CampaignActive())
		return qfalse;

	// A blade trace points to the saber volume, a body trace to its owner.
	if (!guard && hit >= 0 && hit < ENTITYNUM_WORLD)
		guard = &g_entities[hit];
	if (!guard || !guard->client || guard->client->ps.duelInProgress || JAR_SceneActive())
		return qfalse;
	const gentity_t *npc = actor->s.eType == ET_NPC ? actor : guard;
	const gentity_t *player = npc == actor ? guard : actor;
	return !player->NPC && !(player->r.svFlags & SVF_BOT) && JAR_CampaignSaberTarget(npc, player);
}

// SP samples saber damage every FRAMETIME/2. Count three 16 ms
// frames at 60 Hz as one sample, just as for an incoming wound.
enum { JAR_SABER_SAMPLE_MS = 48 };

static jarOffhandParry_t *JAR_OffhandRecord(gentity_t *actor, gentity_t *victim)
{
	const int seat = actor->NPC ? victim->s.number : actor->s.number;
	gNPC_t *npc = actor->NPC ? actor->NPC : victim->NPC;
	if (!npc || !JAR_SaberPartySeat(seat))
		return NULL;
	return &npc->jarSaberWound[seat].parries[actor->NPC ? 1 : 0];
}

static qboolean JAR_SameOffhandCut(const jarOffhandParry_t *record,
	const gclient_t *attacker, const gclient_t *victim)
{
	const playerState_t *ps = &attacker->ps;
	return record->blades && record->move == ps->saberMove && record->flip == ps->torsoFlip &&
		record->start >= attacker->respawnTime && record->start >= victim->respawnTime &&
		(unsigned)level.time - (unsigned)record->start < JAR_SABER_SAMPLE_MS;
}

// A left hand parry does not interrupt the cut. A faster MP tick
// can otherwise retrace the very same swing through the defender.
// Keep other targets, blades and the flying hilt independent.
static qboolean JAR_OffhandCovered(gentity_t *actor, gentity_t *victim, int saber, int blade)
{
	if (saber != 1 || !actor->client->ps.saberInFlight ||
		!JAR_HeldCampaignOffhand(actor, saber, victim, ENTITYNUM_NONE))
		return qfalse;
	const jarOffhandParry_t *record = JAR_OffhandRecord(actor, victim);
	return record && (record->blades & (1u << blade)) &&
		JAR_SameOffhandCut(record, actor->client, victim->client);
}

// SP's non-spinning return can touch a player without wounding them.
// Decide per hilt, before the primary and the held left blade are summed.
static qboolean JAR_CampaignSafeReturn(const gentity_t *actor, const gentity_t *victim, int saberNum)
{
	if (saberNum || !actor->client->ps.saberInFlight ||
		(actor->client->saber[0].saberFlags & SFL_RETURN_DAMAGE))
		return qfalse;
	const int saber = actor->client->ps.saberEntityNum;
	return saber >= MAX_CLIENTS && saber < ENTITYNUM_WORLD && g_entities[saber].inuse &&
		!g_entities[saber].s.saberInFlight && JAR_CampaignSaberTarget(actor, victim);
}

// A proximity block can knock the hilt down without a touch callback.
// Start the new path at the position checked against the world, including
// any lift or owner fallback. Backdating it would advance the old flight
// velocity before the blocker's deflection is assigned.
static void JAR_BeginSaberDrop(gentity_t *hilt, const gentity_t *owner, const gentity_t *other)
{
	trajectory_t *path = &hilt->s.pos;
	path->trType = TR_GRAVITY;
	path->trTime = level.time - 50; // Ordinary MP, voluntary drops and disarms.
	if (!other || owner == other || !owner->client->ps.saberInFlight ||
		hilt->s.eType != ET_GENERAL || hilt->s.weapon != WP_SABER ||
		hilt->parent != owner || hilt->r.ownerNum != owner->s.number ||
		hilt->s.number != owner->client->saberStoredIndex)
		return;

	const gentity_t *npc = owner->s.eType == ET_NPC ? owner : other;
	const gentity_t *player = npc == owner ? other : owner;
	if (player->s.eType != ET_PLAYER || player->NPC || (player->r.svFlags & SVF_BOT) ||
		!JAR_CampaignActor(npc) || !JAR_MP_AutonomousNPC(npc))
		return;

	VectorCopy(hilt->r.currentOrigin, path->trBase);
	path->trTime = level.time;
}

// Only the campaign knockdown above starts gravity at the current tick.
// Stop the same throw update from aiming or moving the fallen hilt again.
static inline qboolean JAR_SaberDroppedThisFrame(const gentity_t *hilt)
{
	return hilt->s.eType == ET_MISSILE && hilt->s.pos.trType == TR_GRAVITY &&
		hilt->s.pos.trTime == level.time && JAR_CampaignActive();
}

// SP checks a saber every FRAMETIME/2 (50 ms) and caps the sum of
// all traces per victim. Keep MP's full-rate contact and parry checks.
// Each opponent can spend the same limit across several smaller hits
// before armor and party scaling. Allow 48 ms for three 16 ms frames at
// 60 Hz or a full 50 ms at 20 and 40 Hz. A strict 50 at 60 waits 64 ms.
static int JAR_CampaignSaberWound(gentity_t *actor, const gentity_t *victim, int damage)
{
	const int seat = victim->s.number;
	const int skill = Q_max(0, Q_min(3, g_npcspskill.integer));
	gNPC_t *npc = actor->NPC;
	int limit;
	if (damage <= 0 || !JAR_CampaignSaberTarget(actor, victim) ||
		BG_SuperBreakWinAnim(actor->client->ps.torsoAnim) || BG_StabDownAnim(actor->client->ps.torsoAnim))
		return damage;

	if (JAR_SaberBoss(actor))
		limit = 7 + 4 * skill;
	else if (skill < 3)
		limit = 30 + 10 * skill;
	else
		return damage;

	if (!npc->jarSaberWound[seat].used ||
		npc->jarSaberWound[seat].start < victim->client->respawnTime ||
		(unsigned)level.time - (unsigned)npc->jarSaberWound[seat].start >= JAR_SABER_SAMPLE_MS)
	{
		npc->jarSaberWound[seat].start = level.time;
		npc->jarSaberWound[seat].used = 0;
	}
	limit = Q_max(0, limit - npc->jarSaberWound[seat].used);
	damage = Q_min(damage, limit);
	npc->jarSaberWound[seat].used += damage;
	return damage;
}

// SP's held saber uses MASK_SHOT | CONTENTS_LIGHTSABER for both sides.
// MP's full blade trace also includes player clip, but its MASK_SHOT omits
// shot clip. Keep movement barriers out of the swing and respect shot-only
// surfaces. Never broaden a blade-only pass or change ordinary MP.
static int JAR_SaberTraceMask(int mask)
{
	if ((mask & CONTENTS_PLAYERCLIP) && JAR_CampaignActive())
		return (mask & ~CONTENTS_PLAYERCLIP) | CONTENTS_SHOTCLIP;
	return mask;
}

// SP checks both lock timers before starting any new blade reaction.
// A third cut can come from a teammate. Check the existing pair so a
// player fighting an NPC keeps that lock when another human hits it.
static qboolean JAR_CampaignLockHeld(const gentity_t *actor)
{
	const playerState_t *ps = &actor->client->ps;
	if (ps->saberLockTime <= level.time || ps->duelInProgress || !JAR_CampaignActive())
		return qfalse;
	if (actor->s.eType == ET_NPC)
		return JAR_MP_AutonomousNPC(actor);
	const int partner = ps->saberLockEnemy;
	return partner >= MAX_CLIENTS && partner < ENTITYNUM_WORLD &&
		JAR_MP_AutonomousNPC(&g_entities[partner]);
}

static qboolean JAR_CampaignLockContact(const gentity_t *first, const gentity_t *second)
{
	return JAR_CampaignLockHeld(first) || JAR_CampaignLockHeld(second);
}

static qboolean JAR_CommittedTombCast(gentity_t *actor);

static qboolean JAR_SaberFighter(const gentity_t *actor, qboolean heldOffhand)
{
	playerState_t *ps = &actor->client->ps;
	if (actor->health <= 0 || ps->weapon != WP_SABER ||
		(!heldOffhand && (ps->saberInFlight || !ps->saberEntityNum)) ||
		ps->saberLockTime >= level.time || ps->duelInProgress ||
		ps->weaponstate == WEAPON_DROPPING || ps->weaponstate == WEAPON_RAISING ||
		ps->m_iVehicleNum || ps->forceHandExtend != HANDEXTEND_NONE ||
		PM_InKnockDown(ps) || BG_InRoll(ps, ps->legsAnim) ||
		(ps->eFlags2 & EF2_HELD_BY_MONSTER) || BG_SuperBreakWinAnim(ps->torsoAnim) ||
		BG_SuperBreakLoseAnim(ps->torsoAnim))
		return qfalse;
	if (actor->s.eType == ET_NPC)
		return JAR_MP_AutonomousNPC(actor) && !actor->NPC->droidCombat;
	return actor->s.eType == ET_PLAYER && actor->s.number < level.maxclients;
}

// The angle resolver already changed a normal cut into a straight
// rebound. The attack-bounce path expects the original cut and drops
// moves past the transitions. Send only this selected campaign recoil
// through the same PMove path as an angled deflection.
static int JAR_StraightBounceBlock(gentity_t *attacker, gentity_t *defender, int cut)
{
	const playerState_t *ps = &attacker->client->ps;
	if (attacker->s.eType != ET_NPC || ps->saberBlocked != BLOCKED_NONE ||
		ps->saberMove < LS_B1_BR || ps->saberMove > LS_B1_BL || !BG_SaberInAttackPure(cut) ||
		!NPC_PlayerInPlay(defender) || defender->client->ps.pm_type != PM_NORMAL ||
		!JAR_SaberFighter(attacker, qfalse) || !JAR_SaberFighter(defender, qfalse) ||
		BG_SabersOff(&attacker->client->ps) || BG_SabersOff(&defender->client->ps) ||
		!JAR_JediCanTimeGuard(attacker) || !JAR_JediFreeToAct(attacker, qtrue) ||
		JAR_CampaignWaiting())
		return BLOCKED_ATK_BOUNCE;
	return BLOCKED_BOUNCE_MOVE;
}

static qboolean JAR_SaberExchange(gentity_t *attacker, gentity_t *defender, int power, int saberNum)
{
	const playerState_t *guard = &defender->client->ps;
	const qboolean primaryAway = attacker->client->ps.saberInFlight;
	if ((attacker->s.eType != ET_NPC && defender->s.eType != ET_NPC) ||
		!JAR_CampaignActive() || JAR_SceneActive() || power < FORCE_LEVEL_1 ||
		!BG_SaberInAttackPure(attacker->client->ps.saberMove) || !SaberAttacking(attacker) ||
		(primaryAway && (!JAR_HeldCampaignOffhand(attacker, saberNum, defender, ENTITYNUM_NONE) ||
			JAR_CommittedTombCast(defender))) ||
		!JAR_SaberFighter(attacker, primaryAway) || !JAR_SaberFighter(defender, qfalse) ||
		BG_SabersOff(&defender->client->ps))
		return qfalse;
	if (BG_SaberInAttackPure(guard->saberMove))
		return !primaryAway && SaberAttacking(defender);

	// Another cut can arrive before Pmove plays the first parry. Test
	// its own sweep against the blade, with the same limits as ready.
	if (guard->saberBlocked == BLOCKED_BOUNCE_MOVE)
		return PM_SaberInParry(guard->saberMove) && power < FORCE_LEVEL_3 &&
			guard->fd.forcePowerLevel[FP_SABER_DEFENSE] >= power;

	// SP normal deflections use animation power. MP's attack rating already
	// doubles even a fast attack and adds one, making every cut "strong".
	// Leave heavy attacks and vulnerable guards to the break/disarm rules.
	return power < FORCE_LEVEL_3 && (guard->saberMove == LS_READY || PM_SaberInParry(guard->saberMove)) &&
		(guard->saberBlocked == BLOCKED_NONE ||
		 (guard->saberBlocked >= BLOCKED_UPPER_RIGHT && guard->saberBlocked <= BLOCKED_TOP)) &&
		(guard->fd.forcePowerLevel[FP_SABER_DEFENSE] >= power || PM_SaberInParry(guard->saberMove));
}

// The damage trace and the guard sweep have separate histories. A live
// frame may run late, but a skipped actor update, a checkpoint hold or a
// teleport must never connect the old position to the new one.
static qboolean JAR_SaberPreviousFrame(const gclient_t *client)
{
	return level.previousTime > 0 && level.previousTime < level.time &&
		level.time - level.previousTime <= 100 &&
		client->lastSaberStorageTime == level.previousTime &&
		client->lastSaberTeleportBit == (client->ps.eFlags & EF_TELEPORT_BIT);
}

// MP projects a fixed distance from the previous sample. A point on a
// fast cut can already have moved farther than that. Reach the measured
// endpoint, as SP does, without extending a long sweep past the blade.
// Keep the existing short prediction and the thrown saber path.
static void JAR_SaberTraceEnd(const vec3_t start, const vec3_t end, float prediction,
	qboolean thrown, vec3_t result)
{
	vec3_t direction;
	VectorSubtract(end, start, direction);
	const float travel = VectorNormalize(direction);
	if (travel > prediction && !thrown && JAR_CampaignActive())
		VectorCopy(end, result);
	else
		VectorMA(start, prediction, direction, result);
}

// Launch continues from the hand. On return, the held model must not
// sweep from the thrown model's last position or borrow its spin.
static qboolean JAR_SaberReturned(const gclient_t *client)
{
	return client->lastSaberInFlight && !client->ps.saberInFlight;
}

static qboolean JAR_ResetBladeTrail(bladeInfo_t *blade, const vec3_t end, qboolean continuous)
{
	// A lock updates the rough trail but not the blade's actual bolt.
	// A disabled offhand or staff blade can miss a sample independently.
	if (continuous && blade->storageTime == level.previousTime &&
		blade->trail.lastTime == level.previousTime)
		return qfalse;

	// As in SP's damage debounce, trace only the new pose. Copy both
	// endpoints even during the first 100 ms when a zero time looks fresh.
	VectorCopy(blade->muzzlePoint, blade->muzzlePointOld);
	VectorCopy(blade->muzzleDir, blade->muzzleDirOld);
	VectorCopy(blade->muzzlePoint, blade->trail.base);
	VectorCopy(end, blade->trail.tip);
	blade->trail.lastTime = 0;
	return qtrue;
}

static qboolean JAR_BladeHasTrail(const bladeInfo_t *blade, int sampleTime)
{
	return blade->storageTime == sampleTime && blade->trail.lastTime > 0 &&
		blade->trail.lastTime <= level.time && level.time - blade->trail.lastTime <= 100 &&
		VectorLengthSquared(blade->muzzleDirOld) >= 0.5f &&
		DistanceSquared(blade->muzzlePointOld, blade->muzzlePoint) <= 64.0f * 64.0f;
}

static qboolean JAR_BladeSweep(const bladeInfo_t *blade, jarBladeSweep_t *sweep, int sampleTime)
{
	if (blade->lengthMax <= 0 || blade->storageTime <= 0 || blade->storageTime > level.time ||
		level.time - blade->storageTime > 100 || VectorLengthSquared(blade->muzzleDir) < 0.5f)
		return qfalse;

	// An opponent not processed this frame still occupies its last pose.
	// Never slide that blade along the preceding frame's swing a second time.
	vec3_t current;
	sweep->length = blade->lengthMax * VectorNormalize2(blade->muzzleDir, current);
	sweep->arc = 0;
	VectorCopy(current, sweep->direction);
	VectorCopy(blade->muzzlePoint, sweep->base);
	if (JAR_BladeHasTrail(blade, sampleTime))
	{
		// Like SP's subdivided swing, retain the blade length along the
		// arc. Interpolating just the tip halves the reach at 120 degrees.
		vec3_t start, normal;
		VectorNormalize2(blade->muzzleDirOld, start);
		const float cosine = DotProduct(start, current);
		CrossProduct(start, current, normal);
		const float sine = VectorNormalize(normal);
		// A half-turn has no unique sweep plane. Keep the current pose.
		if (cosine >= 0 || sine > 0.001f)
		{
			VectorCopy(blade->muzzlePointOld, sweep->base);
			if (sine > 0.0001f)
			{
				VectorCopy(start, sweep->direction);
				CrossProduct(normal, start, sweep->tangent);
				sweep->arc = atan2f(sine, cosine);
			}
		}
	}
	VectorSubtract(blade->muzzlePoint, sweep->base, sweep->baseDelta);
	sweep->travel = VectorLength(sweep->baseDelta) + sweep->length*sweep->arc;
	return qtrue;
}

static float JAR_BladeFraction(float value)
{
	return fminf(1.0f, fmaxf(0.0f, value));
}

// Solve the two finite segment parameters at the SAME instant. The existing
// swept-triangle check also reports crossings at different times, and has
// no area to test when a defender holds a perfectly still guard.
static float JAR_BladeGap(const jarBladeSweep_t pair[2], float time, jarBladeContact_t *hit)
{
	vec3_t base[2], edge[2], offset, points[2];
	for (int i = 0; i < 2; ++i)
	{
		const jarBladeSweep_t *blade = &pair[i];
		VectorMA(blade->base, time, blade->baseDelta, base[i]);
		vec3_t axis;
		if (blade->arc)
		{
			const float angle = blade->arc*time, c = cosf(angle), s = sinf(angle);
			VectorScale(blade->direction, c, axis);
			VectorMA(axis, s, blade->tangent, axis);
			if (hit)
			{
				// Instantaneous direction of travel, tangent to the arc.
				VectorScale(blade->direction, -s, hit->motion[i]);
				VectorMA(hit->motion[i], c, blade->tangent, hit->motion[i]);
			}
		}
		else
		{
			VectorCopy(blade->direction, axis);
			if (hit) VectorClear(hit->motion[i]);
		}
		if (hit) VectorCopy(axis, hit->axis[i]);
		VectorScale(axis, blade->length, edge[i]);
	}
	VectorSubtract(base[0], base[1], offset);
	const float a = DotProduct(edge[0], edge[0]), b = DotProduct(edge[0], edge[1]);
	const float c = DotProduct(edge[1], edge[1]), d = DotProduct(edge[0], offset);
	const float e = DotProduct(edge[1], offset), determinant = a*c - b*b;
	if (a < 0.001f || c < 0.001f) return Q3_INFINITE;
	float u = determinant > 0.000001f*a*c ? JAR_BladeFraction((b*e - c*d)/determinant) : 0;
	const float v = JAR_BladeFraction((b*u + e)/c);
	u = JAR_BladeFraction((b*v - d)/a);
	VectorMA(base[0], u, edge[0], points[0]);
	VectorMA(base[1], v, edge[1], points[1]);
	if (hit)
	{
		hit->time = time;
		VectorAdd(points[0], points[1], hit->position);
		VectorScale(hit->position, 0.5f, hit->position);
		for (int i = 0; i < 2; ++i)
		{
			const float speed = (i ? v : u) * pair[i].length * pair[i].arc;
			VectorMA(pair[i].baseDelta, speed, hit->motion[i], hit->motion[i]);
		}
		VectorSubtract(points[0], points[1], hit->normal);
		if (!VectorNormalize(hit->normal))
		{
			VectorSubtract(hit->motion[1], hit->motion[0], hit->normal);
			if (!VectorNormalize(hit->normal)) VectorSet(hit->normal, 0, 0, 1);
		}
	}
	return DistanceSquared(points[0], points[1]);
}

// A tip can graze another blade and leave contact in less than one
// sample interval. Estimate the minimum of squared separation, then
// require an actual in-range pair of finite segments at that instant.
static float JAR_BladeGraze(const jarBladeSweep_t pair[2], float lo, float hi,
	float before, float after, float reachSquared)
{
	const float middle = (lo + hi)*0.5f;
	const float midGap = JAR_BladeGap(pair, middle, NULL);
	if (midGap <= reachSquared) return middle;
	const float bend = before + after - 2*midGap;
	if (bend <= 0) return -1;
	const float fraction = 0.5f + 0.25f*(before - after)/bend;
	if (fraction <= 0 || fraction >= 1) return -1;
	const float time = lo + (hi - lo)*fraction;
	return JAR_BladeGap(pair, time, NULL) <= reachSquared ? time : -1;
}

static const float jarBladeTouch = 6.0f;

static qboolean JAR_BladeContactRange(const bladeInfo_t *blade, const gclient_t *defender,
	jarBladeContact_t *hit, qboolean passive)
{
	jarBladeSweep_t pair[2];
	const int skill = Q_max(0, Q_min(2, g_npcspskill.integer));
	// A committed caster cannot move to meet a near miss. Use the same
	// physical contact distance as realistic combat, without skill bonuses.
	const float reach = passive || g_saberRealisticCombat.integer ? jarBladeTouch : 8.0f + 2*skill;
	// SP uses a wider distance for deciding whether to retry a body
	// trace. A close pass can still protect the target without a clash.
	const float cover = passive || g_saberRealisticCombat.integer ? jarBladeTouch : 12.0f + 4*skill;
	qboolean seen = qfalse, clear = qtrue;
	float initialGap = Q3_INFINITE;
	hit->passedGuard = qfalse;
	// An earlier attacker may see the old linked saber box before a
	// relocated defender has supplied its next pose.
	if (defender->lastSaberTeleportBit != (defender->ps.eFlags & EF_TELEPORT_BIT)) return qfalse;
	if (!JAR_BladeSweep(blade, &pair[0], level.time)) return qfalse;
	hit->time = 2;
	for (int s = 0; s < MAX_SABERS; ++s)
	{
		const saberInfo_t *saber = &defender->saber[s];
		if (!saber->model[0] || (s && (defender->ps.saberHolstered ||
			(defender->ps.brokenLimbs & (1 << BROKENLIMB_LARM))))) continue;
		for (int b = 0; b < saber->numBlades && b < MAX_BLADES; ++b)
		{
			if (b && !defender->saber[1].model[0] && defender->ps.saberHolstered) break;
			const bladeInfo_t *guard = &saber->blade[b];
			const qboolean lastPose = guard->storageTime == level.previousTime && JAR_SaberPreviousFrame(defender);
			if ((!s && JAR_SaberReturned(defender)) || (guard->storageTime != level.time && !lastPose) ||
				!JAR_BladeSweep(guard, &pair[1], level.time))
			{
				clear = qfalse;
				continue;
			}
			seen = qtrue;
			// SP also admits close passes at a skill-dependent distance.
			// Bound the number of samples and refine the first contact.
			const float travel = pair[0].travel + pair[1].travel;
			const int steps = (int)fminf(48, 1 + travel/3.0f);
			// An unseen contact requires the two endpoint gaps to
			// sum to at most twice the reach plus one step of travel.
			const float stride = travel/steps;
			float previous = Q3_INFINITE;
			for (int k = 0; k <= steps; ++k)
			{
				float time = (float)k/steps;
				const float gap = JAR_BladeGap(pair, time, NULL);
				if (gap > reach*reach)
				{
					if (hit->time == 0) break;
					// Even the two fastest points cannot close the gap
					// before this much of the sweep has elapsed.
					const float distance = sqrtf(gap);
					if (distance <= cover + 0.5f*stride) clear = qfalse;
					const float between = 2*reach + stride - distance;
					float crossing = -1;
					if (between > reach && previous <= between*between)
						crossing = JAR_BladeGraze(pair, (float)(k - 1)/steps, time, previous, gap, reach*reach);
					if (crossing < 0)
					{
						const float separation = distance - (clear ? cover : reach);
						if (separation > travel*(1 - time) || !travel) break;
						const int skip = (int)(separation*steps/travel);
						previous = skip > 1 ? Q3_INFINITE : gap;
						if (skip > 1) k += skip - 1;
						continue;
					}
					time = crossing;
				}
				if (k)
				{
					float low = (float)(k - 1)/steps;
					for (int n = 0; n < 9; ++n)
					{
						const float mid = (time + low) * 0.5f;
						if (JAR_BladeGap(pair, mid, NULL) <= reach*reach) time = mid;
						else low = mid;
					}
				}
				// Multiple blades can start inside reach. Prefer the closest
				// one for the rebound axis and blade-specific cut bonus.
				if (time < hit->time || (time == 0 && gap < initialGap))
				{
					JAR_BladeGap(pair, time, hit);
					hit->saber = s;
					hit->blade = b;
					if (time == 0)
					{
						if (gap == 0) return qtrue;
						initialGap = gap;
					}
				}
				break;
			}
		}
	}
	if (hit->time <= 1) return qtrue;
	hit->passedGuard = seen && clear;
	return qfalse;
}

static qboolean JAR_BladeContact(const bladeInfo_t *blade, const gclient_t *defender,
	jarBladeContact_t *hit)
{
	return JAR_BladeContactRange(blade, defender, hit, qfalse);
}

// Story impact and beam timers keep running even if a parry replaces
// the pose. As in SP PM_LockedAnim, keep the whole cast committed.
static qboolean JAR_CommittedTombCast(gentity_t *actor)
{
	if (actor->s.eType != ET_NPC || !actor->NPC || !actor->client || actor->health <= 0 ||
		actor->client->ps.torsoTimer <= 0)
		return qfalse;
	const char *timer;
	switch (actor->client->ps.torsoAnim)
	{
	case BOTH_TAVION_SCEPTERGROUND: case BOTH_SCEPTER_START:
	case BOTH_SCEPTER_HOLD: case BOTH_SCEPTER_STOP:
		timer = "jarScepterCast";
		break;
	case BOTH_TAVION_SWORDPOWER:
		timer = "jarSwordHeal";
		break;
	default:
		return qfalse;
	}
	return JAR_CampaignActor(actor) && JAR_MP_AutonomousNPC(actor) &&
		!JAR_SceneActive() && !TIMER_Done(actor, timer);
}

static gentity_t *JAR_SaberBoxOwner(int number)
{
	if (number < 0 || number >= ENTITYNUM_WORLD) return NULL;
	const gentity_t *box = &g_entities[number];
	if (!(box->r.contents & CONTENTS_LIGHTSABER) || box->r.contents == -1 ||
		!box->inuse || box->takedamage || box->r.ownerNum < 0 || box->r.ownerNum >= ENTITYNUM_WORLD)
		return NULL;
	gentity_t *owner = &g_entities[box->r.ownerNum];
	return owner->inuse && owner->client ? owner : NULL;
}

static gentity_t *JAR_SaberTraceOwner(const trace_t *tr)
{
	if (tr->fraction == 1 && !tr->startsolid) return NULL;
	return JAR_SaberBoxOwner(tr->entityNum);
}

// A confirmed model trace also changes the location used for damage
// later in this frame. Roll it back with any canceled wound.
typedef struct {
	int index, time;
	qboolean confirmed;
} jarSaberSurface_t;

static void JAR_SaberModelTrace(trace_t *tr, vec3_t start, vec3_t end, vec3_t mins, vec3_t maxs,
	jarSaberSurface_t *previous)
{
	const gclient_t *client = previous ? g_entities[tr->entityNum].client : NULL;
	if (client)
	{
		previous->index = client->g2LastSurfaceHit;
		previous->time = client->g2LastSurfaceTime;
	}
	const qboolean hit = G_G2TraceCollide(tr, start, end, mins, maxs);
	if (previous) previous->confirmed = client && hit;
}

static void JAR_RestoreSaberSurface(gclient_t *client, const jarSaberSurface_t *previous)
{
	if (client && previous->confirmed)
	{
		client->g2LastSurfaceHit = previous->index;
		client->g2LastSurfaceTime = previous->time;
	}
}

// SP retries without the blade volume. Restrict the retry to the same
// opponent so it cannot turn a missed NPC guard into a hit on a bystander.
static qboolean JAR_SaberBodyTrace(gentity_t *attacker, gentity_t *owner, trace_t *tr,
	int mask, vec3_t start, vec3_t end, vec3_t mins, vec3_t maxs, jarSaberSurface_t *surface)
{
	if (!(mask & CONTENTS_BODY) || !owner->takedamage ||
		JAR_SaberAllies(attacker, owner) || OnSameTeam(attacker, owner))
		return qfalse;
	trap->Trace(tr, start, mins, maxs, end, attacker->s.number, mask & ~CONTENTS_LIGHTSABER, qfalse, 0, 0);
	if (tr->entityNum != owner->s.number || (tr->fraction == 1 && !tr->startsolid)) return qfalse;
	JAR_SaberModelTrace(tr, start, end, mins, maxs, surface);
	return tr->entityNum == owner->s.number;
}

static qboolean JAR_SaberObstructed(const gentity_t *attacker, int saber,
	const trace_t *hit, const gentity_t *guard)
{
	if ((!saber && attacker->client->ps.saberInFlight) || !JAR_CampaignActive())
		return qfalse;
	// The defending blade can also project through the barrier.
	return JAR_SaberBarrier(attacker, hit) ||
		(guard && !guard->client->ps.saberInFlight && JAR_SaberBarrier(guard, hit));
}

static qboolean JAR_OpposingSaberPair(const gentity_t *actor, const gentity_t *other);
static int JAR_SaberAdvantage(gentity_t *attacker, gentity_t *defender, int power,
	int saberNum, int bladeNum, const jarBladeContact_t *hit);

// The normal traces run eight units apart, from hilt to tip. They can
// miss an edge-on blade or find a later guard before an earlier one.
// Keep the body damage grid and the collision boxes for bolts intact.
static gentity_t *JAR_MissedSaberGuard(gentity_t *actor, int saber, int index, int power,
	const gentity_t *traced, jarBladeContact_t *best)
{
	if (traced && (level.maxclients < 2 || best->time <= 0 || actor->s.eType != ET_NPC ||
		!JAR_OpposingSaberPair(actor, traced)))
		return NULL;
	const bladeInfo_t *cut = &actor->client->saber[saber].blade[index];
	if (power < FORCE_LEVEL_1 || !JAR_BladeHasTrail(cut, level.time) ||
		cut->trail.lastTime != level.previousTime || !JAR_SaberFighter(actor, qfalse) ||
		BG_SabersOff(&actor->client->ps) || JAR_CommittedTombCast(actor))
		return NULL;

	// Every point in the swing is at most one blade length from the
	// moving hilt. The supplemental pass requires physical contact.
	const float reach = cut->lengthMax * VectorLength(cut->muzzleDir) + jarBladeTouch;
	vec3_t mins, maxs;
	for (int i = 0; i < 3; ++i)
	{
		mins[i] = fminf(cut->muzzlePointOld[i], cut->muzzlePoint[i]) - reach;
		maxs[i] = fmaxf(cut->muzzlePointOld[i], cut->muzzlePoint[i]) + reach;
	}
	int nearby[128];
	const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	// A truncated list cannot identify the first contact reliably.
	if (count == ARRAY_LEN(nearby)) return NULL;
	gentity_t *found = NULL;
	for (int i = 0; i < count; ++i)
	{
		gentity_t *owner = JAR_SaberBoxOwner(nearby[i]);
		if (!owner || owner == actor || owner->client->ps.saberEntityNum != nearby[i] ||
			(traced && (owner == traced || !JAR_OpposingSaberPair(actor, owner))) ||
			JAR_SaberAllies(actor, owner) || OnSameTeam(actor, owner) ||
			JAR_CommittedTombCast(owner) || !JAR_SaberExchange(actor, owner, power, saber))
			continue;
		jarBladeContact_t hit;
		// Never resurrect a preceding contact when the blades already started together.
		if (!JAR_BladeContactRange(cut, owner->client, &hit, qtrue) || hit.time <= 0 ||
			(found && (hit.time > best->time || (hit.time == best->time && owner->s.number > found->s.number))))
			continue;
		// Hilt-to-tip samples can find a later guard first. Only a physical
		// crossing that stops the cut can take that player's place. A tie
		// or a weaker return swing leaves the traced guard intact.
		if (traced && ((!found && hit.time + 0.00001f >= best->time) ||
			(BG_SaberInAttackPure(owner->client->ps.saberMove) &&
			 JAR_SaberAdvantage(actor, owner, power, saber, index, &hit) > 0)))
			continue;
		trace_t trace = {0};
		trace.entityNum = nearby[i];
		VectorCopy(hit.position, trace.endpos);
		if (JAR_SaberObstructed(actor, saber, &trace, owner))
			continue;
		found = owner;
		*best = hit;
	}
	return found;
}

// SP WP_GetSaberDeflectionAngle projects the reverse swing onto the plane
// normal to the defending blade, then chooses a move in the attacker's yaw.
static int JAR_SaberRebound(const playerState_t *ps, const vec3_t motion, const vec3_t axis)
{
	vec3_t swing, rebound, right, angles = { 0, ps->viewangles[YAW], 0 };
	VectorNormalize2(motion, swing);
	const float dot = DotProduct(swing, axis);
	VectorScale(axis, dot, rebound);
	VectorSubtract(rebound, swing, rebound);
	if (fabsf(dot) < 0.25f)
		return PM_SaberBounceForAttack(ps->saberMove);
	// A cut sliding along the blade is a deflection. With no transverse
	// motion, use SP's top fallback before roundoff can choose a side.
	if (VectorNormalize(rebound) < 0.001f)
		return LS_D1_T_;

	AngleVectors(angles, NULL, right, NULL);
	const float side = DotProduct(right, rebound), up = rebound[2];
	if (side > 0.25f) return up > 0.25f ? LS_D1_TR : up < -0.25f ? LS_D1_BR : LS_D1__R;
	if (side < -0.25f) return up > 0.25f ? LS_D1_TL : up < -0.25f ? LS_D1_BL : LS_D1__L;
	if (up < -0.25f) return LS_D1_B_;
	if (up > 0.25f) return LS_D1_T_;
	return side > 0 ? LS_D1_TR : side < 0 ? LS_D1_TL : LS_D1_T_;
}

static int JAR_SaberGuard(const playerState_t *ps, const vec3_t point)
{
	vec3_t right, diff, angles = { 0, ps->viewangles[YAW], 0 };
	VectorSubtract(point, ps->origin, diff);
	const float eye = ps->origin[2] + ps->viewheight;
	const float height = point[2] - eye;
	diff[2] = 0;
	VectorNormalize(diff);
	AngleVectors(angles, NULL, right, NULL);
	const float side = DotProduct(right, diff);
	// SP WP_SaberBlockNonRandom, relative to the standing or crouched eye.
	if (height <= -22) return side >= 0 ? LS_PARRY_LR : LS_PARRY_LL;
	// Keep SP's double thresholds. Both nearest floats round upward.
	const double threshold = height > -5 ? 0.3 : 0.1;
	return side > threshold ? LS_PARRY_UR : side < -threshold ? LS_PARRY_UL : LS_PARRY_UP;
}

// SP selects a bolt reaction at the same eye-relative height as a blade
// parry. Change only the pose of an already accepted campaign block.
static int JAR_CampaignMissileGuard(const gentity_t *self, const vec3_t point)
{
	const playerState_t *ps = &self->client->ps;
	if (!JAR_CampaignActive() || JAR_CampaignWaiting() || JAR_SceneActive() ||
		ps->weapon != WP_SABER || ps->pm_type != PM_NORMAL || ps->duelInProgress || ps->m_iVehicleNum)
		return BLOCKED_NONE;
	if (self->NPC)
	{
		if (self->NPC->droidCombat || !JAR_JediCampaignGuard(self)) return BLOCKED_NONE;
	}
	else if (self->s.eType != ET_PLAYER || (self->r.svFlags & SVF_BOT) || !NPC_PlayerInPlay(self))
		return BLOCKED_NONE;

	switch (JAR_SaberGuard(ps, point))
	{
	case LS_PARRY_UP: return BLOCKED_TOP_PROJ;
	case LS_PARRY_UR: return BLOCKED_UPPER_RIGHT_PROJ;
	case LS_PARRY_UL: return BLOCKED_UPPER_LEFT_PROJ;
	case LS_PARRY_LR: return BLOCKED_LOWER_RIGHT_PROJ;
	case LS_PARRY_LL: return BLOCKED_LOWER_LEFT_PROJ;
	default: return BLOCKED_NONE;
	}
}

extern int bg_parryDebounce[NUM_FORCE_POWER_LEVELS];

// A player can reach a swinging NPC before that NPC updates its blade.
// Contact uses the last linked pose. For recoil only, use the direction
// of travel at the end of the last uninterrupted cut, as measured at the
// point along the blade that was struck. Never sweep the old path again.
static qboolean JAR_PreviousCutMotion(const gclient_t *defender, jarBladeContact_t *response)
{
	if (!JAR_SaberPreviousFrame(defender) || (!response->saber && JAR_SaberReturned(defender)))
		return qfalse;
	const bladeInfo_t *blade = &defender->saber[response->saber].blade[response->blade];
	jarBladeSweep_t last;
	if (blade->storageTime != level.previousTime || blade->trail.lastTime != level.previousTime ||
		!JAR_BladeSweep(blade, &last, level.previousTime) || !last.travel)
		return qfalse;

	VectorCopy(last.baseDelta, response->motion[1]);
	if (last.arc)
	{
		vec3_t offset, tangent;
		VectorSubtract(response->position, blade->muzzlePoint, offset);
		const float along = fminf(last.length, fmaxf(0, DotProduct(offset, response->axis[1])));
		VectorScale(last.direction, -sinf(last.arc), tangent);
		VectorMA(tangent, cosf(last.arc), last.tangent, tangent);
		VectorMA(last.baseDelta, along * last.arc, tangent, response->motion[1]);
	}
	return qtrue;
}

static void JAR_SaberRecoil(playerState_t *ps, const jarBladeContact_t *hit, int side, qboolean broken)
{
	ps->saberMove = broken ? BG_BrokenParryForAttack(ps->saberMove) :
		JAR_SaberRebound(ps, hit->motion[side], hit->axis[1 - side]);
	// A move has already been picked. BLOCKED_ATK_BOUNCE would read the
	// new move as an old bounce and immediately transition out of it.
	ps->saberBlocked = BLOCKED_BOUNCE_MOVE;
	ps->saberEventFlags |= SEF_BLOCKED;
}

static int JAR_CutBonus(saberInfo_t *saber, int blade)
{
	return WP_SaberBladeUseSecondBladeStyle(saber, blade) ? saber->breakParryBonus2 : saber->breakParryBonus;
}

static int JAR_SaberAdvantage(gentity_t *attacker, gentity_t *defender, int power,
	int saberNum, int bladeNum, const jarBladeContact_t *hit)
{
	const int first = power + JAR_CutBonus(&attacker->client->saber[saberNum], bladeNum);
	const int second = G_PowerLevelForSaberAnim(defender, hit->saber, qtrue) +
		JAR_CutBonus(&defender->client->saber[hit->saber], hit->blade);
	return first + attacker->client->ps.fd.forcePowerLevel[FP_SABER_OFFENSE] -
		(second + defender->client->ps.fd.forcePowerLevel[FP_SABER_OFFENSE]);
}

// SP clears the parried victim's damage for this blade. MP accumulates
// several blades into one queue, and a body trace can precede the clash.
// Keep any earlier blade's hit, including its flags and contact point.
static struct {
	float damage;
	qboolean dismember;
	int knockback;
	vec3_t dir, spot;
	jarSaberSurface_t surface;
} jarEarlierHit[MAX_SABER_VICTIMS];
static int jarEarlierHitFlags;

static void JAR_BeginSaberBlade(const gentity_t *attacker)
{
	jarEarlierHitFlags = attacker->client->ps.saberEventFlags & (SEF_HITENEMY | SEF_HITOBJECT);
	for (int i = 0; i < MAX_SABER_VICTIMS; ++i)
		jarEarlierHit[i].surface.confirmed = qfalse;
	for (int i = 0; i < numVictims; ++i)
	{
		if (victimEntityNum[i] == ENTITYNUM_NONE) continue;
		jarEarlierHit[i].damage = totalDmg[i];
		jarEarlierHit[i].dismember = dismemberDmg[i];
		jarEarlierHit[i].knockback = saberKnockbackFlags[i];
		VectorCopy(dmgDir[i], jarEarlierHit[i].dir);
		VectorCopy(dmgSpot[i], jarEarlierHit[i].spot);
		const gclient_t *client = g_entities[victimEntityNum[i]].client;
		if (client)
		{
			jarEarlierHit[i].surface.index = client->g2LastSurfaceHit;
			jarEarlierHit[i].surface.time = client->g2LastSurfaceTime;
			jarEarlierHit[i].surface.confirmed = qtrue;
		}
	}
}

static void JAR_CancelParriedDamage(gentity_t *attacker, const gentity_t *defender)
{
	if (g_saberRealisticCombat.integer > 1) return;
	for (int i = 0; i < numVictims; ++i)
	{
		if (victimEntityNum[i] != defender->s.number) continue;
		JAR_RestoreSaberSurface(defender->client, &jarEarlierHit[i].surface);
		if (victimHitEffectDone[i])
		{
			totalDmg[i] = jarEarlierHit[i].damage;
			dismemberDmg[i] = jarEarlierHit[i].dismember;
			saberKnockbackFlags[i] = jarEarlierHit[i].knockback;
			VectorCopy(jarEarlierHit[i].dir, dmgDir[i]);
			VectorCopy(jarEarlierHit[i].spot, dmgSpot[i]);
		}
		else
		{
			// Never send even a zero-point hit through G_Damage.
			victimEntityNum[i] = ENTITYNUM_NONE;
			attacker->client->ps.saberEventFlags &= ~(SEF_HITENEMY | SEF_HITOBJECT);
			attacker->client->ps.saberEventFlags |= jarEarlierHitFlags;
			for (int j = 0; j < numVictims; ++j)
			{
				if (victimEntityNum[j] == ENTITYNUM_NONE) continue;
				const gentity_t *other = &g_entities[victimEntityNum[j]];
				if (other->client)
					attacker->client->ps.saberEventFlags |= other == attacker->enemy ? SEF_HITENEMY : SEF_HITOBJECT;
			}
		}
		return;
	}
}

// Only one continuous blade sweep shares a clock with its physical parry.
// 2 means no hit on this blade. An uncertain contact (-1) always survives.
typedef struct {
	float from, to;
	float first[MAX_SABER_VICTIMS];
} jarSaberHits_t;

static qboolean JAR_StartSaberHits(jarSaberHits_t *hits, const gentity_t *actor, const bladeInfo_t *cut)
{
	const playerState_t *ps = &actor->client->ps;
	if (ps->saberInFlight || ps->duelInProgress || !BG_SaberInAttackPure(ps->saberMove) ||
		g_saberRealisticCombat.integer || !JAR_CampaignActive() || !JAR_BladeHasTrail(cut, level.time) ||
		cut->trail.lastTime != level.previousTime)
		return qfalse;
	// A previous clash may have shortened the damage trail independently
	// of the two model samples used to locate the next guard.
	vec3_t tip, normal;
	VectorMA(cut->muzzlePointOld, cut->lengthMax, cut->muzzleDirOld, tip);
	if (DistanceSquared(cut->trail.base, cut->muzzlePointOld) > 0.0001f ||
		DistanceSquared(cut->trail.tip, tip) > 0.0001f)
		return qfalse;
	// JAR_BladeSweep uses only the current pose for an ambiguous half-turn.
	CrossProduct(cut->muzzleDirOld, cut->muzzleDir, normal);
	if (DotProduct(cut->muzzleDirOld, cut->muzzleDir) < 0 &&
		VectorLengthSquared(normal) <= 1e-6f * VectorLengthSquared(cut->muzzleDirOld) * VectorLengthSquared(cut->muzzleDir))
		return qfalse;
	hits->from = 0;
	hits->to = 1;
	for (int i = 0; i < MAX_SABER_VICTIMS; ++i) hits->first[i] = 2;
	return qtrue;
}

static void JAR_RecordSaberHit(jarSaberHits_t *hits, int slot, const trace_t *tr,
	const vec3_t start, const vec3_t end, const jarSaberSurface_t *surface)
{
	if (hits->first[slot] > 1 && !victimHitEffectDone[slot] && surface->confirmed)
		jarEarlierHit[slot].surface = *surface;
	// The trace can extend to 16 units and Ghoul2 replaces the box hit
	// position without updating its fraction. Project the actual contact
	// onto the original step, then map that step back to the full swing.
	vec3_t delta, impact;
	VectorSubtract(end, start, delta);
	VectorSubtract(tr->endpos, start, impact);
	const float lengthSquared = VectorLengthSquared(delta);
	const float along = DotProduct(impact, delta);
	float time = -1;
	// Starting inside the broad box does not imply starting inside the model.
	if ((surface->confirmed || (!tr->startsolid && !tr->allsolid)) && lengthSquared > 0.0001f &&
		along >= 0 && along <= lengthSquared)
		time = hits->from + (hits->to - hits->from) * (along / lengthSquared);
	if (time < hits->first[slot]) hits->first[slot] = time;
}

static qboolean JAR_OpposingSaberPair(const gentity_t *actor, const gentity_t *other)
{
	const gentity_t *npc = actor->NPC ? actor : other;
	const gentity_t *player = actor->NPC ? other : actor;
	// Use the same hostility test as blade damage. A scripted Jedi
	// attacking the party still belongs to its original faction.
	return npc->inuse && npc->health > 0 && npc->NPC && npc->client &&
		NPC_PlayerInPlay(player) &&
		!(player->r.svFlags & SVF_BOT) && player->client->ps.pm_type == PM_NORMAL &&
		!player->client->ps.duelInProgress && !player->client->ps.m_iVehicleNum &&
		JAR_CampaignSaberTarget(npc, player);
}

// SP applies only body hits preceding the stopping blade. Preserve a
// continuing attack, prior blades, allies, scenery and other MP fights.
static void JAR_StopSaberHits(gentity_t *attacker, const gentity_t *guard,
	const jarSaberHits_t *hits, float time, qboolean startedLock)
{
	const playerState_t *ps = &attacker->client->ps;
	// A new lock stops the cut without queuing a rebound. Its partner
	// also keeps only hits preceding the contact, as in SP.
	if (!hits || !numVictims) return;
	if (!startedLock && (ps->saberBlocked != BLOCKED_BOUNCE_MOVE || BG_SaberInAttackPure(ps->saberMove)))
		return;
	if (!JAR_OpposingSaberPair(attacker, guard))
		return;
	for (int i = 0; i < numVictims; ++i)
	{
		// Adjacent floats can describe the same physical contact.
		if (hits->first[i] > 1 || hits->first[i] + 0.00001f < time ||
			victimEntityNum[i] == ENTITYNUM_NONE) continue;
		const gentity_t *victim = &g_entities[victimEntityNum[i]];
		if ((startedLock || victim != guard) && JAR_OpposingSaberPair(attacker, victim))
			JAR_CancelParriedDamage(attacker, victim);
	}
}

// Like SP WP_SaberBlockNonRandom, a fresh contact from ready starts the
// Jedi's defense clock. A queued or playing guard already had its turn.
static void JAR_JediContactRecovery(gentity_t *defender)
{
	playerState_t *ps = &defender->client->ps;
	if (ps->saberMove != LS_READY || ps->saberBlocked != BLOCKED_NONE ||
		!JAR_JediCanTimeGuard(defender))
		return;

	const int until = level.time + JAR_JediGuardTime(defender, EVASION_PARRY, g_npcspskill.integer);
	if (ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] < until)
		ps->fd.forcePowerDebounce[FP_SABER_DEFENSE] = until;
}

// SP WP_SaberParry turns the defender against the attacker after a
// successful parry. A prediction alone must never change opponents.
static void JAR_ParriedPlayer(gentity_t *defender, gentity_t *attacker)
{
	gentity_t *opponent = defender->enemy;
	if (defender->s.eType != ET_NPC || attacker->s.eType != ET_PLAYER || attacker == opponent ||
		!NPC_PlayerInPlay(opponent) || !NPC_PlayerInPlay(attacker) ||
		((opponent->r.svFlags | attacker->r.svFlags) & SVF_BOT) ||
		attacker->client->ps.pm_type != PM_NORMAL || (attacker->client->ps.pm_flags & PMF_FOLLOW) ||
		(attacker->s.eFlags & EF_NODRAW) || (attacker->flags & FL_DONT_SHOOT) ||
		!JAR_JediCanTimeGuard(defender) || !JAR_JediFreeToChoose(defender) ||
		!NPC_ValidEnemyFor(defender, attacker))
		return;

	// MP clears the old goal inside G_SetEnemy. Clearing first would
	// replay the first sighting script and impose a new attack delay.
	G_SetEnemy(defender, attacker);
	// NPC_PickEnemy skips the last opponent. A parry can bring that
	// player back into focus before the next scheduled enemy check.
	if (defender->enemy == attacker && defender->lastEnemy == attacker)
		defender->lastEnemy = NULL;
	if (d_JediAI.integer >= 2 && defender->enemy == attacker)
		trap->Print("Jedi focus %d after parry at %d opponent %d attacker %d\n",
			defender->s.number, level.time, opponent->s.number, attacker->s.number);
}

// d_JediAI 2 records the two actual inputs to the response, including a
// previous cut recovered for recoil only. Keep each clash together. Nine
// significant digits round-trip the floats across the move thresholds.
static void JAR_LogBladeContact(const gentity_t *attacker, const gentity_t *defender,
	int saberNum, int bladeNum, int attack, int defense, const jarBladeContact_t *hit, qboolean recovered)
{
	char seats[2][768];
	for (int i = 0; i < 2; ++i)
	{
		const gentity_t *actor = i ? defender : attacker;
		const playerState_t *ps = &actor->client->ps;
		const int saber = i ? hit->saber : saberNum, index = i ? hit->blade : bladeNum;
		const bladeInfo_t *blade = &actor->client->saber[saber].blade[index];
		Com_sprintf(seats[i], sizeof(seats[i]),
			"%d:%d:%d type %d move %d>%d blocked %d recovery %d yaw %.9g origin %.9g %.9g %.9g height %d "
			"motion %.9g %.9g %.9g axis %.9g %.9g %.9g sample %d %d length %.9g "
			"old %.9g %.9g %.9g %.9g %.9g %.9g new %.9g %.9g %.9g %.9g %.9g %.9g",
			actor->s.number, saber, index, actor->s.eType, i ? defense : attack, ps->saberMove,
			ps->saberBlocked, ps->weaponTime, ps->viewangles[YAW],
			ps->origin[0], ps->origin[1], ps->origin[2], ps->viewheight,
			hit->motion[i][0], hit->motion[i][1], hit->motion[i][2],
			hit->axis[i][0], hit->axis[i][1], hit->axis[i][2],
			blade->storageTime, blade->trail.lastTime, blade->lengthMax,
			blade->muzzlePointOld[0], blade->muzzlePointOld[1], blade->muzzlePointOld[2],
			blade->muzzleDirOld[0], blade->muzzleDirOld[1], blade->muzzleDirOld[2],
			blade->muzzlePoint[0], blade->muzzlePoint[1], blade->muzzlePoint[2],
			blade->muzzleDir[0], blade->muzzleDir[1], blade->muzzleDir[2]);
	}
	trap->Print("Jedi blade v1 at %d prev %d t %.9g point %.9g %.9g %.9g normal %.9g %.9g %.9g "
		"recovered %d a %s d %s\n", level.time, level.previousTime, hit->time,
		hit->position[0], hit->position[1], hit->position[2], hit->normal[0], hit->normal[1], hit->normal[2],
		recovered, seats[0], seats[1]);
}

static void JAR_SaberResolve(gentity_t *attacker, gentity_t *defender, int power,
	int saberNum, int bladeNum, const jarBladeContact_t *hit)
{
	playerState_t *a = &attacker->client->ps, *d = &defender->client->ps;
	const int attack = a->saberMove, defense = d->saberMove;
	const qboolean offhandParry = saberNum == 1 && a->saberInFlight;
	jarBladeContact_t response;
	qboolean recovered = qfalse;
	if (JAR_CommittedTombCast(defender))
	{
		// A physical blade can turn the attack. The casting hand cannot
		// choose a guard, start a counter or shorten the warning.
		JAR_SaberRecoil(a, hit, 0, qfalse);
	}
	else if (BG_SaberInAttackPure(defense))
	{
		// Compare the two actual cuts symmetrically. In the MP fallback
		// attackAdv < 1 consumes both ties and single-point losses.
		const int advantage = JAR_SaberAdvantage(attacker, defender, power, saberNum, bladeNum, hit);
		if (advantage <= 0) JAR_SaberRecoil(a, hit, 0, advantage < -1);
		if (advantage >= 0)
		{
			response = *hit;
			if (advantage <= 1) recovered = JAR_PreviousCutMotion(defender->client, &response);
			JAR_SaberRecoil(d, &response, 1, advantage > 1);
		}
		if (!advantage)
		{
			a->saberEventFlags |= SEF_DEFLECTED;
			d->saberEventFlags |= SEF_DEFLECTED;
		}
	}
	else
	{
		const int guard = JAR_SaberGuard(d, hit->position);
		const int rank = d->fd.forcePowerLevel[FP_SABER_DEFENSE];
		// SP preserves an NPC's pending guard but clears each parried
		// cut's damage. Keep that handoff for both campaign roles.
		const qboolean queued = d->saberBlocked == BLOCKED_BOUNCE_MOVE;
		const qboolean covering = defense == guard && d->weaponTime > 0;
		// SP still lets the defender parry a held left blade when the
		// primary is away. Only the defender reacts to that contact.
		const qboolean counter = !offhandParry && !queued && covering && rank >= FORCE_LEVEL_3;
		if (!offhandParry) JAR_SaberRecoil(a, hit, 0, counter);
		d->saberEventFlags |= SEF_PARRIED;
		JAR_ParriedPlayer(defender, attacker);
		if (counter)
		{
			d->saberMove = G_KnockawayForParry(guard);
			d->saberBlocked = BLOCKED_BOUNCE_MOVE;
		}
		else if (!queued && !covering)
		{
			if (defender->s.eType == ET_NPC)
				JAR_JediContactRecovery(defender);
			d->saberMove = guard;
			d->saberBlocked = BLOCKED_BOUNCE_MOVE;
			// MP does not transmit FP_SABER_DEFENSE. Send the remaining
			// recovery via weaponTime, which prediction can count down.
			if (defender->s.eType == ET_PLAYER)
				d->weaponTime = bg_parryDebounce[rank >= 0 && rank <= FORCE_LEVEL_3 ? rank : 0];
		}
	}
	jarOffhandParry_t *record = offhandParry ? JAR_OffhandRecord(attacker, defender) : NULL;
	if (record)
	{
		if (!JAR_SameOffhandCut(record, attacker->client, defender->client))
		{
			record->start = level.time;
			record->move = a->saberMove;
			record->flip = a->torsoFlip;
			record->blades = 0;
		}
		record->blades |= 1u << bladeNum;
	}
	if (offhandParry || a->saberBlocked == BLOCKED_BOUNCE_MOVE)
		JAR_CancelParriedDamage(attacker, defender);
	if (d_JediAI.integer)
		trap->Print("Jedi contact %d:%d:%d vs %d:%d:%d at %d t %.3f moves %d>%d %d>%d blocked %d %d recovery %d\n",
			attacker->s.number, saberNum, bladeNum, defender->s.number, hit->saber, hit->blade,
			level.time, hit->time, attack, a->saberMove, defense, d->saberMove,
			a->saberBlocked, d->saberBlocked, d->weaponTime);
	if (d_JediAI.integer >= 2)
		JAR_LogBladeContact(attacker, defender, saberNum, bladeNum, attack, defense,
			recovered ? &response : hit, recovered);
}
