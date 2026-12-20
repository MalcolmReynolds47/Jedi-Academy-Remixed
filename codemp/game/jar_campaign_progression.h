// SPDX-License-Identifier: GPL-2.0-only
#ifndef JAR_CAMPAIGN_PROGRESSION_H
#define JAR_CAMPAIGN_PROGRESSION_H

#include <stdint.h>

// IDs match docs/JAR-campaign-audit.csv. Keep existing values stable in saves.
typedef enum {
    JAR_CP_INVALID = -1,
    JAR_CP_ACADEMY1, JAR_CP_ACADEMY2, JAR_CP_ACADEMY3, JAR_CP_ACADEMY4,
    JAR_CP_ACADEMY5, JAR_CP_ACADEMY6, JAR_CP_HOTH2, JAR_CP_HOTH3,
    JAR_CP_KOR1, JAR_CP_KOR2,
    JAR_CP_T1_DANGER, JAR_CP_T1_FATAL, JAR_CP_T1_INTER, JAR_CP_T1_RAIL,
    JAR_CP_T1_SOUR, JAR_CP_T1_SURPRISE,
    JAR_CP_T2_DPRED, JAR_CP_T2_RANCOR, JAR_CP_T2_ROGUE, JAR_CP_T2_TRIP,
    JAR_CP_T2_WEDGE,
    JAR_CP_T3_BOUNTY, JAR_CP_T3_BYSS, JAR_CP_T3_HEVIL, JAR_CP_T3_RIFT,
    JAR_CP_T3_STAMP,
    JAR_CP_TASPIR1, JAR_CP_TASPIR2, JAR_CP_VJUN1, JAR_CP_VJUN2, JAR_CP_VJUN3,
    JAR_CP_YAVIN1, JAR_CP_YAVIN1B, JAR_CP_YAVIN2,
    JAR_CP_COUNT
} jarCampaignMapId_t;

enum {
    JAR_CP_UNDECIDED = 0, JAR_CP_LIGHT = 1, JAR_CP_DARK = 2,
    JAR_CP_TIERS = 3, JAR_CP_JOBS = 5, JAR_CP_REQUIRED = 4
};

// Entry choices on the way *into* this map. Saber events occur on the way
// out of Academy 3 and 5, immediately before opening their selection menus.
enum {
    JAR_CP_WEAPONS = 1, JAR_CP_FORCE_POINT = 2,
    JAR_CP_SABER_STYLE = 4, JAR_CP_NEW_SABER = 8
};

typedef struct {
    uint64_t completed; // One bit per finished BSP, including cutscene maps.
    int current;        // Still the source map during selection or credits.
    int tier;           // 1..3 in selection, a job or the interlude, 0 otherwise.
    int side;           // LIGHTSIDE_OBJ status, retained after Taspir 2.
    int ending;         // 0 until SET_CLOSINGCREDITS, then matches side.
    int selecting;      // Only the host can choose a destination in this state.
} jarCampaignProgress_t;

typedef struct {
    const char *name, *title, *titleKey;
    const char *planet, *planetKey, *planetShader;
    const char *briefingKey, *victoryKey, *acceptKey, *acceptVoice, *victoryVoice;
    const char *levelshot, *exitTarget;
    int next;           // Direct destination, or INVALID at a menu/ending.
    int tier;           // 1..3 for jobs and the tier 1 interlude.
    int flags;
    int markerX, markerY, markerSize; // Native UI coordinates, 640 x 480.
} jarCampaignMap_t;

// Localized keys omit '@'. Resolve them from the player's retail assets.
// Use title and planet as fallbacks. The opening map has no levelshot.
#define JAR_CP_STAGE(map, label, place, brief, shot, target, dest, group, options) \
    {map, label, "", place, "", "", brief, "", "", "", "", \
     "levelshots/" shot, target, dest, group, options, 0, 0, 0}

