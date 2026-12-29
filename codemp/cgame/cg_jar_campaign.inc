// SPDX-License-Identifier: GPL-2.0-only
// Numeric progression and localized objective keys are server state. Do not
// evaluate mission text, character names or asset paths as console commands.
#include "game/jar_campaign_menu.h"
#include "game/jar_campaign_random.h"
#include "ui/ui_public.h"

static int missionSerial, missionOpen, missionNoticeUntil, missionCount, missionChanged;
static char missionNotice[640];
static int missionViewMap = JAR_CP_INVALID;
static qboolean missionViewChanged, betweenMissions;
// Generated rules stay in serverinfo. Only a matching reliable mission
// update can change the player's live view, never a local UI cvar.
static qboolean missionHasTarget;
static jarCampaignRandom_t missionTarget;

// The co-op campaign uses the FFA game type. Only a validated mission row
// distinguishes the party from ordinary competitors on that same map.
qboolean CG_JARMissionActive(void) {
    return cgs.gametype == GT_FFA && missionSerial > 0 ? qtrue : qfalse;
}

qboolean CG_JARBetweenMissions(void) {
    return CG_JARMissionActive() && betweenMissions;
}

void CG_JARMissionReset(void) {
    betweenMissions = qfalse;
    missionHasTarget = qfalse;
    missionViewMap = JAR_CP_INVALID;
    missionViewChanged = qtrue;
    missionOpen = missionSerial = missionNoticeUntil = missionCount = 0;
    *missionNotice = '\0';
    const char *const fields[] = {"ui_jarMission", "ui_jarPartyRoles", "ui_jarCatchUp", "ui_jarLoadoutData", "ui_jarCampaignSlotsReady",
        "ui_jarCampaignActions", "ui_jarCampaignRetry", "ui_jarObjectiveCount", "ui_jarObjectiveRevision",
        "ui_jarRemixActive", "ui_jarRemixTarget", "ui_jarRemixEdit", "ui_jarRemixResult",
        "ui_jarRemixMovementMap", "ui_jarRemixPrivate"};
    for (int i=0; i<ARRAY_LEN(fields); ++i) trap->Cvar_Set(fields[i],"");
}

static qboolean CampaignLabel(const char *name, const char *section, char *out, int size) {
    char key[MAX_QPATH*2];
    if (!*name || strlen(name) >= MAX_QPATH ||
        strspn(name,"_ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") != strlen(name))
        return qfalse;
    Com_sprintf(key,sizeof(key),"%s_%s",section,name);
    if (!trap->SE_GetStringTextString(key,out,size) || !*out) {
        Q_strncpyz(out,name,size);
        for (char *p=out; *p; ++p) if (*p=='_') *p=' ';
    }
    return qtrue;
}

static qboolean CampaignRuleWord(int index, jarCampaignRandom_t *rules) {
    const char *word = CG_Argv(index);
    return JAR_CR_Decode(word,rules) && !strcmp(word,va("%d:%d:%d",rules->flags,rules->seed,rules->mode));
}

