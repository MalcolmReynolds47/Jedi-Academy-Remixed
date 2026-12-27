// SPDX-License-Identifier: GPL-2.0-only
// Included by mp_frontend.c after the captured engine services.
static char missionTestSound[MAX_QPATH];
static int missionTestPlays;
static sfxHandle_t MissionTestRegister(const char *sample) {
    Q_strncpyz(missionTestSound, sample, sizeof(missionTestSound));
    return 90;
}
static void MissionTestPlay(sfxHandle_t handle, int channel) {
    assert(handle == 90 && channel == CHAN_MENU1);
    ++missionTestPlays;
}
static qhandle_t MissionTestShader(const char *name) {
    if (!strcmp(name, "gfx/menus/mission_galaxy")) return 901;
    if (!strcmp(name, "gfx/menus/mission_loc_but_on")) return 902;
    if (!strcmp(name, "gfx/menus/mission_loc_but_off")) return 903;
    if (!strcmp(name, "gfx/menus/planets/tatooine01")) return 904;
    if (!strncmp(name, "gfx/menus/planets/", 18)) return 905;
    if (!strncmp(name, "levelshots/", 11)) return 906;
    return Shader(name);
}
static qboolean MissionTestText(const char *key, char *out, int size) {
    if (!strcmp(key, "BRIEFINGS_T1_SOUR")) {
        out[0] = 0;
        for (int n=0; n<18; ++n) Q_strcat(out, size, "An assignment with a longer localized description. ");
    } else if (!strcmp(key,"MENUS_T1_SOUR_TITLE")) Q_strncpyz(out, "TEST TITLE - TATOOINE", size);
    else Q_strncpyz(out, key, size);
    return qtrue;
}
static int MissionTestWidth(const char *text, int index, float scale) {
    (void)index;
    return (int)(strlen(text) * 11 * scale);
}
static int MissionTestHeight(int index, float scale) {
    (void)index;
    return (int)(22 * scale);
}
static qboolean MissionTestVisible(const char *name) {
    const itemDef_t *i = Menu_FindItemByName(focused, name);
    assert(i);
    return (i->window.flags & WINDOW_VISIBLE) != 0;
}
static void MissionTestLayout(void) {
    assert(MissionFocused(focused));
    for (int i=0; i<focused->itemCount; ++i) {
        const itemDef_t *item = focused->items[i];
        if (!(item->window.flags & WINDOW_VISIBLE)) continue;
        const rectDef_t r = item->window.rect;
        assert(r.x >= 0 && r.y >= 0 && r.x+r.w <= 640 && r.y+r.h <= 480);
        if (item->text && item->text[0]) assert(MissionWidth(item->text, item->textscale) <= r.w);
        if (!item->action) continue;
        for (int j=0; j<i; ++j) {
            const itemDef_t *other = focused->items[j];
            if (!other->action || !(other->window.flags & WINDOW_VISIBLE)) continue;
            const rectDef_t s = other->window.rect;
            assert(r.x+r.w<=s.x || s.x+s.w<=r.x || r.y+r.h<=s.y || s.y+s.h<=r.y);
        }
    }
}
static void MissionTestRow(const jarCampaignMenu_t *row) {
    char wire[JAR_CM_ROW_BYTES], copy[JAR_CM_ROW_BYTES];
    jarCampaignMenu_t decoded;
    assert(JAR_CM_Format(wire, sizeof(wire), row));
    assert(JAR_CM_Parse(wire, &decoded));
    assert(JAR_CM_Format(copy, sizeof(copy), &decoded) && !strcmp(wire, copy));
    Set("ui_jarMission", wire);
    UI_JAR_Refresh();
}
static void TestPendingPrompts(qboolean pending) {
    menuDef_t *previous = focused;
    for (int quit=0; quit<2; ++quit) {
        focused = Menus_FindByName(quit ? "jarMPQuit" : "jarMPDisconnect");
        UI_JAR_Refresh();
        const itemDef_t *prompt = Menu_FindItemByName(focused,"jarSubtitle");
        assert(prompt && (strstr(prompt->text,"final save is pending") != NULL) == pending);
        if (pending) assert(strstr(prompt->text,quit ? "Quit anyway?" : "Disconnect anyway?"));
    }
    focused = previous;
}
static void TestCampaignMissions(menuDef_t *pause) {
    const uiImport_t original = imports;
    const int savedClock = clockMs;
    const int savedCatcher = catcher;
    char motion[16];
    Get("jar_uiMotion",motion,sizeof(motion));
    Set("jar_uiMotion","0");
    imports.S_RegisterSound = MissionTestRegister;
    imports.S_StartLocalSound = MissionTestPlay;
    imports.SE_GetStringTextString = MissionTestText;
    imports.R_RegisterShaderNoMip = MissionTestShader;
    imports.R_Font_StrLenPixels = MissionTestWidth;
    imports.R_Font_HeightPixels = MissionTestHeight;
    connection = CA_ACTIVE;
    focused = pause;
    UI_JAR_Refresh();
    assert(!MissionTestVisible("missions") && !MissionTestVisible("jarLoadout"));
    assert(MissionTestVisible("player") && MissionTestVisible("session") && !MissionTestVisible("partyHeader"));
    jarCampaignMenu_t row = {0}, copy;
    row.serial = 1;
    row.pending = JAR_CP_INVALID;
    assert(JAR_CP_New(&row.progress));
    Set("ui_jarPartyRoles","37173");
    MissionTestRow(&row);
    assert(focused == pause && MissionTestVisible("missions") && MissionTestVisible("jarLoadout"));
    assert(!MissionTestVisible("player") && !MissionTestVisible("session"));
    assert(MissionTestVisible("partyHeader") && MissionTestVisible("partyHint"));
    assert(MissionTestVisible("member3") && MissionTestVisible("role3"));
    assert(!strcmp(Menu_FindItemByName(pause,"role0")->text,"Host"));
    assert(!strcmp(Menu_FindItemByName(pause,"role1")->text,"Leader"));
    assert(!strcmp(Menu_FindItemByName(pause,"role2")->text,"Teammate"));
    assert(!strcmp(Menu_FindItemByName(pause,"role3")->text,"Down"));
    Set("ui_jarPartyRoles","112");
    UI_JAR_Refresh();
    assert(!strcmp(Menu_FindItemByName(pause,"role0")->text,"Host   /   Leader"));
    assert(!MissionTestVisible("role1") && !MissionTestVisible("member1") && !MissionTestVisible("partyHint"));
    Set("ui_jarPartyRoles","");
    assert(!MissionTestVisible("catchUp"));
    Set("ui_jarCatchUp","1");
    UI_JAR_Refresh();
    assert(MissionTestVisible("catchUp"));
    const int prior = commands + 1;
    Run("jarMissionCatchUp","");
    assert(commands == prior);
    assert(!strcmp(command,"cmd jar_campaign_catchup\n"));
    focused = pause;
    Set("ui_jarCatchUp","0");
    UI_JAR_Refresh();
    assert(!MissionTestVisible("catchUp"));
    Run("jarMissions","");
    MissionTestLayout();
    assert(!MissionTestVisible("accept") && !MissionTestVisible("galaxy"));
    Set("ui_jarObjective0", "1 Reach the river.");
    Set("ui_jarObjective1", "0 Rescue the crew.");
    Set("ui_jarObjective2", "2 Find the beacon.");
    Set("ui_jarObjectiveCount", "3");
    Set("ui_jarObjectiveRevision", "1");
    UI_JAR_Refresh();
    assert(!strcmp(mission.section,"PARTY OBJECTIVES") && mission.count == 3);
    assert(strstr(mission.lines[0],"Rescue") && strstr(mission.lines[1],"Complete") && strstr(mission.lines[2],"Failed"));
    Set("ui_jarObjective1", "1 Rescue the crew.");
    Set("ui_jarObjectiveRevision", "2");
    UI_JAR_Refresh();
    assert(strstr(mission.lines[0],"river") && strstr(mission.lines[1],"Complete"));
    Set("ui_jarObjectiveCount", "0");
    Set("ui_jarObjectiveRevision", "3");
    UI_JAR_Refresh();
    assert(strcmp(mission.section,"PARTY OBJECTIVES"));
    Run("jarMissionBack","");
    UI_JAR_Refresh();
    assert(focused == pause);
    const char *bad[] = {
        "", "1", "0 31 0 0 0 0 0 0 1 -1", "1 31 0 0 0 0 0 0 2 -1",
        "1 31 0 0 0 0 0 0 1 6", "1 31 0 0 0 0 0 0 1 -2",
        "1 31 0 0 0 0 0 0 1 -1;quit", "1 31 0 0 0 0 0 0 1 4294967295",
        "1 31 4294967296 0 0 0 0 0 1 -1", "1 31 0 4 0 0 0 0 1 -1",
        "2147483648 31 0 0 0 0 0 0 1 -1", "1 31 0 0 0 0 0 0 1 -1 extra"
    };
    for (int i = 0; i < ARRAY_LEN(bad); ++i) assert(!JAR_CM_Parse(bad[i], &copy));
    char tiny[3] = "x";
    assert(!JAR_CM_Format(tiny, sizeof(tiny), &row) && !tiny[0]);

    // Guests compare assignments, replay dialogue and read the full briefing.
    for (int i=0; i<4; ++i) assert(JAR_CP_Complete(&row.progress));
    ++row.serial;
    MissionTestRow(&row);
    MissionTestLayout();
    assert(mission.tab == MISSION_STORY && MissionTestVisible("story"));
    assert(!MissionTestVisible("job5") && !MissionTestVisible("report"));
    Run("jarMissionListen","");
    assert(!strcmp(missionTestSound,"sound/chars/storyinfo/1.mp3"));
    Run("jarMissionPick","0"); UI_JAR_Refresh();
    MissionTestLayout();
    assert(mission.selected == JAR_CP_T1_SOUR && !strcmp(mission.title,"TEST TITLE"));
    assert(!MissionTestVisible("accept") && MissionTestVisible("next"));
    assert(Menu_FindItemByName(focused, "galaxy")->window.background == 901);
    assert(Menu_FindItemByName(focused, "activeMarker")->window.background == 902);
    assert(Menu_FindItemByName(focused, "planetArt")->window.background == 904);
    Run("jarMissionNext",""); UI_JAR_Refresh();
    assert(mission.page == 1 && MissionTestVisible("prev"));
    Run("jarMissionListen",""); UI_JAR_Refresh();
    MissionTestLayout();
    assert(mission.tab == MISSION_VOICE && MissionTestVisible("brief"));
    assert(!strcmp(missionTestSound,"sound/chars/kyle/07kyk001.mp3"));
    Run("jarMissionBrief",""); UI_JAR_Refresh();
    assert(mission.tab == MISSION_BRIEF && !strcmp(missionTestSound,"sound/null.wav"));
    Run("jarMissionAccept","");
    Run("jarMissionPick","5");
    assert(mission.selected == JAR_CP_T1_SOUR && commands == prior);
    Run("jarMissionBack",""); UI_JAR_Refresh();
    assert(focused == pause);
    Run("jarMissions",""); assert(MissionFocused(focused));

    // A stale selection, a guest action and a duplicate click send nothing.
    row.host = 1;
    ++row.serial;
    MissionTestRow(&row);
    Run("jarMissionPick","4"); UI_JAR_Refresh();
    assert(mission.selected == JAR_CP_T1_RAIL && MissionTestVisible("accept"));
    assert(!JAR_CM_CanChoose(&row, row.serial-1, JAR_CP_T1_RAIL));
    Set("ui_jarMission", ""); Run("jarMissionAccept","");
    assert(commands == prior);
    MissionTestRow(&row);
    Run("jarMissionAccept",""); Run("jarMissionAccept",""); UI_JAR_Refresh();
    assert(commands == prior+1 && !strcmp(command,"cmd jar_campaign_choose 3 13\n"));
    assert(!MissionTestVisible("accept"));
    assert(JAR_CP_Choose(&row.progress, JAR_CP_T1_RAIL));
    ++row.serial;
    MissionTestRow(&row);
    assert(!focused && !(catcher & KEYCATCH_UI));
    assert(JAR_CP_Complete(&row.progress));
    ++row.serial;
    focused = pause;
    MissionTestRow(&row);
    MissionTestLayout();
    assert(mission.tab == MISSION_REPORT && MissionTestVisible("report"));
    assert(mission.count == 5 && strstr(mission.lines[4], "T1_RAIL_05"));
    Run("jarMissionListen","");
    assert(!strcmp(missionTestSound, "sound/chars/tiervictory/t1_rail.mp3"));
    Run("jarMissionPick","4"); UI_JAR_Refresh();
    assert(!MissionTestVisible("accept"));
    Run("jarMissionPick","2"); UI_JAR_Refresh();
    assert(MissionTestVisible("accept"));

    // The second assignment pauses for the mandatory interlude.
    assert(JAR_CP_Choose(&row.progress, JAR_CP_T1_FATAL));
    row.pending = JAR_CP_T1_INTER;
    ++row.serial;
    MissionTestRow(&row);
    MissionTestLayout();
    assert(!MissionTestVisible("galaxy") && MissionTestVisible("story"));
    Run("jarMissionStory",""); UI_JAR_Refresh();
    assert(!strcmp(mission.voice, "sound/chars/storyinfo/3.mp3"));
    Run("jarMissionAccept",""); UI_JAR_Refresh();
    assert(commands == prior+1 && mission.tab == MISSION_BRIEF);
    Run("jarMissionAccept","");
    assert(commands == prior+2 && !strcmp(command,"cmd jar_campaign_choose 6 12\n"));
    assert(JAR_CP_Complete(&row.progress) && JAR_CP_Complete(&row.progress));
    row.pending = -1;
    ++row.serial;
    MissionTestRow(&row);
    assert(!MissionTestVisible("story") && !MissionTestVisible("report"));

    // Every optional job, Academy gate, weapon transfer, fork and result.
    for (int side=1; side<=2; ++side) {
        assert(JAR_CP_New(&row.progress));
        for (int step=0; step<60 && !row.progress.ending; ++step) {
            if (row.progress.selecting) {
                const int tier = row.progress.tier;
                const int done = JAR_CP_TierCount(&row.progress, tier);
                ++row.serial;
                focused = pause;
                MissionTestRow(&row);
                assert(MissionTestVisible("job5") == (done>=4));
                for (int j=0; j<5; ++j) {
                    Run("jarMissionPick",va("%d",j)); UI_JAR_Refresh();
                    MissionTestLayout();
                    assert(mission.selected == JAR_CP_TierMap(tier,j));
                    assert(MissionTestVisible("accept") == (j>=done));
                }
                if (done >= (side==1 ? 4 : 5)) {
                    Run("jarMissionPick","5"); UI_JAR_Refresh();
                    assert(MissionTestVisible("accept") && mission.selected == JAR_CP_Academy(tier));
                    assert(JAR_CP_Choose(&row.progress, mission.selected));
                } else assert(JAR_CP_Choose(&row.progress, JAR_CP_TierMap(tier,done)));
            } else {
                if (row.progress.current == JAR_CP_TASPIR2) assert(JAR_CP_SetSide(&row.progress,side));
                const jarCampaignMap_t *map = JAR_CP_Map(row.progress.current);
                if (!strcmp(map->exitTarget,"+ingameWpnSelect")) {
                    row.pending = map->next;
                    ++row.serial;
                    focused = pause;
                    MissionTestRow(&row);
                    MissionTestLayout();
                    assert(MissionTestVisible("accept") && mission.selected == map->next);
                    row.pending = -1;
                }
                assert(JAR_CP_Complete(&row.progress));
            }
        }
        ++row.serial;
        focused = pause;
        MissionTestRow(&row);
        MissionTestLayout();
        assert(row.progress.ending == side && mission.tab == MISSION_END);
        for (int host=0; host<=1; ++host) {
            row.host = host;
            ++row.serial;
            focused = pause;
            MissionTestRow(&row);
            MissionTestLayout();
            assert(!strcmp(mission.title,side==JAR_CP_LIGHT ? "Light side" : "Dark side"));
            assert(MissionTestVisible("leave") && !MissionTestVisible("accept"));
            assert(!strcmp(Menu_FindItemByName(focused,"leave")->action,"close all ; open jarMPDisconnect ;"));
        }
        const int beforeRetry = prior+2+(side-1); // One retry per completed route.
        Run("jarMissionAccept",""); Run("jarMissionRetryFinal","");
        assert(commands == beforeRetry && !MissionTestVisible("retryFinal"));
        for (int role=0; role<3; ++role) {
            // A guest and a substitute leader can see the pending result,
            // but only the organizer can retry it.
            row.host = role != 0;
            ++row.serial;
            Set("ui_jarCampaignActions", role==2 ? "32" : "36");
            focused = pause;
            MissionTestRow(&row);
            MissionTestLayout();
            assert(MissionTestVisible("leave") && MissionTestVisible("retryFinal") == (role==2));
            assert(strstr(mission.status,"Final save pending"));
            TestPendingPrompts(qtrue);
            Run("jarMissionRetryFinal","");
            assert(commands == beforeRetry + (role==2));
            if (role==2) {
                assert(!strcmp(command,va("cmd jar_campaign_save 0 %d\n",row.serial)));
                Set("ui_jarCampaignActions","36");
                Run("jarMissionRetryFinal","");
                assert(commands == beforeRetry+1);
            }
        }
        Set("ui_jarCampaignActions","0");
        ++row.serial;
        focused = pause;
        MissionTestRow(&row);
        assert(!MissionTestVisible("retryFinal") && !strstr(mission.status,"pending"));
        TestPendingPrompts(qfalse);
    }
    Set("ui_jarMission", "");
    UI_JAR_Refresh();
    assert(!focused && !mission.valid && missionTestPlays >= 3);
    imports = original;
    Set("jar_uiMotion",motion);
    clockMs = savedClock;
    catcher = savedCatcher;
    connection = CA_DISCONNECTED;
    puts("PASS: campaign host and guest menus, mission choices, narration, story, interlude and both results");
}
