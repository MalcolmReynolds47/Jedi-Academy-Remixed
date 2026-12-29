// SPDX-License-Identifier: GPL-2.0-only
// Leave ordinary multiplayer respawns alone. A campaign retains its live
// world as long as somebody is up, including when the protagonist leaves.
#include "g_jar_campaign_bosses.h"

enum { RESCUE_DISTANCE = 112, RESCUE_MSEC = 1250, REGROUP_MSEC = 20000 };

static qboolean Standing(int n) {
    return Playing(n) && g_entities[n].health > 0 && level.clients[n].ps.pm_type != PM_DEAD;
}

qboolean JAR_CampaignTriggerTouch(const gentity_t *trigger, const gentity_t *other) {
    if (!story.active || !trigger->target) return qtrue;
    // A fleeing trooper can spend this one-shot conversation before
    // either player reaches the preceding player-only cultist spawner.
    if (story.current == JAR_CP_VJUN3 && !Q_stricmp(trigger->target, "t208"))
        return Standing(other->s.number);

    // Enemy riders and unoccupied bikes can cross the end of the canyon
    // while the students are still fighting. Save the one-shot ending for
    // a living party member, on foot or in control of the arriving bike.
    if (story.current != JAR_CP_T2_TRIP || Q_stricmp(trigger->target, "t547"))
        return qtrue;
    if (other->s.number < level.maxclients)
        return Standing(other->s.number);
    if (!other->m_pVehicle || !other->m_pVehicle->m_pPilot)
        return qfalse;
    const gentity_t *pilot = (const gentity_t *)other->m_pVehicle->m_pPilot;
    return Standing(pilot->s.number) && pilot->client->ps.m_iVehicleNum == other->s.number;
}

// Rosh releases the training droid against "player". After a regroup the
// story lead can still be at the entrance while a different student has
// reached the courtyard. Change only this opponent, preserving scene roles.
gentity_t *JAR_CampaignScriptEnemy(gentity_t *actor, gentity_t *enemy) {
    if (!story.active || story.current != JAR_CP_YAVIN2 || level.maxclients < 2 ||
        !VALIDSTRING(actor->targetname) || Q_stricmp(actor->targetname,"npc_saberDroid") ||
        enemy != JAR_CampaignLeader())
        return enemy;

    int opponent = -1;
    float best = 0;
    for (int i=0; i<level.maxclients; ++i) {
        if (!Standing(i) || (g_entities[i].flags & FL_NOTARGET)) continue;
        float distance = DistanceSquared(actor->r.currentOrigin,level.clients[i].ps.origin);
        if (opponent < 0 || distance < best || (distance == best && i == story.lead)) {
            opponent = i;
            best = distance;
        }
    }
    if (opponent < 0 || opponent == story.lead) return enemy;
    trap->Print("Campaign training droid targets player %i, leader %i\n",opponent,story.lead);
    return &g_entities[opponent];
}

// Keep this per connection. A protagonist handoff must not transfer the
// outgoing player's collision state to the incoming protagonist.
static void SceneBody(int n,qboolean scene) {
    gentity_t *player = &g_entities[n];
    if (!Standing(n)) {
        story.sceneBody[n] = qfalse;
        return;
    }
    if (scene) {
        if (!(player->r.contents & CONTENTS_BODY) || player->client->ps.m_iVehicleNum) return;
        player->r.contents &= ~CONTENTS_BODY;
        story.sceneBody[n] = qtrue;
        trap->LinkEntity((sharedEntity_t *)player);
    } else if (story.sceneBody[n] && JAR_CampaignRestoreBody(player)) {
        story.sceneBody[n] = qfalse;
    }
}

static int Survivor(int except) {
    const int owner = Host();
    if (owner!=except && Standing(owner)) return owner;
    for (int i=0; i<level.maxclients; ++i)
        if (i!=except && Standing(i)) return i;
    return -1;
}

// A remaining player can advance the story when its organizer is absent.
// This permission never extends to choosing save files or server actions.
static int Decision(void) {
    int host = Host();
    return host>=0 ? host : (Playing(story.lead) ? story.lead : -1);
}

gentity_t *JAR_CampaignDecisionActor(gentity_t *actor, qboolean ignite) {
    if (story.active && story.current == JAR_CP_TASPIR2 && actor == JAR_CampaignLeader()) {
        const int authority = Decision();
        // The script polls the saber every 50 ms. A downed organizer still
        // owns the choice but cannot make it until they return.
        if (!Standing(authority)) return NULL;
        actor = &g_entities[authority];
        if (ignite || story.saberOwner != authority) {
            // Arm a new decision maker once so a previously holstered
            // saber cannot select the light path on transfer.
            playerState_t *ps = &actor->client->ps;
            if (ps->weapon != WP_SABER) {
                ps->stats[STAT_WEAPONS] |= 1 << WP_SABER;
                actor->s.weapon = ps->weapon = actor->client->pers.cmd.weapon = WP_SABER;
                ps->weaponstate = WEAPON_READY;
                trap->SendServerCommand(authority,va("jarequip %i",WP_SABER));
            }
            ps->saberHolstered = actor->s.saberHolstered = 0;
            story.saberOwner = authority;
        }
    }
    return actor;
}

