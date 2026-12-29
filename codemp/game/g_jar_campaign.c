// SPDX-License-Identifier: GPL-2.0-only
// Campaign orchestration belongs to the game server. The client presents
// decisions and never supplies a map path, script name or another player's ID.
#include "g_local.h"
#include "g_jar_campaign.h"
#include "g_jar_saber_lock.h"
#include "anims.h"
#include "jar_campaign_menu.h"
#include "g_jar_campaign_save.inc"
#include "g_jar_campaign_world.h"
#include "g_jar_offline_party.h"

enum { STORY_OBJECTIVES = 64, STORY_KEYS = 32, STORY_SETUP_MS = 350 };
enum { RECOVERY_NONE, RECOVERY_RETRY, RECOVERY_EARLIER, RECOVERY_START, RECOVERY_RESUME, RECOVERY_LOAD, RECOVERY_WORKER };
typedef struct {
    char name[MAX_QPATH];
    int status, visible;
} storyItem_t;
typedef struct {
    storyItem_t objective[STORY_OBJECTIVES], key[STORY_KEYS];
    int objectives, keys;
} storyJournal_t;

typedef struct {
    qboolean active, started, restoring, opened, scene, changing, autosave;
    int current, lead, host, start, enterAt, failure, statusUntil, serial, pending;
    int gear, gearDeadline, departure, checkpoint, actions, saberOwner, shownRoster;
    int record[MAX_CLIENTS], down[MAX_CLIENTS], rescuer[MAX_CLIENTS], since[MAX_CLIENTS];
    int encounterAt, encounterPlayers, encounterSerial, encounterCursor;
    int renewAt[MAX_CLIENTS], hintAt[MAX_CLIENTS], followAt[MAX_CLIENTS];
    qboolean sceneBody[MAX_CLIENTS];
    int autoAt, autoAttempts, saveSlot, restoreSlot, retrySlot, savedAt, loadSlot, nextSlots;
    int bountyNext;
    qboolean bountyFormed;
    qboolean checkpointPending, resumeEmpty, retryWaiting, shownEditable;
    int recovery, earlyUntil;
    qboolean earlyFailure, arrivalValid, arrivalPending, retryUncertain, recoveredSelection, managed;
    jarCampaignSave_t arrival;
    // Freeze a debrief or either finale before players leave, rejoin or
    // change equipment while the autosave is temporarily unavailable.
    jarCampaignSave_t result;
    char resultStamp[JAR_CS_STAMP];
    int resultNext, resultAttempts;
    char party[17], status[MAX_QPATH];
    char autoPin[JAR_CS_STAMP];
    jarCampaignSave_t save;
    storyPersonal_t personal[JAR_CS_RECORDS];
    int restoreRecords;
    void *restoreWorld;
    storyJournal_t journal;
} story_t;
static story_t story;

qboolean JAR_CampaignRestoring(void) { return story.active && story.restoring; }

// The party organizer keeps the same character after moving their game
// between a private session and a co-op port. Nobody else can claim it.
static const char organizer[] = "00000000000000000000000000000001";

qboolean JAR_CampaignActive(void) { return story.active; }
// Entity placement, audio and the shot sequence use the rules that built
// this map. A later host edit must never reroll them in an existing world.
const jarCampaignRandom_t *JAR_CampaignRandom(void) {
    return story.active && story.save.random.flags ? &story.save.random : NULL;
}

// Only movement and the client view can safely consume an edit immediately.
// A zero mask is an explicit Off, including on a previously randomized map.
const jarCampaignRandom_t *JAR_CampaignLiveRules(void) {
    if (!story.active) return NULL;
    return story.save.hasOverride ? &story.save.overrideRules : &story.save.random;
}

const char *JAR_CampaignMapName(void) {
    return story.active ? JAR_CP_MapName(story.current) : "";
}

uint32_t JAR_CampaignNextShot(void) {
    const jarCampaignRandom_t *r = JAR_CampaignRandom();
    return r && (r->flags & JAR_CR_SHOTS) && r->mode ? story.save.nextShot++ : 0;
}

qboolean JAR_CampaignBetweenMissions(void) {
    // A direct exit can go straight to travel without sending a menu.
    // Protect the outgoing kit as soon as the script accepts the exit,
    // including later targets of the same trigger. A loaded result has
    // a menu but no live exit trigger.
    return story.active && (story.opened || JAR_CM_BetweenMissions(&story.save.progress,
        story.pending, story.gear >= 0 ? JAR_CM_GEAR : 0));
}

qboolean JAR_CampaignWaiting(void) {
    return story.active && (!story.started || story.changing || JAR_CampaignBetweenMissions());
}

static qboolean Playing(int n) {
    return n >= 0 && n < level.maxclients && g_entities[n].inuse && g_entities[n].client &&
        level.clients[n].pers.connected == CON_CONNECTED && level.clients[n].sess.sessionTeam != TEAM_SPECTATOR &&
        !(g_entities[n].r.svFlags & SVF_BOT);
}

#include "g_jar_scene_vote.inc"

static int PartySize(void) {
    int count = 0;
    for (int n=0; n<level.maxclients; ++n) if (Playing(n)) ++count;
    return count;
}

// Stable across seat changes and checkpoint restores within this party.
int JAR_CampaignRecord(const gentity_t *player) {
    const int n = player ? player->s.number : -1;
    return story.active && Playing(n) && player == &g_entities[n] ? story.record[n] : -1;
}

static int Host(void) {
    int host = trap->Cvar_VariableIntegerValue("jar_campaignHost");
    return Playing(host) ? host : -1;
}

gentity_t *JAR_CampaignLeader(void) {
    return story.active && Playing(story.lead) ? &g_entities[story.lead] : NULL;
}

static void AssignLead(int slot) {
    if (story.lead != slot && story.lead >= 0) {
        gentity_t *old = &g_entities[story.lead];
        if (story.started && !story.restoring && slot>=0) {
            gentity_t *next = &g_entities[slot];
            trap->JAR_ICARUSHandoff(story.lead,slot);
            JAR_SceneHandoff(story.lead,slot);
            next->count = old->count;
            if (JAR_SceneActive()) {
                // Preserve the mark in the current shot and any running animation.
                vec3_t origin;
                VectorCopy(old->client->ps.origin,origin);
                JAR_CampaignPlace(next,origin,old->client->ps.viewangles);
                VectorCopy(old->client->ps.velocity,next->client->ps.velocity);
                next->client->ps.legsAnim = old->client->ps.legsAnim;
                next->client->ps.legsTimer = old->client->ps.legsTimer;
                next->client->ps.torsoAnim = old->client->ps.torsoAnim;
                next->client->ps.torsoTimer = old->client->ps.torsoTimer;
            }
            trap->Print("Campaign protagonist handoff %i to %i\n",story.lead,slot);
        }
        old->targetname = old->script_targetname = NULL;
    }
    story.lead = slot;
    if (slot < 0) return;
    gentity_t *lead = &g_entities[slot];
    lead->targetname = lead->script_targetname = "player";
    trap->ICARUS_AssociateEnt((sharedEntity_t *)lead);
}

static void UpdateMenu(void);
static void Failure(const char *reason);
static void RetryNotice(int n);
static void RememberCheckpoint(int slot, const jarCampaignSave_t *save, qboolean uncertain);
#include "g_jar_campaign_result.inc"
#include "g_jar_party.inc"

