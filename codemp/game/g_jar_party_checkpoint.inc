// SPDX-License-Identifier: GPL-2.0-only
#include "g_jar_party_rider.h"

// The game module owns this envelope. The engine owns the ICARUS stream
// nested inside the world. Never serialize module pointers or client input.
typedef struct {
    int member, score, count, flags, holster, force, torso, legs, torsoTime, legsTime;
    vec3_t origin, angles, velocity;
} partyBody_t;
typedef struct {
    int lead, secrets, checkpoint, statusTime;
    storyJournal_t journal;
    char status[MAX_QPATH];
    partyBody_t body[JAR_CS_PLAYERS];
    storyPersonal_t offline[JAR_CS_RECORDS];
} partyBookmark_t;

static void PartyValue(jarCheckpointStream_t *s, int *v) {
    if (s->src) *v = JAR_CKGet(s);
    else JAR_CKPut(s, *v);
}

static void PartyVector(jarCheckpointStream_t *s, vec3_t v) {
    for (int j=0; j<3; ++j) {
        int raw;
        memcpy(&raw,&v[j],sizeof(raw));
        PartyValue(s,&raw);
        memcpy(&v[j],&raw,sizeof(raw));
        if (!isfinite(v[j])) s->ok = 0;
    }
}

static void PartyString(jarCheckpointStream_t *s, char *v) {
    if (s->src) JAR_CKGetString(s,v,MAX_QPATH);
    else JAR_CKPutString(s,v,MAX_QPATH);
}

static void PartyItems(jarCheckpointStream_t *s, storyItem_t *items, int *count, int maximum) {
    PartyValue(s,count);
    if (*count < 0 || *count > maximum) { s->ok = 0; return; }
    for (int i=0; i<*count; ++i) {
        storyItem_t *item = &items[i];
        PartyString(s,item->name);
        PartyValue(s,&item->status);
        PartyValue(s,&item->visible);
        if (!Token(item->name) || item->status < 0 || item->status > 2 ||
            (item->visible != 0 && item->visible != 1)) s->ok = 0;
    }
}

static void PartyEnvelope(jarCheckpointStream_t *s, partyBookmark_t *b, int records, int players, int version) {
    unsigned active = 0;
    int count = 0;
    if (records<1 || records>JAR_CS_RECORDS) { s->ok = 0; return; }
    PartyValue(s,&b->lead);
    PartyValue(s,&b->secrets);
    PartyValue(s,&b->checkpoint);
    PartyValue(s,&b->statusTime);
    PartyString(s,b->status);
    PartyItems(s,b->journal.objective,&b->journal.objectives,STORY_OBJECTIVES);
    PartyItems(s,b->journal.key,&b->journal.keys,STORY_KEYS);
    for (int i=0; i<JAR_CS_PLAYERS; ++i) {
        partyBody_t *p = &b->body[i];
        PartyValue(s,&p->member);
        if (p->member == -1) continue;
        if (p->member < 0 || p->member >= records || (active & (1u<<p->member))) { s->ok = 0; return; }
        active |= 1u<<p->member;
        ++count;
        PartyValue(s,&p->score);
        PartyValue(s,&p->count);
        PartyValue(s,&p->flags);
        PartyValue(s,&p->holster);
        PartyValue(s,&p->force);
        PartyValue(s,&p->torso);
        PartyValue(s,&p->legs);
        PartyValue(s,&p->torsoTime);
        PartyValue(s,&p->legsTime);
        PartyVector(s,p->origin);
        PartyVector(s,p->angles);
        PartyVector(s,p->velocity);
        if (p->holster < 0 || p->holster > 2 || p->force < 0 || p->force > 1000 ||
            p->torso < 0 || p->torso >= MAX_ANIMATIONS || p->legs < 0 || p->legs >= MAX_ANIMATIONS)
            s->ok = 0;
    }
    if (count != players || b->lead < 0 || b->lead >= JAR_CS_PLAYERS || b->body[b->lead].member<0 ||
        b->statusTime<0 || b->statusTime>3600000 || (b->status[0] && !Token(b->status))) s->ok = 0;
    JAR_PO_Stream(s,b->offline,version,records,active);
}

