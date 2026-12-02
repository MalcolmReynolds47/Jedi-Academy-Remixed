// Multiplayer map preview paths shared by the decoder and texture uploader.
#pragma once

#include "qcommon/q_string.h"

inline bool R_IsMapPreview(const char *name)
{
    return name && (!Q_stricmpn(name, "levelshots/", sizeof("levelshots/") - 1) ||
                    !Q_stricmpn(name, "jar/mapshots/", sizeof("jar/mapshots/") - 1));
}
