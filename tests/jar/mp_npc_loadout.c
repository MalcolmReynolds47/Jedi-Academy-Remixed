// Exercise the native loadout and ammo refill logic against engine state.
#include "game/b_local.h"
#include "game/jar_mp_npc_loadout.h"
#include "game/bg_jar_weapon_charge.h"
#include <assert.h>
#include <limits.h>

gentity_t g_entities[MAX_GENTITIES];
int WeaponReadyAnim[WP_NUM_WEAPONS];
static gclient_t client;
static gNPC_t npc;
static int ammoPool, pose, manual, changes;
void JAR_MP_NPCAmmoChanged(gentity_t *actor, int pool) { ++changes; }
qboolean JAR_MP_NPCManualAmmo(const gentity_t *actor) { return manual?qtrue:qfalse; }
qboolean JAR_MP_NPCAmmoAssigned(const gentity_t *actor, int pool) { return JAR_MP_NPCManualAmmo(actor); }

// Stand-ins for the native equipment, ammo pickup and animation services.
// Weapon data and the code issuing these calls are shared with the game.
static void ChangeWeapon(gentity_t *actor, int gun)
{
	actor->client->ps.weapon = actor->client->pers.cmd.weapon = gun;
	actor->NPC->currentAmmo = actor->client->ps.ammo[weaponData[gun].ammoIndex];
}

void Add_Ammo(gentity_t *ent, int ammo, int amount)
{
	assert(ammo > AMMO_NONE && ammo < AMMO_MAX);
	ammoPool = ammo;
	ent->client->ps.ammo[ammo] += amount;
}

void BG_ClearRocketLock(playerState_t *ps)
{
	ps->rocketLockIndex = ENTITYNUM_NONE;
}

void NPC_SetAnim(gentity_t *actor, int parts, int anim, int flags)
{
	assert(actor == &g_entities[MAX_CLIENTS] && parts == SETANIM_TORSO);
	assert(flags == SETANIM_FLAG_NORMAL);
	pose = anim;
}

#include "game/g_jar_npc_loadout.inc"

