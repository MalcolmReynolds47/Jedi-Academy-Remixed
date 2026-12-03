// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// The packaged SDL opens devices only after SDL_INIT_AUDIO is registered.
// Enforce dummy through both the legacy environment selector and the SDL hint
// before initialization, then verify the active backend before opening a device.
inline bool JAR_StartTestAudioDriver(bool &ownsDriver)
{
    const char *driver = SDL_GetCurrentAudioDriver();
    if (!driver) {
        if (SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) < 0 ||
            !SDL_SetHintWithPriority("SDL_AUDIODRIVER", "dummy", SDL_HINT_OVERRIDE) ||
            SDL_InitSubSystem(SDL_INIT_AUDIO) < 0)
            return false;
        ownsDriver = true;
        driver = SDL_GetCurrentAudioDriver();
    }
    if (driver && SDL_strcmp(driver, "dummy") == 0 && SDL_WasInit(SDL_INIT_AUDIO))
        return true;
    if (ownsDriver) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        ownsDriver = false;
    }
    SDL_SetError("JA:R silent tests require the SDL dummy audio driver");
    return false;
}

inline void JAR_StopTestAudioDriver(bool &ownsDriver)
{
    if (ownsDriver) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        ownsDriver = false;
    }
}
