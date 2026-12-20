// SPDX-License-Identifier: GPL-2.0-only
// Link the production loading screen against in-memory renderer callbacks.
#include "cgame/cg_local.h"
#include "game/jar_campaign_progression.h"
#include <stdio.h>
#include <stdarg.h>

cg_t cg;
gitem_t bg_itemlist[1];
cgs_t cgs;
vec4_t colorWhite = {1,1,1,1};
char *forceMasteryLevels[NUM_FORCE_MASTERY_LEVELS];
static cgameImport_t imports;
cgameImport_t *trap = &imports;
static char map[MAX_QPATH], mode[8], picture[MAX_QPATH], result[2048];
static qboolean custom, localized, noArt;
static int bars;

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL at %i on %s with %s and %s\n", __LINE__, map, picture, result); return 1; } } while (0)

const char *CG_ConfigString(int index) {
    return index == CS_SERVERINFO ? "test" : "";
}
char *Info_ValueForKey(const char *string, const char *key) {
    if (!strcmp(string, "test")) {
        if (!strcmp(key, "jar_campaign")) return mode;
        if (!strcmp(key, "mapname")) return map;
        if (!strcmp(key, "sv_hostname")) return "Local host";
    }
    return "";
}
char *QDECL va(const char *format, ...) {
    static char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return text;
}
const char *CG_GetStringEdString(char *section, char *label) {
    (void)section;
    return label ? label : "";
}
const char *BG_GetGametypeString(int type) {
    return type == GT_FFA ? "Free For All" : "Other";
}
void CG_DrawProportionalString(int x, int y, const char *str, int style, vec4_t color) {
    (void)x; (void)y; (void)style; (void)color;
    snprintf(result + strlen(result), sizeof(result)-strlen(result), "[%s]", str);
}
void CG_DrawPic(float x, float y, float width, float height, qhandle_t handle) {
    (void)x; (void)y; (void)height; (void)handle;
    if (width < SCREEN_WIDTH) ++bars;
}
static void SetColor(const float *rgba) { (void)rgba; }
static void GetValue(const char *name, char *out, int size) {
    (void)name; (void)size;
    *out = 0;
}
static qhandle_t Shader(const char *name) {
    if ((!custom && !strcmp(name,"levelshots/yavin1")) || (noArt && !strncmp(name,"levelshots/",11))) return 0;
    Q_strncpyz(picture,name,sizeof(picture));
    return 1;
}
static qboolean Translate(const char *key, char *out, int size) {
    if (localized && !strcmp(key,"MENUS_T1_RAIL_TITLE")) {
        Q_strncpyz(out,"Localized title",size);
        return qtrue;
    }
    *out = 0;
    return qfalse;
}
static void Render(const char *level, const char *campaign, int gt) {
    Q_strncpyz(map,level,sizeof(map));
    Q_strncpyz(mode,campaign,sizeof(mode));
    result[0] = picture[0] = 0;
    bars = 0;
    cgs.gametype = gt;
    CG_DrawInformation();
}
int main(void) {
    imports.R_SetColor = SetColor;
    imports.R_RegisterShaderNoMip = Shader;
    imports.Cvar_VariableStringBuffer = GetValue;
    imports.SE_GetStringTextString = Translate;
    Render("yavin1","1",GT_FFA);
    printf("Opening %s %s\n",picture,result);
    CHECK(!strcmp(picture,"levelshots/yavin1b"));
    for (int i=0; i<JAR_CP_COUNT; ++i) {
        const jarCampaignMap_t *chapter = JAR_CP_Map(i);
        Render(chapter->name,"1",GT_FFA);
        CHECK(!strcmp(picture,chapter->levelshot));
        CHECK(strstr(result,chapter->title) && !strstr(result,"RULES_FFA_1"));
        CHECK(!strstr(result,"MAXFORCERANK") && !strstr(result,"Free For All"));
        CHECK(bars==4 && strstr(result,"Local host") && strstr(result,"AWAITING_SNAPSHOT"));
    }
    localized=qtrue;
    Render("t1_rail","1",GT_FFA);
    CHECK(strstr(result,"Localized title"));
    custom=qtrue;
    Render("yavin1","1",GT_FFA);
    CHECK(!strcmp(picture,"levelshots/yavin1"));
    noArt=qtrue;
    Render("yavin1","1",GT_FFA);
    CHECK(!strcmp(picture,"menu/art/unknownmap_mp"));
    custom=noArt=qfalse;
    Render("yavin1","0",GT_FFA);
    CHECK(!strcmp(picture,"menu/art/unknownmap_mp") && strstr(result,"RULES_FFA_1"));
    Render("yavin1","1",GT_TEAM);
    CHECK(strstr(result,"RULES_TEAM_1"));
    Render("mp/ffa3","1",GT_FFA);
    CHECK(strstr(result,"Free For All") && strstr(result,"RULES_FFA_1"));
    puts("PASS all 34 chapters, localization, custom art, fallback and unmodified match paths");
    return 0;
}
