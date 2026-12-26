// SPDX-License-Identifier: GPL-2.0-only
#ifndef JAR_CAMPAIGN_SERVERINFO_H
#define JAR_CAMPAIGN_SERVERINFO_H

#include "qcommon/q_shared.h"
#include "game/jar_campaign_progression.h"
#include "game/jar_campaign_random.h"

// Count only the complete public pairs Info_SetValueForKey can emit.
static inline size_t JAR_ServerInfoBytes(const cvar_t *v) {
    if (!(v->flags & CVAR_SERVERINFO) || (v->flags & CVAR_INTERNAL) ||
        !v->name || !v->string || !*v->string ||
        strpbrk(v->name, "\\;\"") || strpbrk(v->string, "\\;\"")) return 0;
    return strlen(v->name) + strlen(v->string) + 2;
}

static inline int JAR_CampaignInfoKey(const char *key) {
    static const char *const required[] = {
        "jar_campaign", "jar_remix", "g_gametype", "jar_sandbox", "sv_maxclients", "protocol", "mapname"
    };
    for (int i=0; i<ARRAY_LEN(required); ++i)
        if (!Q_stricmp(key,required[i])) return 1;
    return 0;
}

// An oversized server description can crowd out sv_maxclients or jar_remix
// depending on cvar order. Reserve the keys clients need on first load and
// late join. Leave the original packer in charge whenever the record fits.
static inline int JAR_PackCampaignServerInfo(char *out, const cvar_t *vars) {
    char core[MAX_INFO_STRING] = {0};
    size_t total = 0;
    for (const cvar_t *v=vars; v; v=v->next) {
        const size_t bytes = JAR_ServerInfoBytes(v);
        if (!bytes) continue;
        total += bytes;
        if (JAR_CampaignInfoKey(v->name)) {
            if (strlen(core) + bytes >= sizeof(core)) return 0;
            Info_SetValueForKey(core,v->name,v->string);
        }
    }
    if (total < MAX_INFO_STRING) return 0;
    jarCampaignRandom_t rules;
    int players;
    if (strcmp(Info_ValueForKey(core,"jar_campaign"),"1") ||
        strcmp(Info_ValueForKey(core,"g_gametype"),"0") ||
        strcmp(Info_ValueForKey(core,"jar_sandbox"),"0") ||
        !JAR_CR_Number(Info_ValueForKey(core,"sv_maxclients"),&players) || players < 1 || players > 4 ||
        JAR_CP_MapId(Info_ValueForKey(core,"mapname")) == JAR_CP_INVALID ||
        !JAR_CR_Decode(Info_ValueForKey(core,"jar_remix"),&rules) || !rules.flags) return 0;

    for (const cvar_t *v=vars; v; v=v->next) {
        const size_t bytes = JAR_ServerInfoBytes(v);
        if (bytes && strlen(core) + bytes < sizeof(core) && !JAR_CampaignInfoKey(v->name))
            Info_SetValueForKey(core,v->name,v->string);
    }
    Q_strncpyz(out,core,MAX_INFO_STRING);
    return 1;
}

#endif
