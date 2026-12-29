// SPDX-License-Identifier: GPL-2.0-only
// Campaign entry, local party profiles and host-only checkpoint controls.
// Only fixed numeric game commands and validated local profile tokens leave
// this UI. The game server independently checks the controller for each edit.
#include "game/jar_campaign_menu.h"
#include "game/jar_campaign_random.h"

enum { CAMP_SOLO, CAMP_HOST, CAMP_SAVE, CAMP_LOAD, CAMP_RESTART };
enum { CAMP_CONFIRM_RULES = 6 };
enum { CAMP_SLOTS = 10, CAMP_RECENT = 5 };

typedef struct {
    char raw[96], label[112];
    int id, completed, players;
    jarCampaignRandom_t random, saved;
} jarCampaignSlot_t;

static struct {
    jarCampaignSlot_t slots[CAMP_SLOTS];
    int mode, slot, serial, confirm, browser;
    unsigned confirmTime, launchTime, slotTime;
    qboolean launching, ready;
    qboolean enabled, direct, live, nextPage, acknowledged, seedRejected;
    int request;
    unsigned requestedAt;
    jarCampaignRandom_t rules, draft, current, submitted;
    int rulesPage;
    char remix[112], groups[96], labels[8][52], slotNote[144];
    char party[17], recent[CAMP_RECENT][17];
    char heading[112], autosave[128], hostSave[144], title[108], detail[96], status[160], confirmKey[224];
} campaign;

static void CampaignLabel(menuDef_t *m, const char *id, const char *text, float scale) {
    itemDef_t *i = Menu_FindItemByName(m,id);
    if (!i) return;
    if (trap->R_Font_StrLenPixels) {
        const int width = (int)i->window.rectClient.w - (i->action ? 20 : 0);
        while (scale > .48f && trap->R_Font_StrLenPixels(text,UI_JAR_Font(),scale) > width) scale -= .03f;
    }
    i->text = text;
    i->textscale = scale;
    memset(&i->textRect,0,sizeof(i->textRect));
}

static void CampaignNote(const char *message) {
    Q_strncpyz(campaign.status,message,sizeof(campaign.status));
}

static void CampaignCancel(void) {
    campaign.seedRejected = qfalse;
    campaign.acknowledged = qfalse;
    campaign.confirm = 0;
    campaign.confirmKey[0] = 0;
    campaign.status[0] = 0;
}

// Repeat the same action on the same party, slot contents and launch
// settings. A different request, authority change or timeout disarms it.
static qboolean CampaignConfirm(int action, const char *key, const char *prompt) {
    const unsigned now = (unsigned)trap->Milliseconds();
    if (campaign.confirm == action && now - campaign.confirmTime < 6000u &&
        !strcmp(key,campaign.confirmKey)) {
        CampaignCancel();
        return qtrue;
    }
    campaign.confirm = action;
    campaign.confirmTime = now;
    Q_strncpyz(campaign.confirmKey,key,sizeof(campaign.confirmKey));
    CampaignNote(prompt);
    return qfalse;
}

static qboolean CampaignParty(const char *raw, char *out) {
    int i;
    out[0] = 0;
    if (!raw || !*raw) return qfalse;
    for (i=0; raw[i]; ++i) {
        char c = raw[i];
        if (i >= 16) return qfalse;
        if (c >= 'A' && c <= 'Z') c += 'a'-'A';
        if ((c < 'a' || c > 'z') && (c < '0' || c > '9') && c != '-' && c != '_') return qfalse;
    }
    for (i=0; raw[i]; ++i) out[i] = raw[i] >= 'A' && raw[i] <= 'Z' ? raw[i] + 'a'-'A' : raw[i];
    out[i] = 0;
    return qtrue;
}

static void CampaignRemember(const char *key) {
    char raw[80], other[17], next[CAMP_RECENT][17] = {{0}};
    int count = 1;
    Q_strncpyz(next[0],key,sizeof(next[0]));
    for (int i=0; i<CAMP_RECENT && count<CAMP_RECENT; ++i) {
        Value(va("ui_jarCampaignRecent%d",i),raw,sizeof(raw));
        if (!CampaignParty(raw,other)) continue;
        int j;
        for (j=0; j<count; ++j) if (!strcmp(next[j],other)) break;
        if (j==count) Q_strncpyz(next[count++],other,sizeof(other));
    }
    for (int i=0; i<CAMP_RECENT; ++i) trap->Cvar_Set(va("ui_jarCampaignRecent%d",i),next[i]);
    memcpy(campaign.recent,next,sizeof(next));
    Q_strncpyz(campaign.party,next[0],sizeof(campaign.party));
    trap->Cvar_Set("ui_jarCampaignParty",campaign.party);
}

static qboolean CampaignReadSlot(int slot, jarCampaignSlot_t *s) {
    char raw[100];
    memset(s,0,sizeof(*s));
    s->id = JAR_CP_INVALID;
    Value(va("ui_jarCampaignSlot%d",slot),raw,sizeof(raw));
    if (!*raw) return qfalse;
    if (strlen(raw) >= sizeof(s->raw)) {
        Q_strncpyz(s->raw,"invalid",sizeof(s->raw));
        return qfalse;
    }
    Q_strncpyz(s->raw,raw,sizeof(s->raw));
    char *count = strchr(raw,' ');
    if (!count) return qfalse;
    *count++ = 0;
    char *players = strchr(count,' ');
    if (!players) return qfalse;
    *players++ = 0;
    char *options = strchr(players,' ');
    if (options) {
        *options++ = 0;
        if (!JAR_CR_DecodeSlot(options,&s->random,&s->saved)) return qfalse;
    }
    if (players[0] < '1' || players[0] > '4' || players[1] ||
        count[0] < '0' || count[0] > '9' ||
        (count[1] && (count[0]=='0' || count[1]<'0' || count[1]>'9' || count[2]))) return qfalse;
    const int id = JAR_CP_MapId(raw);
    const int done = atoi(count);
    if (id < 0 || done > JAR_CP_COUNT) return qfalse;
    s->id = id;
    s->completed = done;
    s->players = players[0]-'0';
    return qtrue;
}

static void CampaignSummaries(void) {
    char mask[12] = {0};
    if (!Active()) Value("ui_jarCampaignOccupied",mask,sizeof(mask));
    unsigned occupied = 0;
    for (int i=0; mask[i]; ++i) {
        if (i >= 4 || mask[i] < '0' || mask[i] > '9') {occupied = 0; break;}
        occupied = 10u*occupied + (unsigned)(mask[i]-'0');
    }
    for (int n=0; n<CAMP_SLOTS; ++n) {
        jarCampaignSlot_t *s = &campaign.slots[n];
        CampaignReadSlot(n,s);
        if (!*s->raw && (occupied & (1u << n))) Q_strncpyz(s->raw,"unavailable",sizeof(s->raw));
        const char *slot = n ? va("Slot %d",n) : "Auto";
        if (s->id >= 0)
            Com_sprintf(s->label,sizeof(s->label),"%s   /   %s",slot,JAR_CP_Title(s->id));
        else Com_sprintf(s->label,sizeof(s->label),"%s   /   %s",slot,*s->raw ? "Unavailable" : "Empty");
    }
    const jarCampaignSlot_t *s = &campaign.slots[0];
    if (s->id >= 0 && s->saved.flags)
        Com_sprintf(campaign.autosave,sizeof(campaign.autosave),"%s   /   Seed %d   /   %s",
                    JAR_CP_Title(s->id),s->saved.seed,s->saved.mode?"Per event":"Fixed");
    else if (s->id >= 0 && s->random.flags)
        Com_sprintf(campaign.autosave,sizeof(campaign.autosave),"%s   /   Randomizer off",JAR_CP_Title(s->id));
    else if (s->id >= 0) Com_sprintf(campaign.autosave,sizeof(campaign.autosave),"%s   /   %d map%s complete",
                                JAR_CP_Title(s->id),s->completed,s->completed==1?"":"s");
    else Q_strncpyz(campaign.autosave,*s->raw ? "Automatic checkpoint unavailable" :
                    "No automatic checkpoint for this party",sizeof(campaign.autosave));
    // The host page also shows a separate seed for New campaign.
    Com_sprintf(campaign.hostSave,sizeof(campaign.hostSave),"%s%s",
                s->id >= 0 ? "Autosave   /   " : "",campaign.autosave);
}

static void CampaignIndex(void) {
    if (Active() || !*campaign.party) return;
    trap->Cvar_Set("ui_jarCampaignOccupied","0");
    for (int n=0; n<CAMP_SLOTS; ++n) trap->Cvar_Set(va("ui_jarCampaignSlot%d",n),"");
    trap->Cmd_ExecuteText(EXEC_NOW,va("jar_campaign_index %s\n",campaign.party));
    CampaignSummaries();
    campaign.ready = qtrue;
}

static qboolean CampaignAuthority(jarCampaignMenu_t *row) {
    char data[JAR_CM_ROW_BYTES+1];
    if (!Active()) return qfalse;
    Value("ui_jarMission",data,sizeof(data));
    return JAR_CM_Parse(data,row) && row->host && !row->progress.ending;
}

static int CampaignAllowed(void) {
    char flags[8];
    Value("ui_jarCampaignActions",flags,sizeof(flags));
    if (flags[0]>='1' && flags[0]<='3' && flags[1]>='0' && flags[1]<='9' && !flags[2]) {
        const int mask = 10*(flags[0]-'0') + flags[1]-'0';
        return mask <= 31 || mask == JAR_CM_RETRY_FINAL || mask == JAR_CM_WAIT_FINAL ? mask : 0;
    }
    return flags[0]>='0' && flags[0]<='9' && !flags[1] ? flags[0]-'0' : 0;
}

// Keep the roll that built the map separate from the target chosen in play.
// A target of 0:0:0 is meaningful and can turn off a randomized campaign.
static qboolean CampaignRules(jarCampaignRandom_t *generated, jarCampaignRandom_t *target) {
    char text[40];
    Value("ui_jarRemixActive",text,sizeof(text));
    *generated = (jarCampaignRandom_t){0,0,0};
    if (*text && (!JAR_CR_Decode(text,generated) || !generated->flags)) return qfalse;
    Value("ui_jarRemixTarget",text,sizeof(text));
    if (*text) return JAR_CR_Decode(text,target);
    *target = *generated;
    return qtrue;
}

