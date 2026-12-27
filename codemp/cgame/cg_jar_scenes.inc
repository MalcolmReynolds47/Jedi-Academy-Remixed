// Client presentation of multiplayer ICARUS shots. Local rendering and
// subtitle language are independent, the cinematic clock is the server's.
#include "cg_jar_scenes.h"
#include "qcommon/jar_cinematics.h"
#include "ui/ui_shared.h"

typedef struct {
	int flags, cameraNum, movie, movieStart, movieLength;
	int cameraStart, cameraStop;
	int fadeStart, fadeDuration, shakeStart, shakeDuration;
	vec4_t fadeFrom, fadeTo;
	float shake;
	int speechStart, speechDuration, lineCount;
	int votes, players, voted, voteState, promptUntil;
	char lines[12][256];
	qboolean cameraFound, received;
	unsigned short visual[MAX_GENTITIES];
} jarClientScene_t;

static jarClientScene_t jarClientScene;
static int jarMovieHandle = -1;
static qhandle_t jarTitleShader;
static struct { int index, end; } jarHeard[MAX_GENTITIES];

typedef struct {
	void *owner;
	int serial, applied;
} jarClientVisual_t;
static jarClientVisual_t jarVisuals[MAX_GENTITIES];
static void *jarSceneModels[JAR_SCENE_PROPS];
static qboolean jarSceneModelTried[JAR_SCENE_PROPS];

static void CG_JARMovieStop(void)
{
	if (jarMovieHandle >= 0)
		trap->CIN_StopCinematic(jarMovieHandle);
	jarMovieHandle = -1;
	jarTitleShader = 0;
}

void CG_JARSceneReset(void)
{
	int i;
	CG_JARMovieStop();
	for (i = 1; i < JAR_SCENE_PROPS; ++i) {
		if (jarSceneModels[i])
			trap->G2API_CleanGhoul2Models(&jarSceneModels[i]);
		jarSceneModelTried[i] = qfalse;
	}
	memset(jarVisuals, 0, sizeof(jarVisuals));
	memset(jarHeard, 0, sizeof(jarHeard));
	memset(&jarClientScene, 0, sizeof(jarClientScene));
	jarClientScene.cameraNum = ENTITYNUM_NONE;
}

static int CG_JARSceneInt(int index, int max)
{
	char *end;
	const char *word = CG_Argv(index);
	long value = strtol(word, &end, 10);
	return end != word && !*end && value >= 0 && value <= max ? (int)value : 0;
}

static float CG_JARSceneFloat(int index, float max)
{
	char *end;
	const char *word = CG_Argv(index);
	double value = strtod(word, &end);
	return end != word && !*end && value >= 0.0 && value <= max ? (float)value : 0.0f;
}

static qboolean CG_JARSubtitleText(const char *key, char *text, int size)
{
	char map[MAX_QPATH], reference[2 * MAX_QPATH + 2];
	const char *slash = strrchr(cgs.mapname, '/');
	const char *fallbacks[] = {map, "MISC", "YAVIN1B", "YAVIN1", "T2_DPRED"};
	int i;
	COM_StripExtension(slash ? slash + 1 : cgs.mapname, map, sizeof(map));
	for (i = 0; i < (int)ARRAY_LEN(fallbacks); ++i) {
		Com_sprintf(reference, sizeof(reference), "%s_%s", fallbacks[i], key);
		if (trap->SE_GetStringTextString(reference, text, size) && text[0])
			return qtrue;
	}
	return qfalse;
}

static void CG_JARSubtitleLines(const char *text)
{
	int line = 0;
	while (*text && line < (int)ARRAY_LEN(jarClientScene.lines)) {
		char *dst = jarClientScene.lines[line];
		int len = 0, wrap = 0;
		while (*text == ' ' || *text == '\n' || *text == '\r')
			++text;
		if (!*text)
			break;
		while (text[len] && text[len] != '\n' && text[len] != '\r' &&
			len < (int)sizeof(jarClientScene.lines[0]) - 1) {
			dst[len] = text[len];
			if (dst[len] == ' ')
				wrap = len;
			dst[++len] = '\0';
			if (CG_Text_Width(dst, 0.76f, FONT_MEDIUM) > 552 && len > 1) {
				len = wrap > 0 ? wrap : len - 1;
				break;
			}
		}
		dst[len] = '\0';
		text += len;
		++line;
	}
	jarClientScene.lineCount = line;
}

