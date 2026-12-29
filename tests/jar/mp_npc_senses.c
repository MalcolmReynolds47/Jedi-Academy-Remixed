// Exercise the multiplayer alert queue and selectors with a controlled map trace.
#include "game/b_local.h"
#include "game/g_jar_jedi_bolts.h"
#include "game/g_jar_infantry.h"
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
qboolean NPC_PlayerInPlay(const gentity_t *actor)
{
    return actor && actor->s.number >= 0 && actor->s.number < level.maxclients &&
        actor->inuse && actor->client && !actor->NPC && actor->health > 0 &&
        actor->client->pers.connected == CON_CONNECTED && actor->client->sess.sessionTeam != TEAM_SPECTATOR &&
        actor->client->tempSpectate < level.time;
}
qboolean NPC_ValidEnemyFor(const gentity_t *self, const gentity_t *other)
{
    return !(other->flags & FL_NOTARGET) && self->client->playerTeam != other->client->playerTeam;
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
qboolean ShotThroughGlass(trace_t *t, gentity_t *e, vec3_t p, int mask)
{
    assert(mask == MASK_OPAQUE && t->entityNum == ENTITYNUM_WORLD);
    return qfalse;
}
static qboolean wall;
static gentity_t *blockingPlayer, *nearerPlayer;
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
    if (blockingPlayer && VectorCompare(end, NPCS.NPC->enemy->r.currentOrigin)) {
        result->fraction = .5f;
        result->entityNum = blockingPlayer->s.number;
    } else if (blockingPlayer && nearerPlayer && VectorCompare(end, blockingPlayer->r.currentOrigin)) {
        result->fraction = .5f;
        result->entityNum = nearerPlayer->s.number;
    }
}

static int sense(gentity_t *listener, qboolean sight, qboolean sound, int ignore)
{
    return G_CheckAlertEvents(listener, sight, sound, 256, 128, ignore, qtrue, AEL_MINOR);
}

// The ordinary selector excludes lastEnemy. Supply its result and use the
// real MP visibility, field of view and range checks for the former player.
static gentity_t *picked;
static qboolean campaign, autonomous, scene, running, inPVS, noticeable;
static int task = -1;
qboolean JAR_CampaignActor(const gentity_t *e) { return campaign && e == NPCS.NPC; }
qboolean JAR_MP_AutonomousNPC(const gentity_t *e) { return autonomous && e == NPCS.NPC; }
qboolean JAR_SceneActive(void) { return scene; }
qboolean NPC_Noticeable(const gentity_t *e) { return noticeable; }
static qboolean script(int id) { return running; }
static qboolean pending(sharedEntity_t *e, int id) { return id == task; }
static qboolean visibleCluster(const vec3_t a, const vec3_t b) { return inPVS; }
gentity_t *NPC_CheckEnemy(qboolean search, qboolean tooFar, qboolean set)
{
    assert(!NPCS.NPC->enemy && !tooFar && !set);
    return search ? picked : NULL;
}

void DownedSaberThink(gentity_t *hilt) { (void)hilt; }
void DeadSaberThink(gentity_t *hilt) { (void)hilt; }

// Two players shoot at a 30-unit-wide Jedi from opposite sides. Check
// the actual projectile hull and travel, with an optional blocking wall.
static void boltTrace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                      const vec3_t end, int pass, int mask, int capsule, int flags, int lod)
{
    assert((pass == 0 || pass == 1) && mask == (MASK_SHOT | CONTENTS_LIGHTSABER));
    assert(mins[0] == -maxs[0] && end[0] < start[0]);
    vec3_t travel;
    VectorSubtract(end, start, travel);
    *tr = (trace_t){0};
    tr->fraction = (15 - mins[0] - start[0]) / travel[0];
    VectorMA(start, tr->fraction, travel, tr->endpos);
    tr->entityNum = wall ? ENTITYNUM_WORLD : NPCS.NPC->s.number;
    if (fabsf(tr->endpos[1]) > 15 + maxs[1]) {
        tr->fraction = 1;
        tr->entityNum = ENTITYNUM_NONE;
    }
}

// The body and the blade share the post-block choice. Rank 1 still
// absorbs while backing up or rising, even with effective defense 0.
static void boltDefense(gentity_t *self)
{
    int *rank = &self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE];
    const int saved = *rank;
    for (int i = FORCE_LEVEL_0; i <= FORCE_LEVEL_3; ++i) {
        *rank = i;
        assert(JAR_JediAbsorbBolt(self, i) == (i == FORCE_LEVEL_1));
        const int moving = i > 0 ? i - 1 : 0;
        assert(JAR_JediAbsorbBolt(self, moving) == (i == FORCE_LEVEL_1 || i == FORCE_LEVEL_2));
        assert(*rank == i);
    }
    *rank = FORCE_LEVEL_1;
    autonomous = qfalse;
    assert(!JAR_JediAbsorbBolt(self, 0));
    autonomous = qtrue;
    campaign = qfalse;
    assert(!JAR_JediAbsorbBolt(self, 0));
    campaign = qtrue;
    self->health = 0;
    assert(!JAR_JediAbsorbBolt(self, 0));
    self->health = 100;
    self->client->ps.weapon = WP_BLASTER;
    assert(!JAR_JediAbsorbBolt(self, 0));
    self->client->ps.weapon = WP_SABER;
    *rank = saved;

    for (int seat = 0; seat < 2; ++seat) {
        gentity_t *player = &g_entities[seat];
        playerState_t *ps = &player->client->ps;
        const int weapon = ps->weapon, defense = ps->fd.forcePowerLevel[FP_SABER_DEFENSE];
        const int flags = player->r.svFlags;
        if (seat) player->r.svFlags |= SVF_BOT;
        ps->weapon = WP_SABER;
        ps->fd.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_1;
        assert(!JAR_JediAbsorbBolt(player, 0));
        assert(JAR_JediAbsorbBolt(player, 1));
        ps->weapon = weapon;
        ps->fd.forcePowerLevel[FP_SABER_DEFENSE] = defense;
        player->r.svFlags = flags;
    }
}

