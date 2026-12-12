// Multiplayer session panels. Keep native actions, feeders and role tests.
// GPL-2.0-only
typedef struct {
 const char *item,*label,*child;
 int column;
} sessionTab_t;

static const sessionTab_t sessionTabs[]={
 {"about","Session","ingame_about",0},
 {"join","Join","ingame_join",1},{"class","Class","ingame_siegeclass",1},
 {"player","Player","ingame_player",2},{"objectives","Objectives","ingame_objectives",2},
 {"addBot","Add bot","ingame_addbot",3},{"chat","Voice","ingame_voicechat",3},
 {"controls","Controls","ingame_controls",4},{"setup","Settings","ingame_setup",5},
 {"vote","Vote","ingame_vote",6},{"callvote","Call vote","ingame_callvote",7},
 {"leave","Exit","ingame_leave",8}
};

static char voteSubject[96],voteTally[80];

static qboolean lanShown;
static int lanIndex,lanCount;
static char lanAddress[32],lanMessage[112];

static void HideLan(void){
 lanShown=qfalse;
 lanIndex=lanCount=0;
 lanAddress[0]=lanMessage[0]='\0';
}

static void LanControls(menuDef_t *panel){
 const qboolean host=LocalSandbox();
 itemDef_t *toggle=Menu_FindItemByName(panel,"lanToggle");
 if(!host)HideLan();
 if(toggle)toggle->text=lanShown?"Hide LAN address":"Show LAN address";
 VisibleControl(panel,"lanToggle",host);
 VisibleControl(panel,"lanNext",lanShown&&lanCount>1);
 VisibleControl(panel,"lanCopy",lanShown&&lanAddress[0]);
 VisibleControl(panel,"lanMessage",lanShown);
 VisibleControl(panel,"limitsHint",!lanShown);
}

static qboolean LanAction(const char *name){
 const qboolean toggle=!Q_stricmp(name,"jarLanToggle"),next=!Q_stricmp(name,"jarLanNext");
 if(!toggle&&!next&&Q_stricmp(name,"jarLanCopy"))return qfalse;
 menuDef_t *panel=Menu_GetFocused();
 if(!panel||!panel->window.name||Q_stricmp(panel->window.name,"ingame_about")||!LocalSandbox()){
  HideLan();
  return qtrue;
 }
 if(toggle&&lanShown){
  HideLan();
  LanControls(panel);
  return qtrue;
 }
 if(!toggle&&(!lanShown||!lanAddress[0]||(next&&lanCount<2)))return qtrue;
 if(next)lanIndex=(lanIndex+1)%lanCount;
 lanShown=qtrue;
 char previous[sizeof(lanAddress)],count[12];
 Q_strncpyz(previous,lanAddress,sizeof(previous));
 trap->Cmd_ExecuteText(EXEC_NOW,va("jar_lan_address %d",lanIndex));
 Value("ui_jarLanAddress",lanAddress,sizeof(lanAddress));
 Value("ui_jarLanCount",count,sizeof(count));
 trap->Cmd_ExecuteText(EXEC_NOW,"jar_lan_address");
 lanCount=atoi(count);
 if(!lanAddress[0]||lanIndex>=lanCount){
  lanAddress[0]='\0';
  Q_strncpyz(lanMessage,"No private LAN address available for this server.",sizeof(lanMessage));
 }else{
  const char *hint="Local network only.";
  if(!toggle&&!next){
   if(strcmp(previous,lanAddress))hint="Address changed. Check before copying.";
   else hint=UI_JAR_CopySummary(lanAddress)?"Copied for Direct Connect.":"Clipboard unavailable.";
  }
  Com_sprintf(lanMessage,sizeof(lanMessage),"%s   /   %s",lanAddress,hint);
 }
 LanControls(panel);
 return qtrue;
}

static void SessionButton(itemDef_t *item,float x,float y,float width,float height){
 Rect(item,x,y,width,height);
 Button(item);
 item->mouseEnter=item->mouseExit=NULL;
 item->textscale=.81f;
 item->textaligny=(height-18)*.5f;
}

