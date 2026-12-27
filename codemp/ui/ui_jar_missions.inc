// SPDX-License-Identifier: GPL-2.0-only
// Native multiplayer campaign briefings. Art, text and voice paths are all
// resolved locally from the fixed campaign manifest, never from a server row.
#include "game/jar_campaign_menu.h"

enum { MISSION_BRIEF, MISSION_REPORT, MISSION_STORY, MISSION_VOICE, MISSION_END };
enum { MISSION_LINES = 9, MISSION_MAX_LINES = 86, MISSION_WIDTH = 318 };

static struct {
    jarCampaignMenu_t row;
    char wire[JAR_CM_ROW_BYTES], subtitle[160], title[100], planet[96], section[64];
    char rows[6][144], lines[MISSION_MAX_LINES][192], pageLabel[32], status[104];
    char voice[MAX_QPATH], details[96], mapTitle[128], revision[16];
    int selected, tab, page, count, linesPerPage;
    unsigned sentTime;
    qboolean valid, opened, dirty, speaking, sent;
} mission;

static int MissionWidth(const char *text, float scale) {
    if (trap->R_Font_StrLenPixels) return trap->R_Font_StrLenPixels(text, UI_JAR_Font(), scale);
    return (int)(strlen(text) * 11 * scale);
}

static void MissionText(menuDef_t *m, const char *name, const char *text, float scale) {
    itemDef_t *item = Menu_FindItemByName(m, name);
    if (!item) return;
    const int width = (int)item->window.rectClient.w - (item->action ? 20 : 0);
    while (scale > .49f && MissionWidth(text, scale) > width) scale -= .03f;
    item->text = text;
    item->textscale = scale;
    memset(&item->textRect, 0, sizeof(item->textRect));
}

static void MissionString(const char *key, char *dest, int size, const char *fallback) {
    if (key && *key && trap->SE_GetStringTextString &&
        trap->SE_GetStringTextString(key, dest, size) && *dest) return;
    Q_strncpyz(dest, fallback, size);
}

// Native auto-wrap paints beyond its rectangle for long briefings. Wrap by
// measured glyphs once per selection and page the result in a fixed region.
static void MissionWrap(const char *text) {
    int height = trap->R_Font_HeightPixels ? trap->R_Font_HeightPixels(UI_JAR_Font(), .66f) : 14;
    if (height < 14) height = 14;
    mission.linesPerPage = 152 / (height + 2);
    if (mission.linesPerPage > MISSION_LINES) mission.linesPerPage = MISSION_LINES;
    if (mission.linesPerPage < 1) mission.linesPerPage = 1;
    mission.count = 0;
    while (*text && mission.count < MISSION_MAX_LINES) {
        while (*text == ' ' || *text == '\r' || *text == '\n' || *text == '\t') ++text;
        if (!*text) break;
        char *line = mission.lines[mission.count];
        int n = 0, gap = -1;
        while (text[n] && text[n] != '\n' && text[n] != '\r') {
            int step = 1;
            if (trap->R_AnyLanguage_ReadCharFromString)
                trap->R_AnyLanguage_ReadCharFromString(text+n, &step, NULL);
            if (step < 1 || step > 4 || (step > 1 && (int)strlen(text+n) < step)) step = 1;
            if (text[n] == ' ' || text[n] == '\t') gap = n;
            if (n + step >= (int)sizeof(mission.lines[0])) break;
            memcpy(line+n, text+n, step);
            line[n+step] = 0;
            if (n && MissionWidth(line, .66f) > MISSION_WIDTH) {
                if (gap > 0) n = gap;
                break;
            }
            n += step;
        }
        if (!n) break;
        line[n] = 0;
        text += n;
        ++mission.count;
    }
    if (mission.page < 0 || mission.page * mission.linesPerPage >= mission.count) mission.page = 0;
}

static void MissionPic(menuDef_t *m, const char *name, const char *shader) {
    itemDef_t *i = Menu_FindItemByName(m, name);
    if (!i) return;
    i->window.style = WINDOW_STYLE_SHADER;
    i->window.background = shader && *shader ? trap->R_RegisterShaderNoMip(shader) : 0;
    VisibleControl(m, name, i->window.background != 0);
}

static void MissionStopVoice(void) {
    if (mission.speaking && trap->S_RegisterSound && trap->S_StartLocalSound) {
        sfxHandle_t silence = trap->S_RegisterSound("sound/null.wav");
        if (silence > 0) trap->S_StartLocalSound(silence, CHAN_MENU1);
    }
    mission.speaking = qfalse;
}

