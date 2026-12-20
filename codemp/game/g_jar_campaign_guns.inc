// Authored weapon emplacements are outside the portable object registry.
#include "g_jar_campaign_actors.h"

static void (*jarEWebNativeDeath)(gentity_t *, gentity_t *, gentity_t *, int, int);

static void JAR_EWebDie(gentity_t *gun, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	if (!jarEWebNativeDeath || gun->genericValue4) return;
	jarEWebNativeDeath(gun, inflictor, attacker, damage, mod);
	if (VALIDSTRING(gun->target)) G_UseTargets(gun, attacker ? attacker : gun);
}

static void JAR_EWebUse(gentity_t *gun, gentity_t *other, gentity_t *activator) {
	if (!JAR_CampaignEmplacedSeat(gun, activator)) return;
	if (JAR_MP_NativeEmplacedUse(gun, activator) &&
		(!(gun->spawnflags & 8) || activator->s.number < level.maxclients))
		G_ActivateBehavior(gun, BSET_USE);
}

extern qboolean NPC_ValidEnemyFor(const gentity_t *self, const gentity_t *ent);

static qboolean JAR_EWebVisibleEnemy(gentity_t *user, gentity_t *enemy) {
	return JAR_CampaignPlayer(enemy) && enemy->takedamage && !(enemy->s.eFlags & EF_NODRAW) &&
		NPC_ValidEnemyFor(user, enemy) && G_ClearLOS4(user, enemy);
}

// The runner sets the enemy to "player". Keep that choice while it
// is visible. A teammate can approach the gun from a different route.
qboolean JAR_CampaignEWebTarget(gentity_t *user) {
	gentity_t *chosen = NULL;
	float best;
	int i;
	if (!user->NPC || JAR_SceneActive() || user->NPC->confusionTime > level.time ||
		(user->NPC->scriptFlags & SCF_DONT_FIRE)) return qfalse;
	if (JAR_EWebVisibleEnemy(user, user->enemy)) return qtrue;
	if (user->NPC->scriptFlags & SCF_LOCKED_ENEMY) return qfalse;
	best = user->NPC->stats.visrange * user->NPC->stats.visrange;
	for (i = 0; i < level.maxclients; ++i) {
		gentity_t *candidate = &g_entities[i];
		float distance = DistanceSquared(user->r.currentOrigin, candidate->r.currentOrigin);
		if (distance < best && JAR_EWebVisibleEnemy(user, candidate)) {
			chosen = candidate;
			best = distance;
		}
	}
	if (chosen) G_SetEnemy(user, chosen);
	return qfalse; // Let the native emplaced AI face a new target first.
}

// The retail hoth2/eweb runner assigns a named actor to a named gun.
// Never allow a nearby ambient NPC to claim a player or Sandbox seat.
static qboolean JAR_EWebAssignment(gentity_t *gun, const char *actor) {
	gentity_t *runner = NULL;
	if (!VALIDSTRING(gun->targetname)) return qfalse;
	while ((runner = G_Find(runner, FOFS(classname), "target_scriptrunner")) != NULL) {
		if (runner->parms && VALIDSTRING(runner->behaviorSet[BSET_USE]) &&
			!Q_stricmp(runner->behaviorSet[BSET_USE], "hoth2/eweb") &&
			runner->parms->parm[0][0] && (!actor || !Q_stricmp(runner->parms->parm[0], actor)) &&
			!Q_stricmp(runner->parms->parm[1], gun->targetname)) return qtrue;
	}
	return qfalse;
}

static qboolean JAR_EWebScriptedOperator(gentity_t *gun, gentity_t *user) {
	if (!JAR_CampaignActor(user) || !user->NPC || !user->client || user->health <= 0 ||
		!VALIDSTRING(user->targetname)) return qfalse;
	if (gun->activator) return gun->activator == user;
	return JAR_EWebAssignment(gun, user->targetname);
}

// A runner may be declared after its gun. Mark only the emplacements
// it assigns to fight the player so their own soldiers do not attack
// them while waiting for the encounter to start.
static void JAR_BindEWebTeams(void) {
	gentity_t *gun = NULL;
	while ((gun = G_Find(gun, FOFS(classname), "emplaced_eweb")) != NULL) {
		if (gun->use == JAR_EWebUse && !gun->alliedTeam && JAR_EWebAssignment(gun, NULL))
			gun->alliedTeam = NPCTEAM_ENEMY;
	}
}