static qboolean CaptureParty(jarCampaignSave_t *save, partyBookmark_t *b) {
    save->players = PartySize();
    if (!save->players || !JAR_CampaignLeader()) return qfalse;
    b->lead = story.lead;
    b->secrets = JAR_CampaignSecretsFound();
    b->checkpoint = story.checkpoint;
    b->statusTime = story.statusUntil > level.time ? story.statusUntil-level.time : 0;
    b->journal = story.journal;
    memcpy(b->offline,story.personal,sizeof(b->offline));
    Q_strncpyz(b->status,story.status,sizeof(b->status));
    for (int i=0; i<JAR_CS_PLAYERS; ++i) {
        partyBody_t *p = &b->body[i];
        gentity_t *e = &g_entities[i];
        playerState_t *ps;
        p->member = -1;
        if (!Playing(i)) continue;
        ps = &e->client->ps;
        p->member = story.record[i];
        if (p->member<0 || e->health<=0 || !JAR_LoadoutExport(i,&save->character[p->member])) return qfalse;
        p->score = ps->persistant[PERS_SCORE];
        p->count = e->count;
        p->flags = e->flags & (FL_UNDYING|FL_NOTARGET|FL_DONT_SHOOT);
        p->holster = ps->saberHolstered;
        p->force = ps->fd.forcePower;
        p->torso = ps->torsoAnim;
        p->legs = ps->legsAnim;
        p->torsoTime = ps->torsoTimer;
        p->legsTime = ps->legsTimer;
        VectorCopy(ps->origin,p->origin);
        VectorCopy(ps->viewangles,p->angles);
        VectorCopy(ps->velocity,p->velocity);
        // A returning player gets a new body. Save a place to stand
        // instead of the position of an animated hand above the monster.
        if (ps->eFlags2 & EF2_HELD_BY_MONSTER) {
            // If the grip is changing or every landing is unsafe, keep the
            // previous save intact. Automatic checkpoints can retry.
            if (!ps->hasLookTarget || ps->lookTarget < MAX_CLIENTS || ps->lookTarget >= ENTITYNUM_WORLD)
                return qfalse;
            gentity_t *captor = &g_entities[ps->lookTarget];
            if (!captor->inuse || !captor->client || captor->activator != e ||
                (captor->client->NPC_class != CLASS_WAMPA && captor->client->NPC_class != CLASS_RANCOR &&
                 captor->client->NPC_class != CLASS_SAND_CREATURE) ||
                !G_MonsterLanding(captor, e, p->origin)) return qfalse;
            p->torso = p->legs = BOTH_STAND1;
            p->torsoTime = p->legsTime = 0;
            VectorSet(p->angles, 30, AngleNormalize180(captor->client->ps.viewangles[YAW]+180), 0);
            VectorClear(p->velocity);
        }
    }
    return qtrue;
}

