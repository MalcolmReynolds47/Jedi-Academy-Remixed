// SPDX-License-Identifier: GPL-2.0-only
// Server-side eligibility shared by patrol perception and squad membership.
#pragma once

#include "g_jar_campaign_actors.h"
#include "g_jar_scenes.h"
#include "jar_mp_npc_loadout.h"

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