qboolean JAR_CampaignEmplacedSeat(gentity_t *gun, gentity_t *user) {
	return gun && gun->use == JAR_EWebUse && gun->inuse && gun->r.linked &&
		gun->health > 0 && !gun->genericValue4 && !(gun->flags & FL_INACTIVE) &&
		JAR_CampaignActive() && (JAR_CampaignPlayer(user) || JAR_EWebScriptedOperator(gun, user)) &&
		!user->client->ps.m_iVehicleNum &&
		!JAR_MP_ActorControlled(user);
}

static void JAR_SpawnEWeb(gentity_t *gun) {
	int health = gun->health, ammo = gun->count;
	JAR_CampaignModel(gun, "models/map_objects/hoth/eweb_model.glm");
	VectorSet(gun->r.mins, -12, -12, -24);
	VectorSet(gun->r.maxs, 12, 12, 24);
	VectorCopy(gun->s.angles, gun->pos1);
	if (!JAR_MP_NativeEWebInit(gun)) {
		if (gun->ghoul2) trap->G2API_CleanGhoul2Models(&gun->ghoul2);
		trap->Print("Campaign E-Web %d: native rig unavailable, using stock emplacement\n", gun->s.number);
		SP_emplaced_gun(gun);
		return;
	}
	jarEWebNativeDeath = gun->die;
	gun->die = JAR_EWebDie;
	gun->use = JAR_EWebUse;
	if (gun->spawnflags & 1) gun->flags |= FL_INACTIVE;
	if (gun->spawnflags & 4) gun->flags |= FL_GODMODE;
	gun->health = gun->maxHealth = health > 0 ? health : 250;
	gun->s.otherEntityNum2 = gun->count = ammo > 0 ? ammo : 999;
	G_ScaleNetHealth(gun);
	trap->LinkEntity((sharedEntity_t *)gun);
}

static qboolean JAR_DeviceShot(gentity_t *gun, gentity_t *owner, vec3_t muzzle, vec3_t dir, float size) {
	gentity_t *shot = G_TryCreateMissile(muzzle, dir, gun->speed, 10000, owner, qfalse);
	if (!shot) return qfalse;
	shot->classname = "campaign_turret_bolt";
	shot->s.weapon = WP_TURRET;
	shot->damage = gun->damage;
	shot->dflags = DAMAGE_DEATH_KNOCKBACK;
	if (size > 1) shot->dflags |= DAMAGE_HEAVY_WEAP_CLASS;
	shot->methodOfDeath = MOD_TURBLAST;
	shot->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
	shot->passThroughNum = gun->s.number + 1;
	shot->bounceCount = 0;
	VectorSet(shot->r.mins, -size, -size, -size);
	VectorSet(shot->r.maxs, size, size, size);
	return qtrue;
}

static void JAR_SentryUse(gentity_t *gun, gentity_t *other, gentity_t *activator) {
	gun->s.fireflag = 0;
	gun->s.bolt2 = ENTITYNUM_NONE;
	gun->nextthink = gun->nextthink ? 0 : level.time + 250;
}

static void JAR_SentryDie(gentity_t *gun, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	unsigned epoch = JAR_MP_EntityEpoch(gun->s.number);
	gun->takedamage = qfalse;
	gun->use = NULL;
	gun->nextthink = 0;
	G_PlayEffectID(G_EffectIndex("turret/explode"), gun->r.currentOrigin, vec3_origin);
	if (VALIDSTRING(gun->target)) G_UseTargets(gun, attacker ? attacker : gun);
	if (gun->inuse && epoch == JAR_MP_EntityEpoch(gun->s.number)) G_FreeEntity(gun);
}

