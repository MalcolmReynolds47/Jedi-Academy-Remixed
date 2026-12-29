// Shared Sandbox and co-op starts. GPL-2.0-only.
#include "g_jar_party_rider.h"

// A stock SP map often has a single start. Never use another player or
// NPC as a disposable blocker when the next member of the party arrives.
// A clear floor can sit inside a non-solid damage brush. Check the same
// standing hull as G_TouchTriggers, without firing any trigger callbacks.
static qboolean JAR_HarmfulLanding(const gentity_t *player, const vec3_t at)
{
	vec3_t low, high;
	int nearby[128];
	VectorAdd(at,playerMins,low);
	VectorAdd(at,playerMaxs,high);
	const int count = trap->EntitiesInBox(low,high,nearby,ARRAY_LEN(nearby));
	if (count < 0 || count >= (int)ARRAY_LEN(nearby)) return qtrue;
	for (int i=0; i<count; ++i) {
		const gentity_t *volume = &g_entities[nearby[i]];
		if (!volume->inuse || !volume->touch || !volume->damage || (volume->flags & FL_INACTIVE) ||
		    !(volume->r.contents & CONTENTS_TRIGGER) || !VALIDSTRING(volume->classname) ||
		    Q_stricmp(volume->classname,"trigger_hurt")) continue;
		if (VALIDSTRING(volume->NPC_targetname) && (!VALIDSTRING(player->script_targetname) ||
		    Q_stricmp(volume->NPC_targetname,player->script_targetname))) continue;
		if (trap->EntityContact(low,high,(const sharedEntity_t *)volume,qfalse)) return qtrue;
	}
	return qfalse;
}

static qboolean JAR_StartSpace(const gentity_t *player, const vec3_t at, qboolean candidate)
{
	trace_t occupied;
	const qboolean protect = candidate && JAR_CampaignActive();
	trap->Trace(&occupied,at,playerMins,playerMaxs,at,player->s.number,
	            MASK_PLAYERSOLID | (protect ? CONTENTS_LAVA|CONTENTS_SLIME : 0),qfalse,0,0);
	if (occupied.startsolid || occupied.allsolid) return qfalse;
	// Ghosted/temporarily non-solid players still own their standing space.
	for (int i=0; i<level.maxclients; ++i) {
		const gentity_t *other = &g_entities[i];
		if (other == player || !other->inuse || !other->client ||
		    other->client->pers.connected != CON_CONNECTED ||
		    other->client->sess.sessionTeam == TEAM_SPECTATOR || other->health <= 0) continue;
		const float *origin = other->client->ps.origin;
		const float height = playerMaxs[2]-playerMins[2];
		// A vehicle start can sit just above its mounted pilot. A teammate
		// placed on the seat can settle into the pilot's dismount trace.
		const float above = height + (JAR_CampaignActive() && other->client->ps.m_iVehicleNum ? STEPSIZE : 0);
		if (fabsf(origin[0]-at[0]) < 32 && fabsf(origin[1]-at[1]) < 32 &&
		    at[2]-origin[2] > -height && at[2]-origin[2] < above) return qfalse;
	}
	// Reject hazardous candidates before scanning the entire cast. A blocked
	// landing can visit all 288 points in the search rings.
	if (trap->PointContents(at,player->s.number) & (CONTENTS_LAVA|CONTENTS_SLIME|CONTENTS_SOLID)) return qfalse;
	if (protect && JAR_HarmfulLanding(player,at)) return qfalse;
	// Keep a place for actors who enter on a delayed script cue. Their
	// spawners have no collision yet, but blocking them stalls the mission.
	if (JAR_CampaignActive()) {
		for (int i=MAX_CLIENTS; i<level.num_entities; ++i) {
			const gentity_t *cast = &g_entities[i];
			if (!cast->inuse || !cast->NPC_type || !JAR_CampaignActor(cast)) continue;
			if (cast->client && cast->health>0) continue;
			const float *pt = cast->s.origin;
			if (fabsf(pt[0]-at[0]) < 40 && fabsf(pt[1]-at[1]) < 40 && fabsf(pt[2]-at[2]) < 64)
				return qfalse;
		}
	}
	return qtrue;
}

