// Read campaign media durations without opening a sound or video device.
// Server-only code. The same helpers are exercised using memory streams by tests.
#ifndef JAR_SCENE_MEDIA_H
#define JAR_SCENE_MEDIA_H

typedef struct {
	void *file;
	int (*read)(void *file, void *buffer, int bytes);
	int remaining, pos, used;
	unsigned char data[8192];
} jarMediaStream_t;

static int JAR_MediaRead(jarMediaStream_t *in, unsigned char *out, int bytes)
{
	if (bytes < 0 || bytes > in->remaining)
		return 0;
	while (bytes > 0) {
		int chunk;
		if (in->pos == in->used) {
			in->pos = 0;
			chunk = in->remaining > (int)sizeof(in->data) ? (int)sizeof(in->data) : in->remaining;
			in->used = in->read(in->file, in->data, chunk);
			if (in->used <= 0 || in->used > chunk)
				return 0;
		}
		chunk = in->used - in->pos;
		if (chunk > bytes)
			chunk = bytes;
		if (out) {
			memcpy(out, in->data + in->pos, chunk);
			out += chunk;
		}
		in->remaining -= chunk;
		in->pos += chunk;
		bytes -= chunk;
	}
	return 1;
}

static unsigned int JAR_MediaUInt(const unsigned char *p)
{
	return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
		((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int JAR_RoQDuration(jarMediaStream_t *in)
{
	unsigned char header[8];
	int fps, frames = 0;
	if (!JAR_MediaRead(in, header, 8) || header[0] != 0x84 || header[1] != 0x10)
		return 0;
	fps = header[6] + 256 * header[7];
	if (!fps)
		fps = 30;
	if (fps > 240)
		return 0;
	while (in->remaining > 0) {
		unsigned int bytes;
		if (!JAR_MediaRead(in, header, 8))
			return 0;
		bytes = JAR_MediaUInt(header + 2);
		if (bytes > 65528 || !JAR_MediaRead(in, NULL, (int)bytes))
			return 0;
		if (header[0] == 0x11 && header[1] == 0x10)
			++frames;
		if (frames > fps * 300)
			return 0;
	}
	return (frames * 1000 + fps - 1) / fps;
}

static int JAR_WaveDuration(jarMediaStream_t *in)
{
	unsigned char header[16];
	unsigned int rate = 0;
	// RIFF was already read.
	if (!JAR_MediaRead(in, header, 8) || memcmp(header + 4, "WAVE", 4))
		return 0;
	while (JAR_MediaRead(in, header, 8)) {
		unsigned int bytes = JAR_MediaUInt(header + 4);
		if (bytes > (unsigned int)in->remaining)
			return 0;
		if (!memcmp(header, "fmt ", 4)) {
			if (bytes < 16 || !JAR_MediaRead(in, header, 16))
				return 0;
			rate = JAR_MediaUInt(header + 8);
			bytes -= 16;
		} else if (!memcmp(header, "data", 4) && rate > 0) {
			double duration = 1000.0 * bytes / rate;
			return duration <= 300000.0 ? (int)duration : 0;
		}
		if (!JAR_MediaRead(in, NULL, (int)(bytes + (bytes & 1))))
			return 0;
	}
	return 0;
}

static int JAR_VoiceDuration(jarMediaStream_t *in)
{
	// Layer III may have variable bitrate and an empty Xing frame. Count
	// the actual MPEG frames so task groups wait for the spoken line.
	static const int rates[] = {44100, 48000, 32000};
	static const int rate1[] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
	static const int rate2[] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
	unsigned char p[10];
	double duration = 0;
	if (!JAR_MediaRead(in, p, 4))
		return 0;
	if (!memcmp(p, "RIFF", 4))
		return JAR_WaveDuration(in);
	if (!memcmp(p, "ID3", 3)) {
		int tagBytes;
		if (!JAR_MediaRead(in, p + 4, 6))
			return 0;
		tagBytes = ((p[6]&127) << 21) | ((p[7]&127) << 14) | ((p[8]&127) << 7) | (p[9]&127);
		if (!JAR_MediaRead(in, NULL, tagBytes) || !JAR_MediaRead(in, p, 4))
			return 0;
	}
	do {
		int version = (p[1] >> 3) & 3;
		int frequency = (p[2] >> 2) & 3;
		int kbps = (version == 3 ? rate1 : rate2)[p[2] >> 4];
		int hz, bytes, samples;
		if (p[0] != 0xff || (p[1] & 0xe6) != 0xe2 || !kbps || version == 1 || frequency == 3)
			break;
		hz = rates[frequency] >> (version == 3 ? 0 : (version == 2 ? 1 : 2));
		samples = version == 3 ? 1152 : 576;
		bytes = (samples / 8 * kbps * 1000) / hz + ((p[2] >> 1) & 1);
		if (!JAR_MediaRead(in, NULL, bytes - 4))
			break;
		duration += 1000.0 * samples / hz;
		if (duration > 300000.0)
			return 0;
	} while (JAR_MediaRead(in, p, 4));
	return (int)(duration + 0.5);
}

#endif