qboolean CG_JARSceneCommand(const char *cmd)
{
	int argc = trap->Cmd_Argc();
	if (!strcmp(cmd, "jar_voice_stop")) {
		memset(jarHeard, 0, sizeof(jarHeard));
		trap->S_MuteSound(ENTITYNUM_NONE, JAR_ACTOR_VOICE);
		return qtrue;
	}
	if (!strcmp(cmd, "jar_voice")) {
		int actor, index, channel, end, length, elapsed;
		if (argc != 6)
			return qtrue;
		actor = CG_JARSceneInt(1, ENTITYNUM_WORLD) - 1;
		index = CG_JARSceneInt(2, MAX_SOUNDS - 1);
		channel = CG_JARSceneInt(3, 255);
		end = CG_JARSceneInt(4, 0x7fffffff);
		length = CG_JARSceneInt(5, JAR_ROQ_MAX_MS);
		if (actor < 0 || !index || !cgs.gameSounds[index] || !length || end <= cg.time ||
			(channel != CHAN_VOICE && channel != CHAN_VOICE_ATTEN && channel != CHAN_VOICE_GLOBAL))
			return qtrue;
		// A newly active client can receive the live command and its
		// join replay in the same snapshot. Start the channel only once.
		if (jarHeard[actor].end == end && jarHeard[actor].index == index)
			return qtrue;
		jarHeard[actor].end = end;
		jarHeard[actor].index = index;
		elapsed = length - (end - cg.time);
		if (elapsed < 0)
			elapsed = 0;
		trap->S_StartSound(NULL, actor, JAR_VOICE_CHANNEL(channel, elapsed), cgs.gameSounds[index]);
		return qtrue;
	}
	if (!strcmp(cmd, "jar_skipvote")) {
		int votes, players, state;
		if (argc != 5)
			return qtrue;
		votes = CG_JARSceneInt(1, MAX_CLIENTS);
		players = CG_JARSceneInt(2, MAX_CLIENTS);
		state = CG_JARSceneInt(4, 2);
		if (votes > players)
			return qtrue;
		// Keep even an immediate one-person result legible after the cut.
		if (!players && jarClientScene.voteState) {
			jarClientScene.voteState = 1;
			jarClientScene.promptUntil = cg.time + 900;
			return qtrue;
		}
		jarClientScene.votes = votes;
		jarClientScene.players = players;
		jarClientScene.voted = CG_JARSceneInt(3, 1);
		jarClientScene.voteState = state;
		jarClientScene.promptUntil = cg.time + (state ? 900 : 3200);
		return qtrue;
	}
	if (!strcmp(cmd, "jar_scene")) {
		int i, movie, start;
		const int previous = jarClientScene.flags;
		if (argc != 19)
			return qtrue;
		jarClientScene.received = qtrue;
		jarClientScene.flags = CG_JARSceneInt(1, JAR_SCENE_MASK);
		if ((previous & JAR_SCENE_VIEW) && !(jarClientScene.flags & JAR_SCENE_VIEW))
			jarClientScene.cameraStop = cg.time;
		jarClientScene.cameraNum = CG_JARSceneInt(2, ENTITYNUM_NONE);
		movie = CG_JARSceneInt(3, JAR_SCENE_MOVIES - 1);
		start = CG_JARSceneInt(4, 0x7fffffff);
		if (movie != jarClientScene.movie || start != jarClientScene.movieStart)
			CG_JARMovieStop();
		jarClientScene.movie = movie;
		jarClientScene.movieStart = start;
		jarClientScene.movieLength = CG_JARSceneInt(5, JAR_ROQ_MAX_MS);
		jarClientScene.fadeStart = CG_JARSceneInt(6, 0x7fffffff);
		jarClientScene.fadeDuration = CG_JARSceneInt(7, 3600000);
		for (i = 0; i < 4; ++i) {
			jarClientScene.fadeFrom[i] = CG_JARSceneFloat(8 + i, 1.0f);
			jarClientScene.fadeTo[i] = CG_JARSceneFloat(12 + i, 1.0f);
		}
		jarClientScene.shakeStart = CG_JARSceneInt(16, 0x7fffffff);
		jarClientScene.shakeDuration = CG_JARSceneInt(17, 3600000);
		jarClientScene.shake = CG_JARSceneFloat(18, 128.0f);
		return qtrue;
	}
	if (!strcmp(cmd, "jar_speech")) {
		char text[2048], key[MAX_QPATH];
		if (argc != 4)
			return qtrue;
		jarClientScene.speechStart = CG_JARSceneInt(1, 0x7fffffff);
		jarClientScene.speechDuration = CG_JARSceneInt(2, JAR_ROQ_MAX_MS);
		jarClientScene.lineCount = 0;
		Q_strncpyz(key, CG_Argv(3), sizeof(key));
		if (jarClientScene.speechDuration && CG_JARSubtitleText(key, text, sizeof(text)))
			CG_JARSubtitleLines(text);
		return qtrue;
	}
	if (!strcmp(cmd, "jar_cue")) {
		char text[1024], key[MAX_QPATH];
		if (argc == 2) {
			Q_strncpyz(key, CG_Argv(1), sizeof(key));
			if (trap->SE_GetStringTextString(key, text, sizeof(text)))
				CG_CenterPrint(text, SCREEN_HEIGHT / 3, BIGCHAR_WIDTH);
		}
		return qtrue;
	}
	return qfalse;
}