static void SessionTabs(menuDef_t *menu){
 if(!menu||Menu_FindItemByName(menu,"jarSessionBack"))return;
 menu->fullScreen=qtrue;
 menu->window.flags&=~WINDOW_OOB_CLICK;
 menu->onESC=String_Alloc("uiScript jarSessionBack ;");
 for(int n=0;n<ARRAY_LEN(sessionTabs);++n){
  const sessionTab_t *tab=&sessionTabs[n];
  itemDef_t *item=Menu_FindItemByName(menu,tab->item);
  if(!item)continue;
  SessionButton(item,70+tab->column*62,2,59,22);
  item->text=String_Alloc(tab->label);
  item->textscale=.68f;
  item->textalignment=ITEM_ALIGN_CENTER;
  item->textalignx=29;
 }
 itemDef_t *resume=Add(menu,"jarSessionTop","Resume",12,2,52,22,"uiScript jarResume ;");
 if(resume){resume->textscale=.68f;resume->textaligny=2;resume->textalignx=6;}
 itemDef_t *hostOnly=Add(menu,"jarBotNotice","Bots (host)",258,3,58,20,NULL);
 if(hostOnly){hostOnly->textscale=.64f;Color(jarMuted,hostOnly->window.foreColor);}
 Add(menu,"jarSessionBack","Back",32,440,178,32,menu->onESC);
 Menu_PostParse(menu);
}

static void SessionDetails(itemDef_t *item){
 // Keep the native mode-specific rules on the same row when mutually exclusive.
 if(!item->cvar)return;
 if(!Q_stricmp(item->cvar,"version")){
  item->cvar=NULL;
  item->text=String_Alloc(JAR_BUILD_LABEL);
  item->textalignment=ITEM_ALIGN_LEFT;
  item->textalignx=0;
  item->textaligny=2;
  Rect(item,310,21,246,24);
  return;
 }
 const char *const fields[]={"ui_about_hostname","cl_currentServerAddress","ui_about_mapname",
  "ui_about_gametype","ui_about_maxclients","ui_about_timelimit","ui_about_fraglimit",
  "ui_about_capturelimit","ui_about_duellimit","ui_about_botminplayers"};
 for(int n=0;n<ARRAY_LEN(fields);++n){
  if(Q_stricmp(item->cvar,fields[n]))continue;
  static const int rows[]={0,1,2,3,0,1,2,2,3,4};
  const int row=rows[n];
  Rect(item,n<4?15:336,107+row*34,n<4?315:219,26);
  item->textalignment=ITEM_ALIGN_RIGHT;
  item->textalignx=n<4?94:120;
  item->textaligny=2;
  item->textscale=.79f;
  if(item->type==ITEM_TYPE_EDITFIELD&&item->typeData.edit&&n<4)item->typeData.edit->maxPaintChars=24;
  break;
 }
}

static void SessionProposal(itemDef_t *item,const char *name,rectDef_t r){
 if(!Q_stricmp(name,"playerconfigtitle")){item->text=NULL;return;}
 // The native category handlers toggle these groups by name. Only change
 // the rectangles. In particular, leave the two scrolling lists intact.
 if(!Q_stricmp(name,"maplist")||(!Q_stricmp(name,"kick")&&item->type==ITEM_TYPE_LISTBOX)){
  Rect(item,193,110,356,143);
  // List boxes paint selection after the text. An opaque color hides the row.
  item->window.outlineColor[3]=.23f;
  Color(jarBackground,item->window.backColor);
  item->iMenuFont=5;
  item->textscale=.79f;
  Color(jarText,item->window.foreColor);
 }else if(!Q_stricmp(name,"misc")){
  SessionButton(item,193,80+(r.y-35)*1.5f,356,38);
 }else if(!Q_stricmp(name,"kick")||!Q_stricmp(name,"map")||!Q_stricmp(name,"type")){
  if(r.y>=180){
   SessionButton(item,193,262,356,36);
   item->text=String_Alloc("Start vote");
  }else{
   Rect(item,193,79,356,28);
   item->textaligny=1;
   if(item->textalignment==ITEM_ALIGN_RIGHT)item->textalignx=104;
  }
 }else if(item->type==ITEM_TYPE_BUTTON){
  SessionButton(item,24,80+(r.y-35)*1.5f,145,38);
 }
}

