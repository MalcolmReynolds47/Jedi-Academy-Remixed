// Campaign-only spawn adapters for authored SP map devices.
// Included in g_spawn.c after native spawn declarations and before G_CallSpawn.
#include "g_jar_campaign_entities.h"

extern qboolean JAR_CampaignActive(void);
extern gentity_t *JAR_CampaignLeader(void);
extern qboolean JAR_CampaignKey(const char *name, int delta);
extern qboolean JAR_SceneActive(void);

static qboolean JAR_CampaignPlayer(gentity_t *ent) {
	return ent && ent->inuse && ent->client && ent->s.number >= 0 && ent->s.number < level.maxclients &&
		ent == &g_entities[ent->s.number] && ent->client->pers.connected == CON_CONNECTED &&
		ent->client->sess.sessionTeam != TEAM_SPECTATOR && ent->health > 0 && ent->client->ps.pm_type == PM_NORMAL;
}

static void JAR_CampaignModel(gentity_t *ent, const char *model) {
	ent->s.eType = ET_GENERAL;
	ent->s.modelindex = G_ModelIndex(model);
	G_SetOrigin(ent, ent->s.origin);
	G_SetAngles(ent, ent->s.angles);
}

// info_null is normally freed by the MP spawner. Retain coordinates only,
// not hundreds of helper entities or their target names in the live world.
typedef struct jarDeviceAnchor_s {
	struct jarDeviceAnchor_s *next;
	const char *name;
	vec3_t origin;
} jarDeviceAnchor_t;
static jarDeviceAnchor_t *jarDeviceAnchors;
static jarDeviceAnchor_t *jarApproaches;

// MP keeps a navgoal's tag but discards the links that the solo navigator
// uses to approach it. Keep these separate from ordinary device targets.
qboolean JAR_CampaignApproach(const vec3_t goal, vec3_t point) {
	vec3_t endpoint;
	for (const jarDeviceAnchor_t *a=jarApproaches; a; a=a->next) {
		if (TAG_GetOrigin2(NULL,a->name,endpoint) && DistanceSquared(goal,endpoint) < 1) {
			VectorCopy(a->origin,point);
			return qtrue;
		}
	}
	return qfalse;
}

