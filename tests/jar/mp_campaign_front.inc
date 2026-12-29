// SPDX-License-Identifier: GPL-2.0-only
// Included by the UI test after its native widget and I/O captures.
static int campaignIndexes;
static char campaignTestAuto[96] = "yavin1b 1 2";
static void TestCampaignIndex(const char *s) {
    ++campaignIndexes;
    assert(!strcmp(s,"default\n") || !strcmp(s,"second_party\n"));
    if (!strcmp(s,"default\n")) {
        Set("ui_jarCampaignSlot0",campaignTestAuto);
        Set("ui_jarCampaignOccupied","5");
        Set("ui_jarCampaignSlot2","hoth2 11 3");
        Set("ui_jarCampaignSlot5","bad;quit 5 1");
        Set("ui_jarCampaignSlot6","academy1 35 2");
        Set("ui_jarCampaignSlot7","academy2 13 0");
        Set("ui_jarCampaignSlot8","kor2 33 5");
        Set("ui_jarCampaignSlot9","kor2 33 4 two");
    }
}

static void CampaignTestLayout(void) {
    assert(focused);
    for (int i=0; i<focused->itemCount; ++i) {
        const itemDef_t *a = focused->items[i];
        if (!(a->window.flags & WINDOW_VISIBLE)) continue;
        const rectDef_t r = a->window.rect;
        assert(r.x>=0 && r.y>=0 && r.x+r.w<=640 && r.y+r.h<=480);
        if (a->text && *a->text) assert(MissionWidth(a->text,a->textscale)<=r.w);
        if (!a->action) continue;
        for (int n=0; n<i; ++n) {
            const itemDef_t *b = focused->items[n];
            if (!b->action || !(b->window.flags & WINDOW_VISIBLE)) continue;
            const rectDef_t s = b->window.rect;
            assert(r.x+r.w<=s.x || s.x+s.w<=r.x || r.y+r.h<=s.y || s.y+s.h<=r.y);
        }
    }
}

static void CampaignTestRun(const char *action, const char *arg) {
    Run(action,arg);
    UI_JAR_Refresh();
    if (focused && !Q_stricmpn(focused->window.name,"jarMPCampaign",13)) CampaignTestLayout();
}

static void CampaignTestReply(void) {
    Set("ui_jarCampaignSlot0","yavin1b 1 2");
    Set("ui_jarCampaignSlot1","t1_sour 4 1");
    Set("ui_jarCampaignSlotsReady","1");
    UI_JAR_Refresh();
    CampaignTestLayout();
}

static void CampaignTestCustomRules(void) {
    static const struct { const char *tab, *rule, *label; int flag; } choices[] = {
        {"worldRules","objects","World",JAR_CR_OBJECTS},
        {"soundRules","sfx","Sound",JAR_CR_EFFECTS},
        {"viewRules","fov","View",JAR_CR_FOV},
        {"moveRules","speed","Movement",JAR_CR_SPEED}
    };
    for (int i=0; i<ARRAY_LEN(choices); ++i) {
        CampaignTestRun("jarCampaign","");
        CampaignTestRun("jarCampaignHost","");
        assert(!campaign.enabled && !MissionTestVisible("activeGroups"));
        CampaignTestRun("jarCampaignOptions","");
        assert(!campaign.draft.flags);
        CampaignTestRun("jarCampaignTab",choices[i].tab);
        assert(strstr(Menu_FindItemByName(focused,"allRules")->text,choices[i].label));
        assert(strstr(Menu_FindItemByName(focused,"clearRules")->text,choices[i].label));
        if (choices[i].flag & JAR_CR_MOVEMENT) {
            const char *hint = Menu_FindItemByName(focused,"ruleHint")->text;
            assert(strstr(hint,"Bakura") && strstr(hint,"Tatooine Mercenary Activity"));
            assert(strstr(hint,"Echo Base") && strstr(hint,"Byss") && strstr(hint,"Ord Mantell"));
        }
        CampaignTestRun("jarCampaignRule",choices[i].rule);
        assert(!strcmp(Menu_FindItemByName(focused,choices[i].tab)->text,va("%s (1)",choices[i].label)));
        CampaignTestRun("jarCampaignApply","");
        assert(campaign.enabled && campaign.rules.flags == choices[i].flag && MissionTestVisible("activeGroups"));
        assert(!strcmp(Menu_FindItemByName(focused,"activeGroups")->text,va("Active groups   /   %s (1)",choices[i].label)));
        // Cancelling a new draft keeps both the disabled state and the
        // previous selection for the host's one-click toggle.
        CampaignTestRun("jarCampaignToggle","");
        CampaignTestRun("jarCampaignOptions","");
        assert(!campaign.draft.flags);
        CampaignTestRun("jarCampaignPreset","on");
        CampaignTestRun("jarCampaignBack","");
        assert(!campaign.enabled && !MissionTestVisible("activeGroups"));
        CampaignTestRun("jarCampaignToggle","");
        CampaignTestRun("jarCampaignNew","");
        CampaignTestRun("jarCampaignNew","");
        assert(!strcmp(command,va("jar_manager_campaign yavin1 31234 4 default 0 0 %d:1:0\n",choices[i].flag)));
    }
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignHost","");
    CampaignTestRun("jarCampaignToggle","");
    CampaignTestRun("jarCampaignContinue","");
    assert(!strcmp(command,"jar_manager_campaign academy1 31234 4 default 1 0\n"));
}