// The client uses a separate bit to hide file operations from a substitute.
static jarCampaignMenu_t Menu(int n) {
    jarCampaignMenu_t row;
    row.progress = story.save.progress;
    row.serial = story.serial;
    row.host = n == Decision();
    row.pending = story.pending;
    return row;
}

// These maps contain only briefings and films. Short gaps between two
// movies are still part of the same sequence.
static qboolean PlayableChapter(void) {
    return story.current != JAR_CP_YAVIN1 && story.current != JAR_CP_T1_INTER &&
        !(story.current >= JAR_CP_ACADEMY1 && story.current <= JAR_CP_ACADEMY6);
}

static qboolean PartyInMission(void) {
    return story.started && !story.restoring && !story.changing && !story.failure && !story.opened &&
        !story.save.progress.ending && !story.save.progress.selecting && PlayableChapter();
}

// Settings are also available during introductions and briefings. Movement
// and view effects already have their own map and cutscene eligibility checks.
static qboolean TerminalObjectiveFailed(void);
static qboolean RulesEditable(void) {
    return level.maxclients > 1 && !JAR_CampaignWaiting() && !story.restoring &&
        !story.failure && !story.resumeEmpty && !story.retryWaiting && !TerminalObjectiveFailed() &&
        story.departure < 0 && story.saveSlot < 0 && story.loadSlot < 0 &&
        !story.autosave && !story.checkpointPending;
}

static int PartyRoles(void) {
    const int host = Host();
    int roles = 0;
    for (int i=0; i<level.maxclients && i<JAR_CM_SEATS; ++i) {
        if (!Playing(i)) continue;
        int flags = JAR_CM_PRESENT;
        if (i==story.lead) flags |= JAR_CM_LEAD;
        if (i==host) flags |= JAR_CM_OWNER;
        if (!Standing(i)) flags |= JAR_CM_DOWN;
        roles |= flags << (4*i);
    }
    return roles;
}

static void SendMenu(int n) {
    char data[JAR_CM_ROW_BYTES];
    jarCampaignMenu_t row = Menu(n);
    if (!Playing(n) || !JAR_CM_Format(data, sizeof(data), &row)) return;
    int actions = story.actions;
    if (row.host && n != Host()) actions |= JAR_CM_SUBSTITUTE;
    if (row.host && n == Host() && level.maxclients > 1 && (actions & 8)) actions |= 16;
    if (story.result.progress.ending) {
        const qboolean canRetry = row.host && n == Host() && story.resultAttempts >= STORY_RESULT_ATTEMPTS;
        actions = canRetry ? JAR_CM_RETRY_FINAL : JAR_CM_WAIT_FINAL;
    }
    // Direct travel has no decision row. Tell prediction to stop on the
    // outgoing map without advertising an equipment or mission choice.
    char state[8] = "";
    if (story.opened && !JAR_CM_BetweenMissions(&row.progress, row.pending, actions))
        Com_sprintf(state,sizeof(state)," %d",JAR_CM_DEPARTING);
    else if (story.retryWaiting && !story.changing)
        Com_sprintf(state,sizeof(state)," %d",story.earlyFailure ? JAR_CM_RETRY_PAUSED : JAR_CM_RETRY_WAITING);
    trap->SendServerCommand(n, va("jar_mission \"%s\" %d %d %d%s", data, actions,
        !story.failure && PlayableChapter() && story.lead >= 0 && n != story.lead, PartyRoles(), state));
    const jarCampaignRandom_t *generated = &story.save.random, *target = JAR_CampaignLiveRules();
    trap->SendServerCommand(n, va("jar_rules %d %d %d:%d:%d %d:%d:%d %d", row.serial,
        n == Host() && RulesEditable(), generated->flags, generated->seed, generated->mode,
        target->flags, target->seed, target->mode, JAR_CampaignMovementSupported()));
}

static void UpdateMenu(void) {
    story.serial = (story.serial < INT_MAX ? story.serial+1 : 1);
    for (int n=0; n<level.maxclients; ++n) SendMenu(n);
}

static qboolean Token(const char *s) {
    if (!s || !*s) return qfalse;
    for (int i=0; s[i]; ++i)
        if (i >= MAX_QPATH-1 || !((s[i]>='A' && s[i]<='Z') || (s[i]>='a' && s[i]<='z') ||
            (s[i]>='0' && s[i]<='9') || s[i]=='_')) return qfalse;
    return qtrue;
}

static storyItem_t *Find(storyItem_t *items, int *count, int max, const char *name, qboolean create) {
    if (!Token(name)) return NULL;
    for (int i=0; i<*count; ++i) if (!Q_stricmp(items[i].name, name)) return &items[i];
    if (!create || *count >= max) return NULL;
    storyItem_t *entry = &items[(*count)++];
    Q_strncpyz(entry->name, name, sizeof(entry->name));
    return entry;
}

static storyItem_t *Objective(const char *name, qboolean create) {
    return Find(story.journal.objective, &story.journal.objectives, STORY_OBJECTIVES, name, create);
}

int JAR_CampaignObjectiveStatus(const char *name) {
    if (!Q_stricmp(name,"LIGHTSIDE_OBJ")) return story.save.progress.side;
    storyItem_t *item = Objective(name, qfalse);
    return item ? item->status : 0;
}

qboolean JAR_CampaignKey(const char *name, int delta) {
    if (!story.active) return qfalse;
    storyItem_t *key = Find(story.journal.key, &story.journal.keys, STORY_KEYS, name, delta > 0);
    if (!key || (delta <= 0 && !key->status)) return qfalse;
    if (delta) key->status = delta > 0;
    return qtrue;
}

static void SendObjectives(int n) {
    char message[900] = "jar_goals";
    int shown = 0;
    if (n >= 0 && !Playing(n)) return;
    for (int i=0; i<story.journal.objectives; ++i) {
        storyItem_t *item = &story.journal.objective[i];
        if (!item->visible) continue;
        if (strlen(message)+strlen(item->name)+4 >= sizeof(message)) {
            trap->SendServerCommand(n, message);
            Q_strncpyz(message, "jar_moregoals", sizeof(message));
        }
        Q_strcat(message, sizeof(message), va(" %i %s", item->status, item->name));
        ++shown;
    }
    if (shown || !Q_stricmp(message,"jar_goals")) trap->SendServerCommand(n, message);
}

void JAR_CampaignReleaseCheckpoint(void) {
    free(story.restoreWorld);
    story.restoreWorld = NULL;
}

// A replay can revisit the choice on Taspir, never a different ending
// on Korriban or a mission from another tier or completed route.
static qboolean SameChapter(const jarCampaignProgress_t *p) {
    const jarCampaignProgress_t *active = &story.save.progress;
    return p->current == story.current && p->completed == active->completed &&
        p->tier == active->tier && p->selecting == active->selecting &&
        p->ending == active->ending && (p->side == active->side ||
        (story.current == JAR_CP_TASPIR2 && p->side == JAR_CP_UNDECIDED));
}