static void droppedGuard(gentity_t *self, gentity_t *miss, gentity_t *hit)
{
    // One party member misses a released Reborn, the other fires
    // straight at it. Guard only the hit without turning on the shooter.
    gentity_t *current = &g_entities[miss->r.ownerNum];
    self->NPC->scriptFlags |= SCF_IGNORE_ALERTS;
    self->enemy = current;
    assert(!JAR_JediTrackBolt(self, miss, 150, 256, &(jarJediBolt_t){0}));
    self->spawnflags |= JSF_AMBUSH;
    self->client->noclip = qtrue;
    assert(!JAR_JediTrackBolt(self, miss, 150, 256, &(jarJediBolt_t){0}));
    self->client->noclip = qfalse;
    self->client->ps.pm_flags |= PMF_JAR_CEILING_DROP;
    assert(!JAR_JediTrackBolt(self, hit, 170, 256, &(jarJediBolt_t){0}));
    self->client->ps.pm_flags &= ~PMF_JAR_CEILING_DROP;
    jarJediBolt_t best = {0};
    assert(JAR_JediTrackBolt(self, miss, 150, 256, &best) && !best.shot);
    assert(JAR_JediTrackBolt(self, hit, 170, 256, &best) && best.shot == hit);
    assert(!JAR_JediBoltShooter(self, hit) && self->enemy == current);
    assert(!JAR_JediFreeToChoose(self));
    self->NPC->scriptFlags |= SCF_LOCKED_ENEMY;
    assert(!JAR_JediTrackBolt(self, hit, 170, 256, &(jarJediBolt_t){0}));
    self->NPC->scriptFlags &= ~SCF_LOCKED_ENEMY;
    current->health = 0;
    assert(!JAR_JediTrackBolt(self, hit, 170, 256, &(jarJediBolt_t){0}));
    current->health = 100;
    self->enemy = NULL;
    assert(!JAR_JediTrackBolt(self, hit, 170, 256, &(jarJediBolt_t){0}));
    self->spawnflags &= ~JSF_AMBUSH;
    self->NPC->scriptFlags &= ~SCF_IGNORE_ALERTS;
}

static void boltTargets(gentity_t *self)
{
    static gentity_t bolts[2];
    imports.Trace = boltTrace;
    for (int seat = 0; seat < 2; ++seat)
    for (int reverse = 0; reverse < 2; ++reverse)
    for (int mode = 0; mode < 7; ++mode)
    {
        // Both players hold blasters. The emitted projectile determines
        // whether a shot is blockable, its speed and its collision bounds.
        for (int i = 0; i < 2; ++i) {
            gentity_t *shot = &bolts[i];
            *shot = (gentity_t){0};
            shot->s.number = MAX_CLIENTS + 10 + i;
            shot->s.eType = ET_MISSILE;
            shot->s.pos.trType = TR_LINEAR;
            shot->s.pos.trTime = level.time;
            shot->s.weapon = WP_BLASTER;
            shot->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
            shot->r.ownerNum = i ? 1-seat : seat;
            g_entities[shot->r.ownerNum].client->ps.weapon = WP_BLASTER;
            VectorSet(shot->r.currentOrigin, i ? 160 : 144, i ? 40 : -36, 20);
            VectorCopy(shot->r.currentOrigin, shot->s.pos.trBase);
            VectorSet(shot->s.pos.trDelta, -1, i ? -.25f : .25f, 0);
            VectorNormalize(shot->s.pos.trDelta);
            VectorScale(shot->s.pos.trDelta, 2300, shot->s.pos.trDelta);
        }
        if (mode == 1) bolts[0].s.pos.trDelta[1] = 0; // Clean miss.
        if (mode == 2) {
            bolts[0].s.weapon = WP_DEMP2;
            bolts[0].clipmask = MASK_SHOT;
        }
        if (mode == 3) {
            bolts[0].s.weapon = WP_BRYAR_PISTOL;
            VectorScale(bolts[0].s.pos.trDelta, 1600.0f/2300, bolts[0].s.pos.trDelta);
            VectorSet(bolts[0].r.maxs, 1.5f, 1.5f, 1.5f);
            VectorScale(bolts[0].r.maxs, -1, bolts[0].r.mins);
        }
        if (mode == 4) bolts[1].s.pos.trTime -= 25; // Still awaiting this frame's update.
        wall = mode == 5;
        if (mode == 6) {
            // Simultaneous impacts keep the lower entity number in either scan order.
            bolts[1].s.pos = bolts[0].s.pos;
            VectorCopy(bolts[1].s.pos.trBase, bolts[1].r.currentOrigin);
        }
        if (mode == 1 && !reverse) droppedGuard(self, &bolts[0], &bolts[1]);
        jarJediBolt_t best = {0};
        self->enemy = NULL;
        for (int i = 0; i < 2; ++i) {
            gentity_t *shot = &bolts[i ^ reverse];
            assert(JAR_JediTrackBolt(self, shot, VectorLength(shot->r.currentOrigin), 256, &best));
            assert(!self->enemy);
        }
        if (wall) {
            assert(!best.shot);
            continue;
        }
        assert(best.shot == &bolts[mode == 0 || mode == 6 ? 0 : 1]);
        gentity_t *owner = &g_entities[best.shot->r.ownerNum];
        assert(JAR_JediBoltShooter(self, best.shot) == owner);
        self->enemy = &g_entities[1 - owner->s.number];
        assert(!JAR_JediBoltShooter(self, best.shot));
        self->enemy->health = 0;
        assert(JAR_JediBoltShooter(self, best.shot) == owner);
        self->enemy->health = 100;
        self->enemy = NULL;
        owner->health = 0;
        assert(!JAR_JediBoltShooter(self, best.shot));
        owner->health = 100;
        owner->client->sess.sessionTeam = TEAM_SPECTATOR;
        assert(!JAR_JediBoltShooter(self, best.shot));
        owner->client->sess.sessionTeam = TEAM_FREE;
    }
    wall = qfalse;
    campaign = qfalse;
    assert(!JAR_JediTrackBolt(self, bolts, 150, 256, &(jarJediBolt_t){0}));
    campaign = qtrue;
    running = qtrue;
    assert(!JAR_JediTrackBolt(self, bolts, 150, 256, &(jarJediBolt_t){0}));
    running = qfalse;
    self->NPC->scriptFlags |= SCF_LOCKED_ENEMY;
    assert(!JAR_JediTrackBolt(self, bolts, 150, 256, &(jarJediBolt_t){0}));
    self->NPC->scriptFlags &= ~SCF_LOCKED_ENEMY;
    assert(!JAR_JediTrackBolt(&g_entities[1], bolts, 150, 256, &(jarJediBolt_t){0}));
    bolts[0].s.weapon = WP_SABER;
    assert(!JAR_JediTrackBolt(self, bolts, 150, 256, &(jarJediBolt_t){0}));
    assert(!JAR_JediLooseHilt(self, bolts));
    void (*const loose[])(gentity_t *) = {DownedSaberThink, DeadSaberThink, G_FreeEntity};
    for (int i = 0; i < ARRAY_LEN(loose); ++i) {
        bolts[0].think = loose[i];
        bolts[0].s.pos.trType = TR_GRAVITY;
        assert(JAR_JediLooseHilt(self, bolts));
        bolts[0].s.pos.trType = TR_STATIONARY;
        assert(JAR_JediLooseHilt(self, bolts));
        assert(!JAR_JediLooseHilt(&g_entities[1], bolts));
        // An inert hilt must not interrupt a scripted scene either.
        scene = qtrue;
        assert(JAR_JediLooseHilt(self, bolts));
        scene = qfalse;
        autonomous = qfalse;
        assert(!JAR_JediLooseHilt(self, bolts));
        autonomous = qtrue;
        campaign = qfalse;
        assert(!JAR_JediLooseHilt(self, bolts));
        campaign = qtrue;
        bolts[0].s.eType = ET_GENERAL;
        assert(!JAR_JediLooseHilt(self, bolts));
        bolts[0].s.eType = ET_MISSILE;
        bolts[0].s.weapon = WP_THERMAL;
        assert(!JAR_JediLooseHilt(self, bolts));
        bolts[0].s.weapon = WP_SABER;
    }
    imports.Trace = mapTrace;
}

