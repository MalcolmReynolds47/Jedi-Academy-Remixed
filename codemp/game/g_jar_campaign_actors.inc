// SP map casts, authored roles and cinematic doubles in the native MP NPC path.
// Included by NPC_spawn.c. Never infer a campaign role from a runtime spawn.
#include "g_jar_campaign_actors.h"

extern qboolean JAR_CampaignActive(void);
extern gentity_t *JAR_CampaignLeader(void);
extern qboolean JAR_SceneActive(void);
extern void JAR_SceneGroup(gentity_t *actor, const char *group);
extern void SP_NPC_spawner(gentity_t *self);
extern void NPC_Spawn_Go(gentity_t *self);
extern qboolean WP_SaberParseParms(const char *name, saberInfo_t *saber);

typedef struct {
	unsigned epoch;
	qboolean authored, performer, ready, unarmed, noDelay, hardOnly;
	float turf;
	vec3_t home;
	const char *cameraGroup;
} jarCastMember_t;
static jarCastMember_t jarCast[MAX_GENTITIES];

void JAR_CampaignActorsReset(void) {
	memset(jarCast, 0, sizeof(jarCast));
	JAR_CR_LoadEnemies();
}

qboolean JAR_CampaignActor(const gentity_t *ent) {
	int n;
	if (!ent || !ent->inuse) return qfalse;
	n = ent->s.number;
	return n >= MAX_CLIENTS && n < ENTITYNUM_WORLD && ent == &g_entities[n] &&
		jarCast[n].authored && jarCast[n].epoch == JAR_MP_EntityEpoch(n) && JAR_CampaignActive();
}

// Only bypass native spawn functions for classes they lack, or where the
// campaign actually selected another definition than ordinary MP would.
static char *JAR_CastTemplate(gentity_t *spawner) {
	const char *name = spawner->classname;
	const int f = spawner->spawnflags;
	if (!Q_stricmp(name, "NPC_Player")) return "player";
	if (!Q_stricmp(name, "NPC_BobaFett")) return "boba_fett";
	if (!Q_stricmp(name, "NPC_Chewbacca")) return "chewie";
	if (!Q_stricmp(name, "NPC_Kothos")) return (f & 1) ? "vkothos" : "dkothos";
	if (!Q_stricmp(name, "NPC_Lannik_Racto")) return "lannik_racto";
	if (!Q_stricmp(name, "NPC_Merchant")) return "merchant";
	if (!Q_stricmp(name, "NPC_Rax")) return "rax";
	if (!Q_stricmp(name, "NPC_Ragnos")) return "ragnos";
	if (!Q_stricmp(name, "NPC_Rosh_Penin"))
		return (f & 1) ? "rosh_dark" : (f & 2) ? "rosh_penin_noforce" : "rosh_penin";
	if (!Q_stricmp(name, "NPC_Monster_Mutant_Rancor") ||
		(!Q_stricmp(name, "NPC_Monster_Rancor") && (f & 1))) return "mutant_rancor";
	if (!Q_stricmp(name, "NPC_Monster_Sand_Creature")) return (f & 1) ? "sand_creature_fast" : "sand_creature";
	if (!Q_stricmp(name, "NPC_Kyle") && (f & 1)) return "kyle_boss";
	if (!Q_stricmp(name, "NPC_Droid_Remote")) return "remote_sp";
	if (!Q_stricmp(name, "NPC_ImpWorker")) return "impworker";
	if (!Q_stricmp(name, "NPC_Droid_Assassin"))
		return VALIDSTRING(spawner->NPC_type) ? spawner->NPC_type : "assassin_droid";
	if (!Q_stricmp(name, "NPC_Droid_Saber"))
		return VALIDSTRING(spawner->NPC_type) ? spawner->NPC_type :
			(f & 1) ? "saber_droid_training" : "saber_droid";
	if (!Q_stricmp(name, "NPC_HazardTrooper"))
		return VALIDSTRING(spawner->NPC_type) ? spawner->NPC_type :
			(f & 1) ? "hazardtrooperofficer" : (f & 2) ? "hazardtrooperconcussion" : "hazardtrooper";
	if (!Q_stricmp(name, "NPC_RocketTrooper"))
		return VALIDSTRING(spawner->NPC_type) ? spawner->NPC_type : (f & 1) ? "rockettrooper2officer" : "rockettrooper2";
	if (!Q_stricmp(name, "NPC_Saboteur"))
		return VALIDSTRING(spawner->NPC_type) ? spawner->NPC_type :
			(f & 1) ? "saboteursniper" : (f & 2) ? "saboteurpistol" : (f & 4) ? "saboteurcommando" : "saboteur";
	if (VALIDSTRING(spawner->NPC_type)) return NULL;
	if (!Q_stricmp(name, "NPC_Human_Merc") && VALIDSTRING(spawner->message)) return "human_merc_key";
	if (!Q_stricmp(name, "NPC_Prisoner") && (f & 1)) return Q_irand(0, 1) ? "elder" : "elder2";
	if (!Q_stricmp(name, "NPC_Reborn_New") && (f & 8))
		return (f & 1) ? "rebornmasterdual" : (f & 2) ? "rebornmasterstaff" : "rebornmaster";
	if (!Q_stricmp(name, "NPC_Rebel")) return "rebel";
	return NULL;
}

