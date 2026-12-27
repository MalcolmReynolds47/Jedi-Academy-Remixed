// Native NPC hostility must also be queryable outside an NPC AI think.
#include "jar_mp_player_faction.h"
#include "g_jar_campaign.h"
extern void G_ForceSaberOn(gentity_t *ent);
extern void AI_DeleteSelfFromGroup(gentity_t *self);
extern void NPC_Begin(gentity_t *ent);

qboolean NPC_ValidEnemyFor(const gentity_t *self, const gentity_t *ent)
{
	if (!self || !self->client || !ent || ent == self || !ent->inuse || ent->health <= 0 ||
	    (ent->flags & FL_NOTARGET)) return qfalse;
	const int faction = self->client->playerTeam, target = self->client->enemyTeam;
	if (!ent->client) return ent->s.eType != ET_NPC && ent->alliedTeam != faction;

	const team_t side = ent->client->sess.sessionTeam;
	if (side == TEAM_SPECTATOR || ent->client->tempSpectate >= level.time) return qfalse;
	int other = ent->client->playerTeam;
	if (!ent->NPC) {
		other = JAR_MP_PlayerFaction(level.gametype, side);
		// A scripted Jedi can turn on the party without changing faction.
		// G_SetEnemy marks this by directing its own team at the player.
		if (other == NPCTEAM_PLAYER && faction == other && target == other &&
		    ent->s.number >= 0 && ent->s.number < level.maxclients &&
		    ent->client->pers.connected == CON_CONNECTED && JAR_CampaignActor(self))
			return qtrue;
	}
	if (other == faction) return qfalse;
	if (other == target || (target == NPCTEAM_FREE && ent->client->NPC_class != self->client->NPC_class))
		return qtrue;
	if (JAR_MP_NPCTargetTeamAssigned(self)) return qfalse;
	// Native NPCs can also defend allies from rampaging creatures.
	if (!ent->enemy) return qfalse;
	if (ent->client->NPC_class == CLASS_WAMPA || ent->client->NPC_class == CLASS_RANCOR) return qtrue;
	return other == NPCTEAM_FREE && ent->client->enemyTeam == NPCTEAM_FREE && ent->enemy->client &&
	       (ent->enemy->client->playerTeam == faction ||
	        (faction == NPCTEAM_PLAYER && ent->enemy->client->playerTeam != NPCTEAM_ENEMY));
}

qboolean NPC_KeepsScriptEnemy(const gentity_t *self)
{
	const gentity_t *enemy = self->enemy;
	return self->NPC && (self->NPC->scriptFlags & SCF_LOCKED_ENEMY) && enemy &&
	       enemy->inuse && enemy->health > 0 && !(enemy->flags & FL_NOTARGET);
}

// Korriban can order a friendly Jedi to turn on the party mid-fight.
// G_SetEnemy marks the party as hostile only on first acquisition. Let it
// handle locks, confusion and charm before acting on an accepted switch.
void NPC_SetScriptEnemy(gentity_t *self, gentity_t *enemy)
{
	const qboolean switching = self->enemy && self->enemy != enemy;
	G_SetEnemy(self, enemy);
	if (!switching || self->enemy != enemy || !NPC_PlayerInPlay(enemy) ||
	    !JAR_CampaignActor(self) || !JAR_MP_AutonomousNPC(self) || self->health <= 0 ||
	    self->client->NPC_class != CLASS_JEDI || self->client->ps.weapon != WP_SABER ||
	    self->client->playerTeam != NPCTEAM_PLAYER || self->client->enemyTeam != NPCTEAM_ENEMY ||
	    JAR_MP_NPCTargetTeamAssigned(self) || Q_stricmp(JAR_CampaignMapName(), "kor1"))
		return;

	self->client->enemyTeam = NPCTEAM_PLAYER;
	G_ForceSaberOn(self);
}

static qboolean NPC_TeamControlLocked(const gentity_t *actor)
{
	const gNPC_t *info = actor->NPC;
	const playerState_t *ps = &actor->client->ps;
	return (info->scriptFlags & (SCF_LOCKED_ENEMY | SCF_FORCED_MARCH | SCF_FIRE_WEAPON)) ||
	       info->charmedTime > level.time || info->controlledTime > level.time ||
	       actor->next_roff_time > level.time || ps->m_iVehicleNum || ps->emplacedIndex ||
	       (ps->eFlags2 & EF2_HELD_BY_MONSTER) || ps->fd.forceGripBeingGripped > level.time;
}

qboolean JAR_MP_NPCTeamsEditable(gentity_t *actor)
{
	return actor && actor->inuse && actor->s.eType == ET_NPC && actor->NPC && actor->client &&
	       actor->s.number >= MAX_CLIENTS && actor->s.number < ENTITYNUM_WORLD &&
	       actor == &g_entities[actor->s.number] && actor->client->ps.clientNum == actor->s.number &&
	       actor->health > 0 && !(actor->s.eFlags & EF_DEAD) && !actor->m_pVehicle &&
	       actor->think != NPC_Begin && !NPC_TeamControlLocked(actor);
}

static qboolean NPC_OrderCanInterruptState(bState_t state)
{
	// Flee, investigate, hunt and guard can be selected by ordinary native
	// combat. Keep the script/controller-only states in charge of their actor.
	switch (state)
	{
	case BS_ADVANCE_FIGHT: case BS_SLEEP: case BS_FOLLOW_LEADER:
	case BS_JUMP: case BS_NOCLIP: case BS_REMOVE: case BS_CINEMATIC:
		return qfalse;
	default:
		return qtrue;
	}
}

