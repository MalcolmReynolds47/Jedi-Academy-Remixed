// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "jar_test_silent.h"
#include <windows.h>
#include <cwchar>
#include <string>

inline bool JAR_IsTestDesktopName(const wchar_t *name)
{
    const wchar_t prefix[] = L"JAR-QA-";
    if (std::wcslen(name) != 39 || std::wcsncmp(name, prefix, 7) != 0)
        return false;
    return std::wcsspn(name + 7, L"0123456789abcdef") == 32;
}

// Called on the thread that owns the window. Environment alone is insufficient.
inline bool JAR_VerifiedTestDesktop(std::wstring *path = nullptr)
{
    const wchar_t *expectedStation = _wgetenv(L"JAR_TEST_STATION");
    const wchar_t *expectedDesktop = _wgetenv(L"JAR_TEST_DESKTOP");
    if (!JAR_TestSilentRequested() || !expectedStation || !expectedDesktop ||
        !*expectedStation || !JAR_IsTestDesktopName(expectedDesktop))
        return false;

    HWINSTA stationHandle = GetProcessWindowStation();
    HDESK desktopHandle = GetThreadDesktop(GetCurrentThreadId());
    USEROBJECTFLAGS flags = {};
    wchar_t station[256] = {}, desktop[256] = {};
    DWORD needed = 0;
    if (!stationHandle || !desktopHandle ||
        !GetUserObjectInformationW(stationHandle, UOI_FLAGS, &flags, sizeof(flags), &needed) ||
        (flags.dwFlags & WSF_VISIBLE) ||
        !GetUserObjectInformationW(stationHandle, UOI_NAME, station, sizeof(station), &needed) ||
        !GetUserObjectInformationW(desktopHandle, UOI_NAME, desktop, sizeof(desktop), &needed) ||
        std::wcscmp(expectedStation, station) || std::wcscmp(expectedDesktop, desktop))
        return false;
    if (path)
        *path = std::wstring(station) + L"\\" + desktop;
    return true;
}