static void SessionPanel(const char *name,const char *title,const char *hint){
 menuDef_t *m=Menus_FindByName(name);
 if(!m||Menu_FindItemByName(m,"jarPanelTitle"))return;
 m->window.rect=(rectDef_t){32,48,576,320};
 m->window.border=WINDOW_BORDER_NONE;
 Color(jarPanel,m->window.backColor);
 m->descX=32;m->descY=394;m->descScale=.7f;m->descAlignment=ITEM_ALIGN_LEFT;
 for(int i=0;i<m->itemCount;++i){
  itemDef_t *item=m->items[i];
  const char *id=item->window.name;
  if(!id)continue;
  rectDef_t r=item->window.rectClient;
  // Hide the old decorative strips, including those toggled by native scripts.
  if(!item->text&&!item->cvar&&!item->window.ownerDraw&&!item->action&&item->type!=ITEM_TYPE_LISTBOX){
   Rect(item,0,0,0,0);
   continue;
  }
  if(!Q_stricmp(name,"ingame_about"))SessionDetails(item);
  else if(!Q_stricmp(name,"ingame_callvote"))SessionProposal(item,id,r);
  else if(!Q_stricmp(name,"ingame_vote")){
   SessionButton(item,!Q_stricmp(id,"yes")?24:300,206,252,44);
   item->window.flags&=~WINDOW_VISIBLE;
  }else if(!Q_stricmp(name,"ingame_addbot")){
   if(!Q_stricmp(id,"ok"))SessionButton(item,24,248,528,42);
   else{
    Rect(item,24,85+(r.y-4)*1.6f,528,40);
    Button(item);item->textalignment=ITEM_ALIGN_RIGHT;item->textalignx=135;item->textaligny=9;
   }
  }else{
   float y=(!Q_stricmp(name,"ingame_join")?74:82)+((int)r.y/30)*52;
   if(item->action)SessionButton(item,24,y,528,42);
   else{Rect(item,24,y,528,36);item->textalignx=264;}
   // Use the same end-of-session warning and save choices as Escape.
   if(!Q_stricmp(id,"leave")&&item->action){
    if(r.y<30)item->action=String_Alloc("close all ; open jarMPDisconnect ;");
    else if(r.y>60)item->action=String_Alloc("close all ; open jarMPQuit ;");
   }
  }
 }
 Scale(Add(m,"jarPanelTitle",title,24,12,528,34,NULL),1.32f);
 itemDef_t *sub=Add(m,"jarPanelHint",hint,24,48,528,23,NULL);
 if(sub){sub->textscale=.73f;Color(jarMuted,sub->window.foreColor);}
 if(!Q_stricmp(name,"ingame_about")){
  Scale(Add(m,"server","CONNECTION",24,75,284,24,NULL),.86f);
  Scale(Add(m,"rules","MATCH RULES",349,75,198,24,NULL),.86f);
  Scale(Add(m,"lanToggle","Show LAN address",24,241,127,27,"uiScript jarLanToggle ;"),.73f);
  Scale(Add(m,"lanNext","Next",158,241,55,27,"uiScript jarLanNext ;"),.73f);
  Scale(Add(m,"lanCopy","Copy address",220,241,103,27,"uiScript jarLanCopy ;"),.73f);
  itemDef_t *address=Add(m,"lanMessage","",24,280,526,22,NULL);
  if(address){address->text=lanMessage;address->textscale=.78f;Color(jarAccent,address->window.foreColor);}
  HideLan();
  LanControls(m);
  itemDef_t *note=Add(m,"limitsHint","A time or score limit of 0 means unlimited.",24,280,526,22,NULL);
  if(note){note->textscale=.73f;Color(jarMuted,note->window.foreColor);}
 }else if(!Q_stricmp(name,"ingame_vote")){
  itemDef_t *subject=Add(m,"subject","",24,101,528,28,NULL);
  if(subject){subject->text=voteSubject;subject->textscale=.92f;}
  itemDef_t *tally=Add(m,"tally","",24,142,528,28,NULL);
  if(tally){tally->text=voteTally;Color(jarAccent,tally->window.foreColor);}
 }
 Menu_PostParse(m);
}