static qboolean CampaignLive(void) {
    char edit[8], target[40];
    Value("ui_jarRemixEdit",edit,sizeof(edit));
    Value("ui_jarRemixTarget",target,sizeof(target));
    return !strcmp(edit,"1") && *target && !(CampaignAllowed() & JAR_CM_SUBSTITUTE);
}

static qboolean CampaignCanRestart(void) {
    return (CampaignAllowed() & (JAR_CM_SUBSTITUTE|8|16)) == (8|16);
}

static qboolean CampaignCurrentRules(jarCampaignRandom_t *current) {
    jarCampaignRandom_t generated;
    char edit[8];
    Value("ui_jarRemixEdit",edit,sizeof(edit));
    // Older servers only advertise the confirmed restart path.
    return (CampaignLive() || (!*edit && CampaignCanRestart())) && CampaignRules(&generated,current);
}

static qboolean CampaignRestartCurrent(qboolean *busy) {
    jarCampaignMenu_t row;
    jarCampaignRandom_t generated, current;
    if (!CampaignAuthority(&row) || row.serial != campaign.serial) return qfalse;
    if (campaign.live && !CampaignLive()) {
        // A checkpoint can briefly clear permission on the same mission.
        // Keep an existing host draft only while its original target matches.
        char edit[8], solo[4], target[40], retry[8];
        Value("ui_jarRemixEdit",edit,sizeof(edit));
        Value("ui_jarRemixPrivate",solo,sizeof(solo));
        Value("ui_jarRemixTarget",target,sizeof(target));
        Value("ui_jarCampaignRetry",retry,sizeof(retry));
        const int actions = CampaignAllowed();
        *busy = !strcmp(edit,"0") && !strcmp(solo,"0") && *target && !*retry &&
                !(actions & JAR_CM_SUBSTITUTE) && !JAR_CM_BetweenMissions(&row.progress,row.pending,actions) &&
                CampaignRules(&generated,&current) && JAR_CR_Same(&current,&campaign.current);
        return *busy;
    }
    return CampaignCurrentRules(&current) && campaign.live == CampaignLive() &&
           JAR_CR_Same(&current,&campaign.current);
}

// Include the raw edit field, even when the chosen command will be Off.
static const char *CampaignDraftKey(void) {
    char seed[64];
    Value("ui_jarRemixSeed",seed,sizeof(seed));
    return va("%d %d %d %s",campaign.serial,campaign.draft.flags,campaign.draft.mode,seed);
}

static const char campaignRevive[] = "Revive downed players or wait for them to regroup before saving.";

static const char *CampaignRetryHint(void) {
    char text[8];
    Value("ui_jarCampaignRetry",text,sizeof(text));
    switch (atoi(text)) {
    case JAR_CM_RETRY_PAUSED:
        return CampaignAllowed() & 8 ? "Retries paused. Load another save or restart the mission." :
            "Retries paused. Load another save.";
    case JAR_CM_RETRY_WAITING:
        return "Waiting for a checkpoint. Retry is automatic.";
    default:
        return NULL;
    }
}

static qboolean CampaignPlayerDown(void) {
    char text[16];
    Value("ui_jarPartyRoles",text,sizeof(text));
    const int roles = atoi(text);
    if (roles <= 0 || roles > JAR_CM_ROSTER_MAX) return qfalse;
    for (int i=0; i<JAR_CM_SEATS; ++i) {
        const int flags = roles >> (4*i);
        if ((flags & JAR_CM_PRESENT) && (flags & JAR_CM_DOWN)) return qtrue;
    }
    return qfalse;
}

static void CampaignServerSlots(void) {
    jarCampaignMenu_t row;
    if (!CampaignAuthority(&row) || campaign.serial != row.serial) return;
    campaign.ready = qfalse;
    campaign.slotTime = (unsigned)trap->Milliseconds();
    trap->Cvar_Set("ui_jarCampaignSlotsReady","0");
    for (int n=0; n<CAMP_SLOTS; ++n) trap->Cvar_Set(va("ui_jarCampaignSlot%d",n),"");
    trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_campaign_slots\n");
    CampaignNote("Reading party saves...");
}

static void CampaignButton(menuDef_t *m, const char *id, const char *label, int x, int y, int width, const char *action) {
    Scale(Add(m,id,label,x,y,width,36,action),.75f);
}

static void CampaignFooter(menuDef_t *m, const char *back) {
    itemDef_t *note = Add(m,"campNote","",32,400,576,23,NULL);
    if (note) {note->text=campaign.status;note->textscale=.65f;Color(jarMuted,note->window.foreColor);}
    Scale(Add(m,"back","Back",32,440,130,32,back),.72f);
    m->onESC = String_Alloc(back);
    Menu_PostParse(m);
}

static void CampaignBuild(void) {
    if (Menus_FindByName("jarMPCampaign")) return;
    trap->Cvar_Register(NULL,"ui_jarCampaignParty","default",CVAR_ARCHIVE);
    trap->Cvar_Register(NULL,"ui_jarCampaignPort",XSTRING(JAR_DEFAULT_HOST_PORT),CVAR_ARCHIVE);
    trap->Cvar_Register(NULL,"ui_jarPartyEdit","",0);
    trap->Cvar_Register(NULL,"ui_jarRemixSeed","1",CVAR_TEMP);
    for (int i=0; i<CAMP_RECENT; ++i)
        trap->Cvar_Register(NULL,va("ui_jarCampaignRecent%d",i),"",CVAR_ARCHIVE);
    menuDef_t *m = Page("jarMPCampaign","CAMPAIGN","PLAY SOLO OR WITH FRIENDS");
    if (!m) return;
    Add(m,"checkpoint","",32,124,390,30,NULL);
    CampaignButton(m,"parties","Switch party",436,115,172,"uiScript jarCampaignParties ;");
    Scale(Add(m,"soloTab","SOLO",32,172,272,24,NULL),.68f);
    Scale(Add(m,"partyTab","MULTIPLAYER",336,172,272,24,NULL),.68f);
    CampaignButton(m,"new","New campaign",32,202,272,"uiScript jarCampaignNew ;");
    CampaignButton(m,"continue","Continue",32,246,272,"uiScript jarCampaignContinue ;");
    CampaignButton(m,"load","Load save",32,290,272,"uiScript jarCampaignSlots ;");
    CampaignButton(m,"host","Host co-op",336,202,272,"uiScript jarCampaignHost ;");
    CampaignButton(m,"join","Join co-op",336,246,272,"uiScript jarCampaignJoin ;");
    CampaignButton(m,"customize","Customize character",336,290,272,"uiScript jarNative player ;");
    Scale(Add(m,"hint","Solo and hosted games share the selected party's saves.",32,352,576,23,NULL),.66f);
    Scale(Add(m,"hostRules","Co-op randomizer",174,440,228,32,"uiScript jarCampaignOptions ;"),.74f);
    Scale(Add(m,"manager","Server options",414,440,194,32,"uiScript jarManager ;"),.7f);
    CampaignFooter(m,"uiScript jarCampaignBack ;");
}

static void CampaignParties(void) {
    menuDef_t *m = Page("jarMPCampaignParties","CAMPAIGN PARTIES","SWITCH OR CREATE A PARTY");
    if (!m || Menu_FindItemByName(m,"party")) return;
    Field(m,"party","Party name   ","ui_jarPartyEdit",130,16,qfalse);
    CampaignButton(m,"use","Use party",390,126,218,"uiScript jarCampaignParty use ;");
    Scale(Add(m,"tokens","Use 1 to 16 letters, numbers, underscores or hyphens.",32,174,576,20,NULL),.67f);
    Scale(Add(m,"recents","RECENT PARTIES",32,211,576,22,NULL),.66f);
    for (int i=0; i<CAMP_RECENT; ++i) {
        const char *action = va("uiScript jarCampaignParty %d ;",i);
        CampaignButton(m,va("recent%d",i),"",32+(i%2)*304,236+(i/2)*46,272,action);
    }
    Scale(Add(m,"hint","A new name starts a separate save history. Existing parties stay intact.",32,372,576,20,NULL),.62f);
    CampaignFooter(m,"uiScript jarCampaignBack ;");
}

// Drafts never change party rules until the host explicitly applies them.
static const struct {
    const char *id, *label;
    int flag;
} campaignRules[] = {
    {"weapons", "Weapon pickups", JAR_CR_WEAPONS}, {"enemies", "Enemy squads", JAR_CR_ENEMIES},
    {"ammo", "Ammo pickups", JAR_CR_AMMO}, {"arsenal", "Bonus arsenal", JAR_CR_ARSENAL},
    {"supplies", "Shield pickups", JAR_CR_SUPPLIES}, {"objects", "Decorative props", JAR_CR_OBJECTS},
    {"wide", "Mixed pickup pool", JAR_CR_WIDE}, {"shots", "Bolts and beams", JAR_CR_SHOTS},
    {"sfx", "Effects", JAR_CR_EFFECTS}, {"uiCues", "Interface sounds", JAR_CR_UI},
    {"loops", "Looping sounds", JAR_CR_LOOPS}, {"mapMusic", "Map music", JAR_CR_MUSIC},
    {"barks", "Combat barks", JAR_CR_VOICES},
    {"brightness", "Brightness", JAR_CR_BRIGHTNESS}, {"fov", "Field of view", JAR_CR_FOV},
    {"sky", "Decorative sky", JAR_CR_SKY}, {"lights", "Light spill", JAR_CR_LIGHTS},
    {"gravity", "Gravity", JAR_CR_GRAVITY}, {"speed", "Run speed", JAR_CR_SPEED}
};

static const struct {
    const char *id, *label, *hint;
    int mask, summaryX, summaryY;
} campaignRuleTabs[] = {
    {"worldRules","World","Story actors, keys, medpacks and mission gear stay protected.",JAR_CR_ENTITIES,32,124},
    {"soundRules","Sound","Sounds use a fixed mapping. Scripted dialogue stays intact.",JAR_CR_SOUND,232,124},
    {"viewRules","View","Camera and lighting changes leave your saved settings intact.",JAR_CR_VIEW,432,124},
    {"moveRules","Movement","All other missions keep their original movement.",JAR_CR_MOVEMENT,432,268}
};

