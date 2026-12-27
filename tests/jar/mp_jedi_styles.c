// SPDX-License-Identifier: GPL-2.0-only
// Exercise the MP campaign stance policy without starting a server.
#include "game/b_local.h"
#include "game/g_jar_jedi_styles.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

level_locals_t level;
static gameImport_t imports;
gameImport_t *trap = &imports;
vmCvar_t d_JediAI;
static gentity_t actor;
static gclient_t client;
static gNPC_t brain;
static qboolean campaign, controlled;

qboolean JAR_CampaignActor(const gentity_t *self)
{
	return campaign && self == &actor;
}

qboolean JAR_MP_AutonomousNPC(const gentity_t *self)
{
	return self->s.eType == ET_NPC && self->client && self->NPC && !controlled;
}

static char trace[160];
static void QDECL Capture(const char *msg, ...)
{
	va_list args;
	va_start(args, msg);
	vsnprintf(trace, sizeof(trace), msg, args);
	va_end(args);
}

static void Setup(void)
{
	level.time = 900;
	level.gametype = GT_FFA;
	imports.Print = Capture;
	actor.s.number = MAX_CLIENTS;
	actor.s.eType = ET_NPC;
	actor.NPC_type = "cultist_saber_strong";
	actor.NPC = &brain;
	actor.client = &client;
	client.ps.weapon = WP_SABER;
	client.ps.fd.forcePowerLevel[FP_SABER_OFFENSE] = SS_STRONG;
	client.NPC_class = CLASS_REBORN;
	client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_PLAYER;
	client.saber[0].model[0] = 'a';
	client.saber[0].numBlades = 1;
	client.sess.saberLevel = SS_FAST;
	campaign = qtrue;
}

static void Stances(void)
{
	// SP's fixed styles ignore rank. The same names ending in 2 keep
	// their starting stance but use the usual rank logic on adjustment.
	static const struct {
		const char *name;
		int style;
	} variants[] = {
		{"cultist_saber", SS_FAST}, {"cultist_saber_throw", SS_FAST},
		{"cultist_saber_med", SS_MEDIUM}, {"cultist_saber_med_throw", SS_MEDIUM},
		{"cultist_saber_strong", SS_STRONG}, {"cultist_saber_strong_throw", SS_STRONG},
		{"cultist_saber_all", SS_NONE}, {"cultist_saber_all_throw", SS_NONE},
		{"reborn_new", SS_NONE}
	};
	for (int i = 0; i < ARRAY_LEN(variants); ++i) {
		char name[MAX_QPATH];
		const int fixed = variants[i].style;
		const int opening = fixed ? fixed : SS_MEDIUM;
		for (int numbered = 0; numbered <= 1; ++numbered) {
			snprintf(name, sizeof(name), "%s%s", variants[i].name, numbered ? "2" : "");
			actor.NPC_type = name;
			client.ps.fd.saberAnimLevel = opening;
			CHECK(JAR_JediCampaignStyle(&actor, opening, qtrue));
			CHECK(client.ps.fd.saberAnimLevel == opening && client.sess.saberLevel == SS_FAST);
			for (int request = SS_NONE; request <= SS_DESANN; ++request) {
				client.ps.fd.saberAnimLevel = opening;
				qboolean handled = JAR_JediCampaignStyle(&actor, request, qfalse);
				if (numbered && !strncmp(name, "cultist_", 8)) {
					CHECK(!handled && client.ps.fd.saberAnimLevel == opening);
				} else {
					int next = request < SS_FAST ? SS_FAST : request > SS_STRONG ? opening : request;
					CHECK(handled && client.ps.fd.saberAnimLevel == (fixed ? fixed : next));
				}
			}
		}
	}
	actor.NPC_type = "Cultist_Saber_Strong";
	CHECK(JAR_JediCampaignStyle(&actor, SS_FAST, qfalse));
	CHECK(client.ps.fd.saberAnimLevel == SS_STRONG);
}

static void Trace(void)
{
	CHECK(!trace[0]);
	d_JediAI.integer = 2;
	CHECK(JAR_JediCampaignStyle(&actor, SS_STRONG, qtrue));
	CHECK(strstr(trace, "type=Cultist_Saber_Strong source=spawn requested=3 chosen=3"));
	CHECK(JAR_JediCampaignStyle(&actor, SS_FAST, qfalse));
	CHECK(strstr(trace, "type=Cultist_Saber_Strong source=adjust requested=1 chosen=3"));
	d_JediAI.integer = 0;
}