static void CampaignTestSummary(menuDef_t *pause, jarCampaignMenu_t *row) {
    const int before = commands;
    const jarCampaignRandom_t draft = campaign.draft, selected = campaign.rules;
    const char *bad[] = {"","0:0:0","32:73:0","1:2147483648:0","31:6:2","1:0:1 bad"};
    for (int host=0; host<=1; ++host) {
        row->host=host;
        Set("ui_jarCampaignActions",host ? "24" : "8");
        MissionTestRow(row);
        for (int i=0; i<ARRAY_LEN(bad); ++i) {
            Set("ui_jarRemixActive",bad[i]);
            CampaignTestRun("jarCampaignSummary","");
            assert(focused==pause && !MissionTestVisible("campRules"));
        }
        Set("ui_jarRemixActive","524287:2147483647:1");
        UI_JAR_Refresh();
        assert(MissionTestVisible("campRules"));
        assert(MissionTestVisible("campControl")==host);
        CampaignTestRun("jarCampaignSummary","");
        menuDef_t *page = focused;
        assert(!strcmp(page->window.name,"jarMPCampaignSummary"));
        const char *heading = Menu_FindItemByName(page,"jarSubtitle")->text;
        assert(strstr(heading,"2147483647") && strstr(heading,"Per event") && strstr(heading,"19 of 19"));
        for (int i=0; i<page->itemCount; ++i)
            if (page->items[i]->action && (page->items[i]->window.flags & WINDOW_VISIBLE))
                assert(!strcmp(page->items[i]->window.name,"back"));
        // Delayed settings and menu actions cannot turn this view into a draft.
        const char *blocked[] = {"jarCampaignOptions","jarCampaignApply","jarCampaignConfirmRules",
                                 "jarCampaignControl","jarCampaignSave","jarCampaignRule","jarCampaignDisable"};
        for (int i=0; i<ARRAY_LEN(blocked); ++i) {
            CampaignTestRun(blocked[i],"weapons");
            assert(focused==page && commands==before);
        }
        for (int k=0; k<=ARRAY_LEN(campaignRules); ++k) {
            int mask = k==ARRAY_LEN(campaignRules) ? JAR_CR_MASK : campaignRules[k].flag;
            if (mask==JAR_CR_WIDE) mask |= JAR_CR_WEAPONS;
            Set("ui_jarRemixActive",va("%d:0:0",mask));
            UI_JAR_Refresh();
            CampaignTestLayout();
            assert(strstr(Menu_FindItemByName(page,"jarSubtitle")->text,"Seed 0   /   Fixed"));
            for (int n=0; n<ARRAY_LEN(campaignRules); ++n) {
                const itemDef_t *item=Menu_FindItemByName(page,campaignRules[n].id);
                assert(item && (item->window.flags & WINDOW_VISIBLE) && !item->action);
                assert(!strcmp(item->text,(mask & campaignRules[n].flag) ? "On" : "Off"));
            }
        }
        CampaignTestRun("jarCampaignBack","");
        assert(focused==pause);
        CampaignTestRun("jarCampaignSummary","");
        assert(focused==page);
        Set("ui_jarRemixActive","");
        UI_JAR_Refresh();
        assert(focused==pause && commands==before);
    }
    assert(JAR_CR_Same(&campaign.rules,&selected) && JAR_CR_Same(&campaign.draft,&draft));
}

static void CampaignTestReview(void) {
    const int before = commands;
    CampaignTestRun("jarCampaignApply","");
    assert(commands == before && campaign.confirm == CAMP_CONFIRM_RULES);
    assert(MissionTestVisible("confirmRules") && !MissionTestVisible("disableRules"));
    const char *warning = Menu_FindItemByName(focused,"ruleHint")->text;
    assert(strstr(warning,"mission for everyone") && strstr(warning,"replace the automatic save"));
    assert(strstr(campaign.status,"Manual slots stay intact"));
}

