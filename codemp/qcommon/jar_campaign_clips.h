// SPDX-License-Identifier: GPL-2.0-only
#ifndef JAR_CAMPAIGN_CLIPS_H
#define JAR_CAMPAIGN_CLIPS_H

// The normal humanoid file and each mission have fewer than 32768
// frames. Keep the upper half of the local animation table's 16-bit
// frame range for the mission. Snapshots still carry animation IDs.
#define JAR_CIN_FRAME 32768
#define JAR_CIN_BANK "jar_cinematicSkeleton"
#define JAR_CIN_RIG "models/players/_humanoid/_humanoid"
#define JAR_CIN_FOLDER "models/players/_humanoid_%s/"
#endif