static void SessionPages(void){
 SessionTabs(Menus_FindByName("ingame"));
 SessionPanel("ingame_about","SESSION","Server details and the rules currently in play.");
 SessionPanel("ingame_vote","VOTE","Choose Yes or No while a server vote is open.");
 SessionPanel("ingame_callvote","CALL A VOTE","Choose a category. General actions request a vote immediately.");
 SessionPanel("ingame_addbot","ADD A BOT","Click a value to cycle through the available choices.");
 SessionPanel("ingame_join","JOIN OR SPECTATE","Choose how you want to take part in this match.");
 SessionPanel("ingame_leave","LEAVE OR RESTART","Choose an action to review it before confirming.");
}

static void SessionVote(menuDef_t *panel){
 char when[20]={0},subject[MAX_STRING_CHARS]={0},yes[16]={0},no[16]={0};
 if(trap->GetConfigString)trap->GetConfigString(CS_VOTE_TIME,when,sizeof(when));
 qboolean active=atoi(when)>0;
 VisibleControl(panel,"yes",active);
 VisibleControl(panel,"no",active);
 if(!active){
  Q_strncpyz(voteSubject,"No vote in progress.",sizeof(voteSubject));
  Q_strncpyz(voteTally,"Choose Call vote to propose a change.",sizeof(voteTally));
  return;
 }
 trap->GetConfigString(CS_VOTE_STRING,subject,sizeof(subject));
 trap->GetConfigString(CS_VOTE_YES,yes,sizeof(yes));
 trap->GetConfigString(CS_VOTE_NO,no,sizeof(no));
 for(char *p=subject;*p;++p)if((unsigned char)*p<' '||*p=='^')*p=' ';
 Com_sprintf(voteSubject,sizeof(voteSubject),"Proposal   /   %.40s%s",subject,strlen(subject)>40?"...":"");
 Com_sprintf(voteTally,sizeof(voteTally),"Yes   %d       /       No   %d",atoi(yes),atoi(no));
}

static void SessionRefresh(menuDef_t *focused){
 if(Q_stricmpn(focused->window.name,"ingame_",7))return;
 menuDef_t *m=Menus_FindByName("ingame");
 if(!m)return;
 VisibleControl(m,"jarSessionBack",Menu_FindItemByName(focused,"jarPanelTitle")!=NULL);
 char running[8],mode[12];
 Value("sv_running",running,sizeof(running));Value("g_gametype",mode,sizeof(mode));
 VisibleControl(m,"jarBotNotice",!atoi(running)&&atoi(mode)!=GT_SIEGE);
 VisibleControl(m,"addBot",atoi(running)&&atoi(mode)!=GT_SIEGE);
 if(!Q_stricmp(focused->window.name,"ingame_about")){
  LanControls(focused);
  char minPlayers[12];Value("ui_about_botminplayers",minPlayers,sizeof(minPlayers));
  for(int j=0;j<focused->itemCount;++j){
   itemDef_t *item=focused->items[j];
   if(!item->cvar||Q_stricmp(item->cvar,"ui_about_botminplayers"))continue;
   if(*minPlayers)item->window.flags|=WINDOW_VISIBLE;
   else item->window.flags&=~WINDOW_VISIBLE;
  }
 }
 for(int n=0;n<ARRAY_LEN(sessionTabs);++n){
  const sessionTab_t *tab=&sessionTabs[n];
  itemDef_t *item=Menu_FindItemByName(m,tab->item);
  if(!item)continue;
  qboolean selected=!Q_stricmp(focused->window.name,tab->child);
  Color(selected?jarEdge:jarPanel,item->window.backColor);
  Color(selected?jarAccent:jarEdge,item->window.borderColor);
  item->window.borderSize=selected?2:1;
 }
 if(!Q_stricmp(focused->window.name,"ingame_vote"))SessionVote(focused);
}