static void MissionDefault(void) {
    const jarCampaignProgress_t *p = &mission.row.progress;
    mission.selected = mission.row.pending >= 0 ? mission.row.pending : p->current;
    if (p->selecting) {
        mission.selected = JAR_CP_Academy(p->tier);
        for (int i = 0; i < JAR_CP_JOBS; ++i) {
            int id = JAR_CP_TierMap(p->tier, i);
            if (JAR_CP_Available(p, id)) {
                mission.selected = id;
                break;
            }
        }
    }
    if (p->ending) mission.tab = MISSION_END;
    else if ((p->selecting || mission.row.pending >= 0) && *JAR_CP_Map(p->current)->victoryKey)
        mission.tab = MISSION_REPORT;
    else if (p->selecting && JAR_CP_StoryIndex(p)) mission.tab = MISSION_STORY;
    else mission.tab = MISSION_BRIEF;
    mission.page = 0;
    mission.dirty = qtrue;
}

static qboolean MissionRead(void) {
    char wire[JAR_CM_ROW_BYTES+1] = {0};
    if (Active()) Value("ui_jarMission", wire, sizeof(wire));
    if (!mission.valid && !*wire) return qfalse;
    if (mission.valid && !strcmp(wire, mission.wire)) return qtrue;
    jarCampaignMenu_t row;
    const qboolean valid = strlen(wire) < sizeof(mission.wire) && JAR_CM_Parse(wire, &row);
    MissionStopVoice();
    memset(&mission, 0, sizeof(mission));
    if (!valid) return qfalse;
    Q_strncpyz(mission.wire, wire, sizeof(mission.wire));
    mission.row = row;
    mission.valid = qtrue;
    MissionDefault();
    return qtrue;
}

// The legacy planet shader names and first-frame image names differ on
// three maps. Reduced motion uses the actual first frame from ui.shader.
static const char *MissionPlanet(const jarCampaignMap_t *map, int id) {
    char motion[12];
    if (!*map->planetShader) return map->levelshot;
    Value("jar_uiMotion", motion, sizeof(motion));
    if (strcmp(motion, "0")) return map->planetShader;
    if (id == JAR_CP_T3_BYSS) return "gfx/menus/planets/ast01";
    if (id == JAR_CP_T2_ROGUE) return "gfx/menus/planets/cos01";
    if (id == JAR_CP_T2_DPRED) return "gfx/menus/planets/dosunn01";
    return va("%s01", map->planetShader);
}

static void MissionLabel(const jarCampaignMap_t *map, char *dest, int size) {
    MissionString(map->titleKey, dest, size, map->title);
    char *separator = strstr(dest, " - ");
    if (separator) *separator = 0; // Planet is printed separately.
}

static void MissionRows(menuDef_t *m, int showing) {
    const jarCampaignProgress_t *p = &mission.row.progress;
    MissionPic(m, "galaxy", p->selecting ? "gfx/menus/mission_galaxy" : NULL);
    MissionPic(m, "mapView", p->selecting ? NULL : JAR_CP_Map(mission.selected)->levelshot);
    for (int i = 0; i <= JAR_CP_JOBS; ++i) {
        const qboolean back = i == JAR_CP_JOBS;
        const int id = back ? JAR_CP_Academy(p->tier) : JAR_CP_TierMap(p->tier, i);
        const qboolean visible = p->selecting && (!back || JAR_CP_Available(p,id));
        char name[20], pin[20];
        Com_sprintf(name, sizeof(name), "job%d", i);
        Com_sprintf(pin, sizeof(pin), "marker%d", i);
        VisibleControl(m, name, visible);
        if (!back) VisibleControl(m, pin, qfalse);
        if (!visible) continue;
        const jarCampaignMap_t *map = JAR_CP_Map(id);
        const qboolean done = JAR_CP_Done(p, id);
        const qboolean selected = mission.tab != MISSION_STORY && showing == id;
        itemDef_t *button = Menu_FindItemByName(m, name);
        char label[96], planet[60];
        if (back) MissionString("MENUS_RETURN_TO_ACADEMY", label, sizeof(label), "Return to Academy");
        else {
            MissionLabel(map, label, sizeof(label));
            MissionString(map->planetKey, planet, sizeof(planet), map->planet);
        }
        Com_sprintf(mission.rows[i], sizeof(mission.rows[i]), "%s%s%s%s",
                    done ? "Done   " : "", label, back ? "" : "   /   ", back ? "" : planet);
        if (MissionWidth(mission.rows[i], .49f) > 220)
            Com_sprintf(mission.rows[i], sizeof(mission.rows[i]), "%s%s", done ? "Done   " : "", label);
        MissionText(m, name, mission.rows[i], .63f);
        if (button) {
            Color(selected ? jarEdge : jarPanel, button->window.backColor);
            Color(selected ? jarAccent : jarEdge, button->window.borderColor);
            Color(done ? jarMuted : jarText, button->window.foreColor);
            button->window.borderSize = selected ? 2 : 1;
        }
        if (back) continue;
        // Tatooine's two assignments share a marker. Draw the selected one last.
        const float factor = 240.0f / 512.0f;
        const float size = map->markerSize * factor;
        const float x = 32 + (map->markerX-64) * factor;
        const float y = 117 + (map->markerY-20) * factor;
        Rect(Menu_FindItemByName(m, pin), x, y, size, size);
        MissionPic(m, pin, "gfx/menus/mission_loc_but_off");
        if (selected) Rect(Menu_FindItemByName(m, "activeMarker"), x, y, size, size);
    }
    MissionPic(m, "activeMarker", p->selecting && mission.tab != MISSION_STORY &&
               JAR_CP_Map(showing)->tier == p->tier && showing != JAR_CP_T1_INTER ?
               "gfx/menus/mission_loc_but_on" : NULL);
    VisibleControl(m, "details", !p->selecting);
    VisibleControl(m, "mapTitle", !p->selecting);
}