int main(void)
{
	gentity_t *actor = &g_entities[MAX_CLIENTS];
	playerState_t *ps = &client.ps;
	actor->s.number = ps->clientNum = MAX_CLIENTS;
	actor->inuse = qtrue;
	actor->s.eType = ET_NPC;
	actor->client = &client;
	actor->NPC = &npc;
	actor->health = 100;
	client.NPC_class = CLASS_STORMTROOPER;
	client.playerTeam = NPCTEAM_ENEMY;
	ps->weapon = actor->s.weapon = WP_BLASTER;
	// No NPC is thinking during a client's Context request.
	assert(JAR_MP_NPCLoadoutEligible(actor));
	for (int i = 0; i < JAR_MP_NPC_WEAPON_COUNT; ++i) {
		int gun = jarMPNPCWeapons[i].weapon;
		int pool = weaponData[gun].ammoIndex;
		assert(JAR_MP_NPCWeaponIndex(gun) == i && *jarMPNPCWeapons[i].label);
		memset(ps->ammo, 0, sizeof(ps->ammo));
		npc.last_ucmd.buttons = client.pers.cmd.buttons = BUTTON_ATTACK | BUTTON_ALT_ATTACK;
		npc.attackHoldTime = ps->weaponTime = ps->weaponChargeTime = 99;
		ps->eFlags = actor->s.eFlags = EF_FIRING;
		WeaponReadyAnim[gun] = 1000 + gun;
		ammoPool = pose = -1;
		assert(JAR_MP_NPCEquipLoadout(actor, gun));
		assert(ps->weapon == gun && actor->s.weapon == gun && client.pers.cmd.weapon == gun);
		assert(npc.last_ucmd.weapon == gun && !npc.last_ucmd.buttons && !client.pers.cmd.buttons);
		assert((ps->stats[STAT_WEAPONS] & (1 << gun)) && ammoPool == pool);
		assert(ps->ammo[pool] == 100 && npc.currentAmmo == 100);
		assert(!ps->weaponTime && !ps->weaponChargeTime && !npc.attackHoldTime);
		assert(!(actor->s.eFlags & EF_FIRING) && !(ps->eFlags & EF_FIRING));
		assert(ps->weaponstate == WEAPON_READY && pose == WeaponReadyAnim[gun]);

		ps->weaponTime = 55;
		ps->ammo[pool] = 17;
		npc.last_ucmd.weapon = client.pers.cmd.weapon = WP_NONE;
		assert(JAR_MP_NPCEquipLoadout(actor, gun) && ps->weaponTime == 55);
		assert(ps->ammo[pool] == 17 && npc.currentAmmo == 17);
		assert(npc.last_ucmd.weapon == gun && client.pers.cmd.weapon == gun);
	}

	assert(JAR_MP_NPCWeaponIndex(INT_MAX) < 0 && JAR_MP_NPCWeaponIndex(-1) < 0);
	assert(JAR_MP_NPCWeaponIndex(WP_PORTABLE_EMPLACED) >= 0);
	assert(JAR_MP_NPCWeaponIndex(WP_PORTABLE_TURRET) >= 0);
	const int previousWeapon = ps->weapon;
	assert(!JAR_MP_NPCEquipLoadout(actor, WP_TOOLGUN));
	assert(!JAR_MP_NPCEquipLoadout(actor, WP_EMPLACED_GUN));
	assert(!JAR_MP_NPCEquipLoadout(actor, WP_TURRET));
	assert(ps->weapon == previousWeapon);
	ps->weapon = WP_SABER;
	assert(!JAR_MP_NPCEquipLoadout(actor, WP_PRISM_CARBINE) && ps->weapon == WP_SABER);
	ps->weapon = WP_BLASTER;
	client.NPC_class = CLASS_GALAKMECH;
	assert(!JAR_MP_NPCLoadoutEligible(actor));
	client.NPC_class = CLASS_STORMTROOPER;
	actor->NPC_type = "jar_phase_warden";
	assert(!JAR_MP_NPCLoadoutEligible(actor));
	actor->NPC_type = NULL;
	actor->health = 0;
	assert(!JAR_MP_NPCLoadoutEligible(actor));
	actor->health = 100;
	actor->s.number++;
	assert(!JAR_MP_NPCLoadoutEligible(actor));
	actor->s.number--;

	assert(JAR_MP_NPCEquipLoadout(actor, WP_BLOOM_LAUNCHER));
	// A weapon ID beyond the ammo array must still replenish its shared pool.
	ps->ammo[weaponData[ps->weapon].ammoIndex] = 0;
	ammoPool = -1;
	NPC_RefillCombatAmmo(actor);
	assert(ammoPool == weaponData[WP_BLOOM_LAUNCHER].ammoIndex && ps->ammo[ammoPool] == 100);
	ps->ammo[ammoPool] = -1;
	NPC_RefillCombatAmmo(actor);
	assert(ps->ammo[ammoPool] == -1);
	manual = 1;
	ps->ammo[ammoPool] = 0;
	assert(JAR_MP_NPCEquipLoadout(actor, WP_BLOOM_LAUNCHER));
	NPC_RefillCombatAmmo(actor);
	assert(ps->ammo[ammoPool] == 0);
	const int portablePool = weaponData[WP_PORTABLE_EMPLACED].ammoIndex;
	ps->ammo[portablePool] = 8;
	assert(JAR_MP_NPCPayDirectShot(actor, WP_PORTABLE_EMPLACED, qtrue));
	assert(ps->ammo[portablePool] == 2 && changes == 1);
	assert(!JAR_MP_NPCPayDirectShot(actor, WP_PORTABLE_EMPLACED, qtrue));
	assert(JAR_MP_NPCPayDirectShot(actor, WP_PORTABLE_EMPLACED, qfalse));
	assert(ps->ammo[portablePool] == 0 && changes == 2);
	ps->ammo[portablePool] = -1;
	assert(JAR_MP_NPCPayDirectShot(actor, WP_PORTABLE_EMPLACED, qtrue));
	assert(ps->ammo[portablePool] == -1 && changes == 2);
	pmove_t move = {0};
	move.ps = ps;
	move.jarManualNPCAmmo = qtrue;
	ps->weapon = WP_DISRUPTOR;
	int *cells = &ps->ammo[AMMO_POWERCELL];
	*cells = 12;
	ps->weaponChargeTime = 1000;
	ps->weaponChargeSubtractTime = 1200;
	move.cmd.serverTime = 1200;
	assert(BG_HoldWeaponCharge(&move, qtrue) && *cells == 12);
	move.cmd.serverTime = 1201;
	assert(BG_HoldWeaponCharge(&move, qtrue) && *cells == 9);
	move.cmd.serverTime = 1402;
	assert(BG_HoldWeaponCharge(&move, qtrue) && *cells == 6);
	assert(!BG_HoldWeaponCharge(&move, qtrue) && *cells == 6);
	assert(JAR_MP_NPCPayDirectShot(actor, WP_DISRUPTOR, qtrue) && *cells == 0);
	ps->weapon = WP_BOWCASTER;
	*cells = 10;
	move.cmd.serverTime = 1700;
	assert(BG_HoldWeaponCharge(&move, qfalse) && *cells == 5);
	assert(!BG_HoldWeaponCharge(&move, qfalse));
	*cells = -1;
	assert(BG_HoldWeaponCharge(&move, qfalse) && *cells == -1);
	move.jarManualNPCAmmo = qfalse;
	assert(!BG_HoldWeaponCharge(&move, qfalse) && *cells == -1);
	ps->weapon = INT_MAX;
	ammoPool = -1;
	NPC_RefillCombatAmmo(actor);
	assert(ammoPool == -1);
	return 0;
}
