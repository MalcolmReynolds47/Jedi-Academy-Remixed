// No addresses, names, filesystem paths or console lines in the copy action.
int UI_JAR_CopySummary(const char*summary);
int UI_JAR_OpenLogFolder(const char*home,const char*game);
static char reportReturn[64],reportRows[12][160],reportMessage[128],hostPrompt[160],pauseTitle[180];
// The local mapname cvar belongs to the server. A joined client can retain
// "nomap" or the map from its previous session.
static void SessionMap(char *map,int size){
 char info[MAX_INFO_STRING]={0};
 if(!Active()){Q_strncpyz(map,"main menu",size);return;}
 if(trap->GetConfigString)trap->GetConfigString(CS_SERVERINFO,info,sizeof(info));
 const char *name=Info_ValueForKey(info,"mapname");
 if(name&&strlen(name)<size&&UI_JAR_HostMapNameValid(name)){Q_strncpyz(map,name,size);return;}
 if(LocalSandbox()){
  Value("mapname",map,size);
  if(UI_JAR_HostMapNameValid(map)&&Q_stricmp(map,"nomap"))return;
 }
 Q_strncpyz(map,"unknown map",size);
}
static void ReportRefresh(void){
 char driver[64],map[MAX_QPATH],gap[20],port[16];
 Value("ui_jarRendererActive",driver,sizeof(driver));SessionMap(map,sizeof(map));
 Value("ui_jarSnapshotGap",gap,sizeof(gap));Value("net_port",port,sizeof(port));
 Com_sprintf(reportRows[0],sizeof(reportRows[0]),"%s   /   %s   /   %d x %d",JAR_BUILD_LABEL,strstr(driver,"rend2")?"Rend2":"Classic",
             uiInfo.uiDC.glconfig.vidWidth,uiInfo.uiDC.glconfig.vidHeight);
 Com_sprintf(reportRows[1],sizeof(reportRows[1]),"Map   /   %s",map);
 Com_sprintf(reportRows[2],sizeof(reportRows[2]),"Last received snapshot interval   /   %d ms",Active()?atoi(gap):0);
 for(int i=3;i<ARRAY_LEN(reportRows);++i)reportRows[i][0]=0;
 if(LocalSandbox()){
  Value("ui_jarSessionStats",reportRows[3],sizeof(reportRows[3]));
  Value("ui_jarFrameCost",reportRows[4],sizeof(reportRows[4]));
  Com_sprintf(reportRows[5],sizeof(reportRows[5]),"Host UDP %d   /   Last outgoing snapshot intervals by player slot",atoi(port));
  for(int i=0;i<6;++i)Value(va("ui_jarGaps%d",i),reportRows[6+i],sizeof(reportRows[6+i]));
 }else Q_strncpyz(reportRows[3],"The listen host can also see server load and outgoing intervals.",sizeof(reportRows[3]));
}
static void ReportPage(void){
 if(Menus_FindByName("jarMPDiagnostics"))return;
 menuDef_t*m=Page("jarMPDiagnostics","DIAGNOSTICS","Snapshot intervals measure update spacing. They do not measure ping.");
 if(!m)return;
 for(int i=0;i<ARRAY_LEN(reportRows);++i){
  itemDef_t*row=Add(m,va("line%d",i),"",32,115+21*i,576,20,NULL);
  if(row){row->text=reportRows[i];row->textscale=.64f;}
 }
 itemDef_t*message=Add(m,"message","",32,391,576,26,NULL);
 if(message){message->text=reportMessage;message->textscale=.65f;}
 Add(m,"back","Back",32,440,156,32,"uiScript jarReportBack ;");
 Add(m,"copy","Copy build info",224,440,172,32,"uiScript jarCopyInfo ;");
 Add(m,"logs","Open log folder",432,440,176,32,"uiScript jarOpenLogs ;");
 m->onESC=String_Alloc("uiScript jarReportBack ;");Menu_PostParse(m);
}
static qboolean ReportAction(const char*name){
 if(!Q_stricmp(name,"jarReport")){
  menuDef_t*parent=Menu_GetFocused();
  Q_strncpyz(reportReturn,parent?parent->window.name:"main",sizeof(reportReturn));
  Q_strncpyz(reportMessage,"Copy includes only build, protocol, renderer, resolution and map.",sizeof(reportMessage));
  trap->Cvar_Set("ui_jarMeasuring","1");ReportRefresh();Open("jarMPDiagnostics");return qtrue;
 }
 menuDef_t*page=Menu_GetFocused();if(!page||Q_stricmp(page->window.name,"jarMPDiagnostics"))return qfalse;
 if(!Q_stricmp(name,"jarReportBack")){trap->Cvar_Set("ui_jarMeasuring","0");Open(reportReturn);return qtrue;}
 if(!Q_stricmp(name,"jarCopyInfo")){
  Q_strncpyz(reportMessage,UI_JAR_CopySummary(va("%s   /   %s",reportRows[0],reportRows[1]))?"Build information copied.":"Clipboard unavailable.",sizeof(reportMessage));return qtrue;
 }
 if(!Q_stricmp(name,"jarOpenLogs")){
  char home[MAX_OSPATH],game[MAX_QPATH];Value("fs_homepath",home,sizeof(home));Value("fs_game",game,sizeof(game));
  Q_strncpyz(reportMessage,UI_JAR_OpenLogFolder(home,game)?"Opened the multiplayer profile. Console logging writes qconsole.log.":"Cannot open the local multiplayer profile.",sizeof(reportMessage));return qtrue;
 }
 return qfalse;
}