static int acquisitions;
static qboolean controlled;
qboolean JAR_MP_ActorControlled(const gentity_t *actor) { return controlled; }
void G_SetEnemy(gentity_t *self, gentity_t *enemy)
{
    assert(self == NPCS.NPC);
    self->enemy = enemy;
    ++acquisitions;
}

// Use distinct callbacks even under linker folding.
void saberBackToOwner(gentity_t *hilt) { hilt->s.saberInFlight = qfalse; }
static void outgoing(gentity_t *hilt) { hilt->s.saberInFlight = qtrue; }

static void returningSabers(gentity_t *self)
{
    gentity_t *hilt = &g_entities[MAX_CLIENTS + 1];
    hilt->inuse = qtrue;
    hilt->s.number = MAX_CLIENTS + 1;
    hilt->s.weapon = WP_SABER;
    hilt->s.eType = ET_GENERAL;
    hilt->s.pos.trType = TR_LINEAR;
    hilt->think = saberBackToOwner;
    VectorSet(self->r.mins, -15, -15, -24);
    VectorSet(self->r.maxs, 15, 15, 40);
    for (int seat = 0; seat < 2; ++seat) {
        gentity_t *owner = &g_entities[seat];
        playerState_t *ps = &owner->client->ps;
        saberInfo_t *saber = &owner->client->saber[0];
        hilt->parent = owner;
        hilt->r.ownerNum = seat;
        ps->weapon = WP_SABER;
        ps->fd.forcePowerLevel[FP_SABER_OFFENSE] = 2;
        ps->saberInFlight = qtrue;
        ps->saberEntityNum = hilt->s.number;
        saber->numBlades = 1;
        saber->blade[0].lengthMax = 40;
        saber->blade[0].radius = 3;
        VectorSet(hilt->s.pos.trDelta, -800, 0, 0);
        for (int spin = 0; spin <= 1; ++spin) {
            saber->saberFlags = spin ? SFL_RETURN_DAMAGE : 0;
            hilt->s.saberInFlight = spin;
            // The same hilt can pass within the 30/50-unit damage
            // radius, graze with a blade, or miss the entire defender.
            for (int y = 0; y <= 200; ++y) {
                VectorSet(hilt->r.currentOrigin, 100, y, 0);
                VectorSet(hilt->pos1, -220, y, 0);
                const qboolean miss = JAR_JediReturnMisses(self, owner, hilt, 50);
                if (y <= 60) assert(!miss);
                if (y >= 130) assert(miss);
            }
        }

        // The nearest point can be the hand. Motion down that lane
        // is not lateral drift toward the Jedi standing beyond it.
        for (int side = -1; side <= 1; side += 2) {
            VectorSet(hilt->r.currentOrigin, side * 150, 204, 9);
            VectorSet(hilt->pos1, side * 142, 22, 23);
            VectorSet(hilt->s.pos.trDelta, -side * 26, -597, 46);
            assert(JAR_JediReturnMisses(self, owner, hilt, 50));
            self->client->ps.velocity[0] = side * 175;
            assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
            self->client->ps.velocity[0] = 0;
            ps->velocity[0] = -side * 175;
            assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
            ps->velocity[0] = 0;
            hilt->s.pos.trDelta[0] = -side * 360;
            assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        }
        VectorSet(hilt->s.pos.trDelta, -800, 0, 0);
        VectorSet(hilt->r.currentOrigin, 100, 140, 0);
        VectorSet(hilt->pos1, -220, 140, 0);
        assert(JAR_JediReturnMisses(self, owner, hilt, 50));
        // A second player can recall a saber beside a landed Reborn.
        // Keep real interceptions, including when that player is the target.
        self->NPC->scriptFlags |= SCF_IGNORE_ALERTS;
        self->spawnflags |= JSF_AMBUSH;
        for (int focus = 0; focus < 2; ++focus) {
            self->enemy = &g_entities[focus];
            self->client->ps.pm_flags |= PMF_JAR_CEILING_DROP;
            assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
            self->client->ps.pm_flags &= ~PMF_JAR_CEILING_DROP;
            assert(JAR_JediReturnMisses(self, owner, hilt, 50));
            hilt->pos1[1] = -180;
            assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
            hilt->pos1[1] = 140;
            assert(self->enemy == &g_entities[focus] && !JAR_JediFreeToChoose(self));
        }
        self->enemy = NULL;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        self->spawnflags &= ~JSF_AMBUSH;
        self->NPC->scriptFlags &= ~SCF_IGNORE_ALERTS;

        // Preserve a sampled blade close to the defender even if
        // the model's emitter is well outside the usual grip.
        saber->blade[0].storageTime = level.time;
        VectorSet(saber->blade[0].muzzlePoint, 20, 30, 0);
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        saber->blade[0].storageTime = level.time - 101;
        assert(JAR_JediReturnMisses(self, owner, hilt, 50));
        saber->numBlades = 2;
        saber->blade[1].lengthMax = 160;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        ps->saberHolstered = 1; // Secondary staff blade off.
        assert(JAR_JediReturnMisses(self, owner, hilt, 50));
        ps->saberHolstered = 0;
        saber->numBlades = 1;
        self->r.maxs[1] = 110;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        self->r.maxs[1] = 15;

        // Either combatant can move into range. The return may still
        // be on its previous heading until the next steering update.
        ps->velocity[1] = -240;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        ps->velocity[1] = 0;
        self->client->ps.velocity[1] = 240;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        self->client->ps.velocity[1] = 0;
        hilt->s.pos.trDelta[1] = -600;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        hilt->s.pos.trDelta[1] = 0;
        hilt->pos1[1] = -180;
        ps->saberAttackWound = level.time + 100;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        ps->saberAttackWound = 0;
        owner->health = 0;
        assert(JAR_JediReturnMisses(self, owner, hilt, 50));
        owner->health = 100;
        VectorSet(hilt->pos1, 90, 130, 0);
        assert(JAR_JediReturnMisses(self, owner, hilt, 50)); // Already caught.

        hilt->pos1[0] = -220;
        hilt->think = outgoing;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        hilt->think = saberBackToOwner;
        assert(!JAR_JediReturnMisses(&g_entities[1-seat], owner, hilt, 50));
        hilt->parent = &g_entities[1-seat];
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        hilt->parent = owner;
        owner->r.svFlags |= SVF_BOT;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        owner->r.svFlags &= ~SVF_BOT;
        owner->NPC = self->NPC;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        owner->NPC = NULL;
        campaign = qfalse;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        campaign = qtrue;
        running = qtrue;
        assert(!JAR_JediReturnMisses(self, owner, hilt, 50));
        running = qfalse;
        assert(JAR_JediReturnMisses(self, owner, hilt, 50));
        ps->saberInFlight = qfalse;
        ps->saberEntityNum = 0;
    }
    VectorClear(self->r.mins);
    VectorClear(self->r.maxs);
    *hilt = (gentity_t){0};
}

