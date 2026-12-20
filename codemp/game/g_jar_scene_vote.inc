// SPDX-License-Identifier: GPL-2.0-only
// Included by g_jar_campaign.c. Never serialize voter or input state.
static struct {
    unsigned generation;
    qboolean voted[MAX_CLIENTS], held[MAX_CLIENTS], consume[MAX_CLIENTS];
    int players, votes, state;
    qboolean dirty;
} sceneVote;

static void SceneVoterLeft(int n) {
    sceneVote.voted[n] = sceneVote.held[n] = sceneVote.consume[n] = qfalse;
    sceneVote.dirty = qtrue;
}

static void SceneVoteSync(void) {
    if (sceneVote.generation == JAR_SceneGeneration()) return;
    sceneVote.generation = JAR_SceneGeneration();
    memset(sceneVote.voted,0,sizeof(sceneVote.voted));
    sceneVote.dirty = qtrue;
}

static qboolean SceneVoteCast(int n) {
    if (!Playing(n) || !JAR_SceneCanSkip()) return qfalse;
    SceneVoteSync();
    sceneVote.voted[n] = qtrue;
    return qtrue;
}

// Read the original movement packet once, before the scene mask. A held
// Use that started in gameplay, chat or a previous shot is not a new vote.
void JAR_CampaignVoteInput(gentity_t *ent, usercmd_t *cmd, qboolean fresh) {
    const int n = ent->s.number;
    if (!JAR_CampaignActive() || n < 0 || n >= level.maxclients) return;
    if (fresh) {
        const qboolean down = (cmd->buttons & BUTTON_USE) ? qtrue : qfalse;
        if (!down) sceneVote.consume[n] = qfalse;
        else if (JAR_SceneActive()) {
            sceneVote.consume[n] = qtrue;
            if (!sceneVote.held[n] && !(cmd->buttons & BUTTON_TALK)) SceneVoteCast(n);
        }
        sceneVote.held[n] = down;
    }
    if (sceneVote.consume[n]) cmd->buttons &= ~BUTTON_USE;
}

static void SceneVoteFrame(void) {
    int players = 0, votes = 0, state = 0;
    SceneVoteSync();
    if (JAR_SceneActive()) {
        for (int n=0; n<level.maxclients; ++n) {
            if (!Playing(n)) {
                sceneVote.voted[n] = qfalse;
                continue;
            }
            ++players;
            if (sceneVote.voted[n]) ++votes;
        }
        if (players && 2*votes >= players && JAR_SceneCanSkip() && JAR_SceneSkip())
            state = 1;
        if (JAR_SceneAdvancing()) state = 2;
    }
    if (players == sceneVote.players && votes == sceneVote.votes && state == sceneVote.state &&
        (!players || !sceneVote.dirty)) return;
    sceneVote.players = players;
    sceneVote.votes = votes;
    sceneVote.state = state;
    sceneVote.dirty = qfalse;
    for (int n=0; n<level.maxclients; ++n)
        if (Playing(n)) trap->SendServerCommand(n,va("jar_skipvote %d %d %d %d",
            votes,players,sceneVote.voted[n],state));
}
