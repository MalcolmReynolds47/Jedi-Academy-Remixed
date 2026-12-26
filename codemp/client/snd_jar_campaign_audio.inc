// SPDX-License-Identifier: GPL-2.0-only
// Playback-only substitutions. Keep handles, network events and original
// sample lengths intact, including lookups by scripts and the scene clock.
#include "game/jar_campaign_progression.h"
#include "game/jar_campaign_random.h"

static jarCampaignRandom_t campaignAudio;
static int campaignAudioReported;

void S_JAR_CampaignAudio(const char *info) {
    campaignAudio = {};
    campaignAudioReported = 0;
    if (!info || strcmp(Info_ValueForKey(info, "jar_campaign"), "1") ||
        strcmp(Info_ValueForKey(info, "g_gametype"), "0")) return;
    const char *sandbox = Info_ValueForKey(info, "jar_sandbox");
    if (*sandbox && strcmp(sandbox, "0")) return;
    int clients;
    jarCampaignRandom_t settings;
    if (!JAR_CR_Number(Info_ValueForKey(info, "sv_maxclients"), &clients) ||
        clients < 1 || clients > 4 ||
        JAR_CP_MapId(Info_ValueForKey(info, "mapname")) == JAR_CP_INVALID ||
        !JAR_CR_Decode(Info_ValueForKey(info, "jar_remix"), &settings) ||
        !(settings.flags & JAR_CR_SOUND)) return;

    // Playback order, predicted events and even the existence of a sound can
    // differ on a late join. Audio always uses the fixed source mapping.
    campaignAudio = {settings.flags & JAR_CR_SOUND, settings.seed, 0};
}

static void S_CampaignAudioReport(int role, const char *source, const char *target) {
    if (!s_show || s_show->integer != 3 || (campaignAudioReported & role)) return;
    campaignAudioReported |= role;
    Com_Printf("JA:R campaign audio %d %s -> %s\n", role, source, target);
}

// All candidates are known before any lookup. Missing data retains the
// original instead of shifting the result according to the local cache.
template<size_t N>
static const char *S_CampaignPick(const char *domain, const char *source, const char *const (&pool)[N]) {
    const uint32_t key = JAR_CR_Decision(&campaignAudio, "", 0, domain, source);
    const char *choice = nullptr;
    uint32_t best = 0;
    for (const char *candidate : pool) {
        if (!strcmp(source, candidate)) continue;
        const uint32_t score = JAR_CR_Score(key, candidate);
        if (!choice || score > best || (score == best && strcmp(candidate, choice) < 0)) {
            choice = candidate;
            best = score;
        }
    }
    return choice;
}

// Only numbered variants from the same actor and the same event family.
// These are the unscripted custom sounds precached in CG_PrecacheNPCSounds.
static bool S_CampaignBark(char *name) {
    static const struct { const char *base; int count; } families[] = {
        {"anger",3}, {"victory",3}, {"confuse",3}, {"pushed",3}, {"choke",3},
        {"chase",3}, {"cover",5}, {"detected",5}, {"outflank",2}, {"escaping",3},
        {"giveup",4}, {"look",2}, {"sight",3}, {"sound",3}, {"suspicious",5},
        {"combat",3}, {"jdetected",3}, {"taunt",3}, {"jchase",3}, {"jlost",3},
        {"deflect",3}, {"gloat",3}, {"death",3}
    };
    if (strncmp(name, "sound/chars/", 12)) return false;
    char *part = strchr(name + 12, '/');
    if (!part || part == name + 12 || strncmp(part, "/misc/", 6)) return false;
    part += 6;
    for (const auto &family : families) {
        const size_t length = strlen(family.base);
        if (strncmp(part, family.base, length)) continue;
        const int variant = part[length] - '0';
        if (variant < 1 || variant > family.count || part[length + 1]) return false;
        const uint32_t key = JAR_CR_Decision(&campaignAudio, "", 0, "bark", name);
        int next = 1 + key % (family.count - 1);
        if (next >= variant) ++next;
        part[length] = char('0' + next);
        return true;
    }
    return false;
}

static bool S_CampaignResident(const sfx_t *sfx, bool voice) {
    if (!sfx->bInMemory || sfx->bDefaultSound || !sfx->pSoundData ||
        sfx->iSoundLengthInSamples <= 0) return false;
    // Only the ordinary voice channel can copy a resident native decoder
    // header. In particular, the loop mixer requires random access PCM.
    if (sfx->pMP3StreamHeader) return voice && sfx->eSoundCompressionMethod == ct_MP3;
    return sfx->eSoundCompressionMethod == ct_16;
}