// Keep the exact validated world until the party has reconnected. Never
// reopen its slot after assigning characters or during the join window.
static qboolean ReadCheckpoint(int slot, const char *wanted, const char *backup) {
    void *world = malloc(JAR_CS_WORLD_MAX);
    if (!world) return qfalse;
    int changed = 0;
    const int read = *wanted || story.recovery != RECOVERY_NONE ?
        JAR_CS_ReadQueued(story.party,slot,wanted,backup,
            story.recovery == RECOVERY_START || story.recovery == RECOVERY_LOAD,
            &story.save,world,JAR_CS_WORLD_MAX,&changed) :
        JAR_CS_Read(story.party,slot,&story.save,world,JAR_CS_WORLD_MAX);
    if (!read ||
        story.save.progress.current != story.current ||
        (story.save.worldBytes && !JAR_CS_PartySupported(story.save.worldVersion))) {
        free(world);
        return qfalse;
    }
    JAR_CS_KeepRecoveredAuto(slot,&story.save,changed || story.recovery == RECOVERY_EARLIER,story.autoPin);
    if (changed) {
        story.recoveredSelection = qtrue;
        trap->Print("Campaign recovered a different checkpoint generation. Keeping its original rules.\n");
    }
    if (!story.save.worldBytes) {
        free(world);
        story.arrival = story.save;
        story.arrivalValid = qtrue;
    } else {
        story.arrivalValid = JAR_CS_Arrival(story.party,slot,&story.save,&story.arrival,0) &&
            SameChapter(&story.arrival.progress);
        void *compact = realloc(world,story.save.worldBytes);
        story.restoreWorld = compact ? compact : world;
        // New arrivals can append records before the original envelope
        // is decoded. Keep its bounds independent of these late joins.
        story.restoreRecords = story.save.records;
    }
    return qtrue;
}

// A replacement dedicated worker must reopen the same generation as
// this party, even after travel, a manual load or a change of seed.
// This private engine field never enters serverinfo or a user's profile.
static void RememberCheckpoint(int slot, const jarCampaignSave_t *save, qboolean uncertain) {
    if (!story.managed) return;
    char text[128];
    JAR_CS_WorkerSelection(text,sizeof(text),story.party,slot,save,story.autoPin,uncertain);
    trap->Cvar_Set("jar_campaignWorkerCheckpoint",text);
}

void JAR_CampaignBegin(const char *map) {
    JAR_CampaignReleaseCheckpoint();
    memset(&story,0,sizeof(story));
    memset(&sceneVote,0,sizeof(sceneVote));
    story.lead = story.shownRoster = story.host = story.start = story.pending = story.gear = story.departure = -1;
    story.saberOwner = -1;
    story.restoreSlot = story.saveSlot = story.loadSlot = -1;
    // The map clock can restart at zero on every load. Bind a pending
    // confirmation or mission choice to this server generation instead.
    story.serial = (trap->Cvar_VariableIntegerValue("sv_serverid") & 0x3fffffff) + 1;
    for (int n=0; n<MAX_CLIENTS; ++n) story.record[n] = story.rescuer[n] = -1;
    story.current = JAR_CP_MapId(map);
    story.active = trap->Cvar_VariableIntegerValue("jar_campaign") && story.current >= 0 &&
        level.gametype == GT_FFA && level.maxclients <= JAR_CS_PLAYERS;
    JAR_LoadoutInit(story.active ? story.current : JAR_CP_INVALID);
    // Public immutable summary for initial gamestates and late joins. The
    // input is a separate worker setting, never userinfo or a client command.
    trap->Cvar_Register(NULL,"jar_remix","",CVAR_SERVERINFO | CVAR_ROM);
    trap->Cvar_Set("jar_remix","");
    if (!story.active) return;
    // A directly launched server lacks the managed worker's serverinfo
    // registration. Clients need the campaign flag during their first load
    // to choose the right clips and suppress the retail player popup.
    trap->Cvar_Register(NULL,"jar_campaign","",CVAR_SERVERINFO);
    trap->Cvar_VariableStringBuffer("jar_campaignParty",story.party,sizeof(story.party));
    if (!*story.party) Q_strncpyz(story.party,"local",sizeof(story.party));
    JAR_CP_New(&story.save.progress);
    // Consume the worker's selection once, including on a failed open.
    // Direct launches have no queued stamp and use the ordinary journal.
    char wanted[JAR_CS_STAMP], backup[JAR_CS_STAMP];
    trap->Cvar_Register(NULL,"jar_campaignRestartStamp","",CVAR_INTERNAL | CVAR_ROM);
    trap->Cvar_Register(NULL,"jar_campaignBackupStamp","",CVAR_INTERNAL | CVAR_ROM);
    trap->Cvar_Register(NULL,"jar_campaignPriorAuto","",CVAR_INTERNAL | CVAR_ROM);
    trap->Cvar_VariableStringBuffer("jar_campaignRestartStamp",wanted,sizeof(wanted));
    trap->Cvar_VariableStringBuffer("jar_campaignBackupStamp",backup,sizeof(backup));
    if (*wanted) trap->Cvar_VariableStringBuffer("jar_campaignPriorAuto",story.autoPin,sizeof(story.autoPin));
    const int recovery = trap->Cvar_VariableIntegerValue("jar_campaignRecovery");
    char worker[128];
    trap->Cvar_VariableStringBuffer("jar_campaignWorkerCheckpoint",worker,sizeof(worker));
    story.managed = *worker != 0;
    const qboolean replacing = !strcmp(worker,"recover") || !strcmp(worker,"uncertain");
    trap->Cvar_Set("jar_campaignRestartStamp","");
    trap->Cvar_Set("jar_campaignBackupStamp","");
    trap->Cvar_Set("jar_campaignPriorAuto","");
    trap->Cvar_Set("jar_campaignRecovery","0");
    const int loading = trap->Cvar_VariableIntegerValue("jar_campaignLoad");
    if (replacing && (!loading || !*wanted)) {
        trap->Error(ERR_DROP, "The campaign worker has no verified checkpoint to reopen.");
        return;
    }
    if (loading) {
        if (replacing) {
            // Unlike an explicit host load, never silently substitute a
            // newer or older bank when reopening a supervised worker.
            story.recovery = RECOVERY_WORKER;
            story.retryUncertain = !strcmp(worker,"uncertain");
            *backup = 0;
        } else if (recovery >= RECOVERY_RETRY && recovery <= RECOVERY_LOAD) story.recovery = recovery;
        int slot = trap->Cvar_VariableIntegerValue("jar_campaignSlot");
        if (!ReadCheckpoint(slot,wanted,backup)) {
            trap->Error(ERR_DROP, "The campaign save could not be read for this mission. Select another slot.");
            return;
        }
        story.restoring = story.save.worldBytes > 0;
        story.retrySlot = story.restoreSlot = slot;
        RememberCheckpoint(slot,&story.save,story.retryUncertain);
        if (replacing) trap->Print("Campaign worker resuming %s from slot %i.\n",map,slot);
        if (story.save.recovered) trap->Print("Campaign restored the last intact generation.\n");
    } else if (story.current != JAR_CP_YAVIN1) {
        trap->Error(ERR_DROP, "Start a new campaign on Yavin 4 or load an existing party.");
        return;
    } else if (level.maxclients > 1) {
        char start[64];
        // The engine captures the operator's request on map, never on
        // map_restart. A loaded journal always wins over either setting.
        trap->Cvar_VariableStringBuffer("jar_campaignEntryRandom",start,sizeof(start));
        if (*start && strcmp(start,"0") && !JAR_CR_Decode(start,&story.save.random)) {
            trap->Error(ERR_DROP,"Invalid campaign randomizer settings. Expected flags:seed:mode.");
            return;
        }
    }
    const jarCampaignRandom_t *r = JAR_CampaignRandom();
    if (r) {
        trap->Cvar_Set("jar_remix",va("%d:%d:%d",r->flags,r->seed,r->mode));
        trap->Print("Campaign randomizer flags %d seed %d mode %d next shot %u\n",
            r->flags,r->seed,r->mode,story.save.nextShot);
    }
    JAR_LoadoutProgress(&story.save.progress);
    trap->Print("Campaign ready %s, %d places, %d complete\n", map, level.maxclients, JAR_CP_Count(&story.save.progress));
}

