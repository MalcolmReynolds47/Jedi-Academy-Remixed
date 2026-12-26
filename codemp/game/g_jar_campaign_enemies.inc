// SPDX-License-Identifier: GPL-2.0-only
// Included by NPC_spawn.c. Change only the resolved template of an ordinary
// BSP wave. The native spawner keeps its trigger, position and checkpoint ID.
extern char NPCParms[];

typedef enum { CR_RIFLE, CR_GUNNER, CR_SABER, CR_MASTER, CR_FORCE } jarEnemyRole_t;
typedef struct {
	const char *name, *model, *skin;
	jarEnemyRole_t role;
	int height;
	uint32_t fingerprint;
} jarEnemyTemplate_t;

// Audited retail humanoids with the normal player width, TEAM_ENEMY and
// TEAM_PLAYER as their enemy. FNV-1a covers each COM_Compress'd definition
// from opening to closing brace. Reject altered definitions on either side
// of a roll, including friendly overrides, new scripts and different bounds.
// STOFFICERALT has conflicting stock definitions in separate files. Leave
// that special alternate-fire role untouched regardless of mount order.
static const jarEnemyTemplate_t jarEnemies[] = {
	{"stormtrooper", "stormtrooper", "default", CR_RIFLE, 64, 0xe0abfe04u},
	{"stormtrooper2", "stormtrooper", "default", CR_RIFLE, 64, 0xba472f65u},
	{"snowtrooper", "snowtrooper", "default", CR_RIFLE, 64, 0x0378f60fu},
	{"stormpilot", "stormpilot", "default", CR_RIFLE, 64, 0x43f1616bu},
	{"imperial", "imperial", "default", CR_RIFLE, 64, 0xaf4b0f2eu},
	{"impofficer", "imperial", "officer", CR_RIFLE, 64, 0xb74ece43u},
	{"granshooter", "gran", "sp", CR_RIFLE, 64, 0x748795efu},
	{"rodian", "rodian", "sp", CR_RIFLE, 64, 0x464fc3d8u},
	{"rodian2", "rodian", "sp", CR_RIFLE, 64, 0xa64e475fu},
	{"weequay", "weequay", "sp", CR_RIFLE, 64, 0xd47ecba5u},
	{"weequay2", "weequay", "sp", CR_RIFLE, 64, 0xa984822du},
	{"weequay3", "weequay", "sp", CR_RIFLE, 64, 0xe6735392u},
	{"weequay4", "weequay", "sp", CR_RIFLE, 64, 0x6aad2e15u},
	{"trandoshan", "trandoshan", "sp", CR_RIFLE, 64, 0xa37d543fu},
	{"human_merc", "human_merc", "default", CR_GUNNER, 64, 0xde75ca59u},
	{"human_merc_bow", "human_merc", "default", CR_GUNNER, 64, 0x01696b31u},
	{"human_merc_rep", "human_merc", "default", CR_GUNNER, 64, 0x08b214efu},
	{"human_merc_flc", "human_merc", "default", CR_GUNNER, 64, 0x3c6cc976u},
	{"impcommander", "imperial", "commander", CR_GUNNER, 64, 0xea65ec87u},
	{"stofficer", "stormtrooper", "officer", CR_GUNNER, 68, 0xc71e0b67u},
	{"stcommander", "stormtrooper", "officer", CR_GUNNER, 68, 0x5ecb1106u},
	{"cultist_saber", "cultist", "brown", CR_SABER, 64, 0x779f96efu},
	{"cultist_saber_med", "cultist", "brown", CR_SABER, 64, 0x3f417da7u},
	{"cultist_saber_strong", "cultist", "brown", CR_SABER, 64, 0xb37050e7u},
	{"cultist_saber_all", "cultist", "brown", CR_SABER, 64, 0x45196dd0u},
	{"cultist_saber_throw", "cultist", "brown", CR_SABER, 64, 0xb9f2b3acu},
	{"cultist_saber_med_throw", "cultist", "brown", CR_SABER, 64, 0xc5776f81u},
	{"cultist_saber_strong_throw", "cultist", "brown", CR_SABER, 64, 0x7f5c0a54u},
	{"cultist_saber_all_throw", "cultist", "brown", CR_SABER, 64, 0x95d42316u},
	{"cultist_saber2", "cultist", "brown", CR_SABER, 64, 0xc838f0fbu},
	{"cultist_saber_med2", "cultist", "brown", CR_SABER, 64, 0xc1904340u},
	{"cultist_saber_strong2", "cultist", "brown", CR_SABER, 64, 0xeb6ad5c7u},
	{"cultist_saber_all2", "cultist", "brown", CR_SABER, 64, 0x58e6db0fu},
	{"cultist_saber_med_throw2", "cultist", "brown", CR_SABER, 64, 0x33137a15u},
	{"cultist_saber_strong_throw2", "cultist", "brown", CR_SABER, 64, 0x9664e540u},
	{"cultist_saber_all_throw2", "cultist", "brown", CR_SABER, 64, 0x9dc3c898u},
	{"reborn_new2", "reborn_new", "blue", CR_SABER, 64, 0xbbdd7e50u},
	{"reborn_staff2", "reborn_new", "blue", CR_SABER, 64, 0x6a2a9dffu},
	{"reborn_dual2", "reborn_new", "blue", CR_SABER, 64, 0xec8fcc28u},
	{"reborn_new", "reborn_new", "default", CR_MASTER, 64, 0x780c21e2u},
	{"reborn_staff", "reborn_new", "red", CR_MASTER, 64, 0xd44cb6e0u},
	{"reborn_dual", "reborn_new", "red", CR_MASTER, 64, 0x104ace1eu},
	{"cultist_grip", "cultist", "default", CR_FORCE, 64, 0x606e9494u},
	{"cultist_drain", "cultist", "red", CR_FORCE, 64, 0x430ce598u},
	{"cultist_lightning", "cultist", "blue", CR_FORCE, 64, 0x63fda0e1u},
};
static qboolean jarEnemyAvailable[ARRAY_LEN(jarEnemies)];

