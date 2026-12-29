// SPDX-License-Identifier: GPL-2.0-only
// Include once after g_local.h. The campaign manager supplies the isolated
// fs_homepath and permits one writer per party. No client names or network
// addresses enter the save format or the slot browser.
#include "g_jar_campaign_save.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum {
    JAR_CS_CLASSIC = 1, JAR_CS_RANDOM = 2, JAR_CS_FORMAT = 3, JAR_CS_META_MAX = 12 * 1024,
    JAR_CS_SEAL_BYTES = 64, JAR_CS_BLOCK = 16 * 1024,
    JAR_CS_PATH = 48, JAR_CS_STAMP = 26
};

typedef struct {
    uint64_t generation;
    int format, metaBytes, worldVersion, worldBytes;
    uint32_t metaCRC, worldCRC, sealCRC;
} jarCsSeal_t;

typedef struct {
    unsigned char *buf;
    int size, used, writing;
} jarCsStream_t;

static int JAR_CS_Hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int JAR_CS_GuidValid(const char *guid) {
    int i, nonzero = 0;
    if (!guid) return 0;
    for (i = 0; i < 32; ++i) {
        if (!JAR_CS_Hex(guid[i])) return 0;
        if (guid[i] != '0') nonzero = 1;
    }
    return nonzero && guid[32] == 0;
}

int JAR_CS_Find(const jarCampaignSave_t *save, const char *guid) {
    int i;
    if (!save || !JAR_CS_GuidValid(guid) || save->records < 0 || save->records > JAR_CS_RECORDS) return -1;
    for (i = 0; i < save->records; ++i) {
        if (JAR_CS_GuidValid(save->character[i].guid) &&
            JAR_CP_Same(guid, save->character[i].guid)) return i;
    }
    return -1;
}

typedef struct {
    const char *profile, *local;
} jarCsGuest_t;

// Two guests can share a profile. Their connections survive map loads,
// but the order in which they enter the game can change. Prefer an
// existing local character even before the other guest enters. In a save
// from before the duplicate joined, reserve the profile for a peer
// without its own private ID. If both have IDs, neither should keep
// the other from reclaiming the profile.
static const char *JAR_CS_ReturningGuest(const jarCampaignSave_t *save, const char *profile,
                                         const char *local, const jarCsGuest_t peers[JAR_CS_PLAYERS]) {
    if (!JAR_CS_GuidValid(local)) return profile;
    if (JAR_CS_Find(save,local) >= 0) return local;
    for (int i=0; i<JAR_CS_PLAYERS; ++i)
        if (JAR_CP_Same(peers[i].profile,profile) && !JAR_CS_GuidValid(peers[i].local)) return local;
    return profile;
}

static int JAR_CS_Key(const char *party, int slot, char key[17]) {
    int n;
    if (!party || !party[0] || slot < 0 || slot >= JAR_CS_SLOTS) return 0;
    memset(key, 0, 17);
    for (n = 0; party[n]; ++n) {
        char c = party[n];
        if (n >= 16) return 0;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if ((c < 'a' || c > 'z') && (c < '0' || c > '9') && c != '-' && c != '_') return 0;
        key[n] = c;
    }
    return 1;
}

static int JAR_CS_Asset(const char *s, int model) {
    int i;
    if (s[0] == '/') return 0;
    for (i = 0; i < 64; ++i) {
        const char c = s[i];
        if (!c) return 1;
        if (c == '.' && i && s[i-1] == '.') return 0;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '-' || c == '+' || c == '.' || (model && (c == '/' || c == '|'))) continue;
        return 0;
    }
    return 0;
}

static int JAR_CS_Blade(const char *s) {
    int i;
    if (!s[0]) return 1;
    if (s[0] != '#') return s[0] >= '0' && s[0] <= '5' && !s[1];
    for (i = 1; i <= 6; ++i) if (!JAR_CS_Hex(s[i])) return 0;
    return !s[7];
}

static int JAR_CS_Range(const int *values, int count, int limit) {
    int i;
    for (i = 0; i < count; ++i) if (values[i] < 0 || values[i] > limit) return 0;
    return 1;
}

static int JAR_CS_CharacterValid(const jarCampaignCharacter_t *c) {
    int i;
    if (!JAR_CS_GuidValid(c->guid) || !JAR_CS_Asset(c->model, 1)) return 0;
    for (i = 0; i < 2; ++i) if (!JAR_CS_Asset(c->saber[i], 0) || !JAR_CS_Blade(c->blade[i])) return 0;
    return JAR_CS_Range(c->rgba, 4, 255) && JAR_CS_Range(c->saberColor, 2, 5) &&
           JAR_CS_Range(c->force, JAR_CS_FORCE, 3) && c->forceSide >= 0 && c->forceSide <= 2 &&
           c->forceRank >= 0 && c->forceRank <= 7 && c->saberStyle >= 0 && c->saberStyle <= 7 &&
           c->knownStyles >= 0 && c->knownStyles <= 255 &&
           JAR_CS_Range(c->missionGear, 3, JAR_CS_AMMO-1) &&
           c->missionSerial >= 0 && c->missionSerial <= JAR_CP_COUNT &&
           c->maxHealth >= 0 && c->maxHealth <= 200 && c->health >= 0 && c->health <= 200 &&
           c->armor >= 0 && c->armor <= 200 && JAR_CS_Range(c->ammo, JAR_CS_AMMO, 999) &&
           c->weapon >= 0 && c->weapon < JAR_CS_AMMO &&
           !(c->weapons >> JAR_CS_AMMO) && !(c->holdables >> 16);
}