qboolean JAR_CampaignSpawnActor(gentity_t *spawner) {
	jarCastMember_t *member;
	char *definition, *name;
	int flag;
	if (!level.spawning || !JAR_CampaignActive() || !spawner || !VALIDSTRING(spawner->classname) ||
		Q_stricmpn(spawner->classname, "NPC_", 4) || spawner->s.number < MAX_CLIENTS ||
		spawner->s.number >= ENTITYNUM_WORLD) return qfalse;
	member = &jarCast[spawner->s.number];
	memset(member, 0, sizeof(*member));
	member->epoch = JAR_MP_EntityEpoch(spawner->s.number);
	member->authored = qtrue;
	member->performer = !Q_stricmp(spawner->classname, "NPC_Player");
	// Vjun III adds cultists to three late waves only on hard. Capture
	// the BSP exclusions before SP_NPC_Cultist rolls a new saber style
	// and replaces the flags. Keep the spawner and its checkpoint slot.
	member->hardOnly = (spawner->spawnflags & (256 | 512)) == (256 | 512) &&
		VALIDSTRING(spawner->targetname) && !Q_stricmp(spawner->classname, "NPC_Cultist") &&
		!Q_stricmp(level.mapname, "maps/vjun3.bsp") && JAR_CW_MapOrdinal(spawner);
	if (G_SpawnString("cameraGroup", "", &name) && VALIDSTRING(name)) member->cameraGroup = G_NewString(name);
	if (G_SpawnInt("nodelay", "0", &flag) && flag) member->noDelay = qtrue;
	if (!Q_stricmp(spawner->classname, "NPC_Monster_Sand_Creature"))
		G_SpawnFloat("turfrange", "0", &member->turf);
	definition = JAR_CastTemplate(spawner);
	if (!definition) return qfalse;
	spawner->NPC_type = definition;
	SP_NPC_spawner(spawner);
	return qtrue;
}

static gentity_t *JAR_CastLeader(void) {
	gentity_t *leader = JAR_CampaignLeader();
	return leader && leader->inuse && leader->client && leader->s.number >= 0 &&
		leader->s.number < level.maxclients && leader->client->pers.connected == CON_CONNECTED &&
		leader->client->sess.sessionTeam != TEAM_SPECTATOR ? leader : NULL;
}

// A dedicated server can prepare the map before anyone joins. Keep just the
// performer spawner queued until there is a real lead to copy.
static qboolean JAR_CastAwaitPlayer(gentity_t *spawner) {
	if (!JAR_CampaignActor(spawner) || !jarCast[spawner->s.number].performer || JAR_CastLeader()) return qfalse;
	spawner->think = NPC_Spawn_Go;
	spawner->nextthink = level.time + 100;
	return qtrue;
}

static void JAR_CastTransfer(gentity_t *spawner, gentity_t *actor) {
	jarCastMember_t *member = &jarCast[actor->s.number];
	memset(member, 0, sizeof(*member));
	if (!JAR_CampaignActor(spawner)) return;
	*member = jarCast[spawner->s.number];
	member->epoch = JAR_MP_EntityEpoch(actor->s.number);
	VectorCopy(spawner->s.origin, member->home);
}