// A swipe can leave the hand over the monster's hull. Look for a clear
// standing volume near the hand, without crossing a wall to put someone down.
// Co-op uses the same safe floor for a live release and a restored checkpoint.
qboolean G_MonsterLanding(const gentity_t *self, const gentity_t *victim, vec3_t landing)
{
	static const float turns[] = {0, 45, -45, 90, -90, 135, -135, 180};
	const qboolean coop = victim->s.number >= 0 && victim->s.number < level.maxclients &&
		!(victim->r.svFlags & SVF_BOT) && JAR_CampaignActive();
	const int count = (int)ARRAY_LEN(turns);
	const int pathMask = coop ? MASK_PLAYERSOLID & ~CONTENTS_BODY : MASK_SOLID;
	vec3_t point, from, forward, angles = {0};
	trace_t tr;
	VectorCopy(self->r.currentOrigin, from);
	from[2] += 12;
	// Keep the hand and original eight directions first. Two short extra
	// rings let a party member clear the edge of a narrow hazard.
	for (int i = -1; i < count * (coop ? 3 : 1); ++i)
	{
		if (i < 0)
			VectorCopy(victim->client->ps.origin, point);
		else
		{
			const int ring = i / count;
			angles[YAW] = self->client->ps.viewangles[YAW] + turns[i % count] + (ring == 1 ? 22.5f : 0);
			AngleVectors(angles, forward, NULL, NULL);
			VectorMA(from, self->r.maxs[0] + victim->r.maxs[0] + 24 + 48*ring, forward, point);
		}
		trap->Trace(&tr, from, NULL, NULL, point, self->s.number, pathMask, qfalse, 0, 0);
		if (tr.startsolid || tr.allsolid || tr.fraction < 1)
			continue;
		vec3_t floor;
		VectorCopy(point, floor);
		floor[2] = self->r.currentOrigin[2] + self->r.mins[2] - 96;
		trap->Trace(&tr, point, coop ? playerMins : victim->r.mins, coop ? playerMaxs : victim->r.maxs, floor,
			victim->s.number, coop ? MASK_PLAYERSOLID : victim->clipmask, qfalse, 0, 0);
		if (tr.startsolid || tr.allsolid || tr.fraction == 1 || tr.plane.normal[2] < 0.7f ||
			(tr.entityNum < ENTITYNUM_WORLD && g_entities[tr.entityNum].client))
			continue;
		tr.endpos[2] += 0.125f;
		if (coop && !JAR_StartSpace(victim,tr.endpos,qtrue)) continue;
		VectorCopy(tr.endpos, landing);
		return qtrue;
	}
	return qfalse;
}