#define JAR_CP_JOB(map, key, group, label, titleCode, place, planetCode, shader, victory, line, voice, x, y, size) \
    {map, label, "MENUS_" titleCode "_TITLE", place, "MENUS_" planetCode, "gfx/menus/planets/" shader, \
     "BRIEFINGS_" key, "TIERVICTORY_" victory, key "_" line, "sound/chars/" voice ".mp3", \
     "sound/chars/tiervictory/" map ".mp3", "levelshots/" map, "+ingameMissionSelect", \
     JAR_CP_INVALID, group, JAR_CP_WEAPONS | JAR_CP_FORCE_POINT, x, y, size}

static inline const jarCampaignMap_t *JAR_CP_Map(int id) {
    static const jarCampaignMap_t maps[] = {
        JAR_CP_STAGE("academy1", "Welcome to the Academy", "Yavin 4", "", "academy1",
                     "yavin2", JAR_CP_YAVIN2, 0, 0),
        JAR_CP_STAGE("academy2", "The Hoth Assignment", "Yavin 4", "BRIEFINGS_ACADEMY2", "academy2",
                     "+ingameWpnSelect", JAR_CP_HOTH2, 0, 0),
        JAR_CP_STAGE("academy3", "Apprentice Training", "Yavin 4", "BRIEFINGS_ACADEMY3", "academy3",
                     "+saberstyleMenu", JAR_CP_INVALID, 0, JAR_CP_SABER_STYLE),
        JAR_CP_STAGE("academy4", "The Vjun Assignment", "Yavin 4", "BRIEFINGS_ACADEMY4", "academy4",
                     "+ingameWpnSelect", JAR_CP_VJUN1, 0, 0),
        JAR_CP_STAGE("academy5", "A New Lightsaber", "Yavin 4", "BRIEFINGS_ACADEMY5", "academy5",
                     "+saberMenu", JAR_CP_INVALID, 0, JAR_CP_NEW_SABER),
        JAR_CP_STAGE("academy6", "The Final Assignment", "Yavin 4", "BRIEFINGS_ACADEMY6", "academy6",
                     "+ingameWpnSelect", JAR_CP_TASPIR1, 0, 0),
        JAR_CP_STAGE("hoth2", "Hoth Outpost", "Hoth", "BRIEFINGS_HOTH2", "hoth2",
                     "hoth3", JAR_CP_HOTH3, 0, JAR_CP_WEAPONS),
        JAR_CP_STAGE("hoth3", "Echo Base", "Hoth", "BRIEFINGS_HOTH3", "hoth3",
                     "academy3", JAR_CP_ACADEMY3, 0, 0),
        JAR_CP_STAGE("kor1", "Valley of the Dark Lords", "Korriban", "BRIEFINGS_KOR1", "kor1",
                     "kor2", JAR_CP_KOR2, 0, 0),
        JAR_CP_STAGE("kor2", "Tomb of Ragnos", "Korriban", "BRIEFINGS_KOR2", "kor2",
                     "SET_CLOSINGCREDITS", JAR_CP_INVALID, 0, 0),

        JAR_CP_JOB("t1_danger", "T1_DANGER", 1, "Merchant Rescue", "T1_DANGER",
                   "Blenjeel", "BLENJEEL", "blenjeel", "T1_DANGER", "06LUK001", "luke/06luk001", 301, 161, 32),
        JAR_CP_JOB("t1_fatal", "T1_FATAL", 1, "Emergency Assistance", "T1_FATAL",
                   "Bakura", "BAKURA", "bakura", "T1_FATAL", "08LUK001", "luke/08luk001", 216, 122, 20),
        JAR_CP_STAGE("t1_inter", "Checking in with Rosh", "Yavin 4", "", "t1_inter",
                     "+ingameMissionSelect1", JAR_CP_INVALID, 1, 0),
        JAR_CP_JOB("t1_rail", "T1_RAIL", 1, "Cult Investigation", "T1_RAIL",
                   "Corellia", "CORELLIA", "core", "T1_RAIL_01", "05KYK001", "kyle/05kyk001", 320, 128, 28),
        JAR_CP_JOB("t1_sour", "T1_SOUR", 1, "Mercenary Activity", "T1_SOUR",
                   "Tatooine", "TATOOINE", "tatooine", "T1_SOUR", "07KYK001", "kyle/07kyk001", 239, 188, 32),
        JAR_CP_JOB("t1_surprise", "T1_SURPRISE", 1, "Droid Recovery", "T1_SURPRISE",
                   "Tatooine", "TATOOINE", "tatooine", "T1_SURPRISE", "04KYK001", "kyle/04kyk001", 239, 188, 32),

        JAR_CP_JOB("t2_dpred", "T2_DPRED", 2, "Cult Investigation", "T2_DPRED",
                   "Dosuun", "DOSUUN", "dosuun", "T2_DPRED", "16PRO001", "protocol/16pro001", 150, 150, 28),
        JAR_CP_JOB("t2_rancor", "T2_RANCOR", 2, "Rescue Mission", "T2_RANCOR",
                   "Nar Kreeta", "NAR_KREETA", "narkreeta", "T2_RANCOR", "12PRO001", "protocol/12pro001", 324, 158, 32),
        JAR_CP_JOB("t2_rogue", "T2_ROGUE", 2, "Capture Crime Lord", "T2_ROGUE",
                   "Coruscant", "CORUSCANT", "coruscant", "T2_ROGUE", "14KYK001", "kyle/14kyk001", 335, 91, 26),
        JAR_CP_JOB("t2_trip", "T2_TRIP", 2, "Meet Contact", "T2_TRIP",
                   "Zonju V", "ZONJU_V", "zonju", "T2_TRIP", "15PRO001", "protocol/15pro001", 154, 208, 32),
        JAR_CP_JOB("t2_wedge", "T2_WEDGE", 2, "Covert Operation", "T2_WEDGE",
                   "Kril'dor", "KRIL_DOR", "krildor", "T2_WEDGE", "13WEA001", "wedge/13wea001", 260, 104, 20),

        JAR_CP_JOB("t3_bounty", "T3_BOUNTY", 3, "Weapon Destruction", "T3_BOUNTY",
                   "Ord Mantell", "ORD_MANTELL", "ordman", "T3_BOUNTY", "24KYK001", "kyle/24kyk001", 380, 70, 18),
        JAR_CP_JOB("t3_byss", "T3_BYSS", 3, "Force Theft Investigation", "T3_BYSS",
                   "Byss", "BYSS", "byss", "T3_BYSS", "21KYK001", "kyle/21kyk001", 295, 104, 20),
        JAR_CP_JOB("t3_hevil", "T3_HEVIL", 3, "Dismantle Device", "T3_HEVIL",
                   "Yalara", "YALARA", "yalara", "T3_HEVIL", "22LUK001", "luke/22luk001", 170, 152, 23),
        JAR_CP_JOB("t3_rift", "T3_RIFT", 3, "Cult Sighting", "T3_RIFT",
                   "Chandrila", "CHANDRILA", "chandrila", "T3_RIFT", "23LUK001", "luke/23luk001", 270, 109, 20),
        JAR_CP_JOB("t3_stamp", "T3_STAMP", 3, "Cult Investigation", "T3_STAMPEDE",
                   "Tanaab", "TANAAB", "tanaab", "T3_STAMP", "25KYK001", "kyle/25kyk001", 380, 122, 30),

        JAR_CP_STAGE("taspir1", "The Imperial Facility", "Taspir III", "BRIEFINGS_TASPIR1", "taspir1",
                     "taspir2", JAR_CP_TASPIR2, 0, JAR_CP_WEAPONS),
        JAR_CP_STAGE("taspir2", "Rosh's Fate", "Taspir III", "BRIEFINGS_TASPIR2", "taspir2",
                     "kor1", JAR_CP_KOR1, 0, 0),
        JAR_CP_STAGE("vjun1", "Approach to Bast Castle", "Vjun", "BRIEFINGS_VJUN1", "vjun1",
                     "vjun2", JAR_CP_VJUN2, 0, JAR_CP_WEAPONS),
        JAR_CP_STAGE("vjun2", "Inside Bast Castle", "Vjun", "BRIEFINGS_VJUN2", "vjun2",
                     "vjun3", JAR_CP_VJUN3, 0, 0),
        JAR_CP_STAGE("vjun3", "Bast Castle Summit", "Vjun", "BRIEFINGS_VJUN3", "vjun3",
                     "academy5", JAR_CP_ACADEMY5, 0, 0),
        JAR_CP_STAGE("yavin1", "Arrival on Yavin 4", "Yavin 4", "", "yavin1b",
                     "yavin1b", JAR_CP_YAVIN1B, 0, 0),
        JAR_CP_STAGE("yavin1b", "The Jungle Path", "Yavin 4", "", "yavin1b",
                     "academy1", JAR_CP_ACADEMY1, 0, 0),
        JAR_CP_STAGE("yavin2", "Training Grounds", "Yavin 4", "BRIEFINGS_YAVIN2", "yavin2",
                     "+ingameGotoTier", JAR_CP_INVALID, 0, 0)
    };
    return (id >= 0 && id < (int)(sizeof(maps) / sizeof(maps[0]))) ? &maps[id] : 0;
}
#undef JAR_CP_STAGE
#undef JAR_CP_JOB

