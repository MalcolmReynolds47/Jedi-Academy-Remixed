// SPDX-License-Identifier: GPL-2.0-only
// Included from NPC.c after the movement helpers. Only registered map actors
// participate. AI state lives on the actor, with no extra global save records.
#include "g_jar_campaign_bosses.h"
#include "g_jar_scenes.h"

static qboolean JAR_BossName(const gentity_t *actor, const char *name)
{
	return VALIDSTRING(actor->targetname) && !Q_stricmp(actor->targetname,name);
}

#include "g_jar_campaign_tomb.inc"

static qboolean JAR_BossRosh(const gentity_t *actor)
{
	return JAR_BossName(actor,"rosh") && VALIDSTRING(actor->NPC_type) &&
		!Q_stricmp(actor->NPC_type,"rosh_dark");
}

static gentity_t *JAR_BossLive(const char *name)
{
	gentity_t *actor = NULL;
	while ((actor = G_Find(actor,FOFS(targetname),name)) != NULL) {
		if (actor->NPC && actor->client && actor->health > 0 && JAR_CampaignActor(actor))
			return actor;
	}
	return NULL;
}

static qboolean JAR_BossTwinAlive(void)
{
	return JAR_BossLive("vil_kothos") || JAR_BossLive("dasariah_kothos");
}

void JAR_CampaignBossInit(gentity_t *actor)
{
	if (JAR_SpawnedDuelist(actor) == JAR_TOMB_SCEPTER)
		actor->client->ps.eFlags2 |= EF2_JAR_SCEPTER;
	if (!JAR_CampaignActor(actor) || !actor->NPC || !actor->client)
		return;
	// The live bounty hunter must survive attacks until the stock
	// new_boba_death runner installs the actual finale on him. Cinematic
	// doubles and Sandbox spawns must never inherit this behavior.
	if ((JAR_BossName(actor,"bobafett") && actor->client->NPC_class == CLASS_BOBAFETT) ||
		JAR_BossRosh(actor))
		actor->flags |= FL_UNDYING;
}

qboolean JAR_CampaignBossProtected(const gentity_t *actor)
{
	if (!JAR_CampaignActor(actor))
		return JAR_SpawnedDuelist(actor) == JAR_TOMB_SWORD && JAR_MP_AutonomousNPC(actor) &&
			!TIMER_Done((gentity_t *)actor,"jarSwordGuard");
	if (!actor->NPC || !actor->client)
		return qfalse;
	// MP normally exempts NPCs from godmode. The campaign uses it to
	// control which actors can be hit while an encounter is being staged.
	if ((actor->flags & FL_GODMODE) || (actor->client->NPC_class == CLASS_DESANN &&
		!TIMER_Done((gentity_t *)actor,"jarSwordGuard")))
		return qtrue;
	return JAR_BossRosh(actor) && !TIMER_Done((gentity_t *)actor,"jarTwinGuard") &&
		JAR_BossTwinAlive();
}

// The ordinary MP path clamps undying NPCs to 1 HP before evaluating death.
// In these missions that last point is a cue for an authored handoff, e.g.
// the decision on Taspir or the duel transitions and credits on Korriban.
qboolean JAR_CampaignUndyingHit(gentity_t *actor)
{
	static byte dispatching[MAX_GENTITIES];
	int slot, behavior;
	char *script;
	unsigned epoch;
	if (!JAR_CampaignActor(actor) || !actor->NPC || !actor->client ||
		!(actor->flags & FL_UNDYING) || actor->health != 1)
		return qfalse;
	slot = actor->s.number;
	if (dispatching[slot])
		return qtrue;
	actor->client->ps.stats[STAT_HEALTH] = 1;
	if (JAR_TombRole(actor) == JAR_TOMB_SWORD && JAR_TombRecharge(actor, qtrue))
		return qtrue;
	if (JAR_BossRosh(actor) && JAR_BossTwinAlive()) {
		TIMER_Set(actor,"jarTwinRest",6000);
		return qtrue;
	}
	behavior = BSET_DEATH;
	if (!VALIDSTRING(actor->behaviorSet[behavior])) {
		// Dosuun checks SET_HEALTH == 1 in its final pain script. Damage
		// already clamped the actor, so bypass pain animation debounces.
		if (VALIDSTRING(actor->behaviorSet[BSET_PAIN]) &&
			!Q_stricmp(actor->behaviorSet[BSET_PAIN],"t2_dpredicament/raxdeath"))
			behavior = BSET_PAIN;
		else {
			if (JAR_BossName(actor,"bobafett") && actor->client->NPC_class == CLASS_BOBAFETT) {
				int health = actor->client->ps.stats[STAT_MAX_HEALTH];
				actor->health = actor->client->ps.stats[STAT_HEALTH] = health > 0 ? health : 1;
				TIMER_Set(actor, "Boba_Escape", 0);
			}
			return qfalse;
		}
	}
	script = actor->behaviorSet[behavior];
	epoch = JAR_MP_EntityEpoch(slot);
	dispatching[slot] = 1;
	qboolean fired = G_ActivateBehavior(actor,behavior);
	dispatching[slot] = 0;
	// Script execution may delete or replace its owner, re-arm this
	// behavior, or trigger another hit. Consume exactly the script fired.
	if (!actor->inuse || epoch != JAR_MP_EntityEpoch(slot))
		return qtrue;
	if (fired && actor->behaviorSet[behavior] == script)
		actor->behaviorSet[behavior] = NULL;
	return fired;
}

