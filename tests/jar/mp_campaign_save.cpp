// SPDX-License-Identifier: GPL-2.0-only
#include "test_support.h"
#include "../../codemp/server/jar_campaign_host.h"
#include <algorithm>
#include <map>
#include <vector>

// In-memory equivalent of the game's sequential file API. No installed
// maps, profile directories or game binaries are used by this test.
using fileHandle_t = int;
enum fsMode_t { FS_READ, FS_WRITE };
using Bytes = std::vector<unsigned char>;
using Disk = std::map<std::string, Bytes>;
struct MemoryFS {
    enum Fault { None, Full, Short, Mismatch, IncompleteRead, Unavailable };
    Disk disk;
    std::string open, target;
    size_t offset = 0, readAfter = 0;
    fsMode_t mode = FS_READ;
    Fault fault = None;
    int remaining = 0;
    void Fail(const std::string &file, Fault f, int count = 1, size_t after = 0) {
        target = file;
        fault = f;
        remaining = count;
        readAfter = after;
    }
    bool Hit(Fault f) {
        if (fault != f || open != target) return false;
        if (!--remaining) fault = None;
        return true;
    }
    int FS_Open(const char *name, fileHandle_t *fd, fsMode_t access) {
        CHECK(open.empty() && fd && !*fd);
        CHECK(std::string(name).find("campaign/slot-") == 0);
        if (access == FS_READ && !disk.count(name)) return -1;
        open = name;
        if (Hit(access == FS_WRITE ? Full : Unavailable)) { open.clear(); return -1; }
        *fd = 1;
        mode = access;
        offset = 0;
        if (access == FS_WRITE) disk[open].clear();
        return static_cast<int>(disk[open].size());
    }
    int FS_GetFileList(const char *dir, const char *extension, char *names, int size) {
        CHECK(open.empty() && !std::strcmp(dir,"campaign"));
        CHECK(!std::strcmp(extension,".dat") || !std::strcmp(extension,".txt"));
        int count = 0;
        for (const auto &file : disk) {
            const std::string name = file.first.substr(std::strlen("campaign/"));
            if (name.compare(name.size()-4,4,extension)) continue;
            const int bytes = static_cast<int>(name.size()+1);
            CHECK(bytes < size);
            std::memcpy(names,name.c_str(),bytes);
            names += bytes;
            size -= bytes;
            ++count;
        }
        return count;
    }
    int FS_Read(void *out, int len, fileHandle_t fd) {
        CHECK(fd == 1 && !open.empty() && mode == FS_READ && len > 0);
        const auto &buf = disk[open];
        CHECK(offset <= buf.size());
        int n = (std::min)(len, static_cast<int>(buf.size() - offset));
        if (n && offset >= readAfter && Hit(IncompleteRead)) --n;
        if (n) std::memcpy(out, &buf[offset], n);
        offset += n;
        return n;
    }
    int FS_Write(const void *source, int len, fileHandle_t fd) {
        CHECK(fd == 1 && !open.empty() && mode == FS_WRITE && len > 0);
        const auto *p = static_cast<const unsigned char *>(source);
        const int n = len - (Hit(Short) ? 1 : 0);
        auto &buf = disk[open];
        buf.insert(buf.end(), p, p+n);
        if (Hit(Mismatch)) buf.back() ^= 0x80;
        return n;
    }
    void FS_Close(fileHandle_t fd) {
        CHECK(fd == 1 && !open.empty());
        open.clear();
    }
    std::string Text(const std::string &name) const {
        const auto &bytes = disk.at(name);
        return std::string(bytes.begin(), bytes.end());
    }
} memory;
static MemoryFS *trap = &memory;
#define _GAME
#include "../../codemp/game/g_jar_campaign_save.inc"
#undef _GAME
#include "../../code/qcommon/jar_randomizer.h"
#include "../../codemp/qcommon/jar_capacity.h"
enum { ENTITYNUM_WORLD = JAR_MP_ENTITY_SLOTS-2 };
#include "../../codemp/game/g_jar_offline_party.h"

namespace {
using Save = jarCampaignSave_t;
const char party[] = "test-party_2";
const char first[] = "campaign/slot-0-a.dat";
const char second[] = "campaign/slot-0-b.dat";
const char firstCommit[] = "campaign/slot-0-a-commit.dat";
const char secondCommit[] = "campaign/slot-0-b-commit.dat";
const char indexFile[] = "campaign/slot-0.txt";

Save Fixture() {
    Save s = {};
    CHECK(JAR_CP_New(&s.progress));
    s.players = 4;
    s.records = 16;
    for (int id = 0; id < s.records; ++id) {
        auto &c = s.character[id];
        std::snprintf(c.guid, sizeof(c.guid), "%032x", static_cast<unsigned>(id+1));
        std::snprintf(c.model, sizeof(c.model), "unit_%d/head_a|torso_a|lower_a", id);
        std::snprintf(c.saber[0], sizeof(c.saber[0]), "unit-saber");
        std::snprintf(c.saber[1], sizeof(c.saber[1]), "none");
        std::snprintf(c.blade[0], sizeof(c.blade[0]), "#fFcc88");
        std::snprintf(c.blade[1], sizeof(c.blade[1]), "2");
        c.rgba[0] = 255;
        c.rgba[3] = 140+id;
        c.saberColor[1] = 2;
        c.force[17] = 3;
        c.forceSide = 1;
        c.forceRank = 7;
        c.saberStyle = 2;
        c.knownStyles = 7;
        c.missionGear[0] = 4;
        c.missionGear[1] = 5;
        c.missionGear[2] = 9;
        c.missionSerial = 32;
        c.maxHealth = 100;
        c.health = 90-id;
        c.armor = id;
        c.ammo[28] = 999-id;
        c.weapon = 5;
        c.weapons = (1u<<4) | (1u<<5) | (1u<<9);
        c.holdables = 1u<<4;
    }
    return s;
}

Bytes Metadata(Save s) {
    Bytes bytes(JAR_CS_META_MAX);
    const int n = JAR_CS_Metadata(&s, bytes.data(), static_cast<int>(bytes.size()), 1);
    CHECK(n > 0);
    bytes.resize(n);
    return bytes;
}

void GuestRecords() {
    Save s = Fixture(), loaded = {};
    const char *profile = s.character[1].guid;
    const char *local = s.character[2].guid;
    jarCsGuest_t peers[JAR_CS_PLAYERS] = {};
    for (bool seeded : {false,true}) {
        memory.disk.clear();
        if (seeded) s.random = {JAR_CR_MASK,73,1};
        CHECK(JAR_CS_Write(party,0,&s,nullptr));
        CHECK(JAR_CS_Read(party,0,&loaded,nullptr,0));
        // Both guests present the same profile. The second has already
        // been assigned a private record and finishes loading first.
        for (int seat=0; seat<JAR_CS_PLAYERS; ++seat) {
            peers[seat].profile = profile;
            CHECK(JAR_CS_Find(&loaded,JAR_CS_ReturningGuest(&loaded,profile,local,peers)) == 2);
            CHECK(JAR_CS_Find(&loaded,JAR_CS_ReturningGuest(&loaded,profile,"",peers)) == 1);
            peers[seat] = {};
        }
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,local,peers) == local);
        CHECK(JAR_CS_ReturningGuest(&loaded,"NOGUID",local,peers) == local);
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,nullptr,peers) == profile);
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,"bad",peers) == profile);
        // The connection's record can outlive the original profile.
        std::swap(loaded.character[1],loaded.character[2]);
        loaded.records = loaded.players = 2;
        CHECK(JAR_CS_Find(&loaded,JAR_CS_ReturningGuest(&loaded,profile,local,peers)) == 1);
        // An older save only has the public record. Reserve it while the
        // primary guest is loading. With no collision, use the profile.
        loaded.character[1] = s.character[1];
        peers[3].profile = profile;
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,local,peers) == local);
        peers[3].profile = s.character[3].guid;
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,local,peers) == profile);
        // A peer with its own private character has no claim to the
        // profile, even if both connections have had private IDs.
        loaded.character[2] = s.character[3];
        loaded.records = 3;
        peers[3] = {profile,s.character[3].guid};
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,local,peers) == profile);
        peers[3].local = local;
        CHECK(JAR_CS_ReturningGuest(&loaded,profile,s.character[3].guid,peers) == s.character[3].guid);
        peers[3] = {};
    }
    memory.disk.clear();
}

void ValidateFields() {
    CHECK(!JAR_CS_Present(-1) && !JAR_CS_Present(10) && !JAR_CS_Present(0));
    for (const char *name : {first, second, firstCommit, secondCommit, indexFile}) {
        memory.disk[name] = {};
        CHECK(JAR_CS_Present(0) && !JAR_CS_Present(1) && memory.open.empty());
        memory.disk.erase(name);
    }
    CHECK(JAR_CS_CRC(0, "123456789", 9) == 0xcbf43926u);
    CHECK(!JAR_CS_GuidValid(nullptr) && !JAR_CS_GuidValid(""));
    CHECK(!JAR_CS_GuidValid("BOT") && !JAR_CS_GuidValid("NOGUID"));
    CHECK(!JAR_CS_GuidValid("00000000000000000000000000000000"));
    CHECK(!JAR_CS_GuidValid("11111111111111111111111111111111a"));
    CHECK(!JAR_CS_GuidValid("1111111111111111111111111111111x"));
    Save s = Fixture();
    CHECK(JAR_CS_Find(&s, "0000000000000000000000000000000A") == 9);
    CHECK(JAR_CS_Find(&s, "00000000000000000000000000000011") == -1);
    CHECK(JAR_CS_Find(&s, "") == -1);
    CHECK(!JAR_CS_Read(party, 0, &s, nullptr, 0));
    CHECK(!JAR_CS_Write(party, -1, &s, nullptr) && !JAR_CS_Write(party, 10, &s, nullptr));
    CHECK(!JAR_CS_Write(party, 1, nullptr, nullptr));
    for (const char *bad : {"", ".", "../x", "x;y", "a b", "12345678901234567"}) {
        CHECK(!JAR_CS_Write(bad, 0, &s, nullptr));
        CHECK(!JAR_CS_Read(bad, 0, &s, nullptr, 0));
    }
    auto bad = [&](Save &input) { CHECK(!JAR_CS_Write(party, 0, &input, nullptr)); input = s; };
    Save t = s;
    t.players = 0; bad(t);
    t.players = 5; bad(t);
    t.records = 17; bad(t);
    t.records = 3; bad(t);
    t.progress.completed = uint64_t(1)<<45; bad(t);
    t.progress.current = JAR_CP_KOR2; bad(t);
    t.character[3] = t.character[7]; bad(t);
    t.character[3].guid[0] = 0; bad(t);
    std::memset(t.character[1].guid, 'a', sizeof(t.character[1].guid)); bad(t);
    std::memset(t.character[1].model, 'a', sizeof(t.character[1].model)); bad(t);
    std::snprintf(t.character[0].model, 64, "../unit"); bad(t);
    std::snprintf(t.character[0].saber[0], 64, "bad;token"); bad(t);
    std::snprintf(t.character[0].blade[1], 16, "#1234567"); bad(t);
    t.character[1].rgba[2] = -1; bad(t);
    t.character[1].force[0] = 4; bad(t);
    t.character[1].missionSerial = 35; bad(t);
    t.character[1].weapons = 1u<<31; bad(t);
    t.character[1].ammo[28] = 1000; bad(t);
    t.worldBytes = -1; bad(t);
    t.worldVersion = 1; bad(t);
    t.worldBytes = 1; bad(t);
    t.worldVersion = 4; t.worldBytes = 12; bad(t);
    unsigned char byte = 1;
    t.worldVersion = 1; t.worldBytes = JAR_CS_WORLD_MAX+1;
    CHECK(!JAR_CS_Write(party, 0, &t, &byte));
    CHECK(memory.disk.empty());
    auto encoded = Metadata(s);
    for (int n = 0; n < static_cast<int>(encoded.size()); ++n) {
        Save partial = {};
        CHECK(!JAR_CS_Metadata(&partial, encoded.data(), n, 0));
    }
    // Stale values beyond NUL and inactive records stay private.
    s.records = s.players = 1;
    auto clean = Metadata(s);
    s.character[0].model[63] = 'X';
    s.character[1].weapon = 18;
    CHECK(Metadata(s) == clean);
}

