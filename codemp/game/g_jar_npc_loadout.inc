// Native multiplayer NPC equipment. Included after ChangeWeapon.
#include "jar_mp_npc_loadout.h"

qboolean JAR_MP_NPCLoadoutEligible(gentity_t *ent)
{
	if (!ent || !ent->inuse || ent->s.eType != ET_NPC || !ent->client || !ent->NPC ||
	    ent->s.number < MAX_CLIENTS || ent->s.number >= ENTITYNUM_WORLD ||
	    &g_entities[ent->s.number] != ent || ent->client->ps.clientNum != ent->s.number ||
	    ent->health <= 0 || (ent->s.eFlags & EF_DEAD) || ent->localAnimIndex != 0 ||
	    ent->m_pVehicle || ent->client->ps.m_iVehicleNum || ent->client->ps.emplacedIndex ||
	    ent->client->playerTeam == NPCTEAM_NEUTRAL ||
	    JAR_MP_NPCWeaponIndex(ent->client->ps.weapon) < 0 ||
	    (ent->NPC_type && !Q_stricmp(ent->NPC_type, "jar_phase_warden"))) {
		return qfalse;
	}

	// Special native actors (e.g. Jedi, jetpack hunters and built-in droid guns)
	// own their attack and attachment logic even when carrying a rifle.
	switch (ent->client->NPC_class) {
	case CLASS_BESPIN_COP:
	case CLASS_COMMANDO:
	case CLASS_GALAK:
	case CLASS_GRAN:
	case CLASS_IMPERIAL:
	case CLASS_IMPWORKER:
	case CLASS_JAN:
	case CLASS_LANDO:
	case CLASS_PRISONER:
	case CLASS_REBEL:
	case CLASS_REELO:
	case CLASS_RODIAN:
	case CLASS_STORMTROOPER:
	case CLASS_SWAMPTROOPER:
	case CLASS_TRANDOSHAN:
	case CLASS_WEEQUAY:
		return qtrue;
	default:
		return qfalse;
	}
}

qboolean JAR_MP_NPCEquipLoadout(gentity_t *ent, int weapon)
{
	if (JAR_MP_NPCWeaponIndex(weapon) < 0 || !JAR_MP_NPCLoadoutEligible(ent))
		return qfalse;

	playerState_t *ps = &ent->client->ps;
	const int ammo = weaponData[weapon].ammoIndex;
	if (ammo <= AMMO_NONE || ammo >= AMMO_MAX) return qfalse;

	ps->stats[STAT_WEAPONS] |= 1 << weapon;
	if (ps->ammo[ammo] == 0 && !JAR_MP_NPCAmmoAssigned(ent, ammo)) Add_Ammo(ent, ammo, 100);
	if (ps->weapon == weapon && ent->s.weapon == weapon) {
		ent->client->pers.cmd.weapon = ent->NPC->last_ucmd.weapon = weapon;
		ent->NPC->currentAmmo = ps->ammo[ammo];
		return qtrue;
	}

	// All four consumers must agree before the NPC's next full or half think.
	// ChangeWeapon resets native burst state and chooses the stock cadence.
	ent->NPC->burstSpacing = weaponData[weapon].fireTime;
	ChangeWeapon(ent, weapon);
	ent->s.weapon = weapon;
	ent->NPC->last_ucmd.weapon = weapon;
	ent->NPC->last_ucmd.buttons &= ~(BUTTON_ATTACK | BUTTON_ALT_ATTACK);
	ent->client->pers.cmd.buttons &= ~(BUTTON_ATTACK | BUTTON_ALT_ATTACK);
	ent->attackDebounceTime = ent->NPC->attackHoldTime = 0;
	ps->weaponTime = ps->weaponChargeTime = ps->weaponChargeSubtractTime = 0;
	ps->weaponstate = WEAPON_READY;
	ps->eFlags &= ~(EF_FIRING | EF_ALT_FIRING);
	ent->s.eFlags &= ~(EF_FIRING | EF_ALT_FIRING);
	ps->zoomMode = 0;
	ps->zoomLocked = qfalse;
	BG_ClearRocketLock(ps);
	NPC_SetAnim(ent, SETANIM_TORSO, WeaponReadyAnim[weapon], SETANIM_FLAG_NORMAL);
	return qtrue;
}

static void NPC_RefillCombatAmmo(gentity_t *actor)
{
	// Native NPCs replenish ammunition by pool. Arsenal weapon IDs extend past
	// the ammo array and several guns share one pool.
	const int weapon = actor->client->ps.weapon;
	if (weapon <= WP_NONE || weapon >= WP_NUM_WEAPONS || JAR_MP_NPCManualAmmo(actor)) return;
	const int ammo = weaponData[weapon].ammoIndex;
	if (ammo > AMMO_NONE && ammo < AMMO_MAX &&
	    actor->client->ps.ammo[ammo] >= 0 && actor->client->ps.ammo[ammo] < 10) {
		Add_Ammo(actor, ammo, 100);
	}
}

qboolean JAR_MP_NPCPayDirectShot(gentity_t *actor, int weapon, qboolean altFire)
{
	if (JAR_MP_NPCWeaponIndex(weapon) < 0) return qfalse;
	const weaponData_t *gun = &weaponData[weapon];
	const int cost = altFire ? gun->altEnergyPerShot : gun->energyPerShot;
	int *balance = &actor->client->ps.ammo[gun->ammoIndex];
	if (*balance == -1) return qtrue;
	if (*balance < cost) return qfalse;
	*balance -= cost;
	if (cost) JAR_MP_NPCAmmoChanged(actor, gun->ammoIndex);
	return qtrue;
}
