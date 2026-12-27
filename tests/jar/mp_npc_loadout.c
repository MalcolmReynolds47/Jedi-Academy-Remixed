// Exercise the native loadout and ammo refill logic against engine state.
#include "game/b_local.h"
#include "game/jar_mp_npc_loadout.h"
#include "game/bg_jar_weapon_charge.h"
#include <assert.h>
#include <limits.h>

gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;
static int orderScriptTask = -1;
static qboolean orderScriptRunning;
static qboolean runningScript(int entity) { return orderScriptRunning; }
static qboolean pendingTask(sharedEntity_t *ent, int type) { return type == orderScriptTask ? qtrue : qfalse; }
static gameImport_t imports = { .ICARUS_TaskIDPending = pendingTask, .ICARUS_IsRunning = runningScript };
gameImport_t *trap = &imports;
static int explicitTarget;
static const gentity_t *campaignActor;
qboolean JAR_CampaignActor(const gentity_t *actor) { return actor && actor == campaignActor; }
qboolean JAR_MP_NPCTargetTeamAssigned(const gentity_t *ent) { return explicitTarget; }
void G_ClearEnemy(gentity_t *actor) { actor->enemy = NULL; }
static const char *scriptMap;
static const gentity_t *scriptPlayer, *controlledActor;
static int drewSaber;
const char *JAR_CampaignMapName(void) { return scriptMap; }
qboolean NPC_PlayerInPlay(const gentity_t *ent) { return ent && ent == scriptPlayer; }
qboolean JAR_MP_AutonomousNPC(const gentity_t *actor) { return actor != controlledActor; }
void G_ForceSaberOn(gentity_t *actor) { ++drewSaber; }
// Isolate the post-assignment rule. The native setter owns first acquisition
// and can reject a switch, including when an existing target is locked.
void G_SetEnemy(gentity_t *actor, gentity_t *enemy)
{
    if (!NPC_KeepsScriptEnemy(actor)) actor->enemy = enemy;
}
void AI_DeleteSelfFromGroup(gentity_t *actor) { actor->NPC->group = NULL; }
void NPC_Begin(gentity_t *actor) { (void)actor; }
#include "game/g_jar_npc_teams.inc"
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

static void checkScriptSwitch(gentity_t *actor, gentity_t *prior, gentity_t *player, gentity_t *guest)
{
    enum { NORMAL, DEAD, FREED, LOCKED, REPEAT, FIRST, OTHER_MAP, NOT_PLAYING, OVERRIDE,
           CONTROLLED, NON_JEDI, NO_SABER, NOT_AUTHORED, CASES };
    for (int i = 0; i < CASES; ++i) {
        scriptMap = i == OTHER_MAP ? "kor2" : "kor1";
        scriptPlayer = i == NOT_PLAYING ? NULL : guest;
        campaignActor = i == NOT_AUTHORED ? NULL : actor;
        explicitTarget = i == OVERRIDE;
        actor->enemy = i == FIRST ? NULL : i == REPEAT ? guest : prior;
        actor->NPC->scriptFlags = i == LOCKED || i == DEAD || i == FREED ? SCF_LOCKED_ENEMY : 0;
        controlledActor = i == CONTROLLED ? actor : NULL;
        actor->client->NPC_class = i == NON_JEDI ? CLASS_REBORN : CLASS_JEDI;
        actor->client->ps.weapon = i == NO_SABER ? WP_BLASTER : WP_SABER;
        actor->client->enemyTeam = NPCTEAM_ENEMY;
        prior->health = i == DEAD ? 0 : 100;
        prior->inuse = i != FREED;
        drewSaber = 0;

        NPC_SetScriptEnemy(actor, guest);
        const int turned = i == NORMAL || i == DEAD || i == FREED;
        assert(actor->enemy == (i == LOCKED ? prior : guest));
        assert(actor->client->playerTeam == NPCTEAM_PLAYER);
        assert(actor->client->enemyTeam == (turned ? NPCTEAM_PLAYER : NPCTEAM_ENEMY));
        assert(NPC_ValidEnemyFor(actor, guest) == turned && NPC_ValidEnemyFor(actor, player) == turned);
        assert(!NPC_ValidEnemyFor(actor, prior) && drewSaber == turned);
    }
    actor->enemy = NULL;
    actor->client->NPC_class = CLASS_STORMTROOPER;
    actor->client->ps.weapon = WP_BLASTER;
    scriptPlayer = controlledActor = NULL;
    explicitTarget = 0;
    campaignActor = NULL;
}