qboolean JAR_MP_NPCOrderEligible(gentity_t *actor)
{
	if (!JAR_MP_NPCTeamsEditable(actor) || actor->localAnimIndex != 0 ||
	    (actor->s.eFlags & EF_NODRAW) || actor->client->ps.pm_type != PM_NORMAL ||
	    (actor->r.svFlags & SVF_ICARUS_FREEZE) || actor->waterlevel > 1)
		return qfalse;

	const gNPC_t *info = actor->NPC;
	if (!NPC_OrderCanInterruptState(info->defaultBehavior) || !NPC_OrderCanInterruptState(info->behaviorState) ||
	    !NPC_OrderCanInterruptState(info->tempBehavior) || info->surrenderTime > level.time || actor->client->leader ||
	    trap->ICARUS_IsRunning(actor->s.number) ||
	    (info->scriptFlags & (SCF_LEAN_LEFT | SCF_LEAN_RIGHT | SCF_ALT_FIRE)) ||
	    (info->aiFlags & NPCAI_CUSTOM_GRAVITY) || actor->client->ps.saberLockTime > level.time)
		return qfalse;

	// Default-state infantry and humanoid saber users share native ground
	// locomotion. Jetpack hunters, vehicles, creatures and boss controllers do not.
	switch (actor->client->NPC_class)
	{
	case CLASS_BARTENDER: case CLASS_BESPIN_COP: case CLASS_COMMANDO:
	case CLASS_GALAK: case CLASS_GRAN: case CLASS_IMPERIAL: case CLASS_IMPWORKER:
	case CLASS_JAN: case CLASS_JEDI: case CLASS_JAWA: case CLASS_LANDO:
	case CLASS_MONMOTHA: case CLASS_MORGANKATARN: case CLASS_PRISONER:
	case CLASS_REBEL: case CLASS_REBORN: case CLASS_REELO: case CLASS_RODIAN:
	case CLASS_SHADOWTROOPER: case CLASS_STORMTROOPER: case CLASS_SWAMPTROOPER:
	case CLASS_TRANDOSHAN: case CLASS_UGNAUGHT: case CLASS_WEEQUAY:
		break;
	default:
		return qfalse;
	}
	static const char *const specialists[] = {
		"jar_phase_warden", "cultist_destroyer", "rebornboss", "alora", "alora_dual", "rosh_dark", "Yoda"
	};
	if (actor->NPC_type)
		for (unsigned i = 0; i < ARRAY_LEN(specialists); ++i)
			if (!Q_stricmp(actor->NPC_type, specialists[i])) return qfalse;

	static const taskID_t controls[] = {TID_MOVE_NAV, TID_ANGLE_FACE, TID_BSTATE, TID_SHOOT,
	                                   TID_ANIM_LOWER, TID_ANIM_UPPER, TID_ANIM_BOTH};
	for (unsigned i = 0; i < ARRAY_LEN(controls); ++i)
		if (trap->ICARUS_TaskIDPending((sharedEntity_t *)actor, controls[i])) return qfalse;
	return qtrue;
}

static void NPC_DropTeamEnemy(gentity_t *actor)
{
	G_ClearEnemy(actor);
	actor->lastEnemy = NULL;
	actor->NPC->enemyLastSeenTime = 0;
	memset(&actor->NPC->squad, 0, sizeof(actor->NPC->squad));
	actor->NPC->attackHoldTime = 0;
	actor->NPC->last_ucmd.buttons &= ~(BUTTON_ATTACK | BUTTON_ALT_ATTACK);
	actor->client->pers.cmd.buttons &= ~(BUTTON_ATTACK | BUTTON_ALT_ATTACK);
	playerState_t *ps = &actor->client->ps;
	if (ps->weaponstate == WEAPON_CHARGING || ps->weaponstate == WEAPON_CHARGING_ALT) {
		ps->weaponstate = WEAPON_READY;
		ps->weaponChargeTime = ps->weaponChargeSubtractTime = 0;
	}
	ps->eFlags &= ~(EF_FIRING | EF_ALT_FIRING);
	actor->s.eFlags &= ~(EF_FIRING | EF_ALT_FIRING);
	BG_ClearRocketLock(ps);
}

qboolean JAR_MP_NPCSetTeams(gentity_t *actor, int team, int target)
{
	if (team < NPCTEAM_FREE || team >= NPCTEAM_NUM_TEAMS || target < NPCTEAM_FREE ||
	    target >= NPCTEAM_NUM_TEAMS || !JAR_MP_NPCTeamsEditable(actor)) return qfalse;
	gclient_t *client = actor->client;
	const qboolean factionChanged = client->playerTeam != team;
	if (!factionChanged && client->enemyTeam == target) return qtrue;
	if (factionChanged) {
		client->playerTeam = team;
		// Neutral is an NPC faction, never a spectator session.
		client->sess.sessionTeam = team == NPCTEAM_ENEMY ? TEAM_RED :
		                           team == NPCTEAM_PLAYER ? TEAM_BLUE : TEAM_FREE;
	}
	// Map spawners can leave teamowner at its default even on hostile NPCs.
	actor->s.teamowner = team;
	client->ps.persistant[PERS_TEAM] = team;
	client->enemyTeam = target;
	if (actor->NPC->group) AI_DeleteSelfFromGroup(actor);
	NPC_DropTeamEnemy(actor);
	if (factionChanged) {
		for (int i = MAX_CLIENTS; i < level.num_entities; ++i) {
			gentity_t *other = &g_entities[i];
			if (other->inuse && other->NPC && other->client && other->enemy == actor &&
			    !NPC_TeamControlLocked(other) && !NPC_ValidEnemyFor(other, actor))
				NPC_DropTeamEnemy(other);
		}
	}
	return qtrue;
}
