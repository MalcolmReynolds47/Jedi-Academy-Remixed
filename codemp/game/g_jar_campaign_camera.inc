// A monitor is private to its operator. An invisible portal at that player's
// head requests the remote PVS, so the player body stays in its original room.
#include "jar_campaign_view.h"

typedef struct {
	gentity_t *camera, *portal;
	unsigned cameraEpoch, portalEpoch;
	int connection, readyAt, buttons, angles[2];
	vec3_t bodyAngles;
} jarMonitor_t;
static jarMonitor_t jarMonitors[MAX_CLIENTS];

static void JAR_MonitorUse(gentity_t *camera, gentity_t *other, gentity_t *viewer);

static qboolean JAR_GunView(gentity_t *camera) {
	return !Q_stricmp(camera->classname, "misc_panel_turret");
}

static qboolean JAR_ValidCamera(jarMonitor_t *m) {
	return m->camera && m->camera->inuse && m->camera->use == JAR_MonitorUse &&
		JAR_MP_EntityEpoch(m->camera->s.number) == m->cameraEpoch;
}

static qboolean JAR_ValidPortal(jarMonitor_t *m) {
	return m->portal && m->portal->inuse && m->portal->s.time2 == JAR_CAMPAIGN_VIEW_TAG &&
		JAR_MP_EntityEpoch(m->portal->s.number) == m->portalEpoch;
}

static qboolean JAR_MonitorOccupied(gentity_t *camera, int except) {
	int i;
	for (i = 0; i < level.maxclients; ++i) {
		jarMonitor_t *m = &jarMonitors[i];
		if (i != except && m->camera == camera && JAR_ValidCamera(m) && JAR_ValidPortal(m)) return qtrue;
	}
	return qfalse;
}

static void JAR_ReleaseMonitor(int slot, qboolean triggerExit) {
	jarMonitor_t *m = &jarMonitors[slot];
	gentity_t *viewer = &g_entities[slot], *camera = JAR_ValidCamera(m) ? m->camera : NULL;
	qboolean connected = viewer->inuse && viewer->client && viewer->client->pers.connected == CON_CONNECTED &&
		viewer->client->pers.connectTime == m->connection;
	if (JAR_ValidPortal(m)) G_FreeEntity(m->portal);
	memset(m, 0, sizeof(*m));
	if (!camera || !triggerExit) return;
	if (connected) G_Sound(viewer, CHAN_AUTO, G_SoundIndex("sound/movers/switches/button_09"));
	if (!JAR_MonitorOccupied(camera, -1)) {
		const char *target = JAR_GunView(camera) ? camera->target2 : camera->target4;
		if (VALIDSTRING(target))
			G_UseTargets2(camera, connected ? viewer : JAR_CampaignLeader(), target);
	}
}

static void JAR_MonitorAim(gentity_t *camera) {
	vec3_t dir, angles, point;
	camera->nextthink = level.time + 50;
	camera->s.loopSound = 0;
	if ((camera->flags & FL_INACTIVE) || !JAR_DeviceTarget(camera, point)) return;
	VectorSubtract(point, camera->r.currentOrigin, dir);
	if (!VectorNormalize(dir)) return;
	vectoangles(dir, angles);
	if (fabsf(AngleSubtract(angles[PITCH], camera->r.currentAngles[PITCH])) > 0.1f ||
		fabsf(AngleSubtract(angles[YAW], camera->r.currentAngles[YAW])) > 0.1f)
		camera->s.loopSound = camera->noise_index;
	G_SetAngles(camera, angles);
}

static void JAR_MonitorEye(gentity_t *camera, vec3_t eye, vec3_t dir) {
	trace_t tr;
	AngleVectors(camera->r.currentAngles, dir, NULL, NULL);
	VectorMA(camera->r.currentOrigin, JAR_GunView(camera) ? 28 : 11, dir, eye);
	trap->Trace(&tr, camera->r.currentOrigin, NULL, NULL, eye, camera->s.number, MASK_SOLID, qfalse, 0, 0);
	if (tr.fraction < 1 && !tr.startsolid) VectorMA(tr.endpos, -1, dir, eye);
}

static void JAR_UpdateMonitor(int slot) {
	jarMonitor_t *m = &jarMonitors[slot];
	gentity_t *viewer = &g_entities[slot], *portal = m->portal, *camera = m->camera;
	vec3_t body, dir;
	if (!camera) return;
	if (!JAR_ValidCamera(m) || !JAR_ValidPortal(m) || !JAR_CampaignPlayer(viewer) ||
		viewer->client->pers.connectTime != m->connection || (camera->flags & FL_INACTIVE) || JAR_SceneActive()) {
		JAR_ReleaseMonitor(slot, qtrue);
		return;
	}
	VectorCopy(viewer->client->ps.origin, body);
	body[2] += viewer->client->ps.viewheight;
	G_SetOrigin(portal, body);
	JAR_MonitorEye(camera, portal->s.origin2, dir);
	G_SetAngles(portal, camera->r.currentAngles);
	portal->s.otherEntityNum = camera->s.number;
	portal->s.health = Com_Clampi(0, 1023, camera->health);
	portal->s.maxhealth = Com_Clampi(0, 1023, camera->maxHealth);
	trap->LinkEntity((sharedEntity_t *)portal);
}

