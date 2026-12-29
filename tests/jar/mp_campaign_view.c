// Synthetic multiplayer client scene snapshots and reliable command playback.
// This stubbed renderer never opens a game window or plays audio.
#include "cgame/cg_local.h"
#include <assert.h>
#include <stdarg.h>
#include "cgame/cg_jar_scenes.inc"
#include "cgame/cg_jar_campaign.inc"

cg_t cg;
cgs_t cgs;
centity_t cg_entities[MAX_GENTITIES];
static cgameImport_t imports;
cgameImport_t *trap = &imports;
vmCvar_t cg_fovAspectAdjust;
vec4_t colorWhite = {1,1,1,1};
static snapshot_t current, next;
static int argc, captions, rectangles, started, drawn, stopped, seek, cues;
static char words[48][MAX_QPATH], subs[4] = "1";
static vec4_t lastRect;
static float lastHeight;
static e_status film = FMV_PLAY;
static int rendered, cleaned, applied, light, modelToken;
static char lastCaption[128];
static int useKey, legacyUse;
static int Binding(const char *name)
{
	if (!strcmp(name, "+use")) return useKey;
	assert(!strcmp(name, "+button5"));
	return legacyUse;
}

static void Error(int code, const char *msg, ...) { abort(); }
static void Print(const char *msg, ...) {}
void (*Com_Error)(int, const char *, ...) = Error;
void (*Com_Printf)(const char *, ...) = Print;
int QDECL Com_sprintf(char *out, int size, const char *fmt, ...)
{
	int result;
	va_list ap;
	va_start(ap, fmt);
	result = vsnprintf(out, size, fmt, ap);
	va_end(ap);
	return result;
}

