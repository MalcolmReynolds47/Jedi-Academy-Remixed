// SPDX-License-Identifier: GPL-2.0-only
// Exercise the same frame decoder as both renderers and the game server.
// These tiny fixture poses do not need a model, retail data or a window.
#include "qcommon/q_shared.h"
#define MDXABONEDEF
#include "rd-common/mdx_format.h"
#include "rd-common/jar_clip_frames.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

int QDECL Com_sprintf(char *dst, int bytes, const char *format, ...) {
	va_list args;
	va_start(args, format);
	const int size = std::vsnprintf(dst, bytes, format, args);
	va_end(args);
	CHECK(size >= 0 && size < bytes);
	return size;
}

struct ClipIO {
	const char *name = "";
	std::vector<byte> file;
	char opened[MAX_QPATH] = {};
	int reads = 0, frees = 0;
	void Cvar_VariableStringBuffer(const char *, char *out, int length) {
		Q_strncpyz(out, name, length);
	}
	long FS_ReadFile(const char *path, void **buffer) {
		++reads;
		Q_strncpyz(opened, path, sizeof(opened));
		*buffer = file.empty() ? nullptr : file.data();
		return static_cast<long>(file.size());
	}
	void FS_FreeFile(void *data) {
		CHECK(data == file.data());
		++frees;
	}
	void Printf(int, const char *, ...) {}
} ri;

#include "rd-common/jar_clip_frames.inc"

static mdxaHeader_t clipFile() {
	mdxaHeader_t h = {};
	h.ident = MDXA_IDENT;
	h.version = MDXA_VERSION;
	h.numBones = 53;
	h.numFrames = 2;
	h.ofsFrames = sizeof(h);
	h.ofsCompBonePool = h.ofsFrames + h.numFrames * h.numBones * 3 + 2;
	h.ofsEnd = h.ofsCompBonePool + 2 * sizeof(mdxaCompQuatBone_t);
	ri.file.assign(h.ofsEnd, 0);
	memcpy(ri.file.data(), &h, sizeof(h));
	ri.file[h.ofsFrames + 3 * 105] = 1;
	ri.file[h.ofsCompBonePool] = 12;
	ri.file[h.ofsCompBonePool + sizeof(mdxaCompQuatBone_t)] = 34;
	return h;
}

int main() {
	mdxaHeader_t humanoid = clipFile();
	Q_strncpyz(humanoid.name, JAR_CIN_RIG, sizeof(humanoid.name));
	humanoid.numFrames = 15723;
	const int f = JAR_CIN_FRAME;
	mdxaHeader_t other = humanoid;
	other.name[0] = 'X';
	ri.name = "t1_surprise";
	CHECK(JAR_G2PrepareFrames(&humanoid, 12, 35) == 15723);
	CHECK(JAR_G2PrepareFrames(&other, f, f+1) == 15723 && !ri.reads);
	CHECK(JAR_G2PrepareFrames(&humanoid, f, f+2) == f+2);
	CHECK(!strcmp(ri.opened, "models/players/_humanoid_t1_surprise/_humanoid_t1_surprise.gla"));
	CHECK(ri.reads == 1 && ri.frees == 1);
	CHECK(JAR_G2PrepareFrames(&humanoid, f+1, f+2) == f+2 && ri.reads == 1);
	ri.file.clear();
	CHECK(JAR_G2ClipPose(&humanoid, f, 52)->Comp[0] == 12);
	CHECK(JAR_G2ClipPose(&humanoid, f+1, 52)->Comp[0] == 34);
	CHECK(!JAR_G2ClipPose(&humanoid, f, -1));
	CHECK(!JAR_G2ClipPose(&humanoid, f, 53));
	CHECK(!JAR_G2ClipPose(&humanoid, f-1, 0));
	CHECK(!JAR_G2ClipPose(&humanoid, f+2, 0));
	CHECK(!JAR_G2ClipPose(&other, f, 0));
	ri.name = "../example";
	CHECK(JAR_G2PrepareFrames(&humanoid, f, f+1) == 15723 && ri.reads == 1);
	CHECK(!JAR_G2ClipPose(&humanoid, f, 0));
	ri.name = "academy3";
	CHECK(JAR_G2PrepareFrames(&humanoid, f, f+1) == 15723);
	CHECK(ri.reads == 2 && ri.frees == 1);
	mdxaHeader_t h = clipFile();
	MissionClips storage;
	CHECK(!storage.read(nullptr, 0));
	CHECK(!storage.read(ri.file.data(), h.ofsEnd-1));
	ri.file[h.ofsFrames+1] = 3;
	CHECK(!storage.read(ri.file.data(), h.ofsEnd));
	ri.file[h.ofsFrames+1] = 0;
	CHECK(storage.read(ri.file.data(), h.ofsEnd));
	for (int i=0; i<6; ++i) {
		mdxaHeader_t bad = h;
		switch (i) {
			case 0: bad.numBones = 54; break;
			case 1: bad.numFrames = f; break;
			case 2: bad.ofsCompBonePool = -1; break;
			case 3: bad.ofsFrames = bad.ofsEnd; break;
			case 4: bad.ofsCompBonePool -= 5; break;
			case 5: bad.ofsFrames = 4; break;
		}
		memcpy(ri.file.data(), &bad, sizeof(bad));
		CHECK(!storage.read(ri.file.data(), h.ofsEnd));
	}
	clipFile();
	ri.name = "academy4";
	CHECK(JAR_G2PrepareFrames(&humanoid, f, f+1) == f+2);
	CHECK(ri.reads == 3 && ri.frees == 2);
	return 0;
}