static void checkTeams(gentity_t *actor)
{
    static gNPC_t watcherAI;
    static gclient_t watcherClient, human;
    gentity_t *watcher = &g_entities[MAX_CLIENTS+1], *player = &g_entities[0];
    level.time = 1000;
    level.num_entities = MAX_CLIENTS+2;
    *watcher = *actor;
    watcher->s.number = MAX_CLIENTS+1;
    watcher->NPC = &watcherAI;
    watcher->client = &watcherClient;
    watcher->client->ps.clientNum = watcher->s.number;
    watcher->client->playerTeam = NPCTEAM_PLAYER;
    watcher->client->enemyTeam = NPCTEAM_ENEMY;
    watcher->client->NPC_class = CLASS_REBEL;
    player->inuse = qtrue;
    player->health = 100;
    player->s.eType = ET_PLAYER;
    player->client = &human;
    actor->client->enemyTeam = NPCTEAM_PLAYER;
    actor->enemy = player;
    watcher->enemy = actor;
    actor->NPC->attackHoldTime = 5000;
    assert(JAR_MP_NPCTeamsEditable(actor) && !JAR_MP_NPCTeamsEditable(player));
    assert(JAR_MP_NPCSetTeams(actor, NPCTEAM_ENEMY, NPCTEAM_PLAYER));
    assert(actor->enemy == player && actor->NPC->attackHoldTime == 5000 && watcher->enemy == actor);
    assert(!JAR_MP_NPCSetTeams(actor, -1, NPCTEAM_PLAYER));
    assert(!JAR_MP_NPCSetTeams(actor, NPCTEAM_ENEMY, NPCTEAM_NUM_TEAMS));
    actor->NPC->scriptFlags = SCF_LOCKED_ENEMY;
    assert(!JAR_MP_NPCTeamsEditable(actor) && !JAR_MP_NPCSetTeams(actor, NPCTEAM_PLAYER, NPCTEAM_ENEMY));
    assert(NPC_KeepsScriptEnemy(actor));
    actor->NPC->scriptFlags = 0;
    watcherAI.scriptFlags = SCF_LOCKED_ENEMY;
    assert(JAR_MP_NPCSetTeams(actor, NPCTEAM_PLAYER, NPCTEAM_ENEMY));
    assert(!actor->enemy && !actor->NPC->attackHoldTime && watcher->enemy == actor);
    assert(actor->s.teamowner == NPCTEAM_PLAYER && actor->client->ps.persistant[PERS_TEAM] == NPCTEAM_PLAYER);
    assert(actor->client->sess.sessionTeam == TEAM_BLUE);
    watcherAI.scriptFlags = 0;
    assert(JAR_MP_NPCSetTeams(actor, NPCTEAM_ENEMY, NPCTEAM_PLAYER));
    assert(watcher->enemy == actor && NPC_ValidEnemyFor(actor, player));
    assert(JAR_MP_NPCSetTeams(actor, NPCTEAM_PLAYER, NPCTEAM_ENEMY) && !watcher->enemy);
    // A scripted dark-side encounter can redirect an allied Jedi
    // at any connected party member without making allied Jedi hostile
    // to one another or changing ordinary multiplayer.
    gentity_t *guest = &g_entities[1];
    *guest = *player;
    guest->s.number = 1;
    level.maxclients = 2;
    actor->client->enemyTeam = NPCTEAM_PLAYER;
    human.pers.connected = CON_CONNECTED;
    assert(!NPC_ValidEnemyFor(actor, guest));
    campaignActor = actor;
    assert(NPC_ValidEnemyFor(actor, player) && NPC_ValidEnemyFor(actor, guest));
    assert(!NPC_ValidEnemyFor(actor, watcher));
    guest->health = 0;
    assert(!NPC_ValidEnemyFor(actor, guest));
    guest->health = 100;
    human.pers.connected = CON_DISCONNECTED;
    assert(!NPC_ValidEnemyFor(actor, guest));
    human.pers.connected = CON_CONNECTED;
    human.sess.sessionTeam = TEAM_SPECTATOR;
    assert(!NPC_ValidEnemyFor(actor, guest));
    human.sess.sessionTeam = TEAM_FREE;
    actor->client->enemyTeam = NPCTEAM_ENEMY;
    assert(!NPC_ValidEnemyFor(actor, guest));
    checkScriptSwitch(actor, watcher, player, guest);
    guest->inuse = qfalse;
    campaignActor = NULL;
    level.gametype = GT_TEAM;
    human.sess.sessionTeam = TEAM_RED;
    assert(NPC_ValidEnemyFor(actor, player));
    human.sess.sessionTeam = TEAM_BLUE;
    assert(!NPC_ValidEnemyFor(actor, player));
    human.sess.sessionTeam = TEAM_SPECTATOR;
    assert(!NPC_ValidEnemyFor(actor, player));
    assert(JAR_MP_NPCSetTeams(watcher, NPCTEAM_NEUTRAL, NPCTEAM_FREE));
    assert(watcher->client->sess.sessionTeam == TEAM_FREE);
    assert(JAR_MP_NPCSetTeams(actor, NPCTEAM_ENEMY, NPCTEAM_NEUTRAL));
    assert(NPC_ValidEnemyFor(actor, watcher));
    watcher->client->NPC_class = CLASS_WAMPA;
    watcher->enemy = player;
    assert(JAR_MP_NPCSetTeams(actor, NPCTEAM_ENEMY, NPCTEAM_PLAYER));
    assert(NPC_ValidEnemyFor(actor, watcher));
    explicitTarget = 1;
    assert(!NPC_ValidEnemyFor(actor, watcher));
    explicitTarget = 0;
    actor->NPC->charmedTime = level.time + 1;
    assert(!JAR_MP_NPCTeamsEditable(actor));
    actor->NPC->charmedTime = 0;
    level.gametype = GT_FFA;
}

