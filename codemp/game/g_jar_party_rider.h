// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_PARTY_RIDER_H
#define G_JAR_PARTY_RIDER_H

// A saved party member gets a new body before the world is rebuilt.
// Use Pmove's short ground probe once the movers have their restored
// positions. A descending car may move before the first user command.
static inline void JAR_RestorePassenger(gentity_t *player)
{
    playerState_t *ps = &player->client->ps;
    if (ps->velocity[2] || ps->m_iVehicleNum)
        return;

    trace_t tr;
    vec3_t end;
    VectorCopy(ps->origin, end);
    end[2] -= 0.25f;
    trap->Trace(&tr, ps->origin, player->r.mins, player->r.maxs, end, player->s.number,
                MASK_PLAYERSOLID, qfalse, 0, 0);
    if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.plane.normal[2] < 0.7f ||
        tr.entityNum < MAX_CLIENTS || tr.entityNum >= level.num_entities || tr.entityNum >= ENTITYNUM_WORLD)
        return;

    const gentity_t *support = &g_entities[tr.entityNum];
    if (support->inuse && support->r.linked && support->r.bmodel && support->s.eType == ET_MOVER)
        player->s.groundEntityNum = ps->groundEntityNum = tr.entityNum;
}

#endif
