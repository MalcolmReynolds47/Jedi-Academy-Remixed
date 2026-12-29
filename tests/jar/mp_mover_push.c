// Production MP mover and trajectory against deterministic collision imports.
// GPL-2.0-only.
#include "game/g_local.h"
#include "game/g_jar_sandbox.h"
#include "game/g_jar_party_rider.h"
#include <assert.h>

enum { MOVER_SLOT = MAX_CLIENTS, PROP_SLOT = MAX_CLIENTS + 1, PERIOD = 3000 };
static gameImport_t imports;
gameImport_t *trap = &imports;
gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;

static gclient_t clients[3];
static int candidates[4], candidateCount;
static qboolean portable, protectedSlots[MAX_GENTITIES], blockedSlots[MAX_GENTITIES];
static int damageCalls, freeCalls, thinkCalls;

static void Error(int code, const char *format, ...) {
    abort();
}
void (*Com_Error)(int code, const char *format, ...) = Error;

// Unused shared-game services required when linking its native trajectory code.
static void Print(const char *format, ...) { abort(); }
void (*Com_Printf)(const char *format, ...) = Print;
char * QDECL va(const char *format, ...) { abort(); return NULL; }
weaponData_t weaponData[WP_NUM_WEAPONS];
ammoData_t ammoData[AMMO_MAX];
vmCvar_t g_fixWeaponAttackAnim;

static void Link(sharedEntity_t *ent) {
    ent->r.linked = qtrue;
    for (int i = 0; i < 3; ++i) {
        ent->r.absmin[i] = ent->r.currentOrigin[i] + ent->r.mins[i] - 1;
        ent->r.absmax[i] = ent->r.currentOrigin[i] + ent->r.maxs[i] + 1;
    }
}

static void Unlink(sharedEntity_t *ent) {
    ent->r.linked = qfalse;
}

static int EntitiesInBox(const vec3_t mins, const vec3_t maxs, int *list, int capacity) {
    assert(!g_entities[MOVER_SLOT].r.linked && capacity >= candidateCount);
    int count = 0;
    for (int i = 0; i < candidateCount; ++i) {
        const gentity_t *ent = &g_entities[candidates[i]];
        assert(ent->inuse && ent->r.linked);
        qboolean overlap = qtrue;
        for (int axis = 0; axis < 3; ++axis) {
            if (ent->r.absmin[axis] > maxs[axis] || ent->r.absmax[axis] < mins[axis]) overlap = qfalse;
        }
        if (overlap) list[count++] = ent->s.number;
    }
    return count;
}

static void Trace(trace_t *trace, const vec3_t start, const vec3_t mins,
                  const vec3_t maxs, const vec3_t end, int pass, int mask,
                  int capsule, int flags, int lod) {
    assert(pass >= 0 && pass < ENTITYNUM_WORLD && VectorCompare(start, end));
    memset(trace, 0, sizeof(*trace));
    trace->startsolid = blockedSlots[pass];
    trace->entityNum = ENTITYNUM_WORLD;
}

qboolean JAR_MP_SectionMoverProtected(const gentity_t *pusher, const gentity_t *target) {
    return portable && pusher == &g_entities[MOVER_SLOT] && (!target || protectedSlots[target->s.number]);
}

void G_Damage(gentity_t *target, gentity_t *inflictor, gentity_t *attacker,
              vec3_t direction, vec3_t point, int damage, int flags, int mod) {
    assert(inflictor == &g_entities[MOVER_SLOT] && attacker == inflictor);
    assert(!portable || !protectedSlots[target->s.number]);
    assert(mod == MOD_CRUSH && damage == 99999);
    ++damageCalls;
}

void G_FreeEntity(gentity_t *entity) {
    assert(!portable || !protectedSlots[entity->s.number]);
    ++freeCalls;
    entity->inuse = qfalse;
    Unlink((sharedEntity_t *)entity);
}

void NPC_RemoveBody(gentity_t *entity) {
    G_FreeEntity(entity);
}

void G_RunThink(gentity_t *entity) {
    assert(entity == &g_entities[MOVER_SLOT]);
    ++thinkCalls;
}

#include "game/g_jar_native_mover_push.inc"