qboolean CG_JARMissionCommand(const char *cmd) {
    if (!Q_stricmp(cmd,"jar_rules")) {
        jarCampaignRandom_t generated, target;
        const int count = trap->Cmd_Argc();
        if (!CG_JARMissionActive() || (count != 5 && count != 6) ||
            (count == 6 && strcmp(CG_Argv(5),"0") && strcmp(CG_Argv(5),"1")) ||
            strcmp(CG_Argv(1),va("%d",missionSerial)) ||
            (strcmp(CG_Argv(2),"1") && strcmp(CG_Argv(2),"0")) ||
            !CampaignRuleWord(3,&generated) || !CampaignRuleWord(4,&target)) return qtrue;
        missionTarget = target;
        missionHasTarget = missionViewChanged = qtrue;
        trap->Cvar_Set("ui_jarRemixActive",generated.flags ? CG_Argv(3) : "");
        trap->Cvar_Set("ui_jarRemixTarget",CG_Argv(4));
        trap->Cvar_Set("ui_jarRemixEdit",CG_Argv(2));
        trap->Cvar_Set("ui_jarRemixMovementMap",count == 6 ? CG_Argv(5) : "");
        trap->Cvar_Set("ui_jarRemixPrivate",cgs.maxclients == 1 ? "1" : "0");
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_rules_result")) {
        int request;
        if (CG_JARMissionActive() && trap->Cmd_Argc() == 3 &&
            JAR_CR_Number(CG_Argv(1),&request) && request > 0 &&
            (!strcmp(CG_Argv(2),"1") || !strcmp(CG_Argv(2),"0")))
            trap->Cvar_Set("ui_jarRemixResult",va("%d %s",request,CG_Argv(2)));
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_mission")) {
        jarCampaignMenu_t row;
        char text[JAR_CM_ROW_BYTES];
        missionViewMap = JAR_CP_INVALID;
        missionViewChanged = qtrue;
        Q_strncpyz(text,CG_Argv(1),sizeof(text));
        if (!JAR_CM_Parse(text,&row)) return qtrue;
        missionHasTarget = qfalse;
        trap->Cvar_Set("ui_jarRemixTarget","");
        trap->Cvar_Set("ui_jarRemixEdit","");
        trap->Cvar_Set("ui_jarRemixMovementMap","");
        trap->Cvar_Set("ui_jarRemixPrivate","");
        jarCampaignRandom_t r;
        const char *rules = Info_ValueForKey(CG_ConfigString(CS_SERVERINFO),"jar_remix");
        trap->Cvar_Set("ui_jarRemixActive",JAR_CR_Decode(rules,&r) && r.flags ? rules : "");
        trap->Cvar_Set("ui_jarMission",text);
        trap->Cvar_Set("ui_jarPartyRoles",va("%d",CG_JARSceneInt(4,JAR_CM_ROSTER_MAX)));
        trap->Cvar_Set("ui_jarCatchUp",CG_JARSceneInt(3,1)?"1":"0");
        const int actions = CG_JARSceneInt(2,JAR_CM_WAIT_FINAL);
        const int state = trap->Cmd_Argc() == 6 ? CG_JARSceneInt(5,JAR_CM_RETRY_WAITING) : 0;
        betweenMissions = JAR_CM_BetweenMissions(&row.progress, row.pending, actions) ||
            state == JAR_CM_DEPARTING;
        trap->Cvar_Set("ui_jarCampaignRetry",state >= JAR_CM_RETRY_PAUSED ? va("%d",state) : "");
        trap->Cvar_Set("ui_jarCampaignActions",va("%d",actions));
        if (!JAR_CM_Choosing(&row)) {
            missionOpen = 0;
            missionViewMap = row.progress.current;
        } else if (missionSerial != row.serial) missionOpen = 1;
        missionSerial = row.serial;
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_campaign_slots")) {
        const int count = trap->Cmd_Argc();
        if (count != 31 && count != 41) return qtrue;
        for (int i=0; i<10; ++i) {
            int id = CG_JARSceneInt(1+i*3,JAR_CP_COUNT);
            int complete = CG_JARSceneInt(2+i*3,JAR_CP_COUNT);
            int players = CG_JARSceneInt(3+i*3,4);
            char key[40];
            Com_sprintf(key,sizeof(key),"ui_jarCampaignSlot%d",i);
            const char *options = count == 41 ? CG_Argv(31+i) : "-";
            const char *value = (id || players || complete) ? "unavailable" : "";
            if (id && players) {
                jarCampaignRandom_t generated, saved;
                if (!strcmp(options,"-"))
                    value = va("%s %d %d",JAR_CP_MapName(id-1),complete,players);
                else if (JAR_CR_DecodeSlot(options,&generated,&saved))
                    value = va("%s %d %d %s",JAR_CP_MapName(id-1),complete,players,options);
            }
            trap->Cvar_Set(key,value);
        }
        trap->Cvar_Set("ui_jarCampaignSlotsReady","1");
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_goals") || !Q_stricmp(cmd,"jar_moregoals")) {
        if (!Q_stricmp(cmd,"jar_goals")) missionCount = 0;
        for (int i=1; i+1<trap->Cmd_Argc() && missionCount<64; i+=2) {
            int status = CG_JARSceneInt(i,2);
            char label[640],key[40];
            if (!CampaignLabel(CG_Argv(i+1),"OBJECTIVES",label,sizeof(label))) continue;
            Com_sprintf(key,sizeof(key),"ui_jarObjective%d",missionCount++);
            trap->Cvar_Set(key,va("%d %s",status,label));
        }
        trap->Cvar_Set("ui_jarObjectiveCount",va("%d",missionCount));
        missionChanged = missionChanged >= INT_MAX ? 1 : missionChanged+1;
        trap->Cvar_Set("ui_jarObjectiveRevision",va("%d",missionChanged));
        if (missionCount) {
            Q_strncpyz(missionNotice, "Objectives updated", sizeof(missionNotice));
            missionNoticeUntil = cg.time+3800;
        }
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_status") || !Q_stricmp(cmd,"jar_failure")) {
        const qboolean failed = !Q_stricmp(cmd,"jar_failure");
        if (!CampaignLabel(CG_Argv(1),failed?"MISSIONFAILED":"MISSIONSTATUS",missionNotice,sizeof(missionNotice)))
            Q_strncpyz(missionNotice,failed?"Mission failed":"Mission updated",sizeof(missionNotice));
        missionNoticeUntil = failed ? cg.time+3900 : (int)Com_Clamp(cg.time+1000,cg.time+30000,CG_JARSceneInt(2,INT_MAX));
        return qtrue;
    }
    return qfalse;
}

void CG_JARMissionDraw(void) {
    if (missionOpen && !trap->Key_GetCatcher()) {
        missionOpen = 0;
        trap->OpenUIMenu(UIMENU_INGAME);
    }
    if (missionNoticeUntil <= cg.time || trap->Key_GetCatcher() || !missionSerial) return;
    const vec4_t dark = {.025f,.052f,.085f,.94f}, gold = {1,.80f,.36f,1};
    float scale = .72f;
    while (scale > .48f && CG_Text_Width(missionNotice,scale,FONT_MEDIUM)>552) scale -= .04f;
    float width = CG_Text_Width(missionNotice,scale,FONT_MEDIUM);
    CG_FillRect(16,67,width+26,24,dark);
    CG_FillRect(16,67,3,24,gold);
    CG_Text_Paint(29,71,scale,colorWhite,missionNotice,0,0,ITEM_TEXTSTYLE_SHADOWED,FONT_MEDIUM);
}
