// SPDX-License-Identifier: GPL-2.0-only
// Run the production playback decisions against a tiny resident sound bank.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "client/snd_local.h"
#include <cassert>
#include <string>

static const char *campaign = "1", *sandbox = "0", *game = "0", *party = "4", *map = "hoth2";
char *Info_ValueForKey(const char *info, const char *key) {
    if (!strcmp(key, "jar_campaign")) return const_cast<char *>(campaign);
    if (!strcmp(key, "jar_sandbox")) return const_cast<char *>(sandbox);
    if (!strcmp(key, "g_gametype")) return const_cast<char *>(game);
    if (!strcmp(key, "sv_maxclients")) return const_cast<char *>(party);
    if (!strcmp(key, "mapname")) return const_cast<char *>(map);
    assert(!strcmp(key, "jar_remix"));
    return const_cast<char *>(info);
}

static int lookups, touches, reports, musicChecks, musicStarts;
static int s_numSfx = 2, s_soundStarted = 1;
static struct { connstate_t state; } cls = {CA_ACTIVE};
static cvar_t debugAudio;
cvar_t *s_show = &debugAudio;
static short samples[1];
static MP3STREAM voiceDecoder;
static sfx_t collision, resident, *sfxHash[] = {&collision};
static std::string requested, missingMusic, playing, repeat;
static qboolean preload;
static bool available = true;

static sfx_t Cue(const char *name) {
    sfx_t s = {};
    s.pSoundData = samples;
    s.iSoundLengthInSamples = 100;
    Q_strncpyz(s.sSoundName, name, sizeof(s.sSoundName));
    s.bInMemory = qtrue;
    return s;
}

// Simulate an unrelated hash collision before the one selected cue.
static long S_HashSFXName(const char *name) {
    ++lookups;
    requested = name;
    Q_strncpyz(resident.sSoundName, available ? name : "other", sizeof(resident.sSoundName));
    return 0;
}

void SND_TouchSFX(sfx_t *sfx) { assert(sfx == &resident); ++touches; }
void QDECL Com_Printf(const char *format, ...) {
    assert(strstr(format, "campaign audio"));
    ++reports;
}

long FS_ReadFile(const char *path, void **data) {
    ++musicChecks;
    assert(!data && !strncmp(path, "music/", 6));
    return missingMusic == path ? 0 : 100;
}

void S_StartBackgroundTrack(const char *intro, const char *loop, qboolean loading) {
    ++musicStarts;
    playing = intro ? intro : "";
    repeat = loop ? loop : "";
    preload = loading;
}

// Enable the guarded OpenAL path without an actual output device.
#ifndef USE_OPENAL
#define USE_OPENAL
#endif
static int s_UseOpenAL;
#include "client/snd_jar_campaign_audio.inc"

static void Disabled(const char *info) {
    S_JAR_CampaignAudio(info);
    assert(!campaignAudio.flags);
}

static void Gates() {
    S_JAR_CampaignAudio("7936:42:0");
    assert(campaignAudio.flags == JAR_CR_SOUND);
    Disabled(nullptr);
    Disabled("");
    Disabled("0:0:0");
    Disabled("31:42:1");
    Disabled("7936:42:2");
    Disabled("7936:2147483648:0");
    Disabled("7936:42:1:1");
    Disabled("131072:42:0");
    campaign = "0"; Disabled("7936:42:0"); campaign = "1";
    sandbox = "1"; Disabled("7936:42:0"); sandbox = "";
    party = "5"; Disabled("7936:42:0");
    party = "2x"; Disabled("7936:42:0");
    party = "0"; Disabled("7936:42:0"); party = "2";
    map = "mp/ffa3"; Disabled("7936:42:0"); map = "academy1";
    game = "1"; Disabled("7936:42:0"); game = "0";
    sfx_t sound = Cue("sound/weapons/saber/saberon");
    assert(S_JAR_CampaignSound(&sound, CHAN_AUTO, false) == &sound);
    S_JAR_CGameMusic("music/t1_rail/rail_nowhere.mp3", "", qtrue);
    assert(!lookups && !touches && !reports && !musicChecks);
}