static void CampaignAutosave(gentity_t *ent, gentity_t *other, gentity_t *activator) {
    if (!story.active || !story.started || story.restoring || story.failure || story.changing) return;
    story.checkpointPending = qtrue;
    story.autoAttempts = 0;
    story.autoAt = level.time + 100;
    story.checkpoint = ent->s.number;
}

extern void target_relay_use(gentity_t *,gentity_t *,gentity_t *);
extern void SP_target_delay(gentity_t *);

static void CampaignRelay(gentity_t *ent, gentity_t *other, gentity_t *activator) {
    if ((ent->flags & FL_INACTIVE) || ent->painDebounceTime>level.time) return;
    ent->painDebounceTime = level.time+(int)(ent->wait*1000.0f);
    target_relay_use(ent,other,activator);
}

// Running past the armed bomb destroys the entire train. Its script
// fades every screen to white and expects a mission restart.
static void CampaignTrainBomb(gentity_t *ent, gentity_t *other, gentity_t *activator) {
    Failure("MISSIONFAILED");
}

qboolean JAR_CampaignController(gentity_t *ent) {
    if (!story.active || !level.spawning) return qfalse;
    // The R5 must be over the hatch before its floor slides away.
    // Ordinary box overlap completes the goal while it still rests on the rim.
    if (story.current == JAR_CP_T1_SURPRISE && !level.mBSPInstanceDepth && !ent->radius &&
        !Q_stricmp(ent->classname,"waypoint_navgoal") && VALIDSTRING(ent->targetname) &&
        !Q_stricmp(ent->targetname,"droid_goal2"))
        ent->radius = 4;
    if (story.current == JAR_CP_YAVIN2 && level.maxclients > 1 && !level.mBSPInstanceDepth && ent->targetname) {
        // A teammate may still be outside when the player enters the
        // remote room. Retire the introduction and leave the door usable.
        if (!Q_stricmp(ent->classname,"target_deactivate") && !Q_stricmp(ent->targetname,"deactivateFirstDoor") &&
            ent->target && !Q_stricmp(ent->target,"t530"))
            ent->target = "run_startkyleintro2";
        // The first player through the range trips a one-shot close
        // switch. Keep this door open after Kyle grants access.
        if (!Q_stricmp(ent->classname,"func_door") && !Q_stricmp(ent->targetname,"Putz_door"))
            ent->wait = -1;
    }
    if (!Q_stricmp(ent->classname,"target_relay") && !ent->spawnflags && ent->delay>0) {
        // The train's control panel must finish its dialogue before travel.
        SP_target_delay(ent);
    } else if (!Q_stricmp(ent->classname,"target_relay") && !ent->spawnflags && ent->wait>0) {
        ent->use = CampaignRelay;
    } else if (story.current == JAR_CP_T1_RAIL && !level.mBSPInstanceDepth &&
               !Q_stricmp(ent->classname,"target_kill") && ent->targetname && !Q_stricmp(ent->targetname,"kaboom")) {
        ent->use = CampaignTrainBomb;
    } else if (!Q_stricmp(ent->classname,"target_autosave")) {
        ent->use = CampaignAutosave;
    } else if (!Q_stricmp(ent->classname,"trigger_location") && ent->model && ent->model[0]=='*') {
        trap->SetBrushModel((sharedEntity_t *)ent,ent->model);
        ent->r.contents = CONTENTS_TRIGGER;
        ent->r.svFlags |= SVF_NOCLIENT;
        trap->LinkEntity((sharedEntity_t *)ent);
    } else return qfalse;
    return qtrue;
}

void JAR_CampaignSpawnPoint(gentity_t *player, gentity_t *start) {
    if (story.active && !story.started && start && start->inuse && start->target &&
        player->s.number < level.maxclients && story.start < 0)
        story.start = start->s.number;
}

static int FindMember(const char *id) {
    int record = JAR_CS_Find(&story.save,id);
    if (record >= 0)
        for (int n=0; n<level.maxclients; ++n)
            if (story.record[n] == record) return -2;
    return record;
}

qboolean JAR_CampaignMember(int slot) {
    if (!story.active || slot < 0 || slot >= level.maxclients || story.record[slot] >= 0) return qtrue;
    const int host = trap->Cvar_VariableIntegerValue("jar_campaignHost");
    const qboolean owner = host == slot;
    const char *id = owner ? organizer : level.clients[slot].pers.guid;
    const char *local = owner ? NULL : trap->JAR_CampaignGuest(slot | JAR_GUEST_LOOKUP_ONLY);
    if (local && *local) {
        jarCsGuest_t peers[JAR_CS_PLAYERS] = {0};
        for (int i=0; i<level.maxclients; ++i) {
            if (i == slot || i == host || level.clients[i].pers.connected == CON_DISCONNECTED) continue;
            peers[i].profile = level.clients[i].pers.guid;
            peers[i].local = trap->JAR_CampaignGuest(i | JAR_GUEST_LOOKUP_ONLY);
        }
        id = JAR_CS_ReturningGuest(&story.save,id,local,peers);
    }
    int record = FindMember(id);
    char privateId[33];
    if (!owner && (!JAR_CS_GuidValid(id) || record == -2 || !Q_stricmp(id,organizer))) {
        id = trap->JAR_CampaignGuest(slot);
        record = FindMember(id);
    }
    if (!JAR_CS_GuidValid(id) || record == -2 || (!owner && !Q_stricmp(id,organizer))) {
        // An anonymous or colliding connection receives a fresh local record.
        // This identifier never authorizes a server action or leaves the save.
        do {
            Com_sprintf(privateId,sizeof(privateId),"%08x%08x%08x%08x",
                (unsigned)trap->Milliseconds()+1u,(unsigned)level.time,
                (unsigned)rand(),(unsigned)rand());
        } while (FindMember(privateId) != -1);
        id = privateId;
        record = -1;
    }
    if (record < 0) {
        // A guest may finish loading before the organizer on a new map.
        // Never fill the organizer's last seat, admit an unsavable member
        // or replace the equipment of an offline returning character.
        const int reserve = !owner && JAR_CS_Find(&story.save,organizer) < 0;
        if (story.save.records >= JAR_CS_RECORDS - reserve) return qfalse;
        record = story.save.records++;
        Q_strncpyz(story.save.character[record].guid, id, sizeof(story.save.character[record].guid));
    } else {
        if (JAR_LoadoutImport(slot,&story.save.character[record]))
            JAR_LoadoutResumeChoice(slot,record);
    }
    story.record[slot] = record;
    return qtrue;
}

static void Export(int n) {
    if (story.record[n] >= 0)
        JAR_LoadoutExport(n, &story.save.character[story.record[n]]);
}

