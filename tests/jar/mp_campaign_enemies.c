// SPDX-License-Identifier: GPL-2.0-only
// Exercise the actual campaign enemy selector and the MP definition parser.
#include "game/g_local.h"
#include "game/g_jar_campaign.h"
#include "game/g_jar_campaign_world.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) {fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1);} } while (0)

static gameImport_t imports;
gameImport_t *trap = &imports;
level_locals_t level;
vmCvar_t developer;
char NPCParms[0x40000];
static jarCampaignRandom_t settings;
static int placement, copies;
static qboolean authored;
static const char *mission;
static gentity_t actor;
static char output[MAX_QPATH];

static void QDECL Print(const char *fmt, ...) { }
static void QDECL Error(int level, const char *fmt, ...) { abort(); }
void (QDECL *Com_Printf)(const char *, ...) = Print;
void (QDECL *Com_Error)(int, const char *, ...) = Error;
char *G_NewString(const char *text)
{
	++copies;
	Q_strncpyz(output, text, sizeof(output));
	return output;
}
const jarCampaignRandom_t *JAR_CampaignRandom(void) { return settings.flags ? &settings : NULL; }
const char *JAR_CampaignMapName(void) { return mission; }
int JAR_CW_MapOrdinal(const gentity_t *e) { return placement; }
qboolean JAR_CampaignActor(const gentity_t *e) { return authored; }

#include "game/g_jar_campaign_enemies.inc"

static void field(char *key, char *value)
{
	int n = level.numSpawnVars++;
	level.spawnVars[n][0] = key;
	level.spawnVars[n][1] = value;
}

static void setup(char *classname, char *type, char *flags)
{
	memset(&actor, 0, sizeof(actor));
	actor.classname = classname;
	actor.NPC_type = type;
	actor.spawnflags = atoi(flags);
	actor.targetname = "t12";
	copies = level.numSpawnVars = 0;
	field("classname", classname);
	field("origin", "10 20 30");
	field("targetname", actor.targetname);
	field("spawnflags", flags);
	mission = "t3_byss";
	placement = 12;
	authored = qtrue;
}

static void preserved(void)
{
	const char *type = actor.NPC_type;
	int flags = actor.spawnflags;
	JAR_CR_RollEnemy(&actor);
	CHECK(!copies && actor.NPC_type == type && actor.spawnflags == flags);
}

static void safety(void)
{
	static char *const linked[] = {
		"NPC_targetname", "script_targetname", "target", "target2", "NPC_target",
		"NPC_target2", "NPC_target4", "message", "spawnscript", "deathscript",
		"usescript", "painScript", "count", "delay", "wait", "NPC_type", "cameraGroup",
		"team", "parm1", "health", "noDelay", "model", "unknown", "classname", "targetname"
	};
	static char *const reserved[] = {"kyle", "jedi", "human_merc_key", "rebornmaster", "wampa",
		"player", "tavion", "swoop", "rocketTrooper2", "remote_sp", "rax", "stofficeralt", "unknown"};
	for (int i = 0; i < ARRAY_LEN(linked); ++i) {
		setup("NPC_Stormtrooper", "stormtrooper", "1");
		field(linked[i], "");
		preserved();
	}
	for (int i = 0; i < ARRAY_LEN(reserved); ++i) {
		setup("NPC_spawner", reserved[i], "0");
		preserved();
	}
	setup("NPC_Stormtrooper", "stormtrooper", "32"); preserved();
	setup("NPC_Stormtrooper", "stormtrooper", "64"); preserved();
	setup("NPC_Stormtrooper", "stormtrooper", "128"); preserved();
	setup("NPC_Cultist", "cultist_saber", "1"); preserved();
	setup("NPC_Reborn_New", "reborn_new", "16"); preserved();
	setup("NPC_Stormtrooper", "stormtrooper", "0");
	settings.flags = 0; preserved();
	settings.flags = JAR_CR_WEAPONS; preserved();
	settings.flags = JAR_CR_ENEMIES;
	placement = 0; preserved();
	placement = 4;
	authored = qfalse; preserved();
	authored = qtrue;
	mission = "academy1"; preserved();
	mission = "yavin2"; preserved();
	mission = "kor2"; preserved();
	mission = "t2_dpred"; preserved();
	mission = "t2_trip"; preserved();
	mission = "hoth2";
	level.spawnVars[2][1] = actor.targetname = "t72"; preserved();
	level.spawnVars[2][1] = actor.targetname = "boss_kyle"; preserved();
	level.spawnVars[2][1] = actor.targetname = "squad1_backup"; preserved();
	level.spawnVars[2][1] = actor.targetname = "t1";
	actor.script_targetname = "role"; preserved();
	actor.script_targetname = NULL;
	actor.spawnflags = 3; preserved();
	actor.spawnflags = 0;
	jarEnemyAvailable[JAR_CR_EnemyIndex("stormtrooper2")] = qfalse;
	preserved(); // A modified voice variant disables that whole wrapper family.
	jarEnemyAvailable[JAR_CR_EnemyIndex("stormtrooper2")] = qtrue;
}