void CG_JARSceneInput(usercmd_t *cmd, const playerState_t *ps)
{
	const int flags = CG_JARBetweenMissions() ? JAR_SCENE_LOCK : jarClientScene.flags;
	JAR_MaskSceneInput(cmd, ps, flags, jarClientScene.movie);
}

static void CG_JARSceneFov(float fov)
{
	float width = (float)cg.refdef.width, height = (float)cg.refdef.height;
	double scale;
	if (width < 1.0f || height < 1.0f)
		return;
	fov = Com_Clamp(1.0f, 160.0f, fov);
	scale = tan(fov * M_PI / 360.0);
	if (cg_fovAspectAdjust.integer)
		scale *= 0.75 * width / height;
	cg.refdef.fov_x = (float)(atan(scale) * 360.0 / M_PI);
	cg.refdef.fov_y = (float)(atan(scale * height / width) * 360.0 / M_PI);
}

qboolean CG_JARSceneFilming(void)
{
	return (jarClientScene.flags & JAR_SCENE_VIEW) ? qtrue : qfalse;
}

// SP hides the live player while the camera is in control. The scene
// uses a scripted NPC for the lead, including close-ups near the lens.
qboolean CG_JARSceneHidePlayer(int type)
{
	return type == ET_PLAYER && CG_JARSceneFilming() ? qtrue : qfalse;
}

// Read all visual tags before submitting any models. A helper may
// follow its actor in the snapshot. Rebuild from this snapshot so a
// cleared flag or recycled slot cannot illuminate an unrelated actor.
static void CG_JARSceneFlags(void)
{
	if (!jarClientScene.received)
		return;
	memset(jarClientScene.visual, 0, sizeof(jarClientScene.visual));
	if (!cg.snap)
		return;
	for (int i = 0; i < cg.snap->numEntities; ++i) {
		const entityState_t *tag = &cg.snap->entities[i];
		const int n = tag->otherEntityNum;
		if (tag->eType == ET_INVISIBLE && tag->time2 == JAR_SCENE_VISUAL_TAG &&
			n >= 0 && n < ENTITYNUM_WORLD)
			jarClientScene.visual[n] = (unsigned short)tag->frame;
	}
}

float CG_JARSceneRadius(int n, float fallback)
{
	if (!jarClientScene.received || n < 0 || n >= ENTITYNUM_WORLD)
		return fallback;
	return JAR_SceneRadiusValue(jarClientScene.visual[n], fallback);
}

int CG_JARSceneModelFlags(int type, int n)
{
	if (n < 0 || n >= ENTITYNUM_WORLD) return 0;
	int flags = type == ET_NPC && CG_JARSceneFilming() ? RF_JAR_SCENE_ACTOR : 0;
	if (jarClientScene.received && (jarClientScene.visual[n] & JAR_SCENE_BRIGHT))
		flags |= RF_JAR_MORELIGHT;
	return flags;
}