// Position and scripted state follow the protagonist. Keep personal state
// available to its own character until that member joins, even in another seat.
static void KeepPersonal(int record, int score, int holster, int force) {
    if (record < 0 || record >= story.save.records) return;
    storyPersonal_t *p = &story.personal[record];
    p->score = score;
    p->holster = holster;
    p->force = force;
    p->waiting = qtrue;
}

static void ReturnPersonal(gentity_t *player) {
    const int record = story.record[player->s.number];
    if (record < 0 || record >= story.save.records) return;
    storyPersonal_t *p = &story.personal[record];
    if (!p->waiting) return;
    playerState_t *ps = &player->client->ps;
    ps->persistant[PERS_SCORE] = p->score;
    ps->saberHolstered = player->s.saberHolstered = p->holster;
    ps->fd.forcePower = p->force;
    p->waiting = qfalse;
}

void JAR_CampaignJoin(gentity_t *player) {
    int n = player->s.number;
    if (!story.active || !Playing(n)) return;
    sceneVote.dirty = qtrue;
    ResetLife(n);
    if (!story.restoring) ReturnPersonal(player);
    SceneBody(n,JAR_SceneActive());
    if (!story.enterAt) story.enterAt = level.time+STORY_SETUP_MS;
    if (story.lead == n || !JAR_CampaignLeader() || (!story.started && Host()==n))
        AssignLead(n);
    Export(n);
    // Add a late joiner's initial loadout once, before they start collecting
    // items. The mission-entry equipment of returning players stays intact.
    if (story.arrivalValid && story.record[n] >= 0) {
        const jarCampaignCharacter_t *p = &story.save.character[story.record[n]];
        if (story.arrival.records < JAR_CS_RECORDS && JAR_CS_Find(&story.arrival,p->guid)<0)
            story.arrival.character[story.arrival.records++] = *p;
    }
    // A shot may end without a SET_PLAYER_ORIGIN to bring late guests along.
    // Place the non-solid guest now so a checkpoint taken during the shot
    // also records the party's position. Leave the camera and travel lock alone.
    if (story.started && story.lead!=n && JAR_CampaignLeader() &&
        (!JAR_SceneActive() || (story.sceneBody[n] && Standing(story.lead) && PartyInMission()))) {
        JAR_CampaignFollow(player,JAR_CampaignLeader());
    }
    SendMenu(n);
    SendObjectives(n);
    // An empty party rechecks a failed restore and announces it to everyone.
    if (story.retryWaiting && !story.changing && !(story.resumeEmpty && story.earlyFailure))
        RetryNotice(n);
    if (story.recoveredSelection && n == Host()) {
        trap->SendServerCommand(-1,"cp \"Selected save unavailable. Recovered a different checkpoint with its saved settings.\"");
        story.recoveredSelection = qfalse;
    }
}

void JAR_CampaignLeave(int n) {
    if (!story.active || n < 0 || n >= level.maxclients) return;
    SceneVoterLeft(n);
    Export(n);
    if (story.started && !story.restoring && !story.changing && Standing(n)) {
        const playerState_t *ps = &g_entities[n].client->ps;
        KeepPersonal(story.record[n],ps->persistant[PERS_SCORE],ps->saberHolstered,ps->fd.forcePower);
    }
    JAR_LoadoutHoldChoice(n,story.record[n]);
    JAR_LoadoutDisconnect(n);
    story.record[n] = -1;
    story.followAt[n] = 0;
    ResetLife(n);
    if (story.lead == n) {
        int next = Survivor(n);
        if (next<0) {
            for (int i=0; i<level.maxclients; ++i)
                if (i!=n && Playing(i)) { next=i; break; }
        }
        AssignLead(next);
        if (next>=0) UpdateMenu();
        else if (!story.started) {
            // Server time keeps advancing while the map is empty. Start the
            // setup and checkpoint return windows with the next actual party.
            story.enterAt = 0;
        } else if (!story.changing && !story.opened &&
                   !story.save.progress.selecting && !story.save.progress.ending) {
            // Preserve a completed chapter's decision when the party leaves.
            // During play, resume from a known-good world
            // when the party returns instead of orphaning its script queue.
            story.resumeEmpty = qtrue;
        }
    }
}

static void QueueMap(int slot, int mode, const jarCampaignSave_t *selected, const jarCampaignSave_t *backup) {
    const char *name = JAR_CP_MapName(selected->progress.current);
    if (story.changing || !name || !*name || !selected->generation) return;
    char stamp[JAR_CS_STAMP];
    story.changing = qtrue;
    JAR_CS_Stamp(stamp,selected->generation,selected->sealCRC);
    trap->Cvar_Set("jar_campaignRestartStamp",stamp);
    if (backup) JAR_CS_Stamp(stamp,backup->generation,backup->sealCRC);
    trap->Cvar_Set("jar_campaignBackupStamp",backup ? stamp : "");
    // A manual slot can be retried before a later wipe needs its autosave.
    // Only an explicit autosave load or a verified replacement releases it.
    if (!slot && mode == RECOVERY_LOAD) *story.autoPin = 0;
    // The active bank can disappear before QueueRetry, in which case
    // the lower generation is already the exact one requested on load.
    const int earlier = (mode == RECOVERY_RETRY || mode == RECOVERY_RESUME) &&
        !story.retrySlot && selected->generation < story.save.generation;
    JAR_CS_KeepRecoveredAuto(slot,selected,earlier,story.autoPin);
    trap->Cvar_Set("jar_campaignPriorAuto",story.autoPin);
    trap->Cvar_Set("jar_campaignRecovery",va("%i",mode));
    trap->Cvar_Set("jar_campaignSlot",va("%i",slot));
    trap->Cvar_Set("jar_campaignLoad","1");
    trap->SendConsoleCommand(EXEC_APPEND,va("map %s\n",name));
}

// Called only for a fresh map, after exporting the party's chosen equipment.
// Keep both the old map and its rules intact if the new save cannot commit.
static void SetMapRules(jarCampaignSave_t *entry, const jarCampaignRandom_t *rules) {
    if (!JAR_CR_Same(rules,&entry->random)) {
        JAR_LoadoutRestartArsenal(entry,rules);
        entry->random = *rules;
        entry->nextShot = 0;
    }
    entry->hasOverride = 0;
    memset(&entry->overrideRules,0,sizeof(entry->overrideRules));
}

static qboolean CommitProgress(jarCampaignSave_t *next, qboolean arrival) {
    const jarCampaignSave_t *expected = arrival && !story.retrySlot && story.save.generation ? &story.save : NULL;
    if (WritePartySave(0,next,NULL,expected) != JAR_CS_WRITE_VERIFIED) return qfalse;
    AdoptProgress(next,next == &story.arrival);
    return qtrue;
}