static jarCampaignWriteResult_t SaveCheckpoint(int slot) {
    jarCampaignSave_t next = story.save;
    partyBookmark_t bookmark = {0};
    jarCheckpointStream_t s;
    jarCampaignWriteResult_t result = JAR_CS_WRITE_FAILED;
    if (!CaptureParty(&next,&bookmark)) return JAR_CS_WRITE_FAILED;
    const int bytes = JAR_CW_Save(NULL,0);
    if (bytes<=0) return JAR_CS_WRITE_FAILED;
    next.worldVersion = JAR_PO_Mask(bookmark.offline) ? JAR_CS_PARTY_FORMAT : JAR_CS_PARTY_BODIES;
    JAR_CKBegin(&s,NULL,0);
    PartyEnvelope(&s,&bookmark,next.records,next.players,next.worldVersion);
    if (!s.ok || bytes > JAR_CS_WORLD_MAX-s.pos) return JAR_CS_WRITE_FAILED;
    next.worldBytes = s.pos+bytes;
    unsigned char *buf = malloc(next.worldBytes);
    if (!buf) return JAR_CS_WRITE_FAILED;
    JAR_CKBegin(&s,buf,next.worldBytes);
    PartyEnvelope(&s,&bookmark,next.records,next.players,next.worldVersion);
    if (s.ok && next.worldBytes-s.pos == bytes && JAR_CW_Save(buf+s.pos,bytes)==bytes) {
        s.pos += bytes;
        if (JAR_CKFinish(&s,JAR_CS_PARTY_MAGIC,next.worldVersion)==next.worldBytes)
            result = WritePartySave(slot,&next,buf,NULL);
        if (result == JAR_CS_WRITE_VERIFIED) {
            if (next.indexPending) JAR_CS_RefreshIndex(story.party,slot);
            if (story.arrivalValid && !JAR_CS_Arrival(story.party,slot,&next,&story.arrival,1))
                trap->Print("Campaign could not attach the mission start to slot %i.\n",slot);
            story.save = next;
            story.retrySlot = slot;
            story.recovery = RECOVERY_NONE;
            story.earlyUntil = 0;
            trap->Print("Campaign checkpoint saved %i, %i bytes, %i players\n",slot,next.worldBytes,next.players);
            story.retryUncertain = qfalse;
        }
    }
    free(buf);
    return result;
}

#include "g_jar_party_grapple.inc"

static void RejoinBody(gentity_t *e, const partyBody_t *p) {
    playerState_t *ps = &e->client->ps;
    trap->UnlinkEntity((sharedEntity_t *)e);
    G_SetOrigin(e,(float *)p->origin);
    VectorCopy(p->origin,e->r.currentOrigin);
    VectorCopy(p->origin,ps->origin);
    VectorCopy(p->velocity,ps->velocity);
    SetClientViewAngle(e,(float *)p->angles);
    ps->eFlags ^= EF_TELEPORT_BIT;
    e->s.groundEntityNum = ps->groundEntityNum = ENTITYNUM_NONE;
    ReturnPersonal(e);
    ps->torsoAnim = p->torso;
    ps->legsAnim = p->legs;
    ps->torsoTimer = p->torsoTime;
    ps->legsTimer = p->legsTime;
    ReleasePartyGrapple(e->client);
    // The personal bookmark stores animations but no half of a saber lock.
    if (BG_InSaberLock(ps->torsoAnim) || BG_InSaberLock(ps->legsAnim))
        JAR_ReleaseSaberLock(e->client);
    e->count = p->count;
    e->flags |= p->flags & (FL_UNDYING|FL_NOTARGET|FL_DONT_SHOOT);
    trap->LinkEntity((sharedEntity_t *)e);
}

