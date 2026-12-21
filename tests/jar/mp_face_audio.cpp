#define NOMINMAX
#define USE_OPENAL
#include "client/snd_local.h"
#include "qcommon/jar_face.h"
#include <cassert>
#include <cstdio>
#include <vector>
dma_t dma{};
int s_soundtime=1;
int s_entityWavVol[MAX_GENTITIES]={},s_entityWavVol_back[MAX_GENTITIES]={};
static float jarVoiceEnergy[MAX_GENTITIES]={};
qboolean s_soundStarted=qtrue,s_soundMuted=qfalse;
static cvar_t thresholds[4];
cvar_t*s_lip_threshold_1=&thresholds[0],*s_lip_threshold_2=&thresholds[1],*s_lip_threshold_3=&thresholds[2],*s_lip_threshold_4=&thresholds[3];
#ifdef USE_OPENAL
int s_UseOpenAL=0;
#endif
#include "../../codemp/client/snd_jar_voice.inc"

// Compare both production samplers at identical positions. Use complete
// windows for the SP reference. MP's truncated windows are tested below.
namespace reference {
 // The SP channel uses a signed start sample.
 struct channel_t {
  int startSample, entnum;
  sfx_t *thesfx;
  int iMP3SlidingDecodeWindowPos;
  byte *MP3SlidingDecodeBuffer;
 };
#include "../../code/client/jar_audio_amplitude.inc"
}

static void CheckSpeechPoses() {
 const int levels[] = {0, 7, 23, 28, 33, 4, 45, 14};
 std::vector<short> pcm(16384);
 for (size_t i = 0; i < pcm.size(); ++i) {
  int amplitude = levels[i / 2048] * 256;
  pcm[i] = short(i % 11 < 5 ? -amplitude : amplitude);
 }
 sfx_t sound{};
 sound.pSoundData = pcm.data();
 sound.iSoundLengthInSamples = int(pcm.size());
 sound.fVolRange = 128;
 channel_t voice{};
 voice.thesfx = &sound;
 voice.entnum = 24;
 voice.iMP3SlidingDecodeWritePos = int(pcm.size() * sizeof(short));
 assert(voice.iMP3SlidingDecodeWritePos <= sizeof(voice.MP3SlidingDecodeBuffer));
 std::memcpy(voice.MP3SlidingDecodeBuffer, pcm.data(), voice.iMP3SlidingDecodeWritePos);
 reference::channel_t original{0, 24, &sound, 0, reinterpret_cast<byte *>(pcm.data())};
 for (auto codec : {ct_16, ct_MP3}) {
  sound.eSoundCompressionMethod = codec;
  unsigned poses = 0;
  for (int offset = 0; offset + 1000 <= int(pcm.size()); offset += 13) {
   int expected = reference::S_CheckAmplitude(&original, offset);
   float energy = jarVoiceEnergy[voice.entnum];
   assert(expected == -1 || (expected >= 1 && expected <= 4));
   poses |= 1u << (expected == -1 ? 0 : expected);
   for (int seek : {0, offset / 2, offset}) {
    voice.sceneSamples = seek;
    assert(S_CheckAmplitude(&voice, offset - seek) == expected);
    assert(jarVoiceEnergy[voice.entnum] == energy);
   }
   voice.sceneSamples = 0;
  }
  assert(poses == 31);
  // A late joiner hears the requested sample immediately, while face
  // analysis uses the same callback positions as a full playback.
  for (const int block : {256, 512, 1024, 2048}) {
   dma.speed = 44100;
   dma.callbackFrames = block;
   for (int seek = 1; seek < 10240; seek += 31) {
    const int nearest = ((seek + block / 2) / block) * block;
    voice.sceneSamples = seek;
    for (int advance : {0, block, block * 2}) {
     const int expected = reference::S_CheckAmplitude(&original, nearest + advance);
     const float energy = jarVoiceEnergy[voice.entnum];
     assert(S_CheckAmplitude(&voice, advance) == expected);
     assert(jarVoiceEnergy[voice.entnum] == energy);
     assert(voice.sceneSamples == seek);
    }
   }
  }
  // Do not step off the clip or retime unusual high-latency devices.
  assert(S_ScenePoseSample(16383, 16383, 16384) == 16383);
  dma.callbackFrames = 4096;
  assert(S_ScenePoseSample(670, 670, 16384) == 670);
  dma = {};
  voice.sceneSamples = 0;
 }
}

