// SPDX-License-Identifier: GPL-2.0-only
// Exercise production view selection and render calls without a game window.
#include "cgame/cg_local.h"
#include "cgame/cg_jar_scenes.h"
#include "game/jar_campaign_menu.h"
#include "game/jar_campaign_random.h"
#include "qcommon/jar_cinematics.h"
#include <assert.h>

cg_t cg;
cgs_t cgs;
vmCvar_t cg_fov, com_cameraMode;
static snapshot_t snapshot;
static cgameImport_t imports;
cgameImport_t *trap = &imports;
static int missionViewMap, serial, catcher, security, rectangles, lights;
static int traces, debug;
static qboolean missionViewChanged;
static qboolean missionHasTarget;
static jarCampaignRandom_t missionTarget;
static struct { int flags, movie, voteState; } jarClientScene;
static char selection[64], campaign[] = "1", sandbox[] = "0", info[] = "server";
static const char *map;
static vec4_t overlay;
static float spill;

const char *CG_ConfigString(int id) { assert(id == CS_SERVERINFO); return info; }
char *Info_ValueForKey(const char *s, const char *key)
{
	assert(s == info);
	if (!strcmp(key, "jar_remix")) return selection;
	if (!strcmp(key, "jar_campaign")) return campaign;
	if (!strcmp(key, "jar_sandbox")) return sandbox;
	assert(!strcmp(key, "mapname"));
	return (char *)map;
}
qboolean CG_JARMissionActive(void) { return serial > 0 && cgs.gametype == GT_FFA; }
static int Catcher(void) { return catcher; }
static void Developer(const char *name, char *value, int size)
{
	assert(!strcmp(name, "developer"));
	snprintf(value, size, "%d", debug);
}
static void Print(const char *format, ...)
{
	assert(!strncmp(format, "Campaign view ", 14));
	++traces;
}
static const entityState_t *CG_JARSecurityState(void) { return security ? snapshot.entities : NULL; }
static void Light(const vec3_t point, float radius, float red, float green, float blue)
{
	assert(point == cg.refdef.vieworg && red == 1 && green == 0 && blue == .5f);
	spill = radius;
	++lights;
}
void CG_FillRect(float x, float y, float width, float height, const float *color)
{
	assert(x == 80 && y == 60 && width == 480 && height == 360);
	assert(color[0] == color[1] && color[1] == color[2]);
	assert(color[3] > 0 && color[3] <= .25f);
	memcpy(overlay, color, sizeof(overlay));
	++rectangles;
}

#include "cgame/cg_jar_campaign_visuals.inc"

static void Prepare(int id, int flags, int seed, int mode)
{
	missionViewMap = id;
	map = JAR_CP_MapName(id);
	missionViewChanged = qtrue;
	snprintf(selection, sizeof(selection), "%d:%d:%d", flags, seed, mode);
}

static void Check(int fov, float brightness, int simpleSky, float radius)
{
	const playerState_t before = cg.predictedPlayerState;
	rectangles = lights = 0;
	cg.refdef.rdflags = 0;
	CG_JARBeginView();
	assert(CG_JARViewFov() == fov);
	CG_JARViewSky("");
	assert(cg.refdef.rdflags == (simpleSky ? RDF_JAR_FAST_SKY : 0));
	CG_JARViewLight(cg.refdef.vieworg, 80, 1, 0, .5f);
	assert(lights == 1 && spill == radius);
	CG_JARViewOverlay();
	if (brightness == 1) assert(!rectangles);
	else {
		assert(rectangles == 1 && overlay[0] == (brightness > 1 ? 1 : 0));
		assert(fabsf(overlay[3] - fabsf(brightness - 1)) < .0001f);
	}
	CG_JAREndView();
	assert(!cg.refdef.rdflags);
	CG_JARViewOverlay();
	CG_JARViewLight(cg.refdef.vieworg, 80, 1, 0, .5f);
	assert(rectangles == (brightness != 1) && lights == 2 && spill == 80);
	assert(CG_JARViewFov() == cg_fov.value && !memcmp(&cg.predictedPlayerState, &before, sizeof(before)));
}

static void Unchanged(void) { Check((int)cg_fov.value, 1, 0, 80); }