static qboolean RestoreParty(const jarCampaignSave_t *save, const void *buf) {
    partyBookmark_t b = {0};
    jarCheckpointStream_t stream;
    int remap[JAR_CS_PLAYERS], count = 0;
    if (!JAR_CS_PartySupported(save->worldVersion) ||
        !JAR_CKOpen(&stream,buf,save->worldBytes,JAR_CS_PARTY_MAGIC,save->worldVersion)) return qfalse;
    PartyEnvelope(&stream,&b,story.restoreRecords,save->players,save->worldVersion);
    if (!stream.ok || stream.pos>=stream.size) return qfalse;
    const int bytes = stream.size - stream.pos;
    const void *world = JAR_CKRead(&stream,bytes);
    for (int old=0; old<JAR_CS_PLAYERS; ++old) {
        remap[old] = -1;
        if (b.body[old].member<0) continue;
        for (int n=0; n<level.maxclients; ++n) {
            if (Playing(n) && story.record[n] == b.body[old].member) {
                remap[old] = n;
                ++count;
                break;
            }
        }
    }
    if (remap[b.lead]<0) {
        int substitute = Host()>=0 ? Host() : story.lead;
        if (!Playing(substitute)) return qfalse;
        for (int old=0; old<JAR_CS_PLAYERS; ++old)
            if (remap[old] == substitute) remap[old] = -1;
        remap[b.lead] = substitute;
    }
    if (!JAR_CW_Restore(world,bytes,remap,JAR_CS_PLAYERS,qfalse)) {
        trap->Print("Campaign checkpoint world preflight failed.\n");
        return qfalse;
    }
    memcpy(story.personal,b.offline,sizeof(story.personal));
    // The lead may be missing. Restoring that role can replace a returning
    // member's position, so retain each record's own inventory state first.
    for (int old=0; old<JAR_CS_PLAYERS; ++old) {
        const partyBody_t *p = &b.body[old];
        if (p->member >= 0) KeepPersonal(p->member,p->score,p->holster,p->force);
    }
    story.journal = b.journal;
    story.checkpoint = b.checkpoint;
    story.statusUntil = level.time + b.statusTime;
    Q_strncpyz(story.status,b.status,sizeof(story.status));
    JAR_CampaignRestoreSecrets(b.secrets);
    AssignLead(remap[b.lead]);
    qboolean placed[JAR_CS_PLAYERS] = {qfalse};
    for (int old=0; old<JAR_CS_PLAYERS; ++old) {
        int n = remap[old];
        if (n < 0) continue;
        RejoinBody(&g_entities[n],&b.body[old]);
        placed[n] = qtrue;
    }
    if (!JAR_CW_Restore(world,bytes,remap,JAR_CS_PLAYERS,qtrue)) {
        trap->Print("Campaign checkpoint world restore failed.\n");
        return qfalse;
    }
    for (int i=0; i<JAR_CS_PLAYERS; ++i)
        if (placed[i]) JAR_RestorePassenger(&g_entities[i]);
    story.restoring = qfalse;
    StartCampaignPlay();
    for (int i=0; i<level.maxclients; ++i) {
        if (!Playing(i)) continue;
        if (!placed[i]) {
            // A member absent from the original scene can already be
            // connected when the party resumes it.
            ReturnPersonal(&g_entities[i]);
            JAR_CampaignFollow(&g_entities[i],JAR_CampaignLeader());
        }
        SceneBody(i,JAR_SceneActive());
        JAR_SceneJoin(i);
    }
    SendObjectives(-1);
    if (*story.status && b.statusTime)
        trap->SendServerCommand(-1,va("jar_status %s %i",story.status,story.statusUntil));
    UpdateMenu();
    trap->Print("Campaign checkpoint restored %i, %i returning, %i players, leader %i\n",
        story.restoreSlot,count,PartySize(),story.lead);
    return qtrue;
}

static qboolean RestoreCheckpoint(void) {
    qboolean ok = story.restoreWorld && RestoreParty(&story.save,story.restoreWorld);
    JAR_CampaignReleaseCheckpoint();
    return ok;
}

static qboolean RestartAvailable(void) {
    return story.started && PlayableChapter() && !story.changing &&
        !story.restoring && !story.opened && story.gear < 0 && story.departure < 0 &&
        !story.save.progress.selecting && !story.save.progress.ending &&
        story.loadSlot < 0 && story.saveSlot < 0 &&
        story.arrivalValid && SameChapter(&story.arrival.progress);
}

// The host confirms this separately from returning to an automatic save.
// Replace the automatic save after verifying the original mission loadout.
// Re-enter the current map without granting another reward or gear offer.
static void RestartChapter(int n, const jarCampaignRandom_t *rules) {
    if (n != Host() || !RestartAvailable()) {
        trap->SendServerCommand(n,"print \"Mission start unavailable. Choose an earlier save.\n\"");
        return;
    }
    jarCampaignSave_t next = story.arrival;
    // Only the confirmed host action can change the roll. Prepare a copy
    // of the original entry so failed writes leave the live map, inventory
    // and next shot untouched. The next load will rebuild the map and media.
    // Ordinary restarts also rebuild the map, with the last accepted edit.
    SetMapRules(&next,rules ? rules : JAR_CampaignLiveRules());
    next.players = PartySize();
    const jarCampaignWriteResult_t result = WritePartySave(0,&next,NULL,NULL);
    if (result == JAR_CS_WRITE_UNCERTAIN) return;
    if (result != JAR_CS_WRITE_VERIFIED) {
        trap->Print("Campaign restart held. Could not commit the mission start.\n");
        trap->SendServerCommand(n,"print \"Could not write the mission start. The previous save is intact.\n\"");
        return;
    }
    if (next.indexPending) JAR_CS_RefreshIndex(story.party,0);
    trap->Print("Campaign restarting %s from mission entry.\n",JAR_CP_MapName(story.current));
    QueueMap(0,RECOVERY_START,&next,NULL);
}

