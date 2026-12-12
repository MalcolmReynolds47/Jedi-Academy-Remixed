// Player selection uses packaged portraits where available. Missing portraits
// use the actual multiplayer body and skin. GPL-2.0-only.
typedef struct {
	char name[MAX_QPATH];
	void *model;
	vec3_t origin;
	qhandle_t skin;
	qboolean visible;
} jarPortrait_t;

// Retain at most the visible page, released on closing the menu.
static jarPortrait_t playerPortraits[PLAYER_CARDS];

static void ClearPortrait(jarPortrait_t *entry)
{
	if (entry->model)
		trap->G2API_CleanGhoul2Models(&entry->model);
	memset(entry, 0, sizeof(*entry));
}

static void FinishPortraits(qboolean shutdown)
{
	for (int i = 0; i < ARRAY_LEN(playerPortraits); ++i) {
		jarPortrait_t *entry = &playerPortraits[i];
		if (entry->name[0] && (shutdown || !entry->visible))
			ClearPortrait(entry);
		entry->visible = qfalse;
	}
}

int UI_ParseAnimationFile(const char *filename, animation_t *animset, qboolean isHumanoid);

extern qboolean uiHasPortraitBounds;
static const vec3_t portraitAngles = {10, 145, 0};

// Fit the posed, visible surfaces once per card. Leave enough space for
// the nearest corner of the bounding box in the 30-degree square view.
static qboolean FitPortrait(jarPortrait_t *entry, int frame)
{
	vec3_t low, high, axes[3], extent = {0};
	if (!uiHasPortraitBounds || !trap->ext.JAR_PortraitBounds ||
		!trap->ext.JAR_PortraitBounds(entry->model, frame, low, high))
		return qfalse;
	AnglesToAxis(portraitAngles, axes);
	VectorClear(entry->origin);
	for (int i = 0; i < 3; ++i) {
		const float midpoint = (low[i] + high[i]) * .5f;
		VectorMA(entry->origin, -midpoint, axes[i], entry->origin);
		for (int j = 0; j < 3; ++j)
			extent[j] += fabsf(axes[i][j]) * (high[i] - low[i]) * .5f;
	}
	entry->origin[0] += extent[0] + fmaxf(extent[1], extent[2]) / .245f + 2;
	return qtrue;
}

static void LoadPortrait(jarPortrait_t *entry, const char *key)
{
	char model[MAX_QPATH], path[MAX_QPATH];
	Q_strncpyz(entry->name, key, sizeof(entry->name));
	Q_strncpyz(model, key, sizeof(model));
	char *skin = strchr(model, '/');
	if (!skin)
		return;
	*skin++ = '\0';
	if (Com_sprintf(path, sizeof(path), "models/players/%s/model.glm", model) >= sizeof(path))
		return;
	if (trap->G2API_InitGhoul2Model(&entry->model, path, 0, 0, 0, 0, 0) < 0 || !entry->model) {
		if (entry->model)
			trap->G2API_CleanGhoul2Models(&entry->model);
		return;
	}
	if (Com_sprintf(path, sizeof(path), "models/players/%s/model_%s.skin", model, skin) < sizeof(path))
		entry->skin = trap->R_RegisterSkin(path);
	if (entry->skin > 0)
		trap->G2API_SetSkin(entry->model, 0, entry->skin, entry->skin);

	// All selectable bodies use the same humanoid rig, including the
	// size-adjusted models. Freeze a neutral frame instead of the bind pose.
	VectorSet(entry->origin, 138, 0, -8);
	const int row = UI_ParseAnimationFile("models/players/_humanoid/animation.cfg", NULL, qfalse);
	if (row >= 0 && bgAllAnims[row].anims) {
		const animation_t *pose = &bgAllAnims[row].anims[BOTH_STAND1];
		if (pose->numFrames && !FitPortrait(entry, pose->firstFrame))
			trap->G2API_SetBoneAnim(entry->model, 0, "model_root", pose->firstFrame,
				pose->firstFrame+1, BONE_ANIM_OVERRIDE_FREEZE, 1, DC->realTime, -1, 0);
	}
}

static void DrawPlayerBody(const char *key, int index, float x, float y, float w, float h)
{
	jarPortrait_t *entry = &playerPortraits[index % ARRAY_LEN(playerPortraits)];
	if (Q_stricmp(entry->name, key)) {
		ClearPortrait(entry);
		LoadPortrait(entry, key);
	}
	entry->visible = qtrue;
	if (!entry->model)
		return;

	refdef_t scene = {0};
	refEntity_t ent = {0};
	char renderer[48];
	uiClientState_t client;
	trap->GetClientState(&client);
	trap->Cvar_VariableStringBuffer("ui_jarRendererActive", renderer, sizeof(renderer));
	const float size = fminf(w * DC->xscale, h * DC->yscale);
	scene.x = (int)((x + w * .5f) * DC->xscale - size * .5f);
	float center = y + h * .5f;
	if (client.connState == CA_ACTIVE && strstr(renderer, "rend2"))
		center = 480 - center;
	scene.y = (int)(center * DC->yscale - size * .5f);
	scene.width = scene.height = (int)size;
	scene.fov_x = scene.fov_y = 30;
	scene.rdflags = RDF_NOWORLDMODEL;
	scene.time = DC->realTime;
	AxisClear(scene.viewaxis);
	ent.ghoul2 = entry->model;
	ent.customSkin = entry->skin;
	ent.radius = 100;
	ent.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW | RF_MINLIGHT;
	memset(ent.shaderRGBA, 255, sizeof(ent.shaderRGBA));
	AnglesToAxis(portraitAngles, ent.axis);
	VectorCopy(entry->origin, ent.origin);
	VectorCopy(ent.origin, ent.oldorigin);
	VectorCopy(ent.origin, ent.lightingOrigin);
	DC->clearScene();
	vec3_t light;
	VectorCopy(ent.lightingOrigin, light);
	light[0] -= 60;
	light[1] += 20;
	light[2] += 28;
	trap->R_AddLightToScene(light, 155, 1, .96f, .91f);
	DC->addRefEntityToScene(&ent);
	DC->renderScene(&scene);
}
