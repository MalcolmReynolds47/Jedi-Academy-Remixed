// Multiplayer squad behavior. GPL-2.0-only.
// Use the same information for every slot. Sound and reports supply a point
// to search, never a live entity to track through scenery.
enum {
	JAR_AI_IDLE, JAR_AI_INVESTIGATE, JAR_AI_REPORTED, JAR_AI_COVER,
	JAR_AI_FLANK, JAR_AI_WITHDRAW, JAR_AI_ADVANCE, JAR_AI_GUARD
};

static void NPC_SquadReport(gNPC_t *ai, const vec3_t point, int at, int source)
{
	if (at <= ai->squad.contactAt) return;
	ai->squad.contactAt = at;
	if (source == JAR_AI_REPORTED) ai->squad.reportedAt = at;
	else ai->squad.heardAt = at;
	VectorCopy(point, ai->squad.contact);
	ai->squad.action = source;
}

void NPC_SquadAlert(gentity_t *listener, const vec3_t point)
{
	NPC_SquadReport(listener->NPC, point, level.time, JAR_AI_REPORTED);
}

static void NPC_SquadUpdate(void)
{
	gentity_t *self = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	if (ai->squad.probeAt > level.time) return;
	ai->squad.probeAt = level.time + 600 + (self->s.number%7)*37;
	ai->squad.memberCount = 1;
	ai->squad.rank = 0;
	if (ai->scriptFlags & SCF_NO_GROUPS) return;
	// Do not count actors under orders, scenery, non-combatants or private
	// encounters on the other side of an area portal as members of this fireteam.
	static int ids[MAX_GENTITIES];
	vec3_t a,b;
	for (int i=0; i<3; i++) {
		a[i] = self->r.currentOrigin[i] - 640;
		b[i] = self->r.currentOrigin[i] + 640;
	}
	int n = trap->EntitiesInBox(a,b,ids,ARRAY_LEN(ids));
	for (int i=0; i<n; ++i) {
		gentity_t *ally = &g_entities[ids[i]];
		if (!ally->inuse || !ally->NPC || !ally->client || ally == self || ally->health <= 0 ||
		    ally->client->playerTeam != self->client->playerTeam ||
		    ally->client->enemyTeam != self->client->enemyTeam ||
		    ally->NPC->squad.probeAt < level.time-250 ||
		    (ally->NPC->scriptFlags & (SCF_DONT_FIRE|SCF_LOCKED_ENEMY|SCF_NO_GROUPS)) ||
		    DistanceSquared(ally->r.currentOrigin,self->r.currentOrigin) > 640*640 ||
		    !trap->InPVS(ally->r.currentOrigin,self->r.currentOrigin)) continue;
		++ai->squad.memberCount;
		if (ally->s.number < self->s.number) ++ai->squad.rank;
		if (self->enemy || !ally->enemy || !NPC_ValidEnemy(ally->enemy) ||
		    !ally->NPC->squad.sightAt || level.time-ally->NPC->squad.sightAt > 1000 ||
		    ally->NPC->squad.sightAt != ally->NPC->enemyLastSeenTime ||
		    !NPC_ClearLOS4(ally)) continue;
		NPC_SquadReport(ai, ally->NPC->enemyLastSeenLocation, ally->NPC->squad.sightAt, JAR_AI_REPORTED);
	}
}

static void NPC_SquadListen(void)
{
	gentity_t *self = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	if (ai->squad.listenAt > level.time) return;
	ai->squad.listenAt = level.time + 180 + (self->s.number%5)*13;
	int alert = NPC_CheckAlertEvents(qtrue,qtrue,ai->lastAlertID,qfalse,AEL_SUSPICIOUS);
	if (alert >= 0) {
		alertEvent_t *event = &level.alertEvents[alert];
		ai->lastAlertID = event->ID;
		if (!event->owner || NPC_ValidEnemy(event->owner)) {
			NPC_SquadReport(ai, event->position,level.time,JAR_AI_INVESTIGATE);
			return;
		}
	}

	// A running player makes audible footfalls. A crouching, walking or
	// airborne player does not. Limit this to the same audible area.
	float nearest = fminf(288, ai->stats.earshot);
	nearest *= nearest;
	gentity_t *runner = NULL;
	for (int i=0; i<level.maxclients; ++i) {
		gentity_t *other = &g_entities[i];
		if (!other->client || !NPC_ValidEnemy(other) || other->client->pers.connected != CON_CONNECTED) continue;
		const playerState_t *ps = &other->client->ps;
		if (ps->groundEntityNum == ENTITYNUM_NONE || (ps->pm_flags & PMF_DUCKED) ||
		    VectorLengthSquared(ps->velocity) < 170*170) continue;
		float d = DistanceSquared(self->r.currentOrigin, other->r.currentOrigin);
		if (d < nearest && trap->InPVS(self->r.currentOrigin, other->r.currentOrigin)) {
			nearest = d;
			runner = other;
		}
	}
	if (runner) NPC_SquadReport(ai, runner->r.currentOrigin,level.time,JAR_AI_INVESTIGATE);
}