static int JAR_CS_WorldValid(int version, int bytes) {
    if (bytes == 0) return version == 0;
    return version > 0 && bytes > 0 && bytes <= JAR_CS_WORLD_MAX;
}

static int JAR_CS_SaveFormat(const jarCampaignSave_t *s) {
    if (s->hasOverride) return JAR_CS_FORMAT;
    return s->random.flags ? JAR_CS_RANDOM : JAR_CS_CLASSIC;
}

static int JAR_CS_Valid(const jarCampaignSave_t *s) {
    int i;
    if (!s || !JAR_CP_Validate(&s->progress) || s->players < 1 || s->players > JAR_CS_PLAYERS ||
        s->records < s->players || s->records > JAR_CS_RECORDS ||
        !JAR_CS_WorldValid(s->worldVersion, s->worldBytes) || !JAR_CR_Valid(&s->random) ||
        (s->hasOverride && (s->hasOverride != 1 || !JAR_CR_Valid(&s->overrideRules) ||
                           JAR_CR_Same(&s->overrideRules,&s->random))) ||
        (s->nextShot && (!(s->random.flags & JAR_CR_SHOTS) || !s->random.mode))) return 0;
    for (i = 0; i < s->records; ++i) {
        const jarCampaignCharacter_t *c = &s->character[i];
        if (!JAR_CS_CharacterValid(c) || JAR_CS_Find(s, c->guid) != i) return 0;
    }
    return 1;
}

// Incremental CRC-32 for accidental corruption and interrupted writes.
static uint32_t JAR_CS_CRC(uint32_t value, const void *src, int size) {
    static uint32_t table[256];
    static int ready;
    int i;
    const unsigned char *bytes = (const unsigned char *)src;
    if (!ready) {
        for (i = 0; i < 256; ++i) {
            uint32_t v = (uint32_t)i;
            int bit;
            for (bit = 0; bit < 8; ++bit) v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
            table[i] = v;
        }
        ready = 1;
    }
    value = ~value;
    for (i = 0; i < size; ++i) value = table[(value ^ bytes[i]) & 255u] ^ (value >> 8);
    return ~value;
}

