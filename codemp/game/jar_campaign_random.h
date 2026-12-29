// SPDX-License-Identifier: GPL-2.0-only
// Campaign choices are part of the party, never the joining client's profile.
#ifndef JAR_CAMPAIGN_RANDOM_H
#define JAR_CAMPAIGN_RANDOM_H
#include <stdint.h>
#include <string.h>

enum {
    JAR_CR_WEAPONS = 1, JAR_CR_AMMO = 2, JAR_CR_SUPPLIES = 4,
    JAR_CR_ENEMIES = 8, JAR_CR_ARSENAL = 16, JAR_CR_WIDE = 32,
    JAR_CR_SHOTS = 64, JAR_CR_OBJECTS = 128,
    JAR_CR_EFFECTS = 256, JAR_CR_UI = 512, JAR_CR_LOOPS = 1024,
    JAR_CR_MUSIC = 2048, JAR_CR_VOICES = 4096,
    JAR_CR_BRIGHTNESS = 8192, JAR_CR_FOV = 16384, JAR_CR_SKY = 32768, JAR_CR_LIGHTS = 65536,
    JAR_CR_GRAVITY = 131072, JAR_CR_SPEED = 262144,
    JAR_CR_MOVEMENT = JAR_CR_GRAVITY | JAR_CR_SPEED,
    JAR_CR_VIEW = JAR_CR_BRIGHTNESS | JAR_CR_FOV | JAR_CR_SKY | JAR_CR_LIGHTS,
    JAR_CR_SOUND = JAR_CR_EFFECTS | JAR_CR_UI | JAR_CR_LOOPS | JAR_CR_MUSIC | JAR_CR_VOICES,
    JAR_CR_PICKUPS = JAR_CR_WEAPONS | JAR_CR_AMMO | JAR_CR_SUPPLIES,
    JAR_CR_DEFAULT = JAR_CR_PICKUPS | JAR_CR_ENEMIES | JAR_CR_ARSENAL,
    JAR_CR_ENTITIES = JAR_CR_DEFAULT | JAR_CR_WIDE | JAR_CR_SHOTS | JAR_CR_OBJECTS,
    JAR_CR_MASK = JAR_CR_ENTITIES | JAR_CR_SOUND | JAR_CR_VIEW | JAR_CR_MOVEMENT
};

typedef struct {
    int flags, seed, mode; // 0 fixed by source, 1 by placement
} jarCampaignRandom_t;

static inline int JAR_CR_Valid(const jarCampaignRandom_t *r) {
    return r && !(r->flags & ~JAR_CR_MASK) && r->seed >= 0 &&
        (!(r->flags & JAR_CR_WIDE) || (r->flags & JAR_CR_PICKUPS)) &&
        (r->mode == 0 || r->mode == 1) && (r->flags || (!r->seed && !r->mode));
}

static inline int JAR_CR_Same(const jarCampaignRandom_t *a, const jarCampaignRandom_t *b) {
    return a->flags == b->flags && a->seed == b->seed && a->mode == b->mode;
}

// Avoid atoi overflow and the precision loss of passing seeds through a float cvar.
static inline int JAR_CR_Number(const char *text, int *out) {
    int value = 0;
    if (!text || !*text) return 0;
    for (; *text; ++text) {
        const int digit = *text - '0';
        if (digit < 0 || digit > 9 || value > (2147483647 - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    *out = value;
    return 1;
}

static inline int JAR_CR_Parse(jarCampaignRandom_t *out, const char *flags,
                              const char *seed, const char *mode) {
    jarCampaignRandom_t r = {0,0,0};
    if (!JAR_CR_Number(flags,&r.flags) || !JAR_CR_Number(seed,&r.seed) ||
        !mode || (*mode != '0' && *mode != '1') || mode[1]) return 0;
    r.mode = *mode - '0';
    if (!JAR_CR_Valid(&r)) return 0;
    *out = r;
    return 1;
}

// The public serverinfo field is display-only for gameplay. Decode into a
// temporary so malformed or oversized values never leave a partial selection.
static inline int JAR_CR_Decode(const char *text, jarCampaignRandom_t *out) {
    char parts[3][11];
    if (!text) return 0;
    for (int field=0; field<3; ++field) {
        int n = 0;
        while (*text && *text != ':') {
            if (n == 10) return 0;
            parts[field][n++] = *text++;
        }
        parts[field][n] = 0;
        if (*text != (field == 2 ? '\0' : ':')) return 0;
        if (field < 2) ++text;
    }
    return JAR_CR_Parse(out,parts[0],parts[1],parts[2]);
}

// A slot carries either one ordinary roll or generated/saved when a host
// edited the rules. Off is meaningful on either side of a pair. This syntax
// is display-only and is never accepted by launch or live edit commands.
enum { JAR_CR_SLOT_BYTES = sizeof("524287:2147483647:1/524287:2147483647:1") };

static inline int JAR_CR_DecodeSlot(const char *text, jarCampaignRandom_t *generated,
                                    jarCampaignRandom_t *saved) {
    jarCampaignRandom_t a, b;
    if (!text) return 0;
    const char *split = strchr(text,'/');
    if (split) {
        char first[JAR_CR_SLOT_BYTES/2];
        const size_t n = split-text;
        if (n >= sizeof(first) || strlen(split+1) >= sizeof(first)) return 0;
        memcpy(first,text,n);
        first[n] = 0;
        if (!JAR_CR_Decode(first,&a) || !JAR_CR_Decode(split+1,&b) || JAR_CR_Same(&a,&b)) return 0;
    } else {
        if (!JAR_CR_Decode(text,&a) || !a.flags) return 0;
        b = a;
    }
    *generated = a;
    *saved = b;
    return 1;
}

// C counterpart of code/qcommon/jar_randomizer.h. Fields are terminated and
// words are little endian on every platform. No shared RNG or per-client state.
static inline uint32_t JAR_CR_Byte(uint32_t hash, uint32_t value) {
    return (hash ^ (value & 255u)) * 16777619u;
}

static inline uint32_t JAR_CR_Word(uint32_t hash, uint32_t word) {
    for (int shift=0; shift<32; shift+=8) hash = JAR_CR_Byte(hash,word >> shift);
    return hash;
}

static inline uint32_t JAR_CR_Text(uint32_t hash, const char *s, int canonical) {
    for (; *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (canonical) {
            if (c == '\\') c = '/';
            if (c >= 'A' && c <= 'Z') c += 'a'-'A';
        }
        hash = JAR_CR_Byte(hash,c);
    }
    return JAR_CR_Byte(hash,0);
}

static inline uint32_t JAR_CR_Mix(uint32_t hash) {
    hash ^= hash >> 16; hash *= 0x85ebca6bu;
    hash ^= hash >> 13; hash *= 0xc2b2ae35u;
    return hash ^ (hash >> 16);
}

static inline uint32_t JAR_CR_Decision(const jarCampaignRandom_t *r, const char *map,
                                       uint32_t ordinal, const char *domain, const char *source) {
    uint32_t hash = JAR_CR_Text(2166136261u,r->mode ? "jar-pickups-v1" : "jar-fixed-mapping-v1",0);
    hash = JAR_CR_Word(hash,(uint32_t)r->seed);
    if (r->mode) hash = JAR_CR_Word(JAR_CR_Text(hash,map,0),ordinal);
    return JAR_CR_Mix(JAR_CR_Text(JAR_CR_Text(hash,domain,0),source,!r->mode));
}

static inline uint32_t JAR_CR_Score(uint32_t decision, const char *candidate) {
    return JAR_CR_Mix(JAR_CR_Text(decision,candidate,1));
}

#endif
