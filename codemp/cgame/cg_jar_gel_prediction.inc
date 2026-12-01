// Index the same authoritative snapshot used to replay the player's commands.
#include "../game/jar_mp_gel.h"
static const snapshot_t* cg_gelSnapshot;
static int cg_numGelPatches;
static const entityState_t* cg_gelPatches[MAX_ENTITIES_IN_SNAPSHOT];

static int CG_GelAt(int clientNum, const vec3_t contact, const vec3_t normal) {
	const entityState_t* best = NULL;
	for (int i = cg_numGelPatches - 1; i >= 0; --i) {
		const entityState_t* patch = cg_gelPatches[i];
		if (JAR_MP_GelNewer(patch, best) && JAR_MP_GelCovers(patch, contact, normal))
			best = patch;
	}
	return JAR_MP_GelAllows(best, clientNum) ? JAR_MP_GelPatch(best) : 0;
}

static void CG_UseGelSnapshot(const snapshot_t* snap) {
	if (cg_gelSnapshot != snap) {
		cg_gelSnapshot = snap;
		cg_numGelPatches = 0;
		for (int i = 0; i < snap->numEntities; ++i) {
			if (JAR_MP_GelPatch(&snap->entities[i]))
				cg_gelPatches[cg_numGelPatches++] = &snap->entities[i];
		}
	}
	cg_pmove.gelAt = cg_numGelPatches ? CG_GelAt : NULL;
}