qboolean JAR_CampaignAnchor(const char *name, vec3_t point) {
	if (!JAR_CampaignActive() || !VALIDSTRING(name)) return qfalse;
	for (const jarDeviceAnchor_t *a=jarDeviceAnchors; a; a=a->next) {
		if (!Q_stricmp(name,a->name)) {
			VectorCopy(a->origin,point);
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean JAR_DeviceTarget(gentity_t *ent, vec3_t point) {
	if (!VALIDSTRING(ent->target)) return qfalse;
	if (ent->genericValue13) {
		VectorCopy(ent->pos2, point);
		return qtrue;
	}
	if (!ent->enemy || !ent->enemy->inuse ||
		JAR_MP_EntityEpoch(ent->enemy->s.number) != (unsigned)ent->genericValue14) {
		ent->enemy = G_Find(NULL, FOFS(targetname), ent->target);
		if (!ent->enemy) {
			if (JAR_CampaignAnchor(ent->target, point)) {
				VectorCopy(point, ent->pos2);
				ent->genericValue13 = 1;
				return qtrue;
			}
			return qfalse;
		}
		ent->genericValue14 = (int)JAR_MP_EntityEpoch(ent->enemy->s.number);
	}
	VectorCopy(ent->enemy->r.currentOrigin, point);
	return qtrue;
}

#include "g_jar_campaign_rail.inc"
#include "g_jar_campaign_supplies.inc"
#include "g_jar_campaign_converters.inc"
#include "g_jar_campaign_hazards.inc"
#include "g_jar_campaign_guns.inc"
#include "g_jar_campaign_camera.inc"
#include "g_jar_campaign_movement.inc"

void JAR_CampaignEntitiesReset(void) {
	memset(&jarRail, 0, sizeof(jarRail));
	memset(jarMonitors, 0, sizeof(jarMonitors));
	JAR_CampaignPrepareMovement();
	jarDeviceAnchors = NULL;
	jarApproaches = NULL;
	jarEWebNativeDeath = NULL;
	jarSecrets = jarSecretTotal = 0;
}

void JAR_CampaignEntityFrame(void) {
	int i;
	if (!JAR_CampaignActive()) return;
	JAR_RailFrame();
	for (i = 0; i < level.maxclients; ++i) if (jarMonitors[i].camera) JAR_UpdateMonitor(i);
}

// Zonju gives the party one bike at the start. The next spare is over
// 3,000 units down the route. Keep the original and line up real swoops
// on the open side of its platform for the other available player slots.
static void JAR_TripStartingSwoops(const gentity_t *first) {
	int i;
	if (level.mBSPInstanceDepth || Q_stricmp(level.mapname, "maps/t2_trip.bsp") ||
		VALIDSTRING(first->targetname) || !VALIDSTRING(first->NPC_targetname) ||
		Q_stricmp(first->NPC_targetname, "playerswoop") || !VALIDSTRING(first->NPC_type) ||
		Q_stricmp(first->NPC_type, "swoop") || first->s.origin[0] != -5568 ||
		first->s.origin[1] != -22304 || first->s.origin[2] != 1724) return;

	for (i = 1; i < level.maxclients && i < 4; ++i) {
		gentity_t *extra = G_TrySpawn();
		if (!extra) break;
		extra->classname = first->classname;
		extra->NPC_type = first->NPC_type;
		extra->NPC_targetname = first->NPC_targetname;
		extra->spawnflags = first->spawnflags;
		VectorCopy(first->s.origin, extra->s.origin);
		extra->s.origin[0] -= 128 * i;
		VectorCopy(first->s.angles, extra->s.angles);
		if (!JAR_CampaignSpawnActor(extra)) SP_NPC_Vehicle(extra);
	}
}

qboolean JAR_CampaignSpawnEntity(gentity_t *ent) {
	const char *name;
	if (!level.spawning || !JAR_CampaignActive() || !ent || !VALIDSTRING(ent->classname)) return qfalse;
	name = ent->classname;
	if (JAR_SpawnConverter(ent)) return qtrue;
	// Vjun III and Byss ceiling guns share a classname with Siege's two-piece
	// ground cannon. Keep the authored classname for checkpoint identity.
	if (!Q_stricmp(name, "misc_turret") && !level.mBSPInstanceDepth &&
		((!Q_stricmp(level.mapname, "maps/vjun3.bsp") && !(ent->spawnflags & ~(256 | 512))) ||
		 (!Q_stricmp(level.mapname, "maps/t3_byss.bsp") && !ent->spawnflags))) {
		SP_misc_turretG2(ent);
		// The upper Vjun pair is excluded on easy and medium. Keep an inert
		// map slot so older checkpoints can still match all three mounts.
		if (ent->spawnflags & (256 << Com_Clampi(0, 2, g_npcspskill.integer))) {
			trap->UnlinkEntity((sharedEntity_t *)ent);
			ent->r.svFlags |= SVF_NOCLIENT;
			ent->r.contents = ent->nextthink = 0;
			ent->takedamage = qfalse;
			ent->think = NULL;
			ent->use = NULL;
		}
		return qtrue;
	}
	if (!Q_stricmp(name, "NPC_Vehicle")) {
		JAR_TripStartingSwoops(ent);
		return qfalse; // The regular vehicle spawner still owns the map entity.
	}
	if (!Q_stricmp(name, "rail_track") || !Q_stricmp(name, "rail_lane") || !Q_stricmp(name, "rail_mover"))
		JAR_SpawnRail(ent);
	else if (!Q_stricmp(name, "misc_model_ammo_rack")) JAR_SpawnRack(ent, qtrue);
	else if (!Q_stricmp(name, "misc_model_gun_rack")) JAR_SpawnRack(ent, qfalse);
	else if (!Q_stricmp(name, "misc_security_panel")) JAR_SpawnPanel(ent);
	else if (!Q_stricmp(name, "misc_model_beacon")) JAR_SpawnWedge(ent, qfalse);
	else if (!Q_stricmp(name, "misc_model_bomb_planted")) JAR_SpawnWedge(ent, qtrue);
	else if (!Q_stricmp(name, "misc_gas_tank")) JAR_SpawnCrate(ent, qtrue);
	else if (!Q_stricmp(name, "misc_exploding_crate")) JAR_SpawnCrate(ent, qfalse);
	else if (!Q_stricmp(name, "misc_trip_mine")) JAR_SpawnMine(ent);
	else if (!Q_stricmp(name, "fx_target_beam")) JAR_SpawnBeam(ent);
	else if (!Q_stricmp(name, "misc_camera")) JAR_SpawnMonitor(ent, qfalse);
	else if (!Q_stricmp(name, "misc_panel_turret")) JAR_SpawnMonitor(ent, qtrue);
	else if (!Q_stricmp(name, "misc_ion_cannon")) JAR_SpawnIon(ent);
	else if (!Q_stricmp(name, "misc_sentry_turret")) JAR_SpawnSentry(ent);
	else if (!Q_stricmp(name, "emplaced_eweb")) JAR_SpawnEWeb(ent);
	else if (!Q_stricmp(name, "misc_atst_drivable")) {
		ent->classname = "NPC_Vehicle";
		ent->NPC_type = "atst_vehicle";
		SP_NPC_Vehicle(ent);
	} else if (!Q_stricmp(name, "target_secret")) {
		ent->use = JAR_CampaignSecret;
		ent->noise_index = G_SoundIndex("sound/interface/secret_area");
		if (ent->count > jarSecretTotal) jarSecretTotal = ent->count;
		if (!jarSecretTotal) jarSecretTotal = 1;
	} else if (!Q_stricmp(name, "waypoint_navgoal") && !level.mBSPInstanceDepth &&
	           VALIDSTRING(ent->targetname) && VALIDSTRING(ent->target)) {
		jarDeviceAnchor_t *a = G_Alloc(sizeof(*a));
		a->next = jarApproaches;
		a->name = ent->target;
		VectorCopy(ent->s.origin,a->origin);
		jarApproaches = a;
		return qfalse; // retain the normal tag registration
	} else if (!Q_stricmp(name, "info_null") && VALIDSTRING(ent->targetname)) {
		jarDeviceAnchor_t *anchor = G_Alloc(sizeof(*anchor));
		anchor->next = jarDeviceAnchors;
		anchor->name = ent->targetname;
		VectorCopy(ent->s.origin, anchor->origin);
		jarDeviceAnchors = anchor;
		return qfalse; // let the game's SP_info_null free the temporary slot
	} else return qfalse;
	return qtrue;
}