static int MissionStory(const jarCampaignMenu_t *row, jarCampaignProgress_t *p) {
    *p = row->progress;
    if (row->pending >= 0 && !JAR_CP_Complete(p)) return 0;
    return JAR_CP_StoryIndex(p);
}

static qboolean MissionObjectives(char *body, int size) {
    char label[652];
    float count;
    if (!Number("ui_jarObjectiveCount", 1, 64, qtrue, &count)) return qfalse;
    // Show the outstanding tasks first. The game module already resolved
    // localization. Treat all strings as display text only.
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < (int)count; ++i) {
            Value(va("ui_jarObjective%d", i), label, sizeof(label));
            if (label[0] < '0' || label[0] > '2' || label[1]!=' ' || !label[2]) continue;
            if ((label[0] != '0') != pass) continue;
            const char *prefix = label[0]=='0' ? "Active   " : label[0]=='1' ? "Complete   " : "Failed   ";
            if ((int)(strlen(body)+strlen(prefix)+strlen(label)) >= size) break;
            if (*body) Q_strcat(body,size,"\n");
            Q_strcat(body,size,prefix);
            Q_strcat(body,size,label+2);
        }
    }
    return *body != 0;
}

static void MissionContent(int id) {
    const jarCampaignMap_t *map = JAR_CP_Map(id);
    const jarCampaignProgress_t *p = &mission.row.progress;
    jarCampaignProgress_t after;
    const int story = MissionStory(&mission.row, &after);
    char body[8192] = {0};
    Value("ui_jarObjectiveRevision",mission.revision,sizeof(mission.revision));
    *mission.voice = 0;
    MissionLabel(map, mission.title, sizeof(mission.title));
    MissionString(map->planetKey, mission.planet, sizeof(mission.planet), map->planet);
    switch (mission.tab) {
    case MISSION_REPORT:
        Q_strncpyz(mission.section, "MISSION DEBRIEF", sizeof(mission.section));
        for (int line = 0; line < 5; ++line) {
            const char *key = JAR_CP_VictoryKey(id, line);
            char text[512];
            if (!*key) break;
            MissionString(key, text, sizeof(text), "");
            if (!*text) continue;
            if (*body) Q_strcat(body, sizeof(body), "\n");
            Q_strcat(body, sizeof(body), text);
        }
        if (!*body) Q_strncpyz(body, "The party completed this mission.", sizeof(body));
        Q_strncpyz(mission.voice, map->victoryVoice, sizeof(mission.voice));
        break;
    case MISSION_STORY:
        Q_strncpyz(mission.section, "ACADEMY TRANSMISSION", sizeof(mission.section));
        Q_strncpyz(mission.title, "Jedi Academy", sizeof(mission.title));
        Q_strncpyz(mission.planet, "Yavin 4", sizeof(mission.planet));
        MissionString(JAR_CP_StoryKey(&after), body, sizeof(body), "Choose the party's next assignment.");
        if (story) Com_sprintf(mission.voice, sizeof(mission.voice), "sound/chars/storyinfo/%d.mp3", story);
        break;
    case MISSION_END:
        Q_strncpyz(mission.section, "PARTY RESULT", sizeof(mission.section));
        Q_strncpyz(mission.title, p->ending == JAR_CP_LIGHT ? "Light side" : "Dark side", sizeof(mission.title));
        Com_sprintf(body, sizeof(body), "%s\nInitiate   %d / 5 assignments\nApprentice   %d / 5 assignments\n"
                    "Jedi Knight   %d / 5 assignments",
                    p->ending == JAR_CP_LIGHT ? "Your party spared Rosh and defeated the threat on Korriban." :
                                                 "Your party struck down Rosh and claimed the scepter on Korriban.",
                    JAR_CP_TierCount(p,1), JAR_CP_TierCount(p,2), JAR_CP_TierCount(p,3));
        break;
    case MISSION_VOICE:
        Q_strncpyz(mission.section, "MISSION MESSAGE", sizeof(mission.section));
        MissionString(map->acceptKey, body, sizeof(body), map->title);
        Q_strncpyz(mission.voice, map->acceptVoice, sizeof(mission.voice));
        break;
    default:
        if (!JAR_CM_Choosing(&mission.row) && id == p->current && MissionObjectives(body, sizeof(body))) {
            Q_strncpyz(mission.section,"PARTY OBJECTIVES",sizeof(mission.section));
            break;
        }
        Q_strncpyz(mission.section, JAR_CP_Done(p, id) ? "COMPLETED" :
                   mission.row.pending >= 0 ? "NEXT DESTINATION" : "MISSION BRIEFING", sizeof(mission.section));
        MissionString(map->briefingKey, body, sizeof(body),
                      id == JAR_CP_T1_INTER ? "Return to the Academy to meet Rosh before the next assignment." :
                      "Follow the party's current objectives.");
        Q_strncpyz(mission.voice, map->acceptVoice, sizeof(mission.voice));
        break;
    }
    MissionWrap(body);
}