static void CancelCharge(void)
{
	const int guns[] = { WP_BRYAR_PISTOL, WP_BOWCASTER, WP_ROCKET_LAUNCHER, WP_THERMAL, WP_DEMP2, WP_DISRUPTOR };
	const int states[] = { WEAPON_READY, WEAPON_FIRING, WEAPON_DROPPING, WEAPON_RAISING,
		WEAPON_CHARGING, WEAPON_CHARGING_ALT };
	for (int i = 0; i < ARRAY_LEN(guns); ++i) {
		for (int j = 0; j < ARRAY_LEN(states); ++j) {
			playerState_t ps = {0};
			ps.weapon = guns[i];
			ps.weaponstate = states[j];
			ps.weaponTime = 90;
			ps.weaponChargeTime = 1000;
			ps.weaponChargeSubtractTime = 1200;
			ps.ammo[weaponData[ps.weapon].ammoIndex] = 7;
			ps.eFlags = EF_FIRING | EF_ALT_FIRING | EF_TELEPORT_BIT;
			ps.rocketLockIndex = 3;
			ps.zoomLocked = qtrue;
			ps.zoomMode = 1;
			ps.commandTime = 2310;
			playerState_t before;
			memcpy(&before, &ps, sizeof(ps));
			if (ps.weapon == WP_DISRUPTOR) {
				before.zoomMode = 0;
				before.zoomLocked = qfalse;
				before.zoomTime = before.commandTime;
			}
			BG_CancelMissionCharge(&ps);
			if (states[j] != WEAPON_CHARGING && states[j] != WEAPON_CHARGING_ALT) {
				assert(!memcmp(&before, &ps, sizeof(ps)));
				continue;
			}
			assert(ps.weaponstate == WEAPON_READY && ps.weaponTime == 90);
			assert(!ps.weaponChargeTime && !ps.weaponChargeSubtractTime && ps.eFlags == EF_TELEPORT_BIT);
			assert(ps.ammo[weaponData[ps.weapon].ammoIndex] == 7 && !ps.eventSequence);
			assert(ps.rocketLockIndex == (guns[i] == WP_ROCKET_LAUNCHER ? ENTITYNUM_NONE : 3));
			assert(ps.zoomLocked == (guns[i] != WP_DISRUPTOR) && ps.zoomMode == ps.zoomLocked);
		}
	}
	playerState_t binoculars = {0};
	binoculars.weapon = WP_DISRUPTOR;
	binoculars.zoomMode = 2;
	binoculars.zoomLocked = qtrue;
	BG_CancelMissionCharge(&binoculars);
	assert(binoculars.zoomMode == 2 && binoculars.zoomLocked);
}

