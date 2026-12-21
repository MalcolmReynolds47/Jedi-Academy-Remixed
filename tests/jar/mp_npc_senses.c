// Exercise the multiplayer alert queue and selectors with a controlled map trace.
#include "game/b_local.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

gentity_t g_entities[MAX_GENTITIES];
level_locals_t level;
int eventClearTime;
static gameImport_t imports;
gameImport_t *trap = &imports;
// Map loading is exercised by the live light-grid fixture.
qboolean G_SpawnVector(const char *key, const char *fallback, float *out) { abort(); }

// Unrelated search, map-script and fleeing entry points in NPC_senses.c.
npcStatic_t NPCS;
void (*Com_Printf)(const char *, ...);
char *G_NewString(const char *s) { abort(); }
void G_UseTargets2(gentity_t *e, gentity_t *a, const char *s) { abort(); }
void G_FreeEntity(gentity_t *e) { abort(); }
static int duck, fleeing;
qboolean NPC_PlayerInPlay(const gentity_t *actor) { return actor && actor->inuse && actor->health > 0; }
qboolean NPC_ValidEnemyFor(const gentity_t *self, const gentity_t *other)
{
    return self->client->playerTeam != other->client->playerTeam;
}
void TIMER_Set(gentity_t *e, const char *id, int duration)
{
    assert(e == NPCS.NPC && !strcmp(id, "duck") && duration == 2000);
    ++duck;
}
void NPC_StartFlee(gentity_t *e, vec3_t p, int d, int a, int b)
{
    assert(e == &g_entities[1] && p[0] == 64 && d >= AEL_DANGER);
    if (d == AEL_DANGER_GRENADE) assert(a == 1000 && b == 2000);
    else assert((a == 3000 && b == 6000) || (a == 1000 && b == 3000));
    fleeing = a;
}
void G_StartFlee(gentity_t *self, gentity_t *e, vec3_t p, int d, int a, int b) { abort(); }
qboolean CanShoot(gentity_t *e, gentity_t *s) { abort(); }
qboolean EntIsGlass(gentity_t *e) { abort(); }
qboolean ShotThroughGlass(trace_t *t, gentity_t *e, vec3_t p, int mask) { abort(); }
static qboolean wall;
static int traces;

void CalcEntitySpot(const gentity_t *ent, const spot_t spot, vec3_t point)
{
    (void)spot;
    VectorCopy(ent->r.currentOrigin, point);
}

static void mapTrace(trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                     const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
    (void)start; (void)mins; (void)maxs; (void)end; (void)pass;
    (void)mask; (void)capsule; (void)flags; (void)lod;
    ++traces;
    *result = (trace_t){0};
    result->fraction = wall ? 0.5f : 1.0f;
    result->entityNum = ENTITYNUM_WORLD;
}

static int sense(gentity_t *listener, qboolean sight, qboolean sound, int ignore)
{
    return G_CheckAlertEvents(listener, sight, sound, 256, 128, ignore, qtrue, AEL_MINOR);
}

