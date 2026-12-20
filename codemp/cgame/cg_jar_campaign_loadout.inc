// SPDX-License-Identifier: GPL-2.0-only
#include "game/jar_campaign_loadout.h"

static void CG_JAR_Loadout(void)
{
	jarMissionOffer_t offer;
	char data[JAR_LO_PACKET];
	if (trap->Cmd_Argc() == 1) {
		trap->Cvar_Set("ui_jarLoadoutData","");
		return;
	}
	if (trap->Cmd_Argc() != 3)
		return;
	Q_strncpyz(data,CG_Argv(1),sizeof(data));
	if (!JAR_LO_Decode(data,&offer))
		return;
	// Change pages directly, even when a mission briefing owns menu focus.
	const qboolean open = !Q_stricmp(CG_Argv(2),"1");
	trap->Cvar_Set("ui_jarLoadoutData",data);
	if (open)
		trap->OpenUIMenu(UIMENU_JAR_LOADOUT);
}
