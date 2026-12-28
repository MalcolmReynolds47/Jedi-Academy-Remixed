// SPDX-License-Identifier: GPL-2.0-only
// A mission row selects the server's roll. Only the ordinary player view
// consumes it. Nothing is written back to a profile or to gameplay state.
#include "game/jar_campaign_random.h"

static struct {
	int flags, fov;
	float brightness;
	qboolean fastSky, softLights, active, trace;
} campaignLook;

static uint32_t CG_JARViewRoll(const jarCampaignRandom_t *rules, const char *target)
{
	// Match SP's first explicit Apply for this map. Rejoining, restarting a
	// renderer and restoring a save must never advance a local sequence.
	return JAR_CR_Decision(rules, JAR_CP_MapName(missionViewMap), 0,
		rules->mode ? "live-cvars-reroll-v1" : "live-cvars-v1", target);
}

static qboolean CG_JARPlainSky(int id)
{
	// Decorative skies only. Leave vehicles, air battles, visibility
	// triggers, training, moving rail scenery and authored sky portals alone.
	switch (id) {
	case JAR_CP_T1_FATAL: case JAR_CP_T1_SURPRISE:
	case JAR_CP_T2_DPRED: case JAR_CP_T2_RANCOR: case JAR_CP_T2_WEDGE:
	case JAR_CP_T3_BYSS: case JAR_CP_TASPIR1: case JAR_CP_TASPIR2:
	case JAR_CP_VJUN1: case JAR_CP_VJUN3:
		return qtrue;
	default:
		return qfalse;
	}
}

static void CG_JARPrepareView(void)
{
	jarCampaignRandom_t rules;
	missionViewChanged = qfalse;
	memset(&campaignLook, 0, sizeof(campaignLook));
	// Even the gaps between movies on a briefing map are scripted.
	if (!CG_JARMissionActive() || !JAR_CP_Map(missionViewMap) ||
		(missionViewMap >= JAR_CP_ACADEMY1 && missionViewMap <= JAR_CP_ACADEMY6) ||
		missionViewMap == JAR_CP_T1_INTER || missionViewMap == JAR_CP_YAVIN1 ||
		cgs.maxclients < 1 || cgs.maxclients > JAR_CM_SEATS) return;
	const char *info = CG_ConfigString(CS_SERVERINFO);
	if (missionHasTarget) rules = missionTarget;
	else if (!JAR_CR_Decode(Info_ValueForKey(info, "jar_remix"), &rules)) return;
	if (!(rules.flags & JAR_CR_VIEW) || strcmp(Info_ValueForKey(info, "jar_campaign"), "1") ||
		atoi(Info_ValueForKey(info, "jar_sandbox")) ||
		JAR_CP_MapId(Info_ValueForKey(info, "mapname")) != missionViewMap) return;

	campaignLook.flags = rules.flags & JAR_CR_VIEW;
	campaignLook.brightness = 0.85f + 0.4f * ((CG_JARViewRoll(&rules, "jar_sceneBrightness") % 101) / 100.0f);
	campaignLook.fov = (int)(80.5f + 25.0f * ((CG_JARViewRoll(&rules, "cg_fov") % 101) / 100.0f));
	campaignLook.fastSky = CG_JARPlainSky(missionViewMap) && (CG_JARViewRoll(&rules, "r_fastsky") & 1);
	campaignLook.softLights = !(CG_JARViewRoll(&rules, "r_dynamiclight") & 1);
	char developer[16];
	trap->Cvar_VariableStringBuffer("developer", developer, sizeof(developer));
	campaignLook.trace = atoi(developer) != 0;
}

static qboolean CG_JARPlayerView(const playerState_t *ps)
{
	return ps->clientNum == cg.clientNum && ps->pm_type == PM_NORMAL &&
		ps->stats[STAT_HEALTH] > 0 && ps->persistant[PERS_TEAM] != TEAM_SPECTATOR &&
		!(ps->pm_flags & (PMF_FOLLOW | PMF_SCOREBOARD)) && !ps->zoomMode &&
		!ps->duelInProgress && ps->saberLockTime <= cg.time && !ps->m_iVehicleNum && !ps->emplacedIndex &&
		!(ps->fd.forcePowersActive & (1 << FP_SEE)) && !ps->fallingToDeath;
}