static qboolean JAR_SharedStart(gentity_t *player, vec3_t origin, float yaw, const gentity_t *lead)
{
	const qboolean regroup = lead != NULL;
	const int support = regroup ? lead->client->ps.groundEntityNum : ENTITYNUM_NONE;
	const qboolean riding = regroup && JAR_CampaignActive() && JAR_PassengerMover(support);
	// Keep authored starts and cutscene marks when they are unobstructed.
	if (JAR_StartSpace(player,origin,regroup)) return qtrue;
	// After the river puzzle the party faces the path out. A fourth
	// player on Rosh's side can pen him in behind the group. Prefer the
	// opposite side of the scripted mark, even when guests stay put.
	vec3_t mark, companion, fallback;
	qboolean deferred = qfalse;
	const qboolean puzzle = JAR_CampaignActive() && !Q_stricmp(level.mapname,"maps/yavin1b.bsp") &&
	    TAG_GetOrigin2(NULL,"player_pos_rosh_puz",mark) && DistanceSquared(origin,mark) < 16*16 &&
	    TAG_GetOrigin2(NULL,"rosh_puzzle",companion);
	if (puzzle) {
		VectorSubtract(companion,mark,companion);
		companion[2] = 0;
	}
	// Keep the leader's line of travel clear on join, rescue and catch-up.
	// Authored starts and scripted marks keep their original search order.
	const qboolean behind = regroup && !puzzle;
	// Check a small ring next to the authored start first. Accept a floor
	// only on this side of any solid wall, with room for a standing player.
	// Some missions start in a sloped chute. If there is no standing
	// position, use the clear space just above that same slide.
	vec3_t slope;
	qboolean slide = qfalse;
	for (int ring=1; ring<=8; ++ring) {
		// A centered rider can put the whole first ring inside the
		// shaft walls. Try a closer seat on that same car before
		// searching farther away. Keep the full standing clearance.
		const int regular = 8 * ring;
		const int extra = riding && ring == 1 ? 16 : 0;
		for (int i=0; i<regular+extra; ++i) {
			const qboolean close = i >= regular;
			if (close && deferred) break;
			const int index = close ? i-regular : i;
			const float radius = close ? 38.0f : 48.0f*ring;
			const int divisions = close ? 2 : ring;
			// Search from directly behind, alternating left and right.
			const int step = (index & 1) ? -(index+1)/2 : index/2;
			float angle = behind ? DEG2RAD(yaw+180+step*45.0f/divisions) : DEG2RAD(yaw+90+index*45.0f/divisions);
			vec3_t top, bottom;
			trace_t tr;
			VectorCopy(origin,top);
			top[0] += cosf(angle)*radius;
			top[1] += sinf(angle)*radius;
			top[2] += STEPSIZE;
			trap->Trace(&tr,origin,NULL,NULL,top,player->s.number,
			            MASK_PLAYERSOLID & ~CONTENTS_BODY,qfalse,0,0);
			if (tr.startsolid || tr.fraction < 1) continue;
			VectorCopy(top,bottom);
			bottom[2] -= 112;
			trap->Trace(&tr,top,playerMins,playerMaxs,bottom,player->s.number,
			            MASK_PLAYERSOLID,qfalse,0,0);
			if (tr.startsolid || tr.allsolid || tr.fraction >= 1 ||
			    (tr.entityNum < ENTITYNUM_WORLD && g_entities[tr.entityNum].client)) continue;
			if (close && (tr.entityNum != support || tr.plane.normal[2] < .7f)) continue;
			// Leave the floor inside Pmove's quarter-unit ground probe.
			tr.endpos[2] += regroup && JAR_CampaignActive() && JAR_PassengerMover(tr.entityNum) ? .125f : .25f;
			if (tr.plane.normal[2] < .7f) {
				if (!slide && ring<=2 && tr.plane.normal[2]>.2f && JAR_CampaignActive() &&
				    JAR_StartSpace(player,tr.endpos,qtrue)) {
					VectorCopy(tr.endpos,slope);
					slide = qtrue;
				}
				continue;
			}
			if (!JAR_StartSpace(player,tr.endpos,qtrue)) continue;
			if (behind && !close && ring <= 2 && i > 2*ring) {
				// Try the next ring's rear 90 degrees before using a side gap.
				if (!deferred) VectorCopy(tr.endpos,fallback);
				deferred = qtrue;
				continue;
			}
			if (puzzle && ring <= 2) {
				vec3_t offset;
				VectorSubtract(tr.endpos,origin,offset);
				if (DotProduct(offset,companion) > 0) {
					if (!deferred) VectorCopy(tr.endpos,fallback);
					deferred = qtrue;
					continue;
				}
			}
			VectorCopy(tr.endpos,origin);
			return qtrue;
		}
		// If the preferred side is blocked, keep the nearest clear spot.
		if (ring == 2 && deferred) {
			VectorCopy(fallback,origin);
			return qtrue;
		}
	}
	if (slide) VectorCopy(slope,origin);
	return slide;
}

// During a cutscene a stand-in may walk right through a player. Reuse
// party spawn checks before restoring collision, keeping the exact mark
// whenever it is clear. A moving obstruction may clear on a later frame.
qboolean JAR_CampaignRestoreBody(gentity_t *player)
{
	vec3_t at;
	playerState_t *ps = &player->client->ps;
	if (player->client->solidHack > level.time || ps->m_iVehicleNum) return qfalse;
	VectorCopy(ps->origin,at);
	if (!JAR_SharedStart(player,at,ps->viewangles[YAW],NULL)) return qfalse;
	player->r.contents |= CONTENTS_BODY;
	if (!VectorCompare(at,ps->origin)) JAR_CampaignPlace(player,at,ps->viewangles);
	else trap->LinkEntity((sharedEntity_t *)player);
	return qtrue;
}