static void CampaignTestRestartRules(menuDef_t *pause, jarCampaignMenu_t *row) {
    assert(focused == pause && row->host && row->serial == 73);
    const jarCampaignRandom_t original = campaign.rules;
    const qboolean enabled = campaign.enabled;
    int before = commands;
    Set("ui_jarRemixActive","");
    CampaignTestRun("jarCampaignControl","");
    menuDef_t *control = focused;
    const char *blocked[] = {"","8","16","23","28","31","32","024","24a"};
    for (int i=0; i<ARRAY_LEN(blocked); ++i) {
        Set("ui_jarCampaignActions",blocked[i]);
        CampaignTestRun("jarCampaignOptions","");
        assert(focused == control && !MissionTestVisible("options") && commands == before);
    }
    Set("ui_jarCampaignActions","24");
    Set("ui_jarRemixActive","31:bogus:0");
    CampaignTestRun("jarCampaignOptions","");
    assert(focused == control && !MissionTestVisible("options"));
    Set("ui_jarRemixActive","");
    Set("ui_jarCampaignActions","27");
    UI_JAR_Refresh();
    CampaignTestLayout();
    assert(MissionTestVisible("options") && MissionTestVisible("mission") &&
           MissionTestVisible("skip") && MissionTestVisible("defaults"));
    CampaignTestRun("jarCampaignMission","");
    assert(campaign.confirm == 5);
    CampaignTestRun("jarCampaignOptions","");
    menuDef_t *editor = focused;
    assert(!strcmp(editor->window.name,"jarMPCampaignRemix") && !campaign.confirm);
    assert(!campaign.draft.flags && !strcmp(V("ui_jarRemixSeed"),"1"));
    const itemDef_t *seedEditor = Menu_FindItemByName(editor,"seed");
    assert(seedEditor && seedEditor->textscale >= .9f && seedEditor->typeData.edit->maxChars == 11);
    // Label, the extra digit for rejecting overflow, caret, text gap and padding.
    assert(MissionWidth("Seed   21474836470_",seedEditor->textscale)+28 <= seedEditor->window.rectClient.w);
    assert(Menu_FindItemByName(editor,"mode")->textscale >= .9f);
    CampaignTestRun("jarCampaignConfirmRules","");
    assert(!campaign.confirm && commands == before);
    // A malformed seed or unsupported mixed pool must never disable the rules.
    const char *bad[] = {"","-1","1;quit","2147483648","10000000000"};
    for (int i=0; i<ARRAY_LEN(bad); ++i) {
        Set("ui_jarRemixSeed",bad[i]);
        CampaignTestRun("jarCampaignApply","");
        CampaignTestRun("jarCampaignConfirmRules","");
        assert(*campaign.status && !campaign.confirm && commands == before);
    }
    Set("ui_jarRemixSeed","16777217");
    UI_JAR_Refresh();
    assert(!*campaign.status && !campaign.confirm && commands == before);
    CampaignTestRun("jarCampaignRule","wide");
    CampaignTestRun("jarCampaignApply","");
    assert(strstr(campaign.status,"pickup") && !campaign.confirm);
    CampaignTestRun("jarCampaignDisable","");
    CampaignTestRun("jarCampaignTab","soundRules");
    CampaignTestRun("jarCampaignRule","sfx");
    CampaignTestReview();
    CampaignTestRun("jarCampaignApply",""); // Double-clicking Review cannot confirm.
    assert(!campaign.confirm && commands == before);
    CampaignTestReview();
    Set("ui_jarRemixSeed","73");
    CampaignTestRun("jarCampaignConfirmRules",""); // Before the next paint.
    assert(!campaign.confirm && commands == before);
    CampaignTestReview();
    Set("ui_jarRemixSeed","74");
    UI_JAR_Refresh();
    assert(!campaign.confirm && !MissionTestVisible("confirmRules"));
    CampaignTestReview();
    CampaignTestRun("jarCampaignRule","mode");
    assert(!campaign.confirm);
    CampaignTestReview();
    CampaignTestRun("jarCampaignRule","barks");
    CampaignTestRun("jarCampaignConfirmRules","");
    assert(!campaign.confirm && commands == before);
    CampaignTestReview();
    clockMs += 6001;
    CampaignTestRun("jarCampaignConfirmRules","");
    assert(!campaign.confirm && commands == before);
    CampaignTestReview();
    CampaignTestRun("jarCampaignConfirmRules","");
    ++before;
    assert(commands == before && focused == pause);
    assert(!strcmp(command,"cmd jar_campaign_restart 73 4352:74:1\n") && !*V("ui_jarRemixActive"));

    Set("ui_jarCampaignActions","24");
    Set("ui_jarRemixActive","524287:2147483647:1");
    CampaignTestRun("jarCampaignControl","");
    assert(strstr(Menu_FindItemByName(focused,"notice")->text,"2147483647"));
    CampaignTestRun("jarCampaignOptions","");
    assert(campaign.draft.flags == JAR_CR_MASK && campaign.draft.mode && !strcmp(V("ui_jarRemixSeed"),"2147483647"));
    CampaignTestRun("jarCampaignDisable","");
    assert(!campaign.draft.flags && strstr(Menu_FindItemByName(focused,"jarTitle")->text,"OFF"));
    CampaignTestReview();
    CampaignTestRun("jarCampaignBack","");
    assert(focused == control && !campaign.confirm && commands == before);
    CampaignTestRun("jarCampaignOptions","");
    assert(campaign.draft.flags == JAR_CR_MASK);
    CampaignTestReview();
    CampaignTestRun("jarCampaignConfirmRules","");
    ++before;
    assert(commands == before && focused == pause);
    assert(!strcmp(command,"cmd jar_campaign_restart 73 524287:2147483647:1\n"));
    CampaignTestRun("jarCampaignControl","");
    CampaignTestRun("jarCampaignOptions","");
    CampaignTestRun("jarCampaignDisable","");
    Set("ui_jarRemixSeed","2147483648");
    CampaignTestRun("jarCampaignApply","");
    assert(!campaign.confirm && commands == before && *campaign.status);
    Set("ui_jarRemixSeed","73");
    CampaignTestReview();
    CampaignTestRun("jarCampaignConfirmRules","");
    ++before;
    assert(commands == before && focused == pause && !strcmp(command,"cmd jar_campaign_restart 73 0:0:0\n"));

    // Substitute, lost capabilities, changed server rules or a new row all
    // invalidate the old confirmation, even before a frame is rendered.
    const char *revoked[] = {"28","8","16"};
    for (int i=0; i<6; ++i) {
        Set("ui_jarCampaignActions","24");
        Set("ui_jarRemixActive","31:73:0");
        CampaignTestRun("jarCampaignControl","");
        CampaignTestRun("jarCampaignOptions","");
        CampaignTestReview();
        if (i<3) Set("ui_jarCampaignActions",revoked[i]);
        else if (i==3) Set("ui_jarRemixActive","31:74:0");
        else {
            jarCampaignMenu_t changed = *row;
            if (i==4) ++changed.serial;
            else changed.host = 0;
            char wire[JAR_CM_ROW_BYTES];
            assert(JAR_CM_Format(wire,sizeof(wire),&changed));
            Set("ui_jarMission",wire);
        }
        if (i%2) UI_JAR_Refresh();
        CampaignTestRun("jarCampaignConfirmRules","");
        assert(focused == pause && !campaign.confirm && commands == before);
        MissionTestRow(row);
    }
    assert(campaign.enabled == enabled && JAR_CR_Same(&original,&campaign.rules));
    // Disconnect with a pending review, then reuse the same page for a
    // new campaign. It must require a category and have no restart actions.
    CampaignTestRun("jarCampaignControl","");
    CampaignTestRun("jarCampaignOptions","");
    CampaignTestReview();
    connection = CA_DISCONNECTED;
    CampaignTestRun("jarCampaignConfirmRules","");
    assert(commands == before && !campaign.confirm);
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignHost","");
    CampaignTestRun("jarCampaignOptions","");
    assert(focused == editor && !campaign.draft.flags);
    assert(!MissionTestVisible("confirmRules") && !MissionTestVisible("disableRules"));
    assert(!strcmp(Menu_FindItemByName(focused,"apply")->text,"Enable and return"));
    CampaignTestRun("jarCampaignApply","");
    assert(commands == before && !campaign.confirm && strstr(campaign.status,"category"));
    connection = CA_ACTIVE;
    focused = pause;
    Set("ui_jarRemixActive","");
    MissionTestRow(row);
}