static void JAR_MonitorUse(gentity_t *camera, gentity_t *other, gentity_t *viewer) {
	jarMonitor_t *m;
	gentity_t *portal;
	int slot;
	const char *target;
	if (!JAR_CampaignPlayer(viewer) || (camera->flags & FL_INACTIVE) ||
		viewer->client->ps.m_iVehicleNum || viewer->client->ps.emplacedIndex || JAR_SceneActive()) return;
	slot = viewer->s.number;
	m = &jarMonitors[slot];
	if (JAR_GunView(camera) && JAR_MonitorOccupied(camera, slot)) {
		trap->SendServerCommand(slot, "cp \"Turret already in use\"");
		return;
	}
	if (m->camera) {
		if (m->camera == camera && JAR_ValidCamera(m)) return;
		JAR_ReleaseMonitor(slot, qfalse);
	}
	portal = G_TrySpawn();
	if (!portal) return;
	portal->classname = "campaign_monitor";
	portal->s.eType = ET_INVISIBLE;
	portal->s.time2 = JAR_CAMPAIGN_VIEW_TAG;
	portal->s.owner = slot;
	portal->r.svFlags = SVF_SINGLECLIENT | SVF_PORTAL;
	portal->r.singleClient = slot;
	m->camera = camera;
	m->cameraEpoch = JAR_MP_EntityEpoch(camera->s.number);
	m->portal = portal;
	m->portalEpoch = JAR_MP_EntityEpoch(portal->s.number);
	if (JAR_GunView(camera)) portal->s.frame = JAR_VIEW_TURRET;
	else if (VALIDSTRING(camera->target2)) {
		gentity_t *next = G_Find(NULL, FOFS(targetname), camera->target2);
		if (next && next != camera && next->use == JAR_MonitorUse && !JAR_GunView(next) && !(next->flags & FL_INACTIVE))
			portal->s.frame = JAR_VIEW_CYCLE;
	}
	m->connection = viewer->client->pers.connectTime;
	m->readyAt = level.time + 250;
	m->buttons = viewer->client->pers.cmd.buttons;
	m->angles[PITCH] = viewer->client->pers.cmd.angles[PITCH];
	m->angles[YAW] = viewer->client->pers.cmd.angles[YAW];
	VectorCopy(viewer->client->ps.viewangles, m->bodyAngles);
	JAR_UpdateMonitor(slot);
	G_Sound(viewer, CHAN_AUTO, G_SoundIndex(JAR_GunView(camera) ?
		"sound/movers/objects/ladygun_on" : "sound/movers/switches/button_08"));
	target = JAR_GunView(camera) ? camera->target : camera->target3;
	if (VALIDSTRING(target)) G_UseTargets2(camera, viewer, target);
}

static void JAR_PanelFire(gentity_t *gun, gentity_t *viewer) {
	vec3_t muzzle, dir;
	JAR_MonitorEye(gun, muzzle, dir);
	if (!JAR_DeviceShot(gun, viewer, muzzle, dir, 9)) return;
	gun->attackDebounceTime = level.time + gun->delay;
	G_Sound(gun, CHAN_WEAPON, gun->noise_index);
	G_PlayEffectID(G_EffectIndex("ships/imp_blastermuzzleflash"), muzzle, dir);
}