static int roll(char *type, const char *map, int ordinal)
{
	setup("NPC_Stormtrooper", type, "16");
	mission = map;
	placement = ordinal;
	JAR_CR_RollEnemy(&actor);
	CHECK(copies == 1 && actor.spawnflags == 16 && !strcmp(actor.targetname, "t12"));
	int index = JAR_CR_EnemyIndex(actor.NPC_type);
	CHECK(index >= 0 && jarEnemyAvailable[index]);
	return index;
}

static void choices(void)
{
	int changes = 0, variation = 0;
	settings.seed = 42;
	settings.mode = 0;
	CHECK(roll("snowtrooper", "hoth2", 260) == JAR_CR_EnemyIndex("trandoshan"));
	CHECK(roll("human_merc", "t1_rail", 9) == JAR_CR_EnemyIndex("human_merc_rep"));
	settings.mode = 1;
	CHECK(roll("snowtrooper", "hoth2", 260) == JAR_CR_EnemyIndex("stormtrooper"));
	CHECK(roll("human_merc", "t1_rail", 9) == JAR_CR_EnemyIndex("human_merc_bow"));
	for (int s = 0; s < 128; ++s) {
		settings.seed = s ? s : 2147483647;
		settings.mode = 0;
		int fixed = roll("StormTrooper", "t3_byss", 1);
		CHECK(fixed == roll("stormtrooper2", "hoth3", 1207));
		CHECK(roll("Weequay", "t1_sour", 1) == roll("weequay4", "t1_rail", 2));
		CHECK(fixed == roll("stormtrooper", "t3_byss", 34));
		if (strcmp(jarEnemies[fixed].name, "stormtrooper")) ++changes;
		settings.mode = 1;
		int first = roll("stormtrooper", "t3_byss", 22);
		CHECK(first == roll("StormTrooper2", "t3_byss", 22));
		variation += first != roll("stormtrooper", "t3_byss", 23);
		for (int i = 0; i < ARRAY_LEN(jarEnemies); ++i) {
			const jarEnemyTemplate_t *source = &jarEnemies[i];
			setup("NPC_spawner", (char *)source->name, "2");
			settings.mode = s & 1;
			JAR_CR_RollEnemy(&actor);
			CHECK(copies == 1 && !actor.spawnflags);
			int index = JAR_CR_EnemyIndex(actor.NPC_type);
			CHECK(index >= 0 && jarEnemies[index].role == source->role &&
				jarEnemies[index].height <= source->height);
		}
	}
	CHECK(changes && variation);
}

// Optional retail check. The Python driver streams file names followed by
// definitions from the local PK3s. Nothing is extracted or written to disk.
static char media[2048][MAX_QPATH];
static int paths, openFiles;
static int openMedia(const char *path, fileHandle_t *file, fsMode_t mode)
{
	CHECK(mode == FS_READ);
	*file = 0;
	for (int i = 0; i < paths; ++i) {
		if (!Q_stricmp(media[i], path)) {
			*file = 1;
			++openFiles;
			return 1;
		}
	}
	return -1;
}

static void closeMedia(fileHandle_t file)
{
	CHECK(file == 1 && openFiles == 1);
	--openFiles;
}

static int catalog(void)
{
	char line[MAX_QPATH+2];
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!*line) break;
		CHECK(paths < ARRAY_LEN(media) && strlen(line) < MAX_QPATH);
		Q_strncpyz(media[paths], line, MAX_QPATH);
		++paths;
	}
	size_t length = fread(NPCParms, 1, sizeof(NPCParms), stdin);
	CHECK(!ferror(stdin) && length > 0 && length < sizeof(NPCParms));
	NPCParms[length] = 0;
	COM_Compress(NPCParms);
	settings.flags = JAR_CR_ENEMIES;
	imports.FS_Open = openMedia;
	imports.FS_Close = closeMedia;
	JAR_CR_LoadEnemies();
	CHECK(!openFiles);
	for (int i = 0; i < ARRAY_LEN(jarEnemies); ++i)
		printf("%s\t%d\n", jarEnemies[i].name, (int)jarEnemyAvailable[i]);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "--catalog")) return catalog();
	CHECK(argc == 1);
	uint32_t first[ARRAY_LEN(jarEnemies)] = {0}, both[ARRAY_LEN(jarEnemies)] = {0};
	int index = JAR_CR_EnemyIndex("stormtrooper");
	settings.flags = JAR_CR_ENEMIES;
	strcpy(NPCParms, "StormTrooper { playerTeam TEAM_PLAYER }\n");
	JAR_CR_EnemyFingerprints(NPCParms, first);
	strcat(NPCParms, "stormtrooper { playerTeam TEAM_ENEMY }\n");
	JAR_CR_EnemyFingerprints(NPCParms, both);
	CHECK(index >= 0 && first[index] && first[index] == both[index]);
	JAR_CR_LoadEnemies();
	for (int i = 0; i < ARRAY_LEN(jarEnemies); ++i) {
		CHECK(!jarEnemyAvailable[i] && JAR_CR_EnemyIndex(jarEnemies[i].name) == i);
		jarEnemyAvailable[i] = qtrue;
	}
	safety();
	choices();
	settings.flags = 0;
	JAR_CR_LoadEnemies();
	for (int i = 0; i < ARRAY_LEN(jarEnemies); ++i) CHECK(!jarEnemyAvailable[i]);
	printf("Campaign enemy safety, two modes and %d templates across 128 seeds passed.\n", (int)ARRAY_LEN(jarEnemies));
	return 0;
}