static void CampaignTestLive(menuDef_t *pause, jarCampaignMenu_t row) {
    const int before = commands;
    assert(focused == pause && row.host && row.serial == 73);
    Run("jarQuickDisplay","");
    assert(focused == Menus_FindByName("jarMPDisplay"));
    Run("jarBack","");
    assert(focused == pause);
    Run("jarCampaignQuick","");
    assert(focused == pause && commands == before);
    Set("ui_jarCampaignActions","0");
    Set("ui_jarRemixActive","");
    Set("ui_jarRemixTarget","0:0:0");
    Set("ui_jarRemixEdit","1");
    UI_JAR_Refresh();
    assert(MissionTestVisible("campRules") && MissionTestVisible("editRules"));
    itemDef_t *quick=Menu_FindItemByName(pause,"quickDisplay");
    quick->window.flags|=WINDOW_HASFOCUS;
    UI_JAR_Refresh();
    assert(MissionTestVisible("partyHint") && strstr(Menu_FindItemByName(pause,"partyHint")->text,"resolution"));
    quick->window.flags&=~WINDOW_HASFOCUS;
    CampaignTestRun("jarCampaignOptions","");
    assert(campaign.live && campaign.direct && !campaign.draft.flags);
    assert(MissionTestVisible("liveApply") && !MissionTestVisible("restartRules"));
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"CURRENT"));
    Set("ui_jarRemixMovementMap","0");
    CampaignTestRun("jarCampaignTab","moveRules");
    assert(strstr(Menu_FindItemByName(focused,"timing")->text,"INACTIVE"));
    Set("ui_jarRemixMovementMap","1");
    UI_JAR_Refresh();
    assert(strstr(Menu_FindItemByName(focused,"timing")->text,"LIVE"));
    Set("ui_jarRemixMovementMap","");
    CampaignTestRun("jarCampaignTab","worldRules");
    CampaignTestRun("jarCampaignRule","ammo");
    CampaignTestRun("jarCampaignTab","viewRules");
    CampaignTestRun("jarCampaignRule","brightness");
    // A scheduled checkpoint temporarily clears the host edit bit without
    // changing the serial or accepted target. Keep the draft local.
    menuDef_t *editor = focused;
    Set("ui_jarRemixPrivate","0");
    Set("ui_jarRemixSeed","73");
    Set("ui_jarCampaignActions","24");
    CampaignTestRun("jarCampaignReview","");
    assert(campaign.confirm == CAMP_CONFIRM_RULES);
    Set("ui_jarRemixEdit","0");
    CampaignTestRun("jarCampaignConfirmRules","");
    assert(focused == editor && !campaign.confirm && commands == before);
    assert(!MissionTestVisible("restartRules") && !MissionTestVisible("confirmRules"));
    assert(Menu_FindItemByName(focused,"liveApply")->disabled);
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"busy"));
    CampaignTestRun("jarCampaignLive","");
    CampaignTestRun("jarCampaignReview","");
    assert(commands == before && !campaign.request && !campaign.confirm && focused == editor);
    Set("ui_jarRemixEdit","1");
    UI_JAR_Refresh();
    assert(focused == editor && campaign.draft.flags == 8194 && !campaign.confirm);
    assert(campaign.draft.seed == 73 && !Menu_FindItemByName(focused,"liveApply")->disabled);
    assert(MissionTestVisible("restartRules") && !MissionTestVisible("confirmRules"));
    Set("ui_jarCampaignActions","0");
    Set("ui_jarRemixSeed","2147483648");
    CampaignTestRun("jarCampaignLive","");
    assert(commands == before && !campaign.request && strstr(campaign.status,"Enter a seed"));
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"CHECK SEED"));
    Set("ui_jarRemixSeed","10000000000");
    UI_JAR_Refresh();
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"Enter a seed"));
    Set("ui_jarRemixSeed","16777217");
    UI_JAR_Refresh();
    assert(!*campaign.status && commands == before && !campaign.request);
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"PENDING"));
    assert(!strstr(Menu_FindItemByName(focused,"campNote")->text,"Enter a seed"));
    CampaignTestRun("jarCampaignLive","");
    assert(campaign.request == 73 && !strcmp(command,"cmd jar_campaign_apply 73 8194:16777217:0\n"));
    assert(Menu_FindItemByName(focused,"seed")->disabled);
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"SENDING"));
    CampaignTestRun("jarCampaignLive","");
    assert(commands == before+1 && !*V("ui_jarRemixActive"));
    ++row.serial;
    Set("ui_jarRemixTarget","8194:16777217:0");
    Set("ui_jarRemixResult","73 1");
    MissionTestRow(&row);
    UI_JAR_Refresh();
    assert(!campaign.request && campaign.serial == 74 && strstr(campaign.status,"Applied"));
    itemDef_t *sound=Menu_FindItemByName(focused,"soundRules");
    sound->window.flags|=WINDOW_HASFOCUS;
    UI_JAR_Refresh();
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"Applied"));
    assert(!Menu_FindItemByName(focused,"seed")->disabled);
    assert(!strcmp(Menu_FindItemByName(focused,"liveApply")->text,"Applied"));
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"APPLIED"));
    Set("ui_jarRemixSeed","16777218");
    UI_JAR_Refresh();
    assert(!*campaign.status && !campaign.acknowledged && campaign.current.seed == 16777217);
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"next map"));
    sound->window.flags&=~WINDOW_HASFOCUS;
    assert(!strcmp(Menu_FindItemByName(focused,"liveApply")->text,"Apply changes"));
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"PENDING"));
    Set("ui_jarRemixSeed","16777217");
    CampaignTestRun("jarCampaignLive","");
    assert(campaign.acknowledged && commands == before+1);
    CampaignTestRun("jarCampaignDisable","");
    assert(!strcmp(Menu_FindItemByName(focused,"draftState")->text,"PENDING"));
    CampaignTestRun("jarCampaignBack","");
    assert(focused == pause);
    // A real loss of authority, changed rules or a new mission invalidates
    // the draft even if it happens while waiting on a save.
    for (int i=0; i<8; ++i) {
        MissionTestRow(&row);
        Set("ui_jarCampaignRetry","");
        Set("ui_jarCampaignActions","24");
        Set("ui_jarRemixPrivate","0");
        Set("ui_jarRemixTarget","8194:16777217:0");
        Set("ui_jarRemixEdit","1");
        CampaignTestRun("jarCampaignOptions","");
        assert(focused == editor);
        Set("ui_jarRemixEdit","0");
        UI_JAR_Refresh();
        assert(focused == editor && Menu_FindItemByName(editor,"liveApply")->disabled);
        jarCampaignMenu_t changed = row;
        if (i==0) ++changed.serial;
        if (i==1) changed.host = 0;
        MissionTestRow(&changed);
        if (i==2) Set("ui_jarRemixTarget","8194:73:0");
        if (i==3) Set("ui_jarRemixTarget","");
        if (i==4) Set("ui_jarCampaignActions","28");
        if (i==5) Set("ui_jarCampaignRetry","2");
        if (i==6) Set("ui_jarRemixPrivate","1");
        if (i==7) Set("ui_jarRemixEdit","");
        CampaignTestRun("jarCampaignLive","");
        assert(focused == pause && !campaign.request && commands == before+1);
    }
    row.host = 0;
    MissionTestRow(&row);
    Set("ui_jarCampaignActions","0");
    Set("ui_jarRemixPrivate","0");
    Set("ui_jarRemixEdit","0");
    CampaignTestRun("jarCampaignOptions","");
    assert(focused == pause && !MissionTestVisible("editRules"));
    CampaignTestRun("jarCampaignSummary","");
    assert(MissionTestVisible("compare"));
    assert(strstr(Menu_FindItemByName(focused,"change")->text,"Only the co-op host"));
    Set("ui_jarRemixMovementMap","0");
    UI_JAR_Refresh();
    assert(strstr(Menu_FindItemByName(focused,"moveRules")->text,"Inactive here"));
    Set("ui_jarRemixMovementMap","");
    assert(!strcmp(Menu_FindItemByName(focused,"ammo")->text,"Off"));
    assert(!strcmp(Menu_FindItemByName(focused,"brightness")->text,"On"));
    CampaignTestRun("jarCampaignCompare","");
    assert(!strcmp(Menu_FindItemByName(focused,"ammo")->text,"On"));
    CampaignTestRun("jarCampaignLive","");
    CampaignTestRun("jarCampaignBack","");
    assert(focused == pause && commands == before+1);
    row.host = 1;
    row.serial = 73;
    MissionTestRow(&row);
    Set("ui_jarRemixTarget","");
    Set("ui_jarRemixEdit","");
    Set("ui_jarRemixResult","");
}

