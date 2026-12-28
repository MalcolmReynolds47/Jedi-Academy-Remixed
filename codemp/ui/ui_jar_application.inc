// SPDX-License-Identifier: GPL-2.0-only
// The entry pages reuse the retail main, multiplayer and quit menu identities.
// Their children still own their map feeders, bot setup and network refresh.
extern int gUISelectedMap;
static const char *appJoinReturn = "main";
static qboolean appProfileFromParty, appVideoFromSettings;
static char appModeNote[128];
static const struct {
    const char *key, *title;
    int id;
} appModes[] = {
    {"ffa", "Free for All", GT_FFA},
    {"duel", "Duel", GT_DUEL},
    {"powerduel", "Power Duel", GT_POWERDUEL},
    {"team", "Team Free for All", GT_TEAM},
    {"siege", "Siege", GT_SIEGE},
    {"ctf", "Capture the Flag", GT_CTF}
};

static void AppHeading(menuDef_t *m, const char *id, const char *label, int x) {
    itemDef_t *i = Add(m,id,label,x,126,272,22,NULL);
    if (i) {
        i->textscale = .7f;
        Color(jarMuted,i->window.foreColor);
    }
}

// The stock title picture crosses a frame which the JA:R theme fills.
// Use the same header as Player Profile and leave the widgets below intact.
static void AppPanelHeading(menuDef_t *m, const char *title, const char *note) {
    if (!m || Menu_FindItemByName(m,"jarPanelHeading")) return;
    itemDef_t *logo=Menu_FindItemByName(m,"starwars");
    if (logo) logo->window.flags &= ~WINDOW_VISIBLE;
    Scale(Add(m,"jarPanelHeading",title,32,30,576,36,NULL),1.5f);
    itemDef_t *info=Add(m,"jarPanelNote",note,34,74,572,22,NULL);
    if (info) { info->textscale=.75f; Color(jarMuted,info->window.foreColor); }
    Line(m,"jarPanelLine",108);
    Menu_PostParse(m);
}

static void AppPanelBack(menuDef_t *m, const char *action) {
    if (!m) return;
    m->onESC=String_Alloc(action);
    itemDef_t *back=Menu_FindItemByName(m,"exitgamebutton");
    if (!back) back=Add(m,"jarPanelBack","Back",32,440,156,32,action);
    if (back) {
        back->text=String_Alloc("Back");
        back->action=m->onESC;
        back->mouseEnter=back->mouseExit=back->descText=NULL;
        Rect(back,32,440,156,32);
        Button(back);
        back->textscale=.75f;
    }
    Menu_PostParse(m);
}