static void beamTargets(gentity_t *self)
{
    for (int seat = 0; seat < 2; ++seat) {
        gentity_t *shooter = &g_entities[seat], *other = &g_entities[1-seat];
        shooter->client->ps.weapon = seat ? WP_BLASTER : WP_DISRUPTOR;
        shooter->s.weapon = shooter->client->ps.weapon;
        self->enemy = NULL;
        acquisitions = 0;
        JAR_JediDefendedBeam(self, shooter);
        assert(self->enemy == shooter && acquisitions == 1);
        JAR_JediDefendedBeam(self, other);
        assert(self->enemy == shooter && acquisitions == 1);
        shooter->health = 0;
        JAR_JediDefendedBeam(self, other);
        assert(self->enemy == other && acquisitions == 2);
        shooter->health = 100;

        self->enemy = NULL;
        JAR_JediDefendedBeam(other, shooter); // Player defending against another player.
        campaign = qfalse;
        JAR_JediDefendedBeam(self, shooter);
        campaign = qtrue;
        scene = qtrue;
        JAR_JediDefendedBeam(self, shooter);
        scene = qfalse;
        running = qtrue;
        JAR_JediDefendedBeam(self, shooter);
        running = qfalse;
        controlled = qtrue;
        JAR_JediDefendedBeam(self, shooter);
        controlled = qfalse;
        self->NPC->scriptFlags |= SCF_LOCKED_ENEMY;
        JAR_JediDefendedBeam(self, shooter);
        self->NPC->scriptFlags &= ~SCF_LOCKED_ENEMY;
        self->client->playerTeam = NPCTEAM_PLAYER;
        JAR_JediDefendedBeam(self, shooter);
        self->client->playerTeam = NPCTEAM_ENEMY;
        shooter->r.svFlags |= SVF_BOT;
        JAR_JediDefendedBeam(self, shooter);
        shooter->r.svFlags &= ~SVF_BOT;
        shooter->client->ps.m_iVehicleNum = MAX_CLIENTS + 1;
        JAR_JediDefendedBeam(self, shooter);
        shooter->client->ps.m_iVehicleNum = 0;
        shooter->flags |= FL_NOTARGET;
        JAR_JediDefendedBeam(self, shooter);
        shooter->flags &= ~FL_NOTARGET;
        shooter->client->sess.sessionTeam = TEAM_SPECTATOR;
        JAR_JediDefendedBeam(self, shooter);
        shooter->client->sess.sessionTeam = TEAM_FREE;
        assert(!self->enemy && acquisitions == 2);
    }
}

