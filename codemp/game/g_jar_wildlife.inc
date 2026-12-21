// Unridden wildlife. Adapted from code/game/AI_Animal.cpp, GPL-2.0-only.
// Steering runs on the server. The normal vehicle update still moves and
// animates the mount, checks contacts and hands control to a boarding player.

static qboolean NPC_WildAnimal(gentity_t *a)
{
	if (!a->inuse || a->health <= 0 || !a->NPC || !a->client ||
		a->client->NPC_class != CLASS_VEHICLE || a->client->ps.m_iVehicleNum ||
		a->next_roff_time > level.time || a->r.mIsRoffing || a->NPC->controlledTime > level.time)
		return qfalse;
	Vehicle_t *v = a->m_pVehicle;
	if (!v || !v->m_pVehicleInfo || v->m_pVehicleInfo->type != VH_ANIMAL ||
		!VALIDSTRING(v->m_pVehicleInfo->name) || Q_stricmp(v->m_pVehicleInfo->name, "wildtauntaun") ||
		v->m_pPilot || v->m_iNumPassengers || v->m_iBoarding || v->m_iDieTime ||
		(v->m_ulFlags & (VEH_OUTOFCONTROL|VEH_BUCKING)) || JAR_MP_ParkedVehicle(a) ||
		JAR_MP_ActorControlled(a) || (a->s.eFlags & EF_NODRAW))
		return qfalse;
	return a->NPC->behaviorState == BS_DEFAULT || a->NPC->behaviorState == BS_PATROL ||
		a->NPC->behaviorState == BS_STAND_GUARD;
}

// Keep the current leader through the gap between the join and leave
// radii. A slot that became a rider or a different NPC is no longer valid.
static gentity_t *NPC_HerdLeader(gentity_t *a)
{
	int n = a->NPC->herd.leader;
	gentity_t *leader = a;
	if (n >= MAX_CLIENTS && n < level.num_entities && n != a->s.number) {
		gentity_t *other = &g_entities[n];
		if (NPC_WildAnimal(other) && other->NPC->herd.leader == n &&
			DistanceSquared(a->r.currentOrigin, other->r.currentOrigin) <= 1000 * 1000)
			leader = other;
	}
	float closest = 800 * 800;
	for (int i = MAX_CLIENTS; i < level.num_entities; ++i) {
		gentity_t *other = &g_entities[i];
		if (a == other || !other->inuse || !other->NPC || other->NPC->herd.leader != i ||
			!NPC_WildAnimal(other))
			continue;
		const float d = DistanceSquared(a->r.currentOrigin, other->r.currentOrigin);
		if (d < closest && trap->InPVS(a->r.currentOrigin, other->r.currentOrigin)) {
			leader = other;
			closest = d;
		}
	}
	a->NPC->herd.leader = leader->s.number;
	return leader;
}

// Test the next stride with the actual mount bounds. Stop before a drop
// even when the map has no navigation graph.
static qboolean NPC_AnimalStride(gentity_t *a, const vec3_t direction, float distance)
{
	trace_t trace;
	vec3_t start, end;
	VectorCopy(a->r.currentOrigin, start);
	start[2] += STEPSIZE;
	VectorMA(start, distance, direction, end);
	trap->Trace(&trace, start, a->r.mins, a->r.maxs, end, a->s.number, a->clipmask, qfalse, 0, 0);
	if (trace.startsolid || trace.allsolid || trace.fraction < 1.0f)
		return qfalse;
	VectorCopy(end, start);
	end[2] -= STEPSIZE + 48;
	trap->Trace(&trace, start, a->r.mins, a->r.maxs, end, a->s.number, a->clipmask, qfalse, 0, 0);
	return !trace.startsolid && !trace.allsolid && trace.fraction < 1.0f &&
		trace.plane.normal[2] >= 0.7f && !(trace.contents & CONTENTS_BODY) &&
		!(trap->PointContents(trace.endpos, a->s.number) & (CONTENTS_LAVA|CONTENTS_SLIME|CONTENTS_NODROP));
}

static void NPC_AnimalWander(gentity_t *a)
{
	gNPC_t *npc = a->NPC;
	const int choice = Q_irand(0, 10);
	npc->herd.pace = 0;
	npc->herd.until = level.time + Q_irand(2000, 6000);
	if (choice >= 9)
		return;
	if (choice < 8 && trap->Nav_GetNumNodes() > 0) {
		int node = trap->Nav_GetNearestNode((sharedEntity_t *)a, -1, 0, -1);
		const int count = node >= 0 ? trap->Nav_GetNodeNumEdges(node) : 0;
		if (count > 0) {
			const int goal = trap->Nav_GetNodeEdge(node, Q_irand(0, count - 1));
			if (goal >= 0 && trap->Nav_GetNodePosition(goal, npc->herd.goal))
				npc->herd.pace = 1;
		}
	}
	if (!npc->herd.pace) {
		vec3_t dir;
		const float yaw = a->m_pVehicle->m_vOrientation[YAW] + Q_flrand(-120, 120);
		for (int i = 0; i < 8; ++i) {
			const vec3_t angles = {0, yaw + i * 45, 0};
			AngleVectors(angles, dir, NULL, NULL);
			if (NPC_AnimalStride(a, dir, 84)) {
				VectorMA(a->r.currentOrigin, Q_flrand(360, 1000), dir, npc->herd.goal);
				npc->herd.pace = 1;
				break;
			}
		}
	}
	if (npc->herd.pace) {
		npc->herd.pace = Q_irand(0, 1) ? 300 : 90;
		npc->herd.until = level.time + Q_irand(3000, 10000);
	}
}