static void CampaignEditRules(const jarCampaignRandom_t *current) {
    CampaignCancel();
    campaign.request = 0;
    campaign.live = current && CampaignLive();
    campaign.direct = current && Menu_GetFocused() &&
        !Q_stricmp(Menu_GetFocused()->window.name,"jarMPPause");
    if (current) {
        campaign.mode = CAMP_RESTART;
        campaign.launching = qfalse;
        campaign.current = campaign.draft = *current;
        if (!current->flags) {
            jarCampaignRandom_t generated, target;
            campaign.draft.seed = 1;
            if (CampaignRules(&generated,&target) && generated.flags) {
                campaign.draft.seed = generated.seed;
                campaign.draft.mode = generated.mode;
            }
        }
        // A rejoining host may never have opened the new campaign page.
        trap->Cvar_Register(NULL,"ui_jarRemixSeed","1",CVAR_TEMP);
    } else {
        campaign.draft = campaign.rules;
        // The host toggle can restore a preset. Custom selection starts empty.
        if (!campaign.enabled) campaign.draft.flags = 0;
    }
    campaign.rulesPage = 0;
    trap->Cvar_Set("ui_jarRemixSeed",va("%d",campaign.draft.seed));
    menuDef_t *m = Page("jarMPCampaignRemix","RANDOMIZER","");
    if (!m) return;
    if (!Menu_FindItemByName(m,"seed")) {
        for (int tab=0; tab<ARRAY_LEN(campaignRuleTabs); ++tab) {
            Scale(Add(m,campaignRuleTabs[tab].id,campaignRuleTabs[tab].label,32+146*tab,73,138,29,
                      va("uiScript jarCampaignTab %s ;",campaignRuleTabs[tab].id)),.68f);
            int n = 0;
            for (int i=0; i<ARRAY_LEN(campaignRules); ++i) {
                if (!(campaignRules[i].flag & campaignRuleTabs[tab].mask)) continue;
                CampaignButton(m,campaignRules[i].id,"",n%2 ? 336 : 32,191+(n/2)*42,272,
                               va("uiScript jarCampaignRule %s ;",campaignRules[i].id));
                ++n;
            }
        }
        // The edit field drops excess digits, including on paste. Keep one
        // extra so Apply rejects an overlong seed instead of using its prefix.
        Scale(Field(m,"seed","Seed   ","ui_jarRemixSeed",128,11,qtrue),.95f);
        Rect(Menu_FindItemByName(m,"seed"),32,125,272,36);
        CampaignButton(m,"mode","",336,125,272,"uiScript jarCampaignRule mode ;");
        Scale(Add(m,"ruleHint","",32,166,576,22,NULL),.64f);
        Scale(Add(m,"clearRules","",32,363,184,30,"uiScript jarCampaignPreset off ;"),.69f);
        Scale(Add(m,"pickupRules","World pickups only",228,363,184,30,"uiScript jarCampaignPreset pickups ;"),.69f);
        Scale(Add(m,"allRules","",424,363,184,30,"uiScript jarCampaignPreset on ;"),.69f);
        Scale(Add(m,"disableRules","All groups off",174,440,126,32,"uiScript jarCampaignDisable ;"),.71f);
        Scale(Add(m,"confirmRules","Confirm restart",174,440,130,32,"uiScript jarCampaignConfirmRules ;"),.71f);
        Scale(Add(m,"restartRules","Restart...",312,440,120,32,"uiScript jarCampaignReview ;"),.71f);
        Scale(Add(m,"liveApply","Apply changes",444,440,164,32,"uiScript jarCampaignLive ;"),.76f);
        Scale(Add(m,"draftState","",236,37,88,24,NULL),.72f);
        Scale(Add(m,"timing","",340,37,208,24,NULL),.7f);
        Scale(Add(m,"apply","Enable and return",384,440,224,32,"uiScript jarCampaignApply ;"),.72f);
        CampaignFooter(m,"uiScript jarCampaignBack ;");
    }
    Open("jarMPCampaignRemix");
}

static int CampaignGroupCount(int flags, int mask) {
    int count = 0;
    for (int i=0; i<ARRAY_LEN(campaignRules); ++i)
        if (campaignRules[i].flag & flags & mask) ++count;
    return count;
}

// All seats read the applied rules from the current snapshot. This page
// never opens an editor, changes a selection or sends a game command.
static qboolean CampaignAppliedRules(jarCampaignRandom_t *rules) {
    char text[40];
    jarCampaignRandom_t generated;
    if (!MissionRead() || !CampaignRules(&generated,rules)) return qfalse;
    Value("ui_jarRemixTarget",text,sizeof(text));
    return *text || generated.flags;
}

static qboolean CampaignQueued(const jarCampaignRandom_t *generated, const jarCampaignRandom_t *target) {
    const int deferred = JAR_CR_ENTITIES | JAR_CR_SOUND;
    return ((generated->flags ^ target->flags) & deferred) ||
           ((target->flags & deferred) && generated->seed != target->seed) ||
           ((target->flags & JAR_CR_ENTITIES) && generated->mode != target->mode);
}

static const char *CampaignRestriction(void) {
    char solo[4];
    Value("ui_jarRemixPrivate",solo,sizeof(solo));
    if (!strcmp(solo,"1"))
        return "Read only   /   Solo campaign. Choose Host co-op to edit party rules.";
    if (!mission.row.host || (CampaignAllowed() & JAR_CM_SUBSTITUTE))
        return "Read only   /   Only the co-op host can edit party rules.";
    return "Read only   /   Wait for saving, loading or travel to finish before editing.";
}

static qboolean CampaignMovementHeld(void) {
    char supported[4];
    Value("ui_jarRemixMovementMap",supported,sizeof(supported));
    return !strcmp(supported,"0");
}

static void CampaignRulesSummary(void) {
    campaign.nextPage = qfalse;
    menuDef_t *m = Page("jarMPCampaignSummary","PARTY RANDOMIZER","");
    if (!m) return;
    if (!Menu_FindItemByName(m,"back")) {
        // The shorter View and Movement groups share the right column.
        for (int group=0; group<ARRAY_LEN(campaignRuleTabs); ++group) {
            const int x = campaignRuleTabs[group].summaryX, y = campaignRuleTabs[group].summaryY;
            itemDef_t *title = Add(m,campaignRuleTabs[group].id,campaignRuleTabs[group].label,
                                   x,y,176,24,NULL);
            if (title) {title->textscale=.92f; Color(jarAccent,title->window.foreColor);}
            int row = y+30;
            for (int i=0; i<ARRAY_LEN(campaignRules); ++i) {
                if (!(campaignRules[i].flag & campaignRuleTabs[group].mask)) continue;
                Scale(Add(m,va("name%d",i),campaignRules[i].label,x,row,140,22,NULL),.68f);
                Scale(Add(m,campaignRules[i].id,"",x+144,row,32,22,NULL),.68f);
                row += 26;
            }
        }
        Line(m,"rulesLine",373);
        Scale(Add(m,"scope","These settings apply to eligible items, actors and maps.",32,382,576,21,NULL),.68f);
        Scale(Add(m,"change","",32,404,576,21,NULL),.64f);
        Scale(Add(m,"compare","Next map",404,440,204,32,"uiScript jarCampaignCompare ;"),.74f);
        Scale(Add(m,"back","Back",32,440,130,32,"uiScript jarCampaignBack ;"),.72f);
        m->onESC = String_Alloc("uiScript jarCampaignBack ;");
        Menu_PostParse(m);
    }
    Open("jarMPCampaignSummary");
}

static void CampaignPaintSummary(menuDef_t *m) {
    jarCampaignRandom_t generated, target;
    if (!CampaignAppliedRules(&target) || !CampaignRules(&generated,&target) || JAR_CM_Choosing(&mission.row)) {
        Open(Active() ? "jarMPPause" : "main");
        return;
    }
    static char summary[128], scope[128];
    const qboolean queued = CampaignQueued(&generated,&target);
    if (!queued) campaign.nextPage = qfalse;
    const qboolean here = !campaign.nextPage;
    CampaignLabel(m,"moveRules",here && CampaignMovementHeld() ?
                  "Movement   /   Inactive here" : "Movement",.85f);
    CampaignLabel(m,"viewRules",here && !JAR_CM_ViewMap(mission.row.progress.current) ?
                  "View   /   Inactive here" : "View",.85f);
    const int live = JAR_CR_VIEW | JAR_CR_MOVEMENT;
    const int flags = campaign.nextPage ? target.flags : (generated.flags & ~live) | (target.flags & live);
    const jarCampaignRandom_t *rules = !queued || campaign.nextPage ? &target : &generated;
    const char *kind = campaign.nextPage ? "Next map" : "This map";
    if (rules->flags && (rules == &target || (rules->flags & (JAR_CR_ENTITIES|JAR_CR_SOUND))))
        Com_sprintf(summary,sizeof(summary),"%s   /   Seed %d   /   %s   /   %d of %d options on",kind,rules->seed,
                    rules->mode ? "Per event" : "Fixed",CampaignGroupCount(flags,JAR_CR_MASK),(int)ARRAY_LEN(campaignRules));
    else Com_sprintf(summary,sizeof(summary),"%s   /   %s",kind,flags ? "World and sound off" : "Randomizer off");
    CampaignLabel(m,"jarSubtitle",summary,.74f);
    if (queued && !campaign.nextPage) {
        if (target.flags & live)
            Com_sprintf(scope,sizeof(scope),"View and movement use seed %d (%s) where supported. World and sound change next map.",
                        target.seed,target.mode?"Per event":"Fixed");
        else Q_strncpyz(scope,"View and movement off. World and sound changes are queued for the next map.",sizeof(scope));
    } else Q_strncpyz(scope,campaign.nextPage ? "These settings take full effect when the next map starts." :
                     "These settings apply to eligible items, actors and maps.",sizeof(scope));
    CampaignLabel(m,"scope",scope,.68f);
    CampaignLabel(m,"change",CampaignLive() ? "Party rules   /   Choose Edit randomizer on the pause menu to make changes." :
                  CampaignRestriction(),.67f);
    VisibleControl(m,"compare",queued);
    CampaignLabel(m,"compare",campaign.nextPage ? "Show this map" : "Show next map",.74f);
    for (int i=0; i<ARRAY_LEN(campaignRules); ++i) {
        itemDef_t *item = Menu_FindItemByName(m,campaignRules[i].id);
        if (!item) continue;
        const qboolean enabled = (flags & campaignRules[i].flag) != 0;
        const char *text = enabled ? "On" : "Off";
        if (!item->text || strcmp(item->text,text)) {
            item->text = text;
            Color(enabled ? jarAccent : jarMuted,item->window.foreColor);
            memset(&item->textRect,0,sizeof(item->textRect));
        }
    }
}