static qboolean NPC_SquadApproach(const vec3_t spot, float stop)
{
	gentity_t *npc = NPCS.NPC;
	vec3_t dir;
	VectorSubtract(spot,npc->r.currentOrigin,dir);
	dir[2] = 0;
	if (VectorNormalize(dir) <= stop && fabsf(spot[2]-npc->r.currentOrigin[2]) < 48) return qtrue;
	if (JAR_NavDirection(npc,spot,dir,&NPCS.ucmd)) {
		if (VectorLengthSquared(dir)) NPC_TacticalWalk(dir);
		return qtrue;
	}
	return NPC_TacticalMove(dir,qfalse);
}

static qboolean NPC_SquadSearch(void)
{
	gNPC_t *ai = NPCS.NPCInfo;
	NPC_SquadListen();
	if (!ai->squad.contactAt || level.time-ai->squad.contactAt > 3800) {
		ai->squad.action = JAR_AI_IDLE;
		return qfalse;
	}
	ai->attackHoldTime = 0;
	NPC_FacePosition(ai->squad.contact,qfalse);
	if (NPCS.client->ps.groundEntityNum != ENTITYNUM_NONE && (ai->scriptFlags & SCF_CHASE_ENEMIES))
		NPC_SquadApproach(ai->squad.contact,56);
	return qtrue;
}

// A fireteam leaves one guard in the lane. Others take alternate sides or
// drop to cover when injured. Decisions remain in force for several thinks.
static qboolean NPC_SquadManeuver(const vec3_t aim, const vec3_t forward, float distance,
                                  qboolean visible, qboolean clearShot)
{
	gentity_t *self = NPCS.NPC;
	gNPC_t *ai = NPCS.NPCInfo;
	const qboolean hurt = self->health <= self->client->ps.stats[STAT_MAX_HEALTH] / 2;
	if (visible && distance < 160) {
		vec3_t away;
		ai->squad.action = JAR_AI_WITHDRAW;
		ai->squad.until = 0;
		VectorScale(forward,-1,away);
		return NPC_TacticalMove(away,qfalse);
	}
	if (ai->squad.until <= level.time && visible && ai->squad.reconsiderAt <= level.time) {
		ai->squad.reconsiderAt = level.time + 2700 + (self->s.number%6)*133;
		const int wing = ai->squad.rank%3;
		if ((hurt || (wing && !clearShot)) && JAR_NavCover(self,aim,ai->squad.destination)) {
			ai->squad.action = JAR_AI_COVER;
			ai->squad.until = level.time + 2400;
		} else if (distance > 225 && distance < 1100 && wing && ai->squad.memberCount > 1) {
			float flank = wing == 1 ? 1.0f : -1.0f;
			vec3_t dir = {-forward[1]*flank, forward[0]*flank, 0};
			// Approach the side of the target's position rather than simply
			// circling in place when the party moves away.
			VectorMA(dir,distance > 450 ? .8f : .25f,forward,dir);
			VectorNormalize(dir);
			trace_t step;
			if (NPC_SafeTacticalStep(dir,&step)) {
				VectorMA(self->r.currentOrigin,208,dir,ai->squad.destination);
				ai->squad.action = JAR_AI_FLANK;
				ai->squad.until = level.time + 1500;
			}
		}
	}
	if (ai->squad.until > level.time) {
		if (ai->squad.action == JAR_AI_COVER &&
		    DistanceSquared(ai->squad.destination,self->r.currentOrigin) <= 36*36) {
			NPCS.ucmd.upmove = -127;
			return qtrue;
		}
		if (NPC_SquadApproach(ai->squad.destination,28)) return qtrue;
		ai->squad.until = 0;
	}
	ai->squad.action = clearShot && distance <= 448 ? JAR_AI_GUARD : JAR_AI_ADVANCE;
	return qfalse;
}
