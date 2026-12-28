// SPDX-License-Identifier: GPL-2.0-only
// Native landing-page coverage. Captures UI cvar cache updates before onOpen.
vmCvar_t ui_currentNetMap, ui_netGametype, ui_actualNetGametype, ui_mapIndex;
vmCvar_t ui_dedicated, ui_singlePlayerActive, ui_netSource, ui_joinGametype;
int gUISelectedMap;

static void AppTestUpdate(vmCvar_t *value) {
    const char *name=NULL;
    if (value==&ui_currentNetMap) name="ui_currentNetMap";
    if (value==&ui_netGametype) name="ui_netGametype";
    if (value==&ui_actualNetGametype) name="ui_actualNetGametype";
    if (value==&ui_mapIndex) name="ui_mapIndex";
    if (value==&ui_dedicated) name="ui_dedicated";
    if (value==&ui_singlePlayerActive) name="ui_singlePlayerActive";
    if (value==&ui_netSource) name="ui_netSource";
    if (value==&ui_joinGametype) name="ui_joinGametype";
    assert(name);
    value->integer=atoi(V(name));
}

static void AppRetailFixture(void) {
    // Deliberately reorder the modes so enum or row-number assumptions fail.
    const int modes[]={GT_SIEGE,GT_POWERDUEL,GT_FFA,GT_TEAM,GT_CTF,GT_DUEL};
    uiInfo.numGameTypes=ARRAY_LEN(modes);
    for (int n=0; n<ARRAY_LEN(modes); ++n) uiInfo.gameTypes[n].gtEnum=modes[n];
    uiInfo.numJoinGameTypes=2;
    uiInfo.joinGameTypes[0].gtEnum=GT_DUEL;
    uiInfo.joinGameTypes[1].gtEnum=-1;
    imports.Cvar_Update=AppTestUpdate;
    Menu_CreateJAR("main")->onOpen=String_Alloc("native music ;");
    Menu_CreateJAR("multiplayermenu")->onOpen=String_Alloc("setfocus quickserver_button ;");
    Menu_CreateJAR("quitMenu")->onESC=String_Alloc("open mainMenu ;");
    menuDef_t *native=Menu_CreateJAR("createserver");
    native->onOpen=String_Alloc("uiScript loadArenas ; uiScript setBotButtons ;");
    itemDef_t *maps=Add(native,"maplist",NULL,120,32,230,145,"native selection ;");
    maps->type=ITEM_TYPE_LISTBOX;
    maps->special=127;
    itemDef_t *dedicated=Add(Menu_CreateJAR("advancedcreateserver"),"normal","Dedicated",285,95,280,20," ");
    dedicated->type=ITEM_TYPE_MULTI;
    dedicated->cvar=String_Alloc("ui_dedicated");
    Menu_CreateJAR("demo");
    menuDef_t *saber=Menu_CreateJAR("saberMenu");
    Add(saber,"apply","Apply",255,444,130,24,"open mainMenu ;");
    Add(saber,"setupbutton","Setup",502,16,130,24,"open setupMenu ;");
    Add(Menu_CreateJAR("playerMenu"),"exitgamebutton","Exit",59,444,130,24,"open quitMenu ;");
    Menu_CreateJAR("quickgame");
    Menu_CreateJAR("quickgame2");
    Menu_CreateJAR("playerMenu")->onESC=String_Alloc("open mainMenu ;");
    Menu_CreateJAR("setup_menu")->onESC=String_Alloc("defer VideoSetup videowarningMenu ; open mainMenu ;");
    Add(Menu_CreateJAR("joinserver"),"back","Back",32,440,156,32,"open multiplayermenu ;");
    Add(Menu_CreateJAR("rulesMenu"),"backbutton","Back",32,440,156,32,"open mainMenu ;");
}

