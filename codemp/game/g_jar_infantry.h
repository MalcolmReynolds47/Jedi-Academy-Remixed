// SPDX-License-Identifier: GPL-2.0-only
// Server-side rules for infantry perception, squads and blaster fire.
#pragma once

#include "g_jar_campaign_actors.h"
#include "g_jar_scenes.h"
#include "jar_mp_npc_loadout.h"

typedef struct {
	int speed, damage;
	float spread;
} jarTrooperBolt_t;

static inline qboolean NPC_CampaignGunner(const gentity_t *actor)
{
	return JAR_CampaignActor(actor) && JAR_MP_AutonomousNPC(actor) &&
		actor->client->playerTeam == NPCTEAM_ENEMY && !actor->client->ps.m_iVehicleNum &&
		actor->NPC->controlledTime <= level.time && actor->NPC->behaviorState != BS_CINEMATIC &&
		!JAR_SceneActive() && !(actor->NPC->scriptFlags & (SCF_FIRE_WEAPON | SCF_FIRE_WEAPON_NO_ANIM));
}

static inline qboolean NPC_HazardPrimary(const gentity_t *actor)
{
	return NPC_CampaignGunner(actor) && actor->client->NPC_class == CLASS_HAZARD_TROOPER &&
		actor->client->ps.weapon == WP_CONCUSSION && !(actor->NPC->scriptFlags & SCF_ALT_FIRE);
}

// Older saves have zero burst spacing for this weapon. Apply the SP
// interval to each new shot without changing a pending cooldown.
static inline int NPC_HazardInterval(const gentity_t *actor, int skill)
{
	if (!NPC_HazardPrimary(actor)) return 0;
	return skill < 1 ? 2300 : skill == 1 ? 1800 : 1200;
}

// SP scales the direct hit and aim of the hazard trooper's primary
// projectile. Keep MP's existing velocity, knockback and splash.
static inline qboolean NPC_HazardBallistics(const gentity_t *actor, int skill, int *damage, float *spread)
{
	if (!NPC_HazardPrimary(actor) || actor->s.weapon != WP_CONCUSSION) return qfalse;
	const int aim = Com_Clampi(-30, 6, actor->NPC->currentAim);
	*damage = skill < 1 ? 15 : skill == 1 ? 30 : 50;
	*spread = 0.7f + (6 - aim) * 0.25f;
	return qtrue;
}

// The direct hit is skill-scaled in SP. The explosion has its own
// damage and radius, even when a trooper and a player fire together.
static inline int NPC_RocketTrooperDamage(const gentity_t *actor, qboolean alternate, int skill, int standard)
{
	if (alternate || !NPC_CampaignGunner(actor) || actor->client->NPC_class != CLASS_ROCKETTROOPER ||
		actor->s.weapon != WP_ROCKET_LAUNCHER || actor->client->ps.weapon != WP_ROCKET_LAUNCHER ||
		(actor->NPC->scriptFlags & SCF_ALT_FIRE))
		return standard;
	return skill < 1 ? 20 : skill == 1 ? 40 : 60;
}

typedef struct {
	int shots, speed, damage, minBounces, maxBounces;
	qboolean accurateFirst;
} jarFlechetteVolley_t;

// SP's stormtrooper volley spreads every pellet, travels at half speed
// and truncates 75 percent of the 15-point base damage to an integer.
static inline jarFlechetteVolley_t NPC_FlechetteVolley(const gentity_t *actor, qboolean alternate,
	jarFlechetteVolley_t standard)
{
	if (alternate || !NPC_CampaignGunner(actor) || actor->client->NPC_class != CLASS_STORMTROOPER ||
		actor->s.weapon != WP_FLECHETTE || actor->client->ps.weapon != WP_FLECHETTE ||
		(actor->NPC->scriptFlags & SCF_ALT_FIRE))
		return standard;
	const jarFlechetteVolley_t trooper = { 6, 1750, 11, 1, 2, qfalse };
	return trooper;
}