static void JAR_CastBind(gentity_t *spawner, gentity_t *actor) {
	if (!JAR_CampaignActor(actor)) return;
	// ICARUS fills an unnamed spawner's script alias from its trigger.
	// The actor's own NPC_targetname must win (e.g. the second Kyle in
	// the training course). Keep the alias only for otherwise unnamed actors.
	if (!VALIDSTRING(actor->script_targetname) && VALIDSTRING(spawner->script_targetname))
		actor->script_targetname = spawner->script_targetname;
	if (!VALIDSTRING(actor->targetname)) actor->targetname = actor->script_targetname;
	if (jarCast[actor->s.number].turf > 0) actor->radius = jarCast[actor->s.number].turf;
	if (jarCast[actor->s.number].performer) {
		actor->client->playerTeam = NPCTEAM_PLAYER;
		actor->client->enemyTeam = NPCTEAM_ENEMY;
		actor->s.teamowner = NPCTEAM_PLAYER;
		actor->NPC->aiFlags |= NPCAI_MATCHPLAYERWEAPON;
	}
}

// Apply the same .npc weapon aliases during precache and live spawn
// in every mode. The campaign's unarmed story flag remains private.
int JAR_NPCDefinitionWeapon(gentity_t *actor, const char *name, int nativeWeapon) {
	if (!Q_stricmp(name, "WP_NONE") && JAR_CampaignActor(actor) && actor->NPC)
		jarCast[actor->s.number].unarmed = qtrue;
	if (nativeWeapon >= 0) return nativeWeapon;
	if (!Q_stricmp(name, "WP_BLASTER_RIFLE") || !Q_stricmp(name, "WP_BOT_LASER")) return WP_BLASTER;
	if (!Q_stricmp(name, "WP_ATST_MAIN")) return WP_BOWCASTER;
	if (!Q_stricmp(name, "WP_ATST_SIDE")) return WP_ROCKET_LAUNCHER;
	if (!Q_stricmp(name, "WP_JAWA")) return WP_BRYAR_PISTOL;
	if (!Q_stricmp(name, "WP_NOGHRI_STICK")) return WP_BLASTER;
	return nativeWeapon;
}

// Only this staff's projectile carries gas. Check the shooter's original
// entity lifetime before crediting an impact or a later damage pulse.
#define JAR_NOGHRI_SHOT "campaign_noghri_bolt"
qboolean JAR_NoghriProjectile(const gentity_t *shot) {
	return shot && shot->s.weapon == WP_BLASTER && shot->classname &&
		!strcmp(shot->classname, JAR_NOGHRI_SHOT);
}

qboolean JAR_NoghriSource(const gentity_t *shot) {
	int slot = shot->r.ownerNum;
	return slot >= MAX_CLIENTS && slot < ENTITYNUM_WORLD &&
		shot->parent == &g_entities[slot] && g_entities[slot].inuse &&
		g_entities[slot].client && g_entities[slot].client->NPC_class == CLASS_NOGHRI &&
		(unsigned)shot->genericValue9 == JAR_MP_EntityEpoch(slot);
}

qboolean JAR_NoghriImmune(const gentity_t *actor) {
	if (!actor->client) return qtrue;
	switch (actor->client->NPC_class) {
	case CLASS_NOGHRI: case CLASS_HAZARD_TROOPER: case CLASS_ATST: case CLASS_GONK:
	case CLASS_SAND_CREATURE: case CLASS_INTERROGATOR: case CLASS_MARK1: case CLASS_MARK2:
	case CLASS_GALAKMECH: case CLASS_MOUSE: case CLASS_PROBE: case CLASS_PROTOCOL:
	case CLASS_R2D2: case CLASS_R5D2: case CLASS_REMOTE: case CLASS_SEEKER: case CLASS_SENTRY:
	case CLASS_SWAMPTROOPER: case CLASS_TUSKEN: case CLASS_BOBAFETT: case CLASS_ROCKETTROOPER:
	case CLASS_SABER_DROID: case CLASS_ASSASSIN_DROID: case CLASS_VEHICLE:
		return qtrue;
	default:
		return qfalse;
	}
}

