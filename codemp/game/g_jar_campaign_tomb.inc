// SPDX-License-Identifier: GPL-2.0-only
// The stock duel scripts use the last health point to switch actors. Only
// those combatants, never their doubles or sandbox spawns, use these moves.
// Actor timers and count are already part of the campaign checkpoint.
enum { JAR_TOMB_SCEPTER = 1, JAR_TOMB_SWORD };
enum { JAR_TOMB_HEAL_MS = 4050, JAR_TOMB_GUARD_MS = JAR_TOMB_HEAL_MS + 10000 };

static int JAR_TombRole(const gentity_t *actor)
{
	if (!VALIDSTRING(actor->NPC_type))
		return 0;
	if ((JAR_BossName(actor,"npc_tavion_firstboss_LS") ||
		 JAR_BossName(actor,"npc_tavion_firstboss_DS")) && !Q_stricmp(actor->NPC_type,"tavion_scepter"))
		return JAR_TOMB_SCEPTER;
	if (JAR_BossName(actor,"tavion_ragnos") && !Q_stricmp(actor->NPC_type,"tavion_sith_sword"))
		return JAR_TOMB_SWORD;
	return 0;
}

static void JAR_TombEffect(const char *name, vec3_t point)
{
	if (G_HasFreeEntitySlots(2))
		G_PlayEffectID(G_EffectIndex(name),point,(vec3_t){-90,0,0});
}

