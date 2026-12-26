// SPDX-License-Identifier: GPL-2.0-only
// Each client can change its own choices until the host commits the offer.
// No client request selects the destination, moves the party or grants gear.

static int JAR_LO_NextSerial(void)
{
	if (++jarLoadoutSequence > JAR_LO_MAX_SERIAL)
		jarLoadoutSequence = 1;
	return jarLoadoutSequence;
}

static void JAR_LO_Send(int slot, const jarMissionOffer_t *o, int open)
{
	const jarMissionPick_t *p = &o->pick;
	trap->SendServerCommand(slot,va("jar_loadout \"%d %d %d %d %d %d %d %d %d %d %d %d %d "
		"%d %d %d %d %d %d %d %d\" %d",
		o->serial,o->map,o->flags,o->tier,o->known,o->ready,o->core,
		p->gear[0],p->gear[1],p->gear[2],p->power,p->style,p->useProfile,
		o->ranks[0],o->ranks[1],o->ranks[2],o->ranks[3],o->ranks[4],
		o->ranks[5],o->ranks[6],o->ranks[7],open));
}

static void JAR_LO_Invite(int slot)
{
	jarLoadoutSlot_t *s = &jarLoadouts[slot];
	if (!s->offer.serial || s->offer.map != jarLoadoutTarget) {
		jarCampaignCharacter_t current;
		JAR_LO_Snapshot(slot,&current);
		JAR_LO_SetupOffer(&current,jarLoadoutTarget,JAR_LO_NextSerial(),&s->offer);
	}
	JAR_LO_Send(slot,&s->offer,1);
}

static void JAR_LO_Show(int slot)
{
	jarMissionOffer_t current;
	if (jarLoadoutTarget >= 0) {
		JAR_LO_Invite(slot);
		return;
	}
	jarCampaignCharacter_t active;
	JAR_LO_Snapshot(slot,&active);
	JAR_LO_SetupOffer(&active,jarLoadoutMap,0,&current);
	JAR_LO_Send(slot,&current,1);
}

qboolean JAR_LoadoutOffer(int destination)
{
	const jarCampaignMap_t *map = JAR_CP_Map(destination);
	if (!JAR_CampaignActive() || jarLoadoutMap < 0 || !map || !map->flags ||
		((map->flags & (JAR_CP_SABER_STYLE|JAR_CP_NEW_SABER)) && jarLoadoutMap != destination))
		return qfalse;
	if (jarLoadoutTarget != destination)
		JAR_LoadoutCancel();
	jarLoadoutTarget = destination;
	for (int i=0; i<level.maxclients; ++i) {
		if (!JAR_LO_Player(i))
			continue;
		JAR_LO_Begin(i);
		if (!(g_entities[i].r.svFlags & SVF_BOT))
			JAR_LO_Invite(i);
	}
	return qtrue;
}

qboolean JAR_LoadoutReady(int slot)
{
	if (jarLoadoutTarget < 0 || !JAR_LO_Player(slot))
		return qfalse;
	return (g_entities[slot].r.svFlags & SVF_BOT) ||
		(jarLoadouts[slot].offer.serial && jarLoadouts[slot].offer.ready);
}

static void JAR_LO_CloseOffers(void)
{
	if (jarLoadoutTarget < 0)
		return;
	jarLoadoutTarget = JAR_CP_INVALID;
	for (int i=0; i<MAX_CLIENTS; ++i) {
		if (jarLoadouts[i].offer.serial && JAR_LO_Player(i))
			trap->SendServerCommand(i,"jar_loadout");
		memset(&jarLoadouts[i].offer,0,sizeof(jarLoadouts[i].offer));
	}
}

void JAR_LoadoutCancel(void)
{
	JAR_LO_CloseOffers();
	memset(jarWaitingChoices,0,sizeof(jarWaitingChoices));
}

static void JAR_LO_Choose(int slot, jarCampaignCharacter_t *p, const jarMissionOffer_t *o)
{
	JAR_LO_ApplyChoice(p,o);
	if (o->pick.useProfile)
		JAR_LO_MPProfile(slot,p);
}