static inline const char *JAR_CP_MapName(int id) {
    const jarCampaignMap_t *m = JAR_CP_Map(id);
    return m ? m->name : "";
}

static inline const char *JAR_CP_Title(int id) {
    const jarCampaignMap_t *m = JAR_CP_Map(id);
    return m ? m->title : "";
}

// All command and BSP tokens in the retail data are ASCII.
static inline int JAR_CP_Same(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        int left = *a++, right = *b++;
        if (left >= 'A' && left <= 'Z') left += 'a' - 'A';
        if (right >= 'A' && right <= 'Z') right += 'a' - 'A';
        if (left != right) return 0;
    }
    return *a == *b;
}

static inline int JAR_CP_MapId(const char *name) {
    int id;
    for (id = 0; id < JAR_CP_COUNT; ++id)
        if (JAR_CP_Same(name, JAR_CP_MapName(id))) return id;
    return JAR_CP_INVALID;
}

// Match the ordering on the three retail assignment screens.
static inline int JAR_CP_TierMap(int tier, int slot) {
    static const int jobs[JAR_CP_TIERS][JAR_CP_JOBS] = {
        {JAR_CP_T1_SOUR, JAR_CP_T1_SURPRISE, JAR_CP_T1_FATAL, JAR_CP_T1_DANGER, JAR_CP_T1_RAIL},
        {JAR_CP_T2_RANCOR, JAR_CP_T2_TRIP, JAR_CP_T2_WEDGE, JAR_CP_T2_ROGUE, JAR_CP_T2_DPRED},
        {JAR_CP_T3_RIFT, JAR_CP_T3_STAMP, JAR_CP_T3_HEVIL, JAR_CP_T3_BYSS, JAR_CP_T3_BOUNTY}
    };
    if (tier < 1 || tier > JAR_CP_TIERS || slot < 0 || slot >= JAR_CP_JOBS) return JAR_CP_INVALID;
    return jobs[tier-1][slot];
}

