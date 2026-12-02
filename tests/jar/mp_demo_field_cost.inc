// Attribute native demo bits using a copy of the read cursor. The ordinary
// client decoder still owns state reconstruction and checks the end position.
struct DemoFieldCost {
    long long flags = 0;
    long long values = 0;
    long long changes = 0;
};
struct DemoSnapshotCost {
    bool active = false;
    long long deltaFrames = 0;
    long long messageBits = 0;
    long long entityBits = 0;
    long long npcRecords = 0;
    DemoFieldCost npc[ARRAY_LEN(entityStateFields)]{};
};
static DemoSnapshotCost demoCost;

static void ReadProfiledDelta(msg_t *msg, entityState_t *from, entityState_t *to, int number) {
    if (!demoCost.active) {
        MSG_ReadDeltaEntity(msg, from, to, number);
        return;
    }
    msg_t cursor = *msg;
    MSG_ReadDeltaEntity(msg, from, to, number);
    if (to->number == ENTITYNUM_NONE || to->eType != ET_NPC)
        return;

    ++demoCost.npcRecords;
    MSG_ReadBits(&cursor, 1); // removal flag
    if (!MSG_ReadBits(&cursor, 1))
        return;
    const int last = MSG_ReadByte(&cursor);
    for (int i = 0; i < last; ++i) {
        DemoFieldCost &cost = demoCost.npc[i];
        ++cost.flags;
        if (!MSG_ReadBits(&cursor, 1))
            continue;
        ++cost.changes;
        const int start = cursor.bit;
        if (MSG_ReadBits(&cursor, 1)) {
            int width = entityStateFields[i].bits;
            if (!width)
                width = MSG_ReadBits(&cursor, 1) ? 32 : FLOAT_INT_BITS;
            MSG_ReadBits(&cursor, width);
        }
        cost.values += cursor.bit - start;
    }
    if (cursor.bit != msg->bit || cursor.readcount > cursor.cursize)
        throw std::runtime_error("Demo field costs disagree with the native entity decoder");
}

static void PrintDemoCosts() {
    printf("summary %lld %lld %lld %lld\n", demoCost.deltaFrames, demoCost.messageBits,
           demoCost.entityBits, demoCost.npcRecords);
    for (size_t i = 0; i < ARRAY_LEN(entityStateFields); ++i) {
        const DemoFieldCost &cost = demoCost.npc[i];
        if (cost.flags)
            printf("field %s %lld %lld %lld\n", entityStateFields[i].name,
                   cost.changes, cost.flags, cost.values);
    }
}
