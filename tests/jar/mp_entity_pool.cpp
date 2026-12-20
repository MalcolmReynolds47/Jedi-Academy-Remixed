#include "game/g_local.h"
#include <algorithm>
#include <chrono>
#include <cassert>
#include <stdexcept>
#include <cstdio>
#include <vector>
#include <sstream>
gentity_t g_entities[MAX_GENTITIES];level_locals_t level{};static gclient_t client{};static gameImport_t imports{};gameImport_t*trap=&imports;
static int located;
static void Locate(sharedEntity_t*,int n,int,playerState_t*,int){assert(n<=ENTITYNUM_WORLD);located=n;}
static void QDECL Fail(int,const char*,...){throw std::runtime_error("capacity exhausted");}
#include "../../codemp/game/g_jar_entity_pool.inc"
void G_InitGentity(gentity_t*e){e->inuse=qtrue;e->s.number=int(e-g_entities);G_RecordEntitySlot(e->s.number,qfalse);}
static void ReleaseSlot(int n,int when){g_entities[n].inuse=qfalse;g_entities[n].freetime=when;G_RecordEntitySlot(n,qtrue);}
#include "../../codemp/game/g_jar_g2_queue.inc"
#include "../../codemp/game/g_jar_client_storage.inc"
#include "../../codemp/game/g_jar_npc_storage.inc"
static std::vector<int> removals;
static void Send(int client,const char*message){assert(client==-1&&strlen(message)<512);std::istringstream in(message);std::string command;in>>command;assert(command=="kg2");int id;while(in>>id)removals.push_back(id);}
// The original two-pass search is the oracle for interleaved ordinary and
// critical spawns. Exercise word boundaries, forced reuse and map restart.
static int ReferenceSlot(int limit) {
    for (int force = 0; force <= 1; ++force) {
        for (int n = MAX_CLIENTS; n < std::min(level.num_entities, limit); ++n) {
            const auto &e = g_entities[n];
            if (!e.inuse && (force || e.freetime <= level.startTime + 2000 || level.time - e.freetime >= 1000))
                return n;
        }
        if (level.num_entities < limit) return level.num_entities;
    }
    return -1;
}

// Original Sandbox admission search for comparison with the allocator count.
static qboolean ScanForRoom(int needed) {
    int available = 0;
    for (int n = MAX_CLIENTS; n < ENTITYNUM_WORLD; ++n) {
        if (!g_entities[n].inuse && ++available >= needed) return qtrue;
    }
    return qfalse;
}

static void CheckAdmissionBoundaries() {
    const int reserve = JAR_MP_ENTITY_RESERVE + 16;
    assert(!G_HasFreeEntitySlots(1) && G_HasFreeEntitySlots(0));
    // At full capacity, release a mix of ordinary and critical slots.
    for (int i = 0; i <= reserve + 8; ++i) {
        int n = (i % 2) ? ENTITYNUM_WORLD - 1 - i / 2 : MAX_CLIENTS + i / 2;
        ReleaseSlot(n, level.time);
        for (int needed : {1, reserve, reserve + 1, reserve + 8}) {
            assert(G_HasFreeEntitySlots(needed) == ScanForRoom(needed));
            assert(bool(G_HasFreeEntitySlots(needed)) == (i + 1 >= needed));
        }
    }
    for (int i = 0; i <= reserve + 8; ++i) G_Spawn();
    assert(!G_HasFreeEntitySlots(1));
}

