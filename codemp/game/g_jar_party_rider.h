// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_PARTY_RIDER_H
#define G_JAR_PARTY_RIDER_H

static inline qboolean JAR_PassengerMover(int number)
{
    if (number < MAX_CLIENTS || number >= level.num_entities || number >= ENTITYNUM_WORLD)
        return qfalse;
    const gentity_t *support = &g_entities[number];
    return support->inuse && support->r.linked && support->r.bmodel && support->s.eType == ET_MOVER;
}

// Use Pmove's short ground probe after a fresh placement or once the
// restored world is linked. A lift can move before the first command.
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
    if (!tr.startsolid && !tr.allsolid && tr.fraction < 1 && tr.plane.normal[2] >= 0.7f &&
        JAR_PassengerMover(tr.entityNum))
        player->s.groundEntityNum = ps->groundEntityNum = tr.entityNum;
}

#endif