static void NoghriCloudThink(gentity_t *cloud) {
	const int age = level.time - cloud->s.time;
	if (age > 3000 || !JAR_NoghriSource(cloud)) {
		G_FreeEntity(cloud);
		return;
	}
	// Match SP's 100 ms decisions independently of the multiplayer tick rate.
	cloud->nextthink = cloud->s.time + (age / 100 + 1) * 100;
	AddSightEvent(cloud->parent, cloud->r.currentOrigin, 200, AEL_DANGER, 50);
	if (level.time > cloud->timestamp) {
		vec3_t up = {0, 0, 1};
		if (G_HasFreeEntitySlots(2))
			G_PlayEffectID(cloud->s.emplacedOwner, cloud->r.currentOrigin, up);
		cloud->timestamp = level.time + 250;
	}
	if (age <= 2500 && !Q_irand(0, 3 - Com_Clampi(0, 3, g_npcspskill.integer)))
		G_RadiusDamage(cloud->r.currentOrigin, cloud->parent, Q_irand(1, 4),
			cloud->splashRadius, cloud->parent, cloud, MOD_BLASTER);
}

void JAR_NoghriImpact(gentity_t *shot) {
	// The hit event already plays the first puff on clients. Reuse
	// the spent projectile for the cloud and its harmless visual tail.
	shot->freeAfterEvent = qfalse;
	shot->r.contents = 0;
	shot->s.time = level.time;
	shot->timestamp = level.time + 250;
	shot->think = NoghriCloudThink;
	shot->nextthink = level.time + 100;
}

// The SP staff does direct damage on impact. Its gas pulses separately.
qboolean JAR_NoghriFire(gentity_t *actor, vec3_t muzzle, const vec3_t direction) {
	gentity_t *shot;
	trace_t tr;
	vec3_t eye, aim, angles, point;
	float spread;
	if (!actor || !actor->NPC || !actor->client || actor->client->NPC_class != CLASS_NOGHRI) return qfalse;
	VectorCopy(actor->client->ps.origin, eye);
	eye[2] += actor->client->ps.viewheight;
	trap->Trace(&tr, eye, NULL, NULL, muzzle, actor->s.number, MASK_SHOT, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid) return qtrue;
	VectorCopy(tr.endpos, point);
	if (tr.fraction < 1) VectorMA(tr.endpos, 1, tr.plane.normal, point);
	vectoangles(direction, angles);
	spread = 1.0f + (6 - Com_Clampi(0, 6, actor->NPC->currentAim)) * 0.25f;
	if (!(actor->client->ps.fd.forcePowersActive & (1 << FP_SEE)) ||
		actor->client->ps.fd.forcePowerLevel[FP_SEE] < FORCE_LEVEL_2) {
		angles[PITCH] += Q_flrand(-spread, spread);
		angles[YAW] += Q_flrand(-spread, spread);
	}
	AngleVectors(angles, aim, NULL, NULL);
	shot = G_TryCreateMissile(point, aim, 1200, 10000, actor, qfalse);
	if (!shot) return qtrue;
	shot->classname = JAR_NOGHRI_SHOT;
	shot->genericValue9 = (int)JAR_MP_EntityEpoch(actor->s.number);
	shot->splashRadius = 100;
	shot->s.weapon = WP_BLASTER;
	shot->s.otherEntityNum2 = G_EffectIndex("noghri_stick/shot");
	shot->s.emplacedOwner = G_EffectIndex("noghri_stick/gas_cloud");
	shot->damage = g_npcspskill.integer < 1 ? 1 : g_npcspskill.integer == 1 ? 5 : 10;
	shot->dflags = DAMAGE_NO_KNOCKBACK;
	shot->methodOfDeath = MOD_BLASTER;
	shot->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
	if (G_HasFreeEntitySlots(2)) G_PlayEffectID(G_EffectIndex("noghri_stick/muzzle_flash"), point, aim);
	return qtrue;
}

static qboolean JAR_CastPart(const char *piece, qboolean skin) {
	const char *p;
	if (!VALIDSTRING(piece)) return qfalse;
	for (p = piece; *p; ++p)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
			*p == '_' || *p == '-' || (skin && *p == '|'))) return qfalse;
	return qtrue;
}