static void Roles() {
    sfx_t shot = Cue("sound/weapons/saber/saberon");
    sfx_t zoom = Cue("sound/interface/zoomstart");
    sfx_t bark = Cue("sound/chars/guard/misc/anger1");
    S_JAR_CampaignAudio("256:42:0");
    assert(S_JAR_CampaignSound(&shot, CHAN_WEAPON, false) == &resident);
    const auto target = requested;
    assert(target == "sound/weapons/melee/punch1" && touches == 1 && !reports);
    assert(S_JAR_CampaignSound(&zoom, CHAN_AUTO, false) == &zoom);
    assert(S_JAR_CampaignSound(&shot, CHAN_AUTO, true) == &shot);
    assert(S_JAR_CampaignSound(&bark, CHAN_VOICE, false) == &bark);
    assert(S_JAR_CampaignSound(&bark, CHAN_AUTO, false) == &bark);
    assert(S_JAR_CampaignSound(&shot, CHAN_VOICE, false) == &shot);
    assert(S_JAR_CampaignSound(&shot, CHAN_ANNOUNCER, false) == &shot);
    assert(S_JAR_CampaignSound(&shot, CHAN_MUSIC, false) == &shot);
    assert(lookups == 1);
    // A guest starts with a different cache and hears another role first.
    debugAudio.integer = 3;
    map = "t1_rail";
    S_JAR_CampaignAudio("7936:42:1");
    assert(S_JAR_CampaignSound(&zoom, CHAN_LOCAL_SOUND, false) == &resident);
    assert(requested == "sound/weapons/rocket/tick");
    assert(S_JAR_CampaignSound(&zoom, CHAN_AUTO, true) == &resident);
    assert(requested == "sound/weapons/force/speedloop" ||
           requested == "sound/interface/zoomloop" || requested == "sound/weapons/saber/saberhum1");
    assert(S_JAR_CampaignSound(&bark, CHAN_VOICE, false) == &resident);
    assert(requested == "sound/chars/guard/misc/anger2" || requested == "sound/chars/guard/misc/anger3");
    sfx_t alias = Cue("sound\\weapons\\saber\\saberon");
    assert(S_JAR_CampaignSound(&alias, CHAN_AUTO, false) == &resident && requested == target);
    assert(S_JAR_CampaignSound(&shot, CHAN_AUTO, false) == &resident && requested == target);
    assert(reports == 4 && !musicChecks);
    debugAudio.integer = 0;
    S_JAR_CampaignAudio("512:42:0");
    assert(S_JAR_CampaignSound(&zoom, CHAN_LOCAL, false) == &resident);
    assert(requested == "sound/weapons/rocket/tick");
    assert(S_JAR_CampaignSound(&shot, CHAN_AUTO, false) == &shot);
    assert(S_JAR_CampaignSound(&zoom, CHAN_AUTO, true) == &zoom);
    S_JAR_CampaignAudio("1024:42:1");
    sfx_t hum = Cue("sound/weapons/saber/saberhum1");
    assert(S_JAR_CampaignSound(&hum, CHAN_AUTO, true) == &resident);
    assert(requested == "sound/weapons/force/speedloop");
    assert(S_JAR_CampaignSound(&zoom, CHAN_AUTO, false) == &zoom);
    S_JAR_CampaignAudio("4096:42:0");
    assert(S_JAR_CampaignSound(&bark, CHAN_VOICE, false) == &resident);
    assert(S_JAR_CampaignSound(&shot, CHAN_AUTO, false) == &shot);
    S_JAR_CampaignAudio("7936:42:0");
    bool varied = false;
    for (int i = 0; i < 256; ++i) {
        campaignAudio.seed = i;
        assert(S_JAR_CampaignSound(&shot, CHAN_AUTO, false) == &resident);
        assert(requested != shot.sSoundName);
        varied |= requested != target;
    }
    assert(varied);
    for (const char *name : {"sound/null", "sound/effects/null", "sound/effects/lavasplat",
                             "sound/movers/doors/null", "sound\\movers\\objects\\null",
                             "music/cinematic_1", "*death1", "sound/weapons/altcharge",
                             "sound/player/falling1", "sound/chars/guard/misc/line01",
                             "sound/chars/guard/misc/anger12", "sound/chars/guard/story/anger1"}) {
        sfx_t cue = Cue(name);
        assert(S_JAR_CampaignSound(&cue, CHAN_AUTO, false) == &cue);
        assert(S_JAR_CampaignSound(&cue, CHAN_AMBIENT, true) == &cue);
        assert(S_JAR_CampaignSound(&cue, CHAN_VOICE, false) == &cue);
    }
}