// Typing in the seed field bypasses the button scripts. Compare the actual
// text with the server target without rounding it through a float cvar.
static qboolean CampaignReadSeed(int *value) {
    char seed[64];
    Value("ui_jarRemixSeed",seed,sizeof(seed));
    return strlen(seed)<=10 && JAR_CR_Number(seed,value);
}

static void CampaignRuleLabels(menuDef_t *m, qboolean busy) {
    static char tabs[ARRAY_LEN(campaignRuleTabs)][32], off[32], on[32];
    const qboolean restart = campaign.mode == CAMP_RESTART;
    const qboolean review = restart && campaign.confirm == CAMP_CONFIRM_RULES;
    const qboolean live = restart && campaign.live;
    jarCampaignRandom_t draft = campaign.draft;
    const qboolean validSeed = CampaignReadSeed(&draft.seed);
    // A correction restores contextual help without sending the draft or
    // clearing unrelated server responses and confirmation prompts.
    if (validSeed && campaign.seedRejected) CampaignCancel();
    const qboolean pending = live && !review && (!validSeed || (draft.flags ?
        !JAR_CR_Same(&draft,&campaign.current) : campaign.current.flags != 0));
    if (pending && campaign.acknowledged) CampaignCancel();
    itemDef_t *seed = Menu_FindItemByName(m,"seed");
    if (seed) seed->disabled = live && campaign.request;
    CampaignLabel(m,"draftState",campaign.seedRejected ? "CHECK SEED" :
                  !live || review ? "" : campaign.request ? "SENDING" :
                  pending ? "PENDING" : campaign.acknowledged ? "APPLIED" : "CURRENT",.72f);
    const int mask = campaignRuleTabs[campaign.rulesPage].mask;
    const qboolean held = live && ((mask == JAR_CR_MOVEMENT && CampaignMovementHeld()) ||
        (mask == JAR_CR_VIEW && !JAR_CM_ViewMap(mission.row.progress.current)));
    CampaignLabel(m,"jarTitle",!restart ? "RANDOMIZER" : live && !review ?
        (campaign.draft.flags || pending ? "EDIT RANDOMIZER" : "RANDOMIZER OFF") : campaign.draft.flags ?
        "RESTART MISSION   /   RANDOMIZER ON" : "RESTART MISSION   /   RANDOMIZER OFF",review ? 1.2f : 1.4f);
    CampaignLabel(m,"timing",review || (restart && !live) ? "" : !restart ? "NEW CO-OP CAMPAIGN" :
                  held ? "INACTIVE ON THIS MAP" : mask == JAR_CR_VIEW ? "LIVE   /   GAMEPLAY CAMERA" :
                  mask == JAR_CR_MOVEMENT ? "LIVE   /   PLAYER MOVEMENT" : "NEXT MAP   /   WORLD + SOUND",.75f);
    VisibleControl(m,"disableRules",restart && !review && campaign.draft.flags);
    VisibleControl(m,"confirmRules",review);
    VisibleControl(m,"restartRules",live && !review && !busy && CampaignCanRestart() && !campaign.request);
    VisibleControl(m,"liveApply",live && !review);
    VisibleControl(m,"apply",!live || review);
    CampaignLabel(m,"apply",!restart ? "Enable and return" : review ? "Cancel review" : "Review restart",.72f);
    CampaignLabel(m,"liveApply",busy ? "Server busy" : campaign.request ? "Applying..." :
                  campaign.acknowledged ? "Applied" : "Apply changes",.78f);
    itemDef_t *apply = Menu_FindItemByName(m,"liveApply");
    if (apply) {
        apply->disabled = busy;
        Color(busy ? jarMuted : campaign.acknowledged ? jarAccent : jarEdge,apply->window.borderColor);
    }
    const char *group = campaignRuleTabs[campaign.rulesPage].label;
    for (int i=0; i<ARRAY_LEN(campaignRuleTabs); ++i) {
        itemDef_t *tab = Menu_FindItemByName(m,campaignRuleTabs[i].id);
        if (!tab) continue;
        Com_sprintf(tabs[i],sizeof(tabs[i]),"%s (%d)",campaignRuleTabs[i].label,
                    CampaignGroupCount(campaign.draft.flags,campaignRuleTabs[i].mask));
        CampaignLabel(m,campaignRuleTabs[i].id,tabs[i],.68f);
        Color(i == campaign.rulesPage ? jarAccent : jarEdge,tab->window.borderColor);
        Color(i == campaign.rulesPage ? jarEdge : jarPanel,tab->window.backColor);
    }
    Com_sprintf(off,sizeof(off),"%s   /   All off",group);
    Com_sprintf(on,sizeof(on),"%s   /   All on",group);
    CampaignLabel(m,"clearRules",off,.69f);
    CampaignLabel(m,"allRules",on,.69f);
    VisibleControl(m,"pickupRules",mask == JAR_CR_ENTITIES);
    CampaignLabel(m,"mode",campaign.draft.mode ? "Mode   /   Per event" : "Mode   /   Fixed",.95f);
    CampaignLabel(m,"ruleHint",review ? "Restart this mission for everyone and replace the automatic save?" :
        held ? "Apply sets this rule for eligible maps. It has no effect here." :
        live && mask == JAR_CR_VIEW ? "Takes effect when you resume normal gameplay. Cinematics keep their own camera." :
        live && mask == JAR_CR_MOVEMENT ? "Apply changes player movement now. World gravity and scripted motion stay unchanged." :
        live ? "Generated content stays intact. World and sound changes start on the next map." :
        mask == JAR_CR_SOUND ? "Music uses supported map cues. Barks stay with the same character." :
        mask == JAR_CR_MOVEMENT ? "Bakura, Tatooine Mercenary Activity, Echo Base, Byss, Ord Mantell." :
        mask == JAR_CR_VIEW ? "Randomize the normal gameplay view on supported maps." : campaign.draft.mode ?
        "Each placement or shot can vary. Replays start the same sequence." :
        "Each original item, enemy type or shot keeps the same replacement.",.63f);
    int n = 0;
    for (int i=0; i<ARRAY_LEN(campaignRules); ++i) {
        const int flag = campaignRules[i].flag;
        VisibleControl(m,campaignRules[i].id,(flag & mask) != 0);
        if (!(flag & mask) || n >= ARRAY_LEN(campaign.labels)) continue;
        const qboolean on = (campaign.draft.flags & flag) != 0;
        Com_sprintf(campaign.labels[n],sizeof(campaign.labels[n]),"%s   /   %s",campaignRules[i].label,on?"On":"Off");
        CampaignLabel(m,campaignRules[i].id,campaign.labels[n++],.71f);
        itemDef_t *item = Menu_FindItemByName(m,campaignRules[i].id);
        if (item) Color(on ? jarAccent : jarEdge,item->window.borderColor);
    }
}

static void CampaignHost(void) {
    menuDef_t *m = Page("jarMPCampaignHost","HOST CO-OP","CAMPAIGN");
    if (!m || Menu_FindItemByName(m,"port")) return;
    Field(m,"port","UDP port   ","ui_jarCampaignPort",127,5,qtrue);
    Scale(Add(m,"partySize","UP TO FOUR PLAYERS",388,130,220,22,NULL),.65f);
    CampaignButton(m,"remix","",32,169,272,"uiScript jarCampaignToggle ;");
    CampaignButton(m,"options","Randomizer settings",336,169,272,"uiScript jarCampaignOptions ;");
    Scale(Add(m,"dropIn","",32,213,576,22,NULL),.65f);
    Scale(Add(m,"activeGroups","",32,235,576,20,NULL),.64f);
    Scale(Add(m,"checkpoint","",32,257,576,22,NULL),.67f);
    CampaignButton(m,"new","New campaign",32,292,184,"uiScript jarCampaignNew ;");
    CampaignButton(m,"continue","Continue",228,292,184,"uiScript jarCampaignContinue ;");
    CampaignButton(m,"load","Load save",424,292,184,"uiScript jarCampaignSlots ;");
    Scale(Add(m,"hint","The server keeps running when you leave. Stop it under Server options.",32,350,576,24,NULL),.62f);
    Scale(Add(m,"manager","Server options",414,440,194,32,"uiScript jarManager ;"),.7f);
    CampaignFooter(m,"uiScript jarCampaignBack ;");
}

static void CampaignJoin(void) {
    menuDef_t *m = Page("jarMPCampaignJoin","JOIN CO-OP","CAMPAIGN  /  FIND A PARTY");
    if (!m || Menu_FindItemByName(m,"lan")) return;
    CampaignButton(m,"lan","Browse LAN",32,140,272,"uiScript jarCampaignBrowser lan ;");
    CampaignButton(m,"internet","Browse Internet",336,140,272,"uiScript jarCampaignBrowser internet ;");
    Scale(Add(m,"browserHint","Choose a JA:R Co-op Campaign server from the server browser.",32,191,576,22,NULL),.65f);
    Field(m,"address","Host   ","ui_jarJoinAddress",243,128,qfalse);
    Field(m,"port","UDP port   ","ui_jarJoinPort",290,5,qtrue);
    CampaignButton(m,"join","Direct connect",390,286,218,"uiScript jarCampaignConnect ;");
    Scale(Add(m,"hint","Enter the host and port, or paste an address that includes the port.",32,347,576,24,NULL),.65f);
    CampaignFooter(m,"uiScript jarCampaignBack ;");
}

static void CampaignSlotsPage(void) {
    menuDef_t *m = Page("jarMPCampaignSlots","CAMPAIGN SAVES","PARTY CHECKPOINTS");
    if (!m || Menu_FindItemByName(m,"slot0")) return;
    for (int i=0; i<CAMP_SLOTS; ++i) {
        itemDef_t *b = Add(m,va("slot%d",i),"",32,116+28*i,330,25,va("uiScript jarCampaignSlot %d ;",i));
        if (b) b->textaligny=4;
    }
    itemDef_t *shot = Add(m,"preview",NULL,398,118,180,180,NULL);
    if (shot) shot->window.style=WINDOW_STYLE_SHADER;
    Add(m,"map","",384,310,224,23,NULL);
    Add(m,"summary","",384,342,224,23,NULL);
    Add(m,"autohint","Slot 0 is automatic.",384,371,224,21,NULL);
    Scale(Add(m,"refresh","Refresh",176,440,134,32,"uiScript jarCampaignRefresh ;"),.72f);
    Add(m,"accept","",340,440,268,32,"uiScript jarCampaignAccept ;");
    CampaignFooter(m,"uiScript jarCampaignBack ;");
}