int main(void)
{
	imports.Key_GetCatcher = Catcher;
	imports.Cvar_VariableStringBuffer = Developer;
	imports.Print = Print;
	imports.R_AddLightToScene = Light;
	serial = 1;
	cgs.gametype = GT_FFA;
	cgs.maxclients = 2;
	cgs.screenXScale = 3;
	cgs.screenYScale = 2.25f;
	cg.refdef.x = 240; cg.refdef.y = 135;
	cg.refdef.width = 1440; cg.refdef.height = 810;
	cg_fov.value = 95;
	cg.snap = &snapshot;
	snapshot.ps.stats[STAT_HEALTH] = 100;
	snapshot.ps.pm_type = PM_NORMAL;
	cg.predictedPlayerState = snapshot.ps;
	// Live rules work without rewriting the generated map or video settings.
	Prepare(JAR_CP_T1_FATAL, JAR_CR_AMMO, 4, 1);
	missionHasTarget = qtrue;
	missionTarget = (jarCampaignRandom_t){ JAR_CR_VIEW, 73, 0 };
	Check(83, 1.210f, 1, 40);
	missionViewChanged = qtrue;
	missionTarget = (jarCampaignRandom_t){ 0, 0, 0 };
	Unchanged();
	assert(!strcmp(selection, "2:4:1"));
	missionHasTarget = qfalse;
	// Reference values from SP's live-cvars-v1 and live-cvars-reroll-v1.
	for (int seat = 0; seat < 2; ++seat) {
		cg.clientNum = cg.predictedPlayerState.clientNum = snapshot.ps.clientNum = seat;
		Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 0);
		Check(83, 1.210f, 1, 40);
		Check(83, 1.210f, 1, 40);
		Prepare(JAR_CP_T1_SURPRISE, JAR_CR_VIEW, 73, 0);
		Check(83, 1.210f, 1, 40);
		Prepare(JAR_CP_T1_SURPRISE, JAR_CR_VIEW, 73, 1);
		Check(83, .978f, 1, 40);
		Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 1);
		Check(87, .926f, 0, 40);
		Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, INT_MAX, 1);
		Check(85, 1.018f, 0, 40);
		Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 0, 0);
		Check(83, .942f, 0, 80);
	}
	for (int subset = 0; subset < 16; ++subset) {
		const int flags = subset * JAR_CR_BRIGHTNESS;
		Prepare(JAR_CP_T1_FATAL, flags | JAR_CR_SHOTS, 73, 0);
		Check(flags & JAR_CR_FOV ? 83 : 95, flags & JAR_CR_BRIGHTNESS ? 1.210f : 1,
			(flags & JAR_CR_SKY) != 0, flags & JAR_CR_LIGHTS ? 40 : 80);
	}
	Prepare(JAR_CP_T1_FATAL, 0, 0, 0); Unchanged();
	Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 2); Unchanged();
	Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 0); map = "t1_rail"; Unchanged();
	Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 0); campaign[0] = '0'; Unchanged(); campaign[0] = '1';
	Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 0); sandbox[0] = '1'; Unchanged(); sandbox[0] = '0';
	Prepare(JAR_CP_INVALID, JAR_CR_VIEW, 73, 0); Unchanged();
	Prepare(JAR_CP_ACADEMY1, JAR_CR_VIEW, 73, 0); Unchanged();
	Prepare(JAR_CP_T1_RAIL, JAR_CR_VIEW, 73, 0); Check(83, 1.210f, 0, 40);
	assert(!traces);
	debug = 1;
	Prepare(JAR_CP_T1_FATAL, JAR_CR_VIEW, 73, 0);
	jarClientScene.voteState = 2; Unchanged(); assert(!traces);
	jarClientScene.voteState = 1; Check(83, 1.210f, 1, 40); assert(traces == 1);
	jarClientScene.voteState = 0;
	cgs.dmflags = DF_FIXED_FOV; Check(95, 1.210f, 1, 40); cgs.dmflags = 0;
	cg_fov.value = 140; Check(140, 1.210f, 1, 40); cg_fov.value = 95;
	cgs.gametype = GT_DUEL; Unchanged(); cgs.gametype = GT_FFA;
	serial = 0; Unchanged(); serial = 1;
	catcher = KEYCATCH_UI; Unchanged(); catcher = 0;
	security = 1; Unchanged(); security = 0;
	// Real Bakura gameplay still advertises both video fade preferences
	// after the opening camera stops. Cover every scene bit combination.
	for (int flags = 0; flags <= JAR_SCENE_MASK; ++flags) {
		jarClientScene.flags = flags;
		jarClientScene.movie = 1;
		Unchanged();
		jarClientScene.movie = 0;
		if (flags & (JAR_SCENE_VIEW | JAR_SCENE_LOCK | JAR_SCENE_NOGUNS | JAR_SCENE_NOHUD))
			Unchanged();
		else
			Check(83, 1.210f, 1, 40);
	}
	jarClientScene.flags = 0;
	snapshot.ps.zoomMode = 2; Unchanged(); snapshot.ps.zoomMode = 0;
	cg.predictedPlayerState.zoomMode = 1; Unchanged(); cg.predictedPlayerState.zoomMode = 0;
	snapshot.ps.pm_flags = PMF_FOLLOW; Unchanged(); snapshot.ps.pm_flags = 0;
	snapshot.ps.stats[STAT_HEALTH] = 0; Unchanged(); snapshot.ps.stats[STAT_HEALTH] = 100;
	snapshot.ps.fd.forcePowersActive = 1 << FP_SEE; Unchanged(); snapshot.ps.fd.forcePowersActive = 0;
	snapshot.ps.m_iVehicleNum = 2; Unchanged(); snapshot.ps.m_iVehicleNum = 0;
	snapshot.ps.emplacedIndex = 3; Unchanged(); snapshot.ps.emplacedIndex = 0;
	snapshot.ps.saberLockTime = cg.time + 1; Unchanged(); snapshot.ps.saberLockTime = 0;
	cg.predictedPlayerState.pm_type = PM_INTERMISSION; Unchanged(); cg.predictedPlayerState.pm_type = PM_NORMAL;
	Check(83, 1.210f, 1, 40);
	CG_JARBeginView();
	cg.refdef.rdflags = 0;
	CG_JARViewSky("portal"); assert(!cg.refdef.rdflags);
	cg.refdef.rdflags = RDF_JAR_SECTION_SKY;
	CG_JARViewSky(""); assert(cg.refdef.rdflags == RDF_JAR_SECTION_SKY);
	assert(JAR_SimpleSky(RDF_JAR_FAST_SKY, 0, 0));
	assert(!JAR_SimpleSky(0, 0, 0) && !JAR_SimpleSky(RDF_JAR_FAST_SKY, 1, 0));
	assert(!JAR_SimpleSky(RDF_JAR_FAST_SKY, 0, 1) && !JAR_SimpleSky(RDF_JAR_FAST_SKY | RDF_SKYBOXPORTAL, 0, 0));
	CG_JAREndView();
	assert(traces == 1);
	return 0;
}