// The current opponent is on the right and another player shoots from
// the left. A third, closer player may be hidden or behind the defender.
static void returnTargets(gentity_t *self)
{
    const vec3_t forward = {1, 0, 0};
    gentity_t shot = {0};
    shot.s.eType = ET_MISSILE;
    shot.s.pos.trType = TR_LINEAR;
    shot.s.weapon = WP_BLASTER;
    shot.clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
    VectorSet(shot.r.currentOrigin, 18, -10, 16);
    const int defense = self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE];
    self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
    self->client->ps.saberEntityNum = MAX_CLIENTS + 1;
    for (int seat = 0; seat < 3; ++seat) {
        gentity_t *shooter = &g_entities[seat], *current = &g_entities[(seat+1)%3];
        gentity_t *other = &g_entities[(seat+2)%3];
        shot.r.ownerNum = seat;
        shot.parent = shooter;
        self->enemy = current;
        VectorSet(shooter->r.currentOrigin, 315, -182, 0);
        VectorSet(current->r.currentOrigin, 420, 242, 0);
        VectorSet(other->r.currentOrigin, 120, 0, 0);
        int stays = 0;
        for (unsigned i = 0; i < 64; ++i) {
            const int seed = (int)(i * 2654435761u);
            Rand_Init(seed);
            const int keep = Q_irand(0, 3);
            if (keep) ++stays;
            Rand_Init(seed);
            assert(JAR_JediReturnTarget(self, &shot, forward) == (keep ? current : other));
            other->client->ps.powerups[PW_CLOAKED] = level.time + 100;
            Rand_Init(seed);
            assert(JAR_JediReturnTarget(self, &shot, forward) == (keep ? current : shooter));
            other->client->ps.powerups[PW_CLOAKED] = 0;
            other->r.currentOrigin[0] = -120;
            Rand_Init(seed);
            assert(JAR_JediReturnTarget(self, &shot, forward) == (keep ? current : shooter));
            other->r.currentOrigin[0] = 120;
            assert(self->enemy == current && shot.r.ownerNum == seat);
        }
        assert(stays > 0 && stays < 64);
        // Rank two rolls for an aimed return before choosing the enemy.
        // A miss consumes just one roll and preserves the broad deflection.
        self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_2;
        int aimed = 0, alternate = 0;
        for (unsigned i = 0; i < 64; ++i) {
            const int seed = (int)(i * 2654435761u);
            Rand_Init(seed);
            const int allow = !Q_irand(0, 3);
            const int keep = allow && Q_irand(0, 3);
            const int nextRoll = Q_irand(0, 16383);
            aimed += allow;
            alternate += allow && !keep;
            Rand_Init(seed);
            assert(JAR_JediReturnTarget(self, &shot, forward) == (!allow ? NULL : keep ? current : other));
            assert(Q_irand(0, 16383) == nextRoll);
            assert(self->enemy == current && shot.r.ownerNum == seat);
        }
        assert(alternate > 0 && alternate < aimed && aimed < 64);
        // SP checks where the bolt met the saber, ignoring pitch and
        // contact height. A rejected return must leave the next roll alone.
        Rand_Init(73);
        const int next = Q_irand(0, 16383);
        Rand_Init(73);
        self->client->ps.viewangles[PITCH] = 30;
        VectorSet(shot.r.currentOrigin, -18, 0, 16);
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        VectorSet(shot.r.currentOrigin, 0, 0, 32);
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        assert(Q_irand(0, 16383) == next);
        self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
        for (int side = -1; side <= 1; side += 2) {
            VectorSet(shot.r.currentOrigin, 0, side * 20, 16);
            assert(!JAR_JediReturnTarget(self, &shot, forward));
            // At radius 20, forward distance 4 is exactly the 0.2 cutoff.
            VectorSet(shot.r.currentOrigin, 4, side * sqrtf(384.0f), -32);
            assert(!JAR_JediReturnTarget(self, &shot, forward));
            shot.r.currentOrigin[0] = 4.01f;
            assert(JAR_JediReturnTarget(self, &shot, forward));
        }
        self->client->ps.viewangles[PITCH] = 0;
        VectorSet(shot.r.currentOrigin, 18, -10, 16);

        shot.s.weapon = WP_DEMP2;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        shot.s.weapon = WP_BLASTER;
        shot.clipmask &= ~CONTENTS_LIGHTSABER;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        shot.clipmask |= CONTENTS_LIGHTSABER;
        shot.parent = other;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        shot.parent = shooter;
        shooter->client->ps.duelInProgress = qtrue;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        shooter->client->ps.duelInProgress = qfalse;
        wall = qtrue;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        wall = qfalse;
        // A ceiling guard ignores alerts even after dropping. An actual
        // block can answer the current enemy without picking a new one.
        self->NPC->scriptFlags |= SCF_IGNORE_ALERTS;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        self->spawnflags |= JSF_AMBUSH;
        self->client->noclip = qtrue;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        self->client->noclip = qfalse;
        assert(!JAR_JediFreeToChoose(self));
        for (int i = 0; i < 12; ++i)
            assert(JAR_JediReturnTarget(self, &shot, forward) == current);
        assert(self->enemy == current && shot.r.ownerNum == seat);
        blockingPlayer = shooter;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        blockingPlayer = NULL;
        self->NPC->scriptFlags |= SCF_LOCKED_ENEMY;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        self->NPC->scriptFlags &= ~SCF_LOCKED_ENEMY;
        self->client->NPC_class = CLASS_KYLE;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        self->client->NPC_class = CLASS_REBORN;
        self->spawnflags &= ~JSF_AMBUSH;
        self->NPC->scriptFlags &= ~SCF_IGNORE_ALERTS;
        current->health = 0;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        current->health = 100;
        shooter->client->pers.connected = CON_DISCONNECTED;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        shooter->client->pers.connected = CON_CONNECTED;
        self->client->ps.saberInFlight = qtrue;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        self->client->ps.saberInFlight = qfalse;
        running = qtrue;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        running = qfalse;
        campaign = qfalse;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        campaign = qtrue;
        assert(!JAR_JediReturnTarget(shooter, &shot, forward));
    }
    // A fourth player steps halfway between the Jedi and the current
    // opponent. Keep the original focus even when the shooter steps in.
    g_entities[3].inuse = qtrue;
    for (int seat = 0; seat < 4; ++seat) {
        gentity_t *front = &g_entities[seat], *current = &g_entities[(seat+1)%4];
        gentity_t *shooter = &g_entities[(seat+2)%4], *other = &g_entities[(seat+3)%4];
        self->enemy = current;
        blockingPlayer = front;
        VectorSet(current->r.currentOrigin, 320, 320, 0);
        VectorSet(front->r.currentOrigin, 160, 160, 0);
        VectorSet(shooter->r.currentOrigin, 540, 0, 0);
        VectorSet(other->r.currentOrigin, 620, -460, 0);
        shot.r.ownerNum = seat;
        shot.parent = front;
        assert(JAR_JediReturnTarget(self, &shot, forward) == front);
        shot.r.ownerNum = shooter->s.number;
        shot.parent = shooter;
        assert(JAR_JediReturnTarget(self, &shot, forward) == front);
        wall = qtrue; // The front player's own center is behind cover.
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        wall = qfalse;
        front->client->ps.powerups[PW_CLOAKED] = level.time + 1;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        front->client->ps.powerups[PW_CLOAKED] = 0;
        front->health = 0;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        front->health = 100;
        // The alternate roll can still pick a closer player off to one side.
        VectorSet(other->r.currentOrigin, 110, -90, 0);
        for (unsigned i = 0; i < 64; ++i) {
            const int seed = (int)(i * 2654435761u);
            Rand_Init(seed);
            const int keep = Q_irand(0, 3);
            Rand_Init(seed);
            assert(JAR_JediReturnTarget(self, &shot, forward) == (keep ? front : other));
            assert(self->enemy == current && shot.r.ownerNum == shooter->s.number);
        }
        // A staggered pair can block two different centerlines. The first
        // player covers the enemy, the second covers the first player's center.
        VectorSet(current->r.currentOrigin, 500, 0, 0);
        VectorSet(front->r.currentOrigin, 220, 14, 0);
        VectorSet(other->r.currentOrigin, 110, 20, 0);
        VectorSet(shooter->r.currentOrigin, 380, -300, 0);
        nearerPlayer = other;
        assert(JAR_JediReturnTarget(self, &shot, forward) == other);
        assert(self->enemy == current && shot.r.ownerNum == shooter->s.number);
        other->client->ps.powerups[PW_CLOAKED] = level.time + 1;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        other->client->ps.powerups[PW_CLOAKED] = 0;
        // Even conflicting traces cannot turn the guard into an endless search.
        nearerPlayer = current;
        traces = 0;
        assert(!JAR_JediReturnTarget(self, &shot, forward));
        assert(traces == level.maxclients);
        nearerPlayer = NULL;
    }
    blockingPlayer = NULL;
    g_entities[3].inuse = qfalse;
    for (int i = 0; i < 4; ++i) {
        VectorSet(g_entities[i].r.currentOrigin, 120, 0, 0);
    }
    self->client->ps.saberEntityNum = 0;
    self->client->ps.fd.forcePowerLevel[FP_SABER_DEFENSE] = defense;
    self->enemy = NULL;
}