void JAR_CampaignActorModel(gentity_t *actor, char *model, char *skin, qboolean *md3Model) {
	gentity_t *leader;
	char info[MAX_INFO_STRING], selection[MAX_QPATH], gla[MAX_QPATH] = {0}, path[MAX_QPATH];
	const char *value;
	char *part;
	void *probe = NULL;
	if (!JAR_CampaignActor(actor) || !jarCast[actor->s.number].performer) return;
	// Player.npc points at a virtual "player" model. The stock humanoid is
	// a real preload and the fallback for a non-humanoid player skeleton.
	*md3Model = qfalse;
	Q_strncpyz(model, "jedi_hm", MAX_QPATH);
	Q_strncpyz(skin, "default", MAX_QPATH);
	leader = JAR_CastLeader();
	if (!leader) return;
	trap->GetConfigstring(CS_PLAYERS + leader->s.number, info, sizeof(info));
	value = Info_ValueForKey(info, "model");
	if (!VALIDSTRING(value) || strlen(value) >= sizeof(selection)) return;
	Q_strncpyz(selection, value, sizeof(selection));
	part = strchr(selection, '/');
	if (part) *part++ = 0;
	if (!part || !part[0]) part = "default";
	if (!JAR_CastPart(selection, qfalse) || !JAR_CastPart(part, qtrue) ||
		strlen(selection) + strlen(part) + sizeof("models/players//model.glm*") > MAX_QPATH ||
		strlen(selection) + strlen(part) + sizeof("models/players//model_.skin") > MAX_QPATH) return;
	Com_sprintf(path, sizeof(path), "models/players/%s/model.glm", selection);
	if (trap->G2API_InitGhoul2Model(&probe, path, 0, 0, 0, 0, 0) >= 0 && probe)
		trap->G2API_GetGLAName(probe, 0, gla);
	if (probe) trap->G2API_CleanGhoul2Models(&probe);
	if (!strstr(gla, "players/_humanoid/")) return;
	Q_strncpyz(model, selection, MAX_QPATH);
	Q_strncpyz(skin, part, MAX_QPATH);
}

void JAR_CampaignActorSabers(gentity_t *actor, int *primary, int *secondary) {
	gentity_t *leader;
	jarCampaignCharacter_t profile = {0};
	qboolean saved;
	int i;
	if (!JAR_CampaignActor(actor) || !jarCast[actor->s.number].performer || !(leader = JAR_CastLeader())) return;
	saved = JAR_LoadoutExport(leader->s.number, &profile);
	if (saved) actor->s.boltToPlayer = 0;
	for (i = 0; i < MAX_SABERS; ++i) {
		const saberInfo_t *source = &leader->client->saber[i];
		saberInfo_t *saber = &actor->client->saber[i];
		int b;
		if (!source->model[0] || !JAR_CastPart(source->name, qfalse) || strlen(source->name) + 2 > MAX_QPATH ||
			!WP_SaberParseParms(source->name, saber)) continue;
		// An actor can outlive the connection that spawned it. Snapshot
		// the palette index in the native NPC field and attach any RGB
		// override to this hilt's model key.
		const char *rgb = saved && profile.blade[i][0] == '#' ? profile.blade[i] : NULL;
		int model = rgb && strlen(source->name) + strlen(rgb) + 3 <= MAX_QPATH
			? G_ModelIndex(va("@%s|%s", source->name, rgb)) : G_ModelIndex(va("@%s", source->name));
		if (i == 0) *primary = model;
		else *secondary = model;
		if (saved) actor->s.boltToPlayer |= (profile.saberColor[i] + 1) << (3 * i);
		for (b = 0; b < saber->numBlades && b < source->numBlades && b < MAX_BLADES; ++b)
			saber->blade[b].color = saved ? (saber_colors_t)profile.saberColor[i] : source->blade[b].color;
	}
	actor->client->ps.fd.saberAnimLevel = leader->client->ps.fd.saberAnimLevel;
	actor->client->ps.saberHolstered = leader->client->ps.saberHolstered;
}

static qboolean JAR_CastWeapon(gentity_t *actor) {
	gentity_t *leader;
	playerState_t *ps;
	int weapon;
	if (!JAR_CampaignActor(actor)) return qfalse;
	if (!jarCast[actor->s.number].performer) return jarCast[actor->s.number].unarmed;
	leader = JAR_CastLeader();
	ps = &actor->client->ps;
	weapon = leader ? leader->client->ps.weapon : WP_SABER;
	if (weapon < WP_NONE || weapon >= WP_NUM_WEAPONS || weapon == WP_EMPLACED_GUN || weapon == WP_TURRET)
		weapon = WP_SABER;
	ps->weapon = weapon;
	ps->stats[STAT_WEAPONS] = 1 << weapon;
	if (weapon != WP_NONE) {
		int ammo = weaponData[weapon].ammoIndex;
		RegisterItem(BG_FindItemForWeapon((weapon_t)weapon));
		ps->ammo[ammo] = leader ? leader->client->ps.ammo[ammo] : 100;
	}
	if (leader) memcpy(ps->customRGBA, leader->client->ps.customRGBA, sizeof(ps->customRGBA));
	return qtrue;
}