// A missing or locked file must not turn a wipe into a server drop.
// Only use the autosave as a fallback within the same campaign branch.
static qboolean RetryMatches(const jarCampaignSave_t *last) {
    return SameChapter(&last->progress) && JAR_CR_Same(&last->random,&story.save.random) &&
        (!last->worldBytes || JAR_CS_PartySupported(last->worldVersion));
}

static int RetryCheckpointSlot(jarCampaignSave_t *last) {
    const int allowOlder = !story.retryUncertain && story.recovery != RECOVERY_EARLIER;
    if (JAR_CS_ReadRetry(story.party,story.retrySlot,&story.save,allowOlder,last) && RetryMatches(last))
        return story.retrySlot;
    if (story.retryUncertain) return -1;
    if (story.retrySlot && JAR_CS_AutoFallback(story.party,story.autoPin,last) && RetryMatches(last)) {
        trap->Print("Campaign retry using the same mission's autosave.\n");
        return 0;
    }
    return -1;
}

static void QueueRetry(int slot, int mode, const jarCampaignSave_t *selected) {
    // If the chosen bank disappears after queuing, only an older verified
    // checkpoint on this branch can substitute. Never retry a newer wipe.
    jarCampaignSave_t previous;
    const int backup = mode != RECOVERY_EARLIER && !story.retryUncertain &&
        selected->generation > 1 && JAR_CS_Previous(story.party,slot,&previous,NULL,0) &&
        previous.generation < selected->generation && RetryMatches(&previous);
    QueueMap(slot,mode,selected,backup ? &previous : NULL);
}

static void RetryNotice(int n) {
    if (story.earlyFailure) {
        trap->SendServerCommand(n,RestartAvailable() ?
            "cp \"Repeated failure. The host can restart the mission or load another save from Campaign.\"" :
            "cp \"Repeated failure. The host can load another save from Campaign.\"");
    } else {
        trap->SendServerCommand(n,"print \"Checkpoint unavailable. Retrying automatically. The host can load another save.\n\"");
    }
}

static void WaitForRetry(void) {
    if (story.retryWaiting) return;
    story.retryWaiting = qtrue;
    trap->Print(story.earlyFailure ? "Campaign repeated failure. Automatic retry paused.\n" :
        "Campaign retry waiting for an available checkpoint.\n");
    // Keep a load confirmation valid if the host is already browsing saves.
    for (int n=0; n<level.maxclients; ++n) SendMenu(n);
    RetryNotice(-1);
}

static void RetryFailure(void) {
    jarCampaignSave_t candidate;
    if (story.earlyFailure) {
        // A saved fall or a scripted countdown can make the restored state
        // immediately fatal. Try each candidate once, never write over it.
        if (story.recovery != RECOVERY_EARLIER &&
            JAR_CS_Previous(story.party,story.retrySlot,&candidate,NULL,0) &&
            candidate.generation < story.save.generation && RetryMatches(&candidate)) {
            trap->Print("Campaign repeated failure. Trying the previous checkpoint generation.\n");
            QueueRetry(story.retrySlot,RECOVERY_EARLIER,&candidate);
            return;
        }
        if (story.retrySlot && JAR_CS_AutoFallback(story.party,story.autoPin,&candidate) && RetryMatches(&candidate)) {
            trap->Print("Campaign repeated failure. Trying the same mission's autosave.\n");
            QueueRetry(0,RECOVERY_RETRY,&candidate);
            return;
        }
        WaitForRetry();
        story.failure = level.time+5000;
        return;
    }
    const int slot = RetryCheckpointSlot(&candidate);
    if (slot >= 0) {
        QueueRetry(slot,slot == story.retrySlot && story.recovery == RECOVERY_EARLIER ?
            RECOVERY_EARLIER : RECOVERY_RETRY,&candidate);
        return;
    }
    // Keep the session open. The host can still load another slot while
    // waiting for a temporarily unavailable checkpoint to return.
    WaitForRetry();
    story.failure = level.time + 5000;
}

