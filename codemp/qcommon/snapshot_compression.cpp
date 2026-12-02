// Lossless transport for fragmented multiplayer snapshots. GPL-2.0-only.
#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include <vector>
#include <zlib.h>

namespace {
constexpr int minSnapshotSize = 1300;

// The engine processes send and receive on the main thread. Keep one buffer
// across packets and let Netchan own any fragments still in flight.
std::vector<byte> scratch;
}

bool MSG_PackSnapshot(msg_t *msg, int acknowledgement) {
	if (msg->overflowed || msg->cursize < minSnapshotSize || msg->cursize > MAX_MSGLEN - 4)
		return false;

	byte prefix[32]{};
	msg_t header;
	MSG_Init(&header, prefix, sizeof(prefix));
	MSG_WriteLong(&header, acknowledgement);
	MSG_WriteByte(&header, svc_packedSnapshot);
	MSG_WriteLong(&header, msg->cursize);
	// The receiver aligns to readcount after the size field.
	const int available = msg->cursize - header.cursize - 1;
	scratch.resize(msg->cursize);
	uLongf compressed = available;
	if (compress2(scratch.data(), &compressed, msg->data, msg->cursize, Z_BEST_SPEED) != Z_OK)
		return false;

	memcpy(msg->data, prefix, header.cursize);
	memcpy(msg->data + header.cursize, scratch.data(), compressed);
	msg->cursize = header.cursize + static_cast<int>(compressed);
	msg->bit = msg->cursize * 8;
	return true;
}

// Netchan has removed the channel header and XOR encoding. Restore the exact
// original payload before either the ordinary parser or demo writer sees it.
bool MSG_UnpackSnapshot(msg_t *msg) {
	const int start = msg->readcount;
	msg_t header = *msg;
	MSG_Bitstream(&header);
	const int acknowledgement = MSG_ReadLong(&header);
	if (MSG_ReadByte(&header) != svc_packedSnapshot)
		return true;

	const int size = MSG_ReadLong(&header);
	if (header.readcount >= msg->cursize || size < minSnapshotSize ||
	    size > MAX_MSGLEN - 4 || size > msg->maxsize - start ||
	    size <= msg->cursize - start)
		return false;

	scratch.resize(size);
	z_stream stream{};
	stream.next_in = msg->data + header.readcount;
	stream.avail_in = msg->cursize - header.readcount;
	stream.next_out = scratch.data();
	stream.avail_out = size;
	if (inflateInit(&stream) != Z_OK)
		return false;
	const int result = inflate(&stream, Z_FINISH);
	const bool complete = result == Z_STREAM_END && stream.avail_in == 0 && stream.avail_out == 0;
	inflateEnd(&stream);
	if (!complete)
		return false;

	msg_t original;
	MSG_Init(&original, scratch.data(), size);
	original.cursize = size;
	MSG_BeginReading(&original);
	if (MSG_ReadLong(&original) != acknowledgement)
		return false;
	memcpy(msg->data + start, scratch.data(), size);
	msg->cursize = start + size;
	return true;
}
