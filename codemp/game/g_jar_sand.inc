// SPDX-License-Identifier: GPL-2.0-only
// Sand creature pursuit and capture. Included by g_jar_specialists.inc.
// A sand creature feels movement on the world. Do not give its enemy
// pointer to a thermal detonator. Projectiles can disappear between two
// decisions, and their slots can be reused for a new NPC or projectile.
static gentity_t *NPC_SandLure(gNPC_t *ai)
{
	const int number = ai->sand.lure;
	if (number < MAX_CLIENTS || number >= ENTITYNUM_WORLD ||
		ai->sand.lureEpoch != JAR_MP_EntityEpoch(number))
		return NULL;
	gentity_t *lure = &g_entities[number];
	return lure->inuse && lure->s.eType == ET_MISSILE && lure->s.weapon == WP_THERMAL ? lure : NULL;
}

static qboolean NPC_SandPrey(gentity_t *other)
{
	return NPC_SpecialistHostile(other) && other->client->NPC_class != CLASS_SAND_CREATURE &&
		!(other->flags & FL_NOTARGET) && !(other->client->ps.eFlags & EF_NODRAW) &&
		!(other->client->ps.eFlags2 & EF2_HELD_BY_MONSTER) && !other->client->ps.m_iVehicleNum &&
		!other->client->ps.heldByClient && !other->client->grappleState;
}

static qboolean NPC_SandGrounded(const gentity_t *target)
{
	return !target->client || target->client->ps.groundEntityNum == ENTITYNUM_WORLD;
}

static float NPC_SandMotion(const gentity_t *target)
{
	return target->client ? VectorLengthSquared(target->client->ps.velocity) : VectorLengthSquared(target->s.pos.trDelta);
}

static void NPC_SandRemember(const gentity_t *other)
{
	gNPC_t *ai = NPCS.NPCInfo;
	VectorCopy(other->r.currentOrigin, ai->enemyLastSeenLocation);
	ai->enemyLastSeenTime = level.time;
}

static void NPC_SandListen(void)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	if (npc->enemy && (!NPC_SandPrey(npc->enemy) || level.time - ai->enemyLastSeenTime > 10000))
		G_ClearEnemy(npc);
	gentity_t *target = npc->enemy ? npc->enemy : NPC_SandLure(ai);
	if (target && NPC_SandGrounded(target) && JAR_CampaignActorInTurf(npc, target->r.currentOrigin))
	{
		// Keep following a moving target at the lower pursuit threshold.
		// Stopping, jumping or climbing on a rock leaves only the last cue.
		const float speed2 = NPC_SandMotion(target);
		if (speed2 > 0 && speed2 - DistanceSquared(npc->r.currentOrigin, target->r.currentOrigin) >= -37500)
			NPC_SandRemember(target);
	}
	if (target && ai->enemyLastSeenTime && level.time - ai->enemyLastSeenTime <= 5000)
		return;
	if (!(ai->scriptFlags & SCF_IGNORE_ALERTS))
	{
		const int index = NPC_CheckAlertEvents(qfalse, qtrue, ai->lastAlertID, qfalse, AEL_MINOR);
		if (index >= 0)
		{
			const alertEvent_t *sound = &level.alertEvents[index];
			ai->lastAlertID = sound->ID;
			if (NPC_SandPrey(sound->owner) && JAR_CampaignActorInTurf(npc, sound->position))
			{
				VectorCopy(sound->position, ai->enemyLastSeenLocation);
				ai->enemyLastSeenLocation[2] -= npc->r.mins[2];
				ai->enemyLastSeenTime = sound->timestamp;
			}
		}
	}
	const float radius = ai->stats.earshot;
	if (radius <= 0) return;
	vec3_t mins, maxs;
	for (int k = 0; k < 3; ++k)
	{
		mins[k] = npc->r.currentOrigin[k] - radius;
		maxs[k] = npc->r.currentOrigin[k] + radius;
	}
	int nearby[MAX_GENTITIES];
	const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	gentity_t *best = NULL;
	float bestScore = 0;
	for (int i = 0; i < count; ++i)
	{
		gentity_t *other = &g_entities[nearby[i]];
		if (!other->inuse || other == npc || (other->flags & FL_NOTARGET))
			continue;
		if (other->client ? (!NPC_SandPrey(other) || !NPC_SandGrounded(other)) :
			(other->s.eType != ET_MISSILE || other->s.weapon != WP_THERMAL))
			continue;
		const float score = NPC_SandMotion(other) - DistanceSquared(npc->r.currentOrigin, other->r.currentOrigin);
		if (score <= bestScore || !JAR_CampaignActorInTurf(npc, other->r.currentOrigin))
			continue;
		bestScore = score;
		best = other;
	}
	if (!best) return;
	if (best->client)
	{
		if (npc->enemy != best) G_SetEnemy(npc, best);
		if (npc->enemy != best) return;
		ai->sand.lure = ENTITYNUM_NONE;
	}
	else
	{
		if (npc->enemy) G_ClearEnemy(npc);
		ai->sand.lure = best->s.number;
		ai->sand.lureEpoch = JAR_MP_EntityEpoch(best->s.number);
	}
	NPC_SandRemember(best);
}