void RandomSettings() {
    jarCampaignRandom_t r = {};
    for (const char *bad : {"", "-1", " 73", "1e3", "123 ", "2147483648", "99999999999", "7;quit"}) {
        CHECK(!JAR_CR_Parse(&r,"1",bad,"0"));
        CHECK(!r.flags);
    }
    CHECK(JAR_CR_Decode("31:2147483647:1",&r));
    CHECK(r.seed == INT_MAX && r.flags == JAR_CR_DEFAULT && r.mode == 1);
    for (const char *bad : {"", "4", "0:1:0", "32:1:0", "1073741824:0:0", "1:1:2", "31:1:00",
                            "1:1:", "1:1:1:", "1::0", "1:21474836477:1"}) {
        CHECK(!JAR_CR_Decode(bad,&r) && r.seed == INT_MAX);
    }
    CHECK(JAR_CR_Decode("7936:0:0",&r) && r.flags==JAR_CR_SOUND);
    CHECK(JAR_CR_Decode("122880:0:0",&r) && r.flags==JAR_CR_VIEW);
    CHECK(JAR_CR_Decode("131071:2147483647:1",&r) && !(r.flags & JAR_CR_MOVEMENT));
    CHECK(JAR_CR_Decode("131072:0:0",&r) && r.flags==JAR_CR_GRAVITY);
    CHECK(JAR_CR_Decode("262144:0:1",&r) && r.flags==JAR_CR_SPEED);
    CHECK(JAR_CR_Decode("393216:73:0",&r) && r.flags==JAR_CR_MOVEMENT);
    CHECK(JAR_CR_Decode("524287:2147483647:1",&r) && r.flags==JAR_CR_MASK);
    CHECK(!JAR_CR_Decode("524288:0:0",&r) && !JAR_CR_Decode("655360:0:0",&r));
    CHECK(!(JAR_CR_DEFAULT & (JAR_CR_VIEW | JAR_CR_SOUND | JAR_CR_MOVEMENT)));
    for (int seed : {0,1,73,74,16777217,INT_MAX}) {
        r.seed = seed;
        for (const char *domain : {"weapons","ammo","supplies","wide-pickups-v1","arsenal-v1","npc-types-v1"}) {
            for (const char *source : {"weapon_blaster","A\\B","player/slot-2",""}) {
                r.mode = 0;
                const auto expected = jar::FixedDecision(seed,domain,source);
                CHECK(JAR_CR_Decision(&r,"kor2",1,domain,source) == expected);
                CHECK(JAR_CR_Decision(&r,"t1_rail",999,domain,source) == expected);
                CHECK(JAR_CR_Score(expected,"Test\\Rifle") == jar::FixedMix(jar::CanonicalHash(expected,"test/rifle")));
                r.mode = 1;
                CHECK(JAR_CR_Decision(&r,"t1_rail",999,domain,source) ==
                      jar::PickupDecision(seed,"t1_rail",999,domain,source));
            }
        }
    }
    Save classic = Fixture(), entry = classic, out = {};
    CHECK(JAR_CS_Write(party,0,&classic,nullptr));
    CHECK(JAR_CS_Get(memory.disk.at(firstCommit).data()+4)==1);
    entry.random = {JAR_CR_MASK, INT_MAX, 1};
    const auto size = Metadata(classic).size();
    CHECK(Metadata(entry).size() == size+16);
    CHECK(JAR_CS_Write(party,0,&entry,nullptr));
    CHECK(JAR_CS_Get(memory.disk.at(secondCommit).data()+4)==2);
    CHECK(JAR_CS_Read(party,0,&out,nullptr,0) && JAR_CR_Same(&out.random,&entry.random));
    CHECK(JAR_CS_Previous(party,0,&out,nullptr,0) && !out.random.flags);
    const unsigned char world[] = {7,3,9};
    unsigned char restored[sizeof(world)] = {};
    Save live = entry;
    live.worldBytes = sizeof(world);
    live.worldVersion = JAR_CS_PARTY_FORMAT;
    live.nextShot = 0xf1234567u;
    for (int i=0; i<3; ++i) {
        CHECK(JAR_CS_Write(party,1,&live,world));
        CHECK(!JAR_CS_Arrival(party,1,&live,&classic,1));
        CHECK(JAR_CS_Arrival(party,1,&live,&entry,1));
        live = {};
        CHECK(JAR_CS_Read(party,1,&live,restored,sizeof(restored)));
        CHECK(!std::memcmp(world,restored,sizeof(world)) && live.nextShot==0xf1234567u);
        CHECK(live.generation == unsigned(i+1) && JAR_CR_Same(&entry.random,&live.random));
        CHECK(JAR_CS_Arrival(party,1,&live,&out,0) && !out.nextShot && JAR_CR_Same(&live.random,&out.random));
    }
    live.random.mode = 0;
    CHECK(!JAR_CS_Write(party,1,&live,world));
    live.nextShot = 0;
    live.random.flags = JAR_CR_MASK+1;
    CHECK(!JAR_CS_Write(party,1,&live,world));
    // A movement-only choice must travel by itself through both the
    // mission entry and world journal. No shot sequence or implied options.
    for (int flags : {JAR_CR_GRAVITY, JAR_CR_SPEED, JAR_CR_MOVEMENT}) {
        for (int mode : {0,1}) {
            Save start = Fixture(), resumed = {};
            start.random = {flags, 73, mode};
            CHECK(JAR_CS_Write(party,2,&start,nullptr));
            CHECK(JAR_CS_Read(party,2,&resumed,nullptr,0) && JAR_CR_Same(&resumed.random,&start.random));
            resumed.worldBytes = sizeof(world);
            resumed.worldVersion = JAR_CS_PARTY_FORMAT;
            CHECK(JAR_CS_Write(party,3,&resumed,world));
            CHECK(JAR_CS_Arrival(party,3,&resumed,&start,1));
            CHECK(JAR_CS_Read(party,3,&out,restored,sizeof(restored)) && !out.nextShot);
            CHECK(JAR_CR_Same(&out.random,&start.random) && !std::memcmp(restored,world,sizeof(world)));
            start.random.flags = flags == JAR_CR_SPEED ? JAR_CR_GRAVITY : JAR_CR_SPEED;
            CHECK(!JAR_CS_Arrival(party,3,&out,&start,1));
            CHECK(JAR_CS_Arrival(party,3,&out,&start,0) && JAR_CR_Same(&out.random,&start.random));
        }
    }
    // A current seal with a valid CRC cannot silently downgrade a normal body.
    auto &seal = memory.disk.at(secondCommit);
    JAR_CS_Put(seal.data()+4,1);
    JAR_CS_Put(seal.data()+60,JAR_CS_CRC(0,seal.data(),60));
    CHECK(JAR_CS_Read(party,0,&out,nullptr,0) && !out.random.flags && out.recovered);
    memory.disk.clear();
}

void RuleOverrides() {
    const jarCampaignRandom_t off = {}, seeded = {JAR_CR_MASK,16777217,1}, other = {JAR_CR_MASK,INT_MAX,1};
    const struct { jarCampaignRandom_t generated, target; } edits[] = {
        {off, seeded}, {seeded, off}, {seeded, other}, {seeded, {JAR_CR_VIEW,0,0}}
    };
    for (const char *invalid : {"", "0:0:0", "1:0:0/", "/31:7:1", "1:7:0/1:7:0",
                                "0:0:0/32:1:0", "31:7:1/0:1:0", "31:7:1/1:2147483648:1",
                                "1:0:0/1:1:0/1:2:0", "1:0:0/1:1:0 extra"}) {
        jarCampaignRandom_t generated = seeded, saved = other;
        CHECK(!JAR_CR_DecodeSlot(invalid,&generated,&saved));
        CHECK(JAR_CR_Same(&generated,&seeded) && JAR_CR_Same(&saved,&other));
    }
    const unsigned char world[] = {7,8,9};
    unsigned char restored[sizeof(world)] = {};
    for (const auto &edit : edits) {
        Save entry = Fixture(), loaded = {}, arrival = {};
        entry.random = edit.generated;
        Save before = entry;
        before.worldBytes = sizeof(world);
        before.worldVersion = JAR_CS_PARTY_FORMAT;
        before.nextShot = before.random.flags ? 0xf1234567u : 0;
        CHECK(JAR_CS_Write(party,0,&before,world));
        const auto original = memory.disk;
        CHECK(JAR_CS_Get(original.at(firstCommit).data()+4) == (before.random.flags ? 2u : 1u));
        Save edited = before;
        edited.hasOverride = 1;
        edited.overrideRules = edit.target;
        CHECK(JAR_CS_Write(party,0,&edited,world));
        CHECK(JAR_CS_Get(memory.disk.at(secondCommit).data()+4)==3);
        CHECK(memory.disk.at(indexFile) == original.at(indexFile));
        CHECK(JAR_CS_Arrival(party,0,&edited,&entry,1));
        CHECK(JAR_CS_Read(party,0,&loaded,restored,sizeof(restored)));
        CHECK(!std::memcmp(restored,world,sizeof(world)) && loaded.nextShot==before.nextShot);
        CHECK(JAR_CR_Same(&loaded.random,&edit.generated) && loaded.hasOverride==1);
        CHECK(JAR_CR_Same(&loaded.overrideRules,&edit.target));
        char token[JAR_CR_SLOT_BYTES];
        jarCampaignRandom_t generated = {}, saved = {};
        JAR_CS_SlotRules(&loaded,token);
        CHECK(JAR_CR_DecodeSlot(token,&generated,&saved));
        CHECK(JAR_CR_Same(&generated,&edit.generated) && JAR_CR_Same(&saved,&edit.target));
        CHECK(!JAR_CR_Decode(token,&saved)); // a preview cannot be submitted as a new roll
        JAR_CS_SlotRules(&before,token);
        if (before.random.flags) {
            CHECK(JAR_CR_Decode(token,&generated) && JAR_CR_Same(&generated,&before.random));
        } else CHECK(!*token);
        CHECK(JAR_CS_Arrival(party,0,&loaded,&arrival,0) && Metadata(arrival)==Metadata(entry));
        CHECK(JAR_CS_Previous(party,0,&arrival,nullptr,0) && Metadata(arrival)==Metadata(before));

        // Even a valid checksum cannot authorize malformed rules, a truncated
        // target or a v3 body labeled as the previous codec.
        const auto both = memory.disk;
        for (int fault = 0; fault < 4; ++fault) {
            memory.disk = both;
            auto &body = memory.disk.at(second);
            auto &marker = memory.disk.at(secondCommit);
            int n = static_cast<int>(JAR_CS_Get(marker.data()+20));
            if (fault==0) JAR_CS_Put(body.data()+n-12,JAR_CR_WIDE);
            if (fault==1) std::memcpy(body.data()+n-12,body.data()+n-28,12);
            if (fault==2) {
                body.erase(body.begin()+n-4,body.begin()+n);
                n -= 4;
                JAR_CS_Put(marker.data()+20,n);
            }
            if (fault==3) JAR_CS_Put(marker.data()+4,2);
            JAR_CS_Put(marker.data()+24,JAR_CS_CRC(0,body.data(),n));
            JAR_CS_Put(marker.data()+60,JAR_CS_CRC(0,marker.data(),60));
            CHECK(JAR_CS_Read(party,0,&loaded,nullptr,0) && loaded.recovered);
            CHECK(!loaded.hasOverride && loaded.generation==1 && Metadata(loaded)==Metadata(before));
        }

        // Clearing the override restores the original encoding, including seals.
        memory.disk.clear();
        edited.hasOverride = 0;
        CHECK(JAR_CS_Write(party,0,&edited,world) && memory.disk==original);
        memory.disk.clear();
    }

    Save bad = Fixture();
    bad.hasOverride = 1;
    CHECK(!JAR_CS_Write(party,0,&bad,nullptr)); // Off to Off
    bad.overrideRules = {JAR_CR_WIDE,1,0};
    CHECK(!JAR_CS_Write(party,0,&bad,nullptr));
    bad.overrideRules = seeded;
    bad.hasOverride = 2;
    CHECK(!JAR_CS_Write(party,0,&bad,nullptr));
    bad.hasOverride = 1;
    bad.nextShot = 42; // Pending shots cannot advance the generated world's sequence.
    CHECK(!JAR_CS_Write(party,0,&bad,nullptr) && memory.disk.empty());

    // A briefing may be saved with a decision still pending and no world.
    Save briefing = Fixture(), resumed = {};
    briefing.hasOverride = 1;
    briefing.overrideRules = seeded;
    CHECK(JAR_CS_Write(party,0,&briefing,nullptr));
    CHECK(JAR_CS_Read(party,0,&resumed,nullptr,0) && !resumed.worldBytes && !resumed.random.flags);
    CHECK(resumed.hasOverride && JAR_CR_Same(&resumed.overrideRules,&seeded));
    memory.disk.clear();
}

