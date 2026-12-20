// SPDX-License-Identifier: GPL-2.0-only
// Only replace known missing references in the authored campaign. A mounted
// add-on supplying an original script always wins over a fallback.

typedef struct {
	const char *map, *classname;
	int behavior;
	const char *missing, *replacement;
} jarRetailScript_t;

static const jarRetailScript_t jarRetailScripts[] = {
	// Hoth supplies its own low-visibility run to SET_PARM1.
	{"maps/hoth2.bsp", "NPC_Snowtrooper", BSET_SPAWN,
	 "common/nav_goto_lowvis", "hoth2/nav_goto_lowvis"},
	// The second stand-in becomes visible during findRacto.
	{"maps/t2_rogue.bsp", "NPC_Player", BSET_SPAWN,
	 "vjun3/invisibleNotSolid", "vjun3/invisiblenonsolid"},
	// Both the Hoth and Byss field-off scripts play only this switch sound.
	// The target's paired func_usable still switches the field itself.
	{"maps/t2_rogue.bsp", "target_scriptrunner", BSET_USE,
	 "t3_rogue/field_off", "t3_byss/field_off"},
	// The dropped cultist uses the same non-chasing entry as the other reinforcements.
	{"maps/t3_stamp.bsp", "NPC_Cultist_Saber", BSET_SPAWN,
	 "no_react", "t3_stamp/no_react"},
	// The two owner-only flags are later cleared in yavin1/howlers_talk.
	{"maps/yavin1b.bsp", "NPC_Monster_Howler", BSET_SPAWN,
	 "yavin1/spawn_silent", "kor1/spawn_silent"}
};

static qboolean JAR_RetailScriptPresent(const char *name) {
	char path[MAX_QPATH];
	fileHandle_t file = 0;
	Com_sprintf(path,sizeof(path),"scripts/%s.ibi",name);
	trap->FS_Open(path,&file,FS_READ);
	if (!file) return qfalse;
	trap->FS_Close(file);
	return qtrue;
}

static void JAR_CampaignResolveScript(gentity_t *ent) {
	int i;
	if (!level.spawning || level.mBSPInstanceDepth || !JAR_CampaignActive() ||
		!ent || !VALIDSTRING(ent->classname)) return;

	// Rift's three squad members name a target_counter as a death script.
	// Use the NPC death target so the third kill enables the dialogue trigger.
	if (ent->behaviorSet[BSET_DEATH] && !Q_stricmp(level.mapname,"maps/t3_rift.bsp") &&
		!Q_stricmp(ent->classname,"NPC_Reborn_New") && VALIDSTRING(ent->targetname) &&
		!Q_stricmp(ent->targetname,"squad7") && !VALIDSTRING(ent->NPC_target) &&
		!Q_stricmp(ent->behaviorSet[BSET_DEATH],"feelsright_counter")) {
		const char *name = ent->behaviorSet[BSET_DEATH];
		gentity_t *counter = G_Find(NULL,FOFS(targetname),name);
		if (counter && VALIDSTRING(counter->classname) && !Q_stricmp(counter->classname,"target_counter") &&
			counter->count == 3 && VALIDSTRING(counter->target) && !Q_stricmp(counter->target,"t830") &&
			!G_Find(counter,FOFS(targetname),name) && !JAR_RetailScriptPresent(name)) {
			ent->NPC_target = ent->behaviorSet[BSET_DEATH];
			ent->behaviorSet[BSET_DEATH] = NULL;
		}
	}
	if (!ent->behaviorSet[BSET_USE] && !ent->behaviorSet[BSET_SPAWN]) return;
	for (i = 0; i < ARRAY_LEN(jarRetailScripts); ++i) {
		const jarRetailScript_t *item = &jarRetailScripts[i];
		const char *script = ent->behaviorSet[item->behavior];
		if (!script || Q_stricmp(script,item->missing) || Q_stricmp(level.mapname,item->map) ||
			Q_stricmp(ent->classname,item->classname)) continue;
		if (!JAR_RetailScriptPresent(item->missing) && JAR_RetailScriptPresent(item->replacement))
			ent->behaviorSet[item->behavior] = G_NewString(item->replacement);
		return;
	}
}
