// SPDX-License-Identifier: GPL-2.0-or-later
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "../../shared/sdl/jar_test_audio_driver.h"
#include "../../shared/sys/jar_test_silent.h"
#include <atomic>
#include <cstdio>

static std::atomic<unsigned> mixedBytes;
static void SDLCALL MixSilence(void *, Uint8 *stream, int bytes)
{
    SDL_memset(stream, 0, bytes);
    mixedBytes += bytes;
}

int main()
{
    SDL_SetMainReady();
    if (!JAR_TestSilentRequested()) return 1;
    bool owns = false;
    for (int restart = 0; restart != 3; ++restart) {
        if (SDL_GetCurrentAudioDriver() || !JAR_StartTestAudioDriver(owns) || !owns)
            return 2;
        if (!SDL_WasInit(SDL_INIT_AUDIO) || SDL_strcmp(SDL_GetCurrentAudioDriver(), "dummy"))
            return 3;
        SDL_AudioSpec desired = {}, obtained = {};
        desired.freq = 22050;
        desired.format = AUDIO_S16SYS;
        desired.channels = 2;
        desired.samples = 256;
        desired.callback = MixSilence;
        SDL_AudioDeviceID device = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
        if (!device) { std::fprintf(stderr, "%s\n", SDL_GetError()); return 4; }
        mixedBytes = 0;
        SDL_PauseAudioDevice(device, 0);
        for (int wait = 0; wait < 200 && !mixedBytes.load(); ++wait)
            SDL_Delay(10);
        SDL_CloseAudioDevice(device);
        if (!mixedBytes.load()) return 5;
        std::printf("dummy mixer cycle %d: %u bytes\n", restart + 1, mixedBytes.load());
        JAR_StopTestAudioDriver(owns);
        if (owns || SDL_WasInit(SDL_INIT_AUDIO) || SDL_GetCurrentAudioDriver()) return 6;
    }
    return 0;
}