qboolean CG_JARSceneView(void)
{
	const int n = jarClientScene.cameraNum;
	qboolean view = (jarClientScene.flags & JAR_SCENE_VIEW) ? qtrue : qfalse;
	int dt = cg.time - jarClientScene.shakeStart;
	CG_JARSceneFlags();
	jarClientScene.cameraFound = qfalse;
	if (view && cg.snap && n >= MAX_CLIENTS && n < ENTITYNUM_WORLD) {
		const centity_t *cent = &cg_entities[n];
		const entityState_t *a = &cent->currentState;
		if (cent->currentValid && a->eType == ET_INVISIBLE && a->time2 == JAR_SCENE_CAMERA_TAG) {
			const entityState_t *b = &cent->nextState;
			int i;
			float f = 0.0f;
			// Called before CG_AddPacketEntities computes the normal
			// frame interpolation. Do not reuse last frame's fraction.
			if (cent->interpolate && cg.nextSnap && b->time2 == JAR_SCENE_CAMERA_TAG &&
				a->frame == b->frame && cg.nextSnap->serverTime > cg.snap->serverTime) {
				f = Com_Clamp(0.0f, 1.0f, (float)(cg.time - cg.snap->serverTime) /
					(cg.nextSnap->serverTime - cg.snap->serverTime));
			} else {
				b = a;
			}
			for (i = 0; i < 3; ++i) {
				cg.refdef.vieworg[i] = a->origin2[i] + f * (b->origin2[i] - a->origin2[i]);
				cg.refdef.viewangles[i] = LerpAngle(a->angles2[i], b->angles2[i], f);
			}
			CG_JARSceneFov(a->speed + f * (b->speed - a->speed));
			cg.refdef.viewContents = CG_PointContents(cg.refdef.vieworg, -1);
			cg.renderingThirdPerson = qtrue;
			jarClientScene.cameraFound = qtrue;
			jarClientScene.cameraStart = a->time;
		}
	}
	if (dt >= 0 && dt < jarClientScene.shakeDuration) {
		float amount = jarClientScene.shake * (1.0f - (float)dt / jarClientScene.shakeDuration);
		cg.refdef.vieworg[0] += amount * sinf(dt * 0.073f);
		cg.refdef.vieworg[1] += amount * sinf(dt * 0.103f);
		cg.refdef.vieworg[2] += amount * sinf(dt * 0.097f);
		cg.refdef.viewangles[ROLL] += amount * 0.3f * sinf(dt * 0.043f);
	}
	if (jarClientScene.cameraFound || (dt >= 0 && dt < jarClientScene.shakeDuration))
		AnglesToAxis(cg.refdef.viewangles, cg.refdef.viewaxis);
	return view || jarClientScene.movie ? qtrue : qfalse;
}

// Project the localized title artwork on the same receding plane as
// solo playback. Use the server movie clock even after a mid-film join.
static void CG_JARTitle(int elapsed, int width, int height)
{
	if (elapsed < JAR_TITLE_DELAY_MS || elapsed >= JAR_TITLE_END_MS)
		return;
	if (!jarTitleShader) {
		char language[MAX_QPATH];
		trap->Cvar_VariableStringBuffer("se_language", language, sizeof(language));
		const char *const supported[] = {"french", "german", "spanish"};
		for (int i = 0; i < ARRAY_LEN(supported); ++i) {
			if (!Q_stricmp(language, supported[i])) {
				jarTitleShader = trap->R_RegisterShaderNoMip(va("menu/video/tc_%s", supported[i]));
				break;
			}
		}
		if (!jarTitleShader)
			jarTitleShader = trap->R_RegisterShaderNoMip("menu/video/tc_english");
		if (!jarTitleShader)
			return;
	}

	refdef_t view = {0};
	view.rdflags = RDF_NOWORLDMODEL;
	AxisClear(view.viewaxis);
	view.fov_x = view.fov_y = 130;
	view.width = cgs.glconfig.vidWidth * width / SCREEN_WIDTH;
	view.height = cgs.glconfig.vidHeight * height / SCREEN_HEIGHT;
	if (view.width <= 0 || view.height <= 0)
		return;
	view.x = (cgs.glconfig.vidWidth - view.width) / 2;
	view.y = (cgs.glconfig.vidHeight - view.height) / 2;
	// Solo draws into a double-height viewport starting 50 pixels
	// above the film. Apply the equivalent projection to the plane
	// instead so the entire viewport fits the rend2 framebuffer.
	const float slope = tanf(view.fov_y * M_PI / 360.0f) * (1.0f - 100.0f / view.height);
	const float fade = Com_Clamp(0.0f, 1.0f, (JAR_TITLE_END_MS - elapsed) / 2480.0f);
	const float offset = (elapsed - JAR_TITLE_DELAY_MS) * 0.000015f;
	polyVert_t vertices[4] = {0};
	for (int i = 0; i < 4; ++i) {
		polyVert_t *v = &vertices[i];
		const qboolean farEdge = i >= 2;
		const float light = farEdge ? 0.1f * fade : fade;
		const qboolean right = i == 0 || i == 3;
		VectorSet(v->xyz, farEdge ? 715 : 90, right ? -250 : 250, farEdge ? 2200 : 0);
		v->xyz[2] -= v->xyz[0] * slope;
		v->st[0] = right ? 1.0f : 0.0f;
		v->st[1] = farEdge ? offset - 1.0f : offset;
		v->modulate[0] = (byte)(255 * light);
		v->modulate[1] = (byte)(235 * light);
		v->modulate[2] = (byte)(127 * light);
		v->modulate[3] = (byte)(255 * fade);
	}
	trap->R_ClearScene();
	trap->R_AddPolysToScene(jarTitleShader, 4, vertices, 1);
	trap->R_RenderScene(&view);
}