static inline int JAR_CP_Academy(int tier) {
    static const int destinations[] = {JAR_CP_ACADEMY2, JAR_CP_ACADEMY4, JAR_CP_ACADEMY6};
    return tier >= 1 && tier <= JAR_CP_TIERS ? destinations[tier-1] : JAR_CP_INVALID;
}

static inline int JAR_CP_OpensTier(int id) {
    if (id == JAR_CP_YAVIN2) return 1;
    if (id == JAR_CP_ACADEMY3) return 2;
    if (id == JAR_CP_ACADEMY5) return 3;
    return 0;
}

static inline uint64_t JAR_CP_Bit(int id) {
    return id >= 0 && id < JAR_CP_COUNT ? ((uint64_t)1 << id) : 0;
}

static inline int JAR_CP_Done(const jarCampaignProgress_t *p, int id) {
    return p && (p->completed & JAR_CP_Bit(id)) != 0;
}

static inline int JAR_CP_Count(const jarCampaignProgress_t *p) {
    uint64_t bits = p ? p->completed & (((uint64_t)1 << JAR_CP_COUNT) - 1) : 0;
    int count = 0;
    for (; bits; bits &= bits - 1) ++count;
    return count;
}

static inline int JAR_CP_TierCount(const jarCampaignProgress_t *p, int tier) {
    int i, count = 0;
    for (i = 0; i < JAR_CP_JOBS; ++i)
        count += JAR_CP_Done(p, JAR_CP_TierMap(tier, i));
    return count;
}