static void NPC_SandSurface(qboolean visible)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	const int buriedMask = CONTENTS_SOLID | CONTENTS_MONSTERCLIP;
	if (visible)
	{
		if (!(ps->eFlags & EF_NODRAW) && npc->r.contents) return;
		ps->eFlags &= ~EF_NODRAW;
		npc->s.eFlags &= ~EF_NODRAW;
		// An attack may start directly beneath another player.
		trace_t tr;
		trap->Trace(&tr, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, npc->r.currentOrigin,
			npc->s.number, MASK_NPCSOLID, qfalse, 0, 0);
		npc->r.contents = tr.startsolid ? CONTENTS_CORPSE : CONTENTS_BODY;
		npc->clipmask = tr.startsolid ? buriedMask : MASK_NPCSOLID;
	}
	else
	{
		if ((ps->eFlags & EF_NODRAW) && !npc->r.contents && npc->clipmask == buriedMask) return;
		ps->eFlags |= EF_NODRAW;
		npc->s.eFlags |= EF_NODRAW;
		npc->r.contents = 0;
		npc->clipmask = buriedMask;
	}
	trap->LinkEntity((sharedEntity_t *)npc);
}

static void NPC_SandShake(int duration, float strength)
{
	gentity_t *npc = NPCS.NPC;
	for (int i = 0; i < level.maxclients; ++i)
	{
		gentity_t *player = &g_entities[i];
		if (!NPC_PlayerInPlay(player)) continue;
		const float distance = Distance(npc->r.currentOrigin, player->r.currentOrigin);
		if (distance < 256)
			G_ScreenShake(npc->r.currentOrigin, player, strength * distance / 256, duration, qfalse);
	}
}

// The bite radius is tiny. Test the relative motion since the preceding
// decision so two running actors cannot pass through each other between
// frames. Discard stale samples, teleports and replacements in the same slot.
static qboolean NPC_SandContact(gentity_t *target, const vec3_t offset)
{
	gNPC_t *ai = NPCS.NPCInfo;
	const unsigned epoch = JAR_MP_EntityEpoch(target->s.number);
	const int elapsed = level.time - ai->sand.sampleAt;
	vec3_t nearest;
	VectorCopy(offset, nearest);
	if (ai->sand.sampleAt && elapsed > 0 && elapsed <= 180 && ai->sand.sampleNumber == target->s.number &&
		ai->sand.sampleEpoch == epoch && ai->sand.teleport == (target->s.eFlags & EF_TELEPORT_BIT) &&
		DistanceSquared(offset, ai->sand.previous) < 128 * 128)
	{
		vec3_t delta;
		VectorSubtract(offset, ai->sand.previous, delta);
		const float step = VectorLengthSquared(delta);
		if (step > 0)
		{
			const float t = Com_Clamp(0, 1, -DotProduct(delta, ai->sand.previous) / step);
			VectorMA(ai->sand.previous, t, delta, nearest);
		}
	}
	VectorCopy(offset, ai->sand.previous);
	ai->sand.sampleAt = level.time;
	ai->sand.sampleNumber = target->s.number;
	ai->sand.sampleEpoch = epoch;
	ai->sand.teleport = target->s.eFlags & EF_TELEPORT_BIT;
	return VectorLengthSquared(nearest) < 128;
}

