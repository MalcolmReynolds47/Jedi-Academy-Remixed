// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../shared/sys/jar_test_silent.h"
#include <cassert>
#include <cstring>

// The deliberately fake audio API can model a pre-existing physical driver
// without ever initializing SDL, loading OpenAL or opening a real endpoint.
static const char *currentDriver;
static const char *providedDriver;
static int starts, stops, errors;
static const char *SDL_GetCurrentAudioDriver() { return currentDriver; }
static int forcedEnv, forcedHint;
enum { SDL_INIT_AUDIO = 0x10, SDL_HINT_OVERRIDE = 2 };
static int SDL_setenv(const char *key, const char *value, int overwrite)
{
    assert(!std::strcmp(key, "SDL_AUDIODRIVER") && !std::strcmp(value, "dummy") && overwrite);
    ++forcedEnv;
    return 0;
}
static int SDL_SetHintWithPriority(const char *key, const char *value, int priority)
{
    assert(!std::strcmp(key, "SDL_AUDIODRIVER") && !std::strcmp(value, "dummy") && priority == SDL_HINT_OVERRIDE);
    ++forcedHint;
    return 1;
}
static int SDL_WasInit(int flags) { return currentDriver ? flags : 0; }
static int SDL_InitSubSystem(int flags)
{
    assert(flags == SDL_INIT_AUDIO && forcedEnv > starts && forcedHint > starts);
    ++starts;
    currentDriver = providedDriver;
    return providedDriver ? 0 : -1;
}
static int SDL_strcmp(const char *a, const char *b) { return std::strcmp(a, b); }
static void SDL_QuitSubSystem(int flags) { assert(flags == SDL_INIT_AUDIO); ++stops; currentDriver = nullptr; }
static int SDL_SetError(const char *) { ++errors; return -1; }
#include "../../shared/sdl/jar_test_audio_driver.h"

int main(int argc, char **argv)
{
    const bool silent = (argc == 1);
    assert(silent || (argc == 2 && std::strcmp(argv[1], "0") == 0));
    assert(JAR_TestSilentRequested() == silent);
    assert(JAR_AllowOpenAL(true) == !silent && !JAR_AllowOpenAL(false));

    // snd_restart must inherit the startup decision even if a library changes
    // this process's environment while the mixer is running.
#ifdef _WIN32
    _putenv_s("JAR_TEST_SILENT", silent ? "0" : "1");
#else
    setenv("JAR_TEST_SILENT", silent ? "0" : "1", 1);
#endif
    assert(JAR_TestSilentRequested() == silent);
    if (!silent) return 0;

    bool owns = false;
    providedDriver = "dummy";
    for (int restart = 0; restart < 3; ++restart) {
        assert(JAR_StartTestAudioDriver(owns) && owns);
        assert(JAR_StartTestAudioDriver(owns) && starts == restart + 1);
        JAR_StopTestAudioDriver(owns);
        assert(!owns && !currentDriver && stops == restart + 1);
    }
    currentDriver = "dummy";
    assert(JAR_StartTestAudioDriver(owns) && !owns);
    JAR_StopTestAudioDriver(owns);
    assert(currentDriver && stops == 3);

    currentDriver = "physical";
    assert(!JAR_StartTestAudioDriver(owns) && !owns && starts == 3 && errors == 1);
    JAR_StopTestAudioDriver(owns);
    assert(currentDriver && stops == 3);

    currentDriver = nullptr;
    providedDriver = nullptr;
    assert(!JAR_StartTestAudioDriver(owns) && !owns && starts == 4);
    providedDriver = "unexpected";
    assert(!JAR_StartTestAudioDriver(owns) && !owns && !currentDriver && stops == 4 && errors == 2);
}