static int JAR_CR_EnemyIndex(const char *name)
{
	for (int i = 0; i < ARRAY_LEN(jarEnemies); ++i)
		if (!Q_stricmp(jarEnemies[i].name, name))
			return i;
	return -1;
}

static qboolean JAR_CR_EnemyAsset(const char *path)
{
	fileHandle_t file = 0;
	int length = trap->FS_Open(path, &file, FS_READ);
	if (!file) return qfalse;
	trap->FS_Close(file);
	return length > 0;
}

static void JAR_CR_EnemyFingerprints(const char *p, uint32_t *hashes)
{
	qboolean seen[ARRAY_LEN(jarEnemies)] = {0};
	// Use exactly the definition order consulted by NPC_ParseParms. A second,
	// stock definition cannot make a modified first one safe.
	while (p) {
		const char *name = COM_ParseExt(&p, qtrue);
		if (!*name || !p) break;
		const int index = JAR_CR_EnemyIndex(name);
		const char *block = p;
		if (!SkipBracedSection(&p, 0) || !p) break;
		if (index < 0 || seen[index]) continue;
		seen[index] = qtrue;
		uint32_t hash = 2166136261u;
		while (block < p && *block <= ' ') ++block;
		for (; block < p; ++block) hash = JAR_CR_Byte(hash, (unsigned char)*block);
		hashes[index] = hash;
	}
}

static void JAR_CR_LoadEnemies(void)
{
	const jarCampaignRandom_t *settings = JAR_CampaignRandom();
	uint32_t hashes[ARRAY_LEN(jarEnemies)] = {0};
	int available = 0;
	memset(jarEnemyAvailable, 0, sizeof(jarEnemyAvailable));
	if (!settings || !(settings->flags & JAR_CR_ENEMIES)) return;
	JAR_CR_EnemyFingerprints(NPCParms, hashes);
	for (int index = 0; index < ARRAY_LEN(jarEnemies); ++index) {
		const jarEnemyTemplate_t *entry = &jarEnemies[index];
		if (hashes[index] != entry->fingerprint ||
			!JAR_CR_EnemyAsset(va("models/players/%s/model.glm", entry->model)) ||
			!JAR_CR_EnemyAsset(va("models/players/%s/model_%s.skin", entry->model, entry->skin)))
			continue;
		jarEnemyAvailable[index] = qtrue;
		++available;
	}
	if (developer.integer)
		trap->Print("Campaign enemy catalog admitted %d/%d\n", available, (int)ARRAY_LEN(jarEnemies));
}

static qboolean JAR_CR_Wave(const char *map, const char *name)
{
	// A trigger name can be inherited as an ICARUS alias. Preserve named
	// roles even without an explicit NPC_targetname. Hoth's field cleanup
	// script also addresses one numbered group directly.
	if (!Q_stricmp(map, "hoth2") && !Q_stricmp(name, "t72")) return qfalse;
	if (!Q_stricmpn(name, "squad", 5)) name += 5;
	else if (*name == 't' || *name == 'T') ++name;
	else return qfalse;
	if (!*name) return qfalse;
	for (; *name; ++name) if (*name < '0' || *name > '9') return qfalse;
	return qtrue;
}