static int CampaignAllowed(void);

static void MissionPaint(menuDef_t *m) {
    static const char *const rank[] = {"Campaign", "Initiate", "Apprentice", "Jedi Knight"};
    const jarCampaignProgress_t *p = &mission.row.progress;
    const int id = (mission.tab == MISSION_REPORT || mission.tab == MISSION_STORY) ?
                   p->current : mission.selected;
    const jarCampaignMap_t *map = JAR_CP_Map(id);
    const qboolean deciding = p->selecting || mission.row.pending >= 0;
    const qboolean report = deciding && *JAR_CP_Map(p->current)->victoryKey;
    const qboolean summary = mission.tab == MISSION_REPORT || mission.tab == MISSION_STORY;
    const qboolean canChoose = JAR_CM_CanChoose(&mission.row, mission.row.serial, mission.selected);
    const qboolean academy = p->selecting && mission.selected == JAR_CP_Academy(p->tier);
    jarCampaignProgress_t after;
    const int story = MissionStory(&mission.row, &after);
    MissionRows(m, id);
    MissionContent(id);
    MissionText(m, "jarTitle", p->ending ? "CAMPAIGN COMPLETE" : p->selecting ? "MISSION SELECT" :
                deciding ? "NEXT MISSION" : "CURRENT MISSION", 1.4f);
    if (p->selecting) Com_sprintf(mission.subtitle, sizeof(mission.subtitle),
        "%s   /   %d of 5 assignments complete   /   %s", rank[p->tier], JAR_CP_TierCount(p, p->tier),
        mission.row.host ? "You choose for the party" : "The leader chooses for the party");
    else Com_sprintf(mission.subtitle, sizeof(mission.subtitle), "Campaign   /   %d maps complete   /   %s",
        JAR_CP_Count(&after), mission.row.host ? "Party leader" : "Party member");
    MissionText(m, "jarSubtitle", mission.subtitle, .72f);
    Q_strncpyz(mission.details, p->ending ? "FINAL MISSION" : deciding ? "DESTINATION" : "IN PROGRESS",
               sizeof(mission.details));
    Q_strncpyz(mission.mapTitle, JAR_CP_Title(mission.selected), sizeof(mission.mapTitle));
    MissionText(m, "details", mission.details, .62f);
    MissionText(m, "mapTitle", mission.mapTitle, .78f);
    MissionPic(m, "planetArt", mission.tab == MISSION_STORY ? JAR_CP_Map(JAR_CP_ACADEMY1)->levelshot :
               MissionPlanet(map, id));
    MissionText(m, "panelTag", mission.section, .6f);
    MissionText(m, "panelTitle", mission.title, .83f);
    MissionText(m, "planetName", mission.planet, .66f);
    const int pages = (mission.count + mission.linesPerPage - 1) / mission.linesPerPage;
    for (int i = 0; i < MISSION_LINES; ++i) {
        const int index = mission.page * mission.linesPerPage + i;
        const qboolean visible = i < mission.linesPerPage && index < mission.count;
        const char *name = va("line%d", i);
        VisibleControl(m, name, visible);
        if (visible) {
            Rect(Menu_FindItemByName(m, name), 289, 200 + i * (152 / mission.linesPerPage), MISSION_WIDTH, 18);
            MissionText(m, name, mission.lines[index], .66f);
        }
    }
    Com_sprintf(mission.pageLabel, sizeof(mission.pageLabel), "%d / %d", mission.page+1, pages);
    MissionText(m, "page", mission.pageLabel, .62f);
    VisibleControl(m, "page", pages > 1);
    VisibleControl(m, "prev", mission.page > 0);
    VisibleControl(m, "next", mission.page+1 < pages);

    VisibleControl(m, "report", report);
    VisibleControl(m, "story", story != 0);
    VisibleControl(m, "listen", *mission.voice && !mission.sent && mission.tab != MISSION_VOICE);
    VisibleControl(m, "brief", mission.tab == MISSION_VOICE && !mission.sent);
    const int endingActions = p->ending ? CampaignAllowed() : 0;
    VisibleControl(m, "retryFinal", mission.row.host && endingActions == JAR_CM_RETRY_FINAL);
    VisibleControl(m, "leave", p->ending != 0);
    VisibleControl(m, "accept", deciding && !mission.sent && (summary || canChoose));
    MissionText(m, "accept", summary ? (p->selecting ? "View missions" : "View destination") :
                academy ? "Return to Academy" : p->selecting ? "Start mission" : "Continue", .71f);
    const char *status = "";
    if (mission.sent) status = "Waiting for the server...";
    else if (endingActions & JAR_CM_RETRY_FINAL) status = "Final save pending. Stay connected.";
    else if (p->ending) status = "The party reached the end of the campaign.";
    else if (deciding && !mission.row.host) status = "Waiting for the leader to choose.";
    else if (p->selecting && JAR_CP_TierCount(p, p->tier) == JAR_CP_REQUIRED)
        status = "Choose the last mission or return to the Academy.";
    else if (p->selecting && JAR_CP_TierCount(p, p->tier) == JAR_CP_JOBS)
        status = "All assignments complete. Return to the Academy.";
    else if (deciding && !summary && !canChoose) status = "Already complete. Choose another mission.";
    else if (deciding) status = "The party travels together.";
    Q_strncpyz(mission.status, status, sizeof(mission.status));
    MissionText(m, "status", mission.status, .63f);
    Menu_PostParse(m);
    mission.dirty = qfalse;
}