void Slots() {
    Save s = Fixture(), loaded = {};
    CHECK(JAR_CS_Write(party, 0, &s, nullptr));
    CHECK(s.generation == 1 && !s.indexPending);
    CHECK(memory.Text(indexFile) == "yavin1 0 4\n");
    CHECK(JAR_CS_Read("TEST-PARTY_2", 0, &loaded, nullptr, 0));
    CHECK(Metadata(loaded) == Metadata(s) && !loaded.indexPending && !loaded.recovered);
    CHECK(!JAR_CS_Read("other", 0, &loaded, nullptr, 0));
    CHECK(!JAR_CS_Write("other", 0, &s, nullptr));
    CHECK(!JAR_CS_Read(party, 0, &loaded, nullptr, 1));
    CHECK(!JAR_CS_Read(party, 0, nullptr, nullptr, 0));
    const auto before = memory.disk;
    memory.disk["campaign/slot-1-a.dat"] = memory.disk.at(first);
    memory.disk["campaign/slot-1-a-commit.dat"] = memory.disk.at(firstCommit);
    CHECK(!JAR_CS_Read(party, 1, &loaded, nullptr, 0));
    CHECK(!JAR_CS_Write(party, 1, &s, nullptr));
    memory.disk = before;
    for (int slot = 1; slot <= 9; ++slot) {
        s.character[0].health = 100-slot;
        CHECK(JAR_CS_Write(party, slot, &s, nullptr) && s.generation == 1);
    }
    CHECK(memory.disk.size() == 30);
    for (int slot = 1; slot <= 9; ++slot) {
        CHECK(JAR_CS_Read(party, slot, &loaded, nullptr, 0));
        CHECK(loaded.character[0].health == 100-slot);
    }
    memory.disk.clear();
}

void Failures() {
    Save s = Fixture(), loaded = {};
    Bytes oldWorld(53, 19), newWorld(JAR_CS_BLOCK+9, 32), buffer(newWorld.size(), 0);
    s.worldVersion = 1;
    s.worldBytes = static_cast<int>(oldWorld.size());
    CHECK(JAR_CS_Write(party, 0, &s, oldWorld.data()));
    const Disk one = memory.disk;
    CHECK(JAR_CP_Complete(&s.progress));
    s.worldVersion = 23;
    s.worldBytes = static_cast<int>(newWorld.size());
    for (const char *path : {second, secondCommit}) {
        for (auto fault : {MemoryFS::Full, MemoryFS::Short, MemoryFS::Mismatch}) {
            memory.disk = one;
            memory.Fail(path, fault);
            CHECK(!JAR_CS_Write(party, 0, &s, newWorld.data()));
            CHECK(memory.fault == MemoryFS::None && s.generation == 1);
            CHECK(memory.disk.at(first) == one.at(first) && memory.disk.at(firstCommit) == one.at(firstCommit));
            CHECK(memory.Text(indexFile) == "yavin1 0 4\n");
            CHECK(JAR_CS_Read(party, 0, &loaded, nullptr, 0) && loaded.generation == 1);
        }
    }
    memory.disk = one;
    memory.Fail(second, MemoryFS::IncompleteRead);
    CHECK(!JAR_CS_Write(party, 0, &s, newWorld.data()));
    CHECK(memory.fault == MemoryFS::None && !memory.disk.count(secondCommit));
    CHECK(JAR_CS_Read(party, 0, &loaded, nullptr, 0) && loaded.generation == 1);
    memory.Fail(indexFile, MemoryFS::Short);
    CHECK(JAR_CS_Write(party, 0, &s, newWorld.data()) && s.indexPending && s.generation == 2);
    CHECK(JAR_CS_Read(party, 0, &loaded, nullptr, 0) && loaded.indexPending);
    CHECK(loaded.worldVersion == 23 && loaded.worldBytes == s.worldBytes && loaded.generation == 2);
    CHECK(JAR_CS_RefreshIndex(party, 0));
    CHECK(memory.Text(indexFile) == "yavin1b 1 4\n");
    CHECK(!JAR_CS_Read(party, 0, &loaded, buffer.data(), s.worldBytes-1));
    CHECK(loaded.generation == 2 && std::all_of(buffer.begin(), buffer.end(), [](unsigned char c){ return c == 0; }));
    CHECK(JAR_CS_Read(party, 0, &loaded, buffer.data(), s.worldBytes));
    CHECK(buffer == newWorld && !loaded.recovered && !loaded.indexPending);
    const auto two = memory.disk;
    auto fallback = [&]() {
        CHECK(JAR_CS_Read(party, 0, &loaded, nullptr, 0));
        CHECK(loaded.generation == 1 && loaded.worldVersion == 1 && loaded.recovered && loaded.indexPending);
        CHECK(JAR_CS_Read(party, 0, &loaded, buffer.data(), s.worldBytes));
        CHECK(std::equal(oldWorld.begin(), oldWorld.end(), buffer.begin()));
        CHECK(JAR_CS_RefreshIndex(party, 0) && memory.Text(indexFile) == "yavin1 0 4\n");
        memory.disk = two;
    };
    memory.disk[second].front() ^= 1; fallback();
    memory.disk[second].back() ^= 2; fallback();
    memory.disk[second].pop_back(); fallback();
    memory.disk[second].push_back(0); fallback();
    memory.disk[second].clear(); fallback();
    memory.disk.erase(second); fallback();
    memory.disk.erase(secondCommit); fallback();
    memory.disk[secondCommit].pop_back(); fallback();
    memory.disk[secondCommit][31] ^= 4; fallback();
    memory.disk[secondCommit] = memory.disk.at(firstCommit);
    CHECK(!JAR_CS_Write(party, 0, &s, newWorld.data()));
    fallback();
    // An intact checksum alone cannot authorize impossible campaign state.
    auto &data = memory.disk[second];
    auto &marker = memory.disk[secondCommit];
    JAR_CS_Put(data.data()+8, JAR_CP_KOR2);
    JAR_CS_Put(marker.data()+24, JAR_CS_CRC(0, data.data(), static_cast<int>(JAR_CS_Get(marker.data()+20))));
    JAR_CS_Put(marker.data()+60, JAR_CS_CRC(0, marker.data(), 60));
    fallback();
    // A newer codec is left intact for a compatible build.
    auto &newMarker = memory.disk[secondCommit];
    JAR_CS_Put(newMarker.data()+4, JAR_CS_FORMAT+1);
    JAR_CS_Put(newMarker.data()+60, JAR_CS_CRC(0, newMarker.data(), 60));
    CHECK(!JAR_CS_Write(party, 0, &s, newWorld.data()));
    fallback();
    memory.disk[first].back() ^= 2;
    memory.disk[second].back() ^= 2;
    CHECK(!JAR_CS_Read(party, 0, &loaded, nullptr, 0));
    CHECK(!JAR_CS_Write(party, 0, &s, newWorld.data()));
    CHECK(!JAR_CS_RefreshIndex(party, 0));
    memory.disk = two;
    memory.disk[second].back() ^= 2;
    CHECK(JAR_CS_Write(party, 0, &s, newWorld.data()) && s.generation == 3);
    CHECK(memory.disk.at(first) == one.at(first));
    CHECK(JAR_CS_Read(party, 0, &loaded, nullptr, 0) && loaded.generation == 3);
    const auto newest = memory.disk.at(second);
    for (int i = 0; i < 20; ++i) {
        s.character[0].health = 70-i;
        CHECK(JAR_CS_Write(party, 0, &s, newWorld.data()));
        CHECK(s.generation == static_cast<uint64_t>(4+i) && memory.disk.size() == 5);
        if (!i) CHECK(memory.disk.at(second) == newest);
    }
    CHECK(JAR_CS_Read(party, 0, &loaded, nullptr, 0));
    CHECK(loaded.character[0].health == 51 && loaded.generation == 23);
    memory.disk.clear();
}