static qboolean JAR_CR_EnemyPlacement(const gentity_t *spawner, const char *map)
{
	// Do not infer eligibility from parsed values. An empty kill target,
	// custom model, key, script, pilot or other unknown key also opts out.
	qboolean classname = qfalse, origin = qfalse;
	int flags = 0;
	if (spawner->NPC_targetname || spawner->script_targetname || spawner->message ||
		spawner->NPC_target || !VALIDSTRING(spawner->NPC_type) ||
		!VALIDSTRING(map) || !Q_stricmpn(map, "academy", 7) || !Q_stricmpn(map, "yavin", 5) ||
		!Q_stricmpn(map, "kor", 3) ||
		!Q_stricmp(map, "t2_dpred") || !Q_stricmp(map, "t2_trip"))
		return qfalse;
	for (int i = 0; i < level.numSpawnVars; ++i) {
		const char *key = level.spawnVars[i][0], *value = level.spawnVars[i][1];
		for (int j = 0; j < i; ++j)
			if (!Q_stricmp(key, level.spawnVars[j][0])) return qfalse;
		if (!Q_stricmp(key, "classname")) {
			if (Q_stricmp(value, spawner->classname)) return qfalse;
			classname = qtrue;
		} else if (!Q_stricmp(key, "origin")) {
			origin = qtrue;
		} else if (!Q_stricmp(key, "targetname")) {
			if (Q_stricmp(value, spawner->targetname) || !JAR_CR_Wave(map, value)) return qfalse;
		} else if (!Q_stricmp(key, "spawnflags")) {
			if (!JAR_CR_Number(value, &flags)) return qfalse;
		} else if (Q_stricmp(key, "angle") && Q_stricmp(key, "angles")) {
			return qfalse;
		}
	}
	// Some wrappers roll a random style and rewrite their original flags.
	// Never let that hide a cinematic, ceiling or non-solid placement.
	return classname && origin && !(flags & ~31) && flags == spawner->spawnflags &&
		!((flags & 1) && !Q_stricmp(spawner->classname, "NPC_Cultist"));
}

static const jarEnemyTemplate_t *JAR_CR_EnemySource(const char *type)
{
	// The wrappers use gameplay RNG to choose voice variants. Treat a
	// whole family as one input, including approval of all its variants.
	static const char *const variants[][4] = {
		{"stormtrooper", "stormtrooper2"}, {"weequay", "weequay2", "weequay3", "weequay4"}
	};
	for (int i = 0; i < ARRAY_LEN(variants); ++i) {
		const char *const *family = variants[i];
		int match = 0, ready = 1;
		for (int k = 0; k < ARRAY_LEN(variants[i]) && family[k]; ++k) {
			const int index = JAR_CR_EnemyIndex(family[k]);
			if (!Q_stricmp(type, family[k])) match = 1;
			if (index < 0 || !jarEnemyAvailable[index]) ready = 0;
		}
		if (match) return ready ? &jarEnemies[JAR_CR_EnemyIndex(family[0])] : NULL;
	}
	const int index = JAR_CR_EnemyIndex(type);
	return index >= 0 && jarEnemyAvailable[index] ? &jarEnemies[index] : NULL;
}

static void JAR_CR_RollEnemy(gentity_t *spawner)
{
	const jarCampaignRandom_t *settings = JAR_CampaignRandom();
	if (!settings || !(settings->flags & JAR_CR_ENEMIES)) return;
	const int ordinal = JAR_CW_MapOrdinal(spawner);
	const char *map = JAR_CampaignMapName();
	if (!ordinal || !JAR_CampaignActor(spawner) || !JAR_CR_EnemyPlacement(spawner, map)) return;
	const jarEnemyTemplate_t *source = JAR_CR_EnemySource(spawner->NPC_type);
	if (!source || ((spawner->spawnflags & 16) && source->role != CR_RIFLE && source->role != CR_GUNNER))
		return;
	const uint32_t decision = JAR_CR_Decision(settings, map, ordinal,
		settings->mode ? "npc-spawns-v2" : "npc-types-v1", settings->mode ? "" : source->name);
	const jarEnemyTemplate_t *best = NULL;
	uint32_t score = 0;
	for (int i = 0; i < ARRAY_LEN(jarEnemies); ++i) {
		const jarEnemyTemplate_t *entry = &jarEnemies[i];
		if (!jarEnemyAvailable[i] || entry->role != source->role || entry->height > source->height) continue;
		const uint32_t value = JAR_CR_Score(decision, entry->name);
		if (!best || value > score || (value == score && strcmp(entry->name, best->name) < 0)) {
			best = entry;
			score = value;
		}
	}
	if (!best) return;
	spawner->NPC_type = G_NewString(best->name);
	spawner->spawnflags &= ~15; // discard only the original wrapper's loadout bits
	if (developer.integer)
		trap->Print("Campaign enemy map %s ordinal %d source %s choice %s\n",
			map, ordinal, source->name, best->name);
}