// A soft syllable in the final MP3 block closes the mouth in SP.
// Dropping the padded part of that block raises its measured amplitude.
static void CheckLastBlock() {
 sfx_t sound{};
 sound.eSoundCompressionMethod = ct_MP3;
 sound.fVolRange = 100;
 sound.iSoundLengthInSamples = 1400;
 channel_t voice{};
 voice.thesfx = &sound;
 voice.entnum = 28;
 voice.iMP3SlidingDecodeWritePos = 600;
 short soft = 7 * 256;
 for (int n = 0; n < voice.iMP3SlidingDecodeWritePos; n += 2)
  std::memcpy(voice.MP3SlidingDecodeBuffer + n, &soft, sizeof(soft));
 reference::channel_t original{0, 28, &sound, 0, voice.MP3SlidingDecodeBuffer};
 assert(reference::S_CheckAmplitude(&original, 0) == -1);
 // Unpublished data must be ignored even if the buffer was reused.
 std::memset(voice.MP3SlidingDecodeBuffer + 600, 0x7f, 400);
 assert(S_CheckAmplitude(&voice, 0) == 1);
 voice.mp3SilentTail = true;
 assert(S_CheckAmplitude(&voice, 0) == -1);
 voice.iMP3SlidingDecodeWindowPos = 4096;
 assert(S_CheckAmplitude(&voice, 0) == 0);
}

int main(){
 thresholds[0].value=.3f;thresholds[1].value=4;thresholds[2].value=6;thresholds[3].value=8;
 CheckSpeechPoses();
 CheckLastBlock();
 std::vector<short> pcm(1200);sfx_t sound{};sound.pSoundData=pcm.data();sound.iSoundLengthInSamples=(int)pcm.size();sound.fVolRange=128;sound.eSoundCompressionMethod=ct_16;
 channel_t channel{};channel.thesfx=&sound;channel.entnum=23;
 const int amplitudes[]={0,2048,4096,8192,16384},levels[]={-1,1,1,4,4};float previous=0;
 for(int n=0;n<5;++n){std::fill(pcm.begin(),pcm.end(),short(amplitudes[n]));int level=S_CheckAmplitude(&channel,0);assert(level==levels[n]);s_entityWavVol[23]=level;float energy=S_JAR_VoiceEnergy(23);assert(n?energy>previous:energy==0);previous=energy;assert(pcm.front()==amplitudes[n]&&pcm.back()==amplitudes[n]);}
 next_amplitude=100;assert(S_CheckAmplitude(&channel,10)==4&&S_JAR_VoiceEnergy(23)==previous);next_amplitude=0;
 s_soundMuted=qtrue;assert(!S_JAR_VoiceEnergy(23));s_soundMuted=qfalse;s_soundStarted=qfalse;assert(!S_JAR_VoiceEnergy(23));s_soundStarted=qtrue;
 s_entityWavVol[23]=-1;assert(!S_JAR_VoiceEnergy(23));s_entityWavVol[23]=4;
 assert(!S_JAR_VoiceEnergy(-1)&&!S_JAR_VoiceEnergy(MAX_GENTITIES));
 // A late joiner samples only the remaining audio, including the last sample.
 channel.sceneSamples=1199;pcm.back()=0;assert(S_CheckAmplitude(&channel,0)==-1);
 pcm.back()=32767;assert(S_CheckAmplitude(&channel,0)==4);assert(!S_CheckAmplitude(&channel,1));
 channel.sceneSamples=0;
 // End-of-clip and one-sample clips must not read one element past PCM.
 assert(!S_CheckAmplitude(&channel,1200)&&!jarVoiceEnergy[23]);sound.iSoundLengthInSamples=1;assert(S_CheckAmplitude(&channel,0)==4);assert(!S_CheckAmplitude(&channel,1));
 sound.pSoundData=nullptr;assert(!S_CheckAmplitude(&channel,0));sound.pSoundData=pcm.data();channel.startSample=START_SAMPLE_IMMEDIATE;assert(!S_CheckAmplitude(&channel,0));channel.startSample=0;
 channel.entnum=MAX_GENTITIES;assert(!S_CheckAmplitude(&channel,0));channel.entnum=23;assert(!S_CheckAmplitude(nullptr,0));
 // Exercise actual decoded-window sampling, including truncated/negative/
 // stale windows. Only bytes published by the decoder may be consumed.
 sound.eSoundCompressionMethod=ct_MP3;sound.iSoundLengthInSamples=1200;channel.iMP3SlidingDecodeWritePos=600;
 short value=8192;for(int n=0;n<600;n+=2)std::memcpy(channel.MP3SlidingDecodeBuffer+n,&value,2);
 assert(S_CheckAmplitude(&channel,0)==4&&jarVoiceEnergy[23]>.5f);
 channel.iMP3SlidingDecodeWindowPos=10000;assert(!S_CheckAmplitude(&channel,0)&&!jarVoiceEnergy[23]);channel.iMP3SlidingDecodeWindowPos=0;
 channel.iMP3SlidingDecodeWritePos=1;assert(!S_CheckAmplitude(&channel,0));channel.iMP3SlidingDecodeWritePos=-1;assert(!S_CheckAmplitude(&channel,0));
#ifdef USE_OPENAL
 s_UseOpenAL=1;for(int level=-1;level<=4;++level){s_entityWavVol[23]=level;assert(S_JAR_VoiceEnergy(23)==(level>0?level*.25f:0));}
#endif
 puts("MP voice envelope: native legacy levels, continuous PCM/MP3 energy, sample/window bounds, silence/mute/stopped guards and cached cadence passed.");
}