static gentity_t *SetupMover(qboolean sectionMover) {
    memset(g_entities, 0, sizeof(g_entities));
    memset(clients, 0, sizeof(clients));
    memset(protectedSlots, 0, sizeof(protectedSlots));
    memset(blockedSlots, 0, sizeof(blockedSlots));
    candidateCount = damageCalls = freeCalls = thinkCalls = 0;
    portable = sectionMover;
    level.previousTime = 1000;
    level.time = 1750;

    gentity_t *mover = &g_entities[MOVER_SLOT];
    mover->inuse = qtrue;
    mover->s.number = MOVER_SLOT;
    mover->s.eType = ET_MOVER;
    mover->classname = "func_bobbing";
    mover->r.bmodel = qtrue;
    mover->r.contents = CONTENTS_PLAYERCLIP | CONTENTS_MONSTERCLIP;
    VectorSet(mover->r.mins, -16, -16, -8);
    VectorSet(mover->r.maxs, 16, 16, 8);
    VectorSet(mover->r.currentOrigin, 0, 0, 100);
    VectorCopy(mover->r.currentOrigin, mover->s.pos.trBase);
    mover->s.pos.trType = TR_SINE;
    mover->s.pos.trDuration = PERIOD;
    mover->s.pos.trTime = level.previousTime;
    mover->s.pos.trDelta[2] = 20;
    Link((sharedEntity_t *)mover);
    return mover;
}

static gentity_t *AddRider(int n, float x) {
    gentity_t *actor = &g_entities[n];
    actor->inuse = qtrue;
    actor->s.number = n;
    actor->s.eType = ET_PLAYER;
    actor->s.groundEntityNum = MOVER_SLOT;
    actor->client = &clients[n == PROP_SLOT ? 2 : n];
    actor->client->ps.groundEntityNum = MOVER_SLOT;
    actor->client->ps.delta_angles[YAW] = 123;
    actor->health = 100;
    actor->clipmask = MASK_PLAYERSOLID;
    VectorSet(actor->r.mins, -2, -2, -4);
    VectorSet(actor->r.maxs, 2, 2, 4);
    VectorSet(actor->r.currentOrigin, x, 0, 112);
    VectorSet(actor->s.pos.trBase, x, 0, 112.125f);
    VectorSet(actor->client->ps.origin, x, 0, 112.25f);
    VectorSet(actor->r.currentAngles, 5, 7, 9);
    VectorSet(actor->s.apos.trBase, 2, 4, 6);
    Link((sharedEntity_t *)actor);
    candidates[candidateCount++] = n;
    return actor;
}

static gentity_t *AddDroppedWeapon(void) {
    gentity_t *item = &g_entities[PROP_SLOT];
    item->inuse = item->physicsObject = item->takedamage = qtrue;
    item->health = 10;
    item->s.weapon = WP_THERMAL;
    item->s.eType = ET_ITEM;
    item->s.number = PROP_SLOT;
    item->s.groundEntityNum = MOVER_SLOT;
    item->s.eFlags = EF_DROPPEDWEAPON;
    item->r.ownerNum = 0;
    VectorSet(item->r.currentOrigin, 0, 0, 112);
    VectorCopy(item->r.currentOrigin, item->s.pos.trBase);
    VectorSet(item->r.mins, -2, -2, -4);
    VectorSet(item->r.maxs, 2, 2, 4);
    Link((sharedEntity_t *)item);
    candidates[candidateCount++] = PROP_SLOT;
    return item;
}

// The right lift was pinned with Kyle under the shaft lip and a player
// near his destination. Model the overlap at both ends of the push.
enum liftCase { Lip, WiderLip, NoFloor, Headroom, Occupied, ActorAbove,
    NotCampaign, Cutscene, Player, OtherActor, OtherMap, OtherCar, NoRider, LiftCaseCount };
static enum liftCase setup;
static int liftSweeps;

qboolean JAR_CampaignActor(const gentity_t *actor) {
    return setup != NotCampaign && actor == &g_entities[PROP_SLOT];
}

qboolean JAR_SceneActive(void) {
    return setup == Cutscene;
}

static void LiftTrace(trace_t *tr, const vec3_t from, const vec3_t mins, const vec3_t maxs,
                      const vec3_t end, int pass, int mask, int capsule, int flags, int lod) {
    memset(tr, 0, sizeof(*tr));
    tr->fraction = 1;
    tr->entityNum = ENTITYNUM_NONE;
    if (pass != PROP_SLOT) return;
    const gentity_t *lift = &g_entities[MOVER_SLOT];
    const float lip = setup == WiderLip ? -5 : -9;
    if (VectorCompare(from, end)) {
        if ((from[2] > 125 && from[1] < lip) || from[2] < lift->r.currentOrigin[2]) {
            tr->startsolid = qtrue;
            tr->entityNum = from[2] > 125 ? ENTITYNUM_WORLD : MOVER_SLOT;
        }
        return;
    }
    assert(lift->r.linked && lift->r.currentOrigin[2] == 100);
    assert((mask & CONTENTS_BODY) && (mask & CONTENTS_SOLID));
    ++liftSweeps;
    if (end[2] < from[2]) {
        if (setup == NoFloor) return;
        tr->fraction = 0.125f;
        tr->entityNum = MOVER_SLOT;
        tr->plane.normal[2] = 1;
    } else if (end[2] > from[2] && (from[1] < lip || setup == Headroom)) {
        tr->entityNum = setup == ActorAbove ? 0 : ENTITYNUM_WORLD;
        tr->fraction = 0.9f;
    } else if (end[1] > from[1] && setup == Occupied) {
        tr->entityNum = 0;
        tr->fraction = 0.5f;
    }
}