// A new map waits for the first active party member. A restored map gives
// returning peers a short window to reconnect, then resumes even if the
// party has shrunk. No startup script may race the archived continuation.
qboolean JAR_CampaignHoldFrame(void) {
    if (!story.active) return qfalse;
    if (!JAR_CampaignLeader()) {
        for (int n=0; n<level.maxclients; ++n)
            if (Playing(n)) { AssignLead(n); break; }
    }
    if (!JAR_CampaignLeader() || story.changing) {
        // Retry only an already captured result. Never advance equipment
        // selection or travel while the party is absent.
        RetryResult();
        JAR_SceneCancelAdvance();
        return qtrue;
    }
    if (story.resumeEmpty) {
        story.resumeEmpty = qfalse;
        if (story.earlyFailure) {
            story.retryWaiting = qfalse;
            RetryFailure();
            return qtrue;
        }
        jarCampaignSave_t candidate;
        const int slot = RetryCheckpointSlot(&candidate);
        if (slot >= 0) {
            trap->Print("Campaign resuming empty party from %i\n",slot);
            if (slot == story.retrySlot && story.recovery == RECOVERY_EARLIER)
                QueueRetry(slot,RECOVERY_EARLIER,&candidate);
            else QueueRetry(slot,story.failure ? RECOVERY_RETRY : RECOVERY_RESUME,&candidate);
            return qtrue;
        }
        // Never fire the start target a second time into a live world.
        trap->Print("Campaign retaining the running mission without a checkpoint.\n");
    }
    if (!story.restoring) return qfalse;
    if (!story.enterAt || level.time < story.enterAt) return qtrue;
    if (level.time < story.enterAt+4000) {
        const int active = PartySize();
        // A guest can fill the saved head count before the organizer
        // connects to a larger session. Allow the same bounded return
        // window before assigning the saved protagonist to a substitute.
        if (active < level.maxclients && (active < story.save.players || Host()<0)) return qtrue;
        // A newcomer can load into a vacated seat before its former owner
        // reconnects in a different seat. Seat count alone is not enough.
        for (int i=0; i<level.maxclients; ++i)
            if (level.clients[i].pers.connected == CON_CONNECTING &&
                !(g_entities[i].r.svFlags & SVF_BOT)) return qtrue;
    }
    JAR_CampaignBindTags();
    if (!RestoreCheckpoint()) {
        story.changing = qtrue;
        trap->Error(ERR_DROP,"The checkpoint did not match this world. The saved data was left intact.");
    }
    return qtrue;
}

static void SendSlots(int n) {
    // Keep the original 30 numbers for ordinary parties. Only mixed or
    // randomized saves need a parallel list of validated rules per slot.
    char message[MAX_STRING_CHARS] = "jar_campaign_slots";
    char rules[JAR_CS_SLOTS*JAR_CR_SLOT_BYTES+1] = "";
    qboolean seeded = qfalse;
    for (int i=0; i<JAR_CS_SLOTS; ++i) {
        jarCampaignSave_t entry;
        if (JAR_CS_Read(story.party,i,&entry,NULL,0) &&
            (!entry.worldBytes || JAR_CS_PartySupported(entry.worldVersion))) {
            Q_strcat(message,sizeof(message),va(" %i %i %i",entry.progress.current+1,
                JAR_CP_Count(&entry.progress),entry.players));
            char token[JAR_CR_SLOT_BYTES];
            JAR_CS_SlotRules(&entry,token);
            if (*token) {
                Q_strcat(rules,sizeof(rules),va(" %s",token));
                seeded = qtrue;
                continue;
            }
        } else {
            // A missing map id means unavailable. Keep one occupancy bit
            // in the unused count so the host still confirms replacement.
            Q_strcat(message,sizeof(message),JAR_CS_Present(i) ? " 0 1 0" : " 0 0 0");
        }
        Q_strcat(rules,sizeof(rules)," -");
    }
    if (seeded) Q_strcat(message,sizeof(message),rules);
    trap->SendServerCommand(n,message);
}

