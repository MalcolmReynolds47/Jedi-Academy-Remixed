// SPDX-License-Identifier: GPL-2.0-only
#ifndef JAR_CLIP_FRAMES_H
#define JAR_CLIP_FRAMES_H

// The gameplay module and the three Ghoul2 consumers share frame numbering.
// A clip never changes the lifetime or offsets of the primary GLA.
int JAR_G2FrameLimit(const mdxaHeader_t *rig);
int JAR_G2PrepareFrames(const mdxaHeader_t *rig, int first, int end);
#endif