static void JAR_SentryThink(gentity_t *gun) {
	int n;
	gentity_t *chosen = NULL;
	float best = gun->radius * gun->radius;
	vec3_t muzzle, point, aim, direction;
	gun->nextthink = level.time + 100;
	gun->s.fireflag = 0;
	if ((gun->flags & FL_INACTIVE) || gun->count == 0) {
		gun->s.bolt2 = ENTITYNUM_NONE;
		if (!gun->count) gun->nextthink = 0;
		return;
	}
	VectorCopy(gun->r.currentOrigin, muzzle);
	muzzle[2] += 16;
	for (n = 0; n < level.num_entities; ++n) {
		gentity_t *enemy = &g_entities[n];
		trace_t tr;
		float d;
		if (!enemy->inuse || !enemy->client || enemy->health <= 0 || !enemy->takedamage ||
			(enemy->flags & FL_NOTARGET) || (enemy->s.eFlags & EF_NODRAW)) continue;
		if (n < level.maxclients) {
			if (gun->alliedTeam == NPCTEAM_PLAYER || !JAR_CampaignPlayer(enemy)) continue;
		} else if (!enemy->NPC || enemy->client->playerTeam !=
			(gun->alliedTeam == NPCTEAM_ENEMY ? NPCTEAM_PLAYER : NPCTEAM_ENEMY)) continue;
		VectorCopy(enemy->r.currentOrigin, point);
		point[2] += enemy->client->ps.viewheight * 0.6f;
		d = DistanceSquared(muzzle, point);
		if (d >= best) continue;
		trap->Trace(&tr, muzzle, NULL, NULL, point, gun->s.number, MASK_SHOT, qfalse, 0, 0);
		if (tr.startsolid || (tr.fraction < 1 && tr.entityNum != n)) continue;
		best = d;
		chosen = enemy;
		VectorCopy(point, aim);
	}
	if (!chosen) {
		gun->s.bolt2 = ENTITYNUM_NONE;
		return;
	}
	if (gun->s.bolt2 != chosen->s.number) {
		gun->s.bolt2 = chosen->s.number;
		gun->attackDebounceTime = level.time + 250;
		if (VALIDSTRING(gun->target2)) G_UseTargets2(gun, chosen, gun->target2);
		return;
	}
	if (gun->attackDebounceTime > level.time) return;
	VectorSubtract(aim, muzzle, direction);
	if (!VectorNormalize(direction) || !JAR_DeviceShot(gun, gun, muzzle, direction, 1)) return;
	gun->s.fireflag = 1;
	gun->attackDebounceTime = level.time + 150;
	G_Sound(gun, CHAN_WEAPON, gun->noise_index);
	if (gun->count > 0 && --gun->count == 0) {
		gun->s.fireflag = 2;
		gun->think = G_FreeEntity;
		gun->nextthink = level.time + 1500;
		gun->use = NULL;
	}
}

static void JAR_SpawnSentry(gentity_t *gun) {
	JAR_CampaignModel(gun, "models/items/psgun.glm");
	gun->s.modelGhoul2 = 1;
	gun->s.g2radius = 30;
	gun->s.bolt1 = 1;
	gun->s.bolt2 = ENTITYNUM_NONE;
	gun->s.shouldtarget = qtrue;
	gun->alliedTeam = VALIDSTRING(gun->team) && !Q_stricmp(gun->team,"player") ? NPCTEAM_PLAYER : NPCTEAM_ENEMY;
	gun->team = NULL; // This is an NPC allegiance, not a mover team.
	gun->r.contents = CONTENTS_SHOTCLIP | CONTENTS_CORPSE;
	VectorSet(gun->r.mins, -8, -8, 0);
	VectorSet(gun->r.maxs, 8, 8, 18);
	gun->health = gun->maxHealth = gun->health > 0 ? gun->health : 50;
	gun->takedamage = qtrue;
	if (!gun->radius) gun->radius = 512;
	if (!gun->count) gun->count = 150;
	if (!gun->speed) gun->speed = 1600;
	if (!gun->damage) gun->damage = 2;
	gun->noise_index = G_SoundIndex("sound/weapons/blaster/fire");
	gun->die = JAR_SentryDie;
	gun->use = JAR_SentryUse;
	gun->think = JAR_SentryThink;
	if (!(gun->spawnflags & 1)) gun->nextthink = level.time + 1000;
	RegisterItem(BG_FindItemForWeapon(WP_TURRET));
	trap->LinkEntity((sharedEntity_t *)gun);
}

