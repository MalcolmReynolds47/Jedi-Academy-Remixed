// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <SDL.h>
#ifdef _WIN32
#include <SDL_syswm.h>
#endif

class WindowGamma
{
public:
	using Ramp = Uint16[3][256];

	void set(const Ramp& ramp)
	{
		SDL_memcpy(desired, ramp, sizeof(desired));
		valid = true;
		queueRestore();
	}

	void queueRestore()
	{
		pending = valid;
	}

	void update(SDL_Window* window)
	{
		if (!window || (!pending && !settling && !observing))
			return;

		const Uint32 now = SDL_GetTicks();
		// Windows can briefly restore the desktop ramp more than once while
		// entering fullscreen. Check quickly during that transition only.
		const Uint32 checkInterval = now - restoreStarted < 2500u ? 100u : 2000u;
		if (!pending && now - lastUpdate < (settling ? 250u : checkInterval))
			return;
		if (SDL_GetKeyboardFocus() != window || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED))
			return;

		lastUpdate = now;
		if (!pending && !settling)
		{
			Ramp current;
			if (!readDisplayRamp(window, current) || SDL_memcmp(current, observed, sizeof(current)) == 0)
				return;
		}

		// Start the settle timer on the first focused frame, even after a long minimize.
		if (pending)
			restoreStarted = now;
		settling = pending;
		pending = false;
		if (SDL_SetWindowGammaRamp(window, desired[0], desired[1], desired[2]) < 0)
			Com_DPrintf("SDL_SetWindowGammaRamp() failed: %s\n", SDL_GetError());

		// Drivers may quantize or reject a ramp. Track the actual result so a
		// stable display does not receive a gamma write every time we check.
		observing = readDisplayRamp(window, observed);
	}

private:
	static bool readDisplayRamp(SDL_Window* window, Ramp& ramp)
	{
#ifdef _WIN32
		// SDL_GetWindowGammaRamp returns SDL's cached request. Only the display
		// DC can tell us whether Windows reset the ramp after a mode switch.
		SDL_SysWMinfo info;
		SDL_VERSION(&info.version);
		if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS)
			return false;
		MONITORINFOEXW monitor = {};
		monitor.cbSize = sizeof(monitor);
		if (!GetMonitorInfoW(MonitorFromWindow(info.info.win.window, MONITOR_DEFAULTTONULL), &monitor))
			return false;
		HDC dc = CreateDCW(L"DISPLAY", monitor.szDevice, nullptr, nullptr);
		if (!dc)
			return false;
		const BOOL ok = GetDeviceGammaRamp(dc, ramp);
		DeleteDC(dc);
		return ok != FALSE;
#else
		return false;
#endif
	}

	Ramp desired = {};
	Ramp observed = {};
	bool valid = false;
	bool pending = false;
	bool settling = false;
	bool observing = false;
	Uint32 lastUpdate = 0;
	Uint32 restoreStarted = 0;
};
