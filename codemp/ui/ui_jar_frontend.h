// JA:R MP front-end hooks. GPL-2.0-only.
#pragma once
void UI_JAR_LoadMenus(void);
qboolean UI_JAR_BindKey(int key,qboolean down);
qboolean UI_JAR_Script(const char*name,char**args);
int UI_JAR_Font(void);
void UI_JAR_Refresh(void);
qboolean UI_JAR_ProfileMatch(const char*model);
void UI_JAR_DrawCursor(void);
extern qhandle_t jarPlates, jarSymbols, jarChart;