static void AppNativeReturns(void) {
    menuDef_t *browser = Menus_FindByName("joinserver");
    if (browser) {
        itemDef_t *back = Menu_FindItemByName(browser,"back");
        // Keep the right edge of the native Join action inside the virtual screen.
        itemDef_t *join = Menu_FindItemByName(browser,"join_button");
        if (join && join->window.rectClient.x+join->window.rectClient.w > 640) {
            join->window.rectClient.w = 630-join->window.rectClient.x;
            Menu_PostParse(browser);
        }
        browser->onESC = String_Alloc("uiScript StopRefresh ; uiScript jarBrowseBack ;");
        if (back) back->action = browser->onESC;
    }
    // Route back to the calling page. Keep video-change deferral and the
    // native profile's onClose, which commits the edited player name.
    AppPanelBack(Menus_FindByName("playerMenu"),"uiScript jarProfileBack ;");
    menuDef_t *video=Menus_FindByName("setup_menu");
    if (video) {
        AppPanelHeading(video,"VIDEO AND AUDIO","CONFIGURE DISPLAY, SOUND AND GAME OPTIONS");
        AppPanelBack(video,"defer VideoSetup videowarningMenu ; uiScript jarVideoBack ;");
        itemDef_t *no=Menu_FindItemByName(video,"default_no");
        if (no) no->action=String_Alloc("hide highlights ; hide default_no_button ; uiScript clearmouseover default_no ; uiScript jarVideoBack ;");
    }
    menuDef_t *saber=Menus_FindByName("saberMenu");
    if (saber) {
        AppPanelBack(saber,"uiScript updatesabercvars ; close all ; open playerMenu ;");
        itemDef_t *apply=Menu_FindItemByName(saber,"apply");
        itemDef_t *begin=Menu_FindItemByName(saber,"newgame_begin");
        itemDef_t *setup=Menu_FindItemByName(saber,"setupbutton");
        if (apply) apply->action=String_Alloc("uiScript updatesabercvars ; uiScript jarProfileBack ;");
        if (begin) begin->action=apply ? apply->action : String_Alloc("uiScript updatesabercvars ; uiScript jarProfileBack ;");
        if (setup) setup->action=String_Alloc("uiScript updatesabercvars ; close all ; open setup_menu ;");
    }
    menuDef_t *demo = Menus_FindByName("demo");
    AppPanelHeading(demo,"DEMOS","MULTIPLAYER   /   RECORDED MATCHES");
    if (demo) demo->onESC = String_Alloc("close all ; open multiplayermenu ;");
    menuDef_t *rules = Menus_FindByName("rulesMenu");
    AppPanelHeading(rules,"GAME RULES","MULTIPLAYER   /   HOW TO PLAY");
    itemDef_t *back = rules ? Menu_FindItemByName(rules,"backbutton") : NULL;
    if (back) back->action = String_Alloc("close all ; open multiplayermenu ;");
    menuDef_t *direct = Menus_FindByName("jarMPJoin");
    if (direct) {
        back = Menu_FindItemByName(direct,"back");
        direct->onESC = String_Alloc("uiScript jarBrowseBack ;");
        if (back) back->action = direct->onESC;
    }
    // The graphical app is a listen server. Dedicated sessions run separately.
    menuDef_t *advanced = Menus_FindByName("advancedcreateserver");
    if (advanced) for (int n=0; n<advanced->itemCount; ++n) {
        itemDef_t *i = advanced->items[n];
        if (!i->cvar || Q_stricmp(i->cvar,"ui_dedicated")) continue;
        i->type = ITEM_TYPE_TEXT;
        i->typeData.multi = NULL;
        i->cvar = i->action = i->mouseEnter = i->mouseExit = i->descText = NULL;
        i->window.flags |= WINDOW_DECORATION;
        i->text = String_Alloc("Server type   /   Host and play");
        i->textalignment = ITEM_ALIGN_LEFT;
        i->textalignx = 10;
        i->textscale = .7f;
        memset(&i->textRect,0,sizeof(i->textRect));
    }
}

static void AppSandboxPage(void) {
    menuDef_t *m = Page("jarMPSandbox","SANDBOX","BUILD AND PLAY   /   SOLO OR ONLINE");
    if (!m || Menu_FindItemByName(m,"jarSolo")) return;
    m->onESC = String_Alloc("close all ; open main ;");
    AppHeading(m,"jarCreate","CREATE A WORLD",32);
    AppHeading(m,"jarJoin","JOIN A SERVER",336);
    Add(m,"jarSolo","Solo Sandbox",32,156,272,44,"uiScript jarSolo ;");
    Add(m,"jarHost","Host JA:R Sandbox",32,214,272,44,"uiScript jarHost ;");
    itemDef_t *i = Add(m,"again","",32,272,272,44,"uiScript jarAgain ;");
    if (i) { i->text=recentMap; i->textscale=.7f; }
    Add(m,"manager","Server options",32,330,272,44,"uiScript jarManager ;");
    Add(m,"lan","Browse LAN",336,156,272,44,"uiScript jarBrowse lan ;");
    Add(m,"net","Browse Internet",336,214,272,44,"uiScript jarBrowse internet ;");
    Add(m,"direct","Direct connect",336,272,272,44,"uiScript jarDirect ;");
    Add(m,"favorites","Favorites",336,330,272,44,"uiScript jarBrowse favorites ;");
    Scale(Add(m,"hint","Solo is private. Hosted worlds can stay online after you leave.",32,392,576,23,NULL),.68f);
    Add(m,"back","Back",32,440,156,32,m->onESC);
    Menu_PostParse(m);
}