static void EmptyWeapon(void)
{
	playerState_t ps = {0};
	pmove_t move = {0};
	move.ps = &ps;
	move.gametype = GT_FFA;
	ps.weapon = WP_BOWCASTER;
	ps.weaponstate = WEAPON_READY;
	ps.commandTime = 1150;
	assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_NOTIFY);
	assert(!ps.weaponTime && ps.weaponstate == WEAPON_READY);
	ps.eventSequence = 1;
	ps.events[0] = EV_NOAMMO;
	ps.eventParms[0] = WP_NUM_WEAPONS + WP_BOWCASTER;
	assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_WAIT);
	ps.commandTime = 1510;
	assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_NOTIFY && !ps.weaponTime);
	ps.commandTime += 25;
	ps.eventParms[0] = WP_NUM_WEAPONS + WP_BLASTER;
	assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_NOTIFY && !ps.weaponTime);

	// A real shot keeps its remaining recovery. Expiry partway through
	// a command must agree with the idle path for a loaded weapon.
	ps.weaponstate = WEAPON_FIRING;
	ps.weaponTime = 120;
	assert(BG_EmptyWeapon(&move,16,qtrue) == JAR_EMPTY_WAIT && ps.weaponTime == 120);
	ps.weaponTime = -8;
	assert(BG_EmptyWeapon(&move,16,qtrue) == JAR_EMPTY_NOTIFY);
	assert(!ps.weaponTime && ps.weaponstate == WEAPON_READY);
	move.cmd.buttons = BUTTON_ALT_ATTACK;
	assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_NOTIFY && ps.weaponTime == 500);
	ps.weaponTime -= 25;
	assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_WAIT && ps.weaponTime == 475);
	move.cmd.buttons = 0;
	for (int state = WEAPON_RAISING; state <= WEAPON_DROPPING; ++state) {
		ps.weaponstate = state;
		ps.weaponTime = 210;
		assert(BG_EmptyWeapon(&move,25,qtrue) == JAR_EMPTY_TRANSITION && ps.weaponTime == 210);
	}

	// Preserve stock FFA, private duels, mounts and charge handling.
	for (int i=0; i<6; ++i) {
		ps.weaponstate = i==5 ? WEAPON_CHARGING : WEAPON_READY;
		ps.weaponTime = 175;
		ps.duelInProgress = i==1;
		ps.m_iVehicleNum = i==2 ? MAX_CLIENTS : 0;
		ps.emplacedIndex = i==3 ? MAX_CLIENTS : 0;
		move.gametype = i==4 ? GT_DUEL : GT_FFA;
		assert(BG_EmptyWeapon(&move,25,i ? qtrue : qfalse) == JAR_EMPTY_NOTIFY && ps.weaponTime == 675);
	}
}

int main(void)
{
	CancelCharge();
	EmptyWeapon();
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
	checkTeams(actor);
	assert(JAR_MP_NPCOrderEligible(actor));
	for (int pending=TID_ANIM_UPPER; pending<=TID_BSTATE; ++pending) {
		orderScriptTask = pending;
		assert(!JAR_MP_NPCOrderEligible(actor));
	}
	orderScriptTask = TID_SHOOT;
	assert(!JAR_MP_NPCOrderEligible(actor));
	orderScriptTask = -1;
	orderScriptRunning = qtrue;
	assert(!JAR_MP_NPCOrderEligible(actor));
	orderScriptRunning = qfalse;
	npc.tempBehavior = BS_FLEE;
	npc.behaviorState = BS_STAND_GUARD;
	assert(JAR_MP_NPCOrderEligible(actor));
	actor->client->leader = &g_entities[0];
	assert(!JAR_MP_NPCOrderEligible(actor));
	actor->client->leader = NULL;
	npc.tempBehavior = BS_DEFAULT;
	npc.behaviorState = BS_CINEMATIC;
	assert(!JAR_MP_NPCOrderEligible(actor));
	npc.behaviorState = BS_DEFAULT;
	client.NPC_class = CLASS_JEDI;
	ps->weapon = WP_SABER;
	assert(JAR_MP_NPCOrderEligible(actor));
	client.NPC_class = CLASS_PRISONER;
	ps->weapon = WP_NONE;
	assert(JAR_MP_NPCOrderEligible(actor));
	client.NPC_class = CLASS_BOBAFETT;
	assert(!JAR_MP_NPCOrderEligible(actor));
	client.NPC_class = CLASS_STORMTROOPER;
	actor->NPC_type = "jar_phase_warden";
	assert(!JAR_MP_NPCOrderEligible(actor));
	actor->NPC_type = NULL;
	ps->weapon = WP_BLASTER;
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