static void NPC_SandChase(vec3_t heading, float range, qboolean hunt, vec3_t sand)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	playerState_t *ps = &npc->client->ps;
	if (range * range < 128 || !(ai->scriptFlags & SCF_CHASE_ENEMIES)) return;
	vec3_t next;
	VectorMA(npc->r.currentOrigin, ai->stats.runSpeed * 0.1f, heading, next);
	if (!JAR_CampaignActorInTurf(npc, next)) return;
	trace_t path;
	if (NPC_SafeTacticalStep(heading, &path))
		NPC_TacticalWalk(heading);
	else
		NPC_TacticalMove(heading, qtrue);
	if (!NPCS.ucmd.forwardmove && !NPCS.ucmd.rightmove) return;
	if (hunt)
	{
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		ps->speed = ai->stats.walkSpeed;
	}
	else
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;

	if (TIMER_Done(npc, "sandRise") && TIMER_Done(npc, "sandNextRise") && !Q_irand(0, 10))
	{
		trap->Trace(&path, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, npc->r.currentOrigin,
			npc->s.number, MASK_NPCSOLID, qfalse, 0, 0);
		if (!path.startsolid && !path.allsolid)
		{
			NPC_SandSurface(qtrue);
			NPC_SetAnim(npc, SETANIM_BOTH, BOTH_WALK2, SETANIM_FLAG_HOLD | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART);
			TIMER_Set(npc, "sandRise", ps->legsTimer);
			TIMER_Set(npc, "sandNextRise", ps->legsTimer + Q_irand(0, 10000));
		}
	}
	if (TIMER_Done(npc, "sandTrail"))
	{
		vec3_t up = {0, 0, 1};
		const char *effect = TIMER_Done(npc, "sandRise") ? "env/sand_move" : "env/sand_move_breach";
		G_PlayEffectID(G_EffectIndex(effect), sand, up);
		NPC_SandShake(250, 0.75f);
		TIMER_Set(npc, "sandTrail", 150);
	}
	npc->s.loopSound = G_SoundIndex("sound/chars/sand_creature/slither.wav");
}

// Detach before applying damage. The usual co-op down, revive and
// checkpoint paths must see a player on the ground, never a captive.
void SandCreature_DropVictim(gentity_t *self)
{
	if (!self || !self->client || self->client->NPC_class != CLASS_SAND_CREATURE ||
		!self->NPC || !self->NPC->sand.holding) return;
	gNPC_t *ai = self->NPC;
	gentity_t *victim = self->activator;
	ai->sand.holding = qfalse;
	ai->sand.sampleAt = 0;
	self->activator = NULL;
	if (self->enemy == victim && !(ai->scriptFlags & SCF_LOCKED_ENEMY))
		G_ClearEnemy(self);
	TIMER_Set(self, "sandRest", 2000);
	if (!G_MonsterLinked(self, victim) || ai->sand.captiveEpoch != JAR_MP_EntityEpoch(victim->s.number))
		return;

	playerState_t *ps = &victim->client->ps;
	ps->eFlags2 &= ~EF2_HELD_BY_MONSTER;
	ps->hasLookTarget = qfalse;
	ps->lookTarget = ENTITYNUM_NONE;
	ps->viewangles[PITCH] = ps->viewangles[ROLL] = 0;
	if (victim->health <= 0 || (victim->s.number < MAX_CLIENTS && !NPC_PlayerInPlay(victim)))
		return;
	vec3_t landing;
	if (G_MonsterLanding(self, victim, landing))
	{
		G_SetOrigin(victim, landing);
		VectorCopy(landing, ps->origin);
		trap->LinkEntity((sharedEntity_t *)victim);
	}
	ps->groundEntityNum = ENTITYNUM_NONE;
	ps->legsTimer = ps->torsoTimer = 0;
	ps->weaponTime = 0;
	VectorClear(ps->velocity);
	SetClientViewAngle(victim, ps->viewangles);
	G_SetAngles(victim, ps->viewangles);
	if (victim->NPC) victim->NPC->nextBStateThink = level.time;
}