static sfx_t *S_JAR_CampaignSound(sfx_t *original, int channel, bool loop) {
    const int eligible = loop ? JAR_CR_LOOPS : JAR_CR_EFFECTS | JAR_CR_UI | JAR_CR_VOICES;
    if (!(campaignAudio.flags & eligible) || cls.state != CA_ACTIVE) return original;
#ifdef USE_OPENAL
    if (s_UseOpenAL) return original;
#endif
    // Mandatory CG_RegisterSounds cues. No registration, allocation, media
    // loading or decoding on the play path, even on the first loop frame.
    static const char *const effects[] = {
        "sound/weapons/melee/punch1", "sound/player/bodyfall_human1",
        "sound/weapons/saber/saberhup1", "sound/weapons/saber/saberblock1",
        "sound/weapons/saber/bounce1", "sound/weapons/saber/saberhit1",
        "sound/weapons/saber/saberon", "sound/weapons/force/push",
        "sound/weapons/force/pull", "sound/movers/switches/switch2",
        "sound/movers/switches/switch3", "sound/ambience/spark5",
        "sound/effects/glassbreak1", "sound/weapons/thermal/bounce1",
        "sound/player/pickuphealth", "sound/player/pickupshield"
    };
    static const char *const interfaceCues[] = {
        "sound/interface/zoomstart", "sound/interface/zoomend",
        "sound/weapons/rocket/tick", "sound/weapons/rocket/lock"
    };
    static const char *const loops[] = {
        "sound/weapons/saber/saberhum1", "sound/weapons/force/speedloop", "sound/interface/zoomloop"
    };
    const bool voice = !loop && (channel == CHAN_VOICE || channel == CHAN_VOICE_ATTEN ||
                                 channel == CHAN_VOICE_GLOBAL);
    if (channel == CHAN_MUSIC || channel == CHAN_ANNOUNCER ||
        !S_CampaignResident(original, voice)) return original;

    // S_FindName has already stripped the extension and lowercased the name.
    char source[MAX_QPATH];
    Q_strncpyz(source, original->sSoundName, sizeof(source));
    for (char *c = source; *c; ++c) if (*c == '\\') *c = '/';
    const bool ui = !strncmp(source, "sound/interface/", 16) || !strncmp(source, "sound/menu/", 11);
    const int role = loop ? JAR_CR_LOOPS : voice ? JAR_CR_VOICES : ui ? JAR_CR_UI : JAR_CR_EFFECTS;
    if (!(campaignAudio.flags & role)) return original;

    const char *target;
    if (voice) {
        if (!S_CampaignBark(source)) return original;
        target = source;
    } else {
        if (!ui && strncmp(source, "sound/weapons/", 14) && strncmp(source, "sound/player/", 13) &&
            strncmp(source, "sound/movers/", 13) && strncmp(source, "sound/effects/", 14) &&
            strncmp(source, "sound/ambience/", 15) && strncmp(source, "sound/vehicles/", 15))
            return original;
        // Retail effect and mover banks contain copies of sound/null.wav,
        // including one under a non-obvious effect name.
        const char *leaf = strrchr(source, '/');
        if ((leaf && !strcmp(leaf, "/null")) || !strcmp(source, "sound/effects/lavasplat") ||
            strstr(source, "altcharge") || strstr(source, "falling")) return original;
        target = loop ? S_CampaignPick("loop", source, loops) :
            ui ? S_CampaignPick("interface", source, interfaceCues) :
                 S_CampaignPick("effect", source, effects);
    }
    if (!target) return original;
    int remaining = s_numSfx;
    for (sfx_t *sfx = sfxHash[S_HashSFXName(target)]; sfx && remaining--; sfx = sfx->next) {
        if (strcmp(sfx->sSoundName, target)) continue;
        // A connecting client cannot have a previous level's warm cache.
        if (sfx->iLastLevelUsedOn != original->iLastLevelUsedOn ||
            !S_CampaignResident(sfx, voice)) break;
        SND_TouchSFX(sfx);
        S_CampaignAudioReport(role, original->sSoundName, target);
        return sfx;
    }
    return original;
}

// Only cgame submissions of a stock one-token world cue. Keep intentional
// silence, paired or scripted tracks, dynamic labels and engine restarts on
// the normal path. The native player remembers the chosen file for repeats.
void S_JAR_CGameMusic(const char *intro, const char *loop, qboolean loading) {
    static const char *const tracks[] = {
        "music/yavin2_old/yavtemp_explore.mp3", "music/t1_rail/rail_nowhere.mp3",
        "music/hoth2/hoth2_explore.mp3", "music/t1_fatal/tunnels_explore.mp3",
        "music/t1_sour/dealsour_explore.mp3", "music/t1_surprise/tusken_explore.mp3",
        "music/t2_dpred/impbaseb_explore.mp3", "music/t2_rancor/rancor_explore.mp3",
        "music/t2_rogue/narshaada_explore.mp3", "music/t2_wedge/besplat_explore.mp3",
        "music/t3_byss/alienhb_explore.mp3", "music/vjun2/impbasee_explore.mp3",
        "music/vjun3/vjun3_explore.mp3", "music/yavin1/swamp_explore.mp3",
        "music/yavin2/yavtemp2_explore.mp3"
    };
    if (s_soundStarted && (campaignAudio.flags & JAR_CR_MUSIC) &&
        cls.state >= CA_LOADING && cls.state <= CA_ACTIVE && intro && (!loop || !*loop) &&
        (!strcmp(intro, tracks[0]) || !strcmp(intro, tracks[1]))) {
        const char *target = S_CampaignPick("music", intro, tracks);
        if (target && FS_ReadFile(intro, nullptr) > 0 && FS_ReadFile(target, nullptr) > 0) {
            S_CampaignAudioReport(JAR_CR_MUSIC, intro, target);
            intro = target;
        }
    }
    S_StartBackgroundTrack(intro, loop, loading);
}