static qboolean SaveProgress(int destination, qboolean arrival) {
    jarCampaignSave_t next = story.save;
    qboolean captured[JAR_CS_RECORDS] = {qfalse};
    next.players = PartySize();
    if (!next.players) return qfalse;
    if (destination >= 0) JAR_LoadoutSaveChoices(&next,destination);
    for (int n=0; n<level.maxclients; ++n) if (Playing(n)) {
        int r = story.record[n];
        if (r < 0 || !JAR_LoadoutExport(n,&next.character[r])) return qfalse;
        captured[r] = qtrue;
    }
    if (destination >= 0) {
        next.nextShot = 0;
        if (next.progress.selecting) {
            if (!JAR_CP_Choose(&next.progress, destination)) return qfalse;
        } else if (!JAR_CP_Complete(&next.progress) || next.progress.current != destination) return qfalse;
        for (int r=0; r<next.records; ++r)
            if (!captured[r] && !JAR_LoadoutTransition(&next.character[r],destination)) return qfalse;
    }
    next.worldVersion = next.worldBytes = 0;
    if (destination >= 0 && next.hasOverride) SetMapRules(&next,&next.overrideRules);
    if (destination < 0 && !arrival && (next.progress.selecting || next.progress.ending))
        return SaveResult(&next);
    if (arrival && story.recovery == RECOVERY_RETRY) {
        // Preserve the older bank until the party has survived the retry.
        // Capture equipment now so later pickups don't become starting gear.
        story.arrival = next;
        story.arrivalPending = qtrue;
        return qtrue;
    }
    return CommitProgress(&next,arrival);
}

static void Depart(int target) {
    if (SaveProgress(target,qfalse)) {
        trap->Print("Campaign travel %s\n",JAR_CP_MapName(target));
        QueueMap(0,RECOVERY_NONE,&story.save,NULL);
    } else {
        trap->Print("Campaign travel held. Save could not be verified.\n");
        trap->SendServerCommand(-1,"print \"Could not save the next mission. Free disk space and try again.\n\"");
        // A direct exit normally changes maps automatically. If storage
        // failed, present a fresh decision instead of retrying every frame.
        JAR_LoadoutAbortTravel();
        story.departure = -1;
        if (!story.save.progress.selecting) story.pending = target;
        UpdateMenu();
    }
}

static void Prepare(int target) {
    if (story.gear >= 0 || story.departure >= 0 || story.changing) return;
    if (JAR_CP_Map(target)->flags && JAR_LoadoutOffer(target)) {
        story.gear = target;
        story.gearDeadline = level.time+90000;
        return;
    }
    story.departure = target;
}

static void Debrief(void) {
    jarCampaignProgress_t copy = story.save.progress;
    if (!JAR_CP_Complete(&copy)) return;
    if (copy.selecting || copy.ending) {
        story.save.progress = copy;
        JAR_LoadoutProgress(&copy);
        if (!SaveProgress(-1,qfalse)) {
            if (story.result.progress.ending) {
                trap->Print("Campaign final save pending.\n");
                trap->SendServerCommand(-1,"print \"The final save is pending. Please stay connected.\n\"");
            } else if (story.result.progress.selecting) {
                trap->Print("Campaign debrief save pending.\n");
                trap->SendServerCommand(-1,"print \"The mission save is pending. Retrying automatically.\n\"");
            } else trap->SendServerCommand(-1,"print \"The mission result could not be saved.\n\"");
        }
    } else {
        story.pending = copy.current;
    }
    UpdateMenu();
}

void JAR_CampaignExit(const char *target) {
    jarCampaignProgress_t copy = story.save.progress;
    if (!story.active || story.opened || story.failure || story.changing ||
        !JAR_CP_Exit(&copy,story.current,target)) return;
    story.opened = qtrue;
    story.shownRoster = -1; // Refresh even if every seat and action stayed the same.
    trap->Print("Campaign exit %s\n",target);
}

static void ExitFrame(void) {
    const jarCampaignMap_t *here = JAR_CP_Map(story.current);
    if (story.departure >= 0) {
        // Keep commit and save in one frame so a slot cannot change owners
        // while next mission's equipment is still pending.
        if (JAR_LoadoutCommit(story.departure,qtrue)) Depart(story.departure);
        return;
    }
    if (story.gear >= 0) {
        int destination = story.gear;
        if (!PartySize() || !JAR_LoadoutCommit(destination,level.time >= story.gearDeadline)) {
            RetryResult();
            return;
        }
        story.gear = -1;
        if (destination == story.current) {
            JAR_LoadoutSaveChoices(&story.save,destination);
            Debrief();
        } else Depart(destination);
        return;
    }
    RetryResult();
    if (!story.opened || story.save.progress.selecting || story.save.progress.ending || story.pending >= 0) return;
    if (here->flags & (JAR_CP_SABER_STYLE|JAR_CP_NEW_SABER)) Prepare(story.current);
    else if (here->next >= 0 && here->exitTarget[0]!='+') Prepare(here->next);
    else Debrief();
}

static void Regroup(const char *point) {
    vec3_t origin;
    gentity_t *lead = JAR_CampaignLeader();
    if (!lead || sscanf(point,"%f %f %f", &origin[0],&origin[1],&origin[2]) != 3) return;
    for (int n=0; n<level.maxclients; ++n) if (n!=story.lead && Playing(n)) {
        gentity_t *member = &g_entities[n];
        if (member->health > 0 && DistanceSquared(member->client->ps.origin,origin)>128*128)
            JAR_CampaignFollow(member, lead);
    }
}

// The bounty finale locks both entrances when the first defender
// reaches the ship. Cache operators can still be on the other side.
// Keep every player already between the doors, including the sniper on
// the upper ledge. Use the late-join placement checks for everyone else.
static void BountyRegroup(void) {
    if (story.current != JAR_CP_T3_BOUNTY || story.bountyFormed || story.bountyNext > level.time ||
        story.restoring || story.changing || story.opened || story.failure || JAR_SceneActive())
        return;
    story.bountyNext = level.time + 300;
    storyItem_t *goal = Objective("T3_BOUNTY_OBJ9",qfalse);
    if (!goal || !goal->visible || goal->status) return;

    gentity_t *door = NULL;
    float west = Q3_INFINITE, east = -Q3_INFINITE;
    while ((door = G_Find(door,FOFS(targetname),"maindoors")) != NULL) {
        if (!door->r.bmodel) continue;
        west = fminf(west,door->r.absmax[0]);
        east = fmaxf(east,door->r.absmin[0]);
    }
    if (west >= east) return;

    story.bountyFormed = qtrue;
    for (int i=0; i<level.maxclients; ++i) {
        if (!Standing(i)) continue;
        playerState_t *ps = &level.clients[i].ps;
        if (ps->origin[0] >= west && ps->origin[0] <= east) continue;
        story.bountyFormed = qfalse;
        if (ps->pm_type != PM_NORMAL || ps->m_iVehicleNum || ps->emplacedIndex ||
            ps->groundEntityNum == ENTITYNUM_NONE || story.sceneBody[i]) continue;
        for (int j=0; j<level.maxclients; ++j) {
            if (i==j || !Standing(j)) continue;
            playerState_t *at = &level.clients[j].ps;
            if (at->origin[0] <= west+128 || at->origin[0] >= east-128 ||
                at->pm_type != PM_NORMAL || at->m_iVehicleNum || at->emplacedIndex ||
                at->groundEntityNum == ENTITYNUM_NONE || story.sceneBody[j]) continue;
            if (JAR_CampaignFollow(&g_entities[i],&g_entities[j])) {
                trap->Print("Campaign ship regroup player %i with %i\n",i,j);
                break;
            }
        }
    }
}

static void Failure(const char *reason) {
    if (story.failure || story.changing || JAR_CampaignBetweenMissions()) return;
    story.earlyFailure = story.earlyUntil && level.time <= story.earlyUntil;
    story.failure = level.time+4000;
    trap->Print("Campaign failed %s\n",reason);
    trap->SendServerCommand(-1,va("jar_failure %s",Token(reason)?reason:"MISSIONFAILED"));
}