static menuDef_t *AppReplace(const char *name, const char *title, const char *subtitle) {
    menuDef_t *m = Menus_FindByName(name);
    if (m) {
        if (Menu_FindItemByName(m,"jarTitle")) return NULL;
        // These two retail hubs contain links and decorations, no data widgets.
        m->itemCount = 0;
        m->cursorItem = -1;
        m->onOpen = m->onClose = NULL;
    }
    m = Page(name,title,subtitle);
    if (m) {
        m->onESC = String_Alloc("close all ; open main ;");
        itemDef_t *marker = Add(m,"jarStyleMarker",NULL,0,0,0,0,NULL);
        if (marker) marker->window.flags=WINDOW_DECORATION;
    }
    return m;
}

static void AppMultiplayerPage(void) {
    menuDef_t *m = AppReplace("multiplayermenu","MULTIPLAYER","CLASSIC MODES   /   CHOOSE A MATCH");
    if (!m) return;
    AppHeading(m,"jarCreate","HOST A MATCH",32);
    AppHeading(m,"jarJoin","JOIN AND PLAY",336);
    for (int n=0; n<ARRAY_LEN(appModes); ++n)
        Scale(Add(m,appModes[n].key,appModes[n].title,32,156+n*42,272,34,
                  va("uiScript jarMatch %s ;",appModes[n].key)),.76f);
    Scale(Add(m,"lan","Browse LAN",336,156,272,34,"uiScript jarBrowse lan ;"),.76f);
    Scale(Add(m,"net","Browse Internet",336,198,272,34,"uiScript jarBrowse internet ;"),.76f);
    Scale(Add(m,"direct","Direct connect",336,240,272,34,"uiScript jarDirect ;"),.76f);
    Scale(Add(m,"quickserver_button","Practice with bots",336,282,272,34,"uiScript jarPractice ;"),.76f);
    Scale(Add(m,"playdemo_button","Demos",336,324,272,34,"close all ; open demo ;"),.76f);
    Scale(Add(m,"rules_button","Game rules",336,366,272,34,"close all ; open rulesMenu ;"),.76f);
    itemDef_t *note=Add(m,"modeNote","",32,405,576,22,NULL);
    if (note) { note->text=appModeNote; note->textscale=.62f; }
    Add(m,"back","Back",32,440,156,32,m->onESC);
    Add(m,"favorites","Favorites",420,440,188,32,"uiScript jarBrowse favorites ;");
    Menu_PostParse(m);
}

static void AppQuitPage(void) {
    menuDef_t *m = AppReplace("quitMenu","QUIT GAME","JEDI ACADEMY REMIXED");
    if (!m) return;
    Add(m,"prompt","Quit to the desktop?",32,168,576,30,NULL);
    Scale(Add(m,"hint","Solo play ends. Independently hosted servers stay online.",32,207,576,24,NULL),.7f);
    Add(m,"quitgame_cancel","Cancel",32,266,272,44,m->onESC);
    Add(m,"quitgame_yes","Quit",336,266,272,44,"uiScript Quit ;");
    m->onOpen=String_Alloc("setfocus quitgame_cancel ;");
    Menu_PostParse(m);
}

static const char mainIdle[] = "Tab moves between actions. Enter opens the highlighted action.";