static void NPC_AnimalDecide(gentity_t *a)
{
	gNPC_t *npc = a->NPC;
	gentity_t *leader = NPC_HerdLeader(a);
	vec3_t dir;
	int speed = 0;
	VectorClear(dir);
	if (npc->charmedTime > level.time) {
		VectorSubtract(npc->investigateGoal, a->r.currentOrigin, dir);
		speed = 90;
	} else if (npc->confusionTime > level.time) {
		speed = 0;
	} else if (npc->investigateSoundDebounceTime > level.time) {
		VectorSubtract(a->r.currentOrigin, npc->investigateGoal, dir);
		speed = 300;
	} else if (leader != a) {
		// Seek the leader's trail with separation at close quarters.
		// Let the group settle half a second after the leader stops.
		vec3_t angles = {0, leader->m_pVehicle->m_vOrientation[YAW], 0}, forward;
		AngleVectors(angles, forward, NULL, NULL);
		VectorSubtract(leader->r.currentOrigin, a->r.currentOrigin, dir);
		if (VectorLengthSquared(dir) < 80 * 80) {
			VectorScale(dir, -1, dir);
			speed = 90;
		} else if (leader->NPC->herd.movingUntil > level.time) {
			VectorMA(dir, -100, forward, dir);
			speed = Com_Clampi(90, 300, leader->NPC->herd.speed);
		}
	} else {
		if (npc->herd.until <= level.time)
			NPC_AnimalWander(a);
		VectorSubtract(npc->herd.goal, a->r.currentOrigin, dir);
		speed = npc->herd.pace;
	}
	dir[2] = 0;
	const float distance = VectorNormalize(dir);
	if (distance < 24) {
		speed = 0;
		npc->herd.pace = 0;
	} else if (speed > 0) {
		npc->herd.yaw = vectoyaw(dir);
		if (distance < 50)
			speed = (int)(speed * distance / 50);
	}
	npc->herd.speed = Com_Clampi(npc->herd.speed - 150, npc->herd.speed + 150, speed);
	if (npc->herd.speed)
		npc->herd.movingUntil = level.time + 500;
}

static qboolean NPC_AnimalThink(gentity_t *a)
{
	gNPC_t *npc = a->NPC;
	if (!NPC_WildAnimal(a)) {
		if (npc->herd.frame)
			memset(&npc->herd, 0, sizeof(npc->herd));
		return qfalse;
	}
	Vehicle_t *v = a->m_pVehicle;
	if (!npc->herd.frame)
		npc->herd.yaw = v->m_vOrientation[YAW];
	if (npc->herd.nextDecision <= level.time) {
		NPC_AnimalDecide(a);
		npc->herd.nextDecision += FRAMETIME;
		if (npc->herd.nextDecision <= level.time)
			npc->herd.nextDecision = level.time + FRAMETIME;
	}
	const int dt = Com_Clampi(1, FRAMETIME, level.time - level.previousTime);
	const float turn = dt * 0.18f;
	const float delta = AngleDelta(npc->herd.yaw, v->m_vOrientation[YAW]);
	v->m_vOrientation[YAW] = AngleNormalize360(v->m_vOrientation[YAW] + Com_Clamp(-turn, turn, delta));
	SetClientViewAngle(a, v->m_vOrientation);
	vec3_t dir;
	const vec3_t angles = {0, v->m_vOrientation[YAW], 0};
	AngleVectors(angles, dir, NULL, NULL);
	int speed = fabsf(delta) > 60 ? 0 : npc->herd.speed;
	if (speed && !NPC_AnimalStride(a, dir, 32 + speed * .22f)) {
		speed = npc->herd.speed = npc->herd.pace = 0;
	}
	usercmd_t cmd = {0};
	cmd.serverTime = level.time - JAR_NPC_COMMAND_TIME_OFFSET;
	cmd.forwardmove = speed ? 127 : 0;
	if (speed > 0 && speed <= 90)
		cmd.buttons = BUTTON_WALKING;
	cmd.weapon = a->client->ps.weapon;
	npc->herd.frame = level.time;
	npc->herd.commandSpeed = speed;
	v->m_ucmd = cmd;
	a->nextthink = level.time + 1;
	ClientThink(a->s.number, &cmd);
	if (a->inuse)
		G_RunScriptTasks(a);
	return qtrue;
}