void JAR_CampaignScriptEvent(const char *key, const char *value) {
    if (!story.active || !key || !value) return;
    trap->Print("Campaign event %s %s\n",key,value);
    if (!Q_stricmp(key,"SET_PLAYER_ORIGIN")) Regroup(value);
    else if (!Q_stricmp(key,"SET_OBJECTIVE_CLEARALL")) {
        memset(story.journal.objective,0,sizeof(story.journal.objective));
        story.journal.objectives = 0;
        SendObjectives(-1);
    } else if (!Q_stricmpn(key,"SET_OBJECTIVE_",14)) {
        storyItem_t *o = Objective(value,qtrue);
        if (!o) return;
        if (!Q_stricmp(key,"SET_OBJECTIVE_SHOW")) o->visible = 1;
        else if (!Q_stricmp(key,"SET_OBJECTIVE_HIDE")) o->visible = 0;
        else {
            o->status = !Q_stricmp(key,"SET_OBJECTIVE_FAILED") ? 2 : 1;
            if (JAR_CP_Objective(&story.save.progress,story.current,key,value)) UpdateMenu();
        }
        SendObjectives(-1);
    } else if (!Q_stricmp(key,"SET_MISSIONFAILED") || !Q_stricmp(key,"SET_LOADGAME")) Failure(value);
    else if (!Q_stricmp(key,"SET_CLOSINGCREDITS")) JAR_CampaignExit(key);
    else if (!Q_stricmp(key,"SET_SECURITY_KEY")) JAR_CampaignKey(value,1);
    else if (!Q_stricmp(key,"SET_RAILCENTERTRACKLOCKED")) JAR_CampaignRailLock(value,qtrue);
    else if (!Q_stricmp(key,"SET_RAILCENTERTRACKUNLOCKED")) JAR_CampaignRailLock(value,qfalse);
    else if (!Q_stricmp(key,"SET_MISSIONSTATUSTEXT") && Token(value))
        Q_strncpyz(story.status,value,sizeof(story.status));
    else if (!Q_stricmp(key,"SET_MISSIONSTATUSTIME")) story.statusUntil = level.time+atoi(value);
    else if (!Q_stricmp(key,"SET_MISSIONSTATUSACTIVE") && !Q_stricmp(value,"true") && *story.status)
        trap->SendServerCommand(-1,va("jar_status %s %i",story.status,story.statusUntil));
    else if (!Q_stricmp(key,"SET_MENU_SCREEN") || !Q_stricmp(key,"SET_MISSION_STATUS_SCREEN"))
        JAR_CampaignExit(value);
}

// Both a chapter entry and a restored world can fail immediately. Count
// from the start of play, excluding load time and the peer return window.
static void StartCampaignPlay(void) {
    story.started = qtrue;
    story.host = Host();
    if (story.recovery == RECOVERY_RETRY || story.recovery == RECOVERY_EARLIER)
        story.earlyUntil = level.time+3000;
}

#include "g_jar_party_checkpoint.inc"

static int Number(int arg) {
    char buf[16];
    trap->Argv(arg,buf,sizeof(buf));
    if (!*buf) return -1;
    int v = 0;
    for (const char *p = buf; *p; ++p) {
        if (*p < '0' || *p > '9' || v > (INT_MAX-(*p-'0'))/10) return -1;
        v = v*10 + (*p-'0');
    }
    return v;
}

static qboolean ReadRules(jarCampaignRandom_t *rules) {
    char serial[16], text[32];
    if (trap->Argc() != 3 || level.maxclients <= 1) return qfalse;
    trap->Argv(1,serial,sizeof(serial));
    trap->Argv(2,text,sizeof(text));
    return !strcmp(serial,va("%d",story.serial)) && JAR_CR_Decode(text,rules) &&
        !strcmp(text,va("%d:%d:%d",rules->flags,rules->seed,rules->mode));
}

static void ApplyRules(int n) {
    jarCampaignRandom_t rules;
    if (n != Host() || !RulesEditable() || !ReadRules(&rules)) {
        const int request = trap->Argc() > 1 ? Number(1) : 0;
        SendMenu(n);
        trap->SendServerCommand(n,va("jar_rules_result %d 0",request > 0 ? request : 0));
        return;
    }
    const int request = story.serial;
    story.save.hasOverride = !JAR_CR_Same(&rules,&story.save.random);
    if (story.save.hasOverride) story.save.overrideRules = rules;
    else memset(&story.save.overrideRules,0,sizeof(story.save.overrideRules));
    JAR_CampaignPrepareMovement();
    UpdateMenu();
    trap->SendServerCommand(n,va("jar_rules_result %d 1",request));
}

// Never move a teammate on someone else's request. Re-evaluate both
// characters and use the same collision checks as a late join.
static const char *CatchUp(gentity_t *player) {
    const int n = player->s.number;
    gentity_t *lead = JAR_CampaignLeader();
    if (player == lead) return "You are leading the party.";
    if (story.followAt[n] > level.time) return "Wait a moment before catching up again.";
    if (!PartyInMission() || JAR_SceneTravelLocked())
        return "Catch up when the mission resumes.";
    if (!lead || !Standing(story.lead) || !Standing(n))
        return "Both players must be alive to catch up.";
    const playerState_t *from = &player->client->ps, *to = &lead->client->ps;
    if (from->pm_type != PM_NORMAL || to->pm_type != PM_NORMAL ||
        from->m_iVehicleNum || to->m_iVehicleNum || from->emplacedIndex || to->emplacedIndex ||
        from->groundEntityNum == ENTITYNUM_NONE || to->groundEntityNum == ENTITYNUM_NONE ||
        story.sceneBody[n] || story.sceneBody[story.lead])
        return "Both players must be standing on foot.";
    story.followAt[n] = level.time+1000;
    if (!JAR_CampaignFollow(player,lead))
        return "There is no clear space beside the leader.";
    story.followAt[n] = level.time+5000;
    return "You caught up with the party.";
}

