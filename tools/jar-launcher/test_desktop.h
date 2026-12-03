// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "../../shared/sys/jar_test_silent.h"
#include <windows.h>
#include <cwchar>
#include <string>
#include <vector>

inline bool JAR_IsTestDesktopName(const wchar_t *name)
{
    const wchar_t prefix[] = L"JAR-QA-";
    if (std::wcslen(name) != 39 || std::wcsncmp(name, prefix, 7) != 0)
        return false;
    return std::wcsspn(name + 7, L"0123456789abcdef") == 32;
}

inline bool JAR_TestEngineSupportsIsolation(const std::wstring &engine)
{
    DWORD unused = 0;
    const DWORD size = GetFileVersionInfoSizeW(engine.c_str(), &unused);
    if (!size) return false;
    std::vector<BYTE> version(size);
    if (!GetFileVersionInfoW(engine.c_str(), 0, size, version.data())) return false;
    void *value = nullptr;
    UINT length = 0;
    const wchar_t key[] = L"\\StringFileInfo\\040904b0\\JARTestIsolation";
    const wchar_t expected[] = L"mp-engine-v1";
    return VerQueryValueW(version.data(), key, &value, &length) && value &&
        length == sizeof(expected) / sizeof(*expected) &&
        std::wmemcmp(static_cast<const wchar_t *>(value), expected, length) == 0;
}

// A grandchild launched without lpDesktop may be assigned to WinSta0 even if
// its launcher is private. Borrow the actual station and desktop names only
// after checking both against the supervisor's per-run environment.
inline bool JAR_ResolveTestDesktop(const std::wstring &engine, std::wstring &childDesktop)
{
    const wchar_t *expectedStation = _wgetenv(L"JAR_TEST_STATION");
    const wchar_t *expectedDesktop = _wgetenv(L"JAR_TEST_DESKTOP");
    if (!expectedStation && !expectedDesktop) return true;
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
        std::wcscmp(expectedStation, station) || std::wcscmp(expectedDesktop, desktop) ||
        !JAR_TestEngineSupportsIsolation(engine))
        return false;
    childDesktop = std::wstring(station) + L"\\" + desktop;
    return true;
}