static const char *AppActionHelp(const char *id) {
    static const struct { const char *id, *help; } actions[] = {
        {"jarCampaign","Play the campaign solo or in a party of up to four."},
        {"jarSandbox","Build a world, host a sandbox or join another builder."},
        {"playbutton","Host a classic match, browse servers or practice with bots."},
        {"direct","Join a server by address and UDP port."},
        {"profilebutton","Choose your name, character, skin and lightsaber."},
        {"jarSettings","Adjust the camera, graphics, effects and combat preferences."},
        {"controlsbutton","Change key bindings and mouse controls."},
        {"setupbutton","Adjust video quality, sound and volume."},
        {"quickDisplay","Try a resolution or window mode for 20 seconds."},
        {"quickInterface","Choose HUD layout, text, artwork and menu motion."},
        {"quickRemix","Set rules and a seed for a new co-op campaign. Saves keep their rules."},
        {"exitgamebutton","Review the prompt before closing the game."},
        {"resume","Close the menu and return to play."},
        {"player","Change your character or team."},
        {"session","Check the session, vote or manage bots."},
        {"diagnostics","Check connection quality and server updates."},
        {"manager","Manage or stop a server you host."},
        {"leave","Review the prompt before leaving this session."},
        {"quit","Review the prompt before quitting the game."},
        {"missions","Check objectives and available missions."},
        {"jarLoadout","Inspect your weapons and Force powers."},
        {"catchUp","Move to a safe spot near the leader."},
        {"campControl","Manage checkpoints and party actions."},
        {"campRules","Compare current and queued rules for this party."},
        {"editRules","Edit live rules and queue world and sound for the next map."}
    };
    if (!strcmp(id,"settings")) id="jarSettings";
    else if (!strcmp(id,"controls")) id="controlsbutton";
    else if (!strcmp(id,"setup")) id="setupbutton";
    for (int i=0; i<ARRAY_LEN(actions); ++i)
        if (!strcmp(actions[i].id,id)) return actions[i].help;
    return NULL;
}

static void AppHelp(menuDef_t *m) {
    const char *page=m->window.name;
    const qboolean main=!strcmp(page,"main");
    if (!main && strcmp(page,"jarMPPause")) return;
    const char *help=AppActionHelp(HelpTarget(m));
    if (main) {
        CampaignLabel(m,"jarHint",help ? help : mainIdle,.82f);
        return;
    }
    // The mission row occupies the normal pause hint. Reuse the space
    // beside Catch up and let the roster restore the idle revive tip.
    itemDef_t *hint=Menu_FindItemByName(m,"hint");
    if (hint && (hint->window.flags & WINDOW_VISIBLE)) {
        CampaignLabel(m,"hint",help ? help : "Multiplayer keeps running while menus are open.",.7f);
    } else if (mission.valid) {
        if (help) VisibleControl(m,"partyHint",qtrue);
        CampaignLabel(m,"partyHint",help ? help : "Hold USE beside a downed teammate to revive them.",.78f);
    } else if (help) {
        // A world invitation owns this line until the player responds.
        itemDef_t *invite=Menu_FindItemByName(m,"invitation");
        if (invite && !(invite->window.flags & WINDOW_VISIBLE)) {
            VisibleControl(m,"worldStatus",qfalse);
            VisibleControl(m,"partyHint",qtrue);
            CampaignLabel(m,"partyHint",help,.78f);
        }
    }
}