// A trooper's primary E-11 bolt in SP gives the player time to react.
// Leave directed fire, other weapon users and controlled actors alone.
static inline qboolean NPC_TrooperBolt(const gentity_t *actor, qboolean alternate, int skill, jarTrooperBolt_t *bolt)
{
	if (alternate || !NPC_CampaignGunner(actor) || actor->s.weapon != WP_BLASTER ||
		(actor->client->NPC_class != CLASS_STORMTROOPER && actor->client->NPC_class != CLASS_SWAMPTROOPER))
		return qfalse;

	const playerState_t *ps = &actor->client->ps;
	const int aim = Com_Clampi(-30, 6, actor->NPC->currentAim);
	bolt->speed = skill < 2 ? 1150 : 1610;
	bolt->damage = skill < 1 ? 6 : skill == 1 ? 12 : 16;
	bolt->spread = (ps->fd.forcePowersActive & (1 << FP_SEE)) && ps->fd.forcePowerLevel[FP_SEE] >= FORCE_LEVEL_2
		? 0.0f : 0.5f + (6 - aim) * 0.25f;
	return qtrue;
}

static inline qboolean NPC_InfantryPatrol(gentity_t *npc)
{
	const gNPC_t *info = npc->NPC;
	const playerState_t *ps = &npc->client->ps;
	return JAR_MP_AutonomousNPC(npc) && npc->localAnimIndex <= 1 &&
		JAR_MP_NPCWeaponIndex(ps->weapon) >= 0 && (info->scriptFlags & SCF_LOOK_FOR_ENEMIES) &&
		!(info->scriptFlags & (SCF_IGNORE_ALERTS | SCF_DONT_FIRE | SCF_FORCED_MARCH | SCF_FIRE_WEAPON |
			SCF_LOCKED_ENEMY)) && !(ps->eFlags2 & EF2_HELD_BY_MONSTER) &&
		info->charmedTime <= level.time && info->confusionTime <= level.time &&
		info->surrenderTime <= level.time && info->controlledTime <= level.time &&
		!ps->m_iVehicleNum && ps->pm_type == PM_NORMAL && !trap->ICARUS_IsRunning(npc->s.number) &&
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_MOVE_NAV) &&
		!trap->ICARUS_TaskIDPending((sharedEntity_t *)npc, TID_ANGLE_FACE);
}

static inline qboolean NPC_InfantryPlayer(const gentity_t *npc, const gentity_t *player)
{
	return NPC_PlayerInPlay(player) && !(player->r.svFlags & SVF_BOT) &&
		player->client->ps.pm_type == PM_NORMAL && !(player->s.eFlags & EF_NODRAW) &&
		!(player->flags & FL_DONT_SHOOT) && NPC_ValidEnemyFor(npc, player);
}

static inline qboolean NPC_InfantryLostPlayer(const gentity_t *player)
{
	if (!player || player->s.number < 0 || player->s.number >= level.maxclients ||
		player != &g_entities[player->s.number] || player->NPC || !player->client ||
		(player->r.svFlags & SVF_BOT))
		return qfalse;
	if (!player->inuse)
		return player->client->pers.connected == CON_DISCONNECTED;
	return level.numPlayingClients >= 2 && player->client->pers.connected == CON_CONNECTED &&
		player->client->sess.sessionTeam != TEAM_SPECTATOR && player->health <= 0 &&
		player->client->ps.pm_type == PM_DEAD;
}

// A squad has one shared last sighting and clear-shot clock. After a
// change of player, apply the normal same-enemy membership rule immediately
// so the next report cannot give the old squad a different player's position.
static inline qboolean NPC_InfantryChangedPlayer(gentity_t *npc, const AIGroupInfo_t *group)
{
	if (group->enemy == npc->enemy || !JAR_CampaignActor(npc) ||
		npc->client->playerTeam != NPCTEAM_ENEMY ||
		npc->NPC->behaviorState != BS_DEFAULT || npc->NPC->tempBehavior ||
		(npc->NPC->scriptFlags & SCF_NO_GROUPS) || (npc->r.svFlags & SVF_ICARUS_FREEZE) ||
		npc->r.mIsRoffing || npc->next_roff_time > level.time || JAR_SceneActive() ||
		!NPC_InfantryPlayer(npc, npc->enemy) || !NPC_InfantryPatrol(npc))
		return qfalse;

	if (group->enemy)
		return NPC_InfantryLostPlayer(group->enemy) ||
			(level.numPlayingClients >= 2 && NPC_InfantryPlayer(npc, group->enemy));

	// player_die clears the killing squad's enemy pointer. Only leave
	// a previously engaged group when a human party member is down.
	if (level.numPlayingClients >= 2 && group->lastSeenEnemyTime > 0 && group->lastClearShotTime > 0)
	{
		for (int i = 0; i < level.maxclients; ++i)
			if (g_entities[i].inuse && NPC_InfantryLostPlayer(&g_entities[i]))
				return qtrue;
	}
	return qfalse;
}