qboolean JAR_CampaignCommand(gentity_t *ent, const char *cmd) {
    if (!story.active || Q_stricmpn(cmd,"jar_campaign_",13)) return qfalse;
    int n = ent->s.number;
    if (!Playing(n)) return qtrue;
    if (!Q_stricmp(cmd,"jar_campaign_skip")) {
        if (trap->Argc()==1 && !SceneVoteCast(n))
            trap->SendServerCommand(n,"print \"No vote is open for this scene.\n\"");
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_campaign_goals")) { SendObjectives(n); return qtrue; }
    if (!Q_stricmp(cmd,"jar_campaign_catchup") && trap->Argc()==1) {
        trap->SendServerCommand(n,va("print \"%s\n\"",CatchUp(ent)));
        return qtrue;
    }
    if (n != Decision() || (n != Host() &&
                            Q_stricmp(cmd,"jar_campaign_choose") && Q_stricmp(cmd,"jar_campaign_defaults"))) {
        trap->SendServerCommand(n,"print \"Only the campaign host can do that.\n\"");
        return qtrue;
    }
    if (!Q_stricmp(cmd,"jar_campaign_slots") && trap->Argc()==1) {
        // A pending save sends its verified list after committing. Sending
        // the old list here first could make the UI show a free slot again.
        if (story.saveSlot < 0 && level.time >= story.nextSlots) {
            story.nextSlots = level.time+400;
            SendSlots(n);
        }
    } else if (!Q_stricmp(cmd,"jar_campaign_save") && trap->Argc()==3) {
        // The owner can request one more attempt for this exact result.
        // Run it on the next eligible frame, using the frozen roster.
        if (Number(1)==0 && Number(2)==story.serial && story.result.progress.ending &&
            story.resultAttempts >= STORY_RESULT_ATTEMPTS && story.save.progress.ending &&
            !story.changing && !story.restoring && story.loadSlot < 0) {
            story.resultAttempts = STORY_RESULT_ATTEMPTS-1;
            UpdateMenu();
        }
    } else if (!Q_stricmp(cmd,"jar_campaign_save") && trap->Argc()==2) {
        int slot = Number(1);
        if (slot<=0 || slot>=JAR_CS_SLOTS || !story.started || story.changing || story.restoring ||
            story.opened || story.failure || story.gear>=0 || story.save.progress.selecting ||
            story.save.progress.ending || story.savedAt>level.time || story.loadSlot>=0) {
            trap->SendServerCommand(n,"print \"Choose a manual slot during an active mission.\n\"");
        } else {
            story.saveSlot = slot;
            story.savedAt = level.time+1000;
        }
    } else if (!Q_stricmp(cmd,"jar_campaign_load") && trap->Argc()==2) {
        int slot = Number(1);
        if (slot>=0 && slot<JAR_CS_SLOTS && !story.changing && !story.restoring &&
            story.loadSlot<0 && story.saveSlot<0) story.loadSlot = slot;
    } else if (!Q_stricmp(cmd,"jar_campaign_apply")) {
        ApplyRules(n);
    } else if (!Q_stricmp(cmd,"jar_campaign_restart")) {
        if (trap->Argc()==1) {
            RestartChapter(n,NULL);
        } else if (trap->Argc()==3) {
            jarCampaignRandom_t rules;
            if (!ReadRules(&rules)) {
                trap->SendServerCommand(n,"print \"Check the settings and confirm the current mission again.\n\"");
            } else {
                RestartChapter(n,&rules);
            }
        }
    } else if (!Q_stricmp(cmd,"jar_campaign_choose") && trap->Argc()==3) {
        jarCampaignMenu_t row = Menu(n);
        int target = Number(2);
        if (JAR_CM_CanChoose(&row,Number(1),target)) Prepare(target);
    } else if (!Q_stricmp(cmd,"jar_campaign_defaults") && story.gear >= 0) story.gearDeadline = level.time;
    return qtrue;
}

qboolean JAR_CampaignConsole(const char *cmd) {
    if (!story.active || Q_stricmp(cmd,"jar_campaign_status")) return qfalse;
    trap->Print("Campaign %s active %i leader %i host %i players %i scene %i goals %i next %i gear %i serial %i ending %i\n",
        JAR_CP_MapName(story.current),story.started,story.lead,Host(),PartySize(),JAR_SceneActive(),
        story.journal.objectives,story.pending,story.gear,story.serial,story.save.progress.ending);
    return qtrue;
}

static void EncounterFrame(int players);
static void JAR_CW_RetryAlora(void);

void JAR_CampaignFrame(void) {
    if (!story.active || story.changing) return;
    JAR_CW_RetryAlora();
    if (!JAR_CampaignLeader()) {
        for (int n=0; n<level.maxclients; ++n)
            if (Playing(n)) { AssignLead(n); break; }
    }
    if (!JAR_CampaignLeader()) return;
    // MP parses every affect() target as soon as a script starts. Let
    // reference tags and the first cast finish their delayed spawn and
    // ICARUS association before activating the start or entry triggers.
    if (!story.started) {
        if (!story.enterAt || level.time < story.enterAt) return;
        StartCampaignPlay();
        if (story.host >= 0) AssignLead(story.host);
        if (!story.restoring && !story.save.progress.selecting && !story.save.progress.ending) {
            // A deliberate restart already wrote the new automatic save.
            // Keep both banks intact on the last fallback, just as when
            // reopening an exact worker checkpoint. Rewriting the arrival
            // would also forget that we already tried the previous copy.
            story.autosave = story.recovery != RECOVERY_START && story.recovery != RECOVERY_WORKER &&
                story.recovery != RECOVERY_EARLIER;
            JAR_SceneMissionStart(story.start < 0);
            if (story.start>=0 && g_entities[story.start].inuse)
                G_UseTargets(&g_entities[story.start],JAR_CampaignLeader());
        }
    }
    if (Host() != story.host) {
        story.host = Host();
        UpdateMenu();
    }
    SceneVoteFrame();
    const int actions = (JAR_SceneCanSkip() ? 1 : 0) | (story.gear>=0 ? JAR_CM_GEAR : 0) |
        (RestartAvailable() ? 8 : 0);
    // A guest can load first and briefly lead during the setup window.
    // Publish the actual roles even when no scene or equipment flag changed.
    const int roles = PartyRoles();
    const qboolean editable = RulesEditable();
    if (story.actions != actions || story.shownRoster != roles || story.shownEditable != editable) {
        story.shownEditable = editable;
        story.shownRoster = roles;
        story.actions = actions;
        for (int n=0; n<level.maxclients; ++n) SendMenu(n);
    }
    if (story.scene != JAR_SceneActive()) {
        story.scene = !story.scene;
        trap->Print("Campaign scene %s\n",story.scene ? "active":"idle");
    }
    PartyFrame();
    BountyRegroup();
    if (!story.restoring && !story.changing && !story.failure && story.gear < 0 &&
        !story.save.progress.selecting && !story.save.progress.ending && !JAR_SceneActive())
        EncounterFrame(PartySize());
    CheckpointFrame();
    // Refresh after callbacks so a skip can end the shot this frame.
    // Retry blocked returns until there is a clear standing position.
    const qboolean camera = JAR_SceneActive();
    for (int i=0; i<level.maxclients; ++i)
        if (camera || story.sceneBody[i]) SceneBody(i,camera);
    if (story.changing) return;
    if (story.failure) {
        if (level.time >= story.failure) RetryFailure();
        return;
    }
    if (story.autosave && !story.opened && !story.restoring) {
        story.autosave = qfalse;
        if (!SaveProgress(-1,qtrue)) trap->Print("Campaign could not record mission start.\n");
        else if (!story.arrivalPending) {
            story.recovery = RECOVERY_NONE;
            story.arrival = story.save;
            story.arrivalValid = qtrue;
        }
    }
    if (story.arrivalPending && level.time > story.earlyUntil) {
        story.arrivalPending = qfalse;
        // A newer checkpoint, a failed verification or mission exit wins.
        if (story.recovery == RECOVERY_RETRY && !story.retryUncertain && !story.opened) {
            story.recovery = RECOVERY_NONE;
            if (!CommitProgress(&story.arrival,qtrue))
                trap->Print("Campaign could not record mission start.\n");
        }
    }
    ExitFrame();
}

#include "g_jar_campaign_world_private.h"
const jarCWCallback_t JAR_CW_Callbacks_g_jar_campaign[] = {
	JAR_CW_BIND(201, use, CampaignAutosave),
	JAR_CW_BIND(202, use, CampaignRelay),
	JAR_CW_BIND(203, use, CampaignTrainBomb),
	{0}
};

#include "g_jar_campaign_world.inc"
#include "g_jar_campaign_balance.inc"
#include "g_jar_campaign_encounters.inc"
