// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "../../shared/sys/jar_test_desktop.h"
#include <vector>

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

// The child must inherit the verified station explicitly through lpDesktop.
inline bool JAR_ResolveTestDesktop(const std::wstring &engine, std::wstring &childDesktop)
{
    if (!_wgetenv(L"JAR_TEST_STATION") && !_wgetenv(L"JAR_TEST_DESKTOP"))
        return true;
    std::wstring verified;
    if (!JAR_VerifiedTestDesktop(&verified) || !JAR_TestEngineSupportsIsolation(engine))
        return false;
    childDesktop.swap(verified);
    return true;
}