qboolean JAR_CampaignCameraCommand(gentity_t *viewer, usercmd_t *cmd) {
	jarMonitor_t *m;
	gentity_t *camera;
	int i, slot, buttons;
	qboolean use;
	if (!viewer || !cmd || viewer->s.number < 0 || viewer->s.number >= level.maxclients) return qfalse;
	slot = viewer->s.number;
	m = &jarMonitors[slot];
	if (!m->camera || !JAR_CampaignActive()) return qfalse;
	if (!JAR_CampaignPlayer(viewer) || !JAR_ValidCamera(m) || !JAR_ValidPortal(m) ||
		viewer->client->pers.connectTime != m->connection || JAR_SceneActive()) {
		JAR_ReleaseMonitor(slot, qtrue);
		return qfalse;
	}
	camera = m->camera;
	buttons = cmd->buttons;
	use = (buttons & BUTTON_USE) && !(m->buttons & BUTTON_USE);
	m->buttons = buttons;
	// The body remains damageable. Preserve its physical view on exit without
	// editing raw mouse deltas or snapping the player to the monitor's angles.
	for (i = 0; i < 3; ++i)
		viewer->client->ps.delta_angles[i] = ANGLE2SHORT(m->bodyAngles[i]) - cmd->angles[i];
	if (level.time >= m->readyAt && (cmd->forwardmove || cmd->rightmove || cmd->upmove || use)) {
		gentity_t *next = NULL;
		if (use && !JAR_GunView(camera) && VALIDSTRING(camera->target2))
			next = G_Find(NULL, FOFS(targetname), camera->target2);
		if (next && next != camera && next->use == JAR_MonitorUse && !JAR_GunView(next) && !(next->flags & FL_INACTIVE))
			JAR_MonitorUse(next, camera, viewer);
		else JAR_ReleaseMonitor(slot, qtrue);
	} else if (JAR_GunView(camera)) {
		vec3_t angles;
		VectorCopy(camera->r.currentAngles, angles);
		for (i = 0; i < 2; ++i) {
			float range = i == PITCH ? camera->random : camera->radius;
			float step = AngleNormalize180(SHORT2ANGLE(cmd->angles[i]) - SHORT2ANGLE(m->angles[i]));
			float offset = AngleSubtract(angles[i], camera->pos1[i]) + step;
			angles[i] = camera->pos1[i] + (range > 0 ? Com_Clamp(-range, range, offset) : offset);
			m->angles[i] = cmd->angles[i];
		}
		G_SetAngles(camera, angles);
		if (level.time >= m->readyAt && (buttons & BUTTON_ATTACK) && camera->attackDebounceTime <= level.time)
			JAR_PanelFire(camera, viewer);
	}
	cmd->forwardmove = cmd->rightmove = cmd->upmove = 0;
	cmd->buttons &= BUTTON_TALK;
	cmd->weapon = viewer->client->ps.weapon;
	cmd->generic_cmd = 0;
	return qtrue;
}

static void JAR_MonitorDie(gentity_t *camera, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	int i;
	unsigned epoch = JAR_MP_EntityEpoch(camera->s.number);
	qboolean gun = JAR_GunView(camera);
	gentity_t *operatorEntity = NULL;
	camera->takedamage = qfalse;
	for (i = 0; i < level.maxclients; ++i) {
		if (jarMonitors[i].camera != camera) continue;
		operatorEntity = &g_entities[i];
		JAR_ReleaseMonitor(i, qtrue);
		if (!camera->inuse || epoch != JAR_MP_EntityEpoch(camera->s.number)) return;
	}
	camera->use = NULL;
	G_PlayEffectID(G_EffectIndex(gun ? "turret/explode" : "sparks/spark"), camera->r.currentOrigin, vec3_origin);
	if (gun && VALIDSTRING(camera->target3))
		G_UseTargets2(camera, operatorEntity ? operatorEntity : JAR_CampaignLeader(), camera->target3);
	if (camera->inuse && epoch == JAR_MP_EntityEpoch(camera->s.number)) G_FreeEntity(camera);
}

static void JAR_SpawnMonitor(gentity_t *ent, qboolean gun) {
	JAR_CampaignModel(ent, gun ? "models/map_objects/imp_mine/ladyluck_gun.md3" :
		"models/map_objects/kejim/impcam.md3");
	VectorSet(ent->r.mins, -8, -8, -12);
	VectorSet(ent->r.maxs, 8, 8, 0);
	ent->r.contents = CONTENTS_SOLID;
	ent->use = JAR_MonitorUse;
	if (ent->spawnflags & 1) {
		ent->health = ent->maxHealth = ent->health > 0 ? ent->health : (gun ? 200 : 10);
		ent->die = JAR_MonitorDie;
		ent->takedamage = qtrue;
	}
	if (gun) {
		VectorCopy(ent->s.angles, ent->pos1);
		G_SpawnFloat("radius", "90", &ent->radius);
		G_SpawnFloat("random", "60", &ent->random);
		G_SpawnFloat("speed", "3000", &ent->speed);
		G_SpawnInt("delay", "200", &ent->delay);
		G_SpawnInt("damage", "50", &ent->damage);
		ent->noise_index = G_SoundIndex("sound/movers/objects/ladygun_fire");
		RegisterItem(BG_FindItemForWeapon(WP_TURRET));
	} else {
		gentity_t *base = G_TrySpawn();
		if (base) {
			base->classname = "campaign_camera_mount";
			VectorCopy(ent->s.origin, base->s.origin);
			base->s.origin[2] += 16;
			VectorCopy(ent->s.angles, base->s.angles);
			JAR_CampaignModel(base, "models/map_objects/kejim/impcam_base.md3");
			trap->LinkEntity((sharedEntity_t *)base);
		}
		ent->noise_index = G_SoundIndex("sound/movers/objects/cameramove_lp2");
		ent->think = JAR_MonitorAim;
		ent->nextthink = level.time + 100;
	}
	trap->LinkEntity((sharedEntity_t *)ent);
}