static void Fallback() {
    S_JAR_CampaignAudio("7936:2147483647:0");
    sfx_t source = Cue("sound/weapons/saber/saberhum1");
    auto loop = [&]() { return S_JAR_CampaignSound(&source, CHAN_AUTO, true); };
    assert(loop() == &resident);
    const int before = touches;
    const auto choice = requested;
    available = false;
    assert(loop() == &source && requested == choice);
    available = true;
    resident.bDefaultSound = qtrue; assert(loop() == &source); resident.bDefaultSound = qfalse;
    resident.bInMemory = qfalse; assert(loop() == &source); resident.bInMemory = qtrue;
    resident.iLastLevelUsedOn = -1; assert(loop() == &source); resident.iLastLevelUsedOn = 0;
    resident.pSoundData = nullptr; assert(loop() == &source); resident.pSoundData = samples;
    resident.iSoundLengthInSamples = 0; assert(loop() == &source); resident.iSoundLengthInSamples = 100;
    cls.state = CA_LOADING; assert(loop() == &source); cls.state = CA_ACTIVE;
    s_UseOpenAL = 1; assert(loop() == &source); s_UseOpenAL = 0;
    source.bDefaultSound = qtrue; assert(loop() == &source); source.bDefaultSound = qfalse;
    resident.pMP3StreamHeader = &voiceDecoder;
    resident.eSoundCompressionMethod = ct_MP3;
    assert(loop() == &source && touches == before);
    sfx_t bark = Cue("sound/chars/guard/misc/taunt2");
    assert(S_JAR_CampaignSound(&bark, CHAN_VOICE, false) == &resident);
    assert(bark.iSoundLengthInSamples == 100 && !bark.pMP3StreamHeader);
    resident = Cue("other");
    assert(loop() == &resident && requested == choice);
    S_JAR_CampaignAudio(nullptr);
    assert(loop() == &source);
}

static void Music() {
    const char *world = "music/t1_rail/rail_nowhere.mp3";
    S_JAR_CampaignAudio("2048:17:1");
    const int starts = musicStarts;
    S_JAR_CGameMusic("", "", qtrue);
    assert(playing.empty() && preload);
    S_JAR_CGameMusic("hoth2", "", qfalse);
    assert(playing == "hoth2");
    S_JAR_CGameMusic(world, world, qfalse);
    assert(playing == world && repeat == world);
    S_JAR_CGameMusic("music/cinematic_1.mp3", "", qfalse);
    assert(playing == "music/cinematic_1.mp3");
    assert(!musicChecks && musicStarts == starts + 4);
    cls.state = CA_LOADING;
    S_JAR_CGameMusic(world, "", qtrue);
    assert(playing != world && !playing.empty() && repeat.empty() && preload && musicChecks == 2);
    const auto choice = playing;
    cls.state = CA_ACTIVE;
    S_JAR_CampaignAudio("7936:17:0");
    S_JAR_CGameMusic(world, "", qfalse);
    assert(playing == choice && !preload);
    missingMusic = choice;
    S_JAR_CGameMusic(world, "", qfalse);
    assert(playing == world);
    missingMusic = world;
    S_JAR_CGameMusic(world, "", qfalse);
    assert(playing == world);
    missingMusic.clear();
    s_soundStarted = 0;
    S_JAR_CGameMusic(world, "", qfalse);
    assert(playing == world && musicChecks == 7);
}

int main() {
    collision = Cue("other");
    collision.next = &resident;
    resident = Cue("sample");
    Gates();
    Roles();
    Fallback();
    Music();
}