qboolean JAR_CampaignProtect(gentity_t *target,gentity_t *attacker,int mod,int flags) {
    // An in-flight projectile retains its owner slot after a disconnect.
    // Keep that slot subject to the Rosh check below.
    if (!story.active || !target || !attacker || attacker->s.number < 0 ||
        attacker->s.number >= level.maxclients || attacker != &g_entities[attacker->s.number]) return qfalse;
    if (Playing(attacker->s.number) && Playing(target->s.number) &&
        target != attacker && mod != MOD_TELEFRAG) return qtrue;
    // A companion's stray shot must never choose the dark ending.
    if (story.current == JAR_CP_TASPIR2 && target->NPC &&
        ((target->script_targetname && !Q_stricmp(target->script_targetname,"npc_rosh3")) ||
         (target->targetname && !Q_stricmp(target->targetname,"npc_rosh3"))))
        return attacker->s.number != Decision() || !Standing(attacker->s.number);

    // SP spares teammates from blast damage. Campaign FFA needs the NPC
    // allegiance here, since OnSameTeam cannot identify an allied actor.
    return (flags & DAMAGE_RADIUS) && !(flags & (DAMAGE_IGNORE_TEAM | DAMAGE_NO_PROTECTION)) &&
        Playing(attacker->s.number) && attacker->s.eType == ET_PLAYER &&
        attacker->client->playerTeam == NPCTEAM_PLAYER && !attacker->client->ps.m_iVehicleNum &&
        JAR_CampaignProtectAllySplash(target, mod);
}

// Both a live shooter and a verified missile from a departed player must
// respect the actor's current allegiance, including a scripted turn.
qboolean JAR_CampaignProtectAllySplash(const gentity_t *target, int mod) {
    if (!story.active || g_friendlyFire.integer || !target || !target->NPC || !target->client ||
        target->s.eType != ET_NPC || target->health <= 0 || !JAR_CampaignActor(target) ||
        target->client->playerTeam != NPCTEAM_PLAYER || target->client->enemyTeam == NPCTEAM_PLAYER ||
        target->NPC->charmedTime > level.time || target->client->NPC_class == CLASS_VEHICLE ||
        target->m_pVehicle || target->client->ps.m_iVehicleNum ||
        (target->enemy && target->enemy->inuse && target->enemy->client &&
         target->enemy->client->playerTeam == NPCTEAM_PLAYER) || JAR_CampaignIsBoss(target))
        return qfalse;

    // Only player weapons. Scripted explosions and hazards can also credit
    // a player. Some weapons use the same MOD for direct hits and splash.
    switch (mod) {
    case MOD_REPEATER_ALT_SPLASH: case MOD_FLECHETTE_ALT_SPLASH: case MOD_CONC:
    case MOD_ROCKET_SPLASH: case MOD_ROCKET_HOMING_SPLASH: case MOD_THERMAL_SPLASH:
    case MOD_TRIP_MINE_SPLASH: case MOD_TIMED_MINE_SPLASH: case MOD_DET_PACK_SPLASH:
        return qtrue;
    default:
        return qfalse;
    }
}

static void ClearRescue(int n) {
    story.rescuer[n] = -1;
    story.since[n] = story.renewAt[n] = 0;
}

static void ResetLife(int n) {
    if (story.saberOwner == n) story.saberOwner = -1;
    story.down[n] = story.hintAt[n] = 0;
    story.sceneBody[n] = qfalse;
    ClearRescue(n);
    for (int i=0; i<level.maxclients; ++i)
        if (story.rescuer[i]==n) ClearRescue(i);
}

static int Nearby(int helper) {
    int nearest = -1;
    float best = RESCUE_DISTANCE*RESCUE_DISTANCE;
    vec3_t eye;
    VectorCopy(level.clients[helper].ps.origin,eye);
    eye[2] += level.clients[helper].ps.viewheight;
    for (int i=0; i<level.maxclients; ++i) {
        if (!story.down[i] || !Playing(i) || Standing(i) || i==helper) continue;
        vec3_t point;
        VectorCopy(level.clients[i].ps.origin,point);
        const float dist = DistanceSquared(level.clients[helper].ps.origin,point);
        if (dist > best) continue;
        trace_t tr;
        trap->Trace(&tr,eye,NULL,NULL,point,helper,MASK_SOLID,qfalse,0,0);
        if (tr.startsolid || (tr.fraction<1 && tr.entityNum!=i)) continue;
        best = dist;
        nearest = i;
    }
    return nearest;
}