int main(void)
{
    static gclient_t client;
    gentity_t *listener = &g_entities[64], *player = &g_entities[1];
    listener->client = &client;
    imports.Trace = mapTrace;
    vec3_t front = {64, 0, 0}, rear = {-64, 0, 0};

    // An empty or dead first player must not change another listener's senses.
    assert(!g_entities[0].inuse && !g_entities[0].health);
    assert(sense(listener, qtrue, qtrue, -1) == -1);
    AddSoundEvent(player, rear, 100, AEL_DISCOVERED, qfalse);
    int id = level.alertEvents[0].ID;
    assert(id > 0 && sense(listener, qfalse, qtrue, -1) == 0);
    assert(sense(listener, qtrue, qfalse, -1) == -1 && !traces);
    AddSightEvent(player, front, 180, AEL_DISCOVERED, 20);
    assert(sense(listener, qtrue, qfalse, -1) == 1);
    assert(sense(listener, qtrue, qtrue, -1) == 0);
    assert(sense(listener, qtrue, qtrue, id) == 1);
    assert(sense(listener, qfalse, qfalse, -1) == -1);
    wall = qtrue;
    assert(sense(listener, qtrue, qfalse, -1) == -1);
    AddSoundEvent(player, front, 100, AEL_DANGER, qtrue);
    assert(sense(listener, qfalse, qtrue, -1) == 0);
    wall = qfalse;
    assert(sense(listener, qfalse, qtrue, -1) == 2);
    assert(G_CheckAlertEvents(listener, qtrue, qtrue, 20, 20, -1, qtrue, AEL_MINOR) == -1);
    level.time = 150;
    AddSightEvent(player, rear, 256, AEL_DISCOVERED, 20);
    level.time = ALERT_CLEAR_TIME + 1;
    ClearPlayerAlertEvents();
    assert(level.numAlertEvents == 1 && sense(listener, qtrue, qtrue, -1) == -1);

    // Equal-timestamp bursts, disposal at capacity, and ignoring by stable
    // ID even after earlier events disappear.
    G_ForgetAlertOwner(player);
    assert(!level.numAlertEvents);
    for (int i = 0; i < MAX_ALERT_EVENTS + 3; ++i)
        AddSoundEvent(i % 2 ? player : listener, front, 180, AEL_DISCOVERED, qfalse);
    assert(level.numAlertEvents == MAX_ALERT_EVENTS);
    int newest = level.curAlertID;
    assert(level.alertEvents[0].ID == newest - MAX_ALERT_EVENTS + 1);
    AddSoundEvent(NULL, front, 100, AEL_MINOR, qfalse);
    assert(level.curAlertID == newest && level.numAlertEvents == MAX_ALERT_EVENTS);
    G_ForgetAlertOwner(player);
    assert(level.numAlertEvents == MAX_ALERT_EVENTS / 2);
    for (int i = 0; i < level.numAlertEvents; ++i)
        assert(level.alertEvents[i].owner == listener && (!i || level.alertEvents[i].ID > level.alertEvents[i-1].ID));
    int last = level.numAlertEvents - 1;
    assert(sense(listener, qfalse, qtrue, level.alertEvents[last].ID) == last - 1);
    level.time += ALERT_CLEAR_TIME + 1;
    ClearPlayerAlertEvents();
    assert(!level.numAlertEvents);
    static gNPC_t info;
    static gclient_t thrower;
    NPCS.NPC = listener;
    listener->NPC = &info;
    player->client = &thrower;
    client.playerTeam = thrower.playerTeam = NPCTEAM_ENEMY;
    client.ps.weapon = WP_BLASTER;
    AddSoundEvent(player, front, 180, AEL_DANGER_GREAT, qfalse);
    assert(!G_CheckForDanger(listener, -1) && !G_CheckForDanger(listener, 1));
    assert(!G_CheckForDanger(listener, 0));
    thrower.playerTeam = NPCTEAM_PLAYER;
    info.scriptFlags = SCF_DONT_FLEE;
    assert(!G_CheckForDanger(listener, 0));
    info.scriptFlags = SCF_IGNORE_ALERTS;
    assert(!G_CheckForDanger(listener, 0) && !fleeing);
    info.scriptFlags = 0;
    assert(G_CheckForDanger(listener, 0) && fleeing == 3000);
    assert(!G_CheckForDanger(listener, 0));
    client.ps.weapon = WP_MELEE;
    AddSoundEvent(player, front, 180, AEL_DANGER, qfalse);
    assert(G_CheckForDanger(listener, 1) && fleeing == 3000);
    client.ps.weapon = WP_BLASTER;
    AddSoundEvent(player, front, 200, AEL_DANGER_GRENADE, qfalse);
    assert(G_CheckForDanger(listener, 2) && fleeing == 1000);
    AddSoundEvent(listener, front, 200, AEL_DANGER_GREAT, qfalse);
    assert(sense(listener, qfalse, qtrue, -1) == 0);
    AddSightEvent(player, front, 180, AEL_DANGER, 50);
    AddSightEvent(listener, front, 180, AEL_DANGER_GREAT, 50);
    assert(sense(listener, qtrue, qfalse, -1) == 4);
    int shortRuns = 0;
    for (int i = 0; i < 200; ++i)
    {
        AddSoundEvent(player, front, 180, AEL_DANGER, qfalse);
        if (G_CheckForDanger(listener, level.numAlertEvents - 1))
        {
            assert(fleeing == 1000);
            ++shortRuns;
        }
    }
    assert(shortRuns > 0 && duck > 100 && shortRuns + duck == 200);
    // Only ground vibrations wake a burrowed hunter. A loud airborne
    // sound must not mask a softer footfall or identify a new target.
    level.numAlertEvents = 0;
    wall = qfalse;
    player->health = 100;
    player->inuse = qtrue;
    player->r.mins[2] = -24;
    VectorSet(thrower.ps.origin, 64, 0, 24);
    thrower.ps.groundEntityNum = ENTITYNUM_WORLD;
    thrower.ps.footstepTime = 600;
    G_PlayerMovementAlerts(player, 600, 0, 0);
    assert(!level.numAlertEvents);
    G_PlayerMovementAlerts(player, 300, 0, 0);
    assert(level.numAlertEvents == 1 && level.alertEvents[0].radius == 256);
    assert(level.alertEvents[0].onGround && level.alertEvents[0].position[2] == 0);
    AddSoundEvent(player, front, 180, AEL_DISCOVERED, qfalse);
    assert(sense(listener, qfalse, qtrue, -1) == 1);
    client.NPC_class = CLASS_SAND_CREATURE;
    assert(sense(listener, qfalse, qtrue, -1) == 0);
    wall = qtrue;
    assert(sense(listener, qfalse, qtrue, -1) == -1);
    wall = qfalse;
    level.numAlertEvents = 0;
    thrower.ps.groundEntityNum = ENTITYNUM_NONE;
    G_PlayerMovementAlerts(player, 300, 0, 0);
    assert(!level.numAlertEvents);
    thrower.ps.groundEntityNum = 77;
    G_PlayerMovementAlerts(player, 300, 0, 0);
    assert(level.numAlertEvents == 1 && !level.alertEvents[0].onGround);
    assert(sense(listener, qfalse, qtrue, -1) == -1);
    thrower.ps.groundEntityNum = ENTITYNUM_WORLD;
    player->waterlevel = 1;
    G_PlayerMovementAlerts(player, 300, 0, 0);
    assert(level.numAlertEvents == 3 && level.alertEvents[1].radius == 384);
    assert(level.alertEvents[2].type == AET_SIGHT && sense(listener, qfalse, qtrue, -1) == 1);
    player->waterlevel = 0;
    thrower.ps.eventSequence = 1;
    thrower.ps.events[0] = EV_FALL;
    thrower.ps.eventParms[0] = 48;
    G_PlayerMovementAlerts(player, 300, 0, 0);
    assert(level.numAlertEvents == 4 && level.alertEvents[3].level == AEL_SUSPICIOUS);
    for (int k = 0; k < 200; ++k) {
        level.numAlertEvents = 0;
        G_PlayerMovementAlerts(player, 300, 1, BUTTON_WALKING);
        if (level.numAlertEvents)
            assert(level.numAlertEvents == 1 && level.alertEvents[0].radius == 16);
    }
    puts("PASS independent sight, hearing, priority, occlusion, expiry, owner lifetime and danger reactions");
    return 0;
}