static void trooperBolts(void)
{
    static gclient_t client;
    static gNPC_t ai;
    gentity_t actor = {0};
    actor.client = &client;
    actor.NPC = &ai;
    actor.s.weapon = WP_BLASTER;
    client.playerTeam = NPCTEAM_ENEMY;
    client.NPC_class = CLASS_STORMTROOPER;
    NPCS.NPC = &actor;
    campaign = autonomous = qtrue;
    scene = qfalse;
    jarTrooperBolt_t bolt;
    ai.currentAim = 5;
    for (int skill = 0; skill < 3; ++skill) {
        const int damage[] = {6, 12, 16};
        assert(NPC_TrooperBolt(&actor, qfalse, skill, &bolt));
        assert(bolt.damage == damage[skill] && bolt.speed == (skill == 2 ? 1610 : 1150));
        assert(bolt.spread == 0.75f);
    }
    client.NPC_class = CLASS_SWAMPTROOPER;
    ai.currentAim = -30;
    assert(NPC_TrooperBolt(&actor, qfalse, 1, &bolt) && bolt.spread == 9.5f);
    client.ps.fd.forcePowersActive = 1 << FP_SEE;
    client.ps.fd.forcePowerLevel[FP_SEE] = FORCE_LEVEL_2;
    assert(NPC_TrooperBolt(&actor, qfalse, 1, &bolt) && !bolt.spread);
    assert(!NPC_TrooperBolt(&actor, qtrue, 1, &bolt));
    campaign = qfalse;
    assert(!NPC_TrooperBolt(&actor, qfalse, 1, &bolt));
    campaign = qtrue;
    autonomous = qfalse;
    assert(!NPC_TrooperBolt(&actor, qfalse, 1, &bolt));
    autonomous = scene = qtrue;
    assert(!NPC_TrooperBolt(&actor, qfalse, 1, &bolt));
    scene = qfalse;
    ai.scriptFlags = SCF_FIRE_WEAPON_NO_ANIM;
    assert(!NPC_TrooperBolt(&actor, qfalse, 1, &bolt));
    ai.scriptFlags = 0;
    client.NPC_class = CLASS_BOBAFETT;
    assert(!NPC_TrooperBolt(&actor, qfalse, 1, &bolt));
    NPCS.NPC = NULL;
}

static void hazardCannon(void)
{
    static gclient_t client;
    static gNPC_t ai;
    gentity_t actor = {0};
    actor.client = &client;
    actor.NPC = &ai;
    client.playerTeam = NPCTEAM_ENEMY;
    client.NPC_class = CLASS_HAZARD_TROOPER;
    actor.s.weapon = client.ps.weapon = WP_CONCUSSION;
    NPCS.NPC = &actor;
    campaign = autonomous = qtrue;
    scene = qfalse;
    ai.shotTime = level.time + 570;
    assert(NPC_HazardInterval(&actor, 0) == 2300);
    assert(NPC_HazardInterval(&actor, 1) == 1800);
    assert(NPC_HazardInterval(&actor, 2) == 1200);
    assert(!ai.burstSpacing && ai.shotTime == level.time + 570);
    int damage = 75;
    float spread = 0;
    for (int skill = 0; skill < 3; ++skill) {
        const int expected[] = {15, 30, 50};
        ai.currentAim = skill * 3;
        assert(NPC_HazardBallistics(&actor, skill, &damage, &spread));
        assert(damage == expected[skill] && fabsf(spread - (2.2f - skill * 0.75f)) < 0.001f);
    }
    ai.scriptFlags = SCF_ALT_FIRE;
    assert(!NPC_HazardInterval(&actor, 0));
    damage = 75;
    spread = 0;
    assert(!NPC_HazardBallistics(&actor, 0, &damage, &spread) && damage == 75 && spread == 0);
    ai.scriptFlags = SCF_FIRE_WEAPON;
    assert(!NPC_HazardInterval(&actor, 0));
    ai.scriptFlags = 0;
    ai.controlledTime = level.time + 1;
    assert(!NPC_HazardInterval(&actor, 0));
    ai.controlledTime = 0;
    scene = qtrue;
    assert(!NPC_HazardInterval(&actor, 0));
    scene = campaign = qfalse;
    assert(!NPC_HazardInterval(&actor, 0));
    campaign = qtrue;
    autonomous = qfalse;
    assert(!NPC_HazardInterval(&actor, 0));
    autonomous = qtrue;
    client.ps.weapon = WP_BLASTER;
    assert(!NPC_HazardInterval(&actor, 0));
    client.ps.weapon = WP_CONCUSSION;
    client.NPC_class = CLASS_STORMTROOPER;
    assert(!NPC_HazardInterval(&actor, 0));
    assert(!NPC_HazardBallistics(&actor, 0, &damage, &spread));
    NPCS.NPC = NULL;
}