static void CampaignHostPanel(void) {
    menuDef_t *m = Page("jarMPCampaignControl","CAMPAIGN CONTROLS","PARTY");
    if (!m || Menu_FindItemByName(m,"save")) return;
    Scale(Add(m,"checkpoints","PARTY CHECKPOINTS",32,133,576,22,NULL),.66f);
    CampaignButton(m,"save","Save in a slot",32,164,272,"uiScript jarCampaignSave ;");
    CampaignButton(m,"load","Load checkpoint",336,164,272,"uiScript jarCampaignLoad ;");
    CampaignButton(m,"restart","Restart checkpoint",32,212,272,"uiScript jarCampaignRestart ;");
    CampaignButton(m,"mission","Restart mission",336,212,272,"uiScript jarCampaignMission ;");
    Scale(Add(m,"decisions","PARTY ACTIONS",32,276,576,22,NULL),.66f);
    CampaignButton(m,"skip","Vote to skip",32,307,272,"uiScript jarCampaignSkip ;");
    CampaignButton(m,"defaults","Accept remaining defaults",336,307,272,"uiScript jarCampaignDefaults ;");
    Scale(Add(m,"empty","Scene and equipment controls appear when needed.",32,316,576,23,NULL),.65f);
    Scale(Add(m,"notice","Changes apply to everyone in this party.",32,359,576,22,NULL),.65f);
    Scale(Add(m,"options","Randomizer settings",336,440,272,32,"uiScript jarCampaignOptions ;"),.72f);
    CampaignFooter(m,"uiScript jarCampaignBack ;");
}

static void CampaignWidgets(menuDef_t *m) {
    Scale(Add(m,"campRules","View randomizer",32,116,158,30,"uiScript jarCampaignSummary ;"),.75f);
    Scale(Add(m,"editRules","Edit randomizer",202,116,184,30,"uiScript jarCampaignOptions ;"),.78f);
    Scale(Add(m,"ruleLock","",202,119,184,24,NULL),.68f);
    VisibleControl(m,"campRules",qfalse);
    VisibleControl(m,"editRules",qfalse);
    VisibleControl(m,"ruleLock",qfalse);
    Scale(Add(m,"campControl","Campaign",440,333,168,34,"uiScript jarCampaignControl ;"),.75f);
    VisibleControl(m,"campControl",qfalse);
}

static void CampaignHome(void) {
    char raw[80], key[17];
    if (Active()) return;
    CampaignBuild();
    Value("ui_jarCampaignParty",raw,sizeof(raw));
    if (!CampaignParty(raw,key)) Q_strncpyz(key,"default",sizeof(key));
    CampaignRemember(key);
    CampaignCancel();
    campaign.mode = CAMP_SOLO;
    campaign.enabled = qfalse;
    campaign.rules = (jarCampaignRandom_t){JAR_CR_DEFAULT,1,0};
    campaign.browser = 0;
    campaign.launching = qfalse;
    CampaignIndex();
    Open("jarMPCampaign");
}

static void CampaignBrowse(int mode) {
    CampaignSlotsPage();
    CampaignCancel();
    campaign.mode = mode;
    campaign.slot = mode == CAMP_SAVE ? 1 : 0;
    if (mode == CAMP_SAVE || mode == CAMP_LOAD) CampaignServerSlots();
    else CampaignIndex();
    Open("jarMPCampaignSlots");
}

static void CampaignLaunch(int slot) {
    char raw[80], key[17], portText[16], command[112], earlier[96];
    const int index = slot < 0 ? 0 : slot;
    if (Active() || campaign.launching || index >= CAMP_SLOTS || slot < -1 ||
        (campaign.mode != CAMP_HOST && campaign.mode != CAMP_SOLO)) return;
    if (ManagerPort()) {
        CampaignNote("A server is running. Rejoin or stop it under Server options.");
        return;
    }
    Value("ui_jarCampaignParty",raw,sizeof(raw));
    if (!CampaignParty(raw,key) || strcmp(key,campaign.party)) {
        CampaignCancel();
        CampaignNote("The party changed. Reopen Campaign to refresh its saves.");
        return;
    }
    Value("ui_jarCampaignPort",portText,sizeof(portText));
    const int port = JAR_HostPort(portText);
    const int players = campaign.mode == CAMP_HOST ? 4 : 1;
    if (!port) {
        CampaignCancel();
        CampaignNote("Under Host co-op, choose a UDP port from 1 to 65535.");
        return;
    }
    Q_strncpyz(earlier,campaign.slots[index].raw,sizeof(earlier));
    CampaignIndex();
    const jarCampaignSlot_t *s = &campaign.slots[index];
    if (strcmp(earlier,s->raw)) {
        CampaignCancel();
        CampaignNote("The save changed. Review the updated slot before continuing.");
        return;
    }
    if (slot >= 0 && s->id < 0) {
        CampaignNote("This checkpoint is unavailable. Choose a different save.");
        return;
    }
    const int map = slot >= 0 ? s->id : JAR_CP_YAVIN1;
    char extra[32] = {0};
    if (slot < 0 && players > 1 && campaign.enabled)
        Com_sprintf(extra,sizeof(extra)," %d:%d:%d",campaign.rules.flags,campaign.rules.seed,campaign.rules.mode);
    Com_sprintf(command,sizeof(command),"jar_manager_campaign %s %d %d %s %d %d%s\n",
                JAR_CP_MapName(map),port,players,key,slot>=0 ? 1 : 0,index,extra);
    if (slot < 0 && *s->raw) {
        char context[224];
        Com_sprintf(context,sizeof(context),"%s%s",command,s->raw);
        if (!CampaignConfirm(1,context,"Click again to replace the automatic save. Manual slots stay intact.")) return;
    }
    CampaignCancel();
    campaign.launching = qtrue;
    campaign.launchTime = (unsigned)trap->Milliseconds();
    trap->Cvar_Set("ui_jarManagerStatus","");
    CampaignNote("Starting the campaign...");
    trap->Cmd_ExecuteText(EXEC_APPEND,command);
}

static void CampaignSlotAction(void) {
    const int n = campaign.slot;
    if (n < 0 || n >= CAMP_SLOTS || !campaign.ready) return;
    if (campaign.mode == CAMP_HOST || campaign.mode == CAMP_SOLO) {
        CampaignLaunch(n);
        return;
    }
    jarCampaignMenu_t row;
    jarCampaignSlot_t s;
    char ready[8], context[144];
    if (!CampaignAuthority(&row) || row.serial != campaign.serial) return;
    if (campaign.mode == CAMP_SAVE && (CampaignRetryHint() || CampaignPlayerDown())) {
        CampaignCancel();
        return;
    }
    Value("ui_jarCampaignSlotsReady",ready,sizeof(ready));
    if (strcmp(ready,"1")) return;
    CampaignReadSlot(n,&s);
    if (strcmp(s.raw,campaign.slots[n].raw)) {
        CampaignCancel();
        CampaignSummaries();
        CampaignNote("The slot changed. Review it before continuing.");
        return;
    }
    Com_sprintf(context,sizeof(context),"%d %d %s",row.serial,n,s.raw);
    if (campaign.mode == CAMP_SAVE) {
        if (n == 0) return;
        if (*s.raw && !CampaignConfirm(2,context,"Click again to replace this manual save.")) return;
        CampaignCancel();
        CampaignServerSlots();
        // EXEC_INSERT prepends. The server must see the save before the slot
        // query so it returns the committed list instead of the old one.
        trap->Cmd_ExecuteText(EXEC_INSERT,va("cmd jar_campaign_save %d\n",n));
    } else if (campaign.mode == CAMP_LOAD && s.id >= 0) {
        if (!CampaignConfirm(3,context,"Click again to load this checkpoint for the whole party.")) return;
        trap->Cmd_ExecuteText(EXEC_INSERT,va("cmd jar_campaign_load %d\n",n));
        Open("jarMPPause");
    }
}

static void CampaignPaintSlots(menuDef_t *m, qboolean blocked) {
    const qboolean active = campaign.mode == CAMP_SAVE || campaign.mode == CAMP_LOAD;
    if (active && !campaign.ready) {
        char ready[8];
        Value("ui_jarCampaignSlotsReady",ready,sizeof(ready));
        if (!strcmp(ready,"1")) {
            CampaignSummaries();
            campaign.ready = qtrue;
            CampaignCancel();
        } else if ((unsigned)trap->Milliseconds() - campaign.slotTime >= 6000u)
            CampaignNote("The party has not returned its saves yet. Use Refresh to try again.");
    }
    const qboolean saving = campaign.mode == CAMP_SAVE;
    const jarCampaignSlot_t *s = &campaign.slots[campaign.slot];
    const qboolean populated = campaign.ready && s->id >= 0;
    CampaignLabel(m,"jarTitle",saving ? "SAVE CAMPAIGN" : "LOAD CAMPAIGN",1.4f);
    if (active) Q_strncpyz(campaign.heading,"Campaign   /   Party checkpoints",sizeof(campaign.heading));
    else Com_sprintf(campaign.heading,sizeof(campaign.heading),"Party   /   %s   /   %s",campaign.party,
                     campaign.mode == CAMP_HOST ? "Host co-op" : "Solo");
    CampaignLabel(m,"jarSubtitle",campaign.heading,.73f);
    for (int i=0; i<CAMP_SLOTS; ++i) {
        const char *name = va("slot%d",i);
        VisibleControl(m,name,campaign.ready);
        if (!campaign.ready) continue;
        itemDef_t *b = Menu_FindItemByName(m,name);
        if (!b) continue;
        const qboolean selected = i == campaign.slot;
        Color(selected ? jarEdge : jarPanel,b->window.backColor);
        Color(selected ? jarAccent : jarEdge,b->window.borderColor);
        Color((saving && !i) || (!saving && campaign.slots[i].id < 0) ? jarMuted : jarText,b->window.foreColor);
        b->window.borderSize = selected ? 2 : 1;
        CampaignLabel(m,name,campaign.slots[i].label,.67f);
    }
    itemDef_t *shot = Menu_FindItemByName(m,"preview");
    if (shot) {
        const int id = populated ? s->id+1 : 0;
        if (shot->asset != id) {
            shot->asset = id;
            shot->window.background = populated ? trap->R_RegisterShaderNoMip(JAR_CP_Map(s->id)->levelshot) : 0;
        }
        VisibleControl(m,"preview",shot->window.background != 0);
    }
    Q_strncpyz(campaign.title,populated ? JAR_CP_Title(s->id) :
               !campaign.ready ? "Waiting for party..." : *s->raw ? "Unavailable" : "Empty slot",sizeof(campaign.title));
    if (populated) Com_sprintf(campaign.detail,sizeof(campaign.detail),"%d map%s   /   %d player%s",
                               s->completed,s->completed==1?"":"s",s->players,s->players==1?"":"s");
    else campaign.detail[0] = 0;
    CampaignLabel(m,"map",campaign.title,.86f);
    CampaignLabel(m,"summary",campaign.detail,.76f);
    const char *hint = "Slot 0 is automatic.";
    campaign.slotNote[0] = 0;
    if (populated && s->saved.flags) {
        Com_sprintf(campaign.remix,sizeof(campaign.remix),"Seed %d   /   %s",
                    s->saved.seed,s->saved.mode?"Per event":"Fixed");
        hint = campaign.remix;
    } else if (populated && s->random.flags) hint = "Randomizer off";
    if (populated && CampaignQueued(&s->random,&s->saved)) {
        if (s->random.flags & (JAR_CR_ENTITIES|JAR_CR_SOUND))
            Com_sprintf(campaign.slotNote,sizeof(campaign.slotNote),
                "World and Sound keep seed %d (%s) here and change on the next map.",
                s->random.seed,s->random.mode?"Per event":"Fixed");
        else Q_strncpyz(campaign.slotNote,
            "World and Sound stay off here and use the saved rules on the next map.",sizeof(campaign.slotNote));
    }
    CampaignLabel(m,"autohint",hint,.86f);
    itemDef_t *rules = Menu_FindItemByName(m,"autohint");
    if (rules) Color(populated && (s->random.flags || s->saved.flags) ? jarAccent : jarMuted,
                     rules->window.foreColor);
    VisibleControl(m,"accept",campaign.ready && !blocked && (saving ? campaign.slot > 0 : populated));
    CampaignLabel(m,"accept",campaign.confirm==2?"Confirm overwrite":campaign.confirm==3?"Confirm load":
                  saving?"Save here":campaign.mode==CAMP_HOST?"Host from this save":"Load checkpoint",.73f);
}

