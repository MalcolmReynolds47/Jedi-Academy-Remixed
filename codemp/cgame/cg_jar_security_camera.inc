// Included by cg_view.c before CG_DrawActiveFrame. The multiplayer server
// transmits only this viewer's camera and the extra visibility set it needs.
#include "game/jar_campaign_view.h"

static const entityState_t *CG_JARSecurityState(void) {
	int i;
	if (!cg.snap || cg.snap->ps.clientNum != cg.clientNum || cg.snap->ps.stats[STAT_HEALTH] <= 0)
		return NULL;
	for (i = 0; i < cg.snap->numEntities; ++i) {
		const entityState_t *state = &cg.snap->entities[i];
		if (state->eType == ET_INVISIBLE && state->time2 == JAR_CAMPAIGN_VIEW_TAG &&
			state->owner == cg.clientNum && state->otherEntityNum >= MAX_CLIENTS &&
			state->otherEntityNum < ENTITYNUM_WORLD) return state;
	}
	return NULL;
}

static qboolean CG_JARSecurityView(void) {
	const entityState_t *state = CG_JARSecurityState();
	float aspect;
	if (!state) return qfalse;
	cg.renderingThirdPerson = qtrue;
	VectorCopy(state->origin2, cg.refdef.vieworg);
	VectorCopy(state->apos.trBase, cg.refdef.viewangles);
	AnglesToAxis(cg.refdef.viewangles, cg.refdef.viewaxis);
	aspect = cg.refdef.height > 0 ? (float)cg.refdef.width / cg.refdef.height : 4.0f / 3.0f;
	cg.refdef.fov_y = (state->frame & JAR_VIEW_TURRET) ? 58.0f : 68.0f;
	cg.refdef.fov_x = RAD2DEG(2.0f * atanf(tanf(DEG2RAD(cg.refdef.fov_y) * 0.5f) * aspect));
	return qtrue;
}

qboolean CG_JARSecurityDraw(void) {
	static const vec4_t frame = {0.07f, 0.13f, 0.18f, 0.85f};
	static const vec4_t text = {0.86f, 0.96f, 1, 1};
	static const vec4_t green = {0.42f, 1, 0.64f, 1};
	static const vec4_t red = {1, 0.32f, 0.22f, 1};
	const entityState_t *state = CG_JARSecurityState();
	const char *hint;
	if (!state) return qfalse;
	CG_FillRect(0, 0, 640, 25, frame);
	CG_FillRect(0, 451, 640, 29, frame);
	if (state->frame & JAR_VIEW_TURRET) {
		hint = "Fire to shoot    Use or move to exit";
		CG_DrawStringExt(13, 6, "GUN TURRET", text, qtrue, qtrue, 8, 14, 0);
		if (state->maxhealth) {
			float fraction = Com_Clamp(0, 1, (float)state->health / state->maxhealth);
			CG_DrawStringExt(403, 6, va("Hull %d", state->health), text, qtrue, qtrue, 8, 14, 0);
			CG_DrawRect(490, 7, 136, 10, 1, text);
			CG_FillRect(492, 9, 132 * fraction, 6, fraction > 0.25f ? green : red);
		}
		CG_FillRect(304, 239, 10, 2, green);
		CG_FillRect(326, 239, 10, 2, green);
		CG_FillRect(319, 224, 2, 10, green);
		CG_FillRect(319, 246, 2, 10, green);
	} else {
		hint = (state->frame & JAR_VIEW_CYCLE) ? "Use for next camera    Move to exit" : "Use or move to exit";
		CG_DrawStringExt(13, 6, "SECURITY CAMERA", text, qtrue, qtrue, 8, 14, 0);
	}
	CG_DrawStringExt(320 - 4 * (int)strlen(hint), 458, hint, text, qtrue, qtrue, 8, 14, 0);
	return qtrue;
}