static void CG_JARMovieDraw(void)
{
	int dt = cg.time - jarClientScene.movieStart, remaining = jarClientScene.movieLength - dt;
	vec4_t black = {0, 0, 0, 1};
	CG_FillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, black);
	if (dt < 0 || remaining <= 0) {
		CG_JARMovieStop();
		return;
	}
	// Center the 4:3 video and its overlay in the same viewport.
	const float aspect = cgs.glconfig.vidHeight > 0 ?
		(float)cgs.glconfig.vidWidth / cgs.glconfig.vidHeight : 4.0f/3.0f;
	const int width = (int)(SCREEN_WIDTH * Com_Clamp(0.0f, 1.0f, (4.0f/3.0f) / aspect));
	const int height = (int)(SCREEN_HEIGHT * Com_Clamp(0.0f, 1.0f, aspect / (4.0f/3.0f)));
	if (jarMovieHandle == -1) {
		int bits = CIN_JAR_SCENE | (dt << JAR_ROQ_OFFSET_SHIFT);
		if (jarClientScene.movie == JAR_TITLE_MOVIE)
			bits |= CIN_hold;
		jarMovieHandle = trap->CIN_PlayCinematic(jarSceneMovie[jarClientScene.movie],
			(SCREEN_WIDTH - width)/2, (SCREEN_HEIGHT - height)/2, width, height, bits);
		if (jarMovieHandle < 0)
			jarMovieHandle = -2;
	}
	if (jarMovieHandle >= 0) {
		if (trap->CIN_RunCinematic(jarMovieHandle) == FMV_EOF)
			jarMovieHandle = -2;
		else {
			trap->CIN_DrawCinematic(jarMovieHandle);
			if (jarClientScene.movie == JAR_TITLE_MOVIE)
				CG_JARTitle(dt, width, height);
		}
	}
	if (jarMovieHandle < 0 && remaining > 500) {
		const char *text = "Joining the next scene...";
		CG_Text_Paint((SCREEN_WIDTH - CG_Text_Width(text, 0.8f, FONT_MEDIUM)) * 0.5f,
			226.0f, 0.8f, colorWhite, text, 0, 0, 0, FONT_MEDIUM);
	}
	if ((jarClientScene.flags & JAR_SCENE_VIDEO_IN) && dt < 250)
		black[3] = 1.0f - dt / 250.0f;
	else if ((jarClientScene.flags & JAR_SCENE_VIDEO_OUT) && remaining < 250)
		black[3] = 1.0f - remaining / 250.0f;
	else
		return;
	CG_FillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, black);
}

