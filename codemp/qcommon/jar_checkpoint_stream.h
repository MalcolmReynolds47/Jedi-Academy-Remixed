// Multiplayer campaign checkpoint framing. The server alone owns this data.
// Unsigned lengths and a tagged, versioned little-endian payload. The
// checksum detects truncated or accidentally corrupted local save files.
#ifndef JAR_CHECKPOINT_STREAM_H
#define JAR_CHECKPOINT_STREAM_H

#include <stdint.h>
#include <string.h>

#define JAR_CHECKPOINT_BLOB_MAX (16*1024*1024)
#define JAR_CHECKPOINT_HEADER 16

typedef struct {
	unsigned char *dst;
	const unsigned char *src;
	int pos, size, ok;
} jarCheckpointStream_t;

static inline uint32_t JAR_CKChecksum(const unsigned char *p, int n)
{
	uint32_t h = 2166136261u;
	while (n-- > 0)
		h = (h ^ *p++) * 16777619u;
	return h;
}

static inline void JAR_CKPut32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

static inline uint32_t JAR_CKGet32(const unsigned char *p)
{
	return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void JAR_CKBegin(jarCheckpointStream_t *s, void *dst, int capacity)
{
	s->src = NULL;
	s->dst = (unsigned char *)dst;
	s->size = !dst || capacity > JAR_CHECKPOINT_BLOB_MAX ? JAR_CHECKPOINT_BLOB_MAX : capacity;
	s->pos = JAR_CHECKPOINT_HEADER;
	s->ok = dst ? s->size >= JAR_CHECKPOINT_HEADER : capacity == 0;
}

static inline int JAR_CKFinish(jarCheckpointStream_t *s, uint32_t magic, uint32_t version)
{
	if (!s->ok)
		return 0;
	if (s->dst) {
		JAR_CKPut32(s->dst, magic);
		JAR_CKPut32(s->dst + 4, version);
		JAR_CKPut32(s->dst + 8, (uint32_t)s->pos);
		JAR_CKPut32(s->dst + 12, JAR_CKChecksum(s->dst + JAR_CHECKPOINT_HEADER,
			s->pos - JAR_CHECKPOINT_HEADER));
	}
	return s->pos;
}

static inline int JAR_CKOpen(jarCheckpointStream_t *s, const void *src, int n, uint32_t magic, uint32_t version)
{
	s->src = (const unsigned char *)src;
	s->dst = NULL;
	s->size = n;
	s->pos = JAR_CHECKPOINT_HEADER;
	s->ok = src && n >= JAR_CHECKPOINT_HEADER && n <= JAR_CHECKPOINT_BLOB_MAX &&
		JAR_CKGet32(s->src) == magic && JAR_CKGet32(s->src + 4) == version &&
		JAR_CKGet32(s->src + 8) == (uint32_t)n &&
		JAR_CKGet32(s->src + 12) == JAR_CKChecksum(s->src + JAR_CHECKPOINT_HEADER, n - JAR_CHECKPOINT_HEADER);
	return s->ok;
}

static inline void JAR_CKWrite(jarCheckpointStream_t *s, const void *p, int n)
{
	if (!s->ok || !p || n < 0 || n > s->size - s->pos) {
		s->ok = 0;
		return;
	}
	if (s->dst)
		memcpy(s->dst + s->pos, p, n);
	s->pos += n;
}

static inline const unsigned char *JAR_CKRead(jarCheckpointStream_t *s, int n)
{
	if (!s->ok || !s->src || n < 0 || n > s->size - s->pos) {
		s->ok = 0;
		return NULL;
	}
	s->pos += n;
	return s->src + s->pos - n;
}

static inline void JAR_CKPut(jarCheckpointStream_t *s, int value)
{
	unsigned char bytes[4];
	JAR_CKPut32(bytes, (uint32_t)value);
	JAR_CKWrite(s, bytes, sizeof(bytes));
}

static inline int JAR_CKGet(jarCheckpointStream_t *s)
{
	const unsigned char *p = JAR_CKRead(s, 4);
	return p ? (int)JAR_CKGet32(p) : 0;
}

static inline int JAR_CKCount(jarCheckpointStream_t *s, int max)
{
	int n = JAR_CKGet(s);
	if (n < 0 || n > max) {
		s->ok = 0;
		return 0;
	}
	return n;
}

static inline void JAR_CKPutString(jarCheckpointStream_t *s, const char *p, int capacity)
{
	int len = 0;
	if (p) {
		while (len < capacity && p[len])
			++len;
	}
	if (len == capacity) {
		s->ok = 0;
		return;
	}
	JAR_CKPut(s, len);
	if (len)
		JAR_CKWrite(s, p, len);
}

static inline int JAR_CKGetString(jarCheckpointStream_t *s, char *out, int capacity)
{
	int n = JAR_CKCount(s, capacity - 1);
	const unsigned char *bytes = JAR_CKRead(s, n);
	if (!bytes || memchr(bytes, 0, n)) {
		s->ok = 0;
		return 0;
	}
	memcpy(out, bytes, n);
	out[n] = 0;
	return 1;
}

static inline int JAR_CKMapSlot(int old, const int *map, int count)
{
	if (old < 0 || old >= ENTITYNUM_WORLD)
		return -1;
	if (!map)
		return old;
	if (old >= count || map[old] < 0 || map[old] >= ENTITYNUM_WORLD)
		return -1;
	return map[old];
}

#endif