static void rocketTrooper(void)
{
    static gclient_t client;
    static gNPC_t ai;
    gentity_t actor = {0};
    actor.client = &client;
    actor.NPC = &ai;
    client.playerTeam = NPCTEAM_ENEMY;
    client.NPC_class = CLASS_ROCKETTROOPER;
    actor.s.weapon = client.ps.weapon = WP_ROCKET_LAUNCHER;
    NPCS.NPC = &actor;
    campaign = autonomous = qtrue;
    scene = qfalse;
    for (int skill = 0; skill < 3; ++skill) {
        assert(NPC_RocketTrooperDamage(&actor, qfalse, skill, 100) == (skill + 1) * 20);
        assert(NPC_RocketTrooperDamage(&actor, qtrue, skill, 100) == 100);
    }
    campaign = qfalse;
    assert(NPC_RocketTrooperDamage(&actor, qfalse, 0, 100) == 100);
    campaign = qtrue;
    autonomous = qfalse;
    assert(NPC_RocketTrooperDamage(&actor, qfalse, 0, 100) == 100);
    autonomous = qtrue;
    ai.scriptFlags = SCF_ALT_FIRE;
    assert(NPC_RocketTrooperDamage(&actor, qfalse, 0, 100) == 100);
    ai.scriptFlags = SCF_FIRE_WEAPON_NO_ANIM;
    assert(NPC_RocketTrooperDamage(&actor, qfalse, 0, 100) == 100);
    ai.scriptFlags = 0;
    client.NPC_class = CLASS_BOBAFETT;
    assert(NPC_RocketTrooperDamage(&actor, qfalse, 0, 100) == 100);
    NPCS.NPC = NULL;
}

static void flechetteTrooper(void)
{
    static gclient_t client;
    static gNPC_t ai;
    gentity_t actor = {0};
    const jarFlechetteVolley_t standard = { 5, 3500, 12, 5, 8, qtrue };
    actor.client = &client;
    actor.NPC = &ai;
    client.playerTeam = NPCTEAM_ENEMY;
    client.NPC_class = CLASS_STORMTROOPER;
    actor.s.weapon = client.ps.weapon = WP_FLECHETTE;
    NPCS.NPC = &actor;
    campaign = autonomous = qtrue;
    scene = qfalse;

    jarFlechetteVolley_t volley = NPC_FlechetteVolley(&actor, qfalse, standard);
    assert(volley.shots == 6 && volley.speed == 1750 && volley.damage == 11);
    assert(volley.minBounces == 1 && volley.maxBounces == 2 && !volley.accurateFirst);
    volley = NPC_FlechetteVolley(&actor, qtrue, standard);
    assert(volley.shots == 5 && volley.speed == 3500 && volley.damage == 12);
    assert(volley.minBounces == 5 && volley.maxBounces == 8 && volley.accurateFirst);
    campaign = qfalse;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    campaign = qtrue;
    autonomous = qfalse;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    autonomous = qtrue;
    ai.scriptFlags = SCF_ALT_FIRE;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    ai.scriptFlags = SCF_FIRE_WEAPON;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    ai.scriptFlags = 0;
    client.playerTeam = NPCTEAM_PLAYER;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    client.playerTeam = NPCTEAM_ENEMY;
    client.ps.weapon = WP_BLASTER;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    client.ps.weapon = WP_FLECHETTE;
    client.NPC_class = CLASS_BOBAFETT;
    assert(NPC_FlechetteVolley(&actor, qfalse, standard).shots == 5);
    NPCS.NPC = NULL;
}

