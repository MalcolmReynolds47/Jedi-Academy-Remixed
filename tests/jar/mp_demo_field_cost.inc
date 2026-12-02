// Attribute native demo bits using a copy of the read cursor. The ordinary
// client decoder still owns state reconstruction and checks the end position.
struct DemoFieldCost {
    long long flags = 0;
    long long values = 0;
    long long changes = 0;
};
struct DemoSnapshotCost {
    bool active = false;
    bool compareIdle = false;
    int savedBits = 0;
    long long deltaFrames = 0;
    long long messageBits = 0;
    long long entityBits = 0;
    long long npcRecords = 0;
    DemoFieldCost npc[ARRAY_LEN(entityStateFields)]{};
};
static DemoSnapshotCost demoCost;

// Measure the exact entity record either encoder would send for this sample.
// Gamestate baselines themselves are transmitted unchanged.
static int DemoEntityBits(entityState_t *from, entityState_t *to, qboolean force) {
    byte bytes[2048]{};
    msg_t message;
    MSG_Init(&message, bytes, sizeof(bytes));
    MSG_WriteDeltaEntity(&message, from, to, force);
    if (message.overflowed)
        throw std::runtime_error("Demo comparison record overflow");
    return message.bit;
}

static void CompareNpcRecord(entityState_t *from, entityState_t *to, int number) {
    if (to->number == ENTITYNUM_NONE)
        return; // Removal carries only the slot number and a flag.
    const qboolean baseline = (qboolean)(from == &cl.entityBaselines[number]);
    entityState_t oldWire, newWire;
    if (baseline)
        oldWire = *from;
    else
        SV_CopySnapshotEntity(&oldWire, from);
    SV_CopySnapshotEntity(&newWire, to);
    if (oldWire.pos.trTime != from->pos.trTime || newWire.pos.trTime != to->pos.trTime) {
        demoCost.savedBits += DemoEntityBits(from, to, baseline) - DemoEntityBits(&oldWire, &newWire, baseline);
    }
}

static void ReadProfiledDelta(msg_t *msg, entityState_t *from, entityState_t *to, int number) {
    if (demoCost.compareIdle) {
        MSG_ReadDeltaEntity(msg, from, to, number);
        CompareNpcRecord(from, to, number);
        return;
    }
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