void CommitReadback() {
    for (bool enabling : {true, false}) {
        Save off = Fixture(), on = off, loaded = {};
        on.random = {JAR_CR_MASK,73,1};
        Save previous = enabling ? off : on;
        Save next = enabling ? on : off;
        next.players = 2;
        CHECK(JAR_CS_Write(party,0,&previous,nullptr));
        const auto original = memory.disk;
        for (auto fault : {MemoryFS::IncompleteRead, MemoryFS::Unavailable}) {
            // The existing marker sets the generation floor. Losing it on
            // preflight used to publish two generation-1 banks and load A.
            for (const char *path : {firstCommit, secondCommit}) {
                memory.disk = original;
                Save proposed = next;
                memory.Fail(path,fault);
                CHECK(JAR_CS_WriteVerified(party,0,&proposed,nullptr)==JAR_CS_WRITE_VERIFIED);
                CHECK(memory.fault==MemoryFS::None && proposed.generation==2 && !proposed.indexPending);
                CHECK(JAR_CS_Read(party,0,&loaded,nullptr,0) && loaded.generation==2);
                CHECK(Metadata(loaded)==Metadata(next) && !loaded.indexPending);
                CHECK(JAR_CS_Previous(party,0,&loaded,nullptr,0) && Metadata(loaded)==Metadata(previous));
            }
            // A complete new seal can outlive a failed verification. Leave
            // both banks alone, do not publish, and do not signal success.
            for (bool legacy : {true, false}) {
                memory.disk = original;
                Save proposed = next;
                memory.Fail(secondCommit,fault,2);
                if (legacy) CHECK(!JAR_CS_Write(party,0,&proposed,nullptr));
                else CHECK(JAR_CS_WriteVerified(party,0,&proposed,nullptr)==JAR_CS_WRITE_UNCERTAIN);
                CHECK(memory.fault==MemoryFS::None && !proposed.generation && !proposed.indexPending);
                CHECK(memory.disk.at(indexFile)==original.at(indexFile));
                CHECK(memory.disk.at(first)==original.at(first) && memory.disk.at(firstCommit)==original.at(firstCommit));
                CHECK(JAR_CS_Read(party,0,&loaded,nullptr,0) && loaded.generation==2 && loaded.indexPending);
                CHECK(Metadata(loaded)==Metadata(next));
                CHECK(JAR_CS_Previous(party,0,&loaded,nullptr,0) && Metadata(loaded)==Metadata(previous));
                CHECK(JAR_CS_RefreshIndex(party,0));
            }
        }
        // A known but unreadable seal is not a damaged generation to recycle.
        const auto both = memory.disk;
        for (const char *path : {firstCommit,secondCommit}) {
            memory.Fail(path,MemoryFS::IncompleteRead,2);
            CHECK(JAR_CS_WriteVerified(party,0,&next,nullptr)==JAR_CS_WRITE_FAILED);
            CHECK(memory.fault==MemoryFS::None && memory.disk==both);
        }
        memory.disk.clear();
    }
}

void ProtectReadableGeneration() {
    Save off = Fixture(), on = off, loaded = {};
    const Bytes world(JAR_CS_BLOCK+2,19);
    on.random = {JAR_CR_MASK,73,1};
    on.worldVersion = JAR_CS_PARTY_FORMAT;
    on.worldBytes = static_cast<int>(world.size());
    CHECK(JAR_CS_Write(party,0,&off,nullptr));
    CHECK(JAR_CS_Write(party,0,&on,world.data()));
    const auto both = memory.disk;
    for (const char *path : {secondCommit,second}) {
        for (auto fault : {MemoryFS::IncompleteRead, MemoryFS::Unavailable}) {
            Save proposed = off;
            memory.disk = both;
            memory.Fail(path,fault);
            CHECK(JAR_CS_WriteVerified(party,0,&proposed,nullptr)==JAR_CS_WRITE_VERIFIED);
            CHECK(memory.fault==MemoryFS::None && proposed.generation==3);
            CHECK(memory.disk.at(second)==both.at(second) && memory.disk.at(secondCommit)==both.at(secondCommit));
            CHECK(JAR_CS_Previous(party,0,&loaded,nullptr,0) && loaded.generation==2);
            CHECK(Metadata(loaded)==Metadata(on));

            memory.disk = both;
            memory.Fail(path,fault,2);
            CHECK(JAR_CS_WriteVerified(party,0,&proposed,nullptr)==JAR_CS_WRITE_FAILED);
            CHECK(memory.fault==MemoryFS::None && memory.disk==both);
            CHECK(JAR_CS_Read(party,0,&loaded,nullptr,0) && loaded.generation==2);
            CHECK(Metadata(loaded)==Metadata(on));
        }
    }
    // Repeat an interrupted world read from byte zero, even after copying
    // the first block. A second failure must not cost us that generation.
    Bytes restored(world.size());
    const size_t lastBlock = Metadata(on).size()+JAR_CS_BLOCK;
    memory.Fail(second,MemoryFS::IncompleteRead,1,lastBlock);
    CHECK(JAR_CS_Read(party,0,&loaded,restored.data(),on.worldBytes));
    CHECK(memory.fault==MemoryFS::None && loaded.generation==2 && restored==world);
    memory.Fail(second,MemoryFS::IncompleteRead,2,lastBlock);
    CHECK(JAR_CS_WriteVerified(party,0,&off,nullptr)==JAR_CS_WRITE_FAILED);
    CHECK(memory.fault==MemoryFS::None && memory.disk==both);

    // An interrupted save may genuinely lack either file. Keep the
    // verified sibling intact and allow the next successful save to repair it.
    for (const char *path : {secondCommit,second}) {
        memory.disk = both;
        memory.disk.erase(path);
        CHECK(JAR_CS_Write(party,0,&off,nullptr));
        CHECK(memory.disk.at(first)==both.at(first) && memory.disk.at(firstCommit)==both.at(firstCommit));
        CHECK(JAR_CS_Read(party,0,&loaded,nullptr,0) && Metadata(loaded)==Metadata(off));
    }
    memory.disk.clear();
}

void QueuedGeneration() {
    Save a = Fixture(), b = a, out = {};
    char known[JAR_CS_STAMP], wanted[JAR_CS_STAMP];
    JAR_CS_Stamp(known,0,0);
    CHECK(!*known && !JAR_CS_ReadStamped(party,0,known,&out,nullptr,0));
    CHECK(JAR_CS_Write(party,0,&a,nullptr));
    JAR_CS_Stamp(known,a.generation,a.sealCRC);
    const auto original = memory.disk;
    b.random = {JAR_CR_MASK,73,1};
    b.nextShot = 21;
    b.worldVersion = JAR_CS_PARTY_FORMAT;
    const Bytes world(191,29);
    b.worldBytes = static_cast<int>(world.size());
    Bytes restored(world.size());
    CHECK(JAR_CS_Write(party,0,&b,world.data()));
    JAR_CS_Stamp(wanted,b.generation,b.sealCRC);
    const auto both = memory.disk;
    CHECK(!JAR_CS_ReadStamped("other",0,wanted,&out,nullptr,0));
    CHECK(!JAR_CS_ReadStamped(party,1,wanted,&out,nullptr,0));
    CHECK(!JAR_CS_ReadStamped(party,0,wanted,&out,restored.data(),b.worldBytes-1));
    CHECK(JAR_CS_ReadStamped(party,0,wanted,&out,restored.data(),b.worldBytes));
    CHECK(restored==world && Metadata(out)==Metadata(b) && out.sealCRC==b.sealCRC);

    for (const char *path : {second,secondCommit}) {
        memory.disk = both;
        memory.Fail(path,MemoryFS::Unavailable,2);
        CHECK(JAR_CS_Read(party,0,&out,nullptr,0) && out.generation==a.generation);
        CHECK(memory.fault==MemoryFS::None);
        // The lock is gone by map load. The selected older bank is still
        // the only authorized retry, even though both files are readable.
        CHECK(JAR_CS_ReadStamped(party,0,known,&out,nullptr,0) && Metadata(out)==Metadata(a));
        Save arrival = out;
        CHECK(JAR_CS_WriteAfter(party,0,&arrival,nullptr,&out,nullptr,nullptr)==JAR_CS_WRITE_FAILED);
        CHECK(memory.disk==both);
        memory.disk.erase(path);
        CHECK(JAR_CS_ReadStamped(party,0,known,&out,nullptr,0) && out.sealCRC==a.sealCRC);
        CHECK(!JAR_CS_ReadStamped(party,0,wanted,&out,nullptr,0));
    }
    memory.disk = original;
    Save replacement = b;
    Bytes changed = world;
    changed.back() ^= 1;
    CHECK(JAR_CS_Write(party,0,&replacement,changed.data()));
    CHECK(replacement.generation==b.generation && replacement.sealCRC!=b.sealCRC);
    CHECK(!JAR_CS_ReadStamped(party,0,wanted,&out,nullptr,0));
    const auto reused = memory.disk;
    Save refreshed = a;
    CHECK(JAR_CS_WriteAfter(party,0,&refreshed,nullptr,&b,nullptr,nullptr)==JAR_CS_WRITE_FAILED);
    CHECK(memory.disk==reused);
    CHECK(JAR_CS_WriteAfter(party,0,&refreshed,nullptr,&replacement,nullptr,nullptr)==JAR_CS_WRITE_VERIFIED);
    CHECK(refreshed.generation==3 && JAR_CS_Previous(party,0,&out,nullptr,0));
    CHECK(out.sealCRC==replacement.sealCRC && Metadata(out)==Metadata(replacement));
    memory.disk.clear();
}

void RetryAcrossMapLoad() {
    // Simulate an uncertain restart from A to B, including another world
    // with the same rules. Rank alone cannot identify the selected save.
    for (bool differentRules : {true,false}) {
        Save a = Fixture(), b = a, chosen = {}, loaded = {};
        char firstStamp[JAR_CS_STAMP], secondStamp[JAR_CS_STAMP];
        int changed = -1;
        CHECK(JAR_CS_Write(party,0,&a,nullptr));
        if (differentRules) b.random = {JAR_CR_MASK,73,1};
        b.character[0].health = 15;
        memory.Fail(secondCommit,MemoryFS::Unavailable,2);
        CHECK(JAR_CS_WriteVerified(party,0,&b,nullptr)==JAR_CS_WRITE_UNCERTAIN);
        CHECK(!b.generation && !JAR_CS_ReadRetry(party,0,&b,1,&chosen));
        CHECK(JAR_CS_Read(party,0,&b,nullptr,0) && b.generation==2);
        JAR_CS_Stamp(firstStamp,a.generation,a.sealCRC);
        JAR_CS_Stamp(secondStamp,b.generation,b.sealCRC);
        const auto both = memory.disk;

        // When B becomes readable again, a second wipe still retries A.
        for (int retry=0; retry<2; ++retry) {
            CHECK(JAR_CS_ReadRetry(party,0,&a,0,&chosen));
            CHECK(chosen.sealCRC==a.sealCRC);
            CHECK(JAR_CS_ReadQueued(party,0,firstStamp,"",0,&loaded,nullptr,0,&changed));
            CHECK(!changed && Metadata(loaded)==Metadata(a));
            CHECK(JAR_CS_WriteAfter(party,0,&chosen,nullptr,&loaded,nullptr,nullptr)==JAR_CS_WRITE_FAILED);
            CHECK(memory.disk==both);
        }

        // Missing A must not authorize B automatically. An explicit host
        // load can recover the slot and must tell the party it changed.
        memory.disk.erase(first);
        CHECK(!JAR_CS_ReadRetry(party,0,&a,1,&chosen));
        CHECK(!JAR_CS_ReadQueued(party,0,firstStamp,"",0,&loaded,nullptr,0,&changed));
        CHECK(JAR_CS_ReadQueued(party,0,firstStamp,"",1,&loaded,nullptr,0,&changed));
        CHECK(changed && Metadata(loaded)==Metadata(b));
        memory.disk = both;

        // An older backup may substitute only when explicitly selected.
        memory.disk.erase(secondCommit);
        CHECK(!JAR_CS_ReadQueued(party,0,secondStamp,"",0,&loaded,nullptr,0,&changed));
        if (!differentRules) {
            CHECK(JAR_CS_ReadQueued(party,0,secondStamp,firstStamp,0,&loaded,nullptr,0,&changed));
            CHECK(changed && Metadata(loaded)==Metadata(a));
        }
        CHECK(JAR_CS_ReadQueued(party,0,firstStamp,"",0,&loaded,nullptr,0,&changed));
        CHECK(!changed && loaded.sealCRC==a.sealCRC);
        // Refreshing the now-current entry changes its generation. Do
        // not keep retrying its former rank on the next wipe.
        Save current = loaded;
        CHECK(JAR_CS_WriteAfter(party,0,&current,nullptr,&loaded,nullptr,nullptr)==JAR_CS_WRITE_VERIFIED);
        CHECK(JAR_CS_ReadRetry(party,0,&current,0,&chosen));
        CHECK(chosen.generation>a.generation && chosen.sealCRC==current.sealCRC);
        memory.disk.clear();
    }
}