static void JAR_BossRestDone(gentity_t *rosh)
{
	TIMER_Remove(rosh,"jarTwinRest");
	TIMER_Remove(rosh,"jarTwinGuard");
	if (rosh->client->ps.legsAnim == BOTH_FORCEHEAL_START) {
		NPC_SetAnim(rosh,SETANIM_BOTH,BOTH_FORCEHEAL_STOP,SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
		rosh->client->ps.saberHolstered = 0;
	}
}

static qboolean JAR_BossHealing(gentity_t *rosh)
{
	return rosh->health > 0 && rosh->health < rosh->client->ps.stats[STAT_MAX_HEALTH] &&
		(rosh->health == 1 || !TIMER_Done(rosh,"jarTwinRest"));
}

// The factory has no MP navigation for the mutant's 240-unit hull. Project the
// party onto the two hairpins instead of steering toward a player through a wall.
// Movement, gravity, barriers and close-range attacks still use normal NPC code.
static const vec2_t jarStampLane[] = {
	{864,1030},{864,-3496},{-1760,-3444},{-3560,-3496},{-3560,794},{-3832,1136},
	{-4360,1136},{-4624,794},{-4624,-3616},{-7620,-3600},{-7620,398}
};

static float JAR_StampProgress(const vec3_t pos)
{
	float best = 1.0e12f, progress = 0, length = 0;
	for (int i=1; i<ARRAY_LEN(jarStampLane); i++) {
		const float *a = jarStampLane[i-1], *b = jarStampLane[i];
		const float dx = b[0]-a[0], dy = b[1]-a[1];
		const float norm = dx*dx+dy*dy, segment = sqrtf(norm);
		float x = pos[0]-a[0], y = pos[1]-a[1];
		const float t = Com_Clamp(0.0f,1.0f,(x*dx+y*dy)/norm);
		x -= t*dx;
		y -= t*dy;
		if (x*x+y*y < best) {
			best = x*x+y*y;
			progress = length+t*segment;
		}
		length += segment;
	}
	return progress;
}

static void JAR_StampPoint(float progress, vec3_t point)
{
	for (int i=1; i<ARRAY_LEN(jarStampLane); i++) {
		const float *a = jarStampLane[i-1], *b = jarStampLane[i];
		const float dx = b[0]-a[0], dy = b[1]-a[1];
		const float segment = sqrtf(dx*dx+dy*dy);
		if (progress<=segment || i+1==ARRAY_LEN(jarStampLane)) {
			const float t = Com_Clamp(0.0f,1.0f,progress/segment);
			point[0] = a[0]+t*dx;
			point[1] = a[1]+t*dy;
			return;
		}
		progress -= segment;
	}
}

static qboolean JAR_StampPursuit(gentity_t *actor)
{
	if (JAR_SceneActive() || actor->r.mIsRoffing || (actor->r.svFlags & SVF_ICARUS_FREEZE) ||
		(actor->NPC->scriptFlags & (SCF_FORCED_MARCH|SCF_LOCKED_ENEMY)) ||
		trap->ICARUS_IsRunning(actor->s.number) || actor->count ||
		!TIMER_Done(actor,"attacking") || !TIMER_Done(actor,"takingPain") ||
		!TIMER_Done(actor,"rageTime"))
		return qfalse;
	gentity_t *goal = NULL;
	float farthest = -1.0f;
	for (int i=0; i<level.maxclients; i++) {
		gentity_t *player = &g_entities[i];
		if (!player->inuse || !player->client || player->client->pers.connected != CON_CONNECTED ||
			player->client->sess.sessionTeam == TEAM_SPECTATOR || player->health <= 0 ||
			(player->flags & FL_NOTARGET))
			continue;
		const float progress = JAR_StampProgress(player->r.currentOrigin);
		if (progress>farthest) {
			farthest = progress;
			goal = player;
		}
	}
	if (!goal)
		return qfalse;
	if (DistanceSquared(goal->r.currentOrigin,actor->r.currentOrigin) < 246.0f*246.0f ||
		(TIMER_Done(actor,"attackDebounce") && Rancor_InChargeRange(actor,goal) && NPC_ClearLOS4(goal))) {
		if (actor->enemy != goal)
			G_SetEnemy(actor,goal);
		return qfalse;
	}
	vec3_t point, direction;
	const float here = JAR_StampProgress(actor->r.currentOrigin);
	VectorCopy(actor->r.currentOrigin,point);
	if (fabsf(here-farthest) < 160.0f)
		VectorCopy(goal->r.currentOrigin,point);
	else
		JAR_StampPoint(here+(farthest>here ? 100.0f : -100.0f),point);
	point[2] = actor->r.currentOrigin[2];
	VectorSubtract(point,actor->r.currentOrigin,direction);
	if (!VectorNormalize(direction))
		return qfalse;
	// Only crush obstacles the map author explicitly assigned to the beast.
	trace_t front;
	vec3_t touch;
	VectorMA(actor->r.currentOrigin,24.0f,direction,touch);
	trap->Trace(&front,actor->r.currentOrigin,actor->r.mins,actor->r.maxs,touch,
		actor->s.number,actor->clipmask,qfalse,0,0);
	if (front.entityNum < level.num_entities) {
		gentity_t *item = &g_entities[front.entityNum];
		// Return to the Rancor's attack state for combatants in its path.
		if (item->inuse && item->client && item->health > 0 &&
			!(item->flags & FL_NOTARGET) &&
			DistanceSquared(item->r.currentOrigin,actor->r.currentOrigin) < 246.0f*246.0f) {
			if (item->NPC && !item->localAnimIndex && !(item->flags & FL_NO_KNOCKBACK) &&
				!(item->r.svFlags & SVF_ICARUS_FREEZE) && !trap->ICARUS_IsRunning(item->s.number)) {
				// Swipe obstructing humanoids to the nearer side of the lane.
				if (TIMER_Done(item,"jarMutantShove")) {
					vec3_t away = {-direction[1],direction[0],0.38f}, delta;
					VectorSubtract(item->r.currentOrigin,actor->r.currentOrigin,delta);
					if (DotProduct(away,delta) < 0.0f) {
						away[0] *= -1.0f;
						away[1] *= -1.0f;
					}
					VectorMA(away,0.32f,direction,away);
					VectorNormalize(away);
					G_Throw(item,away,130.0f);
					TIMER_Set(item,"jarMutantShove",850);
				}
			} else {
				if (actor->enemy != item)
					G_SetEnemy(actor,item);
				return qfalse;
			}
		}
		if (item->inuse && !item->client && item->takedamage && item->health > 0 &&
			VALIDSTRING(item->NPC_targetname) && !Q_stricmp(item->NPC_targetname,"beast") &&
			(!Q_stricmp(item->classname,"func_breakable") ||
			 !Q_stricmp(item->classname,"misc_model_breakable")))
			G_Damage(item,actor,actor,direction,front.endpos,item->health,0,MOD_CRUSH);
	}
	if (actor->enemy != goal)
		G_SetEnemy(actor,goal);
	point[2] += actor->r.maxs[2]*0.75f;
	NPC_FacePosition(point,qfalse);
	NPC_TacticalWalk(direction);
	return qtrue;
}

static qboolean NPC_JARCampaignSupport(void)
{
	gentity_t *actor = NPCS.NPC;
	if (!JAR_CampaignActor(actor) || !actor->client || !actor->NPC ||
		actor->health <= 0 || !VALIDSTRING(actor->targetname))
		return qfalse;
	if (actor->client->NPC_class == CLASS_RANCOR && JAR_BossName(actor,"beast") &&
		!Q_stricmp(level.mapname,"maps/t3_stamp.bsp"))
		return JAR_StampPursuit(actor);
	const int role = JAR_TombRole(actor);
	if (role)
		return JAR_TombCombat(actor, role);
	const qboolean roshRole = JAR_BossRosh(actor);
	if (!roshRole && !JAR_BossName(actor,"vil_kothos") && !JAR_BossName(actor,"dasariah_kothos"))
		return qfalse;
	if (JAR_SceneActive() || actor->r.mIsRoffing || (actor->r.svFlags & SVF_ICARUS_FREEZE) ||
		(actor->NPC->scriptFlags & SCF_FORCED_MARCH) || trap->ICARUS_IsRunning(actor->s.number))
		return qfalse;
	if (roshRole) {
		if (!JAR_BossHealing(actor) || !JAR_BossTwinAlive()) {
			if (TIMER_Exists(actor,"jarTwinRest"))
				JAR_BossRestDone(actor);
			return qfalse;
		}
		if (actor->client->ps.legsAnim != BOTH_FORCEHEAL_START)
			NPC_SetAnim(actor,SETANIM_BOTH,BOTH_FORCEHEAL_START,SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
		actor->client->ps.legsTimer = actor->client->ps.torsoTimer = 350;
		actor->client->ps.saberHolstered = 2;
		actor->client->ps.weaponTime = 350;
		actor->painDebounceTime = level.time+350;
		return qtrue;
	}
	gentity_t *rosh = JAR_BossLive("rosh");
	if (!rosh || !JAR_BossRosh(rosh) || !JAR_BossHealing(rosh) ||
		rosh->NPC->behaviorState != BS_DEFAULT || rosh->r.mIsRoffing)
		return qfalse;
	vec3_t source, target, direction;
	trace_t tr;
	VectorCopy(actor->r.currentOrigin,source);
	VectorCopy(rosh->r.currentOrigin,target);
	source[2] += actor->client->ps.viewheight * .7f;
	target[2] += rosh->client->ps.viewheight * .5f;
	VectorSubtract(target,source,direction);
	trap->Trace(&tr,source,NULL,NULL,target,actor->s.number,MASK_OPAQUE,qfalse,0,0);
	NPC_FaceEntity(rosh,qtrue);
	if (VectorLengthSquared(direction) > 256*256 || tr.startsolid || tr.allsolid ||
		(tr.fraction < 1 && tr.entityNum != rosh->s.number)) {
		direction[2] = 0;
		if (VectorNormalize(direction) > 0)
			NPC_TacticalMove(direction,qtrue);
		return qtrue;
	}
	if (!TIMER_Done(actor,"jarTwinPulse"))
		return qtrue;
	TIMER_Set(actor,"jarTwinPulse",175);
	if (actor->client->ps.torsoAnim != BOTH_FORCE_2HANDEDLIGHTNING_HOLD)
		NPC_SetAnim(actor,SETANIM_TORSO,BOTH_FORCE_2HANDEDLIGHTNING_HOLD,SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD);
	actor->client->ps.torsoTimer = 350;
	actor->client->ps.weaponTime = 350;
	const int skill = Com_Clampi(0,2,g_npcspskill.integer);
	const int max = rosh->client->ps.stats[STAT_MAX_HEALTH];
	rosh->health = Com_Clampi(1,max,rosh->health + Q_irand(1+2*skill,4+3*skill));
	rosh->client->ps.stats[STAT_HEALTH] = rosh->health;
	TIMER_Set(rosh,"jarTwinGuard",350);
	TIMER_Set(rosh,"jarTwinRest",1000);
	VectorNormalize(direction);
	G_PlayEffectID(G_EffectIndex("force/kothos_beam"),source,direction);
	G_PlayEffectID(G_EffectIndex("force/kothos_recharge"),target,(vec3_t){0,0,1});
	if (rosh->health >= max)
		JAR_BossRestDone(rosh);
	return qtrue;
}