// The reliable response identifies the submitted serial. A local click
// alone must never be reported as a successful server change.
static qboolean CampaignAwaitRules(void) {
    char reply[40];
    jarCampaignMenu_t row;
    jarCampaignRandom_t generated, target;
    if (!campaign.request) return qfalse;
    Value("ui_jarRemixResult",reply,sizeof(reply));
    if (!CampaignAuthority(&row) || (CampaignAllowed() & JAR_CM_SUBSTITUTE)) {
        campaign.request = 0;
        return qfalse;
    }
    if (!strcmp(reply,va("%d 1",campaign.request)) && CampaignRules(&generated,&target) &&
        JAR_CR_Same(&target,&campaign.submitted)) {
        campaign.serial = row.serial;
        campaign.current = target;
        campaign.acknowledged = qtrue;
        CampaignNote(CampaignQueued(&generated,&target) ?
            "Applied. World and sound queued for next map. Save to keep changes on reload." :
            "Applied to the party. Save to keep changes on reload.");
    } else if (!strcmp(reply,va("%d 0",campaign.request))) {
        CampaignNote("Not applied. The mission changed or the server is busy.");
    } else if ((unsigned)trap->Milliseconds()-campaign.requestedAt < 5000u) {
        return qtrue;
    } else CampaignNote("No confirmation. Check party rules before applying again.");
    campaign.request = 0;
    return qfalse;
}

// Keep tab timing visible above the controls. The footer describes the
// highlighted action only while it has no confirmation or server reply.
static const char *CampaignRuleHelp(const char *id) {
    if (!strcmp(id,"liveApply")) {
        if (CampaignMovementHeld() && !JAR_CM_ViewMap(mission.row.progress.current))
            return "View and movement are inactive here. World and sound start next map.";
        return "View and movement apply now where supported. World and sound start next map.";
    }
    if (!strcmp(id,"disableRules")) return "Clear every group in the draft. Apply changes to turn the rules off.";
    if (!strcmp(id,"restartRules"))
        return "Review a restart for everyone. Confirming replaces the automatic save.";
    if (!strcmp(id,"apply")) return campaign.mode == CAMP_RESTART ?
        "Review a mission restart before making changes." :
        "Use these rules for a new co-op campaign. Existing checkpoints keep their rules.";
    if (!strcmp(id,"back")) return "Discard unsent edits and return to the previous screen.";
    if (!strcmp(id,"seed")) return "Use the same seed and settings to repeat a roll. Enter 0 to 2147483647.";
    if (!strcmp(id,"mode")) return "Fixed repeats a replacement. Per event can vary each eligible placement or shot.";
    if (!strcmp(id,"clearRules")) return "Clear this tab only. Other groups keep their selections.";
    if (!strcmp(id,"allRules")) return "Select every option on this tab. Other groups stay unchanged.";
    if (!strcmp(id,"pickupRules")) return "Select weapon, ammo and shield pickups only on the World tab.";
    if (!strcmp(id,"wide")) return "Choose a pickup category first. The mixed pool can swap items across categories.";
    if (!strcmp(id,"shots")) return "Vary eligible bolts and beams while keeping the weapon and ammo cost.";
    if (!strcmp(id,"arsenal")) return "Add up to three bonus guns when the mission allows them.";
    if (!strcmp(id,"barks")) return "Mix combat lines from the same speaker. Story dialogue stays intact.";
    for (int i=0; i<ARRAY_LEN(campaignRuleTabs); ++i) {
        if (strcmp(id,campaignRuleTabs[i].id)) continue;
        if (!campaign.live) return campaignRuleTabs[i].hint;
        switch (campaignRuleTabs[i].mask) {
        case JAR_CR_VIEW: return JAR_CM_ViewMap(mission.row.progress.current) ?
            "View changes apply during normal play. Scripted cameras stay unchanged." :
            "View is inactive here. Changes start on an eligible map.";
        case JAR_CR_MOVEMENT: return CampaignMovementHeld() ?
            "Movement is inactive here. Changes start on an eligible map." :
            "Apply changes player gravity and run speed immediately on this map.";
        case JAR_CR_SOUND: return "New sound mappings start on the next map or a confirmed mission restart.";
        default: return "World changes start on the next map or a confirmed mission restart.";
        }
    }
    return "";
}