static void TestApplication(menuDef_t *mainMenu) {
    const int before=commands,previousVars=varCount;
    const uiImport_t old=imports;
    imports.R_Font_StrLenPixels=MissionTestWidth;
    focused=mainMenu;
    CampaignTestLayout();
    assert(!strcmp(mainMenu->onOpen,"native music ;"));
    const char *targets[]={"jarCampaign","jarSandbox","playbutton","direct","profilebutton","jarSettings",
        "controlsbutton","setupbutton","quickDisplay","quickInterface","quickRemix","exitgamebutton"};
    const char *words[]={"campaign","world","classic match","UDP","character","camera",
        "key bindings","volume","resolution","HUD","new co-op campaign","closing"};
    const itemDef_t *line=Menu_FindItemByName(mainMenu,"jarHint");
    for (int i=0; i<ARRAY_LEN(targets); ++i) {
        itemDef_t *item=Menu_FindItemByName(mainMenu,targets[i]);
        assert(item && item->action && item->window.rect.w>=110 && item->window.rect.h>=32);
        item->window.flags|=WINDOW_HASFOCUS;
        AppHelp(mainMenu);
        assert(strstr(line->text,words[i]));
        CampaignTestLayout();
        item->disabled=qtrue;
        AppHelp(mainMenu);
        assert(!strcmp(line->text,mainIdle));
        item->disabled=qfalse;
        item->window.flags&=~WINDOW_HASFOCUS;
    }
    AppHelp(mainMenu);
    assert(!strcmp(line->text,mainIdle));
    const char *ids[]={"jarCampaign","jarSandbox","playbutton","profilebutton","jarSettings","exitgamebutton"};
    const char *titles[]={"Campaign","Sandbox","Multiplayer","Customization","Settings","Quit"};
    const char *actions[]={"jarCampaign","jarSandbox","jarMultiplayer","jarNative player","jarOpen","quitMenu"};
    for (int n=0; n<ARRAY_LEN(ids); ++n) {
        const itemDef_t *button=Menu_FindItemByName(mainMenu,ids[n]);
        assert(button && !strcmp(button->text,titles[n]) && strstr(button->action,actions[n]));
    }
    menuDef_t *video = Menus_FindByName("setup_menu"), *player = Menus_FindByName("playerMenu");
    assert(!strcmp(video->onESC,"defer VideoSetup videowarningMenu ; uiScript jarVideoBack ;"));
    assert(!strcmp(player->onESC,"uiScript jarProfileBack ;"));
    assert(!strcmp(Menu_FindItemByName(player,"exitgamebutton")->text,"Back"));
    assert(strstr(Menus_FindByName("demo")->onESC,"multiplayermenu"));
    menuDef_t *saber=Menus_FindByName("saberMenu");
    assert(strstr(saber->onESC,"open playerMenu") && strstr(saber->onESC,"updatesabercvars"));
    assert(strstr(Menu_FindItemByName(saber,"apply")->action,"jarProfileBack"));
    assert(strstr(Menu_FindItemByName(saber,"setupbutton")->action,"setup_menu"));
    Run("jarNative","player"); assert(focused==player);
    Run("jarProfileBack",""); assert(focused==mainMenu);
    Run("jarNative","setup"); assert(focused==video);
    Run("jarVideoBack",""); assert(focused==mainMenu);
    focused=Menus_FindByName("jarMPSettings");
    Run("jarNative","setup"); assert(focused==video);
    Run("jarVideoBack",""); assert(focused==Menus_FindByName("jarMPSettings"));
    assert(strstr(Menus_FindByName("joinserver")->onESC,"StopRefresh"));
    assert(strstr(Menu_FindItemByName(Menus_FindByName("joinserver"),"back")->action,"jarBrowseBack"));
    const itemDef_t *type=Menu_FindItemByName(Menus_FindByName("advancedcreateserver"),"normal");
    assert(type->type==ITEM_TYPE_TEXT && !type->cvar && (type->window.flags&WINDOW_DECORATION));
    focused=Menus_FindByName("quitMenu");
    CampaignTestLayout();
    assert(!strcmp(focused->onESC,Menu_FindItemByName(focused,"quitgame_cancel")->action));
    assert(strstr(Menu_FindItemByName(focused,"quitgame_yes")->action,"uiScript Quit"));
    focused=mainMenu;
    Set("ui_jarLastMap","mp/very_long_world_name_01234567890123456789");
    Run("jarSandbox","");
    menuDef_t *sandbox=focused;
    assert(sandbox && !strcmp(sandbox->window.name,"jarMPSandbox"));
    assert(strstr(Menu_FindItemByName(sandbox,"again")->text,"..."));
    CampaignTestLayout();
    Run("jarSolo","");
    assert(focused==Menus_FindByName("jarMPSolo"));
    Run("jarBack",""); assert(focused==sandbox);
    Run("jarHost",""); assert(focused==Menus_FindByName("jarMPHost"));
    Run("jarBack",""); assert(focused==sandbox);
    Run("jarManager","");
    assert(focused==Menus_FindByName("jarMPManager") && !MissionTestVisible("listen"));
    Run("jarManagerBack",""); assert(focused==sandbox);
    Run("jarMultiplayer","");
    menuDef_t *classic=focused;
    assert(classic && !strcmp(classic->window.name,"multiplayermenu"));
    CampaignTestLayout();
    for (int n=0; n<2; ++n) {
        menuDef_t *parent=n ? classic : sandbox;
        focused=parent;
        const char *sources[]={"lan","internet","favorites"};
        const int values[]={0,1,6};
        for (int c=0; c<ARRAY_LEN(sources); ++c) {
            uiInfo.serverStatus.numDisplayServers=42;
            Run("jarBrowse",sources[c]);
            assert(focused==Menus_FindByName("joinserver"));
            assert(ui_netSource.integer==values[c] && ui_joinGametype.integer==1);
            assert(uiInfo.serverStatus.numDisplayServers==0);
            Run("jarBrowseBack",""); assert(focused==parent);
        }
        Run("jarDirect",""); assert(focused==Menus_FindByName("jarMPJoin"));
        Run("jarBrowseBack",""); assert(focused==parent);
    }
    Run("jarBrowse","bad"); assert(focused==classic);
    Run("jarMatch","bad"); assert(focused==classic);
    Set("jar_sandbox","1"); Set("jar_campaign","1"); Set("jar_hostCheats","1");
    const int idsByRow[]={GT_FFA,GT_DUEL,GT_POWERDUEL,GT_TEAM,GT_SIEGE,GT_CTF};
    for (int n=0; n<ARRAY_LEN(appModes); ++n) {
        const itemDef_t *button=Menu_FindItemByName(classic,appModes[n].key);
        assert(button && strstr(button->action,appModes[n].key));
        gUISelectedMap=ui_mapIndex.integer=ui_currentNetMap.integer=212;
        Run("jarMatch",appModes[n].key);
        assert(focused==Menus_FindByName("createserver"));
        const itemDef_t *maps=Menu_FindItemByName(focused,"maplist");
        assert(maps->window.outlineColor[3]>0 && maps->window.outlineColor[3]<.4f);
        assert(maps->special==127 && !strcmp(maps->action,"native selection ;"));
        assert(!strcmp(focused->onOpen,"uiScript loadArenas ; uiScript setBotButtons ;"));
        assert(!gUISelectedMap && !ui_currentNetMap.integer && !ui_mapIndex.integer);
        assert(uiInfo.gameTypes[ui_netGametype.integer].gtEnum==idsByRow[n]);
        assert(ui_actualNetGametype.integer==idsByRow[n]);
        assert(!strcmp(V("jar_sandbox"),"1") && !strcmp(V("jar_campaign"),"1"));
        focused=classic;
    }
    uiInfo.numGameTypes=0;
    Run("jarMatch","duel");
    assert(focused==classic && *appModeNote);
    uiInfo.numGameTypes=6;
    Run("jarMatch","ctf");
    assert(!*appModeNote);
    ui_dedicated.integer=2;
    char *arg="";
    assert(!UI_JAR_Script("StartServer",&arg));
    assert(!strcmp(V("jar_sandbox"),"0") && !strcmp(V("jar_campaign"),"0") && !strcmp(V("jar_hostCheats"),"0"));
    assert(!ui_dedicated.integer && !ui_singlePlayerActive.integer);
    focused=classic;
    Run("jarPractice","");
    assert(focused==Menus_FindByName("quickgame") && ui_actualNetGametype.integer==GT_FFA);
    focused=Menus_FindByName("quickgame2");
    assert(!UI_JAR_Script("StartServer",&arg) && ui_singlePlayerActive.integer==1);
    connection=CA_ACTIVE;
    Set("jar_sandbox","1");
    assert(UI_JAR_Script("StartServer",&arg) && !strcmp(V("jar_sandbox"),"1"));
    focused=mainMenu;
    Run("jarSandbox",""); Run("jarMultiplayer",""); Run("jarDirect","");
    assert(focused==mainMenu && commands==before);
    connection=CA_DISCONNECTED;
    appJoinReturn="main";
    imports=old;
    memset(&vars[previousVars],0,sizeof(vars[0])*(varCount-previousVars));
    varCount=previousVars;
    Set("ui_jarLastMap","");
    puts("Shared main, Sandbox, browser returns and all six classic mode routes passed.");
}