static void CG_JARBeginView(void)
{
	if (missionViewChanged) CG_JARPrepareView();
	campaignLook.active = campaignLook.flags && CG_JARMissionActive() && cg.snap &&
		!cg.hyperspace && !cg.zoomed && !cg.showScores && !cg.testModelEntity.hModel &&
		!com_cameraMode.integer && !jarClientScene.movie &&
		// VIDEO_IN and VIDEO_OUT are playback preferences. They remain
		// set after the camera returns to the player, including on late joins.
		!(jarClientScene.flags & ~(JAR_SCENE_VIDEO_IN | JAR_SCENE_VIDEO_OUT)) &&
		// After a successful skip, voteState 1 outlives its short HUD notice.
		jarClientScene.voteState != 2 && !(trap->Key_GetCatcher() & KEYCATCH_UI) &&
		CG_JARPlayerView(&cg.snap->ps) && CG_JARPlayerView(&cg.predictedPlayerState) &&
		!CG_JARSecurityState();
}

static void CG_JAREndView(void)
{
	if (campaignLook.active && campaignLook.trace) {
		campaignLook.trace = qfalse;
		trap->Print("Campaign view %s flags=%d fov=%.0f brightness=%.3f sky=%d softlights=%d\n",
			JAR_CP_MapName(missionViewMap), campaignLook.flags, CG_JARViewFov(),
			campaignLook.flags & JAR_CR_BRIGHTNESS ? campaignLook.brightness : 1.0f,
			(cg.refdef.rdflags & RDF_JAR_FAST_SKY) != 0,
			(campaignLook.flags & JAR_CR_LIGHTS) && campaignLook.softLights);
	}
	cg.refdef.rdflags &= ~RDF_JAR_FAST_SKY;
	campaignLook.active = qfalse;
}

float CG_JARViewFov(void)
{
	if (campaignLook.active && (campaignLook.flags & JAR_CR_FOV) && !(cgs.dmflags & DF_FIXED_FOV) &&
		cg_fov.value >= 50 && cg_fov.value <= 130)
		return campaignLook.fov;
	return cg_fov.value;
}

static void CG_JARViewSky(const char *portal)
{
	if (campaignLook.active && (campaignLook.flags & JAR_CR_SKY) && campaignLook.fastSky &&
		(!portal || !*portal) && !(cg.refdef.rdflags & (RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL | RDF_JAR_SECTION_SKY)))
		cg.refdef.rdflags |= RDF_JAR_FAST_SKY;
}

void CG_JARViewLight(const vec3_t origin, float radius, float red, float green, float blue)
{
	// Only extra light cast by saber blades and muzzle flashes. Preserve
	// their actual glow and FX, searchlights, projectiles and objective cues.
	// The caller consumes the same flicker RNG on either path.
	if (campaignLook.active && (campaignLook.flags & JAR_CR_LIGHTS) && campaignLook.softLights &&
		!(cg.refdef.rdflags & RDF_SKYBOXPORTAL))
		radius *= 0.5f;
	trap->R_AddLightToScene(origin, radius, red, green, blue);
}

void CG_JARViewOverlay(void)
{
	if (!campaignLook.active || !(campaignLook.flags & JAR_CR_BRIGHTNESS) ||
		campaignLook.brightness == 1.0f || cgs.screenXScale <= 0 || cgs.screenYScale <= 0) return;
	const float shade = campaignLook.brightness > 1.0f ? 1.0f : 0.0f;
	const vec4_t color = {shade, shade, shade, fabsf(campaignLook.brightness - 1.0f)};
	// Only the rendered viewport. Leave the border, HUD and subtitles clear.
	CG_FillRect(cg.refdef.x / cgs.screenXScale, cg.refdef.y / cgs.screenYScale,
		cg.refdef.width / cgs.screenXScale, cg.refdef.height / cgs.screenYScale, color);
}