static void JAR_CastReady(gentity_t *actor) {
	jarCastMember_t *member;
	if (!JAR_CampaignActor(actor)) return;
	member = &jarCast[actor->s.number];
	member->ready = qtrue;
	VectorCopy(actor->client->ps.origin, member->home);
	if (member->cameraGroup) JAR_SceneGroup(actor, member->cameraGroup);
	if (member->performer && !(actor->spawnflags & SFB_CINEMATIC) && actor->NPC->behaviorState == BS_DEFAULT)
		actor->NPC->behaviorState = BS_WAIT;
}

qboolean JAR_CampaignActorInTurf(const gentity_t *actor, const vec3_t point) {
	const jarCastMember_t *member;
	float x, y;
	if (!JAR_CampaignActor(actor)) return qtrue;
	member = &jarCast[actor->s.number];
	if (member->turf <= 0) return qtrue;
	x = point[0] - member->home[0];
	y = point[1] - member->home[1];
	return x*x + y*y <= member->turf * member->turf;
}

static void JAR_CastImmediateAttack(gentity_t *actor) {
	float best = 1024.0f * 1024.0f;
	gentity_t *chosen = NULL;
	int i;
	vec3_t start;
	if (actor->enemy || actor->NPC->behaviorState != BS_DEFAULT ||
		actor->client->NPC_class == CLASS_SAND_CREATURE ||
		actor->client->playerTeam != NPCTEAM_ENEMY || !(actor->NPC->scriptFlags & SCF_LOOK_FOR_ENEMIES) ||
		(actor->NPC->scriptFlags & (SCF_FORCED_MARCH | SCF_DONT_FIRE | SCF_LOCKED_ENEMY)) ||
		(actor->r.svFlags & SVF_ICARUS_FREEZE) || JAR_SceneActive() ||
		trap->ICARUS_IsRunning(actor->s.number)) return;
	VectorCopy(actor->r.currentOrigin, start);
	start[2] += actor->client->ps.viewheight;
	for (i = 0; i < level.maxclients; ++i) {
		gentity_t *player = &g_entities[i];
		vec3_t end;
		float distance;
		trace_t trace;
		if (!player->inuse || !player->client || player->client->pers.connected != CON_CONNECTED ||
			player->client->sess.sessionTeam == TEAM_SPECTATOR || player->health <= 0 ||
			(player->flags & (FL_NOTARGET | FL_DONT_SHOOT)) || (player->s.eFlags & EF_NODRAW)) continue;
		VectorCopy(player->client->ps.origin, end);
		end[2] += player->client->ps.viewheight;
		distance = DistanceSquared(start, end);
		if (distance > best) continue;
		trap->Trace(&trace, start, NULL, NULL, end, actor->s.number, MASK_SHOT, qfalse, 0, 0);
		if (trace.startsolid || (trace.fraction < 1 && trace.entityNum != i)) continue;
		chosen = player;
		best = distance;
	}
	if (chosen) {
		G_SetEnemy(actor, chosen);
		if (actor->enemy != chosen) return;
		actor->NPC->stats.aggression = 20;
		jarCast[actor->s.number].noDelay = qfalse;
	}
}

qboolean JAR_CampaignActorThink(gentity_t *actor) {
	if (!JAR_CampaignActor(actor) || !actor->NPC || !actor->client || !jarCast[actor->s.number].ready ||
		actor->health <= 0) return qfalse;
	if (actor->r.mIsRoffing) {
		// Scripted flight owns the transform. Keep its waiting task alive.
		trap->ICARUS_MaintainTaskManager(actor->s.number);
		return qtrue;
	}
	if (jarCast[actor->s.number].noDelay) JAR_CastImmediateAttack(actor);
	return qfalse;
}