static void CG_JARSubtitleDraw(qboolean view)
{
	int dt = cg.time - jarClientScene.speechStart;
	int i, first, pages, count = jarClientScene.lineCount;
	char value[16];
	const float scale = 0.76f;
	const vec4_t shade = {0.0f, 0.0f, 0.0f, 0.72f};
	if (!count || dt < 0 || dt >= jarClientScene.speechDuration)
		return;
	trap->Cvar_VariableStringBuffer("cg_jarSubtitles", value, sizeof(value));
	if (value[0] && (!atoi(value) || (atoi(value) == 2 && !view)))
		return;
	pages = (count + 1) / 2;
	first = 2 * (dt * pages / jarClientScene.speechDuration);
	for (i = first; i < first + 2 && i < count; ++i) {
		const char *text = jarClientScene.lines[i];
		int width = CG_Text_Width(text, scale, FONT_MEDIUM);
		float y = (view ? 440.0f : 359.0f) + 17.0f * (i - first);
		float x = (SCREEN_WIDTH - width) * 0.5f;
		if (!view)
			CG_FillRect(x - 6.0f, y - 1.0f, width + 12.0f, 17.0f, shade);
		CG_Text_Paint(x, y, scale, colorWhite, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_MEDIUM);
	}
}

// The engine accepts both action names. Its mouse and function-key
// codes occupy several disjoint ranges, including gaps used by letters.
static const char *CG_JARSceneUseKey(void)
{
	static const struct { int key; const char *name; } names[] = {
		{A_ENTER,"Enter"}, {A_SPACE,"Space"}, {A_TAB,"Tab"}, {A_BACKSPACE,"Backspace"},
		{A_SHIFT,"Shift"}, {A_SHIFT2,"Shift"}, {A_CTRL,"Ctrl"}, {A_CTRL2,"Ctrl"},
		{A_ALT,"Alt"}, {A_ALT2,"Alt"}, {A_CAPSLOCK,"Caps Lock"}, {A_KP_ENTER,"KP Enter"},
		{A_MWHEELUP,"Wheel up"}, {A_MWHEELDOWN,"Wheel down"},
		{A_INSERT,"Insert"}, {A_DELETE,"Delete"}, {A_HOME,"Home"}, {A_END,"End"},
		{A_PAGE_UP,"Page Up"}, {A_PAGE_DOWN,"Page Down"},
		{A_CURSOR_UP,"Up"}, {A_CURSOR_DOWN,"Down"}, {A_CURSOR_LEFT,"Left"}, {A_CURSOR_RIGHT,"Right"}
	};
	if (!trap->Key_GetKey)
		return NULL;
	int key = trap->Key_GetKey("+use");
	if (key <= 0)
		key = trap->Key_GetKey("+button5");
	if (key >= 33 && key <= 126 && key != '^')
		return va("%c", key >= 'a' && key <= 'z' ? key - 32 : key);
	if (key >= A_MOUSE1 && key <= A_MOUSE2)
		return va("Mouse %d", 1 + key - A_MOUSE1);
	if (key >= A_MOUSE3 && key <= A_MOUSE5)
		return va("Mouse %d", 3 + key - A_MOUSE3);
	if (key >= A_F1 && key <= A_F4)
		return va("F%d", 1 + key - A_F1);
	if (key >= A_F5 && key <= A_F8)
		return va("F%d", 5 + key - A_F5);
	if (key >= A_F9 && key <= A_F12)
		return va("F%d", 9 + key - A_F9);
	if (key >= A_KP_0 && key <= A_KP_9)
		return va("KP %d", key - A_KP_0);
	if (key >= A_JOY0 && key <= A_JOY31)
		return va("Joy %d", key - A_JOY0);
	for (int i = 0; i < ARRAY_LEN(names); ++i)
		if (key == names[i].key)
			return names[i].name;
	return NULL;
}

static void CG_JARSceneVote(void)
{
	const jarClientScene_t *s = &jarClientScene;
	const vec4_t shade = {0, 0, 0, 0.76f};
	const float scale = 0.72f;
	char prompt[96], action[36];
	int width;
	if (!s->players || (s->voteState != 2 && (s->voteState || !s->votes) && cg.time >= s->promptUntil))
		return;
	if (!s->voteState && !s->movie && !(s->flags & JAR_SCENE_VIEW))
		return;
	if (s->voteState) {
		Com_sprintf(prompt, sizeof(prompt), "Skipping    %d/%d voted", s->votes, s->players);
	} else {
		const char *key = s->voted ? NULL : CG_JARSceneUseKey();
		if (s->voted)
			Q_strncpyz(action, "Voted", sizeof(action));
		else if (key)
			Com_sprintf(action, sizeof(action), "[%s] Use to skip", key);
		else
			Q_strncpyz(action, "Press Use to skip", sizeof(action));
		Com_sprintf(prompt, sizeof(prompt), "%s    %d/%d voted    %d%s needed", action,
			s->votes, s->players, (s->players + 1) / 2 - s->votes, s->votes ? " more" : "");
	}
	width = CG_Text_Width(prompt, scale, FONT_MEDIUM);
	CG_FillRect(SCREEN_WIDTH - width - 24, 10, width + 14, 22, shade);
	CG_Text_Paint(SCREEN_WIDTH - width - 17, 13, scale, colorWhite, prompt,
		0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_MEDIUM);
}