static void MissionBuild(void) {
    menuDef_t *m = Page("jarMPMissions", "CAMPAIGN", "PARTY MISSIONS");
    if (!m || Menu_FindItemByName(m, "galaxy")) return;
    Add(m, "galaxy", NULL, 32,117,240,120,NULL);
    for (int i = 0; i < JAR_CP_JOBS; ++i) Add(m, va("marker%d", i), NULL, 32,117,1,1,NULL);
    Add(m, "activeMarker", NULL, 32,117,1,1,NULL);
    for (int i = 0; i <= JAR_CP_JOBS; ++i) {
        itemDef_t *b = Add(m, va("job%d", i), "", 32,243+i*31,240,27, va("uiScript jarMissionPick %d ;", i));
        if (b) b->textaligny = 5;
    }
    Add(m, "mapView", NULL, 32,117,240,240,NULL);
    itemDef_t *details = Add(m, "details", "", 32,371,240,20,NULL);
    if (details) Color(jarMuted, details->window.foreColor);
    Add(m, "mapTitle", "", 32,392,240,26,NULL);
    Add(m, "planetArt", NULL, 289,117,72,72,NULL);
    itemDef_t *tag = Add(m, "panelTag", "", 375,117,233,20,NULL);
    if (tag) Color(jarAccent, tag->window.foreColor);
    Add(m, "panelTitle", "", 375,141,233,25,NULL);
    itemDef_t *place = Add(m, "planetName", "", 375,167,233,21,NULL);
    if (place) Color(jarMuted, place->window.foreColor);
    for (int i = 0; i < MISSION_LINES; ++i) Add(m, va("line%d", i), "", 289,200+i*16,318,16,NULL);
    Scale(Add(m, "prev", "Previous", 289,358,108,28, "uiScript jarMissionPrev ;"), .63f);
    Add(m, "page", "", 420,363,70,20,NULL);
    Scale(Add(m, "next", "Next", 500,358,108,28, "uiScript jarMissionNext ;"), .63f);
    itemDef_t *status = Add(m, "status", "", 289,398,318,22,NULL);
    if (status) Color(jarMuted, status->window.foreColor);
    Scale(Add(m, "back", "Back", 32,440,84,32,"uiScript jarMissionBack ;"), .7f);
    Scale(Add(m, "report", "Debrief", 124,440,94,32,"uiScript jarMissionReport ;"), .66f);
    Scale(Add(m, "story", "Story", 226,440,84,32,"uiScript jarMissionStory ;"), .66f);
    Scale(Add(m, "listen", "Listen", 318,440,96,32,"uiScript jarMissionListen ;"), .66f);
    Scale(Add(m, "brief", "Briefing", 318,440,96,32,"uiScript jarMissionBrief ;"), .63f);
    Add(m, "accept", "", 422,440,186,32,"uiScript jarMissionAccept ;");
    Scale(Add(m, "retryFinal", "Retry saving", 228,440,186,32,"uiScript jarMissionRetryFinal ;"), .71f);
    Scale(Add(m, "leave", "Disconnect...", 422,440,186,32,"close all ; open jarMPDisconnect ;"), .71f);
    m->onESC = String_Alloc("uiScript jarMissionBack ;");
    Menu_PostParse(m);
}