// A blast can force a breach, but cannot reveal its distant thrower.
void NPC_SandPain(int damage)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = npc->NPC;
	SandCreature_DropVictim(npc);
	if (npc->enemy && !NPC_KeepsScriptEnemy(npc)) G_ClearEnemy(npc);
	ai->enemyLastSeenTime = ai->sand.sampleAt = 0;
	ai->sand.lure = ENTITYNUM_NONE;
	if (damage < 0 || npc->painDebounceTime > level.time || !JAR_MP_AutonomousNPC(npc) ||
		ai->behaviorState != BS_DEFAULT || JAR_SceneActive())
		return;
	TIMER_Remove(npc, "sandRise");
	TIMER_Remove(npc, "sandBreach");
	NPC_SandSurface(qtrue);
	NPC_SetAnim(npc, SETANIM_BOTH, Q_irand(BOTH_ATTACK1, BOTH_ATTACK2),
		SETANIM_FLAG_RESTART | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
	G_AddEvent(npc, EV_PAIN, Q_irand(0, 100));
	const int duration = npc->client->ps.legsTimer;
	npc->painDebounceTime = level.time + duration + Q_irand(500, 2000);
	NPC_SandShake(duration, 2.0f);
}

static void NPC_SandFinish(gentity_t *npc)
{
	gentity_t *victim = npc->activator;
	const qboolean bite = G_MonsterLinked(npc, victim) && victim->health > 0 &&
		npc->NPC->sand.captiveEpoch == JAR_MP_EntityEpoch(victim->s.number) &&
		(victim->NPC || NPC_PlayerInPlay(victim));
	SandCreature_DropVictim(npc);
	if (!bite) return;
	G_Damage(victim, npc, npc, vec3_origin, victim->r.currentOrigin, victim->health + 10,
		DAMAGE_NO_KNOCKBACK | DAMAGE_NO_ARMOR | DAMAGE_NO_HIT_LOC, MOD_MELEE);
}