static void MixedAllocation() {
    const int low = MAX_CLIENTS + 99, high = low + 35;
    unsigned seed = 0x56a911u;
    for (int map = 0; map < 2; ++map) {
        memset(&level, 0, sizeof(level));
        memset(g_entities, 0, high * sizeof(g_entities[0]));
        level.gentities = g_entities;
        level.clients = &client;
        level.num_entities = MAX_CLIENTS;
        level.startTime = level.time = map * 10000;
        for (int i = 0; i < 20000; ++i) {
            seed = 1664525u * seed + 1013904223u;
            level.time += (i % 11 == 0) ? 18 : 3;
            const int n = MAX_CLIENTS + ((seed >> 9) % (high - MAX_CLIENTS));
            if ((seed & 3) == 0 && n < level.num_entities && g_entities[n].inuse) {
                ReleaseSlot(n, level.time);
                if (i % 13 == 0) G_InitGentity(&g_entities[n]); // direct native reinitialization
            } else {
                const int limit = (seed & 4) ? low : high;
                const int expected = ReferenceSlot(limit);
                gentity_t *e = G_AllocateEntity(limit);
                assert(e == (expected < 0 ? nullptr : &g_entities[expected]));
            }
        }
        int freeCount = 0;
        for (int n = MAX_CLIENTS; n < level.num_entities; ++n) {
            bool indexed = (level.freedEntitySlots[n / 32] & (1u << (n % 32))) != 0;
            assert(indexed == !g_entities[n].inuse);
            if (indexed) ++freeCount;
        }
        assert(level.freedEntityCount == freeCount);
        const int available = freeCount + ENTITYNUM_WORLD - level.num_entities;
        assert(G_HasFreeEntitySlots(available) && !G_HasFreeEntitySlots(available + 1));
    }
}

