// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_SAVE_H
#define G_JAR_CAMPAIGN_SAVE_H

#include "jar_campaign_limits.h"
#include "jar_campaign_progression.h"
#include "jar_campaign_random.h"

enum {
    JAR_CS_PARTY_MAGIC = 0x4a434f50,
    JAR_CS_PARTY_BODIES = 1, // Original party envelope with connected players
    JAR_CS_PARTY_FORMAT = 2, // Also stores the personal state of absent members
    JAR_CS_SLOTS = 10,       // 0 auto, 1..9 manual
    JAR_CS_RECORDS = 16,     // Returning members keep their own loadouts
    JAR_CS_WORLD_MAX = 16 * 1024 * 1024,
    JAR_CS_FORCE = 18,
    JAR_CS_AMMO = 29
};

// The journal also stores mission-only entries with no world payload.
static inline int JAR_CS_PartySupported(int version) {
    return version == JAR_CS_PARTY_BODIES || version == JAR_CS_PARTY_FORMAT;
}

typedef struct jarCampaignCharacter_s {
    char guid[33];            // Server-resolved, private 32-hex profile ID
    char model[64];
    char saber[2][64];
    char blade[2][16];
    int rgba[4], saberColor[2];
    int force[JAR_CS_FORCE], forceSide, forceRank;
    int saberStyle, knownStyles;
    int missionGear[3], missionSerial;
    int maxHealth, health, armor, ammo[JAR_CS_AMMO];
    int weapon;
    uint32_t weapons, holdables;
} jarCampaignCharacter_t;

typedef struct jarCampaignSave_s {
    jarCampaignProgress_t progress;
    jarCampaignRandom_t random; // Rules that generated this map and its shot sequence.
    uint32_t nextShot;        // Per-event mode only. Reset at mission entry.
    int hasOverride;           // A host edit may explicitly select Off.
    jarCampaignRandom_t overrideRules; // Complete target, separate from the generated world.
    int players;              // 1..4 for public slot summary
    int records;              // players..16, includes offline profiles
    jarCampaignCharacter_t character[JAR_CS_RECORDS];
    int worldVersion;         // Runtime-owned schema version, 0 if no payload
    int worldBytes;           // 0..JAR_CS_WORLD_MAX
    uint64_t generation;      // Assigned independently per party and slot
    uint32_t sealCRC;         // Runtime identity of the verified commit, never serialized
    int recovered;            // Damaged or uncommitted sibling detected
    int indexPending;         // Data is intact, refresh the public summary
} jarCampaignSave_t;

int JAR_CS_GuidValid(const char *guid);
int JAR_CS_Find(const jarCampaignSave_t *save, const char *guid);

// All file operations are synchronous on the game thread. Access only the
// current worker's isolated party profile. Supplying NULL,0 to Read still
// verifies the whole world before returning metadata. Ignore output on error.
int JAR_CS_Read(const char *party, int slot, jarCampaignSave_t *out, void *world, int capacity);

// A complete marker write can become visible even when we cannot reopen it.
// Only VERIFIED updates the caller's generation and publishes the slot index.
typedef enum {
    JAR_CS_WRITE_FAILED = 0,
    JAR_CS_WRITE_VERIFIED = 1,
    JAR_CS_WRITE_UNCERTAIN = 2
} jarCampaignWriteResult_t;

jarCampaignWriteResult_t JAR_CS_WriteVerified(const char *party, int slot, jarCampaignSave_t *save, const void *world);
// Compatibility wrapper. True only for a verified commit.
int JAR_CS_Write(const char *party, int slot, jarCampaignSave_t *save, const void *world);
int JAR_CS_RefreshIndex(const char *party, int slot);

#endif