qboolean JAR_CampaignReviveInput(gentity_t *player, usercmd_t *cmd) {
    if (!story.active || !story.started || story.failure || story.opened || story.restoring ||
        !cmd || !player || !Standing(player->s.number) || JAR_SceneActive()) return qfalse;
    int n = player->s.number;
    int target = (cmd->buttons & BUTTON_USE) ? Nearby(n) : -1;
    for (int i=0; i<level.maxclients; ++i)
        if (story.rescuer[i]==n && target!=i) ClearRescue(i);
    if (target<0) return qfalse;
    cmd->buttons &= ~BUTTON_USE;
    if (story.renewAt[target]<level.time || story.rescuer[target]<0) {
        // A hold already in progress may finish across the regroup deadline.
        // Never extend it with a second helper or a fresh press after expiry.
        if (level.time-story.down[target]>=REGROUP_MSEC) return qtrue;
        story.rescuer[target] = n;
        story.since[target] = level.time;
        trap->SendServerCommand(n,"cp \"Reviving teammate...\"");
    }
    if (story.rescuer[target]==n) story.renewAt[target] = level.time+300;
    return qtrue;
}

static void Revive(int n,int rescuer) {
    gentity_t *p = &g_entities[n];
    const int teleport = (p->client->ps.eFlags ^ EF_TELEPORT_BIT) & EF_TELEPORT_BIT;
    ResetLife(n);
    ClientSpawn(p);
    if (rescuer>=0 && rescuer!=story.lead)
        JAR_CampaignFollow(p,&g_entities[rescuer]);
    // ClientSpawn, the leader's formation and the rescuer's formation can
    // each toggle this bit in the same frame. Publish one discontinuity to
    // both the returning player and observers, even if placement failed.
    p->client->ps.eFlags = (p->client->ps.eFlags & ~EF_TELEPORT_BIT) | teleport;
    p->s.eFlags = (p->s.eFlags & ~EF_TELEPORT_BIT) | teleport;
    p->health = level.clients[n].ps.stats[STAT_HEALTH] = rescuer>=0 ? 50 : JAR_REGROUP_HEALTH;
    level.clients[n].ps.stats[STAT_ARMOR] = 0;
    trap->SendServerCommand(n,rescuer>=0 ? "cp \"You were revived.\"" : "cp \"Regrouped with your party.\"");
    if (rescuer>=0) trap->SendServerCommand(rescuer,"cp \"Teammate revived.\"");
    trap->Print("Campaign %s player %i helper %i\n",rescuer>=0 ? "revived" : "regrouped",n,rescuer);
}

static void PartyFrame(void) {
    if (!story.started || story.restoring || story.changing || story.failure || story.opened ||
        story.save.progress.selecting || story.save.progress.ending) return;
    if (!Standing(story.lead)) {
        int successor = Survivor(-1);
        if (successor<0) {
            if (PartySize()) Failure("MISSIONFAILED");
            return;
        }
        AssignLead(successor);
        UpdateMenu();
    }
    for (int i=0; i<level.maxclients; ++i) {
        if (!Playing(i) || Standing(i)) continue;
        if (!story.down[i]) {
            story.down[i] = level.time;
            ClearRescue(i);
            trap->SendServerCommand(i,"cp \"Down. A teammate can revive you.\nRegroup in 20 seconds.\"");
            trap->Print("Campaign down player %i\n",i);
        }
        int helper = story.rescuer[i];
        if (JAR_SceneActive()) {
            ClearRescue(i);
            continue;
        }
        if (helper>=0) {
            if (story.renewAt[i]<level.time || !Standing(helper) || Nearby(helper)!=i)
                ClearRescue(i);
            else {
                if (level.time-story.since[i]>=RESCUE_MSEC) Revive(i,helper);
                continue;
            }
        }
        if (level.time-story.down[i]>=REGROUP_MSEC) Revive(i,-1);
    }
    for (int i=0; i<level.maxclients; ++i) {
        if (!Standing(i) || story.hintAt[i]>level.time || JAR_SceneActive()) continue;
        story.hintAt[i] = level.time+1800;
        const int ally = Nearby(i);
        if (ally>=0 && story.rescuer[ally]<0)
            trap->SendServerCommand(i,"cp \"Hold USE to revive your teammate.\"");
    }
}