// CGCam grows and fades both bars over a second. Use the camera's
// original start so late joiners see the same framing during a shot.
static void CG_JARLetterbox(qboolean view)
{
	const int start = view ? jarClientScene.cameraStart : jarClientScene.cameraStop;
	const float elapsed = start ? Com_Clamp(0, 1, (cg.time - start) / 1000.0f) : 1;
	const float opacity = view ? elapsed : 1.0f - elapsed;
	const vec4_t bars = {0, 0, 0, opacity};
	const float height = SCREEN_HEIGHT * 0.1f * opacity;
	if (height > 0) {
		CG_FillRect(0, 0, SCREEN_WIDTH, height, bars);
		CG_FillRect(0, SCREEN_HEIGHT - height, SCREEN_WIDTH, height, bars);
	}
}

qboolean CG_JARSceneDraw(void)
{
	qboolean view = (jarClientScene.flags & JAR_SCENE_VIEW) ? qtrue : qfalse;
	const vec4_t black = {0, 0, 0, 1};
	vec4_t fade;
	int i, dt = cg.time - jarClientScene.fadeStart;
	float t;
	if (jarClientScene.movie) {
		CG_JARMovieDraw();
		CG_JARSceneVote();
		return qtrue;
	}
	if (jarClientScene.voteState == 2) {
		CG_FillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, black);
		CG_JARSceneVote();
		return qtrue;
	}
	if (view && !jarClientScene.cameraFound)
		CG_FillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, black);
	else
		CG_JARLetterbox(view);
	t = jarClientScene.fadeDuration ?
		Com_Clamp(0.0f, 1.0f, (float)dt / jarClientScene.fadeDuration) : 1.0f;
	for (i = 0; i < 4; ++i)
		fade[i] = jarClientScene.fadeFrom[i] + t * (jarClientScene.fadeTo[i] - jarClientScene.fadeFrom[i]);
	if (fade[3] > 0.0f)
		CG_FillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, fade);
	if (fade[3] < 0.95f)
		CG_JARSubtitleDraw(view);
	CG_JARSceneVote();
	return view || fade[3] >= 0.95f || (jarClientScene.flags & JAR_SCENE_NOHUD) ? qtrue : qfalse;
}

static void CG_JARSceneProp(centity_t *actor, int id, int bolt)
{
	refEntity_t item = {0};
	mdxaBone_t hand;
	int i;
	if (id < 1 || id >= JAR_SCENE_PROPS || bolt < 0)
		return;
	if (!jarSceneModelTried[id]) {
		jarSceneModelTried[id] = qtrue;
		if (trap->G2API_InitGhoul2Model(&jarSceneModels[id], jarSceneProp[id], 0, 0, 0, 0, 0) < 0) {
			if (jarSceneModels[id])
				trap->G2API_CleanGhoul2Models(&jarSceneModels[id]);
			return;
		}
	}
	if (!jarSceneModels[id] || !trap->G2API_GetBoltMatrix(actor->ghoul2, 0, bolt, &hand,
		actor->turAngles, actor->lerpOrigin, cg.time, cgs.gameModels, actor->modelScale))
		return;
	item.ghoul2 = jarSceneModels[id];
	item.radius = id >= JAR_SCENE_SCEPTER ? 96.0f : 24.0f;
	item.reType = RT_MODEL;
	for (i = 0; i < 3; ++i) {
		item.origin[i] = hand.matrix[i][3];
		item.axis[0][i] = -hand.matrix[i][1];
		item.axis[1][i] = hand.matrix[i][0];
		item.axis[2][i] = hand.matrix[i][2];
	}
	VectorCopy(item.origin, item.oldorigin);
	trap->R_AddRefEntityToScene(&item);
}