// Emit story 3 immediately before the interlude, never twice on its return.
static inline int JAR_CP_StoryIndex(const jarCampaignProgress_t *p) {
    if (!p || p->tier < 1 || p->tier > JAR_CP_TIERS) return 0;
    if (p->current == JAR_CP_T1_INTER) return p->selecting ? 0 : 3;
    if (!p->selecting) return 0;
    return 6 * (p->tier - 1) + 1 + JAR_CP_TierCount(p, p->tier);
}

static inline const char *JAR_CP_StoryKey(const jarCampaignProgress_t *p) {
    static const char *const keys[] = {"",
        "TIER1_1", "TIER1_2", "TIER1_3", "TIER1_4", "TIER1_5", "TIER1_6",
        "TIER2_7", "TIER2_8", "TIER2_9", "TIER2_10", "TIER2_11", "TIER2_12",
        "TIER3_13", "TIER3_14", "TIER3_15", "TIER3_16", "TIER3_17", "TIER3_18"
    };
    return keys[JAR_CP_StoryIndex(p)];
}

static inline const char *JAR_CP_VictoryKey(int id, int line) {
    static const char *const rail[] = {"TIERVICTORY_T1_RAIL_01", "TIERVICTORY_T1_RAIL_02",
        "TIERVICTORY_T1_RAIL_03", "TIERVICTORY_T1_RAIL_04", "TIERVICTORY_T1_RAIL_05"};
    const jarCampaignMap_t *m = JAR_CP_Map(id);
    if (id == JAR_CP_T1_RAIL && line >= 0 && line < 5) return rail[line];
    return m && line == 0 ? m->victoryKey : "";
}

static inline int JAR_CP_New(jarCampaignProgress_t *p) {
    if (!p) return 0;
    p->completed = 0;
    p->current = JAR_CP_YAVIN1;
    p->tier = p->selecting = p->side = p->ending = 0;
    return 1;
}

// Walk the fixed route and account for the completed jobs in each tier.
// A valid save describes one reachable point, with no missing prerequisites,
// future progress, competing endings or replayed jobs.
static inline int JAR_CP_Validate(const jarCampaignProgress_t *p) {
    uint64_t expected = 0;
    int id = JAR_CP_YAVIN1;
    if (!p || !JAR_CP_Map(p->current) || p->side < 0 || p->side > JAR_CP_DARK ||
        p->tier < 0 || p->tier > JAR_CP_TIERS || (p->selecting != 0 && p->selecting != 1)) return 0;
    if (p->current != JAR_CP_TASPIR2 && (p->side != 0) != JAR_CP_Done(p, JAR_CP_TASPIR2)) return 0;
    if (p->ending && (p->current != JAR_CP_KOR2 || p->ending != p->side || p->selecting)) return 0;
    while (id != JAR_CP_INVALID) {
        const int tier = JAR_CP_OpensTier(id);
        if (p->current == id) {
            if (p->selecting && !tier) return 0;
            if (p->tier != (p->selecting ? tier : 0)) return 0;
            if (p->selecting || p->ending) expected |= JAR_CP_Bit(id);
            return expected == p->completed;
        }
        expected |= JAR_CP_Bit(id);
        if (tier) {
            int i, count = 0, playing = 0;
            for (i = 0; i < JAR_CP_JOBS; ++i) {
                const int job = JAR_CP_TierMap(tier, i);
                if (p->current == job) playing = 1;
                if (JAR_CP_Done(p, job)) {
                    expected |= JAR_CP_Bit(job);
                    ++count;
                }
            }
            if (tier == 1 && p->current == JAR_CP_T1_INTER) {
                if (p->selecting) expected |= JAR_CP_Bit(JAR_CP_T1_INTER);
                return p->tier == tier && count == 2 && expected == p->completed;
            }
            if (tier == 1 && count >= 2) expected |= JAR_CP_Bit(JAR_CP_T1_INTER);
            if (playing) {
                if (tier == 1 && count == 2 && p->selecting) return 0;
                return p->tier == tier && p->selecting == JAR_CP_Done(p, p->current) &&
                       expected == p->completed;
            }
            if (count < JAR_CP_REQUIRED) return 0;
            id = JAR_CP_Academy(tier);
        } else {
            id = JAR_CP_Map(id)->next;
        }
    }
    return 0;
}