static void Unchanged(void)
{
	client.ps.fd.saberAnimLevel = SS_MEDIUM;
	CHECK(!JAR_JediCampaignStyle(&actor, SS_STRONG, qtrue));
	CHECK(!JAR_JediCampaignStyle(&actor, SS_FAST, qfalse));
	CHECK(client.ps.fd.saberAnimLevel == SS_MEDIUM && client.sess.saberLevel == SS_FAST);
}

static void Masters(void)
{
	// Reinforcements can begin before the first Force update has
	// copied this stance into their MP session.
	client.NPC_class = CLASS_SHADOWTROOPER;
	client.sess.saberLevel = SS_NONE;
	static char names[][MAX_QPATH] = {"RebornMaster", "shadowtrooper", "ShadowTrooper2"};
	for (int i = 0; i < ARRAY_LEN(names); ++i) {
		const int opening = SS_STRONG - i;
		actor.NPC_type = names[i];
		client.ps.fd.saberAnimLevel = opening;
		CHECK(JAR_JediCampaignStyle(&actor, opening, qtrue));
		CHECK(!JAR_JediCampaignStyle(&actor, SS_FAST, qfalse));
		CHECK(client.ps.fd.saberAnimLevel == opening && client.sess.saberLevel == SS_NONE);
	}
	client.sess.saberLevel = SS_FAST;
	actor.NPC_type = "RebornMasterDual"; Unchanged();
	actor.NPC_type = "RebornMasterStaff"; Unchanged();
	actor.NPC_type = "rebornmaster";
	campaign = qfalse; Unchanged(); campaign = qtrue;
	client.saber[1].model[0] = 'b'; Unchanged(); client.saber[1].model[0] = 0;
	client.saber[0].numBlades = 2; Unchanged(); client.saber[0].numBlades = 1;
	client.saber[0].stylesForbidden = 1 << SS_STRONG; Unchanged(); client.saber[0].stylesForbidden = 0;
	client.NPC_class = CLASS_REBORN; Unchanged();
}

static void Boundaries(void)
{
	campaign = qfalse; Unchanged(); campaign = qtrue;
	level.gametype = GT_DUEL; Unchanged(); level.gametype = GT_FFA;
	actor.s.eType = ET_PLAYER; Unchanged(); actor.s.eType = ET_NPC;
	actor.r.svFlags = SVF_BOT; Unchanged(); actor.r.svFlags = 0;
	controlled = qtrue; Unchanged(); controlled = qfalse;
	brain.controlledTime = level.time + 1; Unchanged(); brain.controlledTime = 0;
	brain.behaviorState = BS_CINEMATIC; Unchanged(); brain.behaviorState = BS_DEFAULT;
	client.ps.m_iVehicleNum = 87; Unchanged(); client.ps.m_iVehicleNum = 0;
	client.playerTeam = NPCTEAM_PLAYER; Unchanged(); client.playerTeam = NPCTEAM_ENEMY;
	client.enemyTeam = NPCTEAM_NEUTRAL; Unchanged(); client.enemyTeam = NPCTEAM_PLAYER;
	client.NPC_class = CLASS_JEDI; Unchanged(); client.NPC_class = CLASS_REBORN;
	client.ps.weapon = WP_MELEE; Unchanged(); client.ps.weapon = WP_SABER;
	client.saber[0].model[0] = 0; Unchanged(); client.saber[0].model[0] = 'a';
	client.saber[1].model[0] = 'b'; Unchanged(); client.saber[1].model[0] = 0;
	client.saber[0].numBlades = 2; Unchanged(); client.saber[0].numBlades = 1;
	client.saber[0].saberFlags = SFL_TWO_HANDED; Unchanged(); client.saber[0].saberFlags = 0;
	client.saber[0].stylesForbidden = 1 << SS_STRONG; Unchanged(); client.saber[0].stylesForbidden = 0;
	client.ps.fd.forcePowerLevel[FP_SABER_OFFENSE] = 1; Unchanged();
	client.ps.fd.forcePowerLevel[FP_SABER_OFFENSE] = 3;
	CHECK(JAR_JediCampaignStyle(&actor, SS_STRONG, qtrue));
	actor.NPC_type = "cultist_saber_strong_extra"; Unchanged();
	actor.NPC_type = "reborn_staff"; Unchanged();
	actor.NPC_type = NULL; Unchanged();
}

int main(void)
{
	Setup();
	Stances();
	Trace();
	Boundaries();
	Masters();
	return 0;
}