static void CampaignRefresh(menuDef_t *m) {
    if (!m || !m->window.name) return;
    const char *page = m->window.name;
    jarCampaignMenu_t row;
    if (!Q_stricmp(page,"jarMPPause")) {
        VisibleControl(m,"campControl",CampaignAuthority(&row));
        jarCampaignRandom_t r, generated;
        const qboolean applied = CampaignAppliedRules(&r) && !JAR_CM_Choosing(&mission.row);
        const qboolean edit = applied && CampaignAuthority(&row) && CampaignLive();
        VisibleControl(m,"campRules",applied);
        VisibleControl(m,"editRules",edit);
        VisibleControl(m,"ruleLock",applied && !edit);
        if (applied && CampaignRules(&generated,&r)) {
            const char *title = JAR_CP_Title(mission.row.progress.current);
            const qboolean queued = CampaignQueued(&generated,&r);
            CampaignLabel(m,"campRules",edit ? "Party rules" : "View randomizer",.77f);
            CampaignLabel(m,"ruleLock",!mission.row.host || (CampaignAllowed() & JAR_CM_SUBSTITUTE) ?
                "Host only" : "Read only",.7f);
            if (r.flags)
                Com_sprintf(campaign.remix,sizeof(campaign.remix),"%s   /   %s   /   Seed %d   /   %s",
                            title,queued ? "Next map" : "Randomizer",r.seed,r.mode?"Per event":"Fixed");
            else Com_sprintf(campaign.remix,sizeof(campaign.remix),"%s   /   Randomizer off%s",title,
                             queued ? " next map" : "");
            CampaignLabel(m,"jarSubtitle",campaign.remix,.69f);
        }
        return;
    }
    if (Q_stricmpn(page,"jarMPCampaign",13)) return;
    if (!Q_stricmp(page,"jarMPCampaignSummary")) {
        CampaignPaintSummary(m);
        return;
    }
    const qboolean slots = !Q_stricmp(page,"jarMPCampaignSlots");
    const qboolean control = !Q_stricmp(page,"jarMPCampaignControl");
    const qboolean restartRules = !Q_stricmp(page,"jarMPCampaignRemix") && campaign.mode == CAMP_RESTART;
    qboolean busy = qfalse;
    if (restartRules) {
        if (!CampaignAwaitRules() && !CampaignRestartCurrent(&busy)) {
            CampaignCancel();
            Open(Active() ? "jarMPPause" : "main");
            return;
        }
        if (campaign.confirm == CAMP_CONFIRM_RULES &&
            (busy || !CampaignCanRestart() || strcmp(CampaignDraftKey(),campaign.confirmKey)))
            CampaignCancel();
    } else if (control || (slots && (campaign.mode == CAMP_SAVE || campaign.mode == CAMP_LOAD))) {
        if (!CampaignAuthority(&row) || row.serial != campaign.serial) {
            CampaignCancel();
            Open(Active() ? "jarMPPause" : "main");
            return;
        }
    } else if (Active()) {
        Open("jarMPPause");
        return;
    }
    if (campaign.confirm && (unsigned)trap->Milliseconds() - campaign.confirmTime >= 6000u) CampaignCancel();
    if (campaign.launching) {
        char status[160];
        Value("ui_jarManagerStatus",status,sizeof(status));
        if (*status) CampaignNote(status);
        if ((unsigned)trap->Milliseconds() - campaign.launchTime >= 3000u) campaign.launching = qfalse;
    }
    const char *retry = (control || (slots && campaign.mode == CAMP_SAVE)) ? CampaignRetryHint() : NULL;
    const qboolean blocked = slots && campaign.mode == CAMP_SAVE && (retry || CampaignPlayerDown());
    if (blocked && campaign.confirm==2) CampaignCancel();
    if (!Q_stricmp(page,"jarMPCampaignRemix")) {
        CampaignRuleLabels(m,busy);
    } else if (control) {
        const int actions = CampaignAllowed();
        VisibleControl(m,"skip",(actions & 1) != 0);
        VisibleControl(m,"defaults",(actions & 2) != 0);
        VisibleControl(m,"empty",!(actions & 3));
        VisibleControl(m,"save",!(actions & 4) && !retry);
        VisibleControl(m,"load",!(actions & 4));
        VisibleControl(m,"restart",!(actions & 4));
        const qboolean restart = (actions & 8) && !(actions & 4);
        if (!restart && campaign.confirm==5) CampaignCancel();
        VisibleControl(m,"mission",restart);
        jarCampaignRandom_t current;
        const qboolean options = CampaignCurrentRules(&current);
        VisibleControl(m,"options",options);
        const char *notice = "Changes apply to everyone in this party.";
        if (options && !strcmp(HelpTarget(m),"options") && CampaignLive()) {
            notice = "Apply view and movement on supported maps now. World and sound change next map.";
        } else if (options && current.flags) {
            Com_sprintf(campaign.remix,sizeof(campaign.remix),"Randomizer   /   Seed %d   /   %s   /   %s",
                        current.seed,current.mode?"Per event":"Fixed",CampaignLive() ? "Edit without restarting" : "Restart required");
            notice = campaign.remix;
        } else if (options) notice = CampaignLive() ? "Randomizer off. Edit without restarting." : "Randomizer off. Changes restart the mission.";
        CampaignLabel(m,"notice",notice,.65f);
        CampaignLabel(m,"checkpoints",actions & 4 ? "Only the host manages saves." :
                      retry ? retry : CampaignPlayerDown() ? campaignRevive : "PARTY CHECKPOINTS",.66f);
        CampaignLabel(m,"restart",campaign.confirm==4?"Confirm checkpoint":"Restart checkpoint",.75f);
        CampaignLabel(m,"mission",campaign.confirm==5?"Confirm mission restart":"Restart mission",.75f);
    } else if (slots) CampaignPaintSlots(m,blocked);
    else if (!Q_stricmp(page,"jarMPCampaignParties")) {
        for (int i=0; i<CAMP_RECENT; ++i) {
            const char *name = va("recent%d",i);
            VisibleControl(m,name,*campaign.recent[i]!=0);
            CampaignLabel(m,name,campaign.recent[i],.75f);
        }
    } else if (!Q_stricmp(page,"jarMPCampaignJoin")) {
        if (campaign.browser) {
            // UI_UpdateCvars has now consumed the new source. Make the
            // stock menu's UpdateFilter refresh even after a prior search.
            campaign.browser = 0;
            if (!Menus_FindByName("joinserver")) UI_LoadNonIngame();
            if (Menus_FindByName("joinserver")) {
                uiInfo.serverStatus.numDisplayServers = 0;
                Open("joinserver");
                return;
            }
            CampaignNote("Server browser unavailable. Use Direct connect.");
        }
    } else {
        const qboolean host = !Q_stricmp(page,"jarMPCampaignHost");
        if (host) {
            CampaignLabel(m,"remix",campaign.enabled?"Randomizer   /   On":"Randomizer   /   Off",.74f);
            itemDef_t *toggle = Menu_FindItemByName(m,"remix");
            if (toggle) Color(campaign.enabled ? jarAccent : jarEdge,toggle->window.borderColor);
            Com_sprintf(campaign.remix,sizeof(campaign.remix),"New campaign   /   Seed %d   /   %s. Saves keep their settings.",
                        campaign.rules.seed,campaign.rules.mode?"Per event":"Fixed");
            CampaignLabel(m,"dropIn",campaign.enabled ? campaign.remix :
                "Only New campaign uses this toggle. Saves keep their settings.",.64f);
            VisibleControl(m,"activeGroups",campaign.enabled);
            if (campaign.enabled) {
                Q_strncpyz(campaign.groups,"Active groups",sizeof(campaign.groups));
                for (int i=0; i<ARRAY_LEN(campaignRuleTabs); ++i) {
                    const int count = CampaignGroupCount(campaign.rules.flags,campaignRuleTabs[i].mask);
                    if (count) Q_strcat(campaign.groups,sizeof(campaign.groups),
                                       va("   /   %s (%d)",campaignRuleTabs[i].label,count));
                }
                if (campaign.rules.flags == JAR_CR_DEFAULT)
                    Q_strcat(campaign.groups,sizeof(campaign.groups),"   /   Changes begin after training");
                CampaignLabel(m,"activeGroups",campaign.groups,.64f);
            }
        }
        Com_sprintf(campaign.heading,sizeof(campaign.heading),"Party   /   %s   /   %s",campaign.party,
                    host ? "Independent server" : "Solo and co-op");
        CampaignLabel(m,"jarSubtitle",campaign.heading,.73f);
        CampaignLabel(m,"checkpoint",host ? campaign.hostSave : campaign.autosave,.7f);
        const char *id = HelpTarget(m);
        const char *help = host ? "The server keeps running when you leave. Stop it under Server options." :
                                  "Solo and hosted games share the selected party's saves.";
        if (!strcmp(id,"hostRules") || !strcmp(id,"options"))
            help = "Choose which groups to randomize and set the seed for a new co-op campaign.";
        else if (!strcmp(id,"remix"))
            help = "Toggle the new campaign preset. Open Randomizer settings to choose individual options.";
        else if (!strcmp(id,"host")) help = "Start or resume a party for up to four players. You can host alone.";
        else if (!strcmp(id,"join")) help = "Browse campaign servers or enter a host address.";
        else if (!strcmp(id,"parties")) help = "Switch to a different save history or create a new party.";
        else if (!strcmp(id,"manager")) help = "Manage a hosted server or reconnect to it.";
        else if (!strcmp(id,"new")) help = "Starting over replaces this party's automatic checkpoint.";
        else if (!strcmp(id,"load")) help = "Choose a saved checkpoint and restore its rules.";
        else if (!strcmp(id,"continue")) help = "Resume the automatic checkpoint with its saved rules.";
        CampaignLabel(m,"hint",help,.7f);
        CampaignLabel(m,"new",campaign.confirm==1?"Confirm new game":"New campaign",.74f);
        // Keep the same three actions in place for a new or unavailable party.
        itemDef_t *resume = Menu_FindItemByName(m,"continue");
        if (resume) {
            Color(jarMuted,m->disableColor);
            resume->disabled = campaign.slots[0].id < 0 ? qtrue : qfalse;
            if (resume->disabled)
                resume->window.flags &= ~(WINDOW_HASFOCUS|WINDOW_MOUSEOVER);
            Color(resume->disabled ? jarBackground : jarPanel,resume->window.backColor);
        }
        // A new client can rejoin a party server after the original host window closes.
        VisibleControl(m,"manager",qtrue);
    }
    const char *note = blocked && campaign.ready ? (retry ? retry : campaignRevive) : campaign.status;
    if (busy) note = "Server busy. Keep editing here or go back to discard changes.";
    if (!*note && slots) note = campaign.slotNote;
    if (!*note && !Q_stricmp(page,"jarMPCampaignRemix")) note = CampaignRuleHelp(HelpTarget(m));
    if (!*note && restartRules && !campaign.draft.flags && campaign.live)
        note = campaign.current.flags ? "Apply turns off view and movement now. World and sound change next map." :
                                        "Choose options, then Apply changes. The randomizer is currently off.";
    if (!*note && restartRules && !campaign.draft.flags)
        note = "No categories selected. A confirmed restart turns the randomizer off.";
    if (!*note && !Q_stricmp(page,"jarMPCampaignRemix")) note = campaignRuleTabs[campaign.rulesPage].hint;
    CampaignLabel(m,"campNote",note,.66f);
}

