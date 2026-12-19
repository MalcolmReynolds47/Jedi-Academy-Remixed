// Managed multiplayer worlds. The client never accepts a supplied address.
// Only the selected numeric id is passed to the engine's travel command.
#define WORLD_SLOTS 8
#define WORLD_PAGE 8
typedef struct {
 char map[MAX_QPATH], phase[16], label[96];
 int port, players, capacity;
} jarMenuWorld_t;
static jarMenuWorld_t worldList[WORLD_SLOTS];
static char worldNames[WORLD_PAGE][48],worldLocation[96],worldDetail[96],worldInfo[128],worldInvite[96];
static int worldSelection,worldPage;
static unsigned lastWorldQuery;
static qboolean worldQuerySent;

static int CurrentWorld(void){
 char info[MAX_INFO_STRING]={0};
 if(!Active()||!trap->GetConfigString||!trap->GetConfigString(CS_SERVERINFO,info,sizeof(info)))return 0;
 const char *id=Info_ValueForKey(info,"jar_worldId");
 return id && id[0]>='1'&&id[0]<='8'&&!id[1] ? id[0]-'0':0;
}
static int WorldOffer(void){
 char value[96];
 Value("ui_jarWorldOffer",value,sizeof(value));
 if(value[0]<'1'||value[0]>'8'||value[1]!=' '||!UI_JAR_HostMapNameValid(value+2))return 0;
 Com_sprintf(worldInvite,sizeof(worldInvite),"World %c ready   /   %.34s",value[0],value+2);
 return value[0]-'0';
}
static int WorldNumber(const char *name){
 char value[16];Value(name,value,sizeof(value));return atoi(value);
}
static void WorldQuery(void){
 unsigned now=trap->Milliseconds();
 if(!worldQuerySent||now-lastWorldQuery>=2400){
  trap->Cmd_ExecuteText(EXEC_INSERT,"cmd jar_world_list\n");
  worldQuerySent=qtrue;lastWorldQuery=now;
 }
}
static void WorldPause(menuDef_t*m){
 const int here=CurrentWorld();
 const int offer=here?WorldOffer():0;
 const int pending=here?WorldNumber("ui_jarTravelPending"):0;
 VisibleControl(m,"worlds",here>0);
 VisibleControl(m,"hint",!here);
 VisibleControl(m,"invitation",offer||pending);
 VisibleControl(m,"joinOffer",offer&&!pending);
 VisibleControl(m,"stay",offer||pending);
 VisibleControl(m,"chatHere",here&&!offer&&!pending);
 if(pending)Q_strncpyz(worldInvite,"Waiting for the destination...",sizeof(worldInvite));
 if(!here){worldQuerySent=qfalse;return;}
 WorldQuery();
 if(WorldNumber("ui_jarWorldAdmin")){
  const qboolean saving=WorldNumber("ui_jarWorldSaving")==1;
  VisibleControl(m,"saveNow",saving);
  VisibleControl(m,"saveCopy",saving);
  if(!saving&&!offer&&!pending){
   Q_strncpyz(hostWorld,"Saving is off for this world.",sizeof(hostWorld));
   VisibleControl(m,"worldStatus",qtrue);
  }
 }
}

static void WorldWidgets(menuDef_t*m){
 Add(m,"worlds","Server Worlds",32,333,205,34,"uiScript jarWorlds ;");
 Add(m,"chatHere","Local chat",252,333,176,34,"uiScript jarLocalChat ;");
 itemDef_t *invite=Add(m,"invitation","",32,381,576,24,NULL);
 if(invite){invite->text=worldInvite;invite->textscale=.68f;}
 Add(m,"joinOffer","Join map",252,333,170,34,"uiScript jarWorldJoin offer ;");
 Add(m,"stay","Stay here",438,333,170,34,"uiScript jarWorldStay ;");
 const char*widgets[]={"worlds","chatHere","invitation","joinOffer","stay"};
 for(int i=0;i<ARRAY_LEN(widgets);++i)VisibleControl(m,widgets[i],qfalse);
}

