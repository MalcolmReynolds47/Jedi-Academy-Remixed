// SPDX-License-Identifier: GPL-2.0-only
// Included by g_spawn.c after the campaign entity spawners.
#include "g_jar_campaign_puzzles.h"

static int JAR_MapDelay(void) {
	float seconds;
	G_SpawnFloat("delay","0",&seconds);
	return seconds > 0 && seconds < 2147483 ? (int)(seconds * 1000.0f + 0.5f) : 0;
}

#include "g_jar_campaign_models.inc"
#include "g_jar_campaign_volumes.inc"

// Preserve authored sub-second delays on collapsing walkways in Rift.
// Non-campaign brushes continue to store whole seconds in delay.
int JAR_CampaignBlastDelay(const gentity_t *brush) {
	if (JAR_CampaignActive() && brush->genericValue11 > 0 && brush->classname &&
		!Q_stricmp(brush->classname,"func_breakable")) return brush->genericValue11;
	return 0;
}

qboolean JAR_CampaignSolitary(const gentity_t *ent) {
	return ent && ent->inuse && (ent->spawnflags & 32) && ent->genericValue12 &&
		ent->classname && !Q_stricmp(ent->classname,"func_static") && JAR_CampaignActive();
}

gentity_t *JAR_CampaignForceAim(gentity_t *player, qboolean pull, float range) {
	vec3_t eye, forward, end;
	trace_t tr;
	gentity_t *target;
	if (!JAR_CampaignActive() || !JAR_CampaignPlayer(player)) return NULL;
	VectorCopy(player->client->ps.origin,eye);
	eye[2] += player->client->ps.viewheight;
	AngleVectors(player->client->ps.viewangles,forward,NULL,NULL);
	VectorMA(eye,range,forward,end);
	// Some Force switches are non-solid opaque brushes. Trace the visible
	// face directly, since its center can be behind the supporting wall.
	trap->Trace(&tr,eye,NULL,NULL,end,player->s.number,MASK_SHOT|CONTENTS_OPAQUE,qfalse,0,0);
	if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.entityNum >= ENTITYNUM_WORLD) return NULL;
	target = g_entities + tr.entityNum;
	qboolean opaqueSwitch = target->r.contents == CONTENTS_OPAQUE && target->classname &&
		!Q_stricmp(target->classname,"func_static");
	if ((!opaqueSwitch && !JAR_CampaignSolitary(target)) || !(target->spawnflags & (pull ? 2 : 1)) ||
		(target->flags & FL_INACTIVE) || (target->s.eFlags & EF_NODRAW)) return NULL;
	return target;
}

// G_UseTargets / ICARUS still own all actual mission transitions. Preserve
// native dispatch for ordinary MP, player-created devices and instanced BSPs.
static qboolean JAR_CampaignPuzzleSpawn(gentity_t *e) {
	const char *name;
	int sight;
	if (!level.spawning || level.mBSPInstanceDepth || !JAR_CampaignActive() || !e || !VALIDSTRING(e->classname))
		return qfalse;
	name = e->classname;
	if (!Q_stricmp(name,"trigger_visible")) {
		JAR_MapSpawnVisible(e);
	} else if (!Q_stricmp(name,"trigger_push")) {
		JAR_MapSpawnPush(e);
	} else if (!Q_stricmp(name,"trigger_hurt")) {
		JAR_MapSpawnHurt(e);
	} else if (!Q_stricmp(name,"trigger_multiple") || !Q_stricmp(name,"trigger_once")) {
		if (!Q_stricmp(name,"trigger_multiple")) SP_trigger_multiple(e);
		else SP_trigger_once(e);
		e->delay = JAR_MapDelay();
		// Zonju ambushes use bit 32 and a shared active-rider limit.
		if ((e->spawnflags & 32) && !Q_stricmp(level.mapname,"maps/t2_trip.bsp"))
			G_SpawnInt("max_pilots","2",&e->genericValue15);
	} else if (!Q_stricmp(name,"misc_model_breakable")) {
		JAR_MapModel(e);
	} else if (!Q_stricmp(name,"misc_model_bomb_planted")) {
		if (!JAR_CampaignSpawnEntity(e)) return qfalse;
	} else if (!Q_stricmp(name,"func_breakable")) {
		SP_func_breakable(e);
		e->genericValue11 = JAR_MapDelay();
	} else if (!Q_stricmp(name,"func_usable")) {
		SP_func_usable(e);
		if (e->health > 0 && VALIDSTRING(e->paintarget)) {
			// Damage on these firing-range targets advances a script.
			// Ordinary MP treats all such movers as doors and toggles them.
			e->genericValue4 = 1;
			e->pain = JAR_MapSwitchPain;
		}
	} else if (!Q_stricmp(name,"func_static")) {
		SP_func_static(e);
		if (e->spawnflags & 32) e->genericValue12 = 1;
	} else if (!Q_stricmp(name,"func_door") && VALIDSTRING(e->model2)) {
		SP_func_door(e);
	} else return qfalse;
	if (!e->inuse) return qtrue;
	// All three userInt fields are one-bit values already sent by MP.
	// The marker is set only on campaign objects, so no protocol change.
	if (e->s.eType == ET_MOVER && VALIDSTRING(e->model2)) {
		vec3_t vector;
		if (G_SpawnVector("modelangles","0 0 0",vector)) {
			e->s.userInt3 = 1;
			VectorCopy(vector,e->s.angles2);
		}
		if (G_SpawnVector("modelscale_vec","1 1 1",vector)) {
			e->s.userInt2 = 1;
			VectorCopy(vector,e->s.origin2);
		}
	}
	if (G_SpawnInt("forcevisible","0",&sight) && sight) {
		e->s.userInt1 = 1;
		e->r.svFlags |= SVF_BROADCAST;
	}
	return qtrue;
}
