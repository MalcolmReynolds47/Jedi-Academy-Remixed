// Compare the negotiated representation with the ordinary message saved in a demo.
#include <fstream>

static int CheckSnapshotPayload(const std::vector<byte> &original, bool expectPacked = false) {
    std::vector<byte> buffer(original.size() + 4);
    msg_t msg;
    MSG_Init(&msg, buffer.data(), static_cast<int>(original.size()));
    memcpy(msg.data, original.data(), original.size());
    msg.cursize = static_cast<int>(original.size());
    MSG_BeginReading(&msg);
    const int ack = MSG_ReadLong(&msg);
    const bool packed = MSG_PackSnapshot(&msg, ack);
    assert(!expectPacked || packed);
    const int wireSize = msg.cursize;
    assert(packed ? wireSize < (int)original.size() : wireSize == (int)original.size());
    memmove(buffer.data() + 4, buffer.data(), wireSize);
    memset(buffer.data(), 0x5a, 4);
    MSG_InitOOB(&msg, buffer.data(), static_cast<int>(buffer.size()));
    msg.cursize = wireSize + 4;
    MSG_BeginReadingOOB(&msg);
    MSG_ReadLong(&msg);
    if (packed) {
        msg_t truncated = msg;
        --truncated.cursize;
        assert(!MSG_UnpackSnapshot(&truncated));
        msg_t shortBuffer = msg;
        --shortBuffer.maxsize;
        assert(!MSG_UnpackSnapshot(&shortBuffer));
    }
    assert(MSG_UnpackSnapshot(&msg));
    assert(msg.readcount == 4 && msg.bit == 32 && msg.oob && buffer[0] == 0x5a);
    assert(msg.cursize == (int)buffer.size() && !memcmp(buffer.data()+4, original.data(), original.size()));
    return wireSize;
}

static void CheckPackedSnapshots() {
    for (int size : {64, 1299, 1300, 1301, 100000, MAX_MSGLEN-4}) {
        std::vector<byte> data(size);
        msg_t msg;
        MSG_Init(&msg, data.data(), size);
        MSG_WriteLong(&msg, 29);
        MSG_WriteByte(&msg, svc_snapshot);
        CheckSnapshotPayload(data, size >= 1300);
    }
    std::vector<byte> noise(32768);
    unsigned seed = 7;
    for (auto &b : noise) {
        seed = seed * 1664525u + 1013904223u;
        b = static_cast<byte>(seed >> 24);
    }
    msg_t msg;
    MSG_Init(&msg, noise.data(), static_cast<int>(noise.size()));
    MSG_WriteLong(&msg, 0);
    MSG_WriteByte(&msg, svc_snapshot);
    assert(CheckSnapshotPayload(noise) == static_cast<int>(noise.size()));
}

static int SnapshotWireDemo(const char *path) {
    std::ifstream demo(path, std::ios::binary);
    int32_t header[2];
    while (demo.read(reinterpret_cast<char *>(header), sizeof(header))) {
        const int sequence = LittleLong(header[0]), size = LittleLong(header[1]);
        if (sequence == -1 && size == -1)
            return 0;
        if (sequence < 0 || size <= 0 || size > MAX_MSGLEN)
            return 1;
        std::vector<byte> payload(size);
        if (!demo.read(reinterpret_cast<char *>(payload.data()), size))
            return 1;
        printf("%d %d %d\n", sequence, size, CheckSnapshotPayload(payload));
    }
    return 1;
}
