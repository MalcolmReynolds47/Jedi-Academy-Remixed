// A private local session runs the same modules as a listen server. GPL-2.0-only.
#include "qcommon/jar_mp_host_policy.h"

namespace {
struct SoloSetting {
	const char *name, *initial, *value;
	char saved[MAX_CVAR_VALUE_STRING];
};
SoloSetting soloSettings[] = {
	{"sv_maxclients", "8", "1"}, {"g_gametype", "0", "0"},
	{"jar_sandbox", "1", "1"}, {"fraglimit", "0", "0"},
	{"g_teamAutoJoin", "0", "1"},
	{"timelimit", "0", "0"}, {"g_doWarmup", "0", "0"},
	{"jar_hostCheats", "0", "1"}, {"sv_cheats", "1", "1"},
	{"jar_sharedEditing", "1", "1"}, {"jar_cleanupDisconnect", "0", "0"},
	{"jar_playerTools", "1", "1"}, {"jar_mapActorEditing", "1", "1"},
	{"jar_worldEditing", "1", "1"}, {"jar_worldAutoLoad", "1", "1"},
	{"jar_worldLoad", "", ""}, {"jar_worldSuffix", "", "solo"},
	{"jar_worldAutoSave", "120", "120"}
};
bool solo = false;

bool SoloMapName(const char *map) {
	if (!*map || strlen(map)+10 > MAX_QPATH || *map == '/') return false;
	for (const char *c = map; *c; ++c) {
		if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
		    (*c >= '0' && *c <= '9') || *c == '-' || *c == '_') continue;
		if (*c != '/' || !c[1] || c[1] == '/') return false;
	}
	return true;
}
}

qboolean SV_JARSoloActive(void) { return solo ? qtrue : qfalse; }

// Writing a config while playing solo must not save temporary overrides
// such as unrestricted editing and cheats as the next server's defaults.
const char *SV_JARSoloConfig(const char *name) {
	if (solo) for (const auto &setting : soloSettings)
		if (!Q_stricmp(name, setting.name)) return setting.saved;
	return nullptr;
}

void SV_JAREndSolo(void) {
	if (!solo) return;
	solo = false;
	for (const auto &setting : soloSettings) Cvar_Set(setting.name,setting.saved);
	Cvar_Set("sv_jarSolo", "0");
}

static void SV_JARSolo_f(void) {
	if (com_dedicated->integer || com_sv_running->integer || solo) {
		Com_Printf("Leave the current session before starting Solo Sandbox.\n");
		return;
	}
	const char *map = Cmd_Argv(1);
	const char *slot = Cmd_Argc() >= 3 ? Cmd_Argv(2) : "solo";
	if (!strcmp(slot,".")) slot = "";
	const char *seconds = Cmd_Argc() >= 4 ? Cmd_Argv(3) : "120";
	if (Cmd_Argc() < 2 || Cmd_Argc() > 4 || !SoloMapName(map) ||
	    !JAR_MP_WorldSuffix(slot) || !*seconds || strlen(seconds) > 4 ||
	    strspn(seconds,"0123456789") != strlen(seconds) || atoi(seconds) > 3600) {
		Com_Printf("Usage: jar_solo MAP [WORLD or .] [AUTOSAVE_SECONDS]\n");
		return;
	}
	char path[MAX_QPATH];
	Com_sprintf(path,sizeof(path),"maps/%s.bsp",map);
	if (FS_ReadFile(path,nullptr) <= 0) {
		Com_Printf("Can't find map %s\n",path);
		return;
	}
	for (auto &setting : soloSettings) {
		const cvar_t *var = Cvar_Get(setting.name,setting.initial,0);
		Q_strncpyz(setting.saved,var->string,sizeof(setting.saved));
	}
	solo = true;
	Cvar_Set("sv_jarSolo","1");
	for (const auto &setting : soloSettings) Cvar_Set(setting.name,setting.value);
	Cvar_Set("jar_worldSuffix",slot);
	Cvar_SetValue("jar_worldAutoSave",JAR_MP_AutosaveSeconds(atoi(seconds)));
	if (!atoi(seconds)) Cvar_Set("jar_worldAutoLoad", "0");
	Cvar_Set("ui_singlePlayerActive","0");
	Com_Printf("JA:R Solo Sandbox: %s, local only\n",map);
	SV_Map_f();
	if (!com_sv_running->integer) SV_JAREndSolo();
}
