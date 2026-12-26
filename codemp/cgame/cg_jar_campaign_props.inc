// SPDX-License-Identifier: GPL-2.0-only
// The server frees misc_model_static. Each client builds these render-only
// objects from the BSP after receiving the campaign's initial gamestate.
#include "game/jar_campaign_progression.h"
#include "game/jar_campaign_random.h"
#include "qcommon/qfiles.h"

typedef struct {
    const char *name;
    int bytes;
    uint32_t fingerprint;
    float mins[3], maxs[3];
} campaignProp_t;

static const campaignProp_t campaignProps[] = {
#include "../../code/game/g_randomizer_objects.inc"
};

static struct {
    const char *map;
    jarCampaignRandom_t settings;
    int verified[ARRAY_LEN(campaignProps)];
    uint32_t ordinal, digest;
    int changes;
} propRemix;

static void CG_BeginCampaignProps(void) {
    const char *info = CG_ConfigString(CS_SERVERINFO);
    memset(&propRemix, 0, sizeof(propRemix));
    if (cgs.gametype != GT_FFA || cgs.maxclients < 1 || cgs.maxclients > 4 ||
        strcmp(Info_ValueForKey(info, "jar_campaign"), "1") ||
        atoi(Info_ValueForKey(info, "jar_sandbox")) ||
        !JAR_CR_Decode(Info_ValueForKey(info, "jar_remix"), &propRemix.settings) ||
        !(propRemix.settings.flags & JAR_CR_OBJECTS)) return;
    const int id = JAR_CP_MapId(Info_ValueForKey(info, "mapname"));
    if (id == JAR_CP_INVALID) return;
    propRemix.map = JAR_CP_MapName(id);
    propRemix.digest = 2166136261u;
}

static int CG_DecorativeProp(void) {
    static const char *const keys[] = {
        "classname", "model", "origin", "angle", "angles", "notsingle",
        "autobound", "mins", "maxs", "_cs", "_rs", "zoffset", "spawnflags"
    };
    unsigned seen = 0;
    for (int i = 0; i < cg.numSpawnVars; ++i) {
        int k = 0;
        while (k < ARRAY_LEN(keys) && !JAR_CP_Same(cg.spawnVars[i][0], keys[k])) ++k;
        // Reject even empty links, scripts, scales and duplicate keys.
        if (k == ARRAY_LEN(keys) || (seen & (1u << k))) return 0;
        seen |= 1u << k;
        if (!strcmp(keys[k], "classname") && !JAR_CP_Same(cg.spawnVars[i][1], "misc_model_static")) return 0;
        if (!strcmp(keys[k], "spawnflags")) {
            int flags;
            if (!JAR_CR_Number(cg.spawnVars[i][1], &flags) || (flags & ~(256 | 512 | 1024))) return 0;
        }
    }
    return (seen & 3u) == 3u; // classname and model
}

static int CG_CheckPropFile(const campaignProp_t *prop) {
    fileHandle_t f = 0;
    int bytes = trap->FS_Open(prop->name, &f, FS_READ);
    if (!f) return 0;
    uint32_t hash = 2166136261u;
    if (bytes == prop->bytes) {
        while (bytes > 0) {
            unsigned char buffer[1024];
            const int chunk = bytes < (int)sizeof(buffer) ? bytes : (int)sizeof(buffer);
            if (trap->FS_Read(buffer, chunk, f) != chunk) break;
            for (int i = 0; i < chunk; ++i) hash = JAR_CR_Byte(hash, buffer[i]);
            bytes -= chunk;
        }
    }
    trap->FS_Close(f);
    if (bytes || hash != prop->fingerprint) return 0;

    // Classic and Rend2 also look for numbered LODs. None of the original
    // catalog models have those files, so an override has unknown bounds.
    for (int lod = 1; lod < MD3_MAX_LODS; ++lod) {
        char path[MAX_QPATH];
        snprintf(path, sizeof(path), "%.*s_%d.md3", (int)strlen(prop->name) - 4, prop->name, lod);
        f = 0;
        trap->FS_Open(path, &f, FS_READ);
        if (f) {
            trap->FS_Close(f);
            return 0;
        }
    }
    return 1;
}

static int CG_StockProp(int index) {
    int *state = &propRemix.verified[index];
    if (!*state) *state = CG_CheckPropFile(&campaignProps[index]) ? 1 : -1;
    return *state > 0;
}

static int CG_ChooseProp(int source) {
    const campaignProp_t *original = &campaignProps[source];
    int pool[ARRAY_LEN(campaignProps)], count = 0;
    for (int i = 0; i < ARRAY_LEN(campaignProps); ++i) {
        if (i == source) continue;
        const campaignProp_t *p = &campaignProps[i];
        int fits = 1;
        for (int axis = 0; axis < 3; ++axis)
            if (p->mins[axis] < original->mins[axis] || p->maxs[axis] > original->maxs[axis]) fits = 0;
        if (fits) pool[count++] = i;
    }
    if (!count) return -1;
    const uint32_t key = JAR_CR_Decision(&propRemix.settings, propRemix.map,
                                         propRemix.ordinal, "objects-v1", original->name);
    if (propRemix.settings.mode) return pool[key % count];
    int best = pool[0];
    uint32_t score = JAR_CR_Score(key, campaignProps[best].name);
    for (int i = 1; i < count; ++i) {
        const char *name = campaignProps[pool[i]].name;
        const uint32_t next = JAR_CR_Score(key, name);
        if (next > score || (next == score && strcmp(name, campaignProps[best].name) < 0)) {
            best = pool[i];
            score = next;
        }
    }
    return best;
}

static qhandle_t CG_RegisterCampaignProp(const char *model) {
    if (propRemix.map && propRemix.ordinal && CG_DecorativeProp()) {
        for (int i = 0; i < ARRAY_LEN(campaignProps); ++i) {
            if (!JAR_CP_Same(model, campaignProps[i].name)) continue;
            // Choose from the same catalog on every machine. A modified or
            // missing asset falls back to the original, never a local reroll.
            const int choice = CG_ChooseProp(i);
            if (choice < 0 || !CG_StockProp(i) || !CG_StockProp(choice)) break;
            const char *name = campaignProps[choice].name;
            const qhandle_t handle = trap->R_RegisterModel(name);
            if (!handle) break;
            ++propRemix.changes;
            propRemix.digest = JAR_CR_Text(JAR_CR_Word(propRemix.digest, propRemix.ordinal), name, 0);
            return handle;
        }
    }
    return trap->R_RegisterModel(model);
}