static inline int JAR_CP_Available(const jarCampaignProgress_t *p, int id) {
    const jarCampaignMap_t *m = JAR_CP_Map(id);
    if (!p || !m || !p->selecting || !JAR_CP_Validate(p) || JAR_CP_Done(p, id)) return 0;
    if (id == JAR_CP_Academy(p->tier)) return JAR_CP_TierCount(p, p->tier) >= JAR_CP_REQUIRED;
    return m->tier == p->tier && id != JAR_CP_T1_INTER;
}

static inline int JAR_CP_Choose(jarCampaignProgress_t *p, int id) {
    if (!JAR_CP_Available(p, id)) return 0;
    p->current = id;
    p->tier = JAR_CP_Map(id)->tier;
    p->selecting = 0;
    return 1;
}

// The host's authored choice at the Rosh confrontation is final. Force
// allocation, spectator actions and subsequent maps cannot rewrite it.
static inline int JAR_CP_SetSide(jarCampaignProgress_t *p, int side) {
    if (!p || p->current != JAR_CP_TASPIR2 || p->side || !JAR_CP_Validate(p) ||
        (side != JAR_CP_LIGHT && side != JAR_CP_DARK)) return 0;
    p->side = side;
    return 1;
}

static inline int JAR_CP_Objective(jarCampaignProgress_t *p, int sourceId,
                                   const char *command, const char *objective) {
    if (sourceId != JAR_CP_TASPIR2 || !JAR_CP_Same(objective, "LIGHTSIDE_OBJ")) return 0;
    if (JAR_CP_Same(command, "SET_OBJECTIVE_SUCCEEDED_NO_UPDATE")) return JAR_CP_SetSide(p, JAR_CP_LIGHT);
    if (JAR_CP_Same(command, "SET_OBJECTIVE_FAILED")) return JAR_CP_SetSide(p, JAR_CP_DARK);
    return 0;
}

// Use Exit for live ICARUS and target_level_change events. Complete is the
// deterministic operation once the event's source and target are known.
static inline int JAR_CP_Complete(jarCampaignProgress_t *p) {
    const jarCampaignMap_t *m;
    int tier;
    if (!JAR_CP_Validate(p) || p->selecting || p->ending) return 0;
    if (p->current == JAR_CP_TASPIR2 && !p->side) return 0;
    m = JAR_CP_Map(p->current);
    p->completed |= JAR_CP_Bit(p->current);
    if (p->current == JAR_CP_KOR2) {
        p->ending = p->side;
    } else if (m->next != JAR_CP_INVALID) {
        p->current = m->next;
        p->tier = JAR_CP_Map(m->next)->tier;
    } else if (m->tier == 1 && p->current != JAR_CP_T1_INTER && JAR_CP_TierCount(p, 1) == 2) {
        p->current = JAR_CP_T1_INTER;
    } else {
        tier = JAR_CP_OpensTier(p->current);
        if (tier) p->tier = tier;
        p->selecting = 1;
    }
    return 1;
}

static inline int JAR_CP_Exit(jarCampaignProgress_t *p, int sourceId, const char *target) {
    const jarCampaignMap_t *m = JAR_CP_Map(sourceId);
    if (!p || !m || p->current != sourceId || !JAR_CP_Same(target, m->exitTarget)) return 0;
    return JAR_CP_Complete(p);
}

#endif
