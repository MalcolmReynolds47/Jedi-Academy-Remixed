// SPDX-License-Identifier: GPL-2.0-only
// Campaign ambushes spawn an unmounted mercenary alongside a separate bike.
// NPC_Think calls this only for a living actor after checking script locks.
#include "bg_vehicles.h"

static qboolean JAR_AmbushBike(const gentity_t *actor, const gentity_t *bike) {
	// The two opening mercenaries stand beside loose route spares. The
	// repeatable SHY ambushes instead receive their own paired mounts.
	const char *role = (actor->spawnflags & 2048) ? "swoops" : "playerswoop";
	return bike->inuse && bike->client && bike->m_pVehicle && bike->m_pVehicle->m_pVehicleInfo &&
		bike->m_pVehicle->m_pVehicleInfo->type == VH_SPEEDER && VALIDSTRING(bike->targetname) &&
		!Q_stricmp(bike->targetname, role) && JAR_CampaignActor(bike);
}

static gentity_t *JAR_PilotSeat(gentity_t *actor) {
	const int n = actor->client->ps.m_iVehicleNum;
	gentity_t *nearest = NULL;
	float best = 146.0f * 146.0f;
	int i;
	if (n) {
		if (n < MAX_CLIENTS || n >= ENTITYNUM_WORLD) return NULL;
		gentity_t *bike = &g_entities[n];
		return JAR_AmbushBike(actor,bike) && bike->m_pVehicle->m_pPilot == (bgEntity_t *)actor ? bike : NULL;
	}
	// Take a loose spare only at spawn. Never claim a party member's
	// dismounted bike later in the chase.
	if (!(actor->spawnflags & 2048) && level.time - actor->client->respawnTime > 1500) return NULL;
	if (!TIMER_Done(actor, "jarBikeSearch")) return NULL;
	TIMER_Set(actor, "jarBikeSearch", 500);
	for (i = MAX_CLIENTS; i < level.num_entities; i++) {
		gentity_t *bike = &g_entities[i];
		trace_t trace;
		float d;
		if (!JAR_AmbushBike(actor,bike) || bike->health <= 0 || bike->m_pVehicle->m_pPilot ||
			bike->m_pVehicle->m_iBoarding || bike->m_pVehicle->m_iDieTime) continue;
		d = DistanceSquared(actor->r.currentOrigin,bike->r.currentOrigin);
		if (d >= best) continue;
		trap->Trace(&trace,actor->r.currentOrigin,NULL,NULL,bike->r.currentOrigin,actor->s.number,
			MASK_SHOT,qfalse,0,0);
		if (trace.startsolid || (trace.fraction < 1.0f && trace.entityNum != i)) continue;
		nearest = bike;
		best = d;
	}
	if (!nearest || !nearest->m_pVehicle->m_pVehicleInfo->Board(nearest->m_pVehicle,(bgEntity_t *)actor))
		return NULL;
	return nearest;
}

static gentity_t *JAR_PilotTarget(gentity_t *actor, gentity_t *bike, qboolean *sight) {
	vec3_t eye;
	gentity_t *best = NULL;
	float score = 0;
	int i;
	*sight = qfalse;
	VectorCopy(bike->r.currentOrigin,eye);
	eye[2] += 28;
	for (i = 0; i < level.maxclients; i++) {
		gentity_t *p = &g_entities[i];
		vec3_t aim;
		float d;
		qboolean visible;
		trace_t tr;
		if (!p->inuse || !p->client || p->client->pers.connected != CON_CONNECTED ||
			p->client->sess.sessionTeam == TEAM_SPECTATOR || p->health <= 0 ||
			(p->s.eFlags & EF_NODRAW)) continue;
		VectorCopy(p->client->ps.origin,aim);
		aim[2] += p->client->ps.viewheight * 0.5f;
		d = DistanceSquared(eye,aim);
		trap->Trace(&tr,eye,NULL,NULL,aim,bike->s.number,MASK_SHOT,qfalse,0,0);
		visible = !tr.startsolid && (tr.fraction == 1.0f || tr.entityNum == i ||
			(p->client->ps.m_iVehicleNum && tr.entityNum == p->client->ps.m_iVehicleNum));
		if (d < 1000.0f * 1000.0f || visible) TIMER_Set(actor,"jarBikeOutOfView",20000);
		if (p->flags & (FL_NOTARGET|FL_DONT_SHOOT)) continue;
		if (actor->enemy == p) d *= 0.8f;
		if (!best || visible > *sight || (visible == *sight && d < score)) {
			best = p;
			score = d;
			*sight = visible;
		}
	}
	return best;
}

// Pick a clear turn through the canyon. Only request steering and throttle.
// The native speeder code still owns acceleration, turning, impacts and seats.
static float JAR_PilotTurn(gentity_t *bike, float desired, float speed) {
	static const float offset[] = {0,30,-30,60,-60,100,-100};
	const vec3_t mins = {-22,-22,-8}, maxs = {22,22,22};
	float selected = desired, best = -1;
	const float reach = 180 + speed * 0.55f;
	int i;
	for (i = 0; i < ARRAY_LEN(offset); ++i) {
		const vec3_t angles = {0,desired + offset[i],0};
		vec3_t forward, end;
		trace_t tr;
		float score;
		AngleVectors(angles,forward,NULL,NULL);
		VectorMA(bike->r.currentOrigin,reach,forward,end);
		trap->Trace(&tr,bike->r.currentOrigin,mins,maxs,end,bike->s.number,MASK_SOLID,qfalse,0,0);
		score = tr.fraction - fabsf(offset[i]) * 0.003f;
		if (score > best) {
			selected = angles[YAW];
			best = score;
		}
		if (tr.fraction == 1.0f) break;
	}
	return AngleNormalize180(selected);
}

