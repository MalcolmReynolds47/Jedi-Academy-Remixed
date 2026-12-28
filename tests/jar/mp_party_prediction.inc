// SPDX-License-Identifier: GPL-2.0-only
#include "../../codemp/cgame/cg_jar_party_prediction.h"

static void CampaignPartyContactCases() {
    const vec3_t start = {64, -96, 48};
    const vec3_t mins = {-15, -15, DEFAULT_MINS_2}, maxs = {15, 15, DEFAULT_MAXS_2};
    const vec3_t crouch = {15, 15, CROUCH_MAXS_2};
    jarPartyTrace_t party{};
    const vec3_t moved = {66, -96, 48};
    CG_JAR_PartyStep(&party, 1008, start);
    CG_JAR_PartyStep(&party, 1008, moved);
    assert(VectorCompare(party.start, start));
    CG_JAR_PartyStep(&party, 1016, moved);
    assert(VectorCompare(party.start, moved));

    for (int sign : {-1, 1}) {
        // The centers move apart, yet the corners overlap after 20 ms.
        const vec3_t crossing = {30.125f * sign, 25.0f * sign, 0};
        const vec3_t velocity = {-100.0f * sign, 160.0f * sign, 0};
        vec3_t base, projected;
        VectorAdd(start, crossing, base);
        VectorMA(base, .020f, velocity, projected);
        assert(DotProduct(crossing, velocity) > 0);
        assert(CG_JAR_PartyClear(start, mins, maxs, base, mins, maxs));
        assert(!CG_JAR_PartyClear(start, mins, maxs, projected, mins, maxs));

        // A follower has already advanced into the leader's old position.
        // The leader's next position still leaves room for normal movement.
        const vec3_t receding = {250.0f * sign, 0, 0};
        VectorCopy(start, base);
        base[0] += sign * 26.125f;
        VectorMA(base, .020f, receding, projected);
        assert(!CG_JAR_PartyClear(start, mins, maxs, base, mins, maxs));
        assert(CG_JAR_PartyClear(start, mins, maxs, projected, mins, maxs));

        for (int axis = 0; axis < 3; ++axis) {
            // Standing over a crouched player has a different flush height
            // from a crouched player standing above us.
            VectorCopy(start, base);
            base[axis] += sign > 0 ? maxs[axis] - mins[axis] : mins[axis] - crouch[axis];
            assert(!CG_JAR_PartyClear(start, mins, maxs, base, mins, crouch));
            base[axis] += sign * .125f;
            assert(CG_JAR_PartyClear(start, mins, maxs, base, mins, crouch));
        }
    }
}

static void CampaignPartySnapshotCases() {
    // Seat 1 predicts against seats 0, 2 and 3. Only seat 3 changes.
    static snapshot_t frames[2];
    const int standing = 15 | (-DEFAULT_MINS_2 << 8) | ((DEFAULT_MAXS_2 + 32) << 16);
    entityState_t fourth{}, previous{};
    fourth.number = 3;
    fourth.eType = ET_PLAYER;
    fourth.solid = standing;
    fourth.pos.trType = TR_LINEAR_STOP;
    fourth.pos.trDuration = 50;
    VectorSet(fourth.pos.trBase, 30.125f, 25, 0);
    VectorSet(fourth.pos.trDelta, -100, 160, 0);
    jarPartyTrace_t party{};
    int sequence = 0;
    auto receive = [&](entityState_t *sent, int count, bool riding = false) {
        byte data[4096]{};
        msg_t wire{};
        MSG_Init(&wire, data, sizeof(data));
        MSG_WriteDeltaEntity(&wire, &previous, sent, qtrue);
        assert(!wire.overflowed);
        MSG_BeginReading(&wire);
        entityState_t decoded{};
        MSG_ReadDeltaEntity(&wire, &previous, &decoded, MSG_ReadBits(&wire, GENTITYNUM_BITS));
        assert(wire.readcount <= wire.cursize && decoded.number == (sent ? 3 : ENTITYNUM_NONE));
        previous = sent ? decoded : entityState_t{};

        snapshot_t& snap = frames[sequence++ & 1];
        snap.ps.clientNum = 1;
        snap.ps.pm_type = PM_NORMAL;
        snap.numEntities = 0;
        for (int seat : {0, 2}) {
            auto& body = snap.entities[snap.numEntities++];
            body.number = seat;
            body.eType = ET_PLAYER;
            body.solid = standing;
        }
        if (sent) snap.entities[snap.numEntities++] = decoded;
        auto& npc = snap.entities[snap.numEntities++];
        npc.number = MAX_CLIENTS;
        npc.eType = ET_NPC;
        npc.solid = standing;

        entityState_t before[4];
        memcpy(before, snap.entities, sizeof(before));
        assert(CG_JAR_BeginPartyTrace(&party, &snap, 1));
        assert(party.count == count && party.rider[3] == (riding ? qtrue : qfalse));
        for (int i = 0; i < count; ++i)
            assert(party.bodies[i] == &snap.entities[i]);
        assert(!memcmp(before, snap.entities, sizeof(before)));
        if (count == 3) {
            const auto& pos = party.bodies[2]->pos;
            assert(pos.trType == TR_LINEAR_STOP && pos.trDuration == 50);
            assert(VectorCompare(pos.trBase, sent->pos.trBase) && VectorCompare(pos.trDelta, sent->pos.trDelta));
        }
    };
    receive(&fourth, 3);
    for (int revival = 0; revival < 2; ++revival) {
        fourth.solid = 0;
        receive(&fourth, 2);
        fourth.solid = standing;
        receive(&fourth, 3);
    }
    fourth.m_iVehicleNum = 80;
    receive(&fourth, 2, true);
    fourth.m_iVehicleNum = 0;
    receive(&fourth, 3);
    receive(nullptr, 2);
    fourth.pos.trBase[0] = -45.5f;
    receive(&fourth, 3);

    auto& snap = frames[(sequence - 1) & 1];
    const auto local = snap.ps;
    for (int i = 0; i < 5; ++i) {
        snap.ps = local;
        assert(CG_JAR_BeginPartyTrace(&party, &snap, 1) && party.count == 3);
        switch (i) {
            case 0: snap.ps.pm_type = PM_DEAD; break;
            case 1: snap.ps.persistant[PERS_TEAM] = TEAM_SPECTATOR; break;
            case 2: snap.ps.pm_flags |= PMF_FOLLOW; break;
            case 3: snap.ps.m_iVehicleNum = 80; break;
            case 4: snap.ps.clientNum = 2; break;
        }
        assert(!CG_JAR_BeginPartyTrace(&party, &snap, 1) && party.count == 0);
    }
    snap.ps = local;
    CampaignPartyContactCases();
    puts("Campaign teammate snapshot changes, local exclusions and projected hull separation passed.");
}
