// Independent host controls. Engine ownership checks apply to every action.
static char managerLine[128], managerStatus[160];
static unsigned managerConfirm;
static qboolean managerWaiting;

static int ManagerPort(void){
 char raw[16];Value("ui_jarManagerPort",raw,sizeof(raw));
 return JAR_HostPort(raw);
}

static void ManagerRefresh(menuDef_t *m){
 const int port=ManagerPort();
 const qboolean active=Active();
 const qboolean attached=port>0;
 managerWaiting=qfalse;
 Value("ui_jarManagerStatus",managerStatus,sizeof(managerStatus));
 if(attached)Com_sprintf(managerLine,sizeof(managerLine),"Independent server   /   UDP %d",port);
 else Q_strncpyz(managerLine,"Return to a server you started on this computer.",sizeof(managerLine));
 VisibleControl(m,"port",!active&&!attached);
 VisibleControl(m,"sleep",!active&&!attached);
 VisibleControl(m,"sleepHint",!active&&!attached);
 VisibleControl(m,"rejoin",!active);
 VisibleControl(m,"listen",!active&&!attached);
 VisibleControl(m,"localHint",!active&&!attached);
 VisibleControl(m,"stop",attached);
 itemDef_t *stop=Menu_FindItemByName(m,"stop");
 if(stop)stop->text=managerConfirm && (unsigned)trap->Milliseconds()-managerConfirm<5000?
    "Confirm stop":"Stop server";
}

static void ManagerPage(void){
 if(Menus_FindByName("jarMPManager"))return;
 menuDef_t *m=Page("jarMPManager","SERVER OPTIONS","HOSTING  /  THIS COMPUTER");
 if(!m)return;
 itemDef_t *i=Add(m,"server","",32,126,576,24,NULL);
 if(i){i->text=managerLine;i->textscale=.7f;}
 Field(m,"port","UDP port: ","ui_jarHostPort",166,5,qtrue);
 Add(m,"rejoin","Rejoin server",390,164,218,32,"uiScript jarManagerAttach ;");
 Scale(Add(m,"stayHint","An independent server keeps running after you disconnect or quit.",32,212,576,20,NULL),.65f);
 Scale(Add(m,"stopHint","Stop server closes all its maps and disconnects everyone.",32,240,576,20,NULL),.65f);
 Add(m,"stop","Stop server",390,274,218,34,"uiScript jarManagerStop ;");
 Field(m,"sleep","Empty world sleep (seconds): ","ui_jarIdleSeconds",278,6,qtrue);
 Scale(Add(m,"sleepHint","0 keeps all maps running.",390,283,218,22,NULL),.61f);
 Add(m,"listen","Host here",32,326,158,34,"uiScript jarListen ;");
 Scale(Add(m,"localHint","Use local saves and end the session when you leave.",208,332,400,24,NULL),.59f);
 i=Add(m,"status","",32,389,576,24,NULL);
 if(i){i->text=managerStatus;i->textscale=.64f;}
 Add(m,"back","Back",32,440,156,32,"uiScript jarManagerBack ;");
 m->onESC=String_Alloc("uiScript jarManagerBack ;");
 Menu_PostParse(m);
}

static qboolean ManagerAction(const char *name){
 if(!Q_stricmp(name,"jarManager")){
  managerConfirm=0;
  Open("jarMPManager");
  ManagerRefresh(Menu_GetFocused());
  return qtrue;
 }
 if(!Q_stricmp(name,"jarManagerBack")){
  Open(Active()?"jarMPPause":"jarMPHost");
  return qtrue;
 }
 if(!Q_stricmp(name,"jarManagerAttach")){
  if(!Active()){
   int port=ManagerPort();
   if(!port){
    char raw[16];Value("ui_jarHostPort",raw,sizeof(raw));port=JAR_HostPort(raw);
   }
   if(!port)trap->Cvar_Set("ui_jarManagerStatus","Enter a UDP port from 1 to 65535.");
   else trap->Cmd_ExecuteText(EXEC_APPEND,va("jar_manager_attach %d\n",port));
  }
  return qtrue;
 }
 if(!Q_stricmp(name,"jarManagerStop")){
  if(ManagerPort()){
   unsigned now=trap->Milliseconds();
   if(managerConfirm&&now-managerConfirm<5000){
    trap->Cmd_ExecuteText(EXEC_APPEND,"jar_manager_stop\n");
    managerConfirm=0;
   }else managerConfirm=now?now:1;
  }
  return qtrue;
 }
 return qfalse;
}