static void JAR_CS_Put(unsigned char *p, uint32_t value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static uint32_t JAR_CS_Get(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int JAR_CS_U32(jarCsStream_t *io, uint32_t *field) {
    if (io->size - io->used < 4) return 0;
    if (io->writing) JAR_CS_Put(io->buf + io->used, *field);
    else *field = JAR_CS_Get(io->buf + io->used);
    io->used += 4;
    return 1;
}

static int JAR_CS_U64(jarCsStream_t *io, uint64_t *field) {
    uint32_t low = (uint32_t)*field, high = (uint32_t)(*field >> 32);
    if (!JAR_CS_U32(io, &low) || !JAR_CS_U32(io, &high)) return 0;
    if (!io->writing) *field = low | ((uint64_t)high << 32);
    return 1;
}

static int JAR_CS_Int(jarCsStream_t *io, int *field, int count) {
    int i;
    for (i = 0; i < count; ++i) {
        uint32_t v = (uint32_t)field[i];
        if (!JAR_CS_U32(io, &v) || v > INT_MAX) return 0;
        if (!io->writing) field[i] = (int)v;
    }
    return 1;
}

static int JAR_CS_String(jarCsStream_t *io, char *field, int size) {
    int n;
    unsigned char *bytes;
    if (io->size - io->used < size) return 0;
    bytes = io->buf + io->used;
    io->used += size;
    if (io->writing) {
        for (n = 0; n < size && field[n]; ++n) bytes[n] = (unsigned char)field[n];
        if (n == size) return 0;
        memset(bytes+n, 0, size-n);
    } else {
        for (n = 0; n < size && bytes[n]; ++n) field[n] = (char)bytes[n];
        if (n == size) return 0;
        field[n] = 0;
        for (; n < size; ++n) if (bytes[n]) return 0;
    }
    return 1;
}

// All fields have explicit wire widths. Padding, stale string tails, inactive
// records, local server roles and runtime pointers never enter the stream.
static int JAR_CS_Metadata(jarCampaignSave_t *s, unsigned char *bytes, int size, int writing) {
    jarCsStream_t io = {bytes, size, 0, writing};
    jarCampaignProgress_t *p = &s->progress;
    int i;
    if (!JAR_CS_U64(&io, &p->completed) || !JAR_CS_Int(&io, &p->current, 1) ||
        !JAR_CS_Int(&io, &p->tier, 1) || !JAR_CS_Int(&io, &p->side, 1) ||
        !JAR_CS_Int(&io, &p->ending, 1) || !JAR_CS_Int(&io, &p->selecting, 1) ||
        !JAR_CS_Int(&io, &s->players, 1) || !JAR_CS_Int(&io, &s->records, 1) ||
        s->records < 1 || s->records > JAR_CS_RECORDS) return 0;
    for (i = 0; i < s->records; ++i) {
        jarCampaignCharacter_t *c = &s->character[i];
        if (!JAR_CS_String(&io, c->guid, 33) || !JAR_CS_String(&io, c->model, 64) ||
            !JAR_CS_String(&io, c->saber[0], 64) || !JAR_CS_String(&io, c->saber[1], 64) ||
            !JAR_CS_String(&io, c->blade[0], 16) || !JAR_CS_String(&io, c->blade[1], 16) ||
            !JAR_CS_Int(&io, c->rgba, 4) || !JAR_CS_Int(&io, c->saberColor, 2) ||
            !JAR_CS_Int(&io, c->force, JAR_CS_FORCE) || !JAR_CS_Int(&io, &c->forceSide, 1) ||
            !JAR_CS_Int(&io, &c->forceRank, 1) || !JAR_CS_Int(&io, &c->saberStyle, 1) ||
            !JAR_CS_Int(&io, &c->knownStyles, 1) || !JAR_CS_Int(&io, c->missionGear, 3) ||
            !JAR_CS_Int(&io, &c->missionSerial, 1) || !JAR_CS_Int(&io, &c->maxHealth, 1) ||
            !JAR_CS_Int(&io, &c->health, 1) || !JAR_CS_Int(&io, &c->armor, 1) ||
            !JAR_CS_Int(&io, c->ammo, JAR_CS_AMMO) || !JAR_CS_Int(&io, &c->weapon, 1) ||
            !JAR_CS_U32(&io, &c->weapons) || !JAR_CS_U32(&io, &c->holdables)) return 0;
    }
    // Unedited maps retain their original v1/v2 bytes. Only v3 includes a
    // second triplet. Either triplet may be Off, so presence is structural.
    if (writing ? s->random.flags || s->hasOverride : io.used != size) {
        if (!JAR_CS_Int(&io,&s->random.flags,1) ||
            !JAR_CS_Int(&io,&s->random.seed,1) || !JAR_CS_Int(&io,&s->random.mode,1) ||
            !JAR_CS_U32(&io,&s->nextShot)) return 0;
        if (!writing) s->hasOverride = io.used != size;
        if (s->hasOverride) {
            if (!JAR_CS_Int(&io,&s->overrideRules.flags,1) ||
                !JAR_CS_Int(&io,&s->overrideRules.seed,1) ||
                !JAR_CS_Int(&io,&s->overrideRules.mode,1)) return 0;
        } else if (!s->random.flags) return 0;
    }
    return io.used;
}

// Each generation has a body and a 64-byte commit record. Only publish that
// record after closing, reopening and byte-comparing the complete body. The
// other generation stays untouched throughout. The text index is advisory.
static void JAR_CS_Paths(int slot, int bank, char *body, char *commit) {
    const char tag = bank ? 'b' : 'a';
    snprintf(body, JAR_CS_PATH, "campaign/slot-%d-%c.dat", slot, tag);
    snprintf(commit, JAR_CS_PATH, "campaign/slot-%d-%c-commit.dat", slot, tag);
}

// A failed read does not imply an empty slot. A stopped write can leave
// a body without a commit, or a summary without a usable generation.
static int JAR_CS_Present(int slot) {
    char files[5][JAR_CS_PATH];
    int i;
    if (slot < 0 || slot >= JAR_CS_SLOTS) return 0;
    snprintf(files[0], JAR_CS_PATH, "campaign/slot-%d.txt", slot);
    JAR_CS_Paths(slot, 0, files[1], files[2]);
    JAR_CS_Paths(slot, 1, files[3], files[4]);
    for (i = 0; i < 5; ++i) {
        fileHandle_t file = 0;
        trap->FS_Open(files[i], &file, FS_READ);
        if (file) {
            trap->FS_Close(file);
            return 1;
        }
    }
    return 0;
}

static int JAR_CS_Store(const char *path, const void *first, int firstSize, const void *last, int lastSize) {
    fileHandle_t file = 0;
    int ok;
    trap->FS_Open(path, &file, FS_WRITE);
    if (!file) return 0;
    ok = trap->FS_Write(first, firstSize, file) == firstSize &&
         (!lastSize || trap->FS_Write(last, lastSize, file) == lastSize);
    trap->FS_Close(file);
    return ok;
}

static int JAR_CS_Compare(fileHandle_t file, const void *input, int size) {
    const unsigned char *data = (const unsigned char *)input;
    unsigned char chunk[JAR_CS_BLOCK];
    while (size > 0) {
        const int n = size < JAR_CS_BLOCK ? size : JAR_CS_BLOCK;
        if (trap->FS_Read(chunk, n, file) != n || memcmp(chunk, data, n)) return 0;
        size -= n;
        data += n;
    }
    return 1;
}

static int JAR_CS_Matches(const char *path, const void *first, int firstSize, const void *last, int lastSize) {
    fileHandle_t file = 0;
    const int size = trap->FS_Open(path, &file, FS_READ);
    int ok;
    if (!file) return 0;
    ok = size == firstSize + lastSize && JAR_CS_Compare(file, first, firstSize) &&
         JAR_CS_Compare(file, last, lastSize);
    trap->FS_Close(file);
    return ok;
}

static void JAR_CS_EncodeSeal(unsigned char *bytes, const char *key, int slot, int bank, const jarCsSeal_t *seal) {
    memset(bytes, 0, JAR_CS_SEAL_BYTES);
    memcpy(bytes, "JACS", 4);
    JAR_CS_Put(bytes+4, seal->format);
    bytes[8] = (unsigned char)slot;
    bytes[9] = (unsigned char)bank;
    JAR_CS_Put(bytes+12, (uint32_t)seal->generation);
    JAR_CS_Put(bytes+16, (uint32_t)(seal->generation >> 32));
    JAR_CS_Put(bytes+20, (uint32_t)seal->metaBytes);
    JAR_CS_Put(bytes+24, seal->metaCRC);
    JAR_CS_Put(bytes+28, (uint32_t)seal->worldVersion);
    JAR_CS_Put(bytes+32, (uint32_t)seal->worldBytes);
    JAR_CS_Put(bytes+36, seal->worldCRC);
    memcpy(bytes+40, key, 17);
    JAR_CS_Put(bytes+60, JAR_CS_CRC(0, bytes, 60));
}

enum {
    JAR_CS_UNREADABLE = -4, JAR_CS_UNSEALED = -3, JAR_CS_FOREIGN = -2,
    JAR_CS_DAMAGED = -1, JAR_CS_EMPTY = 0, JAR_CS_READY = 1
};

// Retry a failed open or short read once from offset zero. A short read
// of an existing marker must never make its generation available for reuse.
static int JAR_CS_ReadMarker(const char *path, unsigned char *bytes) {
    int state = JAR_CS_EMPTY;
    for (int attempt = 0; attempt < 2; ++attempt) {
        fileHandle_t file = 0;
        const int size = trap->FS_Open(path, &file, FS_READ);
        if (!file) continue;
        const int ok = size == JAR_CS_SEAL_BYTES && trap->FS_Read(bytes, size, file) == size;
        trap->FS_Close(file);
        if (ok) return JAR_CS_READY;
        if (size >= 0 && size != JAR_CS_SEAL_BYTES) return JAR_CS_DAMAGED;
        state = JAR_CS_UNREADABLE;
    }
    return state;
}

static int JAR_CS_Probe(const char *key, int slot, int bank, jarCsSeal_t *seal) {
    char body[JAR_CS_PATH], path[JAR_CS_PATH];
    unsigned char bytes[JAR_CS_SEAL_BYTES];
    fileHandle_t file = 0;
    JAR_CS_Paths(slot, bank, body, path);
    const int state = JAR_CS_ReadMarker(path, bytes);
    if (state == JAR_CS_EMPTY) {
        trap->FS_Open(body, &file, FS_READ);
        if (!file) return JAR_CS_EMPTY;
        trap->FS_Close(file);
        return JAR_CS_UNSEALED;
    }
    if (state != JAR_CS_READY) return state;
    if (JAR_CS_Get(bytes+60) != JAR_CS_CRC(0, bytes, 60)) return JAR_CS_DAMAGED;
    seal->sealCRC = JAR_CS_Get(bytes+60);
    if (memcmp(bytes, "JACS", 4) ||
        JAR_CS_Get(bytes+4) < JAR_CS_CLASSIC || JAR_CS_Get(bytes+4) > JAR_CS_FORMAT || bytes[8] != slot ||
        bytes[9] != bank || memcmp(bytes+40, key, 17)) return JAR_CS_FOREIGN;
    seal->format = (int)JAR_CS_Get(bytes+4);
    if (JAR_CS_Get(bytes+20) > JAR_CS_META_MAX || !JAR_CS_Get(bytes+20) ||
        JAR_CS_Get(bytes+28) > INT_MAX || JAR_CS_Get(bytes+32) > JAR_CS_WORLD_MAX) return JAR_CS_DAMAGED;
    seal->generation = JAR_CS_Get(bytes+12) | ((uint64_t)JAR_CS_Get(bytes+16) << 32);
    seal->metaBytes = (int)JAR_CS_Get(bytes+20);
    seal->metaCRC = JAR_CS_Get(bytes+24);
    seal->worldVersion = (int)JAR_CS_Get(bytes+28);
    seal->worldBytes = (int)JAR_CS_Get(bytes+32);
    seal->worldCRC = JAR_CS_Get(bytes+36);
    if (!seal->generation || !JAR_CS_WorldValid(seal->worldVersion, seal->worldBytes)) return JAR_CS_DAMAGED;
    return JAR_CS_READY;
}

// The game file API reports the same failed open for an absent file and
// a locked file. Before recycling a bank, check for that name separately.
// The host's read-only index has no directory or write access.
static int JAR_CS_FileListed(const char *path, const char *extension) {
#ifdef _GAME
    char names[JAR_CS_SLOTS * 6 * JAR_CS_PATH];
    const char *name = strrchr(path, '/') + 1;
    const int count = trap->FS_GetFileList("campaign", extension, names, sizeof(names));
    const char *item = names;
    for (int i = 0; i < count; ++i, item += strlen(item) + 1) {
        if (JAR_CP_Same(item, name)) return 1;
    }
#endif
    return 0;
}

static int JAR_CS_Listed(int slot, int bank, int marker) {
    char body[JAR_CS_PATH], commit[JAR_CS_PATH];
    JAR_CS_Paths(slot, bank, body, commit);
    return JAR_CS_FileListed(marker ? commit : body,".dat");
}

static int JAR_CS_TryBank(int slot, int bank, const jarCsSeal_t *seal, jarCampaignSave_t *s, void *world) {
    char path[JAR_CS_PATH], commit[JAR_CS_PATH];
    unsigned char meta[JAR_CS_META_MAX], chunk[JAR_CS_BLOCK];
    fileHandle_t file = 0;
    uint32_t crc = 0;
    int size, done = 0, ok, shortRead;
    JAR_CS_Paths(slot, bank, path, commit);
    size = trap->FS_Open(path, &file, FS_READ);
    if (!file) return JAR_CS_EMPTY;
    memset(s, 0, sizeof(*s));
    s->worldVersion = seal->worldVersion;
    s->worldBytes = seal->worldBytes;
    s->generation = seal->generation;
    s->sealCRC = seal->sealCRC;
    ok = size == seal->metaBytes + seal->worldBytes;
    shortRead = size < 0 || (ok && trap->FS_Read(meta, seal->metaBytes, file) != seal->metaBytes);
    ok = ok && !shortRead &&
         JAR_CS_CRC(0, meta, seal->metaBytes) == seal->metaCRC &&
         JAR_CS_Metadata(s, meta, seal->metaBytes, 0) == seal->metaBytes &&
         seal->format == JAR_CS_SaveFormat(s) &&
         JAR_CS_Valid(s);
    while (ok && done < seal->worldBytes) {
        const int left = seal->worldBytes - done;
        const int n = left < JAR_CS_BLOCK ? left : JAR_CS_BLOCK;
        if (trap->FS_Read(chunk, n, file) != n) {
            shortRead = 1;
            ok = 0;
            break;
        }
        crc = JAR_CS_CRC(crc, chunk, n);
        if (world) memcpy((unsigned char *)world + done, chunk, n);
        done += n;
    }
    trap->FS_Close(file);
    if (ok && crc == seal->worldCRC) return JAR_CS_READY;
    if (world && done > 0) memset(world, 0, done);
    return shortRead ? JAR_CS_UNREADABLE : JAR_CS_DAMAGED;
}

static int JAR_CS_LoadBank(int slot, int bank, const jarCsSeal_t *seal, jarCampaignSave_t *s, void *world) {
    const int state = JAR_CS_TryBank(slot, bank, seal, s, world);
    if (state != JAR_CS_EMPTY && state != JAR_CS_UNREADABLE) return state;
    return JAR_CS_TryBank(slot, bank, seal, s, world);
}

// Both the local controller and the running server build previews from
// verified metadata. The on-disk summary and the journal stay unchanged.
static void JAR_CS_SlotRules(const jarCampaignSave_t *s, char out[JAR_CR_SLOT_BYTES]) {
    const jarCampaignRandom_t *r = &s->random, *target = &s->overrideRules;
    if (s->hasOverride)
        snprintf(out,JAR_CR_SLOT_BYTES,"%d:%d:%d/%d:%d:%d",r->flags,r->seed,r->mode,
                 target->flags,target->seed,target->mode);
    else if (r->flags) snprintf(out,JAR_CR_SLOT_BYTES,"%d:%d:%d",r->flags,r->seed,r->mode);
    else *out = 0;
}

static int JAR_CS_Index(int slot, const jarCampaignSave_t *s, int publish) {
    char path[JAR_CS_PATH], line[64];
    const int size = snprintf(line, sizeof(line), "%s %d %d\n",
                              JAR_CP_MapName(s->progress.current), JAR_CP_Count(&s->progress), s->players);
    if (size <= 0 || size >= (int)sizeof(line)) return 0;
    snprintf(path, sizeof(path), "campaign/slot-%d.txt", slot);
    if (publish && !JAR_CS_Store(path, line, size, 0, 0)) return 0;
    return JAR_CS_Matches(path, line, size, 0, 0);
}

// A generation number alone can be reused when a bank disappears. Bind
// queued loads to its complete seal, including the party, slot, rules and
// world. Never infer a particular generation from its rank at map load.
static void JAR_CS_Stamp(char *stamp, uint64_t generation, uint32_t sealCRC) {
    if (!generation) {
        *stamp = 0;
        return;
    }
    snprintf(stamp,JAR_CS_STAMP,"%08x%08x:%08x",
             (unsigned)(generation >> 32),(unsigned)generation,(unsigned)sealCRC);
}

// Private worker handoff. Only the journal can resolve this selection.
// A failed first verification has no safe generation to reopen.
static void JAR_CS_WorkerSelection(char *text, size_t size, const char *party, int slot,
                                   const jarCampaignSave_t *save, const char *autoPin, int uncertain) {
    char stamp[JAR_CS_STAMP];
    JAR_CS_Stamp(stamp,save->generation,save->sealCRC);
    int n = !*stamp ? -1 : snprintf(text,size,"%s %d %s %s %s %d",party,slot,
        JAR_CP_MapName(save->progress.current),stamp,*autoPin ? autoPin : "-",uncertain ? 1 : 0);
    if (n < 0 || (size_t)n >= size) snprintf(text,size,"unverified");
}

// A short destination buffer cannot silently select an older checkpoint.
// A foreign party, wrong-slot copy or newer format can never be overwritten
// by this writer, even if the sibling generation still loads.
static int JAR_CS_Select(const char *key, int slot, jarCampaignSave_t *out, void *world,
                         int capacity, int *nextBank, uint64_t *nextGeneration,
                         const char *confirmed) {
    jarCsSeal_t seal[2];
    int state[2], first, i;
    int recovery = 0;
    uint64_t highest = 0;
    for (i = 0; i < 2; ++i) {
        state[i] = JAR_CS_Probe(key, slot, i, &seal[i]);
        if (nextBank && (state[i] == JAR_CS_FOREIGN || state[i] == JAR_CS_UNREADABLE)) return 0;
        if (nextBank && (state[i] == JAR_CS_EMPTY || state[i] == JAR_CS_UNSEALED) &&
            JAR_CS_Listed(slot, i, 1)) return 0;
        if (state[i] < 0) recovery = 1;
        if (state[i] == JAR_CS_READY && seal[i].generation > highest) highest = seal[i].generation;
    }
    if (nextGeneration) {
        if (highest == UINT64_MAX) return 0;
        *nextGeneration = highest + 1;
    }
    first = state[1] == JAR_CS_READY && (state[0] != JAR_CS_READY || seal[1].generation > seal[0].generation);
    // An earlier checkpoint or a failed readback can leave a newer
    // complete entry on disk. Keep the higher generation counter and
    // write opposite the confirmed bank, even if it is the older one.
    int pinned = 0;
    if (nextBank && confirmed && *confirmed && strcmp(confirmed,"none")) {
        for (i = 0; i < 2; ++i) {
            char stamp[JAR_CS_STAMP];
            if (state[i] != JAR_CS_READY) continue;
            JAR_CS_Stamp(stamp,seal[i].generation,seal[i].sealCRC);
            if (!strcmp(stamp,confirmed)) {
                first = i;
                pinned = 1;
                break;
            }
        }
        // A missing marker does not release the corresponding body.
        // The file may reappear once a temporary rename is reversed.
        if (!pinned) {
            for (i = 0; i < 2; ++i)
                if (state[i] == JAR_CS_UNSEALED || state[i] == JAR_CS_DAMAGED ||
                    (state[i] == JAR_CS_EMPTY && JAR_CS_Listed(slot,i,0))) return 0;
        }
    }
    for (i = 0; i < 2; ++i) {
        const int bank = first ^ i;
        const int fits = !world || (state[bank] == JAR_CS_READY && capacity >= seal[bank].worldBytes);
        if (state[bank] != JAR_CS_READY) continue;
        const int result = JAR_CS_LoadBank(slot, bank, &seal[bank], out, fits ? world : 0);
        if (result == JAR_CS_READY) {
            if (!fits) return 0;
            out->recovered = recovery;
            if (nextBank) *nextBank = 1 - bank;
            return 1;
        }
        // Never recycle a confirmed marker if its body cannot be
        // verified. Reads can still recover from the other bank.
        if (pinned) return 0;
        if (nextBank && (result == JAR_CS_UNREADABLE ||
                         (result == JAR_CS_EMPTY && JAR_CS_Listed(slot, bank, 0)))) return 0;
        recovery = 1;
    }
    // First save, or an interrupted first attempt. Preserve any damaged
    // generation and write into an empty or never-committed bank only.
    if (nextBank) {
        if (state[0] == JAR_CS_UNSEALED || state[1] == JAR_CS_UNSEALED) {
            // A slot summary means a save has been published here. If
            // neither marker is usable, no body can prove its ownership.
            char path[JAR_CS_PATH];
            fileHandle_t file = 0;
            snprintf(path,sizeof(path),"campaign/slot-%d.txt",slot);
            trap->FS_Open(path,&file,FS_READ);
            if (file) trap->FS_Close(file);
            if (file || JAR_CS_FileListed(path,".txt")) return 0;
        }
        // Prefer a genuinely empty bank over reusing an orphaned body.
        for (int pass = 0; pass < 2; ++pass) {
            for (i = 0; i < 2; ++i) {
                if (state[i] != (pass ? JAR_CS_UNSEALED : JAR_CS_EMPTY)) continue;
                if (!pass && JAR_CS_Listed(slot,i,0)) continue;
                // A failed body read may have populated partial metadata.
                // There is no verified predecessor on this path.
                memset(out,0,sizeof(*out));
                *nextBank = i;
                return 1;
            }
        }
    }
    return 0;
}

int JAR_CS_Read(const char *party, int slot, jarCampaignSave_t *out, void *world, int capacity) {
    char key[17];
    jarCampaignSave_t candidate;
    if (!out || capacity < 0 || (!world && capacity) || !JAR_CS_Key(party, slot, key)) return 0;
    if (!JAR_CS_Select(key, slot, &candidate, world, capacity, 0, 0, NULL)) return 0;
    candidate.indexPending = !JAR_CS_Index(slot, &candidate, 0);
    *out = candidate;
    return 1;
}

static int JAR_CS_ReadStamped(const char *party, int slot, const char *stamp,
                              jarCampaignSave_t *out, void *world, int capacity) {
    char key[17], found[JAR_CS_STAMP];
    jarCsSeal_t seal;
    if (!stamp || !*stamp || !out || capacity < 0 || (!world && capacity) ||
        !JAR_CS_Key(party,slot,key)) return 0;
    for (int bank = 0; bank < 2; ++bank) {
        if (JAR_CS_Probe(key,slot,bank,&seal) != JAR_CS_READY) continue;
        JAR_CS_Stamp(found,seal.generation,seal.sealCRC);
        if (strcmp(found,stamp)) continue;
        if (world && capacity < seal.worldBytes) return 0;
        return JAR_CS_LoadBank(slot,bank,&seal,out,world) == JAR_CS_READY;
    }
    return 0;
}

// An automatic retry may use only a generation accepted before travel.
// An explicit host load can also recover the last intact save in that slot.
static int JAR_CS_ReadQueued(const char *party, int slot, const char *wanted, const char *backup,
                             int allowOther, jarCampaignSave_t *out, void *world, int capacity,
                             int *changed) {
    *changed = 0;
    if (!*wanted) return 0;
    if (JAR_CS_ReadStamped(party,slot,wanted,out,world,capacity)) return 1;
    if (!JAR_CS_ReadStamped(party,slot,backup,out,world,capacity) &&
        !(allowOther && JAR_CS_Read(party,slot,out,world,capacity))) return 0;
    char actual[JAR_CS_STAMP];
    JAR_CS_Stamp(actual,out->generation,out->sealCRC);
    *changed = strcmp(actual,wanted) != 0;
    return 1;
}

// A recovered checkpoint may become the newest, oldest or only bank.
// Prefer the exact active save. A failed first save has no such generation.
static int JAR_CS_ReadRetry(const char *party, int slot, const jarCampaignSave_t *active,
                            int allowOlder, jarCampaignSave_t *out) {
    char stamp[JAR_CS_STAMP];
    if (!active->generation) return 0;
    JAR_CS_Stamp(stamp,active->generation,active->sealCRC);
    if (JAR_CS_ReadStamped(party,slot,stamp,out,NULL,0)) return 1;
    return allowOlder && JAR_CS_Read(party,slot,out,NULL,0) &&
           out->generation < active->generation;
}

// A manual save becomes the retry target. Keep the autosave we actually
// recovered separately so a newer fatal or temporarily unreadable bank
// cannot take its place when the party needs that fallback again.
static void JAR_CS_KeepRecoveredAuto(int slot, const jarCampaignSave_t *selected,
                                     int earlier, char *pin) {
    if (!slot && (earlier || selected->recovered))
        JAR_CS_Stamp(pin,selected->generation,selected->sealCRC);
}

// A player can save manually, then fail to verify an automatic checkpoint.
// Losing the manual slot must not promote that uncertain world on a wipe.
static int JAR_CS_AutoFallback(const char *party, const char *pin, jarCampaignSave_t *out) {
    return *pin ? JAR_CS_ReadStamped(party,0,pin,out,NULL,0) : JAR_CS_Read(party,0,out,NULL,0);
}

int JAR_CS_RefreshIndex(const char *party, int slot) {
    jarCampaignSave_t s;
    if (!JAR_CS_Read(party, slot, &s, 0, 0)) return 0;
    return !s.indexPending || JAR_CS_Index(slot, &s, 1);
}

static jarCampaignWriteResult_t JAR_CS_WriteTracked(const char *party, int slot, jarCampaignSave_t *s,
                                                    const void *world, const jarCampaignSave_t *expected,
                                                    char *autoPin, const jarCampaignSave_t *retry,
                                                    char *uncertainStamp) {
    char key[17], body[JAR_CS_PATH], commit[JAR_CS_PATH], stamp[JAR_CS_STAMP];
    unsigned char meta[JAR_CS_META_MAX], marker[JAR_CS_SEAL_BYTES];
    jarCampaignSave_t previous = {0};
    jarCsSeal_t seal;
    int bank;
    if (!JAR_CS_Key(party, slot, key) || !JAR_CS_Valid(s) || (s->worldBytes && !world)) return JAR_CS_WRITE_FAILED;
    // Arrival refreshes require the latest intact generation. A pending
    // autosave pin protects its own fallback across manual saves. Otherwise
    // protect the active retry in this slot until the new write verifies.
    const char *confirmed = !slot && !expected ? autoPin : NULL;
    if (!expected && retry && retry->generation) {
        JAR_CS_Stamp(stamp,retry->generation,retry->sealCRC);
        if (!confirmed || !*confirmed) confirmed = stamp;
        if (!strcmp(confirmed,stamp)) expected = retry;
    }
    if (!JAR_CS_Select(key, slot, &previous, 0, 0, &bank, &seal.generation, confirmed)) return JAR_CS_WRITE_FAILED;
    // A missing retry pair must not make its surviving sibling disposable.
    if (expected && (!expected->generation || previous.generation != expected->generation ||
                     previous.sealCRC != expected->sealCRC)) return JAR_CS_WRITE_FAILED;
    seal.format = JAR_CS_SaveFormat(s);
    seal.metaBytes = JAR_CS_Metadata(s, meta, JAR_CS_META_MAX, 1);
    if (!seal.metaBytes) return JAR_CS_WRITE_FAILED;
    seal.metaCRC = JAR_CS_CRC(0, meta, seal.metaBytes);
    seal.worldVersion = s->worldVersion;
    seal.worldBytes = s->worldBytes;
    seal.worldCRC = JAR_CS_CRC(0, world, s->worldBytes);
    JAR_CS_EncodeSeal(marker, key, slot, bank, &seal);
    JAR_CS_Paths(slot, bank, body, commit);
    if (!JAR_CS_Store(body, meta, seal.metaBytes, world, seal.worldBytes) ||
        !JAR_CS_Matches(body, meta, seal.metaBytes, world, seal.worldBytes) ||
        !JAR_CS_Store(commit, marker, JAR_CS_SEAL_BYTES, 0, 0)) return JAR_CS_WRITE_FAILED;
    // The new generation may already be authoritative. Never rewrite or
    // remove either bank to compensate for an unsuccessful verification.
    unsigned char stored[JAR_CS_SEAL_BYTES];
    const int state = JAR_CS_ReadMarker(commit, stored);
    if (state == JAR_CS_EMPTY || state == JAR_CS_UNREADABLE) {
        // Keep the first known predecessor through consecutive uncertain
        // writes. A nonempty, invalid stamp blocks fallback on a first save.
        if (autoPin && !slot && !*autoPin) {
            JAR_CS_Stamp(autoPin,previous.generation,previous.sealCRC);
            if (!*autoPin) snprintf(autoPin,JAR_CS_STAMP,"none");
        }
        if (uncertainStamp) JAR_CS_Stamp(uncertainStamp,seal.generation,JAR_CS_Get(marker+60));
        return JAR_CS_WRITE_UNCERTAIN;
    }
    if (state != JAR_CS_READY || memcmp(marker, stored, sizeof(stored))) return JAR_CS_WRITE_FAILED;
    s->generation = seal.generation;
    s->sealCRC = JAR_CS_Get(marker+60);
    s->recovered = 0;
    s->indexPending = !JAR_CS_Index(slot, s, 1);
    if (autoPin && !slot) *autoPin = 0;
    return JAR_CS_WRITE_VERIFIED;
}

static jarCampaignWriteResult_t JAR_CS_WriteAfter(const char *party, int slot, jarCampaignSave_t *s,
                                                  const void *world, const jarCampaignSave_t *expected,
                                                  char *autoPin, const jarCampaignSave_t *retry) {
    return JAR_CS_WriteTracked(party,slot,s,world,expected,autoPin,retry,NULL);
}

// A debrief or finale marker can become readable after the original
// commit returned. Confirm only that exact result as the current autosave.
static int JAR_CS_ConfirmResult(const char *party, const char *stamp, jarCampaignSave_t *result) {
    jarCampaignSave_t found;
    char actual[JAR_CS_STAMP];
    if (!stamp || !*stamp || !JAR_CS_Read(party,0,&found,NULL,0) || found.worldBytes ||
        (!found.progress.ending && !found.progress.selecting) ||
        found.progress.current != result->progress.current ||
        found.progress.ending != result->progress.ending ||
        found.progress.selecting != result->progress.selecting) return 0;
    JAR_CS_Stamp(actual,found.generation,found.sealCRC);
    if (strcmp(stamp,actual)) return 0;
    *result = found;
    return 1;
}

jarCampaignWriteResult_t JAR_CS_WriteVerified(const char *party, int slot, jarCampaignSave_t *s, const void *world) {
    return JAR_CS_WriteAfter(party,slot,s,world,NULL,NULL,NULL);
}

int JAR_CS_Write(const char *party, int slot, jarCampaignSave_t *s, const void *world) {
    return JAR_CS_WriteVerified(party, slot, s, world) == JAR_CS_WRITE_VERIFIED;
}

// Keep the mission entry separate from the running world. Each public
// generation has its own small companion containing entry equipment and
// progress only. Binding it to the complete public seal prevents a stale
// file from a previous campaign or a different slot being used on replay.
static int JAR_CS_Arrival(const char *party, int slot, const jarCampaignSave_t *owner,
                          jarCampaignSave_t *entry, int writing) {
    char key[17], path[JAR_CS_PATH];
    unsigned char meta[JAR_CS_META_MAX], header[JAR_CS_SEAL_BYTES + 4];
    jarCsSeal_t seal;
    int bank, size;
    if (!entry || !owner || !owner->worldBytes || !JAR_CS_Key(party,slot,key)) return 0;
    for (bank = 0; bank < 2; ++bank) {
        if (JAR_CS_Probe(key,slot,bank,&seal) == JAR_CS_READY &&
            seal.generation == owner->generation && seal.sealCRC == owner->sealCRC &&
            seal.worldBytes == owner->worldBytes &&
            seal.worldVersion == owner->worldVersion) break;
    }
    if (bank == 2) return 0;
    JAR_CS_EncodeSeal(header,key,slot,bank,&seal);
    snprintf(path,sizeof(path),"campaign/slot-%d-%c-entry.dat",slot,bank?'b':'a');
    if (writing) {
        if (entry->worldBytes || !JAR_CS_Valid(entry) ||
            !JAR_CR_Same(&entry->random,&owner->random)) return 0;
        size = JAR_CS_Metadata(entry,meta,sizeof(meta),1);
        if (!size) return 0;
        JAR_CS_Put(header+JAR_CS_SEAL_BYTES,JAR_CS_CRC(0,meta,size));
        return JAR_CS_Store(path,header,sizeof(header),meta,size) &&
               JAR_CS_Matches(path,header,sizeof(header),meta,size);
    }
    fileHandle_t file = 0;
    unsigned char stored[sizeof(header)];
    const int bytes = trap->FS_Open(path,&file,FS_READ);
    if (!file) return 0;
    size = bytes > (int)sizeof(stored) ? bytes - (int)sizeof(stored) : 0;
    const int ok = size > 0 && size <= JAR_CS_META_MAX &&
        trap->FS_Read(stored,sizeof(stored),file) == sizeof(stored) &&
        !memcmp(header,stored,JAR_CS_SEAL_BYTES) &&
        trap->FS_Read(meta,size,file) == size &&
        JAR_CS_Get(stored+JAR_CS_SEAL_BYTES) == JAR_CS_CRC(0,meta,size);
    trap->FS_Close(file);
    if (!ok) return 0;
    memset(entry,0,sizeof(*entry));
    return JAR_CS_Metadata(entry,meta,size,0)==size && JAR_CS_Valid(entry) &&
           JAR_CR_Same(&entry->random,&owner->random);
}

// For a repeated, immediate wipe, pick the previous committed generation.
// Ordinary loads always use JAR_CS_Read, including its damage recovery.
static int JAR_CS_Previous(const char *party, int slot, jarCampaignSave_t *out,
                           void *world, int capacity) {
    char key[17];
    jarCsSeal_t banks[2];
    if (!out || capacity < 0 || (!world && capacity) || !JAR_CS_Key(party,slot,key)) return 0;
    if (JAR_CS_Probe(key,slot,0,&banks[0]) != JAR_CS_READY ||
        JAR_CS_Probe(key,slot,1,&banks[1]) != JAR_CS_READY ||
        banks[0].generation == banks[1].generation) return 0;
    const int older = banks[0].generation < banks[1].generation ? 0 : 1;
    if (world && banks[older].worldBytes > capacity) return 0;
    return JAR_CS_LoadBank(slot,older,&banks[older],out,world) == JAR_CS_READY;
}