void JAR_LoadoutHoldChoice(int slot, int record)
{
	if (!JAR_LoadoutManaged(slot) || record < 0 || record >= JAR_CS_RECORDS)
		return;
	const jarMissionOffer_t *o = &jarLoadouts[slot].offer;
	if (!o->serial || !o->ready || o->map != jarLoadoutTarget)
		return;
	// Snapshot the selected MP appearance while this seat is still theirs.
	jarWaitingChoices[record].offer = *o;
	JAR_LO_Snapshot(slot,&jarWaitingChoices[record].outgoing);
	JAR_LO_Choose(slot,&jarWaitingChoices[record].outgoing,o);
}

void JAR_LoadoutResumeChoice(int slot, int record)
{
	if (!JAR_LoadoutManaged(slot) || record < 0 || record >= JAR_CS_RECORDS)
		return;
	const jarMissionOffer_t *held = &jarWaitingChoices[record].offer;
	if (!held->serial || held->map != jarLoadoutTarget)
		return;
	// Use the returning character's current ranks and a fresh offer number.
	jarLoadoutSlot_t *s = &jarLoadouts[slot];
	JAR_LO_SetupOffer(&s->character,jarLoadoutTarget,JAR_LO_NextSerial(),&s->offer);
	if (JAR_LO_ValidPick(&s->offer,&held->pick)) {
		s->offer.pick = held->pick;
		s->offer.ready = 1;
	}
	memset(&jarWaitingChoices[record],0,sizeof(jarWaitingChoices[record]));
}

void JAR_LoadoutSaveChoices(jarCampaignSave_t *party, int destination)
{
	if (!party || jarLoadoutTarget >= 0)
		return;
	for (int r=0; r<party->records && r<JAR_CS_RECORDS; ++r) {
		const jarMissionOffer_t *o = &jarWaitingChoices[r].offer;
		if (!o->serial || o->map != destination)
			continue;
		jarCampaignCharacter_t *p = &jarWaitingChoices[r].outgoing;
		memcpy(p->guid,party->character[r].guid,sizeof(p->guid));
		party->character[r] = *p;
	}
	memset(jarWaitingChoices,0,sizeof(jarWaitingChoices));
}

qboolean JAR_LoadoutCommand(gentity_t *ent, const char *command)
{
	char arg[JAR_LO_PACKET];
	int fields[7];
	jarMissionPick_t pick;
	if (Q_stricmp(command,"jar_loadout"))
		return qfalse;
	if (!ent || !JAR_LO_Player(ent->s.number) || (ent->r.svFlags & SVF_BOT))
		return qtrue;
	const int slot = ent->s.number;
	jarLoadoutSlot_t *s = &jarLoadouts[slot];
	JAR_LO_Begin(slot);
	if (s->prepared)
		return qtrue;
	trap->Argv(1,arg,sizeof(arg));
	if (trap->Argc() == 1 || (trap->Argc() == 2 && !Q_stricmp(arg,"show"))) {
		JAR_LO_Show(slot);
		return qtrue;
	}
	if (jarLoadoutTarget < 0 || !s->offer.serial)
		return qtrue;
	// The engine's cmd forwarding joins quoted arguments with spaces.
	// Read the numeric fields independently after server tokenization.
	if (trap->Argc() != 8)
		return qtrue;
	for (int i=0; i<7; ++i) {
		trap->Argv(i+1,arg,sizeof(arg));
		if (!JAR_LO_Read(arg,&fields[i],1))
			return qtrue;
	}
	if (fields[0] != s->offer.serial)
		return qtrue;
	for (int i=0; i<3; ++i)
		pick.gear[i] = fields[i+1];
	pick.power = fields[4];
	pick.style = fields[5];
	pick.useProfile = fields[6];
	if (!JAR_LO_ValidPick(&s->offer,&pick))
		return qtrue;
	s->offer.pick = pick;
	s->offer.ready = 1;
	// Acknowledgements can arrive after the player has resumed the match.
	// Refresh an open page without forcing the page back open.
	JAR_LO_Send(slot,&s->offer,0);
	return qtrue;
}