static void reconsider(void)
{
    static gclient_t clients[5];
    static gNPC_t info;
    gentity_t *self = &g_entities[MAX_CLIENTS];
    imports.InPVS = visibleCluster;
    imports.ICARUS_IsRunning = script;
    imports.ICARUS_TaskIDPending = pending;
    level.maxclients = 4;
    level.time = 10000;
    memset(self, 0, sizeof(*self));
    self->inuse = qtrue;
    self->client = NPCS.client = &clients[4];
    self->NPC = NPCS.NPCInfo = &info;
    NPCS.NPC = self;
    self->s.number = MAX_CLIENTS;
    self->health = 100;
    self->client->ps.weapon = WP_SABER;
    self->client->NPC_class = CLASS_REBORN;
    self->client->playerTeam = NPCTEAM_ENEMY;
    self->client->enemyTeam = NPCTEAM_PLAYER;
    info.scriptFlags = SCF_LOOK_FOR_ENEMIES;
    info.stats.visrange = 512;
    info.stats.hfov = info.stats.vfov = 60;
    campaign = autonomous = noticeable = inPVS = qtrue;
    for (int a = 0; a < 3; ++a)
    for (int b = 0; b < 3; ++b)
    {
        if (a == b) continue;
        for (int i = 0; i < 4; ++i)
        {
            gentity_t *player = &g_entities[i];
            memset(player, 0, sizeof(*player));
            player->s.eType = ET_PLAYER;
            player->s.number = i;
            player->client = &clients[i];
            memset(player->client, 0, sizeof(*player->client));
            player->client->pers.connected = CON_CONNECTED;
            player->client->playerTeam = NPCTEAM_PLAYER;
            player->inuse = i < 3;
            player->health = 100;
            VectorSet(player->r.currentOrigin, 120, 0, 0);
        }
        if (a == 0 && b == 1) {
            returnTargets(self);
            boltDefense(self);
            boltTargets(self);
            returningSabers(self);
            beamTargets(self);
        }
        gentity_t *current = self->enemy = &g_entities[a];
        gentity_t *previous = self->lastEnemy = &g_entities[b];
        const int before = traces;
        picked = current;
        assert(JAR_JediRecheckOpponent() == current);
        picked = &g_entities[3 - a - b];
        assert(JAR_JediRecheckOpponent() == picked && before == traces);

        // Another player is a little closer but did not reveal the ambush.
        // Keep the observer during the fall, then resume normal selection.
        self->spawnflags |= JSF_AMBUSH;
        info.scriptFlags |= SCF_IGNORE_ALERTS;
        self->client->ps.pm_flags |= PMF_JAR_CEILING_DROP;
        VectorSet(current->r.currentOrigin, 535, 0, 0);
        VectorSet(picked->r.currentOrigin, 490, 0, 0);
        assert(JAR_JediRecheckOpponent() == current);
        assert(self->enemy == current && self->lastEnemy == previous);
        picked->client->ps.eFlags = EF_FIRING;
        assert(JAR_JediRecheckOpponent() == picked);
        picked->client->ps.eFlags = 0;
        picked->client->ps.saberInFlight = qtrue;
        assert(JAR_JediRecheckOpponent() == picked);
        picked->client->ps.saberInFlight = qfalse;
        picked->client->ps.fd.forcePowersActive = 1 << FP_LIGHTNING;
        assert(JAR_JediRecheckOpponent() == picked);
        picked->client->ps.fd.forcePowersActive = 0;
        picked->r.currentOrigin[0] = 384;
        assert(JAR_JediRecheckOpponent() == picked);
        picked->r.currentOrigin[0] = 490;
        current->health = 0;
        assert(JAR_JediRecheckOpponent() == picked);
        current->health = 100;
        current->client->pers.connected = CON_DISCONNECTED;
        assert(JAR_JediRecheckOpponent() == picked);
        current->client->pers.connected = CON_CONNECTED;
        wall = qtrue;
        assert(JAR_JediRecheckOpponent() == picked);
        wall = qfalse;
        campaign = qfalse;
        assert(JAR_JediRecheckOpponent() == picked);
        campaign = qtrue;
        running = qtrue;
        assert(JAR_JediRecheckOpponent() == picked);
        running = qfalse;
        self->client->ps.pm_flags &= ~PMF_JAR_CEILING_DROP;
        assert(JAR_JediRecheckOpponent() == picked);
        self->spawnflags &= ~JSF_AMBUSH;
        info.scriptFlags &= ~SCF_IGNORE_ALERTS;
        current->r.currentOrigin[0] = picked->r.currentOrigin[0] = 120;

        // The original player is now the only candidate. Losing the
        // current opponent must not permanently suppress the other seat.
        picked->inuse = qfalse;
        picked = NULL;
        current->s.eFlags = EF_NODRAW;
        assert(JAR_JediRecheckOpponent() == previous);
        current->s.eFlags = 0;
        current->client->sess.sessionTeam = TEAM_SPECTATOR;
        assert(JAR_JediRecheckOpponent() == previous);
        current->client->sess.sessionTeam = TEAM_FREE;
        current->health = 0;
        current->enemy = self;
        assert(JAR_JediRecheckOpponent() == previous);
        current->inuse = qfalse;
        current->client->pers.connected = CON_DISCONNECTED;
        assert(JAR_JediRecheckOpponent() == previous);
        assert(self->enemy == current && self->lastEnemy == previous);

        current->r.svFlags = SVF_BOT;
        assert(!JAR_JediRecheckOpponent());
        current->r.svFlags = 0;
        wall = qtrue;
        assert(!JAR_JediRecheckOpponent());
        wall = qfalse;
        previous->r.currentOrigin[0] = -120;
        assert(!JAR_JediRecheckOpponent());
        previous->r.currentOrigin[0] = 580;
        assert(!JAR_JediRecheckOpponent());
        previous->r.currentOrigin[0] = 120;
        previous->health = 0;
        assert(!JAR_JediRecheckOpponent());
        previous->health = 100;
        previous->client->sess.sessionTeam = TEAM_SPECTATOR;
        assert(!JAR_JediRecheckOpponent());
        previous->client->sess.sessionTeam = TEAM_FREE;
        previous->client->hiddenDist = 48;
        assert(!JAR_JediRecheckOpponent());
        previous->client->hiddenDist = 0;
        previous->r.svFlags = SVF_BOT;
        assert(!JAR_JediRecheckOpponent());
        previous->r.svFlags = 0;
        previous->s.eFlags = EF_NODRAW;
        assert(!JAR_JediRecheckOpponent());
        previous->s.eFlags = 0;
        previous->flags = FL_NOTARGET;
        assert(!JAR_JediRecheckOpponent());
        previous->flags = FL_DONT_SHOOT;
        assert(!JAR_JediRecheckOpponent());
        previous->flags = 0;
    }
    qboolean *positive[] = { &campaign, &autonomous, &noticeable, &inPVS };
    for (int i = 0; i < ARRAY_LEN(positive); ++i)
    {
        *positive[i] = qfalse;
        assert(!JAR_JediRecheckOpponent());
        *positive[i] = qtrue;
    }
    scene = qtrue;
    assert(!JAR_JediRecheckOpponent());
    scene = qfalse;
    self->client->enemyTeam = NPCTEAM_NEUTRAL;
    assert(!JAR_JediRecheckOpponent());
    self->client->enemyTeam = NPCTEAM_PLAYER;
    self->client->playerTeam = NPCTEAM_PLAYER;
    assert(!JAR_JediRecheckOpponent());
    self->client->playerTeam = NPCTEAM_ENEMY;
    self->client->ps.weapon = WP_BLASTER;
    assert(!JAR_JediRecheckOpponent());
    self->client->ps.weapon = WP_SABER;
    info.behaviorState = BS_CINEMATIC;
    assert(!JAR_JediRecheckOpponent());
    info.behaviorState = BS_DEFAULT;
    running = qtrue;
    assert(!JAR_JediRecheckOpponent());
    running = qfalse;
    task = TID_MOVE_NAV;
    assert(!JAR_JediRecheckOpponent());
    task = -1;
    info.confusionTime = level.time + 1;
    assert(!JAR_JediRecheckOpponent());
    info.confusionTime = 0;
    info.scriptFlags |= SCF_LOCKED_ENEMY;
    assert(!JAR_JediRecheckOpponent());
    info.scriptFlags &= ~SCF_LOCKED_ENEMY;
    info.scriptFlags |= SCF_IGNORE_ALERTS;
    assert(!JAR_JediRecheckOpponent());
    info.scriptFlags &= ~SCF_IGNORE_ALERTS;
    info.surrenderTime = level.time + 1;
    assert(!JAR_JediRecheckOpponent());
    info.surrenderTime = 0;
    assert(JAR_JediRecheckOpponent() == self->lastEnemy);
    self->enemy = self->lastEnemy;
    assert(!JAR_JediRecheckOpponent());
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
    level.maxclients = 4;
    player->s.number = 1;
    thrower.pers.connected = CON_CONNECTED;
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
    trooperBolts();
    hazardCannon();
    rocketTrooper();
    flechetteTrooper();
    reconsider();
    puts("PASS sight, hearing, priority, occlusion, expiry, danger reactions and co-op Jedi target recovery");
    return 0;
}