static void CompanionLift(void) {
    static gNPC_t partner;
    imports.Trace = LiftTrace;
    for (setup = Lip; setup < LiftCaseCount; ++setup) {
        gentity_t *lift = SetupMover(qfalse);
        lift->s.pos.trType = TR_LINEAR_STOP;
        lift->s.pos.trDuration = 1000;
        lift->script_targetname = setup == OtherCar ? "freight" : setup == WiderLip ? "turbolift1" : "turbolift2";
        Q_strncpyz(level.mapname, setup == OtherMap ? "maps/vjun3.bsp" : "maps/vjun2.bsp", sizeof(level.mapname));
        gentity_t *guest = AddRider(0, 8);
        gentity_t *actor = AddRider(PROP_SLOT, 0);
        actor->s.eType = setup == Player ? ET_PLAYER : ET_NPC;
        actor->client->NPC_class = setup == OtherActor ? CLASS_STORMTROOPER : CLASS_KYLE;
        actor->NPC = &partner;
        if (setup == NoRider) actor->client->ps.groundEntityNum = ENTITYNUM_NONE;
        actor->r.currentOrigin[1] = actor->client->ps.origin[1] = actor->s.pos.trBase[1] = -12;
        Link((sharedEntity_t *)actor);
        liftSweeps = 0;
        G_RunMover(lift);
        assert(lift->r.currentOrigin[2] == 100 && guest->client->ps.origin[2] == 112.25f);
        const int step = setup == Lip ? 4 : setup == WiderLip ? 8 : 0;
        assert(actor->client->ps.origin[1] == -12 + step);
        assert(actor->r.currentOrigin[1] == -12 + step && actor->s.pos.trBase[1] == -12 + step);
        assert(actor->client->ps.origin[2] == 112.25f && actor->s.groundEntityNum == MOVER_SLOT);
        if (setup >= NotCampaign) assert(!liftSweeps);
        if (step) {
            level.previousTime = level.time;
            level.time += 750;
            G_RunMover(lift);
            assert(lift->r.currentOrigin[2] == 115 && actor->client->ps.origin[2] == 127.25f);
            assert(guest->client->ps.origin[2] == 127.25f && guest->client->ps.origin[0] == 8);
        }
        assert(actor->r.linked && !damageCalls && !freeCalls);
    }
    imports.Trace = Trace;
}

// Checkpoint bodies have no durable entity number. A descending lift
// must carry the player even when the next mover frame precedes Pmove.
static trace_t support;
static int probes;
static void RiderTrace(trace_t *tr, const vec3_t from, const vec3_t mins, const vec3_t maxs,
                       const vec3_t end, int pass, int mask, int capsule, int flags, int lod) {
    assert(pass == 1 && mask == MASK_PLAYERSOLID);
    assert(from[2] - end[2] == 0.25f && from[0] == end[0] && from[1] == end[1]);
    *tr = support;
    ++probes;
}

static void RestoredPassenger(void) {
    imports.Trace = RiderTrace;
    for (int test = 0; test < 12; ++test) {
        gentity_t *lift = SetupMover(qfalse);
        gentity_t *rider = AddRider(1, 0);
        playerState_t *ps = &rider->client->ps;
        level.num_entities = MOVER_SLOT + 1;
        lift->s.pos.trType = TR_LINEAR_STOP;
        lift->s.pos.trDuration = 1000;
        lift->s.pos.trDelta[2] = -20;
        rider->s.groundEntityNum = ps->groundEntityNum = ENTITYNUM_NONE;
        memset(&support, 0, sizeof(support));
        support.entityNum = MOVER_SLOT;
        support.plane.normal[2] = 1;
        probes = 0;
        switch (test) {
        case 1: ps->velocity[2] = -180; break;
        case 2: ps->velocity[2] = 200; break;
        case 3: support.fraction = 1; break;
        case 4: support.startsolid = qtrue; break;
        case 5: support.entityNum = ENTITYNUM_WORLD; break;
        case 6: support.entityNum = 0; break;
        case 7: support.plane.normal[2] = 0.6f; break;
        case 8: lift->s.eType = ET_NPC; break;
        case 9: lift->r.linked = qfalse; break;
        case 10: lift->r.bmodel = qfalse; break;
        case 11: ps->m_iVehicleNum = PROP_SLOT; break;
        }
        const float vertical = ps->velocity[2];
        JAR_RestorePassenger(rider);
        assert(probes == (test != 1 && test != 2 && test != 11));
        assert(ps->groundEntityNum == (test ? ENTITYNUM_NONE : MOVER_SLOT));
        assert(rider->s.groundEntityNum == ps->groundEntityNum);
        assert(ps->origin[2] == 112.25f && ps->velocity[2] == vertical);
        if (!test) {
            imports.Trace = Trace;
            G_RunMover(lift);
            assert(lift->r.currentOrigin[2] == 85 && ps->origin[2] == 97.25f);
            imports.Trace = RiderTrace;
        }
    }
    imports.Trace = Trace;
}