static void NPC_SandCatch(gentity_t *target)
{
	gentity_t *npc = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	playerState_t *ps = &target->client->ps;
	if (!BG_AttachToMonster(npc->ghoul2, npc->client->ps.viewangles[YAW], npc->r.currentOrigin,
		level.time, NULL, npc->modelScale, CLASS_SAND_CREATURE, qfalse, NULL, NULL, NULL))
	{
		// A custom model without a mouth attachment can still bite.
		NPC_SpecialistHit(target, 65, 78);
		return;
	}
	if (ps->weapon == WP_SABER) WP_DeactivateSaber(target, qtrue);
	ai->sand.holding = qtrue;
	ai->sand.releaseBy = level.time + npc->client->ps.legsTimer + 300;
	ai->sand.captiveEpoch = JAR_MP_EntityEpoch(target->s.number);
	npc->activator = target;
	ps->eFlags2 |= EF2_HELD_BY_MONSTER;
	ps->hasLookTarget = qtrue;
	ps->lookTarget = npc->s.number;
	ps->groundEntityNum = ENTITYNUM_NONE;
	VectorClear(ps->velocity);
	G_AddEvent(target, Q_irand(EV_DEATH1, EV_DEATH3), 0);
	NPC_SetAnim(target, SETANIM_LEGS, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
	NPC_SetAnim(target, SETANIM_TORSO, BOTH_FALLDEATH1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
}

static void NPC_SandAttack(gentity_t *target, qboolean miss, vec3_t sand)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	const int anim = miss ? BOTH_ATTACK1 : Q_irand(BOTH_ATTACK1, BOTH_ATTACK2);
	NPC_SandSurface(qtrue);
	NPC_SetAnim(npc, SETANIM_BOTH, anim, SETANIM_FLAG_HOLD | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART);
	const int duration = ps->legsTimer > 0 ? ps->legsTimer : (anim == BOTH_ATTACK1 ? 2000 : 4500);
	VectorClear(ps->velocity);
	TIMER_Set(npc, "sandBreach", duration);
	TIMER_Set(npc, "sandRest", duration + 100);
	NPCS.NPCInfo->sand.sampleAt = 0;
	vec3_t up = {0, 0, 1};
	G_PlayEffectID(G_EffectIndex("env/sand_move_breach"), sand, up);
	G_Sound(npc, CHAN_BODY, G_SoundIndex("sound/chars/sand_creature/surface1.mp3"));
	NPC_SandShake(duration, 1.5f);

	if (!miss)
	{
		G_Sound(npc, CHAN_BODY, G_SoundIndex("sound/chars/sand_creature/bite.mp3"));
		NPC_SandCatch(target);
		return;
	}
	VectorCopy(npc->r.currentOrigin, NPCS.NPCInfo->sand.lastMiss);
	TIMER_Set(npc, "sandNextMiss", Q_irand(3000, 10000));
	if (g_npcspskill.integer < 1 || target->client->ps.groundEntityNum == ENTITYNUM_NONE ||
		(target->flags & FL_NO_KNOCKBACK)) return;
	vec3_t push;
	VectorSubtract(target->r.currentOrigin, npc->r.currentOrigin, push);
	push[2] = fmaxf(30, push[2]);
	const float distance = VectorNormalize(push);
	if (distance >= 200) return;
	G_Throw(target, push, fminf(45, 20 + (200 - distance) * 0.4f));
	if (g_npcspskill.integer > 1 && Q_flrand(50, 150) > distance)
		G_Knockdown(target);
}

static void NPC_SandHunter(qboolean locked)
{
	gentity_t *npc = NPCS.NPC;
	playerState_t *ps = &NPCS.client->ps;
	gNPC_t *ai = NPCS.NPCInfo;
	vec3_t up = {0, 0, 1}, sand;
	VectorCopy(npc->r.currentOrigin, sand);
	sand[2] += npc->r.mins[2] + 2;
	npc->s.loopSound = 0;
	if (!TIMER_Done(npc, "sandBreach"))
	{
		if (ps->legsTimer > 3700 || (ps->legsTimer > 1600 && ps->legsTimer < 1900))
		{
			sand[2] = npc->r.currentOrigin[2] - 40;
			G_PlayEffectID(G_EffectIndex("env/sand_spray"), sand, up);
		}
		return;
	}
	if (ai->sand.holding)
	{
		NPC_SandFinish(npc);
		return;
	}
	const qboolean rising = !TIMER_Done(npc, "sandRise");
	NPC_SandSurface(rising);
	if (!rising && TIMER_Done(npc, "sandVoice"))
	{
		G_Sound(npc, CHAN_VOICE, G_SoundIndex(va("sound/chars/sand_creature/voice%d.mp3", Q_irand(1, 3))));
		TIMER_Set(npc, "sandVoice", Q_irand(3000, 10000));
	}

	if (locked)
	{
		// Scripted traps know their victim, even when motionless.
		if (!NPC_SandPrey(npc->enemy) || !JAR_CampaignActorInTurf(npc, npc->enemy->r.currentOrigin)) return;
		NPC_SandRemember(npc->enemy);
	}
	else if (ai->scriptFlags & SCF_LOOK_FOR_ENEMIES)
		NPC_SandListen();
	else
		return;

	if (!ai->enemyLastSeenTime || !JAR_CampaignActorInTurf(npc, ai->enemyLastSeenLocation)) return;
	vec3_t heading;
	VectorSubtract(ai->enemyLastSeenLocation, npc->r.currentOrigin, heading);
	heading[2] = 0;
	const float range = VectorNormalize(heading);
	if (range > 1) ai->desiredYaw = vectoyaw(heading);
	NPC_UpdateAngles(qtrue, qtrue);
	if (ps->groundEntityNum == ENTITYNUM_NONE) return;
	const int age = level.time - ai->enemyLastSeenTime;
	if (npc->enemy && !rising && (locked || NPC_SandGrounded(npc->enemy)) &&
		TIMER_Done(npc, "sandRest") && JAR_CampaignActorInTurf(npc, npc->enemy->r.currentOrigin))
	{
		vec3_t offset;
		VectorSubtract(npc->enemy->r.currentOrigin, npc->r.currentOrigin, offset);
		const float distance2 = VectorLengthSquared(offset);
		const qboolean contact = NPC_SandContact(npc->enemy, offset);
		const qboolean miss = !contact && !locked && distance2 > 100 * 100 && distance2 < 500 * 500 &&
			TIMER_Done(npc, "sandNextMiss") && !VectorCompare(ai->sand.lastMiss, npc->r.currentOrigin) &&
			!Q_irand(0, 10);
		if ((contact || miss) && NPC_ClearLOS4(npc->enemy))
		{
			if (contact)
			{
				ai->desiredYaw = ps->viewangles[YAW] = npc->enemy->client->ps.viewangles[YAW];
				SetClientViewAngle(npc, ps->viewangles);
			}
			NPC_SandAttack(npc->enemy, miss, sand);
			return;
		}
	}
	const qboolean hunt = !npc->enemy && !NPC_SandLure(ai);
	if (age <= (hunt ? 5000 : 3000))
		NPC_SandChase(heading, range, hunt, sand);
}
