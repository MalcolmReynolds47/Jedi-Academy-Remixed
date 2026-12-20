// SPDX-License-Identifier: GPL-2.0-only
// Included once by each renderer and the dedicated Ghoul2 implementation.
// Only copy the compressed pose data from the active mission. Keep bone
// transforms, attachments, skinning and animation blending on the base rig.
#include "qcommon/jar_campaign_clips.h"
#include <vector>

namespace {
struct MissionClips {
	char map[MAX_QPATH] = {};
	int frames = 0;
	std::vector<byte> indices;
	std::vector<mdxaCompQuatBone_t> poses;

	bool read(const void *file, int length) {
		mdxaHeader_t h;
		if (!file || length < int(sizeof(h))) return false;
		memcpy(&h,file,sizeof(h));
		if (h.ident != MDXA_IDENT || h.version != MDXA_VERSION || h.ofsEnd != length ||
		    h.numFrames < 1 || h.numFrames >= JAR_CIN_FRAME || h.numBones != 53 ||
		    h.ofsFrames < int(sizeof(h)) || h.ofsCompBonePool < h.ofsFrames ||
		    h.ofsCompBonePool >= length) return false;
		const int bytes = h.numFrames*h.numBones*3;
		const int pool = length-h.ofsCompBonePool;
		if (bytes > h.ofsCompBonePool-h.ofsFrames || pool%sizeof(mdxaCompQuatBone_t)) return false;
		const unsigned count = unsigned(pool/sizeof(mdxaCompQuatBone_t));
		const byte *data = static_cast<const byte *>(file);
		const byte *table = data+h.ofsFrames;
		for (int i=0; i<bytes; i+=3)
			if (unsigned(table[i] | table[i+1]<<8 | table[i+2]<<16) >= count) return false;
		indices.assign(table,table+bytes);
		poses.resize(count);
		memcpy(poses.data(),data+h.ofsCompBonePool,pool);
		frames = h.numFrames;
		return true;
	}
};

MissionClips clips;
bool JAR_ClipRig(const mdxaHeader_t *rig) {
	return rig->numBones == 53 && rig->numFrames < JAR_CIN_FRAME &&
	       !Q_stricmpn(rig->name,JAR_CIN_RIG,sizeof(JAR_CIN_RIG));
}
}

int JAR_G2FrameLimit(const mdxaHeader_t *rig) {
	return clips.frames && JAR_ClipRig(rig) ? JAR_CIN_FRAME+clips.frames : rig->numFrames;
}

int JAR_G2PrepareFrames(const mdxaHeader_t *rig, int first, int end) {
	if ((first>=JAR_CIN_FRAME || end>JAR_CIN_FRAME) && JAR_ClipRig(rig)) {
		char name[MAX_QPATH];
		ri.Cvar_VariableStringBuffer(JAR_CIN_BANK,name,sizeof(name));
		if (strcmp(clips.map,name)) {
			clips = MissionClips();
			// Only single-component mission names can select local assets.
			const size_t len = strlen(name);
			if (!len || len>11 || strspn(name,"abcdefghijklmnopqrstuvwxyz0123456789_")!=len)
				return rig->numFrames;
			Q_strncpyz(clips.map,name,sizeof(clips.map));
			char path[MAX_QPATH];
			Com_sprintf(path,sizeof(path),JAR_CIN_FOLDER "_humanoid_%s.gla",name,name);
			void *data = nullptr;
			const long length = ri.FS_ReadFile(path,&data);
			if (length>0 && length<=32*1024*1024 && clips.read(data,int(length)))
				ri.Printf(PRINT_DEVELOPER,"Campaign poses %s: %i frames\n",name,clips.frames);
			else
				ri.Printf(PRINT_WARNING,"Could not load campaign poses for %s\n",name);
			if (data) ri.FS_FreeFile(data);
		}
	}
	return JAR_G2FrameLimit(rig);
}

// Look up the two endpoints independently so ordinary motion can blend
// directly into and out of an authored scene, even on different bones.
static mdxaCompQuatBone_t *JAR_G2ClipPose(const mdxaHeader_t *rig, int frame, int bone) {
	if (frame<JAR_CIN_FRAME || frame-JAR_CIN_FRAME>=clips.frames ||
	    bone<0 || bone>=53 || !JAR_ClipRig(rig)) return nullptr;
	const byte *p = clips.indices.data()+((frame-JAR_CIN_FRAME)*53+bone)*3;
	return &clips.poses[p[0] | p[1]<<8 | p[2]<<16];
}
