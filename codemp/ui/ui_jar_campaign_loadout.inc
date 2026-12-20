// SPDX-License-Identifier: GPL-2.0-only
// Included by ui_jar_frontend.c after the standard menu controls.
#include "game/jar_campaign_loadout.h"

static jarMissionOffer_t jarKit;
static char jarKitData[JAR_LO_PACKET], jarKitTitle[96], jarKitStatus[104], jarKitLook[92];
static char jarKitGuns[JAR_LO_GUNS][32], jarKitPowers[JAR_LO_POWERS][32];
static int jarKitSlot;
static qboolean jarKitEdited;

static void LoadoutButton(menuDef_t *m, const char *id, const char *text,
	float x, float y, float w, const char *action)
{
	itemDef_t *i = Add(m,id,text,x,y,w,28,action);
	if (i) {
		i->textalignx = 7;
		i->textaligny = 6;
		i->textscale = .66f;
	}
}

static void LoadoutPage(void)
{
	menuDef_t *m = Page("jarMPLoadout","CAMPAIGN EQUIPMENT","Choose your gear");
	if (!m || Menu_FindItemByName(m,"kitConfirm"))
		return;
	trap->Cvar_Register(NULL,"ui_jarLoadoutData","",0);
	m->onESC = String_Alloc("uiScript jarResume ;");
	Scale(Add(m,"kitGuns","",32,116,284,20,NULL),.69f);
	Scale(Add(m,"kitForce","",326,116,282,20,NULL),.69f);
	for (int i=0; i<JAR_LO_GUNS; ++i)
		LoadoutButton(m,va("kitGun%d",i),"",32+144*(i%2),140+32*(i/2),138,
			va("uiScript jarLoadoutGun %d ;",i));
	for (int i=0; i<JAR_LO_POWERS; ++i)
		LoadoutButton(m,va("kitPower%d",i),"",326+144*(i%2),140+32*(i/2),138,
			va("uiScript jarLoadoutForce %d ;",i));
	Scale(Add(m,"kitBombs","Throwable",32,270,280,20,NULL),.69f);
	Scale(Add(m,"kitStances","Single-saber style",326,270,282,20,NULL),.69f);
	static const char *const bombs[] = {"Thermal","Det pack","Trip mine"};
	static const char *const stances[] = {"Fast","Medium","Strong"};
	for (int i=0; i<3; ++i) {
		LoadoutButton(m,va("kitBomb%d",i),bombs[i],32+96*i,294,90,
			va("uiScript jarLoadoutBomb %d ;",i));
		LoadoutButton(m,va("kitStyle%d",i),stances[i],326+96*i,294,90,
			va("uiScript jarLoadoutStyle %d ;",i));
	}
	Scale(Add(m,"kitIntro","",32,158,278,20,NULL),.73f);
	Scale(Add(m,"kitNote","",32,192,278,20,NULL),.64f);
	Scale(Add(m,"kitNote2","",32,216,278,20,NULL),.64f);
	Line(m,"kitLine",332);
	Scale(Add(m,"kitLook","",32,342,576,22,NULL),.68f);
	LoadoutButton(m,"kitPlayer","Edit character",32,368,142,"uiScript jarLoadoutPlayer ;");
	LoadoutButton(m,"kitSource","",182,368,207,"uiScript jarLoadoutSource ;");
	Scale(Add(m,"kitStatus","",32,402,576,20,NULL),.65f);
	Add(m,"kitBack","Resume",32,440,152,32,"uiScript jarResume ;");
	Add(m,"kitConfirm","Ready",420,440,188,32,"uiScript jarLoadoutReady ;");
	Menu_PostParse(m);
}

static void LoadoutLabel(menuDef_t *m, const char *name, const char *text)
{
	itemDef_t *i = Menu_FindItemByName(m,name);
	if (i) {
		i->text = text;
		i->textRect.w = i->textRect.h = 0;
	}
}

static void LoadoutMark(menuDef_t *m, const char *id, int show, int allowed, int chosen)
{
	itemDef_t *i = Menu_FindItemByName(m,id);
	if (!i)
		return;
	VisibleControl(m,id,show ? qtrue : qfalse);
	if (allowed)
		i->window.flags &= ~WINDOW_DECORATION;
	else
		i->window.flags |= WINDOW_DECORATION;
	Color(chosen ? jarAccent : allowed ? jarText : jarMuted,i->window.foreColor);
	Color(chosen ? jarAccent : jarEdge,i->window.borderColor);
}