static void JAR_TombPose(gentity_t *actor, int animation, int duration)
{
	playerState_t *ps = &actor->client->ps;
	NPC_SetAnim(actor,SETANIM_BOTH,animation,SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
	// Pmove can consume up to a second of old commands after a restore.
	// Start this pose now and hold through the next AI tick at the phase
	// boundary. The cast and damage timers keep their original deadlines.
	int hold = duration;
	if (animation != BOTH_STAND1)
		hold += Com_Clampi(0,1000,level.time - ps->commandTime) + FRAMETIME;
	ps->legsTimer = ps->torsoTimer = hold;
	ps->weaponTime = duration;
	actor->painDebounceTime = level.time + duration;
	VectorClear(ps->velocity);
	VectorClear(ps->moveDir);
}

static qboolean JAR_TombRecharge(gentity_t *actor, qboolean lethal)
{
	// Stock gives a sword wielder a chance to recharge even on a lethal
	// first hit. Never hold the ending hostage to a subsequent charge.
	if (!VALIDSTRING(actor->behaviorSet[BSET_DEATH]) || JAR_SceneActive() ||
		!TIMER_Done(actor,"jarSwordReady"))
		return qfalse;
	if (TIMER_Exists(actor,"jarSwordReady")) {
		if (lethal || actor->count <= 0)
			return qfalse;
	} else {
		actor->count = 2*Com_Clampi(0,2,g_npcspskill.integer);
		if (!actor->count) actor->count = 1;
	}
	TIMER_Set(actor,"jarSwordReady",JAR_TOMB_GUARD_MS + Q_irand(10000,20000));
	if (!TIMER_Exists(actor,"jarSwordReady"))
		return qfalse;
	--actor->count;
	TIMER_Set(actor,"jarSwordHeal",JAR_TOMB_HEAL_MS);
	TIMER_Set(actor,"jarSwordGuard",JAR_TOMB_GUARD_MS);
	JAR_TombPose(actor,BOTH_TAVION_SWORDPOWER,JAR_TOMB_HEAL_MS);
	G_SoundOnEnt(actor,CHAN_ITEM,"sound/weapons/scepter/recharge.wav");
	if (trap->Cvar_VariableIntegerValue("developer")) trap->Print("Campaign Sith sword recharge started\n");
	return qtrue;
}

static qboolean JAR_TombSword(gentity_t *actor)
{
	if (!TIMER_Done(actor,"jarSwordGuard") && TIMER_Done(actor,"jarSwordGlow")) {
		TIMER_Set(actor,"jarSwordGlow",500);
		JAR_TombEffect("scepter/invincibility",actor->r.currentOrigin);
	}
	if (TIMER_Exists(actor,"jarSwordHeal")) {
		if (TIMER_Done2(actor,"jarSwordHeal",qtrue)) {
			// End the stock animation explicitly, including after a reload.
			JAR_TombPose(actor,BOTH_STAND1,100);
			if (trap->Cvar_VariableIntegerValue("developer")) trap->Print("Campaign Sith sword recharge complete\n");
			return qtrue;
		}
		if (TIMER_Done(actor,"jarSwordPulse")) {
			const int max = actor->client->ps.stats[STAT_MAX_HEALTH];
			TIMER_Set(actor,"jarSwordPulse",100);
			actor->health = Com_Clampi(1,max,actor->health + Q_irand(1,2));
			actor->client->ps.stats[STAT_HEALTH] = actor->health;
			JAR_TombEffect("scepter/recharge",actor->r.currentOrigin);
		}
		return qtrue;
	}
	return actor->health < 100 && actor->enemy && actor->client->ps.groundEntityNum != ENTITYNUM_NONE &&
		JAR_TombRecharge(actor,qfalse);
}

static qboolean JAR_TombTarget(gentity_t *player)
{
	return player->s.number < level.maxclients && player->inuse && player->client && player->health > 0 &&
		player->client->pers.connected == CON_CONNECTED && player->client->sess.sessionTeam != TEAM_SPECTATOR &&
		player->client->ps.pm_type != PM_DEAD && !(player->s.eFlags & EF_NODRAW) &&
		!(player->flags & (FL_NOTARGET|FL_DONT_SHOOT|FL_GODMODE));
}

static qboolean JAR_TombVisible(gentity_t *actor, const vec3_t source, gentity_t *player)
{
	trace_t trace;
	trap->Trace(&trace,source,NULL,NULL,player->r.currentOrigin,actor->s.number,MASK_OPAQUE,qfalse,0,0);
	return !trace.startsolid && !trace.allsolid && (trace.fraction == 1 || trace.entityNum == player->s.number);
}

static gentity_t *JAR_TombNearest(gentity_t *actor)
{
	gentity_t *target = NULL;
	float best = 512.0f*512.0f;
	for (int i=0; i<level.maxclients; ++i) {
		gentity_t *player = &g_entities[i];
		if (!JAR_TombTarget(player) || ((actor->NPC->scriptFlags & SCF_LOCKED_ENEMY) && actor->enemy != player))
			continue;
		float distance = DistanceSquared(player->r.currentOrigin,actor->r.currentOrigin);
		if (distance < best && JAR_TombVisible(actor,actor->r.currentOrigin,player)) {
			best = distance;
			target = player;
		}
	}
	return target;
}

static void JAR_TombSlam(gentity_t *actor)
{
	vec3_t point;
	VectorCopy(actor->r.currentOrigin,point);
	point[2] += actor->r.mins[2]+2;
	JAR_TombEffect("scepter/slam",point);
	if (trap->Cvar_VariableIntegerValue("developer")) trap->Print("Campaign scepter slam landed\n");
	for (int i=0; i<level.maxclients; ++i) {
		gentity_t *player = &g_entities[i];
		if (!JAR_TombTarget(player))
			continue;
		vec3_t dir;
		VectorSubtract(player->r.currentOrigin,point,dir);
		const float distance = VectorNormalize(dir);
		if (distance > 300 || !JAR_TombVisible(actor,point,player))
			continue;
		if (distance < 150)
			G_Damage(player,actor,actor,dir,point,Q_irand(20,30),DAMAGE_NO_KNOCKBACK,MOD_MELEE);
		if (player->health > 0 && !(player->flags & FL_NO_KNOCKBACK)) {
			dir[2] += 0.1f;
			VectorNormalize(dir);
			G_Throw(player,dir,10.0f+(300-distance)/(g_npcspskill.integer > 1 ? 2.0f : 4.0f));
		}
	}
}

static void JAR_TombBeam(gentity_t *actor)
{
	trace_t trace;
	vec3_t source, end, dir;
	mdxaBone_t hand;
	const int bolt = actor->client->renderInfo.handLBolt;
	vec3_t angles = {0,actor->client->ps.viewangles[YAW],0};
	VectorCopy(actor->r.currentOrigin,source);
	source[2] += actor->client->ps.viewheight * .5f;
	if (actor->ghoul2 && bolt >= 0 && trap->G2API_GetBoltMatrix(actor->ghoul2,0,bolt,&hand,
			angles,actor->r.currentOrigin,level.time,NULL,actor->modelScale))
		BG_GiveMeVectorFromMatrix(&hand,ORIGIN,source);
	AngleVectors(actor->client->ps.viewangles,dir,NULL,NULL);
	VectorMA(source,512,dir,end);
	trap->Trace(&trace,source,NULL,NULL,end,actor->s.number,MASK_SHOT,qfalse,0,0);
	if (trace.startsolid || trace.allsolid)
		return;
	gentity_t *beam = G_TryMissileEvent(trace.endpos,EV_DISRUPTOR_MAIN_SHOT);
	if (beam) {
		beam->s.weapon = WP_SABER;
		VectorCopy(source,beam->s.origin2);
	}
	if (trace.entityNum >= level.maxclients || !JAR_TombTarget(&g_entities[trace.entityNum]) ||
		!TIMER_Done(actor,"jarBeamDamage"))
		return;
	gentity_t *hit = &g_entities[trace.entityNum];
	TIMER_Set(actor,"jarBeamDamage",375);
	JAR_TombEffect("scepter/impact",trace.endpos);
	G_Damage(hit,actor,actor,dir,trace.endpos,Q_irand(10,20),DAMAGE_NO_KNOCKBACK,MOD_SABER);
	if (hit->health > 0 && !(hit->flags & FL_NO_KNOCKBACK))
		G_Throw(hit,dir,Q_flrand(50,80));
}

static qboolean JAR_TombCombat(gentity_t *actor, int role)
{
	if (!VALIDSTRING(actor->behaviorSet[BSET_DEATH]) || JAR_SceneActive() || actor->r.mIsRoffing ||
		(actor->r.svFlags & SVF_ICARUS_FREEZE) || (actor->NPC->scriptFlags & (SCF_FORCED_MARCH|SCF_DONT_FIRE)) ||
		trap->ICARUS_IsRunning(actor->s.number))
		return qfalse;
	if (role == JAR_TOMB_SWORD)
		return JAR_TombSword(actor);
	JAR_SceneScepter(actor);
	if (TIMER_Done2(actor,"jarSlamImpact",qtrue))
		JAR_TombSlam(actor);
	if (TIMER_Done2(actor,"jarBeamStart",qtrue)) {
		JAR_TombPose(actor,BOTH_SCEPTER_HOLD,2200);
		TIMER_Set(actor,"jarBeamHold",2200);
		G_SoundOnEnt(actor,CHAN_ITEM,"sound/weapons/scepter/loop.wav");
		if (trap->Cvar_VariableIntegerValue("developer")) trap->Print("Campaign scepter beam fired\n");
	}
	if (TIMER_Done2(actor,"jarBeamHold",qtrue))
		JAR_TombPose(actor,BOTH_SCEPTER_STOP,500);
	if (!TIMER_Done(actor,"jarScepterCast")) {
		// Track the target during the warning only. A sidestep during
		// the attack gets clear. The shot stops at the first obstruction.
		if (!TIMER_Done(actor,"jarBeamStart") && actor->enemy && JAR_TombTarget(actor->enemy))
			NPC_FaceEntity(actor->enemy,qtrue);
		if (!TIMER_Done(actor,"jarBeamHold") && TIMER_Done(actor,"jarBeamPulse")) {
			TIMER_Set(actor,"jarBeamPulse",75);
			JAR_TombBeam(actor);
		}
		return qtrue;
	}
	if (!TIMER_Done(actor,"jarScepterReady") || actor->client->ps.groundEntityNum == ENTITYNUM_NONE ||
		actor->client->ps.saberInFlight || actor->client->ps.saberLockTime > level.time)
		return qfalse;
	gentity_t *target = JAR_TombNearest(actor);
	if (!target)
		return qfalse;
	if (actor->enemy != target)
		G_SetEnemy(actor,target);
	const float distance = DistanceSquared(target->r.currentOrigin,actor->r.currentOrigin);
	if (distance <= 112*112) {
		JAR_TombPose(actor,BOTH_TAVION_SCEPTERGROUND,2750);
		TIMER_Set(actor,"jarSlamImpact",1550);
		TIMER_Set(actor,"jarScepterCast",2750);
		JAR_TombEffect("scepter/slam_warmup",actor->r.currentOrigin);
		G_SoundOnEnt(actor,CHAN_ITEM,"sound/weapons/scepter/slam_warmup.wav");
		if (trap->Cvar_VariableIntegerValue("developer")) trap->Print("Campaign scepter slam started\n");
	} else if (distance >= 200*200) {
		NPC_FaceEntity(target,qtrue);
		JAR_TombPose(actor,BOTH_SCEPTER_START,1200);
		TIMER_Set(actor,"jarBeamStart",1200);
		TIMER_Set(actor,"jarScepterCast",3900);
		JAR_TombEffect("scepter/beam_warmup",actor->r.currentOrigin);
		G_SoundOnEnt(actor,CHAN_ITEM,"sound/weapons/scepter/beam_warmup.wav");
		if (trap->Cvar_VariableIntegerValue("developer")) trap->Print("Campaign scepter beam started\n");
	} else {
		return qfalse;
	}
	TIMER_Set(actor,"jarScepterReady",Q_irand(7000,10000));
	return qtrue;
}