char *QDECL va(const char *format, ...)
{
	static char text[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	return text;
}

void COM_StripExtension(const char *in, char *out, int size)
{
	char *dot;
	Q_strncpyz(out, in, size);
	dot = strrchr(out, '.');
	if (dot)
		*dot = 0;
}

const char *CG_Argv(int arg)
{
	assert(arg >= 0 && arg < argc);
	return words[arg];
}
static int Count(void) { return argc; }
static qboolean Command(const char *text)
{
	char line[512], *part;
	Q_strncpyz(line, text, sizeof(line));
	argc = 0;
	for (part = strtok(line, " "); part; part = strtok(NULL, " ")) {
		assert(argc < ARRAY_LEN(words));
		Q_strncpyz(words[argc++], part, MAX_QPATH);
	}
	return CG_JARSceneCommand(words[0]);
}
static qboolean Translate(const char *ref, char *out, int size)
{
	if (!strcmp(ref, "synthetic_TEST001")) {
		Q_strncpyz(out, "One.\nTwo.\nThree.", size);
		return qtrue;
	}
	if (!strcmp(ref, "CUE")) {
		Q_strncpyz(out, "Proceed", size);
		return qtrue;
	}
	return qfalse;
}
static void Cvar(const char *name, char *out, int size)
{
	if (!strcmp(name, "se_language")) {
		Q_strncpyz(out, "French", size);
		return;
	}
	assert(!strcmp(name, "cg_jarSubtitles"));
	Q_strncpyz(out, subs, size);
}
int CG_PointContents(const vec3_t point, int pass)
{
	assert(pass == -1);
	return point[0] > 1.0f ? CONTENTS_WATER : 0;
}
void CG_FillRect(float x, float y, float w, float h, const float *color)
{
	assert(w > 0 && h > 0);
	lastHeight = h;
	VectorCopy4(color, lastRect);
	++rectangles;
}
int CG_Text_Width(const char *text, float scale, int font) { return (int)strlen(text) * 12; }
void CG_Text_Paint(float x, float y, float scale, vec4_t color, const char *text, float adjust, int limit, int style, int font)
{
	assert(x >= 0 && y >= 0 && *text);
	Q_strncpyz(lastCaption, text, sizeof(lastCaption));
	++captions;
}
void CG_CenterPrint(const char *text, int y, int width)
{
	assert(!strcmp(text, "Proceed"));
	++cues;
}
static qhandle_t Skin(const char *name)
{
	assert(!strcmp(name, "models/players/jedi_hf/|head_b1|torso_g1|lower_e1"));
	return 42;
}
static qboolean Apply(void *g, int index, qhandle_t a, qhandle_t b)
{
	assert(g && !index && a == 42 && b == 42);
	++applied;
	return qtrue;
}
static int Load(void **g, const char *name, int i, qhandle_t s, qhandle_t sh, int flags, int bias)
{
	assert(!strcmp(name, "models/items/datapad.glm") ||
		!strcmp(name, "models/weapons2/sith_scepter/sith_scepter_w.glm"));
	*g = &modelToken;
	return 0;
}
static void Clean(void **g)
{
	assert(*g == &modelToken);
	*g = NULL;
	++cleaned;
}
static void Light(const vec3_t org, float intensity, float r, float g, float b)
{
	assert(org[2] == 44.0f && intensity > 0.0f);
	++light;
}
static qboolean Bolt(void *g, int i, int index, mdxaBone_t *matrix,
	const vec3_t a, const vec3_t p, int t, qhandle_t *models, vec3_t scale)
{
	assert(g && !i && index == 7);
	memset(matrix, 0, sizeof(*matrix));
	matrix->matrix[0][3] = 81.0f;
	return qtrue;
}
static void Add(const refEntity_t *item)
{
	assert(item->ghoul2 == &modelToken && item->origin[0] == 81.0f);
	++rendered;
}
static void Visuals(void)
{
	entityState_t *tag = &current.entities[0];
	centity_t *actor = &cg_entities[2];
	clientInfo_t *info = &cgs.clientinfo[2];
	current.numEntities = 1;
	tag->eType = ET_INVISIBLE;
	tag->time2 = JAR_SCENE_VISUAL_TAG;
	tag->otherEntityNum = 2;
	tag->frame = 2 | JAR_SCENE_WINTER | JAR_SCENE_BRIGHT | JAR_SceneRadiusFlags(1000);
	actor->currentState.eType = ET_PLAYER;
	actor->ghoul2 = actor;
	info->bolt_lhand = 7;
	Q_strncpyz(info->modelName, "jedi_hf", MAX_QPATH);
	Q_strncpyz(info->skinName, "head_b1|torso_b1|lower_b1", MAX_QPATH);
	CG_JARSceneVisuals();
	assert(!rendered);
	actor->currentValid = qtrue;
	jarClientScene.flags |= JAR_SCENE_VIEW;
	assert(CG_JARSceneHidePlayer(ET_PLAYER) && !CG_JARSceneHidePlayer(ET_NPC));
	CG_JARSceneVisuals();
	assert(!rendered && !applied);
	jarClientScene.flags &= ~JAR_SCENE_VIEW;
	assert(!CG_JARSceneHidePlayer(ET_PLAYER));
	CG_JARSceneView();
	assert(CG_JARSceneModelFlags(ET_NPC, 2) & RF_JAR_MORELIGHT);
	assert(!(CG_JARSceneModelFlags(ET_NPC, 1) & RF_JAR_MORELIGHT));
	assert(!CG_JARSceneModelFlags(ET_NPC, ENTITYNUM_WORLD));
	assert(CG_JARSceneRadius(2, 64) == 1000);
	assert(CG_JARSceneRadius(1, 128) == 128 && CG_JARSceneRadius(-1, 40) == 40);
	const int sizes[] = {500, 1000, 1024, 1200, 1500, 1700, 2000, 3000, 4000, 10000};
	for (unsigned int i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
		const int encoded = JAR_SceneRadiusFlags((float)sizes[i]);
		assert((encoded & ~JAR_SCENE_RADIUS) == 0);
		assert(JAR_SceneRadiusValue(encoded, 64) == sizes[i]);
	}
	assert(JAR_SceneRadiusValue(JAR_SCENE_RADIUS, 64) == 64);
	assert(JAR_SceneRadiusValue(JAR_SceneRadiusFlags(-1), 64) == 64);
	CG_JARSceneVisuals();
	CG_JARSceneVisuals();
	assert(rendered == 2 && !light && applied == 1);
	actor->currentState.eFlags |= EF_NODRAW;
	CG_JARSceneVisuals();
	assert(rendered == 2 && !light && applied == 1);
	tag->frame &= ~JAR_SCENE_BRIGHT;
	CG_JARSceneView();
	assert(!(CG_JARSceneModelFlags(ET_NPC, 2) & RF_JAR_MORELIGHT) && CG_JARSceneRadius(2, 64) == 1000);
	current.numEntities = 0;
	CG_JARSceneView();
	assert(CG_JARSceneRadius(2, 64) == 64);
}

static void Duelist(void)
{
	entityState_t *npc = &current.entities[0];
	centity_t *actor = &cg_entities[MAX_CLIENTS + 5];
	clientInfo_t *info = &cgs.clientinfo[3];
	current.numEntities = 1;
	memset(npc, 0, sizeof(*npc));
	npc->number = MAX_CLIENTS + 5;
	npc->eType = ET_NPC;
	npc->eFlags2 = EF2_JAR_SCEPTER;
	actor->currentValid = qtrue;
	actor->ghoul2 = actor;
	actor->npcClient = info;
	info->bolt_lhand = 7;
	actor->currentState = *npc;
	CG_JARSceneVisuals();
	assert(rendered == 3 && jarSceneModels[JAR_SCENE_SCEPTER] == &modelToken);
	actor->currentState.eFlags = EF_DEAD;
	CG_JARSceneVisuals();
	actor->currentState.eFlags = EF_NODRAW;
	CG_JARSceneVisuals();
	actor->currentState.eFlags = 0;
	npc->eFlags2 = 0;
	CG_JARSceneVisuals();
	assert(rendered == 3);
	current.numEntities = 0;
	CG_JARSceneReset();
	assert(cleaned == 2);
}

static int Movie(const char *name, int x, int y, int w, int h, int flags)
{
	assert(!strcmp(name, "ja01") || !strcmp(name, "jk0101_sw"));
	assert(!!(flags & CIN_hold) == !strcmp(name, "jk0101_sw"));
	assert((flags & CIN_JAR_SCENE) && !(flags & (CIN_loop | CIN_system | CIN_shader)));
	assert(w == 480 && h == 480 && x == 80 && y == 0);
	seek = flags >> JAR_ROQ_OFFSET_SHIFT;
	++started;
	return 3;
}
static e_status Run(int id) { assert(id == 3); return film; }
static void Draw(int id) { assert(id == 3); ++drawn; }
static e_status Stop(int id) { assert(id == 3); ++stopped; return FMV_EOF; }

static int overlays, languages;
static float scroll;
static byte opacity;
static qhandle_t TitleArt(const char *name)
{
	++languages;
	if (!strcmp(name, "menu/video/tc_french")) return 0;
	assert(!strcmp(name, "menu/video/tc_english"));
	return 55;
}

static void Clear(void) {}

static void TitlePlane(qhandle_t shader, int count, const polyVert_t *p, int num)
{
	assert(shader == 55 && count == 4 && num == 1);
	assert(p[0].xyz[0] == 90 && p[2].xyz[0] == 715);
	assert(p[0].st[0] == 1 && p[1].st[0] == 0);
	assert(fabsf(p[0].st[1] - p[2].st[1] - 1.0f) < .001f);
	scroll = p[0].st[1];
	opacity = p[0].modulate[3];
}

static void TitleScene(const refdef_t *view)
{
	assert(view->rdflags == RDF_NOWORLDMODEL);
	assert(view->width == 1440 && view->x == 240 && view->height == 1080 && view->y == 0);
	++overlays;
}

static char publicRules[48], displayedRules[48], retryState[8];
static char targetRules[48], editRules[8], rulesResult[32];
static char movementMap[8];
const char *CG_ConfigString(int index)
{
	assert(index == CS_SERVERINFO);
	return publicRules;
}

char *Info_ValueForKey(const char *info, const char *key)
{
	assert(info == publicRules && !strcmp(key,"jar_remix"));
	return publicRules;
}

static char savedRows[10][80];
static int receivedRows;
static void SetCvar(const char *name, const char *value)
{
	assert(name && value);
	const char key[] = "ui_jarCampaignSlot";
	if (!strncmp(name,key,sizeof(key)-1) && name[sizeof(key)-1] >= '0' && name[sizeof(key)-1] <= '9') {
		Q_strncpyz(savedRows[name[sizeof(key)-1]-'0'],value,sizeof(savedRows[0]));
		++receivedRows;
	}
	if (!strcmp(name,"ui_jarRemixActive"))
		Q_strncpyz(displayedRules,value,sizeof(displayedRules));
	if (!strcmp(name,"ui_jarRemixTarget"))
		Q_strncpyz(targetRules,value,sizeof(targetRules));
	if (!strcmp(name,"ui_jarRemixEdit"))
		Q_strncpyz(editRules,value,sizeof(editRules));
	if (!strcmp(name,"ui_jarRemixMovementMap"))
		Q_strncpyz(movementMap,value,sizeof(movementMap));
	if (!strcmp(name,"ui_jarRemixResult"))
		Q_strncpyz(rulesResult,value,sizeof(rulesResult));
	if (!strcmp(name,"ui_jarCampaignRetry"))
		Q_strncpyz(retryState,value,sizeof(retryState));
}

static void MissionSlots(void)
{
	for (int i = 0; i < 10; ++i) {
		Q_strncpyz(words[1+i*3],va("%d",JAR_CP_T1_SOUR+1),MAX_QPATH);
		Q_strncpyz(words[2+i*3],"6",MAX_QPATH);
		Q_strncpyz(words[3+i*3],"4",MAX_QPATH);
		Q_strncpyz(words[31+i],"524287:2147483647:1",MAX_QPATH);
	}
	// A partial response cannot replace a previously reviewed slot list.
	argc = 40;
	assert(CG_JARMissionCommand("jar_campaign_slots") && !receivedRows);
	argc = 41;
	assert(CG_JARMissionCommand("jar_campaign_slots") && receivedRows == 10);
	for (int i = 0; i < 10; ++i)
		assert(!strcmp(savedRows[i],"t1_sour 6 4 524287:2147483647:1"));
	Q_strncpyz(words[31],"-",MAX_QPATH);
	Q_strncpyz(words[32],"32:7:1",MAX_QPATH);
	Q_strncpyz(words[33],"1:2147483648:1",MAX_QPATH);
	Q_strncpyz(words[34],"1:0:0",MAX_QPATH);
	Q_strncpyz(words[35],"31:1:0;bad",MAX_QPATH);
	Q_strncpyz(words[36],"0:0:0",MAX_QPATH);
	Q_strncpyz(words[37],"0:0:0/418049:73:0",MAX_QPATH);
	Q_strncpyz(words[38],"31:17:1/0:0:0",MAX_QPATH);
	Q_strncpyz(words[39],"524287:2147483647:1/524287:2147483646:0",MAX_QPATH);
	Q_strncpyz(words[40],"1:0:0/32:7:1",MAX_QPATH);
	assert(CG_JARMissionCommand("jar_campaign_slots") && receivedRows == 20);
	assert(!strcmp(savedRows[0],"t1_sour 6 4"));
	assert(!strcmp(savedRows[1],"unavailable") && !strcmp(savedRows[2],"unavailable"));
	assert(!strcmp(savedRows[3],"t1_sour 6 4 1:0:0"));
	assert(!strcmp(savedRows[4],"unavailable") && !strcmp(savedRows[5],"unavailable"));
	assert(!strcmp(savedRows[6],"t1_sour 6 4 0:0:0/418049:73:0"));
	assert(!strcmp(savedRows[7],"t1_sour 6 4 31:17:1/0:0:0"));
	assert(!strcmp(savedRows[8],"t1_sour 6 4 524287:2147483647:1/524287:2147483646:0"));
	assert(!strcmp(savedRows[9],"unavailable"));
	argc = 31;
	assert(CG_JARMissionCommand("jar_campaign_slots") && receivedRows == 30);
	for (int i = 0; i < 10; ++i) assert(!strcmp(savedRows[i],"t1_sour 6 4"));
}

static void CheckMissionInput(qboolean held)
{
	usercmd_t cmd = {0};
	playerState_t ps = {0};
	ps.weapon = WP_SABER;
	cmd.weapon = WP_BLASTER;
	cmd.buttons = BUTTON_TALK | BUTTON_ATTACK | BUTTON_USE;
	cmd.serverTime = 2345;
	cmd.rightmove = 45;
	cmd.generic_cmd = 5;
	CG_JARSceneInput(&cmd, &ps);
	assert(cmd.serverTime == 2345);
	if (held) {
		assert(cmd.buttons == BUTTON_TALK && !cmd.rightmove && !cmd.generic_cmd && cmd.weapon == WP_SABER);
	} else {
		assert(cmd.buttons & BUTTON_ATTACK);
		assert(cmd.rightmove == 45 && cmd.generic_cmd == 5 && cmd.weapon == WP_BLASTER);
	}
}

static void MissionHUD(void)
{
	jarCampaignMenu_t row = {0};
	imports.Cvar_Set = SetCvar;
	cgs.gametype = GT_FFA;
	CG_JARMissionReset();
	assert(!CG_JARMissionActive());
	assert(missionViewChanged && missionViewMap == JAR_CP_INVALID);
	argc = 5;
	Q_strncpyz(words[1], "bad", MAX_QPATH);
	Q_strncpyz(words[2], "0", MAX_QPATH);
	Q_strncpyz(words[3], "0", MAX_QPATH);
	Q_strncpyz(words[4], "23", MAX_QPATH);
	assert(CG_JARMissionCommand("jar_mission") && !CG_JARMissionActive());
	assert(JAR_CP_New(&row.progress));
	row.serial = 1;
	row.pending = -1;
	for (int host = 0; host <= 1; ++host) {
		row.host = host;
		assert(JAR_CM_Format(words[1], MAX_QPATH, &row));
		Q_strncpyz(publicRules,"31:0:1;bad",sizeof(publicRules));
		assert(CG_JARMissionCommand("jar_mission") && !*displayedRules);
		Q_strncpyz(publicRules,"31:2147483647:1",sizeof(publicRules));
		assert(CG_JARMissionCommand("jar_mission") && CG_JARMissionActive());
		assert(!strcmp(displayedRules,publicRules));
		Q_strncpyz(words[1],"2",MAX_QPATH);
		Q_strncpyz(words[2],host ? "1" : "0",MAX_QPATH);
		Q_strncpyz(words[3],publicRules,MAX_QPATH);
		Q_strncpyz(words[4],"8192:16777217:0",MAX_QPATH);
		assert(CG_JARMissionCommand("jar_rules") && !missionHasTarget && !*editRules);
		Q_strncpyz(words[1],"1",MAX_QPATH);
		assert(CG_JARMissionCommand("jar_rules") && missionHasTarget);
		assert(!strcmp(editRules,words[2]) && !strcmp(targetRules,words[4]));
		assert(missionTarget.seed == 16777217 && missionTarget.flags == JAR_CR_BRIGHTNESS);
		assert(!*movementMap);
		argc = 6;
		Q_strncpyz(words[5],"1",MAX_QPATH);
		assert(CG_JARMissionCommand("jar_rules") && !strcmp(movementMap,"1"));
		Q_strncpyz(words[5],"2",MAX_QPATH);
		assert(CG_JARMissionCommand("jar_rules") && !strcmp(movementMap,"1"));
		argc = 5;
		Q_strncpyz(words[4],"0:7:0",MAX_QPATH);
		assert(CG_JARMissionCommand("jar_rules") && missionTarget.seed == 16777217);
		Q_strncpyz(words[4],"0:0:0",MAX_QPATH);
		assert(CG_JARMissionCommand("jar_rules") && !missionTarget.flags);
		assert(!strcmp(targetRules,"0:0:0") && !strcmp(displayedRules,publicRules));
		argc = 3;
		assert(CG_JARMissionCommand("jar_rules_result") && !strcmp(rulesResult,host ? "1 1" : "1 0"));
		argc = 5;
		Q_strncpyz(words[2],"0",MAX_QPATH);
		Q_strncpyz(words[3],"0",MAX_QPATH);
		Q_strncpyz(words[4],"23",MAX_QPATH);
		cgs.gametype = GT_DUEL;
		assert(!CG_JARMissionActive());
		assert(missionViewChanged && missionViewMap == row.progress.current);
		cgs.gametype = GT_FFA;
		CG_JARMissionReset();
		assert(!CG_JARMissionActive() && !*displayedRules);
		assert(!missionHasTarget && !*targetRules && !*editRules && !*rulesResult);
	}
	assert(missionViewMap == JAR_CP_INVALID);
	CheckMissionInput(qfalse);
	// Walk into the first choice, then return to live play with the same
	// server. Exercise a direct transition and equipment-only offer too.
	row.pending = JAR_CP_YAVIN1B;
	assert(JAR_CM_Format(words[1], MAX_QPATH, &row));
	assert(CG_JARMissionCommand("jar_mission"));
	CheckMissionInput(qtrue);
	cgs.gametype = GT_DUEL;
	CheckMissionInput(qfalse);
	cgs.gametype = GT_FFA;
	CG_JARMissionReset();
	CheckMissionInput(qfalse);
	row.pending = -1;
	assert(JAR_CM_Format(words[1], MAX_QPATH, &row));
	Q_strncpyz(words[2], "2", MAX_QPATH);
	assert(CG_JARMissionCommand("jar_mission"));
	CheckMissionInput(qtrue);
	Q_strncpyz(words[2], "0", MAX_QPATH);
	assert(CG_JARMissionCommand("jar_mission"));
	CheckMissionInput(qfalse);
	// An automatic exit can precede travel by one or more snapshots.
	// The ordinary form of the same row must lift the prediction mask.
	argc = 6;
	Q_strncpyz(words[5], "1", MAX_QPATH);
	assert(CG_JARMissionCommand("jar_mission"));
	CheckMissionInput(qtrue);
	assert(!missionOpen && !*retryState);
	// A retry status shares the optional word with travel, never the input mask.
	Q_strncpyz(words[5], "2", MAX_QPATH);
	assert(CG_JARMissionCommand("jar_mission") && !strcmp(retryState,"2"));
	CheckMissionInput(qfalse);
	CG_JARMissionReset();
	assert(!*retryState);
	Q_strncpyz(words[5], "3", MAX_QPATH);
	assert(CG_JARMissionCommand("jar_mission") && !strcmp(retryState,"3"));
	CheckMissionInput(qfalse);
	argc = 5;
	assert(CG_JARMissionCommand("jar_mission") && !*retryState);
	CheckMissionInput(qfalse);
	for (int i=0; i<JAR_CP_COUNT && !row.progress.selecting; ++i) assert(JAR_CP_Complete(&row.progress));
	assert(row.progress.selecting);
	row.host = 0;
	assert(JAR_CM_Format(words[1], MAX_QPATH, &row));
	assert(CG_JARMissionCommand("jar_mission"));
	CheckMissionInput(qtrue);
	assert(JAR_CP_Choose(&row.progress, JAR_CP_T1_FATAL));
	assert(JAR_CM_Format(words[1], MAX_QPATH, &row));
	assert(CG_JARMissionCommand("jar_mission"));
	CheckMissionInput(qfalse);
	CG_JARMissionReset();
}

static int voiceCount, stopCount;
static void Voice(const vec3_t origin, int actor, int channel, sfxHandle_t sound)
{
	assert(!origin && actor == MAX_CLIENTS + 2 && sound == 19);
	assert((channel & JAR_ACTOR_VOICE) && (channel & 255) == CHAN_VOICE_GLOBAL);
	assert(JAR_VOICE_OFFSET(channel) == 75);
	++voiceCount;
}
static void StopVoice(int actor, int channel)
{
	assert(actor == ENTITYNUM_NONE && channel == JAR_ACTOR_VOICE);
	++stopCount;
}
static void Voices(void)
{
	imports.S_StartSound = Voice;
	imports.S_MuteSound = StopVoice;
	cgs.gameSounds[5] = 19;
	assert(Command(va("jar_voice %d 5 %d 375 300", MAX_CLIENTS + 3, CHAN_VOICE_GLOBAL)));
	assert(Command(va("jar_voice %d 5 %d 375 300", MAX_CLIENTS + 3, CHAN_VOICE_GLOBAL)));
	assert(Command("jar_voice 0 5 3 375 300"));
	assert(Command("jar_voice 2 5 3 150 100"));
	assert(Command("jar_voice 2 5 240 375 300"));
	assert(Command("jar_voice 2 5 3 375 999999"));
	assert(Command("jar_voice 2 999999 3 375 300"));
	assert(Command("jar_voice_stop") && voiceCount == 1 && stopCount == 1);
	assert(Command(va("jar_voice %d 5 %d 375 300", MAX_CLIENTS + 3, CHAN_VOICE_GLOBAL)));
	assert(voiceCount == 2);
}

int main(void)
{
	usercmd_t cmd = {0};
	centity_t *camera = &cg_entities[89];
	entityState_t *a = &camera->currentState;
	imports.G2API_InitGhoul2Model = Load;
	imports.G2API_CleanGhoul2Models = Clean;
	imports.G2API_SetSkin = Apply;
	imports.G2API_GetBoltMatrix = Bolt;
	imports.R_RegisterSkin = Skin;
	imports.R_AddRefEntityToScene = Add;
	imports.R_AddLightToScene = Light;
	imports.Cmd_Argc = Count;
	MissionHUD();
	MissionSlots();
	imports.Cvar_VariableStringBuffer = Cvar;
	imports.SE_GetStringTextString = Translate;
	imports.R_RegisterShaderNoMip = TitleArt;
	imports.R_ClearScene = Clear;
	imports.R_AddPolysToScene = TitlePlane;
	imports.R_RenderScene = TitleScene;
	imports.CIN_PlayCinematic = Movie;
	imports.CIN_RunCinematic = Run;
	imports.CIN_DrawCinematic = Draw;
	imports.CIN_StopCinematic = Stop;
	cg.snap = &current;
	cg.nextSnap = &next;
	cg.time = 150;
	Voices();
	current.serverTime = 100;
	next.serverTime = 200;
	cgs.glconfig.vidWidth = cg.refdef.width = 1920;
	cgs.glconfig.vidHeight = cg.refdef.height = 1080;
	Q_strncpyz(cgs.mapname, "maps/synthetic.bsp", sizeof(cgs.mapname));
	CG_JARSceneReset();
	assert(!CG_JARSceneView() && !CG_JARSceneDraw() && !rectangles);
	assert(!Command("chat hello"));
	assert(Command("jar_scene 1 89") && !CG_JARSceneView());
	assert(Command("jar_scene 1 89 0 0 0 100 100 0 0 0 0 1 1 1 1 0 0 0"));
	assert(CG_JARSceneView() && CG_JARSceneDraw() && rectangles == 2);
	assert(fabsf(lastRect[3] - .5f) < .001f);

	// Interpolate inside a shot, but never across cuts or missing snapshots.
	camera->currentValid = camera->interpolate = qtrue;
	a->eType = ET_INVISIBLE;
	a->time2 = JAR_SCENE_CAMERA_TAG;
	a->speed = 70.0f;
	a->time = 50;
	a->angles2[YAW] = 350;
	camera->nextState = *a;
	camera->nextState.origin2[0] = 10;
	camera->nextState.angles2[YAW] = 10;
	camera->nextState.speed = 90;
	assert(CG_JARSceneView() && jarClientScene.cameraFound && CG_JARSceneFilming());
	const int actorFlags = CG_JARSceneModelFlags(ET_NPC, 2);
	assert(actorFlags & RF_JAR_SCENE_ACTOR);
	assert(!(CG_JARSceneModelFlags(ET_PLAYER, 2) & RF_JAR_SCENE_ACTOR));
	assert(JAR_ModelAnimSmoothing(actorFlags | RF_JAR_MORELIGHT, 0.3f) == 0.25f);
	assert(JAR_ModelAnimSmoothing(actorFlags, 0.0f) == 0.0f);
	assert(JAR_ModelAnimSmoothing(actorFlags, 0.48f) == 0.48f);
	// The first snapshot can arrive well into a shot on a joining client.
	CG_JARLetterbox(qtrue);
	assert(fabsf(lastHeight - SCREEN_HEIGHT * .01f) < .001f && fabsf(lastRect[3] - .10f) < .001f);
	cg.time = 1550;
	CG_JARLetterbox(qtrue);
	assert(fabsf(lastHeight - SCREEN_HEIGHT * .10f) < .001f && lastRect[3] == 1);
	cg.time = 150;
	assert(cg.refdef.vieworg[0] == 5.0f && cg.refdef.viewContents == CONTENTS_WATER);
	assert(fabsf(cg.refdef.fov_x - 80.0f) < .001f);
	assert(fabsf(AngleNormalize180(cg.refdef.viewangles[YAW])) < .01f);
	++camera->nextState.frame;
	assert(CG_JARSceneView() && cg.refdef.vieworg[0] == 0);
	assert(cg.refdef.viewContents == 0);
	cmd.serverTime = 987;
	cmd.forwardmove = 1;
	cmd.buttons = BUTTON_TALK | BUTTON_ATTACK;
	CG_JARSceneInput(&cmd, &current.ps);
	assert(!cmd.forwardmove && cmd.buttons == BUTTON_TALK && cmd.serverTime == 987);
	assert(Command("jar_speech 100 200 TEST001"));
	assert(CG_JARSceneDraw() && captions == 2);
	cg.time = 220;
	assert(CG_JARSceneDraw() && captions == 2); // Opaque fade.
	assert(Command("jar_scene 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0"));
	assert(!CG_JARSceneDraw() && captions == 3);
	assert(!CG_JARSceneFilming() && jarClientScene.cameraStop == cg.time);
	assert(JAR_ModelAnimSmoothing(CG_JARSceneModelFlags(ET_NPC, 2), 0.3f) == 0.3f);
	cg.time += 500;
	CG_JARLetterbox(qfalse);
	assert(fabsf(lastHeight - SCREEN_HEIGHT * .05f) < .001f && lastRect[3] == .5f);
	cg.time += 500;
	const int before = rectangles;
	CG_JARLetterbox(qfalse);
	assert(rectangles == before);
	cg.time -= 1000;
	subs[0] = '2';
	assert(!CG_JARSceneDraw() && captions == 3);
	assert(Command("jar_cue CUE") && cues == 1);

	Visuals();
	// An already-running film must seek exactly once even after retransmission.
	cg.time = 5123;
	assert(Command("jar_scene 0 0 2 123 8000 0 0 0 0 0 0 0 0 0 0 0 0 0"));
	assert(CG_JARSceneView() && CG_JARSceneDraw());
	assert(started == 1 && drawn == 1 && seek == 5000);
	assert(Command("jar_scene 0 0 2 123 8000 0 0 0 0 0 0 0 0 0 0 0 0 0"));
	assert(CG_JARSceneDraw() && started == 1 && drawn == 2 && !stopped);
	assert(!CG_JARSceneUseKey());
	trap->Key_GetKey = Binding;
	useKey = A_MOUSE4;
	assert(Command("jar_skipvote 0 3 0 0") && CG_JARSceneDraw() && captions == 4);
	assert(strstr(lastCaption, "[Mouse 4] Use to skip") && strstr(lastCaption, "0/3 voted") && strstr(lastCaption, "2 needed"));
	useKey = A_ENTER;
	assert(!strcmp(CG_JARSceneUseKey(), "Enter"));
	useKey = A_F10;
	assert(!strcmp(CG_JARSceneUseKey(), "F10"));
	useKey = 'e';
	assert(!strcmp(CG_JARSceneUseKey(), "E"));
	useKey = -1;
	legacyUse = A_CTRL;
	assert(!strcmp(CG_JARSceneUseKey(), "Ctrl"));
	legacyUse = -1;
	assert(!CG_JARSceneUseKey());
	cg.time += 3300;
	assert(CG_JARSceneDraw() && captions == 4);
	assert(Command("jar_skipvote 1 3 1 0") && CG_JARSceneDraw() && captions == 5);
	assert(strstr(lastCaption, "Voted") && strstr(lastCaption, "1/3 voted") && strstr(lastCaption, "1 more needed"));
	assert(Command("jar_skipvote 2 3 1 1") && CG_JARSceneDraw() && captions == 6);
	assert(Command("jar_skipvote 0 0 0 0") && jarClientScene.voteState == 1);
	CG_JARSceneReset();
	assert(cleaned == 1 && stopped == 1 && !CG_JARSceneView() && !CG_JARSceneDraw());
	Duelist();
	assert(Command("jar_scene 0 0 999 123 8000 0 0 0 0 0 0 0 0 0 0 0 0 0"));
	assert(!CG_JARSceneView() && !CG_JARSceneDraw() && started == 1);
	cg.time = 9000;
	assert(Command("jar_scene 0 0 1 100 81000 0 0 0 0 0 0 0 0 0 0 0 0 0"));
	assert(CG_JARSceneDraw() && !overlays && !languages);
	film = FMV_IDLE;
	cg.time = 50100;
	assert(CG_JARSceneDraw() && overlays == 1 && languages == 2 && opacity == 255);
	assert(fabsf(scroll - 0.615f) < .001f);
	cg.time = 80100;
	assert(CG_JARSceneDraw() && overlays == 2 && languages == 2 && opacity > 0 && opacity < 128);
	cg.time = 81100;
	assert(CG_JARSceneDraw() && overlays == 2 && stopped == 2);
	CG_JARSceneReset();
	assert(stopped == 2 && !jarTitleShader);
	return 0;
}