static qboolean CampaignActions(const char *name, char **args) {
    if (Q_stricmpn(name,"jarCampaign",11)) return qfalse;
    const menuDef_t *m = Menu_GetFocused();
    const char *page = m && m->window.name ? m->window.name : "";
    const qboolean slots = !Q_stricmp(page,"jarMPCampaignSlots");
    const qboolean control = !Q_stricmp(page,"jarMPCampaignControl");
    const qboolean host = !Q_stricmp(page,"jarMPCampaignHost");
    const qboolean home = !Q_stricmp(page,"jarMPCampaign");
    const qboolean remix = !Q_stricmp(page,"jarMPCampaignRemix");
    const qboolean restartRules = remix && campaign.mode == CAMP_RESTART;
    const char *arg;
    // A role, serial or server setting can change between paint and click.
    if (restartRules && CampaignAwaitRules() && Q_stricmp(name,"jarCampaignBack")) return qtrue;
    qboolean busy = qfalse;
    if (restartRules && !campaign.request && !CampaignRestartCurrent(&busy)) {
        CampaignCancel();
        Open(Active() ? "jarMPPause" : "main");
        return qtrue;
    }
    if (busy) {
        if (campaign.confirm == CAMP_CONFIRM_RULES) CampaignCancel();
        if (!Q_stricmp(name,"jarCampaignLive") || !Q_stricmp(name,"jarCampaignReview") ||
            !Q_stricmp(name,"jarCampaignConfirmRules")) return qtrue;
    }
    if (!Q_stricmp(name,"jarCampaign")) {
        CampaignHome();
        return qtrue;
    }
    if (!Q_stricmp(name,"jarCampaignQuick")) {
        // Use the same party and default-off draft as Campaign > Host co-op.
        // Opening this shortcut never starts or replaces a session.
        if (!Active() && !Q_stricmp(page,"main")) {
            CampaignHome();
            campaign.mode = CAMP_HOST;
            CampaignHost();
            CampaignEditRules(NULL);
        }
        return qtrue;
    }
    if (!Q_stricmp(name,"jarCampaignBack")) {
        CampaignCancel();
        campaign.request = 0;
        campaign.browser = 0;
        if (Active()) {
            if (slots || (restartRules && !campaign.direct)) Open("jarMPCampaignControl");
            else Open("jarMPPause");
        } else if (home) Open("main");
        else if ((slots && campaign.mode==CAMP_HOST) || remix) Open("jarMPCampaignHost");
        else CampaignHome();
        return qtrue;
    }
    if (Active()) {
        if (!Q_stricmp(name,"jarCampaignCompare") && !Q_stricmp(page,"jarMPCampaignSummary")) {
            campaign.nextPage = !campaign.nextPage;
            return qtrue;
        }
        if (!Q_stricmp(name,"jarCampaignSummary") && !Q_stricmp(page,"jarMPPause")) {
            jarCampaignRandom_t rules;
            if (CampaignAppliedRules(&rules) && !JAR_CM_Choosing(&mission.row)) CampaignRulesSummary();
            return qtrue;
        }
        jarCampaignMenu_t row;
        if (!CampaignAuthority(&row)) return qtrue;
        if (!Q_stricmp(name,"jarCampaignOptions") && !Q_stricmp(page,"jarMPPause")) {
            jarCampaignRandom_t current;
            if (CampaignLive() && CampaignCurrentRules(&current)) {
                campaign.serial = row.serial;
                CampaignEditRules(&current);
            }
            return qtrue;
        }
        if (!Q_stricmp(name,"jarCampaignControl") && !Q_stricmp(page,"jarMPPause")) {
            CampaignCancel();
            campaign.launching = qfalse;
            campaign.serial = row.serial;
            CampaignHostPanel();
            Open("jarMPCampaignControl");
            return qtrue;
        }
        if (row.serial != campaign.serial || (!control && !slots && !restartRules)) return qtrue;
        if (control) {
            if ((CampaignAllowed() & 4) && Q_stricmp(name,"jarCampaignSkip") && Q_stricmp(name,"jarCampaignDefaults")) return qtrue;
            if (!Q_stricmp(name,"jarCampaignSave")) {
                if (!CampaignRetryHint()) CampaignBrowse(CAMP_SAVE);
            }
            else if (!Q_stricmp(name,"jarCampaignLoad")) CampaignBrowse(CAMP_LOAD);
            else if (!Q_stricmp(name,"jarCampaignOptions")) {
                jarCampaignRandom_t current;
                if (CampaignCurrentRules(&current)) CampaignEditRules(&current);
            } else if (!Q_stricmp(name,"jarCampaignRestart")) {
                if (CampaignConfirm(4,va("%d",row.serial),"Click again to restart the automatic checkpoint for everyone.")) {
                    trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_campaign_load 0\n");
                    Open("jarMPPause");
                }
            } else if (!Q_stricmp(name,"jarCampaignMission") && (CampaignAllowed() & 8)) {
                if (CampaignConfirm(5,va("%d",row.serial),"Click again to restart for everyone and replace the autosave.")) {
                    trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_campaign_restart\n");
                    Open("jarMPPause");
                }
            } else if (!Q_stricmp(name,"jarCampaignSkip") && (CampaignAllowed() & 1)) {
                trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_campaign_skip\n");
                UI_JAR_Script("jarResume",args);
            } else if (!Q_stricmp(name,"jarCampaignDefaults") && (CampaignAllowed() & 2)) {
                trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_campaign_defaults\n");
                UI_JAR_Script("jarResume",args);
            }
            return qtrue;
        }
    } else if (control || (slots && (campaign.mode == CAMP_SAVE || campaign.mode == CAMP_LOAD))) return qtrue;
    if (slots) {
        if (!Q_stricmp(name,"jarCampaignRefresh")) {
            CampaignCancel();
            if (Active()) CampaignServerSlots();
            else CampaignIndex();
        } else if (!Q_stricmp(name,"jarCampaignSlot") && campaign.ready &&
                   String_Parse(args,&arg) && arg[0]>='0' && arg[0]<='9' && !arg[1]) {
            campaign.slot = arg[0]-'0';
            CampaignCancel();
        } else if (!Q_stricmp(name,"jarCampaignAccept")) CampaignSlotAction();
        return qtrue;
    }
    if (Active() && !restartRules) return qtrue;
    if (remix && (campaign.mode == CAMP_HOST || restartRules)) {
        if (restartRules && !Q_stricmp(name,"jarCampaignConfirmRules")) {
            if (campaign.confirm != CAMP_CONFIRM_RULES || !CampaignCanRestart()) return qtrue;
            if (!CampaignConfirm(CAMP_CONFIRM_RULES,CampaignDraftKey(),"")) {
                CampaignCancel();
                return qtrue;
            }
            const jarCampaignRandom_t *r = &campaign.draft;
            trap->Cmd_ExecuteText(EXEC_INSERT,va("cmd jar_campaign_restart %d %d:%d:%d\n",
                campaign.serial,r->flags,r->flags ? r->seed : 0,r->flags ? r->mode : 0));
            Open("jarMPPause");
            return qtrue;
        }
        const qboolean cancelReview = campaign.confirm == CAMP_CONFIRM_RULES && !Q_stricmp(name,"jarCampaignApply");
        CampaignCancel();
        if (cancelReview) return qtrue;
        const int mask = campaignRuleTabs[campaign.rulesPage].mask;
        if (restartRules && !Q_stricmp(name,"jarCampaignDisable")) {
            campaign.draft.flags = 0;
        } else if (!Q_stricmp(name,"jarCampaignTab") && String_Parse(args,&arg)) {
            for (int i=0; i<ARRAY_LEN(campaignRuleTabs); ++i)
                if (!strcmp(arg,campaignRuleTabs[i].id)) campaign.rulesPage = i;
        } else if (!Q_stricmp(name,"jarCampaignPreset") && String_Parse(args,&arg)) {
            if (!strcmp(arg,"off")) campaign.draft.flags &= ~mask;
            else if (!strcmp(arg,"on")) campaign.draft.flags |= mask;
            else if (mask == JAR_CR_ENTITIES && !strcmp(arg,"pickups"))
                campaign.draft.flags = (campaign.draft.flags & ~mask) | JAR_CR_PICKUPS;
        } else if (!Q_stricmp(name,"jarCampaignRule") && String_Parse(args,&arg)) {
            if (!strcmp(arg,"mode")) campaign.draft.mode ^= 1;
            for (int i=0; i<ARRAY_LEN(campaignRules); ++i)
                if ((campaignRules[i].flag & mask) && !strcmp(arg,campaignRules[i].id))
                    campaign.draft.flags ^= campaignRules[i].flag;
        } else if ((!Q_stricmp(name,"jarCampaignApply") && !campaign.live) ||
                   (restartRules && campaign.live && (!Q_stricmp(name,"jarCampaignLive") ||
                    (!Q_stricmp(name,"jarCampaignReview") && CampaignCanRestart())))) {
            if (!CampaignReadSeed(&campaign.draft.seed)) {
                campaign.seedRejected = qtrue;
                CampaignNote("Enter a seed from 0 to 2147483647.");
            } else if (!restartRules && !(campaign.draft.flags & ~JAR_CR_WIDE))
                CampaignNote("Select at least one category.");
            else if ((campaign.draft.flags & JAR_CR_WIDE) && !(campaign.draft.flags & JAR_CR_PICKUPS))
                CampaignNote("Choose at least one pickup category for the mixed pool.");
            else if (restartRules && !Q_stricmp(name,"jarCampaignLive")) {
                campaign.submitted = campaign.draft.flags ? campaign.draft : (jarCampaignRandom_t){0,0,0};
                if (JAR_CR_Same(&campaign.submitted,&campaign.current)) {
                    campaign.acknowledged = qtrue;
                    CampaignNote("Already applied. No changes to send.");
                    return qtrue;
                }
                campaign.request = campaign.serial;
                campaign.requestedAt = (unsigned)trap->Milliseconds();
                trap->Cvar_Set("ui_jarRemixResult","");
                CampaignNote("Waiting for the server...");
                trap->Cmd_ExecuteText(EXEC_INSERT,va("cmd jar_campaign_apply %d %d:%d:%d\n",campaign.serial,
                    campaign.submitted.flags,campaign.submitted.seed,campaign.submitted.mode));
            } else if (restartRules)
                CampaignConfirm(CAMP_CONFIRM_RULES,CampaignDraftKey(),
                    "Manual slots stay intact. Carried gear stays on continuation maps.");
            else {
                campaign.rules = campaign.draft;
                campaign.enabled = qtrue;
                Open("jarMPCampaignHost");
            }
        }
        return qtrue;
    }
    if (home || host) {
        if (host && !Q_stricmp(name,"jarCampaignToggle")) {
            CampaignCancel();
            campaign.enabled = !campaign.enabled;
        } else if (!Q_stricmp(name,"jarCampaignOptions")) {
            if (home) {
                campaign.mode = CAMP_HOST;
                CampaignHost();
            }
            CampaignEditRules(NULL);
        }
        else if (!Q_stricmp(name,"jarCampaignNew")) CampaignLaunch(-1);
        else if (!Q_stricmp(name,"jarCampaignContinue")) CampaignLaunch(0);
        else if (!Q_stricmp(name,"jarCampaignSlots")) CampaignBrowse(host ? CAMP_HOST : CAMP_SOLO);
        else if (home && !Q_stricmp(name,"jarCampaignParties")) {
            CampaignCancel();
            trap->Cvar_Set("ui_jarPartyEdit",campaign.party);
            CampaignParties();
            Open("jarMPCampaignParties");
        } else if (home && !Q_stricmp(name,"jarCampaignHost")) {
            CampaignCancel();
            campaign.mode = CAMP_HOST;
            CampaignHost();
            Open("jarMPCampaignHost");
        } else if (home && !Q_stricmp(name,"jarCampaignJoin")) {
            CampaignCancel();
            CampaignJoin();
            Open("jarMPCampaignJoin");
        }
    } else if (!Q_stricmp(page,"jarMPCampaignParties") && !Q_stricmp(name,"jarCampaignParty") &&
               String_Parse(args,&arg)) {
        char raw[80] = {0}, key[17];
        if (!strcmp(arg,"use")) Value("ui_jarPartyEdit",raw,sizeof(raw));
        else if (arg[0]>='0' && arg[0]<'0'+CAMP_RECENT && !arg[1])
            Q_strncpyz(raw,campaign.recent[arg[0]-'0'],sizeof(raw));
        if (!CampaignParty(raw,key)) CampaignNote("Choose a name using letters, numbers, underscores or hyphens.");
        else {
            CampaignRemember(key);
            CampaignHome();
        }
    } else if (!Q_stricmp(page,"jarMPCampaignJoin")) {
        if (!Q_stricmp(name,"jarCampaignConnect")) {
            joinInfo[0]=0;
            DirectConnect();
            if (*joinInfo) CampaignNote(joinInfo);
        } else if (!Q_stricmp(name,"jarCampaignBrowser") && String_Parse(args,&arg) &&
                   (!strcmp(arg,"lan") || !strcmp(arg,"internet"))) {
            trap->Cvar_Set("ui_netSource",!strcmp(arg,"lan") ? "0" : "1");
            campaign.browser = 1;
        }
    }
    return qtrue;
}