void WorkerRecovery() {
    using namespace jar::host;
    CampaignCheckpoints saved = {};
    CampaignRestore resume = {};
    Settings launch = {};
    launch.campaign = true;
    launch.capacity = 4;
    launch.random = {JAR_CR_MASK,16777217,1};
    std::memcpy(launch.party,party,sizeof(party));
    Settings worker = launch;
    char map[MapBytes] = "yavin1";
    CHECK(RestoreCampaign(saved,worker,map,resume));
    CHECK(!worker.load && !*resume.stamp && JAR_CR_Same(&worker.random,&launch.random));

    // A newly hosted party has travelled. Worker settings still name
    // the original seed, but the exact checkpoint supplies its own rules.
    Save s = Fixture(), out = {};
    CHECK(JAR_CP_Complete(&s.progress));
    s.random = {JAR_CR_MASK,2147483647,1};
    s.nextShot = 17;
    CHECK(JAR_CS_Write(party,0,&s,nullptr));
    auto stage = [&](int slot, const Save& entry, const char* pin, bool uncertain) {
        char record[sizeof(saved.bank[0])];
        JAR_CS_WorkerSelection(record,sizeof(record),party,slot,&entry,pin,uncertain);
        return StageCheckpoint(saved,record);
    };
    saved.active = stage(0,s,"",false);
    int changed = 0;
    auto reopen = [&] {
        worker = launch;
        CHECK(RestoreCampaign(saved,worker,map,resume));
        CHECK(worker.load && !worker.random.flags && !std::strcmp(map,"yavin1b"));
        return JAR_CS_ReadQueued(party,worker.slot,resume.stamp,"",0,&out,nullptr,0,&changed);
    };
    CHECK(reopen() && worker.slot == 0 && !changed);
    CHECK(JAR_CR_Same(&out.random,&s.random) && out.nextShot == 17);

    // Select a manual slot, then confirm Off on the same map. Simulate
    // an exit between copying and publishing the new selection.
    CHECK(JAR_CS_Write(party,2,&s,nullptr));
    saved.active = stage(2,s,"",false);
    launch.load = true;
    launch.slot = 2;
    launch.random = {};
    Save restart = s;
    restart.random = {};
    restart.nextShot = 0;
    CHECK(JAR_CS_Write(party,0,&restart,nullptr));
    const long next = stage(0,restart,"",false);
    CHECK(reopen() && worker.slot == 2 && out.nextShot == 17);
    saved.active = next;
    CHECK(reopen() && worker.slot == 0 && !out.random.flags && !out.nextShot);
    memory.disk.erase(secondCommit);
    CHECK(!reopen()); // Never silently reopen the other seed.
    saved.active = stage(0,Fixture(),"none",true);
    CHECK(!RestoreCampaign(saved,worker,map,resume)); // No verified first save.
    memory.disk.clear();
}