int main(void) {
    imports.Error = Error;
    imports.LinkEntity = Link;
    imports.UnlinkEntity = Unlink;
    imports.EntitiesInBox = EntitiesInBox;
    imports.Trace = Trace;

    gentity_t *mover = SetupMover(qtrue);
    gentity_t *rider = AddRider(0, 0);
    protectedSlots[0] = qtrue;
    // A room tilted by 90 degrees makes the stock local-Z path horizontal.
    mover->r.currentAngles[PITCH] = mover->s.apos.trBase[PITCH] = 90;
    VectorSet(mover->s.pos.trDelta, 20, 0, 0);
    G_RunMover(mover);
    assert(mover->r.currentOrigin[0] == 20 && mover->s.pos.trTime == 1000);
    assert(rider->client->ps.origin[0] == 20 && rider->r.currentOrigin[0] == 20);
    assert(rider->s.groundEntityNum == MOVER_SLOT && !damageCalls && thinkCalls == 1);

    mover = SetupMover(qtrue);
    // Put an allowed victim and weapon before protected contacts in broad-phase order.
    AddRider(2, -6);
    gentity_t *weapon = AddDroppedWeapon();
    rider = AddRider(0, 6);
    gentity_t *blocker = AddRider(1, 0);
    blockedSlots[2] = blockedSlots[1] = blockedSlots[PROP_SLOT] = qtrue;
    protectedSlots[0] = protectedSlots[1] = qtrue;
    const gentity_t saved = *rider;
    const playerState_t savedPlayer = rider->client->ps;
    G_RunMover(mover);
    assert(mover->r.linked && mover->r.currentOrigin[2] == 100 && mover->s.pos.trTime == 1750);
    assert(rider->r.linked && VectorCompare(rider->r.currentOrigin, saved.r.currentOrigin));
    assert(VectorCompare(rider->r.currentAngles, saved.r.currentAngles));
    assert(VectorCompare(rider->r.absmin, saved.r.absmin) && VectorCompare(rider->r.absmax, saved.r.absmax));
    assert(VectorCompare(rider->s.pos.trBase, saved.s.pos.trBase));
    assert(VectorCompare(rider->s.apos.trBase, saved.s.apos.trBase));
    assert(VectorCompare(rider->client->ps.origin, savedPlayer.origin));
    assert(rider->client->ps.delta_angles[YAW] == savedPlayer.delta_angles[YAW]);
    assert(rider->s.groundEntityNum == MOVER_SLOT && blocker->r.currentOrigin[2] == 112);
    assert(!damageCalls && !freeCalls && weapon->inuse && thinkCalls == 1);

    mover = SetupMover(qtrue);
    weapon = AddDroppedWeapon();
    blockedSlots[PROP_SLOT] = protectedSlots[PROP_SLOT] = qtrue;
    G_RunMover(mover);
    assert(!damageCalls && !freeCalls && weapon->inuse && weapon->r.linked);
    assert(mover->r.currentOrigin[2] == 100 && weapon->r.currentOrigin[2] == 112);

    // Existing authored movers and allowed Sandbox damage retain the native crush.
    for (int section = 0; section < 2; ++section) {
        mover = SetupMover(section);
        AddRider(0, 0);
        blockedSlots[0] = qtrue;
        protectedSlots[0] = !section;
        G_RunMover(mover);
        assert(damageCalls == 1 && !freeCalls && mover->r.currentOrigin[2] == 120);
        assert(mover->s.pos.trTime == 1000 && thinkCalls == 1);
    }

    CompanionLift();
    RestoredPassenger();
    puts("MP native mover: rotated rider motion, protected rollback, prop protection and stock crush passed.");
    return 0;
}
