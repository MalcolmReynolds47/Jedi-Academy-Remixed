// Compare linked inline models against their stock map's real PVS.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <vector>
#include "../../codemp/qcommon/cm_load.cpp"
#include "../../codemp/server/sv_entity_visibility.h"

// Full-world setup, patch generation and shutdown are outside this lump fixture.
cvar_t* com_dedicated;
qboolean Sys_LowPhysicalMemory() { std::abort(); }
cvar_t* Cvar_Get(const char*, const char*, uint32_t, const char*) { std::abort(); }
uint32_t Com_BlockChecksum(const void*, int) { std::abort(); }
void Z_Free(void*) { std::abort(); }
winding_t* BaseWindingForPlane(vec3_t, float) { std::abort(); }
void FreeWinding(winding_t*) { std::abort(); }
void ChopWindingInPlace(winding_t**, vec3_t, float, float) { std::abort(); }
patchCollide_s* CM_GeneratePatchCollide(int, int, vec3_t*) { std::abort(); }
void CM_ClearLevelPatches() { std::abort(); }

static std::vector<byte> hunk;
static size_t hunkUsed;

void* Hunk_Alloc(int size, ha_pref) {
    assert(size >= 0);
    const size_t start = (hunkUsed + 15) & ~size_t(15);
    hunkUsed = start + size;
    assert(hunkUsed <= hunk.size());
    return hunk.data() + start;
}

struct VisibilityProbe {
    SVEntityVisibility visibility{};
    std::vector<int> clusters;
    std::set<int> areas;
    int leaves = 0;
};

static void VisitRetailLeaf(void* context, int cluster, int area) {
    auto& probe = *static_cast<VisibilityProbe*>(context);
    ++probe.leaves;
    probe.visibility.AddCluster(cluster);
    if (cluster >= 0) probe.clusters.push_back(cluster);
    if (area >= 0) probe.areas.insert(area);
}

int RetailVisibilityCase(const char* filename, const char* map) {
    const bool duel = std::strcmp(map, "duel8") == 0;
    assert(duel || std::strcmp(map, "siege_hoth") == 0);
    std::ifstream input(filename, std::ios::binary | std::ios::ate);
    assert(input);
    const auto size = input.tellg();
    assert(size >= sizeof(dheader_t) && size < 64 * 1024 * 1024);
    std::vector<byte> data(static_cast<size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), data.size());
    assert(input);
    dheader_t header;
    std::memcpy(&header, data.data(), sizeof(header));
    assert(header.ident == BSP_IDENT && header.version == BSP_VERSION);
    for (const auto& lump : header.lumps) {
        assert(lump.filelen >= 0 && lump.fileofs >= 0);
        assert(static_cast<size_t>(lump.fileofs) + lump.filelen <= data.size());
    }

    // Load only the collision lumps used for inline bounds, areas and visibility.
    hunk.resize(data.size());
    cmod_base = data.data();
    CMod_LoadLeafs(&header.lumps[LUMP_LEAFS], cmg);
    CMod_LoadLeafBrushes(&header.lumps[LUMP_LEAFBRUSHES], cmg);
    CMod_LoadLeafSurfaces(&header.lumps[LUMP_LEAFSURFACES], cmg);
    CMod_LoadPlanes(&header.lumps[LUMP_PLANES], cmg);
    CMod_LoadSubmodels(&header.lumps[LUMP_MODELS], cmg);
    CMod_LoadNodes(&header.lumps[LUMP_NODES], cmg);
    CMod_LoadVisibility(&header.lumps[LUMP_VISIBILITY], cmg);
    CM_FloodAreaConnections(cmg);
    cvar_t areaChecks{};
    cm_noAreas = &areaChecks;
    const int model = duel ? 6 : 29;
    vec3_t mins, maxs;
    CM_ModelBounds(model, mins, maxs);
    // SV_LinkEntity adds one unit beyond the CM model bounds for clipping.
    for (int axis = 0; axis < 3; ++axis) {
        --mins[axis];
        ++maxs[axis];
    }
    const vec3_t eye = {duel ? -432.f : -832.f, duel ? 2176.f : 772.f, duel ? 808.f : -180.f};
    const int viewLeaf = CM_PointLeafnum(eye);
    const int viewCluster = CM_LeafCluster(viewLeaf);
    const int viewArea = CM_LeafArea(viewLeaf);
    assert(viewCluster == (duel ? 137 : 629) && viewArea == (duel ? 0 : 1));
    const byte* pvs = CM_ClusterPVS(viewCluster);
    const int rowBytes = CM_ClusterPVSBytes();
    VisibilityProbe probe;
    probe.visibility.Clear();
    CM_VisitBoxLeafs(mins, maxs, VisitRetailLeaf, &probe);
    probe.visibility.Finish();
    assert(std::any_of(probe.areas.begin(), probe.areas.end(), [=](int area) {
        return CM_AreasConnected(viewArea, area);
    }));
    assert(probe.clusters.size() > 16);
    std::set<int> visible;
    int firstVisible = -1;
    for (size_t i = 0; i < probe.clusters.size(); ++i) {
        const int cluster = probe.clusters[i];
        assert(cluster / 8 < rowBytes);
        if (pvs[cluster / 8] & (1u << (cluster % 8))) {
            visible.insert(cluster);
            if (firstVisible < 0) firstVisible = static_cast<int>(i);
        }
    }
    if (duel) {
        assert(visible.empty());
    } else {
        assert(firstVisible >= 16 && probe.clusters.back() == 275);
        assert(visible.size() == 1 && visible.count(275));
    }
    const bool included = probe.visibility.Visible(pvs, rowBytes);
    assert(included == !visible.empty());
    std::printf("{\"map\":\"%s\",\"inline_model\":%d,\"view_area\":%d,\"view_cluster\":%d,"
                "\"touch_leaves\":%d,\"touch_clusters\":%zu,\"unique_clusters\":%zu,\"last_cluster\":%d,"
                "\"first_visible_index\":%d,\"visible_cluster_count\":%zu,\"included\":%s}\n",
                map, model, viewArea, viewCluster, probe.leaves, probe.clusters.size(),
                std::set<int>(probe.clusters.begin(), probe.clusters.end()).size(), probe.clusters.back(),
                firstVisible, visible.size(), included ? "true" : "false");
    return 0;
}
