// Effective multiplayer hosting rules shared by UI and server. GPL-2.0-only.
#pragma once
#include <string.h>

static inline int JAR_MP_AutosaveSeconds(int seconds) {
 return seconds <= 0 ? 0 : seconds < 30 ? 30 : seconds > 3600 ? 3600 : seconds;
}

// Automatic slots use the map checksum and name. Optional suffixes must fit
// the existing 32-byte journal name without truncation or path components.
#define JAR_WORLD_BASE_LENGTH 22
#define JAR_WORLD_SUFFIX (32 - JAR_WORLD_BASE_LENGTH - 1)
static inline int JAR_MP_WorldSuffix(const char *s) {
 if (!s || strlen(s) > JAR_WORLD_SUFFIX) return 0;
 for (; *s; ++s)
  if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
        (*s >= '0' && *s <= '9') || *s == '_' || *s == '-')) return 0;
 return 1;
}