static void WorldPageBuild(void){
 menuDef_t *m=Page("jarMPWorlds","SERVER WORLDS","SANDBOX  /  TRAVEL AND PLAYERS");
 if(!m||Menu_FindItemByName(m,"w1"))return;
 itemDef_t *line=Menu_FindItemByName(m,"jarSubtitle");
 if(line){line->text=worldLocation;line->textscale=.7f;}
 Scale(Add(m,"maps","WORLD   /   MAP   /   PLAYERS",32,117,326,20,NULL),.62f);
 line=Add(m,"selected","",382,117,226,22,NULL);
 if(line){line->text=worldDetail;line->textscale=.6f;}
 for(int n=0;n<WORLD_SLOTS;++n){
  char id[12],act[48];
  Com_sprintf(id,sizeof(id),"w%d",n+1);
  Com_sprintf(act,sizeof(act),"uiScript jarWorldSelect %d ;",n+1);
  itemDef_t *i=Add(m,id,"",32,142+30*n,332,27,act);
  if(i){i->text=worldList[n].label;i->textscale=.58f;i->textaligny=5;}
 }
 for(int n=0;n<WORLD_PAGE;++n){
  itemDef_t *i=Add(m,va("name%d",n),"",382,143+23*n,226,21,NULL);
  if(i){i->text=worldNames[n];i->textscale=.62f;}
 }
 Scale(Add(m,"prev","Previous",382,333,109,25,"uiScript jarWorldPrev ;"),.58f);
 Scale(Add(m,"next","More",499,333,109,25,"uiScript jarWorldNext ;"),.58f);
 Scale(Add(m,"local","Local chat",382,367,226,28,"uiScript jarLocalChat ;"),.64f);
 line=Add(m,"details","",32,401,576,24,NULL);
 if(line){line->text=worldInfo;line->textscale=.62f;}
 Add(m,"back","Back",32,440,148,32,"uiScript jarWorldBack ;");
 Add(m,"create","Create world",194,440,198,32,"uiScript jarWorldCreate ;");
 Add(m,"join","Join map",406,440,202,32,"uiScript jarWorldJoin selected ;");
 Add(m,"cancel","Stay here",406,440,202,32,"uiScript jarWorldStay ;");
 m->onESC=String_Alloc("uiScript jarWorldBack ;");
 Menu_PostParse(m);
}
static void WorldPlayers(int id,const jarMenuWorld_t*w,menuDef_t*m){
 memset(worldNames,0,sizeof(worldNames));
 if(worldPage*WORLD_PAGE>=w->players)worldPage=0;
 for(int row=0;row<WORLD_PAGE;row+=4){
  char text[192];
  if(worldPage*WORLD_PAGE+row>=w->players)break;
  Value(va("ui_jarWorldNames%d_%d",id,worldPage*2+row/4),text,sizeof(text));
  char *next=text;
  for(int j=0;j<4&&next&&*next;++j){
   char *bar=strchr(next,'|');if(bar)*bar=0;
   Com_sprintf(worldNames[row+j],sizeof(worldNames[0]),"%.26s",next);
   next=bar?bar+1:NULL;
  }
 }
 if(!w->players)Q_strncpyz(worldNames[0],"No players here",sizeof(worldNames[0]));
 VisibleControl(m,"prev",worldPage>0);
 VisibleControl(m,"next",(worldPage+1)*WORLD_PAGE<w->players);
}
static void WorldRefresh(menuDef_t*m){
 int here=CurrentWorld();
 if(!here){Open("jarMPPause");return;}
 WorldQuery();
 if(worldSelection<=0||worldSelection>WORLD_SLOTS)worldSelection=here;
 char map[MAX_QPATH];SessionMap(map,sizeof(map));
 Com_sprintf(worldLocation,sizeof(worldLocation),"You are in world %d   /   %.46s",here,map);
 for(int id=1;id<=WORLD_SLOTS;id++){
  jarMenuWorld_t *w=&worldList[id-1];char row[160];
  Value(va("ui_jarWorldRow%d",id),row,sizeof(row));
  memset(w,0,sizeof(*w));
  if(sscanf(row,"%63s %d %15s %d %d",w->map,&w->port,w->phase,&w->players,&w->capacity)!=5||
     !UI_JAR_HostMapNameValid(w->map)||w->players<0||w->players>MAX_CLIENTS||
     w->capacity<w->players||w->capacity>MAX_CLIENTS||w->port<=0||w->port>65535){
   memset(w,0,sizeof(*w));
   VisibleControl(m,va("w%d",id),qfalse);continue;
  }
  Com_sprintf(w->label,sizeof(w->label),"%s%d   %.19s   %d/%d   %s",
    worldSelection==id?"> ":"  ",id,w->map,w->players,w->capacity,here==id?"Here":w->phase);
  VisibleControl(m,va("w%d",id),qtrue);
 }
 const jarMenuWorld_t *w=&worldList[worldSelection-1];
 const qboolean pending=WorldNumber("ui_jarTravelPending")>0;
 const qboolean full=w->capacity>0&&w->players>=w->capacity;
 const qboolean current=worldSelection==here;
 WorldPlayers(worldSelection,w,m);
 if(*w->map)Com_sprintf(worldDetail,sizeof(worldDetail),"WORLD %d    /    UDP %d    /    %d PLAYING",worldSelection,w->port,w->players);
 else Q_strncpyz(worldDetail,"Fetching players...",sizeof(worldDetail));
 VisibleControl(m,"create",!pending&&WorldNumber("ui_jarWorldAdmin")==1);
 VisibleControl(m,"join",!pending&&!current&&!full&&*w->map&&strcmp(w->phase,"stopping"));
 VisibleControl(m,"cancel",pending);
 Value("ui_jarWorldError",worldInfo,sizeof(worldInfo));
 if(pending)Value("ui_jarTravelStatus",worldInfo,sizeof(worldInfo));
 else if(!*worldInfo){
  if(!*w->map)Q_strncpyz(worldInfo,"Waiting for the server...",sizeof(worldInfo));
  else Com_sprintf(worldInfo,sizeof(worldInfo),"%.42s    /    %s",w->map,current?"Current world":
        full?"Full":!strcmp(w->phase,"sleeping")?"Wakes on join":!strcmp(w->phase,"failed")?
        "Join to retry":"Only you will move.");
 }
}
static void WorldCreationPage(void){
 menuDef_t *m=Page("jarMPCreateWorld","CREATE WORLD","SERVER WORLDS  /  INDEPENDENT MAP");
 if(!m||Menu_FindItemByName(m,"map"))return;
 Field(m,"map","Map: ","ui_jarWorldMap",152,MAX_QPATH-10,qfalse);
 Scale(Add(m,"browse","Browse maps",390,152,218,30,"uiScript jarHostMaps open ;"),.68f);
 Scale(Add(m,"help","The map opens in the background. Everyone can choose when to join.",32,216,576,24,NULL),.68f);
 Scale(Add(m,"copies","You can open another copy of the same map with its own players and props.",32,250,576,24,NULL),.64f);
 itemDef_t *line=Add(m,"status","",32,356,576,24,NULL);
 if(line){line->text=jarStatus;line->textscale=.65f;}
 Add(m,"back","Back",32,440,156,32,"uiScript jarWorlds ;");
 Add(m,"create","Create world",404,440,204,32,"uiScript jarWorldStart ;");
 m->onESC=String_Alloc("uiScript jarWorlds ;");Menu_PostParse(m);
}
static void ShowWorlds(void){
 worldSelection=CurrentWorld();worldPage=0;worldQuerySent=qfalse;
 trap->Cvar_Set("ui_jarWorldError","");
 WorldPageBuild();Open("jarMPWorlds");
 if(Menu_GetFocused())WorldRefresh(Menu_GetFocused());
}
static qboolean WorldsAction(const char*name,char**args){
 if(Q_stricmpn(name,"jarWorld",8)&&Q_stricmp(name,"jarLocalChat"))return qfalse;
 const int here=CurrentWorld();
 if(!here)return qtrue;
 if(!Q_stricmp(name,"jarWorlds"))ShowWorlds();
 else if(!Q_stricmp(name,"jarWorldBack"))Open("jarMPPause");
 else if(!Q_stricmp(name,"jarWorldSelect")){
  const char*value;
  if(String_Parse(args,&value)&&value[0]>='1'&&value[0]<='8'&&!value[1]){
   worldSelection=value[0]-'0';worldPage=0;trap->Cvar_Set("ui_jarWorldError","");
  }
 }else if(!Q_stricmp(name,"jarWorldPrev")){if(worldPage>0)--worldPage;}
 else if(!Q_stricmp(name,"jarWorldNext")){if(worldPage<3)++worldPage;}
 else if(!Q_stricmp(name,"jarWorldJoin")){
  const char*value;
  if(String_Parse(args,&value)){
   int slot=!strcmp(value,"offer")?WorldOffer():!strcmp(value,"selected")?worldSelection:0;
   if(slot>0&&slot<=WORLD_SLOTS&&slot!=here)
    trap->Cmd_ExecuteText(EXEC_INSERT,va("jar_world_join %d\n",slot));
  }
 }else if(!Q_stricmp(name,"jarWorldStay")){
  trap->Cmd_ExecuteText(EXEC_INSERT,"jar_world_stay\n");
  UI_JAR_Script("jarResume",args);
 }else if(!Q_stricmp(name,"jarLocalChat")){
  UI_JAR_Script("jarResume",args);
  trap->Cmd_ExecuteText(EXEC_APPEND,"messagemode2\n");
 }else if(!Q_stricmp(name,"jarWorldCreate")&&WorldNumber("ui_jarWorldAdmin")==1){
  jarStatus[0]=0;WorldCreationPage();Open("jarMPCreateWorld");
 }else if(!Q_stricmp(name,"jarWorldStart")&&WorldNumber("ui_jarWorldAdmin")==1){
  char map[MAX_QPATH];Value("ui_jarWorldMap",map,sizeof(map));
  if(!UI_JAR_HostMapNameValid(map)||UI_JAR_InspectHostMap(trap,map,NULL,0,NULL)!=JAR_HOST_MAP_PLAYABLE){
   Q_strncpyz(jarStatus,"Choose an installed map with an FFA start.",sizeof(jarStatus));
  }else{
   trap->Cmd_ExecuteText(EXEC_INSERT,va("cmd jar_world_create %s\n",map));
   ShowWorlds();
  }
 }
 return qtrue;
}