static void Hub(menuDef_t *m) {
    if (!m || Menu_FindItemByName(m,"jarMainTitle")) return;
    Base(m);
    for (int n=0; n<m->itemCount; ++n) {
        itemDef_t *i=m->items[n];
        if (i->window.flags & WINDOW_DECORATION) i->window.background=0;
    }
    // Preserve the main menu identity and its native music onOpen action.
    m->itemCount=0;
    m->cursorItem=-1;
    m->fullScreen=qtrue;
    m->window.rect=(rectDef_t){0,0,640,480};
    m->onESC=String_Alloc("close all ; open quitMenu ;");
    Scale(Add(m,"jarMainTitle","JEDI ACADEMY REMIXED",32,32,576,36,NULL),1.5f);
    itemDef_t *subtitle=Add(m,"jarMainSubtitle",JAR_BUILD_LABEL,34,72,572,22,NULL);
    if (subtitle) { subtitle->textscale=.75f; Color(jarMuted,subtitle->window.foreColor); }
    Line(m,"jarHeader",108);
    AppHeading(m,"jarPlayGroup","PLAY",32);
    AppHeading(m,"jarSettingsGroup","CONFIGURE",336);
    Add(m,"jarCampaign","Campaign",32,156,272,44,"uiScript jarCampaign ;");
    Add(m,"jarSandbox","Sandbox",32,214,258,40,"uiScript jarSandbox ;");
    Add(m,"playbutton","Multiplayer",32,272,258,40,"uiScript jarMultiplayer ;");
    Add(m,"direct","Direct connect",32,330,222,36,"uiScript jarDirect ;");
    Add(m,"profilebutton","Customization",336,156,250,40,"uiScript jarNative player ;");
    Add(m,"jarSettings","Settings",336,214,272,44,"uiScript jarOpen ;");
    Add(m,"controlsbutton","Controls",336,272,250,38,"uiScript jarNative controls ;");
    Add(m,"setupbutton","Video and audio",336,330,250,38,"uiScript jarNative setup ;");
    Scale(Add(m,"jarHint",mainIdle,32,392,576,22,NULL),.74f);
    Line(m,"jarFooter",430);
    Add(m,"quickDisplay","Display",32,440,114,32,"uiScript jarQuickDisplay ;");
    Add(m,"quickInterface","Interface",156,440,128,32,"uiScript jarQuickInterface ;");
    Add(m,"quickRemix","Randomizer",294,440,148,32,"uiScript jarCampaignQuick ;");
    Add(m,"exitgamebutton","Quit",452,440,156,32,m->onESC);
    Menu_PostParse(m);
    AppSandboxPage();
    AppMultiplayerPage();
    AppQuitPage();
    AppNativeReturns();
}

// Native UI handlers consume the vmCvar cache synchronously on menu open.
static void AppIndex(const char *name, vmCvar_t *cache, int value) {
    trap->Cvar_Set(name,va("%d",value));
    trap->Cvar_Update(cache);
}

static void AppMatch(int id, qboolean practice) {
    const char *dest = practice ? "quickgame" : "createserver";
    int index = -1;
    for (int n=0; n<uiInfo.numGameTypes && n<MAX_GAMETYPES; ++n) {
        if (uiInfo.gameTypes[n].gtEnum==id) { index=n; break; }
    }
    if (index<0 || !Menus_FindByName(dest)) {
        Q_strncpyz(appModeNote,"That game mode or its setup menu is unavailable.",sizeof(appModeNote));
        return;
    }
    appModeNote[0]=0;
    // gameinfo.txt indexes are not the enum values. The retail onOpen script
    // reloads arenas and selects the feeder row held in gUISelectedMap.
    AppIndex("ui_netGametype",&ui_netGametype,index);
    AppIndex("ui_actualNetGametype",&ui_actualNetGametype,id);
    AppIndex("ui_currentNetMap",&ui_currentNetMap,0);
    AppIndex("ui_mapIndex",&ui_mapIndex,0);
    gUISelectedMap=0;
    Open(dest);
}

static void AppAllModes(void) {
    // A previous Duel filter would otherwise hide FFA-based Sandbox and co-op.
    for (int n=0; n<uiInfo.numJoinGameTypes && n<MAX_GAMETYPES; ++n) {
        if (uiInfo.joinGameTypes[n].gtEnum==-1) {
            AppIndex("ui_joinGametype",&ui_joinGametype,n);
            break;
        }
    }
}