// Refresh the four rows in place. Names are display text only. They do
// not carry permissions or appear in server-supplied console commands.
static char partyNames[JAR_CM_SEATS][MAX_NAME_LENGTH+12];
static const char *const partyMemberId[] = {"member0","member1","member2","member3"};
static const char *const partyRoleId[] = {"role0","role1","role2","role3"};

static void MissionRoster(menuDef_t *m, qboolean visible) {
    char text[16];
    uiClientState_t me = {0};
    Value("ui_jarPartyRoles",text,sizeof(text));
    const int roles = visible ? atoi(text) : 0;
    int count = 0;
    if (visible) trap->GetClientState(&me);
    for (int slot=0; slot<JAR_CM_SEATS && roles>0 && roles<=JAR_CM_ROSTER_MAX; ++slot) {
        const unsigned flags = (roles >> (4*slot)) & 15;
        if (!(flags & JAR_CM_PRESENT)) continue;
        const qboolean leader = (flags & JAR_CM_LEAD) != 0;
        const qboolean owner = (flags & JAR_CM_OWNER) != 0;
        const qboolean down = (flags & JAR_CM_DOWN) != 0;
        const char *role = down ? (owner ? "Host   /   Down" : "Down") :
            leader ? (owner ? "Host   /   Leader" : "Leader") : owner ? "Host" : "Teammate";
        char info[MAX_INFO_STRING] = {0}, clean[MAX_NAME_LENGTH];
        int n = 0;
        if (trap->GetConfigString && trap->GetConfigString(CS_PLAYERS+slot,info,sizeof(info))) {
            const char *p = Info_ValueForKey(info,"n");
            while (p && *p && n+1<(int)sizeof(clean)) {
                if (Q_IsColorString(p)) { p+=2; continue; }
                if ((unsigned char)*p>=32 && *p!='^' && *p!='@') clean[n++] = *p;
                ++p;
            }
        }
        clean[n]=0;
        if (!n) Com_sprintf(clean,sizeof(clean),"Player %d",slot+1);
        Com_sprintf(partyNames[count],sizeof(partyNames[count]),"%s%s",slot==me.clientNum ? "You   /   " : "",clean);
        char *line = partyNames[count];
        int length = (int)strlen(line);
        while (length>0 && MissionWidth(line,.74f)>149) {
            do { --length; } while (length && ((unsigned char)line[length] & 0xc0u)==0x80u);
            line[length]=0;
        }
        MissionText(m,partyMemberId[count],line,.74f);
        MissionText(m,partyRoleId[count],role,.74f);
        itemDef_t *status = Menu_FindItemByName(m,partyRoleId[count]);
        if (status) Color(down ? jarText : leader ? jarAccent : jarMuted, status->window.foreColor);
        ++count;
    }
    VisibleControl(m,"player",!visible);
    VisibleControl(m,"session",!visible);
    VisibleControl(m,"partyHeader",visible);
    VisibleControl(m,"partyHint",visible && count>1 && !JAR_CM_Choosing(&mission.row));
    for (int i=0; i<JAR_CM_SEATS; ++i) {
        VisibleControl(m,partyMemberId[i],i<count);
        VisibleControl(m,partyRoleId[i],i<count);
    }
}