qboolean JAR_LoadoutCommit(int destination, qboolean allowDefaults)
{
	const jarCampaignMap_t *map = JAR_CP_Map(destination);
	const int flags = map && (destination == jarLoadoutMap || (map->flags & JAR_CP_WEAPONS)) ? map->flags : 0;
	if (!JAR_CampaignActive() || jarLoadoutMap < 0 || !map ||
		(jarLoadoutTarget >= 0 && destination != jarLoadoutTarget) ||
		(jarLoadoutTarget < 0 && flags && !allowDefaults))
		return qfalse;
	// Validate every party member before mutating any checkpoint.
	for (int i=0; i<level.maxclients; ++i) {
		if (!JAR_LO_Player(i))
			continue;
		JAR_LO_Begin(i);
		if (jarLoadouts[i].prepared)
			return qfalse;
		if (flags && !allowDefaults && !JAR_LoadoutReady(i))
			return qfalse;
	}
	for (int i=0; i<level.maxclients; ++i) {
		if (!JAR_LO_Player(i))
			continue;
		jarLoadoutSlot_t *s = &jarLoadouts[i];
		jarCampaignCharacter_t p;
		JAR_LO_Snapshot(i,&p);
		if (flags) {
			jarMissionOffer_t o = s->offer;
			if (!o.serial)
				JAR_LO_SetupOffer(&p,destination,1,&o);
			JAR_LO_Choose(i,&p,&o);
		} else {
			JAR_LoadoutTransition(&p,destination);
		}
		if (flags & (JAR_CP_SABER_STYLE|JAR_CP_NEW_SABER)) {
			// Academy unlocks precede the mission list and stay earned
			// even if the next departure has to be retried.
			s->character = p;
			s->learned = qtrue;
		} else {
			// Keep the active kit intact until the new journal is verified.
			s->outgoing = p;
			s->prepared = qtrue;
		}
	}
	JAR_LO_CloseOffers();
	return qtrue;
}

void JAR_LoadoutAbortTravel(void)
{
	memset(jarWaitingChoices,0,sizeof(jarWaitingChoices));
	for (int i = 0; i < level.maxclients; ++i)
		jarLoadouts[i].prepared = qfalse;
}

void JAR_LoadoutForceReward(gentity_t *actor, int power, int rank)
{
	if (!actor || !JAR_LoadoutManaged(actor->s.number) || power < 0 ||
		power >= NUM_FORCE_POWERS || rank < 0 || rank > 3)
		return;
	jarLoadoutReward[power] = rank;
	for (int i=0; i<level.maxclients; ++i) {
		if (!JAR_LoadoutManaged(i) || jarLoadouts[i].prepared)
			continue;
		jarLoadouts[i].character.force[power] = rank;
		if (JAR_LO_Player(i)) {
			forcedata_t *fd = &g_entities[i].client->ps.fd;
			fd->forcePowerLevel[power] = fd->forcePowerBaseLevel[power] = rank;
			if (rank)
				fd->forcePowersKnown |= 1<<power;
			else
				fd->forcePowersKnown &= ~(1<<power);
		}
	}
}

void JAR_LoadoutScriptWeapon(gentity_t *actor, int weapon)
{
	if (!actor || !JAR_LoadoutManaged(actor->s.number) || weapon < WP_NONE || weapon >= WP_EMPLACED_GUN)
		return;
	for (int i=0; i<level.maxclients; ++i) {
		if (!JAR_LO_Player(i) || !jarLoadouts[i].valid || jarLoadouts[i].prepared)
			continue;
		gentity_t *ent = &g_entities[i];
		if (weapon != WP_NONE) {
			ent->client->ps.stats[STAT_WEAPONS] |= 1<<weapon;
			jarLoadouts[i].character.weapons |= 1u<<weapon;
			jarLoadouts[i].character.weapon = weapon;
			if (!(ent->r.svFlags & SVF_BOT))
				trap->SendServerCommand(i,va("jarequip %d",weapon));
		} else if (JAR_LO_Unarmed(jarLoadoutMap)) {
			ent->client->ps.stats[STAT_WEAPONS] = 1<<WP_NONE;
			memset(ent->client->ps.ammo,0,sizeof(ent->client->ps.ammo));
			JAR_LO_ClearWeapons(&jarLoadouts[i].character);
		}
		ent->s.weapon = ent->client->ps.weapon = weapon;
		ent->client->ps.weaponstate = WEAPON_READY;
		ent->client->pers.cmd.weapon = (byte)weapon;
	}
}