static int JAR_IonWait(gentity_t *gun, int base) {
	return level.time + Com_Clampi(50, 60000, base + Q_irand(-(int)gun->random, (int)gun->random));
}

static void JAR_IonUse(gentity_t *gun, gentity_t *other, gentity_t *activator) {
	gun->nextthink = gun->nextthink ? 0 : JAR_IonWait(gun, (int)gun->wait);
}

static void JAR_IonThink(gentity_t *gun) {
	mdxaBone_t matrix;
	vec3_t point, forward;
	if ((gun->spawnflags & 2) && !gun->count) {
		gun->nextthink = JAR_IonWait(gun, gun->delay);
		gun->count = Q_irand(0, 5);
		return;
	}
	if (gun->count > 0) --gun->count;
	gun->nextthink = JAR_IonWait(gun, (int)gun->wait);
	if (gun->flags & FL_INACTIVE) return;
	if (gun->ghoul2 && gun->genericValue1 >= 0 && trap->G2API_GetBoltMatrix(gun->ghoul2, 0,
		gun->genericValue1, &matrix, gun->s.angles, gun->r.currentOrigin, level.time, NULL, gun->modelScale)) {
		BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, point);
		BG_GiveMeVectorFromMatrix(&matrix, POSITIVE_Y, forward);
	} else {
		AngleVectors(gun->s.angles, forward, NULL, NULL);
		VectorMA(gun->r.currentOrigin, 150, forward, point);
		point[2] += 200;
	}
	G_PlayEffectID(gun->noise_index, point, forward);
	if (VALIDSTRING(gun->target2)) G_UseTargets2(gun, gun, gun->target2);
}

static void JAR_IonDie(gentity_t *gun, gentity_t *inflictor, gentity_t *attacker, int damage, int mod) {
	gun->takedamage = qfalse;
	gun->use = NULL;
	gun->nextthink = 0;
	gun->s.modelGhoul2 = 0;
	gun->s.modelindex = G_ModelIndex("models/map_objects/imp_mine/ion_cannon_damage.md3");
	gun->s.iModelScale = 100;
	if (gun->ghoul2) trap->G2API_CleanGhoul2Models(&gun->ghoul2);
	G_PlayEffectID(G_EffectIndex("env/ion_cannon_explosion"), gun->r.currentOrigin, vec3_origin);
	if (VALIDSTRING(gun->target)) G_UseTargets(gun, attacker ? attacker : gun);
}

static void JAR_SpawnIon(gentity_t *gun) {
	const char *model = "models/map_objects/imp_mine/ion_cannon.glm";
	JAR_CampaignModel(gun, model);
	VectorSet(gun->modelScale, 2, 2, 2);
	gun->s.modelGhoul2 = 1;
	gun->s.g2radius = 400;
	gun->s.iModelScale = 200;
	gun->genericValue1 = -1;
	if (trap->G2API_InitGhoul2Model(&gun->ghoul2, model, 0, 0, 0, 0, 0) >= 0 && gun->ghoul2)
		gun->genericValue1 = trap->G2API_AddBolt(gun->ghoul2, 0, "*flash02");
	gun->r.contents = CONTENTS_BODY;
	VectorSet(gun->r.mins, -141, -148, 0);
	VectorSet(gun->r.maxs, 142, 135, 245);
	gun->health = gun->maxHealth = gun->health > 0 ? gun->health : 2000;
	gun->takedamage = (gun->spawnflags & 4) ? qfalse : qtrue;
	gun->die = JAR_IonDie;
	gun->noise_index = G_EffectIndex("env/ion_cannon");
	gun->use = JAR_IonUse;
	gun->think = JAR_IonThink;
	gun->wait = gun->wait ? fmaxf(gun->wait, 500) : 1500;
	gun->delay = gun->delay ? Com_Clampi(1000, 60000, gun->delay) : 6000;
	gun->random = gun->random > 0 ? gun->random : 400;
	if (gun->spawnflags & 2) gun->count = Q_irand(0, 5);
	if (!(gun->spawnflags & 1)) JAR_IonUse(gun, NULL, NULL);
	trap->LinkEntity((sharedEntity_t *)gun);
}