static void LoadoutCharacter(menuDef_t *m)
{
	uiClientState_t state = {0};
	char model[MAX_QPATH] = "", hilt[MAX_QPATH] = "", second[MAX_QPATH] = "";
	if (jarKit.pick.useProfile) {
		Value("model",model,sizeof(model));
		Value("saber1",hilt,sizeof(hilt));
		Value("saber2",second,sizeof(second));
	} else {
		char info[MAX_INFO_STRING] = "";
		trap->GetClientState(&state);
		if (state.clientNum >= 0 && state.clientNum < MAX_CLIENTS && trap->GetConfigString)
			trap->GetConfigString(CS_PLAYERS+state.clientNum,info,sizeof(info));
		Q_strncpyz(model,Info_ValueForKey(info,"model"),sizeof(model));
		Q_strncpyz(hilt,Info_ValueForKey(info,"st"),sizeof(hilt));
		Q_strncpyz(second,Info_ValueForKey(info,"st2"),sizeof(second));
	}
	Q_CleanStr(model);
	Q_CleanStr(hilt);
	Q_CleanStr(second);
	Com_sprintf(jarKitLook,sizeof(jarKitLook),"Character   %.26s     /     Saber   %.17s%s",
		*model ? model : "Jedi", *hilt ? hilt : "Standard",
		*second && Q_stricmp(second,"none") ? " + second hilt" : "");
	LoadoutLabel(m,"kitLook",jarKitLook);
	LoadoutLabel(m,"kitSource",jarKit.pick.useProfile ? "Use MP appearance   /   Yes" :
		"Use MP appearance   /   No");
}

static void LoadoutRefresh(menuDef_t *m)
{
	char data[JAR_LO_PACKET];
	if (!m || !m->window.name || Q_stricmp(m->window.name,"jarMPLoadout"))
		return;
	Value("ui_jarLoadoutData",data,sizeof(data));
	if (!*data || !Active()) {
		jarKitData[0] = '\0';
		Menus_CloseAll();
		trap->Key_SetCatcher(trap->Key_GetCatcher() & ~KEYCATCH_UI);
		trap->Key_ClearStates();
		return;
	}
	if (strcmp(data,jarKitData)) {
		jarMissionOffer_t fresh;
		if (!JAR_LO_Decode(data,&fresh)) {
			trap->Cvar_Set("ui_jarLoadoutData","");
			return;
		}
		Q_strncpyz(jarKitData,data,sizeof(jarKitData));
		jarKit = fresh;
		jarKitSlot = 0;
		jarKitEdited = qfalse;
	}
	const int canEdit = jarKit.serial != 0;
	const int gear = jarKit.flags & JAR_CP_WEAPONS;
	const int point = jarKit.flags & JAR_CP_FORCE_POINT;
	const int build = jarKit.flags & JAR_CP_NEW_SABER;
	const int teach = jarKit.flags & JAR_CP_SABER_STYLE;
	const int styles = JAR_LO_AvailableStyles(jarKit.flags,jarKit.known);
	const jarMissionPick_t *p = &jarKit.pick;
	Com_sprintf(jarKitTitle,sizeof(jarKitTitle),"%s    /    %s    /    Core Force %d",
		JAR_CP_Title(jarKit.map),canEdit ? "Mission preparation" : "Current mission",jarKit.core);
	LoadoutLabel(m,"jarSubtitle",jarKitTitle);
	LoadoutLabel(m,"kitGuns",!gear ? "Campaign equipment" : canEdit ?
		"Choose two firearms" : "Last weapon selection");
	LoadoutLabel(m,"kitForce",point ? "Choose one Force upgrade" : "Learned Force powers");
	LoadoutLabel(m,"kitStances",teach ? "Learn a new style" : build ?
		"New single-saber style" : "Single-saber style");
	for (int i=0; i<JAR_LO_GUNS; ++i) {
		const jarMissionWeapon_t *gun = &jarMissionWeapons[i];
		const int selected = p->gear[0] == gun->id ? 1 : p->gear[1] == gun->id ? 2 : 0;
		const int available = gun->tier <= jarKit.tier;
		Com_sprintf(jarKitGuns[i],sizeof(jarKitGuns[i]),"%s%s",selected == 1 ? "1  " :
			selected == 2 ? "2  " : !available ? gun->tier == 2 ? "T2  " : "T3  " : "",gun->name);
		LoadoutLabel(m,va("kitGun%d",i),jarKitGuns[i]);
		LoadoutMark(m,va("kitGun%d",i),gear,available && canEdit,selected);
	}
	for (int i=0; i<JAR_LO_POWERS; ++i) {
		const int chosen = point && p->power == i;
		Com_sprintf(jarKitPowers[i],sizeof(jarKitPowers[i]),"%s   %d%s",
			jarMissionPowers[i].name,jarKit.ranks[i],chosen ? " +1" : "");
		LoadoutLabel(m,va("kitPower%d",i),jarKitPowers[i]);
		LoadoutMark(m,va("kitPower%d",i),1,point && jarKit.ranks[i] < 3,chosen);
	}
	VisibleControl(m,"kitBombs",gear ? qtrue : qfalse);
	for (int i=0; i<3; ++i) {
		LoadoutMark(m,va("kitBomb%d",i),gear,canEdit,p->gear[2] == jarMissionWeapons[JAR_LO_GUNS+i].id);
		LoadoutMark(m,va("kitStyle%d",i),1,canEdit && (styles & (1<<(SS_FAST+i))),p->style == SS_FAST+i);
	}
	VisibleControl(m,"kitIntro",!gear);
	VisibleControl(m,"kitNote",!gear);
	VisibleControl(m,"kitNote2",!gear);
	LoadoutLabel(m,"kitIntro",teach ? "Learn a second saber style" : build ?
		"Build a new lightsaber" : "Training and story equipment");
	LoadoutLabel(m,"kitNote",build ? "Single, dual and staff are now available." :
		teach ? "Choose Fast or Strong on the right." : "The mission provides your starting gear.");
	LoadoutLabel(m,"kitNote2",build ? "Edit your character to change hilts." :
		teach ? "Medium remains available." : "A new job opens equipment selection.");
	VisibleControl(m,"kitPlayer",canEdit);
	VisibleControl(m,"kitSource",canEdit);
	VisibleControl(m,"kitConfirm",canEdit);
	LoadoutCharacter(m);
	LoadoutLabel(m,"kitConfirm",jarKit.ready ? "Update choices" : "Ready");
	const char *status = !canEdit ? "Equipment and Force choices carry into your next mission." :
		jarKit.ready && !jarKitEdited ? "Ready. The host can start the mission. You can still change your choices." :
		build || teach ? "Select a style, then choose Ready to continue." :
		jarKit.map == JAR_CP_T2_DPRED ? "Dosuun starts unarmed. Your weapons are confiscated at the prison." :
		jarKit.tier < 3 && p->useProfile ? "Dual and staff sabers unlock after Bast Castle. Earlier missions use a single blade." :
		"Select a numbered gun to replace it. Your saber and pistol are included.";
	Q_strncpyz(jarKitStatus,status,sizeof(jarKitStatus));
	LoadoutLabel(m,"kitStatus",jarKitStatus);
}

