// Shared navigation for multiplayer settings and session information. GPL-2.0-only.
static const char *const settingsPages[]={"jarMPSettings","jarMPConsole","jarMPInterface","jarMPGraphics","jarMPTextures","jarMPDetail","jarMPDisplay","jarMPEffects","jarMPCombat"};
static char displayInfo[120],joinInfo[160],recentMap[100],profileQuery[48];
static char rejectedHost[160],rejectedPort[16];
static qboolean leavePending;
static int SettingsPage(const char*name){
 if(name)for(int i=0;i<ARRAY_LEN(settingsPages);++i)if(!Q_stricmp(name,settingsPages[i]))return i;
 return -1;
}
static int PendingSettings(void){
 int count=0;char v[MAX_STRING_CHARS];qboolean video=qfalse,sound=qfalse;
 for(int i=0;i<ARRAY_LEN(clientSettings);++i){
  Value(va("ui_jarMP_%s",clientSettings[i].name),v,sizeof(v));
  if(!strcmp(v,originals[i]))continue;
  ++count;
  if(clientSettings[i].restart||clientSettings[i].asset)video=qtrue;
  if(clientSettings[i].asset&&!strcmp(clientSettings[i].asset,"sound"))sound=qtrue;
 }
 for(int i=0;i<5;++i){
  Value(va("ui_jarMP_%s",displayNames[i]),v,sizeof(v));
  if(strcmp(v,displayOriginals[i])){++count;video=qtrue;}
 }
 if(count)Com_sprintf(pendingInfo,sizeof(pendingInfo),"%d pending%s",count,sound?"  /  sound + video restart":video?"  /  video restart":"");
 else Q_strncpyz(pendingInfo,"All changes applied",sizeof(pendingInfo));
 return count;
}
static void ShowInvalid(int i){
 char key[96];Com_sprintf(key,sizeof(key),"ui_jarMP_%s",clientSettings[i].name);
 for(int p=0;p<ARRAY_LEN(settingsPages);++p){
  menuDef_t*m=Menus_FindByName(settingsPages[p]);if(!m)continue;
  for(int j=0;j<m->itemCount;++j){
   itemDef_t*item=m->items[j];if(!item->cvar||Q_stricmp(item->cvar,key))continue;
   const char*label=item->text?item->text:clientSettings[i].name;
   if(clientSettings[i].choices||clientSettings[i].asset)
    Com_sprintf(jarStatus,sizeof(jarStatus),"%s Choose an available option. Nothing applied.",label);
   else Com_sprintf(jarStatus,sizeof(jarStatus),"%s Enter %s between %g and %g. Nothing applied.",label,
    clientSettings[i].integer?"a whole number":"a number",clientSettings[i].low,clientSettings[i].high);
   Open(settingsPages[p]);return;
  }
 }
 Com_sprintf(jarStatus,sizeof(jarStatus),"%s unavailable on this renderer. Revert to continue.",clientSettings[i].name);
}
static void NavigationRefresh(menuDef_t*m){
 if(*joinInfo&&!Q_stricmp(m->window.name,"jarMPJoin")){
  char host[160],port[16];
  Value("ui_jarJoinAddress",host,sizeof(host));Value("ui_jarJoinPort",port,sizeof(port));
  if(strcmp(host,rejectedHost)||strcmp(port,rejectedPort))joinInfo[0]=0;
 }
 const char*name=m->window.name;
 if(SettingsPage(name)>=0){
  if(PendingSettings() && (!strcmp(jarStatus,"Settings applied.") ||
     !strcmp(jarStatus,"Pending settings discarded.")))jarStatus[0]=0;
  char driver[64];Value("ui_jarRendererActive",driver,sizeof(driver));
  Com_sprintf(displayInfo,sizeof(displayInfo),"%s   /   %d x %d",strstr(driver,"rend2")?"Rend2":"Classic",uiInfo.uiDC.glconfig.vidWidth,uiInfo.uiDC.glconfig.vidHeight);
 }
 if(!Q_stricmp(name,"main")||!Q_stricmp(name,"jarMPSandbox")){
  char map[MAX_QPATH];Value("ui_jarLastMap",map,sizeof(map));
  Com_sprintf(recentMap,sizeof(recentMap),"%s",map[0]?va("Host again  /  %.14s%s",map,strlen(map)>14?"...":""):"Browse maps to host");
 }
 if(!Q_stricmp(name,"ingame_player")||!Q_stricmp(name,"playerMenu")){
  char query[sizeof(profileQuery)];Value("ui_jarModelSearch",query,sizeof(query));
  if(strcmp(profileQuery,query)){
   Q_strncpyz(profileQuery,query,sizeof(profileQuery));
   itemDef_t*list=Menu_FindItemByName(m,"headlist");
   if(list&&list->type==ITEM_TYPE_LISTBOX&&list->typeData.listbox){
    list->typeData.listbox->startPos=list->typeData.listbox->cursorPos=0;list->cursorPos=-1;
   }
  }
 }else profileQuery[0]=0;
}
// Search by the display name, a model/skin key, or several words in any order.
qboolean UI_JAR_ProfileMatch(const char *model){
 if(!profileQuery[0] || Q_stristr(model,profileQuery))return qtrue;
 const char *word=profileQuery;
 const char *alias=!Q_stricmpn(model,"jar_player_jar_mouse/",21)?"Mouse Droid":NULL;
 while(*word){
  word+=strspn(word," \t");
  if(!*word)break;
  char term[sizeof(profileQuery)];
  const size_t length=strcspn(word," \t");
  memcpy(term,word,length);term[length]=0;
  if(!Q_stristr(model,term) && (!alias || !Q_stristr(alias,term))){
   // The labels for AT-ST and R2-D2 use punctuation absent from their keys.
   char *out=term;
   for(char *p=term;*p;++p)if(*p!='-'&&*p!='_')*out++=*p;
   *out=0;
   if(!*term||!Q_stristr(model,term))return qfalse;
  }
  word+=length;
 }
 return qtrue;
}
static void ProfileLayout(menuDef_t*m,qboolean ingame){
 if(!m||Menu_FindItemByName(m,"jarModelSearch"))return;
 itemDef_t*heads=Menu_FindItemByName(m,"headlist");if(!heads)return;
 if(heads->type==ITEM_TYPE_LISTBOX && heads->typeData.listbox){
  listBoxDef_t *list=heads->typeData.listbox;
  list->elementWidth=96;list->elementHeight=96;
  heads->iMenuFont=5;
  heads->window.border=WINDOW_BORDER_NONE;
  Color(jarBackground,heads->window.backColor);
  heads->mouseEnter=heads->mouseExit=NULL;
 }
 itemDef_t*search=Field(m,"jarModelSearch","Find model or skin   ","ui_jarModelSearch",0,40,qfalse);
 Rect(search,ingame?298:305,ingame?27:155,ingame?282:300,26);
 if(search&&search->typeData.edit){search->typeData.edit->maxPaintChars=19;search->textscale=.63f;}
 m->descY=ingame?430:438;m->descScale=.55f;
 if(!ingame){
  itemDef_t *nameField=Menu_FindItemByName(m,"namefield");
  if(nameField&&nameField->type==ITEM_TYPE_EDITFIELD){
   Rect(nameField,15,155,278,26);
   nameField->textalignx=10;nameField->textaligny=6;
  }
  for(int i=0;i<m->itemCount;++i){
   itemDef_t *part=m->items[i];const char *name=part->window.name;
   if(!name)continue;
   if(!Q_stricmp(name,"starwars"))part->window.flags&=~WINDOW_VISIBLE;
   if(!Q_stricmp(name,"background") && part->window.style==WINDOW_STYLE_FILLED)
    Color(jarPanel,part->window.backColor);
   if(!Q_stricmp(name,"modeltitle"))part->window.rectClient.y=188;
  }
  Scale(Add(m,"jarProfileTitle","PLAYER PROFILE",32,30,576,36,NULL),1.5f);
  Scale(Add(m,"jarProfileHint","Choose a model and skin, then select Apply.",34,74,572,22,NULL),.8f);
  Line(m,"jarProfileLine",108);
 }
 if(ingame){
  for(int i=0;i<m->itemCount;++i){
   itemDef_t*item=m->items[i];const char*n=item->window.name;if(!n)continue;
   if(!Q_stricmp(n,"background")&&item->window.style==WINDOW_STYLE_FILLED)
    Color(jarPanel,item->window.backColor);
   if(!Q_stricmpn(n,"apply",5)&&item->window.rectClient.y>=400){
    item->window.rectClient.y=417;item->window.rectClient.h=22;item->textaligny=2;item->textscale=.69f;
   }
  }
 }
 Menu_PostParse(m);
}
static void DirectPage(void){
 if(Menus_FindByName("jarMPJoin"))return;
 menuDef_t*m=Page("jarMPJoin","DIRECT CONNECT",JAR_BUILD_LABEL);
 if(!m)return;
 Field(m,"address","Host or IP   ","ui_jarJoinAddress",158,128,qfalse);
 Field(m,"port","UDP port   ","ui_jarJoinPort",206,5,qtrue);
 Scale(Add(m,"scan","Paste host:port above or enter a host and UDP port separately.",32,275,576,26,NULL),.68f);
 Scale(Add(m,"access","A port included in the address takes priority. Use the same game version and map.",32,305,576,26,NULL),.68f);
 itemDef_t*err=Add(m,"error","",32,363,576,24,NULL);if(err){err->text=joinInfo;err->textscale=.7f;}
 Add(m,"back","Back",32,440,156,32,"close all ; open main ;");
 Add(m,"join","Connect",452,440,156,32,"uiScript jarConnect ;");
 m->onESC=String_Alloc("close all ; open main ;");Menu_PostParse(m);
}
static void DirectConnect(void){
 char address[160],port[16];Value("ui_jarJoinAddress",address,sizeof(address));Value("ui_jarJoinPort",port,sizeof(port));
 Q_strncpyz(rejectedHost,address,sizeof(rejectedHost));
 Q_strncpyz(rejectedPort,port,sizeof(rejectedPort));
 // Accept a single copied IPv4 or host name and port. Keep the command
 // restricted to the same host alphabet and a validated decimal port.
 if(strlen(address)>128)goto invalid;
 char*end=address+strlen(address);
 while(end>address&&isspace((unsigned char)end[-1]))*--end=0;
 char*start=address;while(isspace((unsigned char)*start))++start;
 if(start!=address)memmove(address,start,strlen(start)+1);
 char*colon=strchr(address,':');
 if(colon)*colon++=0;
 int udp=JAR_HostPort(colon?colon:port);
 if(!udp){Q_strncpyz(joinInfo,"Use a UDP port between 1 and 65535.",sizeof(joinInfo));return;}
 if(!isalnum((unsigned char)*address)||address[strlen(address)-1]=='.'||strstr(address,".."))goto invalid;
 for(const unsigned char*s=(unsigned char*)address;*s;++s)if(!isalnum(*s)&&*s!='.'&&*s!='-')goto invalid;
 trap->Cvar_Set("ui_jarJoinAddress",address);
 trap->Cvar_SetValue("ui_jarJoinPort",udp);
 Menus_CloseAll();trap->Key_SetCatcher(trap->Key_GetCatcher()&~KEYCATCH_UI);
 trap->Cmd_ExecuteText(EXEC_APPEND,va("connect %s:%d\n",address,udp));return;
invalid:
 Q_strncpyz(joinInfo,"Enter a hostname or IPv4 address, optionally followed by :port.",sizeof(joinInfo));
}