static qhandle_t CG_JARSceneWinter(const clientInfo_t *info)
{
	static const char *const models[] = {
		"jedi_hf", "jedi_hm", "jedi_kdm", "jedi_rm", "jedi_tf", "jedi_zf"
	};
	char skin[MAX_QPATH], head[16] = "head_a1";
	int i;
	for (i = 0; i < (int)ARRAY_LEN(models); ++i) {
		if (!Q_stricmp(models[i], info->modelName)) {
			// Preserve the selected head when it is a multipart Jedi skin.
			if (!Q_stricmpn(info->skinName, "head_", 5) &&
				info->skinName[5] >= 'a' && info->skinName[5] <= 'z' &&
				info->skinName[6] >= '0' && info->skinName[6] <= '9' &&
				info->skinName[7] == '|')
				Q_strncpyz(head, info->skinName, 8);
			Com_sprintf(skin, sizeof(skin), "models/players/%s/|%s|torso_g1|lower_e1", models[i], head);
			return trap->R_RegisterSkin(skin);
		}
	}
	return 0;
}

// Render visual-only equipment against the final pose from CG_AddPacketEntities.
// Metadata carries identifiers only, never arbitrary filenames or bone names.
void CG_JARSceneVisuals(void)
{
	int i;
	if (!cg.snap)
		return;
	for (i = 0; i < cg.snap->numEntities; ++i) {
		const entityState_t *tag = &cg.snap->entities[i];
		int n = tag->otherEntityNum;
		centity_t *actor;
		const clientInfo_t *info;
		jarClientVisual_t *state;
		if (tag->eType == ET_NPC && (tag->eFlags2 & EF2_JAR_SCEPTER) &&
			tag->number >= MAX_CLIENTS && tag->number < ENTITYNUM_WORLD) {
			actor = &cg_entities[tag->number];
			if (actor->currentValid && actor->ghoul2 && actor->npcClient &&
				!(actor->currentState.eFlags & (EF_NODRAW | EF_DEAD)))
				CG_JARSceneProp(actor, JAR_SCENE_SCEPTER, actor->npcClient->bolt_lhand);
			continue;
		}
		if (!jarClientScene.received || tag->eType != ET_INVISIBLE ||
			tag->time2 != JAR_SCENE_VISUAL_TAG || n < 0 || n >= ENTITYNUM_WORLD)
			continue;
		actor = &cg_entities[n];
		if (!actor->currentValid || (actor->currentState.eFlags & EF_NODRAW) ||
			CG_JARSceneHidePlayer(actor->currentState.eType))
			continue;
		if (actor->currentState.eType == ET_NPC)
			info = actor->npcClient;
		else if (actor->currentState.eType == ET_PLAYER && n < MAX_CLIENTS)
			info = &cgs.clientinfo[n];
		else
			continue;
		if (!info || !actor->ghoul2)
			continue;
		state = &jarVisuals[n];
		if (state->owner != actor->ghoul2 || state->serial != tag->time || state->applied != tag->frame) {
			qhandle_t skin = 0;
			switch (tag->frame & JAR_SCENE_SKIN) {
			case JAR_SCENE_DEFAULT:
				skin = trap->R_RegisterSkin("models/players/tavion_new/model_default.skin");
				break;
			case JAR_SCENE_POSSESSED:
				skin = trap->R_RegisterSkin("models/players/tavion_new/model_possessed.skin");
				break;
			case JAR_SCENE_WINTER:
				skin = CG_JARSceneWinter(info);
				break;
			}
			if (skin)
				trap->G2API_SetSkin(actor->ghoul2, 0, skin, skin);
			if (tag->frame & JAR_SCENE_LEFT_ARM) {
				trap->G2API_SetSurfaceOnOff(actor->ghoul2, "l_arm", 0x100);
				trap->G2API_SetSurfaceOnOff(actor->ghoul2, "torso_cap_l_arm", 0);
			}
			state->owner = actor->ghoul2;
			state->serial = tag->time;
			state->applied = tag->frame;
		}
		CG_JARSceneProp(actor, tag->frame & JAR_SCENE_LHAND, info->bolt_lhand);
		CG_JARSceneProp(actor, (tag->frame & JAR_SCENE_RHAND) >> 3, info->bolt_rhand);
	}
}