static void MissionWidgets(menuDef_t *m) {
    Scale(Add(m,"partyHeader","CAMPAIGN PARTY",39,208,253,19,NULL),.67f);
    for (int i=0; i<JAR_CM_SEATS; ++i) {
        Scale(Add(m,partyMemberId[i],"",39,230+i*22,152,20,NULL),.74f);
        Scale(Add(m,partyRoleId[i],"",197,230+i*22,106,20,NULL),.74f);
    }
    Scale(Add(m,"partyHint","Hold USE beside a downed teammate to revive them.",252,385,356,26,NULL),.68f);
    MissionRoster(m,qfalse);
    Scale(Add(m,"missions","Missions",32,333,206,34,"uiScript jarMissions ;"), .76f);
    Scale(Add(m,"jarLoadout","Equipment",252,333,176,34,"uiScript jarLoadoutView ;"), .76f);
    Scale(Add(m,"catchUp","Catch up to leader",32,379,206,34,"uiScript jarMissionCatchUp ;"), .73f);
    VisibleControl(m, "catchUp", qfalse);
    VisibleControl(m, "missions", qfalse);
    VisibleControl(m, "jarLoadout", qfalse);
}

static void MissionPause(menuDef_t *m) {
    const qboolean active = MissionRead();
    MissionRoster(m,active);
    char catchUp[4];
    Value("ui_jarCatchUp",catchUp,sizeof(catchUp));
    VisibleControl(m, "catchUp", active && !JAR_CM_Choosing(&mission.row) && !strcmp(catchUp,"1"));
    VisibleControl(m, "missions", active);
    VisibleControl(m, "jarLoadout", active && !mission.row.progress.ending);
    if (!active) return;
    const char *const hidden[] = {"worlds","chatHere","invitation","joinOffer","stay","hint","worldStatus"};
    for (int i = 0; i < ARRAY_LEN(hidden); ++i) VisibleControl(m, hidden[i], qfalse);
    MissionText(m, "missions", mission.row.progress.ending ? "Party result" :
                JAR_CM_Choosing(&mission.row) ? "Next mission" : "Current mission", .76f);
}

static qboolean MissionFocused(const menuDef_t *m) {
    return m && m->window.name && !Q_stricmp(m->window.name, "jarMPMissions");
}

static void MissionShow(void) {
    MissionBuild();
    if (!Menus_FindByName("jarMPMissions")) return;
    Open("jarMPMissions");
    menuDef_t *m = Menu_GetFocused();
    if (MissionFocused(m)) {
        mission.opened = qtrue;
        MissionPaint(m);
    }
}

static void MissionRefresh(void) {
    menuDef_t *m = Menu_GetFocused();
    const qboolean focused = MissionFocused(m);
    const qboolean wasChoosing = mission.valid && JAR_CM_Choosing(&mission.row);
    if (!MissionRead() || (wasChoosing && !JAR_CM_Choosing(&mission.row))) {
        if (focused) {
            char *args = NULL;
            UI_JAR_Script("jarResume", &args);
        }
        return;
    }
    if (!focused) {
        MissionStopVoice();
        if (!mission.opened && JAR_CM_Choosing(&mission.row) &&
            (!m || (m->window.name && !Q_stricmp(m->window.name,"jarMPPause")))) MissionShow();
        return;
    }
    if (mission.sent && (unsigned)trap->Milliseconds() - mission.sentTime >= 5000u) {
        mission.sent = qfalse;
        mission.dirty = qtrue;
    }
    char revision[16];
    Value("ui_jarObjectiveRevision",revision,sizeof(revision));
    if (strcmp(revision,mission.revision)) {
        mission.page = 0;
        mission.dirty = qtrue;
    }
    if (mission.dirty) MissionPaint(m);
}