static void TestCampaignFront(menuDef_t *pause) {
    const uiImport_t original = imports;
    const int previousClock = clockMs, previousCatcher = catcher;
    int before = commands;
    connection = CA_DISCONNECTED;
    imports.R_Font_StrLenPixels = MissionTestWidth;
    imports.R_RegisterShaderNoMip = MissionTestShader;
    Set("ui_jarManagerPort","0");
    Set("ui_jarCampaignParty","default");
    Set("ui_jarCampaignPort","29070");
    Set("ui_jarCampaignPlayers","2"); // Ignore the old archived limit.
    CampaignTestRun("jarCampaign","");
    assert(!strcmp(focused->window.name,"jarMPCampaign") && campaignIndexes==1);
    assert(MissionTestVisible("continue") && MissionTestVisible("manager"));
    assert(strstr(campaign.autosave,"Jungle") && strstr(campaign.autosave,"1 map complete"));
    CampaignTestRun("jarCampaignParties","");
    assert(!strcmp(focused->window.name,"jarMPCampaignParties"));
    Set("ui_jarPartyEdit","bad;quit");
    CampaignTestRun("jarCampaignParty","use");
    assert(*campaign.status && campaignIndexes==1 && commands==before);
    Set("ui_jarPartyEdit","Second_Party");
    CampaignTestRun("jarCampaignParty","use");
    assert(!strcmp(campaign.party,"second_party") && !strcmp(campaign.recent[1],"default"));
    assert(MissionTestVisible("continue") && !*campaign.slots[2].raw);
    assert(Menu_FindItemByName(focused,"continue")->disabled);
    CampaignTestRun("jarCampaignNew","");
    assert(!strcmp(command,"jar_manager_campaign yavin1 29070 1 second_party 0 0\n"));
    CampaignTestRun("jarCampaignNew","");
    assert(commands==before+1);
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignParties","");
    CampaignTestRun("jarCampaignParty","1");
    assert(!strcmp(campaign.party,"default") && MissionTestVisible("continue"));
    assert(!Menu_FindItemByName(focused,"continue")->disabled);
    before = commands;
    CampaignTestRun("jarCampaignNew","");
    assert(campaign.confirm==1 && commands==before);
    clockMs += 6001;
    CampaignTestRun("jarCampaignNew","");
    assert(commands==before);
    campaignTestAuto[0] = 0;
    CampaignTestRun("jarCampaignNew","");
    assert(!campaign.confirm && commands==before && MissionTestVisible("continue"));
    assert(Menu_FindItemByName(focused,"continue")->disabled);
    CampaignTestRun("jarCampaignNew","");
    assert(campaign.confirm==1 && commands==before);
    Q_strncpyz(campaignTestAuto,"academy1 2 2",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignNew","");
    assert(!campaign.confirm && commands==before);
    CampaignTestRun("jarCampaignNew","");
    CampaignTestRun("jarCampaignNew","");
    assert(commands==before+1 && !strcmp(command,"jar_manager_campaign yavin1 29070 1 default 0 0\n"));
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignContinue","");
    assert(!strcmp(command,"jar_manager_campaign academy1 29070 1 default 1 0\n"));
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignSlots","");
    assert(!strcmp(focused->window.name,"jarMPCampaignSlots"));
    before = commands;
    for (int n=5; n<=9; ++n) {
        CampaignTestRun("jarCampaignSlot",va("%d",n));
        assert(!MissionTestVisible("accept"));
        CampaignTestRun("jarCampaignAccept","");
        assert(commands==before);
    }
    CampaignTestRun("jarCampaignSlot","2");
    CampaignTestRun("jarCampaignAccept","");
    assert(!strcmp(command,"jar_manager_campaign hoth2 29070 1 default 1 2\n"));
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignHost","");
    assert(!Menu_FindItemByName(focused,"seats2") && MissionTestVisible("dropIn"));
    assert(!campaign.enabled && MissionTestVisible("remix") && MissionTestVisible("options"));
    Set("ui_jarCampaignPort","71234");
    before = commands;
    CampaignTestRun("jarCampaignContinue","");
    assert(commands==before && *campaign.status);
    Set("ui_jarCampaignPort","31234");
    CampaignTestRun("jarCampaignNew","");
    assert(commands==before && campaign.confirm==1);
    CampaignTestRun("jarCampaignNew","");
    assert(!strcmp(command,"jar_manager_campaign yavin1 31234 4 default 0 0\n"));
    CampaignTestCustomRules();
    // Show the selected journal's rules even if the current draft is off.
    Q_strncpyz(campaignTestAuto,"academy1 2 2 524287:2147483647:1",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignHost","");
    assert(!campaign.enabled && strstr(Menu_FindItemByName(focused,"dropIn")->text,"Only New campaign"));
    const itemDef_t *checkpoint = Menu_FindItemByName(focused,"checkpoint");
    assert(!strcmp(checkpoint->text,"Autosave   /   Welcome to the Academy   /   Seed 2147483647   /   Per event"));
    // The pending New campaign and saved seeds can differ. Keep the two
    // captions distinct and fit every mission title at the longest seed.
    CampaignTestRun("jarCampaignToggle","");
    for (int id=0; id<JAR_CP_COUNT; ++id) {
        Set("ui_jarCampaignSlot0",va("%s 2 2 524287:2147483647:1",JAR_CP_MapName(id)));
        CampaignSummaries();
        UI_JAR_Refresh();
        CampaignTestLayout();
        assert(strstr(Menu_FindItemByName(focused,"dropIn")->text,"New campaign   /   Seed 1   /   Fixed"));
        assert(!strcmp(checkpoint->text,va("Autosave   /   %s   /   Seed 2147483647   /   Per event",JAR_CP_Title(id))));
    }
    CampaignTestRun("jarCampaignToggle","");
    CampaignTestRun("jarCampaignSlots","");
    CampaignTestRun("jarCampaignSlot","0");
    assert(campaign.slots[0].random.flags==JAR_CR_MASK);
    assert(strstr(Menu_FindItemByName(focused,"autohint")->text,"Seed 2147483647"));
    CampaignTestRun("jarCampaignSlot","2");
    assert(!strstr(Menu_FindItemByName(focused,"autohint")->text,"Seed"));
    CampaignTestRun("jarCampaignSlot","0");
    // The map was generated with one set of rules. Display the host's
    // saved selection even if either side of the edit is explicitly Off.
    Q_strncpyz(campaignTestAuto,"academy1 2 2 0:0:0/418049:73:0",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignRefresh","");
    assert(strstr(campaign.hostSave,"Seed 73") && strstr(campaign.hostSave,"Fixed"));
    assert(strstr(Menu_FindItemByName(focused,"autohint")->text,"Seed 73"));
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"off"));
    Q_strncpyz(campaignTestAuto,"academy1 2 2 524287:2147483647:1/0:0:0",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignRefresh","");
    assert(strstr(campaign.autosave,"Randomizer off") && !strstr(campaign.autosave,"Seed"));
    assert(strstr(Menu_FindItemByName(focused,"autohint")->text,"Randomizer off"));
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"2147483647"));
    Q_strncpyz(campaignTestAuto,"academy1 2 2 524287:2147483646:0/524287:2147483647:1",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignRefresh","");
    assert(strstr(Menu_FindItemByName(focused,"autohint")->text,"Seed 2147483647"));
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"2147483646"));
    CampaignTestRun("jarCampaignSlot","2");
    assert(!*Menu_FindItemByName(focused,"campNote")->text);
    CampaignTestRun("jarCampaignSlot","0");
    // Changing only the saved target invalidates the previous selection.
    before = commands;
    Q_strncpyz(campaignTestAuto,"academy1 2 2 524287:2147483646:0/524287:99:1",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before && !campaign.confirm);
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"save changed"));
    assert(strstr(Menu_FindItemByName(focused,"autohint")->text,"Seed 99"));
    Q_strncpyz(campaignTestAuto,"academy1 2 2 524287:2147483647:1",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignRefresh","");
    // Changing only the seed invalidates the previous confirmation.
    before = commands;
    Q_strncpyz(campaignTestAuto,"academy1 2 2 524287:0:0",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before && *campaign.status && !campaign.confirm);
    assert(strstr(Menu_FindItemByName(focused,"autohint")->text,"Seed 0"));
    CampaignTestRun("jarCampaignAccept","");
    assert(!strcmp(command,"jar_manager_campaign academy1 31234 4 default 1 0\n"));
    Q_strncpyz(campaignTestAuto,"academy1 2 2",sizeof(campaignTestAuto));
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignHost","");
    CampaignTestRun("jarCampaignToggle","");
    assert(campaign.enabled && campaign.rules.flags == JAR_CR_DEFAULT);
    assert(!strcmp(Menu_FindItemByName(focused,"activeGroups")->text,
        "Active groups   /   World (5)   /   Changes begin after training"));
    CampaignTestLayout();
    CampaignTestRun("jarCampaignOptions","");
    assert(!strcmp(focused->window.name,"jarMPCampaignRemix"));
    CampaignTestRun("jarCampaignRule","mode");
    Set("ui_jarRemixSeed","73");
    CampaignTestRun("jarCampaignBack","");
    assert(campaign.rules.seed == 1 && campaign.rules.mode == 0 && campaign.enabled);
    CampaignTestRun("jarCampaignOptions","");
    assert(!strcmp(V("ui_jarRemixSeed"),"1"));
    CampaignTestRun("jarCampaignPreset","off");
    assert(!campaign.draft.flags);
    CampaignTestRun("jarCampaignApply","");
    assert(*campaign.status && !strcmp(focused->window.name,"jarMPCampaignRemix"));
    CampaignTestRun("jarCampaignPreset","pickups");
    assert(campaign.draft.flags == JAR_CR_PICKUPS);
    Set("ui_jarRemixSeed","2147483648");
    CampaignTestRun("jarCampaignApply","");
    assert(strstr(campaign.status,"Enter a seed"));
    Set("ui_jarRemixSeed","0");
    UI_JAR_Refresh();
    assert(!*campaign.status && !strcmp(focused->window.name,"jarMPCampaignRemix"));
    CampaignTestRun("jarCampaignPreset","off");
    CampaignTestRun("jarCampaignRule","wide");
    CampaignTestRun("jarCampaignApply","");
    assert(*campaign.status && !strcmp(focused->window.name,"jarMPCampaignRemix"));
    CampaignTestRun("jarCampaignPreset","off");
    Set("ui_jarRemixSeed","16777217");
    for (int page=0; page<ARRAY_LEN(campaignRuleTabs); ++page) {
        const int mask = campaignRuleTabs[page].mask;
        const int base = campaign.draft.flags;
        CampaignTestRun("jarCampaignTab",campaignRuleTabs[page].id);
        assert(MissionTestVisible("pickupRules")==(!page));
        assert(!strcmp(V("ui_jarRemixSeed"),"16777217"));
        int count=0;
        for (int i=0; i<ARRAY_LEN(campaignRules); ++i) {
            const int previous = campaign.draft.flags, flag = campaignRules[i].flag;
            assert(MissionTestVisible(campaignRules[i].id)==!!(flag & mask));
            if (flag & mask) ++count;
            CampaignTestRun("jarCampaignRule",campaignRules[i].id);
            assert((previous^campaign.draft.flags)==(flag & mask));
        }
        assert(count > 0 && count <= ARRAY_LEN(campaign.labels));
        assert(campaign.draft.flags == (base | mask));
        CampaignTestRun("jarCampaignPreset","off");
        assert(campaign.draft.flags == base);
        CampaignTestRun("jarCampaignPreset","on");
        assert(campaign.draft.flags == (base | mask));
    }
    assert(campaign.draft.flags == JAR_CR_MASK);
    CampaignTestRun("jarCampaignRule","mode");
    before = commands;
    const itemDef_t *seed = Menu_FindItemByName(focused,"seed");
    assert(seed->type == ITEM_TYPE_NUMERICFIELD && seed->typeData.edit->maxChars == 11);
    const char *badSeeds[] = {"2147483648","1;quit","","10000000000","00000000001"};
    for (int i=0; i<ARRAY_LEN(badSeeds); ++i) {
        Set("ui_jarRemixSeed",badSeeds[i]);
        CampaignTestRun("jarCampaignApply","");
        assert(!strcmp(focused->window.name,"jarMPCampaignRemix") && *campaign.status &&
               commands==before && campaign.rules.seed==1);
    }
    Set("ui_jarRemixSeed","2147483647");
    CampaignTestRun("jarCampaignApply","");
    assert(!strcmp(focused->window.name,"jarMPCampaignHost") && campaign.enabled);
    assert(strstr(Menu_FindItemByName(focused,"dropIn")->text,"2147483647"));
    assert(!strcmp(Menu_FindItemByName(focused,"activeGroups")->text,
        "Active groups   /   World (8)   /   Sound (5)   /   View (4)   /   Movement (2)"));
    const rectDef_t groups = Menu_FindItemByName(focused,"activeGroups")->window.rect;
    const rectDef_t summary = Menu_FindItemByName(focused,"dropIn")->window.rect;
    assert(summary.y+summary.h <= groups.y &&
           groups.y+groups.h <= checkpoint->window.rect.y &&
           checkpoint->window.rect.y+checkpoint->window.rect.h <= Menu_FindItemByName(focused,"new")->window.rect.y);
    CampaignTestRun("jarCampaignNew","");
    assert(campaign.confirm==1 && commands==before);
    CampaignTestRun("jarCampaignToggle","");
    assert(!campaign.enabled && !campaign.confirm);
    CampaignTestRun("jarCampaignToggle","");
    CampaignTestRun("jarCampaignNew","");
    assert(campaign.confirm==1 && commands==before);
    CampaignTestRun("jarCampaignNew","");
    assert(!strcmp(command,"jar_manager_campaign yavin1 31234 4 default 0 0 524287:2147483647:1\n"));
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignHost","");
    assert(!campaign.enabled);
    CampaignTestRun("jarCampaignToggle","");
    CampaignTestRun("jarCampaignSlots","");
    CampaignTestRun("jarCampaignSlot","2");
    CampaignTestRun("jarCampaignAccept","");
    assert(!strcmp(command,"jar_manager_campaign hoth2 31234 4 default 1 2\n"));
    CampaignTestRun("jarCampaign","");
    Set("ui_jarManagerPort","31234");
    before = commands;
    CampaignTestRun("jarCampaignContinue","");
    assert(commands==before && MissionTestVisible("manager"));
    Set("ui_jarManagerPort","0");
    // A detached controller can use either campaign page to return to the
    // server without changing the independent Sandbox hosting preference.
    Set("ui_jarHostPort","31070");
    for (int host=0; host<2; ++host) {
        if (host) CampaignTestRun("jarCampaignHost","");
        menuDef_t *origin=focused;
        assert(MissionTestVisible("manager"));
        CampaignTestRun("jarManager","");
        assert(focused==Menus_FindByName("jarMPManager"));
        assert(MissionTestVisible("port") && MissionTestVisible("rejoin"));
        assert(!MissionTestVisible("listen") && !MissionTestVisible("sleep"));
        assert(!strcmp(Menu_FindItemByName(focused,"port")->cvar,"ui_jarCampaignPort"));
        CampaignTestRun("jarManagerAttach","");
        assert(!strcmp(command,"jar_manager_attach 31234\n") && !strcmp(V("ui_jarHostPort"),"31070"));
        CampaignTestRun("jarManagerBack","");
        assert(focused==origin);
        if (host) CampaignTestRun("jarCampaignBack","");
    }
    assert(commands==before+2);
    before=commands;
    for (int source=0; source<2; ++source) {
        CampaignTestRun("jarCampaign","");
        CampaignTestRun("jarCampaignJoin","");
        CampaignTestRun("jarCampaignBrowser",source?"internet":"lan");
        assert(!strcmp(focused->window.name,"joinserver") && atoi(V("ui_netSource"))==source);
    }
    CampaignTestRun("jarCampaign","");
    CampaignTestRun("jarCampaignJoin","");
    Set("ui_jarJoinAddress","test.invalid;quit");
    CampaignTestRun("jarCampaignConnect","");
    assert(commands==before && *campaign.status);
    Set("ui_jarJoinAddress","192.0.2.13:31321");
    CampaignTestRun("jarCampaignConnect","");
    assert(!strcmp(command,"connect 192.0.2.13:31321\n"));

    // Only an active controller can inspect or change the current party.
    connection = CA_ACTIVE;
    focused = pause;
    catcher = KEYCATCH_UI;
    jarCampaignMenu_t row={0};
    assert(JAR_CP_New(&row.progress));
    row.serial=72; row.pending=-1;
    MissionTestRow(&row);
    assert(!MissionTestVisible("campControl"));
    before=commands;
    CampaignTestRun("jarCampaignControl","");
    CampaignTestRun("jarCampaignDefaults","");
    CampaignTestRun("jarCampaignSkip","");
    assert(focused==pause && commands==before);
    row.host=1;
    MissionTestRow(&row);
    CampaignTestLayout();
    assert(MissionTestVisible("campControl") && MissionTestVisible("missions") && MissionTestVisible("jarLoadout"));
    Set("ui_jarCampaignActions","0");
    CampaignTestRun("jarCampaignControl","");
    assert(!MissionTestVisible("skip") && !MissionTestVisible("defaults") && MissionTestVisible("empty"));
    CampaignTestRun("jarCampaignSkip","");
    assert(commands==before);
    Set("ui_jarPartyRoles","61"); // Host down, guest leading.
    // A failed checkpoint stops the rescue timer. Do not offer a save
    // or tell the host to wait for a regroup that cannot happen.
    Set("ui_jarCampaignRetry","2");
    UI_JAR_Refresh();
    CampaignTestLayout();
    assert(!MissionTestVisible("save") && MissionTestVisible("load"));
    assert(!strcmp(Menu_FindItemByName(focused,"checkpoints")->text,"Retries paused. Load another save."));
    CampaignTestRun("jarCampaignSave","");
    assert(commands==before);
    Set("ui_jarCampaignActions","8");
    UI_JAR_Refresh();
    CampaignTestLayout();
    assert(MissionTestVisible("mission") && strstr(Menu_FindItemByName(focused,"checkpoints")->text,"restart"));
    Set("ui_jarCampaignRetry","3");
    UI_JAR_Refresh();
    assert(!MissionTestVisible("save") && strstr(Menu_FindItemByName(focused,"checkpoints")->text,"automatic"));
    Set("ui_jarCampaignActions","0");
    Set("ui_jarCampaignRetry","");
    UI_JAR_Refresh();
    CampaignTestLayout();
    assert(strstr(Menu_FindItemByName(focused,"checkpoints")->text,"Revive"));
    assert(MissionTestVisible("load") && MissionTestVisible("restart"));
    CampaignTestRun("jarCampaignSave","");
    assert(!strcmp(command,"cmd jar_campaign_slots\n"));
    assert(!MissionTestVisible("accept") && !MissionTestVisible("slot1"));
    before=commands;
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before);
    CampaignTestReply();
    CampaignTestRun("jarCampaignSlot","1");
    assert(!MissionTestVisible("accept") && strstr(Menu_FindItemByName(focused,"campNote")->text,"regroup"));
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before && !campaign.confirm);
    Set("ui_jarPartyRoles","23");
    CampaignTestRun("jarCampaignSlot","0");
    assert(!strcmp(campaign.detail,"1 map   /   2 players"));
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before);
    CampaignTestRun("jarCampaignSlot","1");
    assert(!strcmp(campaign.detail,"4 maps   /   1 player"));
    assert(MissionTestVisible("accept") && !*Menu_FindItemByName(focused,"campNote")->text);
    CampaignTestRun("jarCampaignAccept","");
    assert(campaign.confirm==2 && commands==before);
    // The failure notice can arrive between clicks with both players standing.
    Set("ui_jarCampaignRetry","2");
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before && !campaign.confirm && !MissionTestVisible("accept"));
    assert(strstr(Menu_FindItemByName(focused,"campNote")->text,"Retries paused"));
    Set("ui_jarCampaignRetry","");
    CampaignTestRun("jarCampaignAccept","");
    assert(campaign.confirm==2 && commands==before);
    // A fourth player falls while the confirmation is open.
    Set("ui_jarPartyRoles","37143");
    UI_JAR_Refresh();
    CampaignTestLayout();
    assert(!campaign.confirm && !MissionTestVisible("accept"));
    Set("ui_jarPartyRoles","4375");
    CampaignTestRun("jarCampaignAccept","");
    assert(campaign.confirm==2 && commands==before);
    // A stale click may arrive before the next UI paint.
    Set("ui_jarPartyRoles","151");
    CampaignTestRun("jarCampaignAccept","");
    assert(!campaign.confirm && commands==before);
    Set("ui_jarPartyRoles","23");
    CampaignTestRun("jarCampaignAccept","");
    assert(campaign.confirm==2 && commands==before);
    Set("ui_jarCampaignSlot1","t1_danger 4 2");
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before && !campaign.confirm);
    CampaignTestRun("jarCampaignAccept","");
    CampaignTestRun("jarCampaignAccept","");
    assert(commands==before+2 && !strcmp(campaignSaved,"cmd jar_campaign_save 1\n"));
    // EXEC_INSERT prepends, so the last command queued runs first.
    assert(!strcmp(command,campaignSaved) && !campaign.ready);
    CampaignTestReply();
    Set("ui_jarCampaignSlot7","unavailable");
    CampaignSummaries();
    CampaignTestRun("jarCampaignSlot","7");
    before=commands;
    CampaignTestRun("jarCampaignAccept","");
    assert(campaign.confirm==2 && commands==before);
    assert(strstr(campaign.slots[7].label,"Unavailable"));
    CampaignTestRun("jarCampaignSlot","8");
    assert(!campaign.confirm);
    CampaignTestRun("jarCampaignAccept","");
    assert(!strcmp(campaignSaved,"cmd jar_campaign_save 8\n"));
    assert(!strcmp(command,campaignSaved) && !campaign.ready);
    Set("ui_jarPartyRoles","151");
    CampaignTestRun("jarCampaignBack","");
    Set("ui_jarCampaignRetry","2");
    CampaignTestRun("jarCampaignLoad","");
    CampaignTestReply();
    CampaignTestRun("jarCampaignSlot","1");
    assert(MissionTestVisible("accept") && !*Menu_FindItemByName(focused,"campNote")->text);
    before=commands;
    CampaignTestRun("jarCampaignAccept","");
    assert(campaign.confirm==3 && commands==before);
    row.host=0;
    MissionTestRow(&row);
    CampaignTestRun("jarCampaignAccept","");
    assert(focused==pause && commands==before);
    row.host=1;
    Set("ui_jarPartyRoles","61"); // Downed host, guest leading.
    MissionTestRow(&row);
    CampaignTestRun("jarCampaignControl","");
    CampaignTestRun("jarCampaignLoad","");
    CampaignTestReply();
    CampaignTestRun("jarCampaignSlot","1");
    CampaignTestRun("jarCampaignAccept","");
    // The host can stay connected while the guest leading the mission
    // leaves. A new party decision invalidates the old confirmation.
    before=commands;
    ++row.serial;
    Set("ui_jarPartyRoles","7");
    MissionTestRow(&row);
    CampaignTestRun("jarCampaignAccept","");
    assert(focused==pause && !campaign.confirm && commands==before);
    Set("ui_jarPartyRoles","151");
    Set("ui_jarCampaignRetry","3");
    MissionTestRow(&row);
    CampaignTestRun("jarCampaignControl","");
    CampaignTestRun("jarCampaignLoad","");
    CampaignTestReply();
    CampaignTestRun("jarCampaignSlot","1");
    CampaignTestRun("jarCampaignAccept","");
    // A non-leading guest leaving keeps the same host and decision.
    Set("ui_jarPartyRoles","7");
    UI_JAR_Refresh();
    assert(campaign.confirm==3 && MissionTestVisible("accept"));
    CampaignTestRun("jarCampaignAccept","");
    assert(!strcmp(command,"cmd jar_campaign_load 1\n") && focused==pause);
    Set("ui_jarCampaignRetry","");
    Set("ui_jarPartyRoles","23");
    CampaignTestRun("jarCampaignControl","");
    before=commands;
    CampaignTestRun("jarCampaignRestart","");
    assert(campaign.confirm==4 && commands==before);
    CampaignTestRun("jarCampaignRestart","");
    assert(!strcmp(command,"cmd jar_campaign_load 0\n"));
    before = commands;
    CampaignTestRun("jarCampaignControl","");
    assert(!MissionTestVisible("mission"));
    CampaignTestRun("jarCampaignMission","");
    assert(!campaign.confirm && commands==before);
    Set("ui_jarCampaignActions","8");
    UI_JAR_Refresh();
    assert(MissionTestVisible("mission"));
    CampaignTestRun("jarCampaignMission","");
    assert(campaign.confirm==5 && commands==before && strstr(campaign.status,"autosave"));
    clockMs += 6001;
    UI_JAR_Refresh();
    assert(!campaign.confirm);
    CampaignTestRun("jarCampaignMission","");
    Set("ui_jarCampaignActions","12"); // substitute cannot restart the party
    UI_JAR_Refresh();
    assert(!MissionTestVisible("mission") && !campaign.confirm);
    CampaignTestRun("jarCampaignMission","");
    assert(commands==before);
    Set("ui_jarCampaignActions","8");
    UI_JAR_Refresh();
    CampaignTestRun("jarCampaignMission","");
    assert(campaign.confirm==5 && commands==before);
    CampaignTestRun("jarCampaignMission","");
    assert(focused==pause && commands==before+1 && !strcmp(command,"cmd jar_campaign_restart\n"));
    CampaignTestSummary(pause,&row);
    CampaignTestRestartRules(pause,&row);
    CampaignTestLive(pause,row);
    Set("ui_jarCampaignActions","1");
    CampaignTestRun("jarCampaignControl","");
    assert(MissionTestVisible("skip") && !MissionTestVisible("defaults"));
    CampaignTestRun("jarCampaignSkip","");
    assert(!strcmp(command,"cmd jar_campaign_skip\n") && !focused);
    focused = pause;
    Set("ui_jarCampaignActions","2");
    CampaignTestRun("jarCampaignControl","");
    assert(MissionTestVisible("defaults") && !MissionTestVisible("skip"));
    CampaignTestRun("jarCampaignDefaults","");
    assert(!strcmp(command,"cmd jar_campaign_defaults\n") && !focused);
    imports = original;
    Set("ui_jarMission","");
    Set("ui_jarCampaignActions","");
    connection=CA_DISCONNECTED;
    clockMs=previousClock;
    catcher=previousCatcher;
    puts("PASS: campaign party selection, launch, join, host controls, save slots, confirmations and permissions");
}
