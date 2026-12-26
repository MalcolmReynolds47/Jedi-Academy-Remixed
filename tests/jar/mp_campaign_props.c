// SPDX-License-Identifier: GPL-2.0-only
// Exercise the client decisions without loading a renderer or retail files.
#include "cgame/cg_local.h"
#include "cgame/cg_jar_campaign_props.inc"
#include <assert.h>

cg_t cg;
cgs_t cgs;
static cgameImport_t imports;
cgameImport_t *trap = &imports;
static char *campaign = "1", *map = "hoth2", *options = "", *sandbox = "0";
static int opens, closes, reads, lodOverride, failedModel = -1;

const char *CG_ConfigString(int index) {
    assert(index == CS_SERVERINFO);
    return "server";
}

char *Info_ValueForKey(const char *info, const char *key) {
    assert(!strcmp(info, "server"));
    if (!strcmp(key, "jar_campaign")) return campaign;
    if (!strcmp(key, "mapname")) return map;
    if (!strcmp(key, "jar_remix")) return options;
    if (!strcmp(key, "jar_sandbox")) return sandbox;
    return "";
}

static int Open(const char *name, fileHandle_t *file, fsMode_t mode) {
    assert(mode == FS_READ);
    ++opens;
    *file = !strcmp(name, "sample.md3") || (lodOverride && !strcmp(name, "sample_2.md3"));
    return *file ? 3 : -1;
}

static int Read(void *data, int length, fileHandle_t file) {
    assert(file && length == 3);
    memcpy(data, "abc", 3);
    return reads;
}

static void Close(fileHandle_t file) {
    assert(file);
    ++closes;
}

static qhandle_t Register(const char *name) {
    for (int i = 0; i < ARRAY_LEN(campaignProps); ++i)
        if (!strcmp(campaignProps[i].name, name)) return i == failedModel ? 0 : i + 1;
    return 99;
}

static int Place(void) {
    return CG_RegisterCampaignProp(campaignProps[9].name) - 1;
}

static void Begin(char *settings) {
    options = settings;
    CG_BeginCampaignProps();
    propRemix.ordinal = 375;
}

int main(void) {
    imports.FS_Open = Open;
    imports.FS_Read = Read;
    imports.FS_Close = Close;
    imports.R_RegisterModel = Register;
    cgs.gametype = GT_FFA;
    cgs.maxclients = 4;
    cg.numSpawnVars = 3;
    cg.spawnVars[0][0] = "classname"; cg.spawnVars[0][1] = "misc_model_static";
    cg.spawnVars[1][0] = "model"; cg.spawnVars[1][1] = (char *)campaignProps[9].name;
    cg.spawnVars[2][0] = "spawnflags"; cg.spawnVars[2][1] = "1792";
    Begin(""); assert(Place() == 9);
    Begin("0:0:0"); assert(Place() == 9);
    Begin("31:42:1"); assert(Place() == 9);
    Begin("128:2147483648:0"); assert(Place() == 9);
    campaign = "0"; Begin("128:42:0"); assert(Place() == 9);
    campaign = "1"; sandbox = "1"; Begin(options); assert(Place() == 9);
    sandbox = "0"; map = "mp/ffa3"; Begin(options); assert(Place() == 9);
    map = "hoth2"; cgs.gametype = GT_DUEL; Begin(options); assert(Place() == 9);
    cgs.gametype = GT_FFA; cgs.maxclients = 5; Begin(options); assert(Place() == 9);
    assert(!opens);

    cgs.maxclients = 2;
    Begin("128:42:0");
    assert(propRemix.map && CG_DecorativeProp());
    char *blocked[] = {"target", "targetname", "spawnscript", "modelscale", "modelscale_vec",
                       "model", "count", "groupname", "unrecognized"};
    cg.numSpawnVars = 4;
    cg.spawnVars[3][1] = "";
    for (int i = 0; i < ARRAY_LEN(blocked); ++i) {
        cg.spawnVars[3][0] = blocked[i];
        assert(!CG_DecorativeProp() && Place() == 9);
    }
    cg.numSpawnVars = 3;
    cg.spawnVars[2][1] = "1"; assert(Place() == 9);
    cg.spawnVars[2][1] = "256x"; assert(Place() == 9);
    cg.spawnVars[2][1] = "256";
    cg.spawnVars[0][1] = "misc_model_breakable"; assert(Place() == 9);
    cg.spawnVars[0][1] = "misc_model_static";
    assert(CG_RegisterCampaignProp("models/unknown.md3") == 99 && !opens);

    // Stock SP vectors for the Hoth snow crate. Count ignored BSP rows too.
    assert(CG_ChooseProp(9) == 4);
    propRemix.ordinal = 1; assert(CG_ChooseProp(9) == 4);
    Begin("128:42:1"); assert(CG_ChooseProp(9) == 7);
    propRemix.ordinal = 1; assert(CG_ChooseProp(9) == 1);
    propRemix.ordinal = 2; assert(CG_ChooseProp(9) == 0);
    Begin("128:2147483647:1"); assert(CG_ChooseProp(9) == 1);
    for (int seed = 0; seed < 256; ++seed) {
        propRemix.settings.seed = seed;
        propRemix.settings.mode = seed & 1;
        for (int i = 0; i < ARRAY_LEN(campaignProps); ++i) {
            const int j = CG_ChooseProp(i);
            if (i == 1 || i == 4 || i == 11) { assert(j < 0); continue; }
            assert(j >= 0 && j < ARRAY_LEN(campaignProps) && i != j);
            for (int axis = 0; axis < 3; ++axis) {
                assert(campaignProps[j].mins[axis] >= campaignProps[i].mins[axis]);
                assert(campaignProps[j].maxs[axis] <= campaignProps[i].maxs[axis]);
            }
        }
    }
    Begin("128:42:0");
    assert(Place() == 9 && Place() == 9 && opens == 1); // Missing source cached.
    propRemix.verified[9] = 1;
    assert(Place() == 9 && opens == 2); // Missing target does not reroll.
    propRemix.verified[4] = 1;
    failedModel = 4; assert(Place() == 9 && propRemix.changes == 0);
    failedModel = -1; assert(Place() == 4 && propRemix.changes == 1);
    const uint32_t digest = propRemix.digest;
    Begin("128:42:0");
    assert(propRemix.changes == 0 && !propRemix.verified[9]);
    propRemix.verified[9] = propRemix.verified[4] = 1;
    assert(Place() == 4 && propRemix.digest == digest);
    Begin("0:0:0"); assert(Place() == 9 && opens == 2);

    campaignProp_t sample = {"sample.md3", 3, 440920331u, {0}, {0}};
    reads = 2; assert(!CG_CheckPropFile(&sample));
    reads = 3; assert(CG_CheckPropFile(&sample));
    lodOverride = 1; assert(!CG_CheckPropFile(&sample));
    lodOverride = 0; ++sample.fingerprint; assert(!CG_CheckPropFile(&sample));
    sample.bytes = 4; assert(!CG_CheckPropFile(&sample));
    assert(closes == 6);
    puts("Campaign decorative props: gates, SP vectors, fit, asset validation and reload passed");
    return 0;
}