static qboolean LoadoutAction(const char *name, char **args)
{
	const char *arg = NULL;
	int n = -1;
	if (Q_stricmpn(name,"jarLoadout",10))
		return qfalse;
	if (!Q_stricmp(name,"jarLoadoutView")) {
		if (Active())
			trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_loadout show\n");
		return qtrue;
	}
	if (!Active() || !jarKit.serial)
		return qtrue;
	jarMissionPick_t pick = jarKit.pick;
	if (!Q_stricmp(name,"jarLoadoutReady")) {
		if (JAR_LO_ValidPick(&jarKit,&pick))
			trap->Cmd_ExecuteText(EXEC_INSERT,va("cmd jar_loadout %d %d %d %d %d %d %d\n",
				jarKit.serial,pick.gear[0],pick.gear[1],pick.gear[2],pick.power,pick.style,pick.useProfile));
		jarKitEdited = qfalse;
		return qtrue;
	}
	if (!Q_stricmp(name,"jarLoadoutPlayer")) {
		if (Menus_FindByName("ingame_player")) {
			jarKit.pick.useProfile = 1;
			jarKitEdited = qtrue;
			sessionReturn = "jarMPLoadout";
			Open("ingame");
			Menus_ActivateByName("ingame_player");
		}
		return qtrue;
	}
	if (!Q_stricmp(name,"jarLoadoutSource"))
		pick.useProfile = !pick.useProfile;
	else {
		if (!String_Parse(args,&arg) || !JAR_LO_Read(arg,&n,1))
			return qtrue;
		if (!Q_stricmp(name,"jarLoadoutGun") && n<JAR_LO_GUNS) {
			const int gun = jarMissionWeapons[n].id;
			if (pick.gear[0] == gun || pick.gear[1] == gun) {
				jarKitSlot = pick.gear[1] == gun;
				return qtrue;
			}
			pick.gear[jarKitSlot] = gun;
			jarKitSlot ^= 1;
		} else if (!Q_stricmp(name,"jarLoadoutBomb") && n<JAR_LO_BOMBS)
			pick.gear[2] = jarMissionWeapons[JAR_LO_GUNS+n].id;
		else if (!Q_stricmp(name,"jarLoadoutForce") && n<JAR_LO_POWERS)
			pick.power = n;
		else if (!Q_stricmp(name,"jarLoadoutStyle") && n<3)
			pick.style = SS_FAST+n;
		else
			return qtrue;
	}
	if (JAR_LO_ValidPick(&jarKit,&pick)) {
		jarKit.pick = pick;
		jarKitEdited = qtrue;
	}
	return qtrue;
}