void ManualRetryFallback() {
    // The active save is manual, so it cannot identify the automatic
    // checkpoint to use if the manual slot is lost or immediately fatal.
    Save entry = Fixture(), live = entry, fallback = {};
    const unsigned char world[] = {1,3,5};
    live.worldVersion = JAR_CS_PARTY_FORMAT;
    live.worldBytes = sizeof(world);
    char pin[JAR_CS_STAMP] = {};
    CHECK(JAR_CS_WriteAfter(party,0,&entry,nullptr,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
    CHECK(JAR_CS_WriteAfter(party,2,&live,world,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
    CHECK(!*pin);
    memory.Fail(secondCommit,MemoryFS::Unavailable,2);
    CHECK(JAR_CS_WriteAfter(party,0,&live,world,nullptr,pin,nullptr)==JAR_CS_WRITE_UNCERTAIN);
    CHECK(*pin && memory.fault==MemoryFS::None);
    CHECK(JAR_CS_Read(party,0,&fallback,nullptr,0) && fallback.worldBytes);
    CHECK(JAR_CS_AutoFallback(party,pin,&fallback) && fallback.sealCRC==entry.sealCRC);
    // A worker replacement must retain both the selected manual slot and
    // the older confirmed autosave, even though the newer marker now reads.
    jar::host::Settings worker = {};
    worker.campaign = true;
    worker.capacity = 4;
    std::memcpy(worker.party,party,sizeof(party));
    jar::host::CampaignCheckpoints saved = {};
    jar::host::CampaignRestore resume = {};
    char record[sizeof(saved.bank[0])], map[jar::host::MapBytes] = "yavin1";
    JAR_CS_WorkerSelection(record,sizeof(record),party,2,&live,pin,0);
    saved.active = jar::host::StageCheckpoint(saved,record);
    CHECK(jar::host::RestoreCampaign(saved,worker,map,resume));
    CHECK(worker.slot == 2 && !resume.uncertain && !std::strcmp(resume.priorAuto,pin));
    CHECK(JAR_CS_AutoFallback(party,resume.priorAuto,&fallback) && fallback.sealCRC == entry.sealCRC);
    // Even a successful manual save cannot release the automatic fallback.
    CHECK(JAR_CS_WriteAfter(party,2,&live,world,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
    CHECK(JAR_CS_AutoFallback(party,pin,&fallback) && !fallback.worldBytes);
    // If the old generation was removed completely the empty bank can
    // still take a new save, even if the first readback fails again.
    memory.disk.erase(firstCommit);
    memory.disk.erase(first);
    CHECK(!JAR_CS_AutoFallback(party,pin,&fallback));
    memory.Fail(firstCommit,MemoryFS::IncompleteRead,2);
    CHECK(JAR_CS_WriteAfter(party,0,&live,world,nullptr,pin,nullptr)==JAR_CS_WRITE_UNCERTAIN);
    CHECK(!JAR_CS_AutoFallback(party,pin,&fallback));
    CHECK(JAR_CS_WriteAfter(party,0,&live,world,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
    CHECK(!*pin && JAR_CS_AutoFallback(party,pin,&fallback) && fallback.sealCRC==live.sealCRC);
    memory.disk.clear();

    // No original save means no automatic fallback to an unconfirmed first
    // generation. The host can still explicitly load its now-verified body.
    memory.Fail(firstCommit,MemoryFS::Unavailable,2);
    CHECK(JAR_CS_WriteAfter(party,0,&live,world,nullptr,pin,nullptr)==JAR_CS_WRITE_UNCERTAIN);
    CHECK(!JAR_CS_AutoFallback(party,pin,&fallback));
    CHECK(JAR_CS_Read(party,0,&fallback,nullptr,0) && fallback.generation==1);
    memory.disk.clear();
}

void OrphanedBody() {
    for (int swap=0; swap<2; ++swap) {
        Save entry = Fixture(), next = entry, out = {};
        if (swap) CHECK(JAR_CS_Write(party,0,&entry,nullptr));
        CHECK(JAR_CS_Write(party,0,&entry,nullptr));
        if (swap) {
            memory.disk.erase(first);
            memory.disk.erase(firstCommit);
        }
        const char *body = swap ? second : first;
        const char *marker = swap ? secondCommit : firstCommit;
        const Disk original = memory.disk;
        memory.disk.erase(marker);
        const Disk held = memory.disk;
        next.random = {JAR_CR_MASK,73,1};
        // Until the marker returns neither the party nor even the slot
        // of this indexed body can be established.
        CHECK(!JAR_CS_Write("another-party",0,&next,nullptr));
        memory.Fail(indexFile,MemoryFS::Unavailable);
        CHECK(!JAR_CS_Write(party,0,&next,nullptr));
        memory.fault = MemoryFS::None;
        CHECK(memory.disk==held);
        memory.disk[marker] = original.at(marker);
        CHECK(JAR_CS_Read(party,0,&out,nullptr,0) && out.sealCRC==entry.sealCRC);

        // With no index or marker this could be an interrupted first
        // write. Recover using the empty bank before reusing any body.
        memory.disk = held;
        memory.disk.erase(indexFile);
        CHECK(JAR_CS_Write(party,0,&next,nullptr));
        CHECK(memory.disk.at(body)==original.at(body) && !memory.disk.count(marker));
        CHECK(JAR_CS_Read(party,0,&out,nullptr,0) && out.random.seed==73);
        memory.disk.clear();
    }
}

void KeepConfirmedAuto() {
    for (int swap=0; swap<2; ++swap) {
        Save entry = Fixture(), next = entry, out = {};
        if (swap) CHECK(JAR_CS_Write(party,0,&entry,nullptr));
        CHECK(JAR_CS_Write(party,0,&entry,nullptr));
        const char *safe = swap ? second : first;
        const char *marker = swap ? secondCommit : firstCommit;
        const char *other = swap ? first : second;
        const char *replacement = swap ? firstCommit : secondCommit;
        memory.disk.erase(replacement);
        char pin[JAR_CS_STAMP] = {};
        next.random = {JAR_CR_MASK,73,1};
        memory.Fail(replacement,MemoryFS::Unavailable,2);
        CHECK(JAR_CS_WriteAfter(party,0,&next,nullptr,nullptr,pin,nullptr)==JAR_CS_WRITE_UNCERTAIN);
        CHECK(*pin && JAR_CS_AutoFallback(party,pin,&out) && !out.random.flags);
        const Disk both = memory.disk;
        // A short write to the confirmed body used to break automatic
        // fallback and leave only the uncertain generation.
        char trial[JAR_CS_STAMP];
        std::memcpy(trial,pin,sizeof(pin));
        memory.Fail(safe,MemoryFS::Short);
        const auto written = JAR_CS_WriteAfter(party,0,&next,nullptr,nullptr,trial,nullptr);
        CHECK(memory.disk.at(safe)==both.at(safe) && memory.disk.at(marker)==both.at(marker));
        CHECK(written==JAR_CS_WRITE_VERIFIED && !*trial);
        memory.fault = MemoryFS::None;
        // Another user-initiated save must keep the last confirmed bank
        // intact even if the unconfirmed marker has become readable.
        for (auto error : {MemoryFS::Short, MemoryFS::Mismatch, MemoryFS::Full}) {
            for (const char *target : {other,replacement}) {
                memory.disk = both;
                memory.Fail(target,error);
                CHECK(JAR_CS_WriteAfter(party,0,&next,nullptr,nullptr,pin,nullptr)==JAR_CS_WRITE_FAILED);
                CHECK(memory.fault==MemoryFS::None && *pin);
                CHECK(memory.disk.at(safe)==both.at(safe) && memory.disk.at(marker)==both.at(marker));
                CHECK(JAR_CS_AutoFallback(party,pin,&out) && out.sealCRC==entry.sealCRC);
            }
        }
        // A temporarily renamed body or marker may come back after
        // the retry. Neither half of the confirmed pair is disposable.
        for (const char *missing : {safe,marker}) {
            for (auto error : {MemoryFS::Short,MemoryFS::Mismatch,MemoryFS::Full,MemoryFS::None}) {
                memory.disk = both;
                memory.disk.erase(missing);
                const Disk held = memory.disk;
                memory.Fail(missing==safe ? marker : safe,error);
                next.random.seed = 101;
                CHECK(JAR_CS_WriteAfter(party,0,&next,nullptr,nullptr,pin,nullptr)==JAR_CS_WRITE_FAILED);
                CHECK(memory.disk==held && *pin);
                memory.fault = MemoryFS::None;
                memory.disk[missing] = both.at(missing);
                CHECK(JAR_CS_AutoFallback(party,pin,&out) && out.sealCRC==entry.sealCRC);
            }
        }
        // Do not sacrifice the newer complete body if the known copy
        // cannot be verified again.
        memory.disk = both;
        memory.Fail(safe,MemoryFS::Unavailable,2);
        CHECK(JAR_CS_WriteAfter(party,0,&next,nullptr,nullptr,pin,nullptr)==JAR_CS_WRITE_FAILED);
        CHECK(memory.disk==both && memory.fault==MemoryFS::None);
        next.random.seed = 101;
        CHECK(JAR_CS_WriteAfter(party,0,&next,nullptr,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
        CHECK(!*pin && next.generation==entry.generation+2);
        CHECK(JAR_CS_Previous(party,0,&out,nullptr,0) && out.sealCRC==entry.sealCRC);
        CHECK(JAR_CS_Read(party,0,&out,nullptr,0) && out.random.seed==101);
        memory.disk.clear();
    }
}

namespace ResultTests {
using qboolean = bool;
constexpr bool qtrue = true, qfalse = false;
struct {
    const char *party;
    int retrySlot, loadSlot, resultAttempts, resultNext;
    bool retryUncertain, changing;
    char autoPin[JAR_CS_STAMP], resultStamp[JAR_CS_STAMP];
    Save save, result;
} story;
struct { int time; } level;
struct Console {
    void Print(const char *, ...) {}
    void SendServerCommand(int, const char *) {}
} console;
Console *trap = &console;
jar::host::CampaignCheckpoints worker;

void RememberCheckpoint(int slot, const Save *s, bool uncertain) {
    char text[sizeof(worker.bank[0])];
    JAR_CS_WorkerSelection(text,sizeof(text),story.party,slot,s,story.autoPin,uncertain);
    worker.active = jar::host::StageCheckpoint(worker,text);
}

void UpdateMenu() { CHECK(false); } // Retrying must not invalidate a mission choice.
#include "../../codemp/game/g_jar_campaign_result.inc"

void CheckWorker(int slot, const Save &expected) {
    using namespace jar::host;
    Settings launch = {};
    launch.campaign = true;
    launch.capacity = 4;
    std::memcpy(launch.party,party,sizeof(party));
    char map[MapBytes] = "yavin1";
    CampaignRestore resume = {};
    CHECK(RestoreCampaign(worker,launch,map,resume) && launch.load && launch.slot==slot);
    CHECK(!std::strcmp(map,JAR_CP_MapName(expected.progress.current)));
    Save reopened = {};
    int changed = 0;
    CHECK(JAR_CS_ReadQueued(party,slot,resume.stamp,"",0,&reopened,nullptr,0,&changed));
    CHECK(!changed && reopened.generation==expected.generation && reopened.sealCRC==expected.sealCRC);
    CHECK(Metadata(reopened)==Metadata(expected));
}

void DebriefRecovery() {
    enum Outcome { Recover, Blocked, Travel, Declined };
    struct Fault { const char *file; MemoryFS::Fault error; int hits; };
    const Fault faults[] = {
        {second,MemoryFS::Full,1}, {secondCommit,MemoryFS::Full,1},
        {secondCommit,MemoryFS::Unavailable,2}, {secondCommit,MemoryFS::IncompleteRead,2}
    };
    for (int slot : {0,2}) for (const auto &fault : faults)
    for (auto outcome : {Recover,Blocked,Travel,Declined}) {
        story = {};
        worker = {};
        story.party = party;
        story.loadSlot = -1;
        story.retrySlot = slot;
        level.time = 500;
        Save before = Fixture();
        const auto guest = before.character[2];
        before.character[2] = {};
        before.players = before.records = 2;
        before.random = {JAR_CR_MASK,73,1};
        before.nextShot = 51;
        for (int i=0; i<3; ++i) CHECK(JAR_CP_Complete(&before.progress));
        CHECK(before.progress.current==JAR_CP_YAVIN2);
        const unsigned char world[] = {1,2,3};
        before.worldVersion = JAR_CS_PARTY_FORMAT;
        before.worldBytes = sizeof(world);
        CHECK(JAR_CS_Write(party,0,&before,world));
        if (slot) CHECK(JAR_CS_Write(party,slot,&before,world));
        RememberCheckpoint(slot,&before,false);
        const Disk original = memory.disk;
        story.save = before;
        CHECK(JAR_CP_Complete(&story.save.progress) && story.save.progress.selecting);
        Save result = story.save;
        result.worldVersion = result.worldBytes = 0;
        auto fail = [&] { memory.Fail(fault.file,fault.error,fault.hits); };
        fail();
        CHECK(!SaveResult(&result) && memory.fault==MemoryFS::None);
        const Disk pending = memory.disk;
        CheckWorker(slot,before);

        // Simulate an outgoing profile export and a new member occupying
        // the seat. Neither should change the frozen two-player save.
        story.save.character[1].armor = 65;
        story.save.character[story.save.records++] = guest;
        ++story.save.nextShot;
        level.time += 999;
        RetryResult();
        ++level.time;
        story.loadSlot = 2;
        RetryResult();
        story.loadSlot = -1;
        story.changing = true;
        RetryResult();
        story.changing = false;
        CHECK(story.resultAttempts==1 && memory.disk==pending);

        if (outcome==Declined) {
            // The host chose a mission before the first retry, but the
            // body is still locked. Return to the same pending decision.
            Save next = result;
            CHECK(JAR_CP_Choose(&next.progress,JAR_CP_T1_RAIL));
            memory.Fail(second,MemoryFS::Full);
            CHECK(WritePartySave(0,&next,nullptr,nullptr)==JAR_CS_WRITE_FAILED);
            CHECK(memory.disk==pending && story.result.progress.selecting);
        }
        if (outcome==Recover || outcome==Declined) {
            RetryResult();
            CHECK(story.resultAttempts==2 && !story.retrySlot && !story.retryUncertain && !*story.autoPin);
            CHECK(!story.result.progress.selecting && !story.save.worldBytes && story.save.generation==2);
            CHECK(JAR_CS_Find(&story.save,guest.guid)==2 && story.save.character[1].armor==65 && story.save.nextShot==52);
            Save saved = {};
            CHECK(JAR_CS_Read(party,0,&saved,nullptr,0) && Metadata(saved)==Metadata(result));
            CHECK(saved.sealCRC==story.save.sealCRC && memory.Text(indexFile)=="yavin2 4 2\n");
            if (fault.error!=MemoryFS::Full) {
                CHECK(memory.disk.at(second)==pending.at(second));
                CHECK(memory.disk.at(secondCommit)==pending.at(secondCommit));
            }
            CheckWorker(0,saved);
        } else if (outcome==Blocked) {
            for (int i=1; i<4; ++i) {
                fail();
                RetryResult();
                CHECK(memory.fault==MemoryFS::None && memory.disk==pending);
                level.time += 1000;
            }
            RetryResult();
            CHECK(story.resultAttempts==4 && memory.disk==pending);
            CheckWorker(slot,before);
        } else {
            // A departure can also lose marker readback. Do not let the
            // older debrief retry spend its bank, even on an empty server.
            Save next = result;
            CHECK(JAR_CP_Choose(&next.progress,JAR_CP_T1_RAIL));
            const bool uncertain = fault.error==MemoryFS::Full;
            if (uncertain) memory.Fail(secondCommit,MemoryFS::Unavailable,2);
            CHECK(WritePartySave(0,&next,nullptr,nullptr)==
                  (uncertain ? JAR_CS_WRITE_UNCERTAIN : JAR_CS_WRITE_VERIFIED));
            const Disk travel = memory.disk;
            RetryResult();
            CHECK(memory.disk==travel && !story.result.progress.selecting);
            CheckWorker(uncertain ? slot : 0,uncertain ? before : next);
        }
        for (const auto &file : original)
            if (file.first!=indexFile) CHECK(memory.disk.at(file.first)==file.second);
        memory.disk.clear();
    }
}
} // namespace ResultTests

void FinalReadback(Save ending) {
    const Disk route = memory.disk;
    for (auto fault : {MemoryFS::Unavailable, MemoryFS::IncompleteRead}) {
        memory.disk.clear();
        Save before = ending, pending = ending, out = ending;
        before.progress.ending = 0;
        before.progress.completed &= ~JAR_CP_Bit(JAR_CP_KOR2);
        CHECK(JAR_CS_Write(party,0,&before,nullptr));
        char stamp[JAR_CS_STAMP] = {}, pin[JAR_CS_STAMP] = {};
        memory.Fail(secondCommit,fault,2);
        CHECK(JAR_CS_WriteTracked(party,0,&pending,nullptr,nullptr,pin,&before,stamp)==JAR_CS_WRITE_UNCERTAIN);
        const Disk both = memory.disk;
        CHECK(*pin && *stamp && memory.fault==MemoryFS::None);
        CHECK(!JAR_CS_ConfirmResult(party,pin,&out));
        // An unreadable marker must not promote the earlier unfinished
        // campaign. Once available it must verify without a new write.
        memory.Fail(secondCommit,fault,2);
        CHECK(!JAR_CS_ConfirmResult(party,stamp,&out));
        CHECK(JAR_CS_ConfirmResult(party,stamp,&out));
        CHECK(out.indexPending && out.generation==2 && Metadata(out)==Metadata(ending));
        CHECK(memory.disk==both && JAR_CS_RefreshIndex(party,0));
        CHECK(memory.Text(indexFile)==std::string("kor2 ")+std::to_string(JAR_CP_Count(&ending.progress))+" 4\n");
        // A different result, even with the same generation and side,
        // cannot stand in for the missing commit.
        memory.disk.erase(secondCommit);
        memory.disk.erase(second);
        pending.character[0].armor = 10;
        CHECK(JAR_CS_Write(party,0,&pending,nullptr) && pending.generation==2);
        CHECK(!JAR_CS_ConfirmResult(party,stamp,&out));
    }
    memory.disk = route;
}

void Route() {
    // Checkpoint every selection, optional early return, the fork and credits.
    for (bool remixed : {false, true}) for (int side : {JAR_CP_LIGHT, JAR_CP_DARK}) {
        Save s = Fixture(), restored = {};
        if (remixed) s.random = {JAR_CR_MASK, INT_MAX, side == JAR_CP_DARK ? 1 : 0};
        int steps = 0;
        while (true) {
            CHECK(++steps < 60);
            const int map = s.progress.current;
            CHECK(JAR_CS_Write(party, 0, &s, nullptr));
            CHECK(JAR_CS_Read(party, 0, &restored, nullptr, 0));
            CHECK(Metadata(restored) == Metadata(s));
            CHECK(JAR_CR_Same(&restored.random,&s.random));
            s = restored;
            auto &p = s.progress;
            if (p.ending) {
                CHECK(p.ending == side && map == JAR_CP_KOR2);
                FinalReadback(s);
                CHECK(memory.Text(indexFile) == (side == 1 ? "kor2 31 4\n" : "kor2 34 4\n"));
                break;
            }
            if (p.selecting) {
                const int n = JAR_CP_TierCount(&p, p.tier);
                const int choice = n < (side == 1 ? 4 : 5) ?
                    JAR_CP_TierMap(p.tier, n) : JAR_CP_Academy(p.tier);
                CHECK(JAR_CP_Choose(&p, choice));
            } else if (map == JAR_CP_TASPIR2 && !p.side) {
                CHECK(JAR_CP_SetSide(&p, side));
            } else {
                CHECK(JAR_CP_Complete(&p));
            }
        }
        memory.disk.clear();
    }
}

void ActiveRetryBank() {
    const unsigned char safe[] = {1,2,3}, lethal[] = {5,6,7};
    for (int slot : {0,2}) for (int bank : {0,1}) for (bool uncertain : {false,true}) {
        char body[JAR_CS_PATH], marker[JAR_CS_PATH], other[JAR_CS_PATH], commit[JAR_CS_PATH];
        JAR_CS_Paths(slot,bank,body,marker);
        JAR_CS_Paths(slot,bank^1,other,commit);
        char pin[JAR_CS_STAMP] = {}, active[JAR_CS_STAMP];
        Save entry = Fixture(), retry = entry, out = {};
        retry.worldVersion = JAR_CS_PARTY_FORMAT;
        retry.worldBytes = sizeof(safe);
        if (bank) CHECK(JAR_CS_Write(party,slot,&retry,safe));
        CHECK(JAR_CS_Write(party,slot,&retry,safe));
        CHECK(JAR_CS_Arrival(party,slot,&retry,&entry,1));
        JAR_CS_Stamp(active,retry.generation,retry.sealCRC);

        // A newer bank can be readable even though the party returned
        // to the earlier one, or the host never got a verified commit.
        Save newer = retry;
        newer.random = {JAR_CR_MASK,73,1};
        if (uncertain) {
            memory.disk.erase(commit);
            memory.Fail(commit,MemoryFS::Unavailable,2);
            CHECK(JAR_CS_WriteAfter(party,slot,&newer,lethal,nullptr,pin,&retry)==JAR_CS_WRITE_UNCERTAIN);
            CHECK(slot ? !*pin : !std::strcmp(active,pin));
        } else {
            CHECK(JAR_CS_Write(party,slot,&newer,lethal));
            CHECK(JAR_CS_Previous(party,slot,&out,nullptr,0) && out.sealCRC==retry.sealCRC);
        }
        CHECK(JAR_CS_Read(party,slot,&out,nullptr,0) && out.generation==retry.generation+1);
        const Disk both = memory.disk;
        auto intact = [&] {
            unsigned char restored[sizeof(safe)] = {};
            CHECK(memory.disk.at(body)==both.at(body) && memory.disk.at(marker)==both.at(marker));
            CHECK(JAR_CS_ReadStamped(party,slot,active,&out,restored,sizeof(restored)));
            CHECK(!std::memcmp(restored,safe,sizeof(safe)) && !out.random.flags);
            Save arrival = {};
            CHECK(JAR_CS_Arrival(party,slot,&out,&arrival,0) && Metadata(arrival)==Metadata(entry));
        };
        Save next = retry;
        next.random = {JAR_CR_MASK,16777217,1};
        for (auto fault : {MemoryFS::Full,MemoryFS::Short,MemoryFS::Mismatch}) {
            for (const char *target : {other,commit}) {
                memory.disk = both;
                memory.Fail(target,fault);
                CHECK(JAR_CS_WriteAfter(party,slot,&next,safe,nullptr,pin,&retry)==JAR_CS_WRITE_FAILED);
                CHECK(memory.fault==MemoryFS::None);
                intact();
            }
        }
        // A vanished retry stamp cannot authorize writing over a
        // surviving bank. This includes a missing whole pair.
        for (int missing : {1,2,3}) {
            memory.disk = both;
            if (missing & 1) memory.disk.erase(body);
            if (missing & 2) memory.disk.erase(marker);
            const Disk remaining = memory.disk;
            CHECK(JAR_CS_WriteAfter(party,slot,&next,safe,nullptr,pin,&retry)==JAR_CS_WRITE_FAILED);
            CHECK(memory.disk==remaining);
        }
        memory.disk = both;
        CHECK(JAR_CS_WriteAfter(party,slot,&next,safe,nullptr,pin,&retry)==JAR_CS_WRITE_VERIFIED);
        // Until the worker reports the new stamp, its supervisor can
        // still request the old one even when both files are complete.
        intact();
        CHECK(!*pin && next.generation==retry.generation+2);
        CHECK(JAR_CS_Read(party,slot,&out,nullptr,0) && out.random.seed==16777217);
        memory.disk.clear();
    }
}

void RecoveredAutoAfterManual() {
    const unsigned char safe[] = {1,2,3}, lethal[] = {5,6,7};
    for (int reason : {0,1}) {
        Save s = Fixture(), active = {}, out = {};
        s.worldVersion = JAR_CS_PARTY_FORMAT;
        s.worldBytes = sizeof(safe);
        CHECK(JAR_CS_Write(party,0,&s,safe));
        active = s;
        CHECK(JAR_CS_Write(party,0,&s,lethal));
        // Either the party chose the earlier checkpoint explicitly,
        // or reopening a damaged journal recovered its other bank.
        char pin[JAR_CS_STAMP] = {};
        JAR_CS_KeepRecoveredAuto(0,&active,0,pin);
        CHECK(!*pin);
        active.recovered = reason;
        JAR_CS_KeepRecoveredAuto(0,&active,!reason,pin);
        CHECK(*pin);
        Save manual = active;
        CHECK(JAR_CS_WriteAfter(party,2,&manual,safe,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
        JAR_CS_KeepRecoveredAuto(2,&manual,1,pin);
        CHECK(JAR_CS_AutoFallback(party,pin,&out) && out.sealCRC==active.sealCRC);
        memory.Fail(second,MemoryFS::Short);
        CHECK(JAR_CS_WriteAfter(party,0,&manual,lethal,nullptr,pin,nullptr)==JAR_CS_WRITE_FAILED);
        CHECK(memory.fault==MemoryFS::None && JAR_CS_AutoFallback(party,pin,&out));
        CHECK(out.sealCRC==active.sealCRC);
        CHECK(JAR_CS_WriteAfter(party,0,&manual,lethal,nullptr,pin,nullptr)==JAR_CS_WRITE_VERIFIED);
        CHECK(!*pin && manual.generation==3);
        CHECK(JAR_CS_Previous(party,0,&out,nullptr,0) && out.sealCRC==active.sealCRC);
        memory.disk.clear();
    }
}

void EarlierCheckpoint() {
    const unsigned char safe[] = {1,2,3}, lethal[] = {5,6,7};
    unsigned char restored[sizeof(safe)] = {};
    Save s = Fixture(), previous = {};
    s.worldVersion = JAR_CS_PARTY_FORMAT;
    s.worldBytes = sizeof(safe);
    CHECK(JAR_CS_Write(party,0,&s,safe));
    CHECK(!JAR_CS_Previous(party,0,&previous,nullptr,0));
    CHECK(JAR_CS_Write(party,0,&s,lethal));
    CHECK(!JAR_CS_Previous("other",0,&previous,nullptr,0));
    CHECK(!JAR_CS_Previous(party,0,&previous,restored,sizeof(safe)-1));
    CHECK(JAR_CS_Previous(party,0,&previous,restored,sizeof(safe)));
    CHECK(previous.generation==1 && !std::memcmp(restored,safe,sizeof(safe)));
    CHECK(JAR_CS_Read(party,0,&s,restored,sizeof(restored)));
    CHECK(s.generation==2 && !std::memcmp(restored,lethal,sizeof(lethal)));
    CHECK(JAR_CS_Write(party,0,&s,safe));
    CHECK(JAR_CS_Previous(party,0,&previous,restored,sizeof(safe)));
    CHECK(previous.generation==2 && !std::memcmp(restored,lethal,sizeof(lethal)));
    memory.disk[second].back() ^= 1;
    CHECK(!JAR_CS_Previous(party,0,&previous,nullptr,0));
    CHECK(JAR_CS_Read(party,0,&s,nullptr,0) && s.generation==3);
    memory.disk.clear();
}

void ArrivalRecovery() {
    const char a[] = "campaign/slot-2-a-entry.dat", b[] = "campaign/slot-2-b-entry.dat";
    const unsigned char safe[] = {1,2,3}, lethal[] = {5,6,7};
    unsigned char restored[sizeof(safe)] = {};
    Save entry = Fixture(), owner = entry, out = {}, previous = {};
    owner.worldVersion = JAR_CS_PARTY_FORMAT;
    owner.worldBytes = sizeof(safe);
    owner.character[0].health = 1;
    CHECK(JAR_CS_Write(party,2,&owner,safe));
    CHECK(!JAR_CS_Previous(party,2,&out,nullptr,0));
    CHECK(!JAR_CS_Arrival(party,2,&owner,&out,0));
    CHECK(!JAR_CS_Arrival(party,2,&owner,&owner,1));
    CHECK(JAR_CS_Arrival(party,2,&owner,&entry,1));
    CHECK(JAR_CS_Arrival(party,2,&owner,&out,0) && Metadata(out)==Metadata(entry));
    CHECK(!JAR_CS_Arrival("other",2,&owner,&out,0));
    CHECK(!JAR_CS_Arrival(party,1,&owner,&out,0));
    const auto firstEntry = memory.disk.at(a);

    CHECK(JAR_CS_Write(party,2,&owner,lethal));
    CHECK(!JAR_CS_Previous(party,2,&previous,restored,sizeof(safe)-1));
    CHECK(JAR_CS_Previous(party,2,&previous,restored,sizeof(safe)));
    CHECK(previous.generation==1 && !std::memcmp(restored,safe,sizeof(safe)));
    CHECK(JAR_CS_Arrival(party,2,&previous,&out,0) && Metadata(out)==Metadata(entry));
    memory.disk[b] = firstEntry;
    CHECK(!JAR_CS_Arrival(party,2,&owner,&out,0));
    for (auto fault : {MemoryFS::Full, MemoryFS::Short, MemoryFS::Mismatch}) {
        memory.Fail(b,fault);
        CHECK(!JAR_CS_Arrival(party,2,&owner,&entry,1));
        CHECK(memory.fault==MemoryFS::None && !JAR_CS_Arrival(party,2,&owner,&out,0));
        CHECK(JAR_CS_Read(party,2,&out,restored,sizeof(restored)) && out.generation==2);
        CHECK(!std::memcmp(restored,lethal,sizeof(lethal)));
    }
    CHECK(JAR_CS_Arrival(party,2,&owner,&entry,1));
    memory.disk[b].back() ^= 1;
    CHECK(!JAR_CS_Arrival(party,2,&owner,&out,0));
    CHECK(JAR_CS_Write(party,2,&owner,safe) && owner.generation==3);
    CHECK(memory.disk.at(a)==firstEntry && !JAR_CS_Arrival(party,2,&owner,&out,0));
    CHECK(JAR_CS_Previous(party,2,&previous,nullptr,0) && previous.generation==2);
    memory.disk.clear();
}

void OfflineMembers() {
    storyPersonal_t original[JAR_CS_RECORDS] = {}, loaded[JAR_CS_RECORDS] = {};
    jarCheckpointStream_t st;
    const unsigned active = 1u;
    const int legacy = JAR_CS_PARTY_BODIES;
    const int current = JAR_CS_PARTY_FORMAT;
    const int sentinel = 0x3210; // prefix of the following world stream
    unsigned char data[256] = {};
    auto encode = [&](int version) {
        JAR_CKBegin(&st,data,sizeof(data));
        JAR_PO_Stream(&st,original,version,JAR_CS_RECORDS,active);
        JAR_CKPut(&st,sentinel);
        return JAR_CKFinish(&st,JAR_CS_PARTY_MAGIC,version);
    };
    auto decode = [&](int n, int version, int records, unsigned playing) {
        CHECK(JAR_CKOpen(&st,data,n,JAR_CS_PARTY_MAGIC,version));
        JAR_PO_Stream(&st,loaded,version,records,playing);
        return st.ok && JAR_CKGet(&st)==sentinel && st.pos==n;
    };
    loaded[3].waiting = 1;
    const int plain = encode(legacy);
    CHECK(plain==JAR_CHECKPOINT_HEADER+4 && decode(plain,legacy,4,active));
    CHECK(!JAR_PO_Mask(loaded) && !encode(current));
    original[2] = {1,-17,0,23};
    original[15] = {1,777,1,0};
    CHECK(!encode(legacy));
    const int n = encode(current);
    CHECK(n==plain+4+2*12 && decode(n,current,16,active));
    CHECK(JAR_PO_Mask(loaded)==((1u<<2)|(1u<<15)));
    CHECK(loaded[2].score==-17 && loaded[2].holster==0 && loaded[2].force==23);
    CHECK(loaded[15].score==777 && loaded[15].holster==1 && loaded[15].force==0);
    CHECK(!decode(n,current,15,active) && !decode(n,current,16,active|(1u<<2)));
    for (int len=JAR_CHECKPOINT_HEADER; len<n-4; ++len) {
        CHECK(JAR_CKOpen(&st,data,n,JAR_CS_PARTY_MAGIC,current));
        st.size = len;
        JAR_PO_Stream(&st,loaded,current,16,active);
        CHECK(!st.ok);
    }
    for (int i=1; i<JAR_CS_RECORDS; ++i)
        original[i] = {1,100+i,i%3,i*4};
    const int full = encode(current);
    CHECK(full==plain+4+15*12 && decode(full,current,16,active));
    CHECK(JAR_PO_Mask(loaded)==0xfffeu && loaded[15].score==115);
    Save s = Fixture(), restored = {};
    s.players = 1;
    s.worldBytes = full;
    s.worldVersion = current;
    CHECK(JAR_CS_Write(party,0,&s,data));
    std::memset(data,0,sizeof(data));
    CHECK(JAR_CS_Read(party,0,&restored,data,sizeof(data)));
    CHECK(restored.character[15].ammo[28]==984 && restored.character[15].health==75);
    CHECK(decode(restored.worldBytes,restored.worldVersion,restored.records,active));
    CHECK(loaded[15].score==115 && loaded[15].force==60);
    memory.disk.clear();
    original[1].force = -1;
    CHECK(!encode(current));
    original[1].force = 1001;
    CHECK(!encode(current));
    original[1].force = 80;
    original[1].holster = 3;
    CHECK(!encode(current));
}

void PayloadLimit() {
    Bytes input(JAR_CS_WORLD_MAX), output(JAR_CS_WORLD_MAX);
    for (size_t i = 0; i < input.size(); ++i) input[i] = static_cast<unsigned char>((i*31u+71u) & 255u);
    Save s = Fixture(), restored = {};
    s.worldVersion = 163;
    s.worldBytes = JAR_CS_WORLD_MAX;
    CHECK(JAR_CS_Write(party, 9, &s, input.data()));
    CHECK(JAR_CS_Read(party, 9, &restored, nullptr, 0) && restored.worldBytes == JAR_CS_WORLD_MAX);
    CHECK(JAR_CS_Read(party, 9, &restored, output.data(), JAR_CS_WORLD_MAX));
    CHECK(restored.worldVersion == 163 && input == output && Metadata(restored) == Metadata(s));
    memory.disk.clear();
}
// Emit a deterministic briefing for the two-client equipment smoke test.
// Only this test binary constructs profiles. No live server command can
// select an unearned mission or read the owner's campaign folder.
int Briefing(int records, int target = JAR_CP_T1_INTER, bool menu = false, bool newerWorld = false,
             int side = JAR_CP_LIGHT, const char *profile = "test", const char *options = nullptr) {
    Save s = {};
    if (options) CHECK(JAR_CR_Decode(options,&s.random));
    auto &p = s.progress;
    CHECK(JAR_CP_Map(target) && JAR_CP_New(&p));
    for (int i = 0; p.current != target; ++i) {
        CHECK(i < 2 * JAR_CP_COUNT && !p.ending);
        if (p.selecting) {
            const int n = JAR_CP_TierCount(&p, p.tier);
            const int choice = n < JAR_CP_JOBS ? JAR_CP_TierMap(p.tier, n) : JAR_CP_Academy(p.tier);
            CHECK(JAR_CP_Choose(&p, choice));
        } else {
            if (p.current == JAR_CP_TASPIR2) CHECK(JAR_CP_SetSide(&p, side));
            CHECK(JAR_CP_Complete(&p));
        }
    }
    s.players = 1;
    s.records = records;
    for (int i=0; i<records; ++i) {
        auto &c = s.character[i];
        std::snprintf(c.guid, sizeof(c.guid), "%032x", unsigned(i+1));
        std::snprintf(c.model, sizeof(c.model), "kyle/default");
        std::snprintf(c.saber[0], sizeof(c.saber[0]), "single_1");
        std::snprintf(c.saber[1], sizeof(c.saber[1]), "none");
        for (auto &blade : c.blade) std::snprintf(blade, sizeof(blade), "4");
        for (int &value : c.rgba) value = 255;
        c.force[0] = c.force[1] = 1;
        c.forceSide = 1;
        c.forceRank = 7;
        c.saberStyle = 2;
        c.knownStyles = 4;
        c.health = c.maxHealth = 100;
        c.weapon = 3;
        c.weapons = (1u<<3) | (1u<<4);
    }
    if (newerWorld) {
        unsigned char data[JAR_CHECKPOINT_HEADER+4];
        jarCheckpointStream_t stream;
        s.worldVersion = JAR_CS_PARTY_FORMAT + 1;
        CHECK(!JAR_CS_PartySupported(s.worldVersion));
        JAR_CKBegin(&stream,data,sizeof(data));
        JAR_CKPut(&stream,1);
        s.worldBytes = JAR_CKFinish(&stream,JAR_CS_PARTY_MAGIC,s.worldVersion);
        CHECK(s.worldBytes == sizeof(data));
        CHECK(JAR_CKOpen(&stream,data,s.worldBytes,JAR_CS_PARTY_MAGIC,s.worldVersion));
        CHECK(JAR_CS_Write("otherparty",0,&s,data));
    } else if (menu) {
        // Emit two generations with distinct roster sizes for the actual
        // controller. The test can make either generation unavailable.
        for (int slot = 0; slot < JAR_CS_SLOTS; ++slot) {
            s.players = 1;
            CHECK(JAR_CS_Write("test_party",slot,&s,nullptr));
            s.players = 2;
            CHECK(JAR_CS_Write("test_party",slot,&s,nullptr));
        }
    } else {
        CHECK(JAR_CS_Write(profile,0,&s,nullptr));
    }
    for (const auto &file : memory.disk) {
        std::printf("%s ", file.first.c_str());
        for (unsigned char b : file.second) std::printf("%02x", unsigned(b));
        std::printf("\n");
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc > 1) {
        try {
            // Each concurrent graphical test needs its own party in both
            // the slot header and the host profile. Keep the old CLI too.
            if ((argc == 3 || argc == 4) && !std::strcmp(argv[1],"--mission"))
                return Briefing(1,JAR_CP_MapId(argv[2]),false,false,JAR_CP_LIGHT,
                                argc == 4 ? argv[3] : "test");
            if (argc == 5 && (!std::strcmp(argv[1],"--remix") || !std::strcmp(argv[1],"--remix-dark"))) {
                const int side = !std::strcmp(argv[1],"--remix-dark") ? JAR_CP_DARK : JAR_CP_LIGHT;
                return Briefing(1,JAR_CP_MapId(argv[2]),false,false,side,argv[3],argv[4]);
            }
            if (argc == 3 && !std::strcmp(argv[1],"--mission-dark"))
                return Briefing(1,JAR_CP_MapId(argv[2]),false,false,JAR_CP_DARK);
            if (argc != 2) return 1;
            if (!std::strcmp(argv[1],"--briefing") || !std::strcmp(argv[1],"--full-party"))
                return Briefing(!std::strcmp(argv[1],"--briefing") ? 1 : JAR_CS_RECORDS,
                                JAR_CP_T1_INTER, false, false, JAR_CP_LIGHT, "equipment");
            if (!std::strcmp(argv[1],"--index")) return Briefing(2, JAR_CP_T1_INTER, true);
            if (!std::strcmp(argv[1],"--newer-world")) return Briefing(1, JAR_CP_T1_INTER, false, true);
        } catch (const std::exception &e) {
            std::fprintf(stderr,"FAIL: %s\n",e.what());
        }
        return 1;
    }
    return RunTests("campaign save journal and rollback", [] {
        CHECK(JAR_CS_PartySupported(1) && JAR_CS_PartySupported(2));
        CHECK(!JAR_CS_PartySupported(0) && !JAR_CS_PartySupported(3));
        GuestRecords();
        ValidateFields();
        RandomSettings();
        RuleOverrides();
        Slots();
        Failures();
        CommitReadback();
        ProtectReadableGeneration();
        QueuedGeneration();
        RetryAcrossMapLoad();
        WorkerRecovery();
        ManualRetryFallback();
        OrphanedBody();
        KeepConfirmedAuto();
        ResultTests::DebriefRecovery();
        Route();
        ActiveRetryBank();
        RecoveredAutoAfterManual();
        EarlierCheckpoint();
        ArrivalRecovery();
        OfflineMembers();
        PayloadLimit();
        CHECK(memory.open.empty() && memory.disk.empty());
    });
}
