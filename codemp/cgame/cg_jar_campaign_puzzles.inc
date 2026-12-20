// SPDX-License-Identifier: GPL-2.0-only
// The game sets these existing one-bit fields only for authored mission
// objects. Viewers independently decide whether they are using Force Sight.
static void CG_JARMapSight(const entityState_t *state, const refEntity_t *model) {
	refEntity_t shell;
	if (!state->userInt1 || !model->hModel || !cg.snap || (state->eFlags & EF_NODRAW) ||
		!(cg.snap->ps.fd.forcePowersActive & (1 << FP_SEE))) return;
	shell = *model;
	shell.customShader = cgs.media.forceSightBubble;
	shell.renderfx |= RF_NODEPTH | RF_MINLIGHT;
	shell.renderfx &= ~(RF_RGB_TINT | RF_FORCE_ENT_ALPHA);
	shell.shaderRGBA[0] = 75;
	shell.shaderRGBA[1] = 195;
	shell.shaderRGBA[2] = shell.shaderRGBA[3] = 255;
	trap->R_AddRefEntityToScene(&shell);
}

static void CG_JARMapScale(const entityState_t *state, refEntity_t *model) {
	int i;
	for (i = 0; i < 3; ++i) {
		if (!(state->origin2[i] > 0 && state->origin2[i] <= 64)) return;
	}
	VectorCopy(state->origin2,model->modelScale);
	ScaleModelAxis(model);
}