static void JAR_RemovePilotActor(gentity_t *e) {
	gentity_t *goal = e->NPC ? e->NPC->tempGoal : NULL;
	if (goal && goal->inuse && goal->parent == e) {
		e->NPC->tempGoal = NULL;
		G_FreeEntity(goal);
	}
	TIMER_Clear2(e);
	G_FreeEntity(e);
}

static qboolean JAR_CampaignPilotThink(gentity_t *actor) {
	gentity_t *bike, *target;
	qboolean sight;
	Vehicle_t *v;
	usercmd_t cmd = {0};
	vec3_t view;
	int i;
	if (!VALIDSTRING(actor->targetname) ||
		(Q_stricmp(actor->targetname,"swoop_rider") && Q_stricmp(actor->targetname,"first_riders")) ||
		Q_stricmp(level.mapname,"maps/t2_trip.bsp") || !JAR_CampaignActor(actor)) return qfalse;
	bike = JAR_PilotSeat(actor);
	if (!bike) return qfalse;
	v = bike->m_pVehicle;
	if (!TIMER_Exists(actor,"jarBikeOutOfView") || JAR_SceneActive())
		TIMER_Set(actor,"jarBikeOutOfView",20000);
	target = JAR_PilotTarget(actor,bike,&sight);
	if (TIMER_Exists(actor,"jarBikeOutOfView") && TIMER_Done(actor,"jarBikeOutOfView")) {
		// Far outside every active player's view. Free the pair together so
		// the next ambush can use the same authored pilot budget.
		v->m_pVehicleInfo->Eject(v,(bgEntity_t *)actor,qtrue);
		JAR_RemovePilotActor(actor);
		JAR_RemovePilotActor(bike);
		return qtrue;
	}

	VectorCopy(v->m_vOrientation,view);
	view[PITCH] = view[ROLL] = 0;
	cmd.serverTime = level.time - JAR_NPC_COMMAND_TIME_OFFSET;
	cmd.weapon = actor->client->ps.weapon;
	if (target && !JAR_SceneActive() && !v->m_iBoarding && !v->m_iDieTime &&
		!(v->m_ulFlags & VEH_OUTOFCONTROL)) {
		const int ridden = target->client->ps.m_iVehicleNum;
		vec3_t delta, angles;
		float distance, speed, gap, turn;
		if (actor->enemy != target) G_SetEnemy(actor,target);
		VectorSubtract(target->client->ps.origin,bike->r.currentOrigin,delta);
		distance = VectorLength(delta);
		speed = fabsf(bike->client->ps.speed);
		// A seated player's velocity may be zero. Lead the actual moving
		// bike over a short interval without extrapolating over jump arcs.
		if (sight && ridden >= MAX_CLIENTS && ridden < ENTITYNUM_WORLD) {
			const gentity_t *mount = &g_entities[ridden];
			if (mount->inuse && mount->m_pVehicle && mount->client) {
				const float lead = fminf(distance / 2300.0f, 0.45f);
				delta[0] += lead * mount->client->ps.velocity[0];
				delta[1] += lead * mount->client->ps.velocity[1];
			}
		}
		vectoangles(delta,angles);
		turn = AngleSubtract(angles[YAW],v->m_vOrientation[YAW]);
		view[YAW] = JAR_PilotTurn(bike,angles[YAW],speed);
		gap = distance - (ridden ? 275 : 460);
		if (speed < 85 && (fabsf(turn) > 15 || gap > 60)) cmd.forwardmove = 127;
		else if (speed > 100 && (gap < speed * .40f || fabsf(turn) > 75)) cmd.forwardmove = -127;
		else if (gap > speed * .55f && fabsf(turn) <= 75) cmd.forwardmove = 127;
		if (sight && distance < 2000 && fabsf(turn) < 16 &&
			fabsf(AngleSubtract(view[YAW],angles[YAW])) < 16 &&
			!(actor->NPC->scriptFlags & SCF_DONT_FIRE) && TIMER_Done(actor,"jarBikeBurst")) {
			view[PITCH] = angles[PITCH];
			cmd.buttons |= BUTTON_ATTACK;
			if (TIMER_Done(actor,"jarBikeAim")) {
				TIMER_Set(actor,"jarBikeAim",1400);
				TIMER_Set(actor,"jarBikeBurst",630);
			}
		}
	}
	for (i = 0; i < 3; ++i)
		cmd.angles[i] = ANGLE2SHORT(view[i]) - actor->client->ps.delta_angles[i];

	// MP's usual client path forwards input only from real player slots.
	// A rider is an NPC, so run its paired vehicle once from this think.
	v->m_ucmd = cmd;
	bike->client->ps.commandTime = actor->client->ps.commandTime;
	ClientThink(actor->s.number,&cmd);
	if (actor->inuse && bike->inuse && bike->m_pVehicle == v && v->m_pPilot == (bgEntity_t *)actor)
		ClientThink(bike->s.number,&v->m_ucmd);
	if (actor->inuse) trap->ICARUS_MaintainTaskManager(actor->s.number);
	return qtrue;
}
