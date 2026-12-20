// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_OFFLINE_PARTY_H
#define G_JAR_OFFLINE_PARTY_H

#include "g_jar_campaign_save.h"
#include "../qcommon/jar_checkpoint_stream.h"

// Seats, display names and the scripted protagonist can all change between
// saves. Only the stable private roster index identifies an absent member.
typedef struct {
    int waiting, score, holster, force;
} storyPersonal_t;

static inline unsigned JAR_PO_Mask(const storyPersonal_t *members) {
    unsigned mask = 0;
    for (int i=0; i<JAR_CS_RECORDS; ++i)
        if (members[i].waiting) mask |= 1u<<i;
    return mask;
}

// Version 1 ends immediately before the world stream. Version 2 inserts a
// roster mask and three fields per absent member, in ascending record order.
// Their health, armor, ammunition and gear already live in the character
// journal. Never restore a departed player's position or scripted state here.
static inline void JAR_PO_Stream(jarCheckpointStream_t *s, storyPersonal_t *members,
        int version, int records, unsigned active) {
    if (!s->ok || records<1 || records>JAR_CS_RECORDS || !JAR_CS_PartySupported(version)) {
        s->ok = 0;
        return;
    }
    if (s->src) memset(members,0,sizeof(*members)*JAR_CS_RECORDS);
    if (version == JAR_CS_PARTY_BODIES) {
        if (!s->src && JAR_PO_Mask(members)) s->ok = 0;
        return;
    }
    const unsigned mask = s->src ? (unsigned)JAR_CKGet(s) : JAR_PO_Mask(members);
    if (!mask || mask>>records || (mask & active)) {
        s->ok = 0;
        return;
    }
    if (!s->src) JAR_CKPut(s,(int)mask);
    for (int i=0; i<records && s->ok; ++i) {
        if (!(mask & (1u<<i))) continue;
        storyPersonal_t *p = &members[i];
        if (s->src) {
            p->waiting = 1;
            p->score = JAR_CKGet(s);
            p->holster = JAR_CKGet(s);
            p->force = JAR_CKGet(s);
        } else {
            JAR_CKPut(s,p->score);
            JAR_CKPut(s,p->holster);
            JAR_CKPut(s,p->force);
        }
        if (p->holster<0 || p->holster>2 || p->force<0 || p->force>1000)
            s->ok = 0;
    }
}

#endif