static qboolean MissionActions(const char *name, char **args) {
    if (Q_stricmpn(name, "jarMission", 10)) return qfalse;
    if (!Q_stricmp(name, "jarMissionCatchUp")) {
        if (MissionRead() && !JAR_CM_Choosing(&mission.row)) {
            trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_campaign_catchup\n");
            UI_JAR_Script("jarResume",args);
        }
        return qtrue;
    }
    if (!Q_stricmp(name, "jarMissions")) {
        if (MissionRead()) MissionShow();
        return qtrue;
    }
    menuDef_t *m = Menu_GetFocused();
    if (!MissionFocused(m)) return qtrue;
    if (!Q_stricmp(name, "jarMissionBack")) {
        MissionStopVoice();
        Open("jarMPPause");
        return qtrue;
    }
    // Reject a late input event if a new mission arrived between paint and click.
    char live[JAR_CM_ROW_BYTES+1];
    Value("ui_jarMission", live, sizeof(live));
    if (!Active() || !mission.valid || mission.sent || strcmp(live, mission.wire)) return qtrue;

    const jarCampaignProgress_t *p = &mission.row.progress;
    const qboolean summary = mission.tab == MISSION_REPORT || mission.tab == MISSION_STORY;
    jarCampaignProgress_t after;
    if (!Q_stricmp(name, "jarMissionNext") || !Q_stricmp(name, "jarMissionPrev")) {
        const int page = mission.page + (!Q_stricmp(name,"jarMissionNext") ? 1 : -1);
        if (page >= 0 && page * mission.linesPerPage < mission.count) mission.page = page;
        mission.dirty = qtrue;
        return qtrue;
    }
    if (!Q_stricmp(name, "jarMissionListen")) {
        if (*mission.voice && trap->S_RegisterSound && trap->S_StartLocalSound) {
            const sfxHandle_t voice = trap->S_RegisterSound(mission.voice);
            if (voice > 0) {
                trap->S_StartLocalSound(voice, CHAN_MENU1);
                mission.speaking = qtrue;
                if (mission.tab == MISSION_BRIEF) {
                    mission.tab = MISSION_VOICE;
                    mission.page = 0;
                    mission.dirty = qtrue;
                }
            }
        }
        return qtrue;
    }
    if (p->ending) {
        if (!Q_stricmp(name,"jarMissionRetryFinal") && mission.row.host && !mission.dirty &&
            CampaignAllowed() == JAR_CM_RETRY_FINAL)
            trap->Cmd_ExecuteText(EXEC_INSERT, va("cmd jar_campaign_save 0 %d\n",mission.row.serial));
        return qtrue;
    }
    if (!Q_stricmp(name, "jarMissionPick")) {
        const char *arg;
        if (!p->selecting || !String_Parse(args, &arg) || arg[0] < '0' || arg[0] > '5' || arg[1]) return qtrue;
        const int n = arg[0] - '0';
        const int id = n == JAR_CP_JOBS ? JAR_CP_Academy(p->tier) : JAR_CP_TierMap(p->tier,n);
        if (n == JAR_CP_JOBS && !JAR_CP_Available(p, id)) return qtrue;
        mission.selected = id;
        mission.tab = MISSION_BRIEF;
    } else if (!Q_stricmp(name,"jarMissionReport") && JAR_CM_Choosing(&mission.row) &&
               *JAR_CP_Map(p->current)->victoryKey) {
        mission.tab = MISSION_REPORT;
    } else if (!Q_stricmp(name,"jarMissionStory") && MissionStory(&mission.row, &after)) {
        mission.tab = MISSION_STORY;
    } else if (!Q_stricmp(name,"jarMissionBrief")) {
        mission.tab = MISSION_BRIEF;
    } else if (!Q_stricmp(name,"jarMissionAccept")) {
        if (mission.dirty) return qtrue;
        if (summary) mission.tab = MISSION_BRIEF;
        else if (JAR_CM_CanChoose(&mission.row, mission.row.serial, mission.selected)) {
            trap->Cmd_ExecuteText(EXEC_INSERT, va("cmd jar_campaign_choose %d %d\n",
                                                  mission.row.serial, mission.selected));
            mission.sent = qtrue;
            mission.sentTime = (unsigned)trap->Milliseconds();
        } else return qtrue;
    } else return qtrue;
    MissionStopVoice();
    mission.page = 0;
    mission.dirty = qtrue;
    return qtrue;
}
