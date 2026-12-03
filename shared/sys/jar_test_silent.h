// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdlib>
#include <cstring>

// Only a process explicitly started by the test harness opts in.
inline bool JAR_TestSilentRequested()
{
    static const bool requested = []() {
        const char *value = std::getenv("JAR_TEST_SILENT");
        return value && std::strcmp(value, "1") == 0;
    }();
    return requested;
}

inline bool JAR_AllowOpenAL(bool configured)
{
    return configured && !JAR_TestSilentRequested();
}