static qboolean ApplicationAction(const char *name, char **args) {
    const menuDef_t *m=Menu_GetFocused();
    const char *page=(m && m->window.name) ? m->window.name : "";
    const qboolean sandbox=!Q_stricmp(page,"jarMPSandbox");
    const qboolean multiplayer=!Q_stricmp(page,"multiplayermenu");
    const char *arg;
    if (!Q_stricmp(name,"jarNative") && !Active()) {
        appProfileFromParty=!Q_stricmp(page,"jarMPCampaign");
        appVideoFromSettings=!Q_stricmp(page,"jarMPSettings");
        return qfalse;
    }
    if (!Q_stricmp(name,"jarProfileBack")) {
        if (!Active()) {
            if (appProfileFromParty) CampaignHome();
            else Open("main");
            appProfileFromParty=qfalse;
        }
        return qtrue;
    }
    if (!Q_stricmp(name,"jarVideoBack")) {
        if (!Active()) {
            Open(appVideoFromSettings ? "jarMPSettings" : "main");
            appVideoFromSettings=qfalse;
        }
        return qtrue;
    }
    if (!Q_stricmp(name,"StartServer")) {
        // Only a confirmed native match changes the live game type. Merely
        // visiting the browser, choosing a mode or cancelling changes no save.
        const qboolean practice=!Q_stricmp(page,"quickgame2");
        if (!practice && Q_stricmp(page,"createserver")) return qfalse;
        if (Active()) return qtrue;
        trap->Cvar_Set("jar_sandbox","0");
        trap->Cvar_Set("jar_campaign","0");
        trap->Cvar_Set("jar_hostCheats","0");
        AppIndex("ui_singlePlayerActive",&ui_singlePlayerActive,practice ? 1 : 0);
        AppIndex("ui_dedicated",&ui_dedicated,0);
        return qfalse; // Continue to the original map, team and bot setup.
    }
    if (!Q_stricmp(name,"jarSandbox")) {
        if (!Active()) {
            Open("jarMPSandbox");
            if (Menu_GetFocused()) NavigationRefresh(Menu_GetFocused());
        }
        return qtrue;
    }
    if (!Q_stricmp(name,"jarMultiplayer")) {
        if (!Active()) { appModeNote[0]=0; Open("multiplayermenu"); }
        return qtrue;
    }
    if (!Q_stricmp(name,"jarMatch")) {
        if (!Active() && multiplayer && String_Parse(args,&arg))
            for (int n=0; n<ARRAY_LEN(appModes); ++n)
                if (!strcmp(arg,appModes[n].key)) { AppMatch(appModes[n].id,qfalse); break; }
        return qtrue;
    }
    if (!Q_stricmp(name,"jarPractice")) {
        if (!Active() && multiplayer) AppMatch(GT_FFA,qtrue);
        return qtrue;
    }
    if (!Q_stricmp(name,"jarBrowseBack")) {
        if (!Active()) Open(Menus_FindByName(appJoinReturn) ? appJoinReturn : "main");
        return qtrue;
    }
    if (!Q_stricmp(name,"jarCampaignBrowser") && !Q_stricmp(page,"jarMPCampaignJoin") && !Active()) {
        appJoinReturn="jarMPCampaignJoin";
        AppAllModes();
        return qfalse; // Campaign owns the source selection and deferred refresh.
    }
    if (!Q_stricmp(name,"jarDirect") || !Q_stricmp(name,"jarBrowse")) {
        if (Active()) return qtrue;
        appJoinReturn = sandbox ? "jarMPSandbox" : multiplayer ? "multiplayermenu" : "main";
        if (!Q_stricmp(name,"jarDirect")) return qfalse;
        if ((!sandbox && !multiplayer) || !String_Parse(args,&arg)) return qtrue;
        int source;
        if (!strcmp(arg,"lan")) source=0;
        else if (!strcmp(arg,"internet")) source=1;
        else if (!strcmp(arg,"favorites")) source=6;
        else return qtrue;
        if (!Menus_FindByName("joinserver")) return qtrue;
        AppIndex("ui_netSource",&ui_netSource,source);
        AppAllModes();
        uiInfo.serverStatus.numDisplayServers=0;
        Open("joinserver");
        return qtrue;
    }
    return qfalse;
}
