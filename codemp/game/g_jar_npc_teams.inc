// Native NPC hostility must also be queryable outside an NPC AI think.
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
		other = level.gametype < GT_TEAM || side == TEAM_BLUE ? NPCTEAM_PLAYER :
		        side == TEAM_RED ? NPCTEAM_ENEMY : NPCTEAM_NEUTRAL;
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

static void NPC_DropTeamEnemy(gentity_t *actor)
{
	G_ClearEnemy(actor);
	actor->lastEnemy = NULL;
	actor->NPC->enemyLastSeenTime = 0;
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