// Only a required objective with a guaranteed mission failure belongs
// here. A failed optional objective (e.g. LIGHTSIDE_OBJ) can be progress.
static qboolean TerminalObjectiveFailed(void) {
    // The rescue script fades for two seconds before SET_MISSIONFAILED.
    return story.current == JAR_CP_T2_RANCOR &&
        JAR_CampaignObjectiveStatus("T2_RANCOR_OBJ2")==2;
}

static void CheckpointFrame(void) {
    if (story.loadSlot>=0) {
        const int slot = story.loadSlot;
        jarCampaignSave_t entry;
        story.loadSlot = -1;
        if (Host()<0) return;
        if (JAR_CS_Read(story.party,slot,&entry,NULL,0) &&
            (!entry.worldBytes || JAR_CS_PartySupported(entry.worldVersion))) {
            trap->Print("Campaign checkpoint loading %i\n",slot);
            QueueMap(slot,RECOVERY_LOAD,&entry,NULL);
        } else {
            trap->SendServerCommand(Host(),"print \"This save slot cannot be loaded.\n\"");
            SendSlots(Host());
        }
        return;
    }
    if (story.saveSlot < 0 && !story.checkpointPending) return;
    if (story.failure || story.changing || story.opened || TerminalObjectiveFailed()) {
        if (!story.failure && !story.changing && !story.opened) {
            trap->Print("Campaign checkpoint blocked during mission failure.\n");
            if (story.saveSlot>=0 && Host()>=0)
                trap->SendServerCommand(Host(),"print \"The mission has failed. The previous save is intact.\n\"");
        }
        story.saveSlot = -1;
        story.checkpointPending = qfalse;
        return;
    }
    if (story.gear>=0) return;
    // An entry trigger can fire on the first frame of every retry. Don't
    // let it erase the fallback or disarm the repeated-failure guard.
    if (story.saveSlot < 0 && (level.time < story.autoAt || level.time <= story.earlyUntil)) return;
    // Keep the automatic checkpoint pending without spending its retries.
    // Never carry a manual overwrite across a revive, even if someone fell
    // after the host confirmed the slot on the client.
    for (int i=0; i<level.maxclients; ++i) {
        if (!Playing(i) || Standing(i)) continue;
        if (story.saveSlot>0) {
            const int host = Host();
            trap->Print("Campaign manual save %i blocked while player %i is down.\n",story.saveSlot,i);
            story.saveSlot = -1;
            if (host>=0) {
                trap->SendServerCommand(host,"print \"Revive downed players or wait for them to regroup before saving.\n\"");
                SendSlots(host);
            }
        }
        return;
    }
    const int slot = story.saveSlot >= 0 ? story.saveSlot : 0;
    story.saveSlot = -1;
    if (slot && Host() < 0) return;
    const jarCampaignWriteResult_t saved = SaveCheckpoint(slot);
    if (saved == JAR_CS_WRITE_UNCERTAIN) {
        if (!slot) story.checkpointPending = qfalse;
    } else if (saved == JAR_CS_WRITE_VERIFIED) {
        if (!slot) story.checkpointPending = qfalse;
        trap->SendServerCommand(-1,slot ? "cp \"Party saved.\"" : "cp \"Checkpoint saved.\"");
    } else if (!slot && ++story.autoAttempts < 8) {
        story.autoAt = level.time+750;
    } else {
        if (!slot) story.checkpointPending = qfalse;
        trap->Print("Campaign checkpoint declined %i, previous generation retained.\n",slot);
        trap->SendServerCommand(-1,"print \"Could not save this scene. The previous save is intact.\n\"");
    }
    if (slot && Host()>=0) SendSlots(Host());
}