static void BenchmarkAllocation(int count, qboolean (*admit)(int) = nullptr) {
    using Clock = std::chrono::steady_clock;
    std::vector<double> samples;
    for (int trial = 0; trial < 7; ++trial) {
        memset(&level, 0, sizeof(level));
        memset(g_entities, 0, sizeof(g_entities));
        level.gentities = g_entities;
        level.clients = &client;
        level.num_entities = MAX_CLIENTS;
        level.time = 5000;
        const auto start = Clock::now();
        for (int i = 0; i < count; ++i) {
            if (admit) assert(admit(JAR_MP_ENTITY_RESERVE + 16));
            auto *entity = G_TrySpawn();
            assert(entity == &g_entities[MAX_CLIENTS + i]);
        }
        samples.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    std::sort(samples.begin(), samples.end());
    if (admit) printf("%s admission + ", admit == ScanForRoom ? "scan" : "indexed");
    printf("%d allocations: %.3f ms median (7 runs)\n", count, samples[samples.size() / 2]);
}
#include "../../codemp/game/g_jar_sound_tracker.inc"

static int retired, muted;
void G_FreeEntity(gentity_t *ent) {
    assert(ent->inuse && (ent->s.eFlags & EF_SOUNDTRACKER));
    G_UnlinkSoundTracker(ent);
    ent->inuse = qfalse;
    retired++;
}
void G_MuteSound(int slot, int channel) {
    assert(slot >= MAX_CLIENTS && slot < level.num_entities && channel == CHAN_VOICE);
    G_FreeEntity(&g_entities[slot]);
    muted++;
}

static void TrackedSounds() {
    // A retired sound slot may hold a prop, an actor or a new sound
    // belonging to a different actor by the time the Force effect ends.
    level.num_entities = ENTITYNUM_WORLD;
    const int slot = ENTITYNUM_WORLD - 2;
    auto &tracker = g_entities[slot];
    for (int id : {0, MAX_CLIENTS - 1, MAX_CLIENTS, ENTITYNUM_WORLD - 1}) {
        auto &owner = g_entities[id];
        owner.s.number = id;
        owner.client = &client;
        owner.inuse = qtrue;
        for (int c = TRACK_CHANNEL_1; c < NUM_TRACK_CHANNELS; ++c) {
            int &link = client.ps.fd.killSoundEntIndex[c - TRACK_CHANNEL_NONE];
            for (int value : {-1, 0, MAX_CLIENTS - 1, id, slot, int(ENTITYNUM_WORLD), int(ENTITYNUM_NONE)}) {
                for (int flags = 0; flags < 16; ++flags) {
                    link = value;
                    tracker.s.number = slot;
                    tracker.inuse = (flags & 1) ? qtrue : qfalse;
                    tracker.s.eFlags = (flags & 2) ? EF_SOUNDTRACKER : 0;
                    tracker.s.trickedentindex = (flags & 4) ? id : id + 1;
                    tracker.s.saberEntityNum = (flags & 8) ? c : c + 1;
                    retired = muted = 0;
                    G_MuteTrackedSound(&owner, c);
                    const bool owned = value == slot && flags == 15;
                    assert(link == 0 && retired == owned && muted == owned);
                    assert(!!tracker.inuse == (!!(flags & 1) && !owned));
                    assert(owner.inuse);
                }
            }
            tracker.inuse = qtrue;
            link = slot - 1;
            G_UnlinkSoundTracker(&tracker);
            assert(link == slot - 1);
            link = slot;
            G_UnlinkSoundTracker(&tracker);
            assert(link == 0);
            link = slot;
            retired = muted = 0;
            G_FreeOwnedSounds(&owner);
            assert(!link && !tracker.inuse && retired == 1 && muted == 0);
        }
        memset(&owner, 0, sizeof(owner));
    }
    memset(&tracker, 0, sizeof(tracker));
    level.num_entities = 0;
}


int main(int argc, char **argv){
 if (argc == 2 && !strcmp(argv[1], "--benchmark-admission")) {
    imports.LocateGameData = Locate;
    const int last = ENTITYNUM_WORLD - MAX_CLIENTS - JAR_MP_ENTITY_RESERVE - 16 + 1;
    for (int count : {1024, 4096, last}) {
        BenchmarkAllocation(count, ScanForRoom);
        BenchmarkAllocation(count, G_HasFreeEntitySlots);
    }
    return 0;
 }
 if (argc == 2 && !strcmp(argv[1], "--benchmark")) {
    imports.LocateGameData = Locate;
    for (int count : {1024, 4096, ENTITYNUM_WORLD - JAR_MP_ENTITY_RESERVE - MAX_CLIENTS})
        BenchmarkAllocation(count);
    return 0;
 }

 level.gentities=g_entities;level.clients=&client;level.num_entities=MAX_CLIENTS;level.startTime=0;level.time=5000;imports.LocateGameData=Locate;imports.Error=Fail;
 for(int n=MAX_CLIENTS;n<ENTITYNUM_WORLD-JAR_MP_ENTITY_RESERVE;++n){auto*e=G_TrySpawn();assert(e==&g_entities[n]&&e->s.number==n);}
 assert(!G_TrySpawn()&&located==ENTITYNUM_WORLD-JAR_MP_ENTITY_RESERVE);
 for(int i=0;i<JAR_MP_ENTITY_RESERVE;++i)assert(G_Spawn()==&g_entities[ENTITYNUM_WORLD-JAR_MP_ENTITY_RESERVE+i]);
 assert(!G_TrySpawn()&&level.num_entities==ENTITYNUM_WORLD&&!g_entities[ENTITYNUM_WORLD].inuse&&!g_entities[ENTITYNUM_NONE].inuse);
 CheckAdmissionBoundaries();
 bool failed=false;try{G_Spawn();}catch(const std::runtime_error&){failed=true;}assert(failed);
 ReleaseSlot(15000,level.time);assert(G_TrySpawn()==&g_entities[15000]);assert(!G_TrySpawn());
 ReleaseSlot(ENTITYNUM_WORLD-1,level.time);assert(!G_TrySpawn());assert(G_Spawn()==&g_entities[ENTITYNUM_WORLD-1]);
 assert(level.num_entities==ENTITYNUM_WORLD);
 imports.SendServerCommand=Send;for(int i=0;i<600;++i)G_KillG2Queue(12000+i);while(gG2KillNum)G_SendG2KillQueue();
 assert(removals.size()==600);for(int i=0;i<600;++i)assert(removals[i]==12000+i);
 for(int i=MAX_CLIENTS;i<ENTITYNUM_WORLD;++i){gclient_t*cl=nullptr;G_CreateFakeClient(i,&cl);assert(cl==&jarClientStorage[i]);cl->ps.clientNum=i;gNPC_t*npc=New_NPC_t(i);assert(npc==&jarNPCStorage[i]);npc->shotTime=i;}
 for(int i=MAX_CLIENTS;i<ENTITYNUM_WORLD;++i){gclient_t*cl=nullptr;G_CreateFakeClient(i,&cl);assert(cl->ps.clientNum==i&&gNPCPtrs[i]->shotTime==i);assert(New_NPC_t(i)->shotTime==0);}
 for(int i:{-1,ENTITYNUM_WORLD,ENTITYNUM_NONE,MAX_GENTITIES}){gclient_t*cl=&client;G_CreateFakeClient(i,&cl);assert(!cl&&!New_NPC_t(i));}
 MixedAllocation();
 TrackedSounds();
 puts("MP native allocation: 16384 slots, optional reserve, critical exhaustion and high-water reuse passed.");
}
