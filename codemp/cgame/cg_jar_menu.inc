// SP layout and tool descriptions, with multiplayer request/acknowledgement adapters.
// Stable multiplayer IDs. UI order is independent of the server command.
enum {
 JAR_MP_FREEZE_MODE = 0,
 JAR_MP_REMOVE_MODE = 1,
 JAR_MP_THRUSTER_MODE = 2,
 JAR_MP_DUPLICATE_MODE = 3,
 JAR_MP_ROPE_MODE = 4,
 JAR_MP_WELD_MODE = 5,
 JAR_MP_HINGE_MODE = 6,
 JAR_MP_SELECT_MODE = 7,
 JAR_MP_ROTATE_MODE = 8,
 JAR_MP_GRAVITY_MODE = 9,
 JAR_MP_UNLINK_MODE = 10,
 JAR_MP_ACTIVATE_MODE = 11,
 JAR_MP_LINK_MODE = 12
};
static void SearchEditing(qboolean editing){searchEditing=editing;if(editing)menuPinned=qtrue;trap->Cvar_Set("jar_mpMenuTyping",editing?"1":"0");}
static void MenuStatus(const char*message){
 if(menu)undoStatusUntil=0; // Do not replay an old Undo over a newer result on release.
 Q_strncpyz(menuStatus,message,sizeof(menuStatus));menuStatusUntil=cg.time+6000;
}
void CG_JAR_Status(void){MenuStatus(CG_Argv(1));}
void CG_JAR_Stats(void){
 int owned,props,physics,actors=0;
 if(!SelectionNumber(CG_Argv(1),0,MAX_GENTITIES,&owned)||!SelectionNumber(CG_Argv(2),0,MAX_GENTITIES,&props)||!SelectionNumber(CG_Argv(3),0,1,&physics))return;
 const char*actorCount=CG_Argv(4);
 if(*actorCount&&!SelectionNumber(actorCount,0,owned,&actors))return;
 menuOwned=owned;menuProps=props;menuPhysics=physics;menuActors=actors;
 if(!SelectionNumber(CG_Argv(5),0,MAX_GENTITIES,&menuLinks))menuLinks=0;
}
static void ReadGuide(void);
void CG_JAR_Tool(void){int mode,equip;if(!SelectionNumber(CG_Argv(1),0,JAR_MP_GRAVITY_PULSE_MODE,&mode)||!SelectionNumber(CG_Argv(2),0,1,&equip))return;if(tool!=mode)toolEditing=0;tool=mode;ReadGuide();if(equip){CG_RegisterWeapon(WP_TOOLGUN);cg.weaponSelect=WP_TOOLGUN;cg.weaponSelectTime=cg.time;}}
// Older console binds can still request the two tools retired from the Q menu.
static const jarMenuTool_t *CurrentToolSpec(void){
 static const jarMenuTool_t select={"Select","select","Select aimed entity","Select aimed entity",JAR_MP_SELECT_MODE};
 static const jarMenuTool_t rotate={"Rotate","rotate","Turn clockwise around hit","Turn counterclockwise around hit",JAR_MP_ROTATE_MODE};
 if(tool==JAR_MP_SELECT_MODE)return &select;
 if(tool==JAR_MP_ROTATE_MODE)return &rotate;
 return &jarMenuTools[JAR_MenuToolIndex(tool)];
}
static void SelectTool(int mode){trap->SendClientCommand(va("jar_tool %d",mode));}
static void MenuWeapon(int weapon){for(unsigned i=0;i<JAR_MP_CATALOG_COUNT;++i)if(jarMPCatalog[i].tab==2&&jarMPCatalog[i].kind==4&&!strcmp(jarMPCatalog[i].name,weapon==WP_PHYSGUN?"weapon_physgun":"weapon_toolgun")){trap->SendClientCommand(va("jar_equip %u",jarMPCatalog[i].id));return;}}
static void HudTip(const char*text){
 vec4_t backing={.015f,.03f,.05f,.94f},ink=JAR_UI_TEXT,edge=JAR_UI_ACCENT;
 char lines[3][260];int widest=0,count=0;
 const float scale=.71f;
 while(text&&*text&&count<3){
  char*line=lines[count++];
  Q_strncpyz(line,text,sizeof(lines[0]));
  int n=(int)strlen(line),width;
  while((width=trap->R_Font_StrLenPixels?trap->R_Font_StrLenPixels(line,jarMenuFont,scale):5*n)>518&&n>1){
   char*space=strrchr(line,' ');
   n=space&&space!=line?(int)(space-line):n-1;line[n]=0;
  }
  if(width>widest)widest=width;
  text+=n;while(*text==' ')++text;
 }
 if(!count)return;
 CG_FillRect(8,8,widest+18,7+15*count,backing);CG_FillRect(8,8,2,7+15*count,edge);
 for(int i=0;i<count;++i)trap->R_Font_DrawString(16,12+15*i,lines[i],ink,jarMenuFont|STYLE_DROPSHADOW,-1,scale);
}
static qboolean largeCards,hullGuide;
static int PageSize(void){return largeCards?6:JAR_MENU_CARDS;}
static jarMenuRect_t BrowserRect(jarMenuPart_t part,int index){
 jarMenuRect_t r=JAR_MenuRect(part,index);
 if(part==JM_CARD&&largeCards){
  r.x=26+119*(index%2);r.y=134+76*(index/2);r.w=115;r.h=72;
 }
 return r;
}
static qboolean HullHit(void){return cursorX>=514&&cursorX<614&&cursorY>=43&&cursorY<65;}
static qboolean SizeHit(void){return cursorX>=149&&cursorX<260&&cursorY>=43&&cursorY<65;}
static void Widget(jarMenuPart_t part,int index,const char*text,qboolean focused){
 jarMenuRect_t r=BrowserRect(part,index);vec4_t panel={JAR_MENU_PANEL_COLOR},card={JAR_MENU_CARD_COLOR},status={JAR_MENU_STATUS_COLOR},normal={JAR_MENU_TEXT_COLOR},focus={JAR_MENU_FOCUS_COLOR};
 if(part==JM_STATUS){HudTip(text);return;}
 if(part==JM_TOOL||part==JM_TAB||part==JM_UNDO||part==JM_CLEANUP||part==JM_THRUST_DIRECTION||part==JM_VALUE){
  vec4_t chosen={.095f,.255f,.32f,1},accent=JAR_UI_ACCENT,danger={.53f,.18f,.08f,1};
  CG_FillRect(r.x,r.y,r.w-1,r.h-1,part==JM_CLEANUP&&cleanupUntil>cg.time?danger:focused?chosen:card);
  if(focused)CG_FillRect(r.x,r.y,2,r.h-1,accent);
  // Preserve a second selection cue when the pointer hovers another row.
  if(part==JM_TOOL&&index>=2&&jarMenuTools[index-2].mp==tool){
   CG_FillRect(r.x+r.w-8,r.y+r.h/2-2,4,4,accent);
   r.w-=7;
  }
  r.tx=4;r.scale=part==JM_TAB?.7f:part==JM_TOOL?.71f:.73f;
 }else if(part==JM_DETAIL||part==JM_COUNT||part==JM_SEARCH)r.scale=.72f;
 else if(part==JM_HOLD){r.w=230;r.scale=.72f;}
 else if(part==JM_TITLE){r.w=120;r.scale=.96f;}
 else if(part==JM_PREVIOUS||part==JM_NEXT||part==JM_PAGE||part==JM_PHYSICS)r.scale=.67f;
 else if(part==JM_PROPERTIES||part==JM_TOOLS)r.scale=.8f;
 if(text&&trap->R_Font_StrLenPixels&&r.w>8){
  int width=trap->R_Font_StrLenPixels(text,jarMenuFont,r.scale);
  if(width>r.w-r.tx-3)r.scale*=(r.w-r.tx-3)/width;
 }
 if(r.fill)CG_FillRect(r.x,r.y,r.w,r.h,r.fill==1?panel:r.fill==2?card:status);
 if(text)trap->R_Font_DrawString((int)(r.x+r.tx),(int)(r.y+r.ty),text,focused?focus:normal,jarMenuFont|STYLE_DROPSHADOW,-1,r.scale);
}
static qboolean Hit(jarMenuPart_t part,int index){jarMenuRect_t r=BrowserRect(part,index);return cursorX>=r.x&&cursorY>=r.y&&cursorX<r.x+r.w&&cursorY<r.y+r.h;}
#include "cg_jar_browser.inc"
static void SearchChanged(void){page=0;memset(pages,0,sizeof(pages));Cards();}
static void MenuCard(qboolean alternate){
 Cards();
 for(int i=0;i<cardCount;++i)if(Hit(JM_CARD,i)){
  const int index=cards[i];
  if(!alternate&&StarHit(i)){RememberCard(index,qtrue);return;}
  const jarMPEntry_t*e=&jarMPCatalog[index];
  if(!alternate||e->tab==2){
   trap->SendClientCommand(va("%s %u",JAR_CardEquip(e->tab,alternate)?"jar_equip":"jar_spawn",e->id));
   if(browserMode!=BROWSER_RECENT)RememberCard(index,qfalse);
  }
  return;
 }
}
static qboolean SearchKey(int key){
 if(!searchEditing)return qfalse;
 if(key&K_CHAR_FLAG){int c=key&~K_CHAR_FLAG;size_t len=strlen(searchText);if(c>=32&&c<127&&len<sizeof(searchText)-1){searchText[len]=(char)c;searchText[len+1]=0;SearchChanged();}return qtrue;}
 if(key==A_BACKSPACE){size_t len=strlen(searchText);if(len){searchText[len-1]=0;SearchChanged();}return qtrue;}
 if(key==A_ENTER||key==A_KP_ENTER){SearchEditing(qfalse);return qtrue;}
 return key!=A_MOUSE1&&key!=A_MOUSE2?qtrue:qfalse;
}
static qboolean ToolInputKey(int key){
 if(!toolEditing)return qfalse;
 if(key&K_CHAR_FLAG){JAR_NumberAppend(toolInput,sizeof(toolInput),key&~K_CHAR_FLAG,1);return qtrue;}
 if(key==A_BACKSPACE){size_t n=strlen(toolInput);if(n)toolInput[n-1]=0;return qtrue;}
 if(key==A_ENTER||key==A_KP_ENTER){
  float value;
  if(!JAR_ParseFloat(toolInput,&value)){MenuStatus("Enter a valid number.");return qtrue;}
  trap->SendClientCommand(va("jar_setting %s_%.9g",toolEditing==JAR_MP_ROPE_MODE?"slack":toolEditing==JAR_MP_THRUSTER_MODE?"force":"rotation",value));
  toolEditing=0;return qtrue;
 }
 return qfalse;
}
static void MenuClick(void){
 toolEditing=0;
 if(Hit(JM_SEARCH,0)){SearchEditing(qtrue);return;}SearchEditing(qfalse);
 if(HullHit()){
  hullGuide=!hullGuide;trap->Cvar_Set("jar_mpHullGuide",hullGuide?"1":"0");return;
 }
 if(SizeHit()){
  int previous=PageSize();
  largeCards=!largeCards;trap->Cvar_Set("jar_mpLargeCards",largeCards?"1":"0");
  page=page*previous/PageSize();
  for(int n=0;n<JAR_MENU_TABS;++n)pages[n]=pages[n]*previous/PageSize();
  BrowserClearPreview();MakeFaces();Cards();return;
 }
 if(Hit(JM_CLEAR,0)){searchText[0]=0;SearchChanged();return;}
 for(int n=0;n<3;++n)if(FilterHit(n)){
  if(!browserMode)pages[tab]=page;
  browserMode=browserMode==n+1?BROWSER_TAB:n+1;
  page=browserMode?0:pages[tab];Cards();return;
 }
 for(int t=0;t<JAR_MENU_TABS;++t)if(Hit(JM_TAB,t)){
  if(!browserMode)pages[tab]=page;
  browserMode=BROWSER_TAB;tab=t;page=pages[t];Cards();return;
 }
 for(int row=0;row<JAR_MENU_TOOLS+2;++row)if(Hit(JM_TOOL,row)){
  if(row<2)MenuWeapon(row?WP_TOOLGUN:WP_PHYSGUN);
  else if(jarMenuTools[row-2].mp>=0)SelectTool(jarMenuTools[row-2].mp);
  else MenuStatus("This tool's multiplayer entity controllers are still being ported.");return;
 }
 if(Hit(JM_UNDO,0)){CG_JAR_Undo();return;}if(Hit(JM_CLEANUP,0)){
  if(cleanupPressed)return;
  cleanupPressed=qtrue;
  if(cleanupUntil>cg.time){
   cleanupUntil=0;
   trap->SendClientCommand("jar_cleanup");
  }else cleanupUntil=cg.time+4000;
  return;
 }
 if(Hit(JM_PHYSICS,0))return;
 if(tool==JAR_MP_THRUSTER_MODE&&Hit(JM_THRUST_DIRECTION,0)){trap->SendClientCommand(thrustReverse?"jar_setting thrust_in":"jar_setting thrust_out");return;}
 if((tool==JAR_MP_THRUSTER_MODE||tool==JAR_MP_ROPE_MODE||tool==JAR_MP_ROTATE_MODE)&&Hit(JM_VALUE,0)){toolEditing=tool;toolInput[0]=0;return;}
 if(tool==JAR_MP_LINK_MODE&&(Hit(JM_LESS,0)||Hit(JM_MORE,0))){trap->SendClientCommand(Hit(JM_MORE,0)?"jar_setting output_secondary":"jar_setting output_primary");return;}
 if((tool==JAR_MP_ROPE_MODE||tool==JAR_MP_THRUSTER_MODE)&&(Hit(JM_LESS,0)||Hit(JM_MORE,0))){trap->SendClientCommand(va("jar_setting %s_%s",tool==JAR_MP_ROPE_MODE?"slack":"force",Hit(JM_MORE,0)?"more":"less"));return;}
 Cards();if(Hit(JM_PREVIOUS,0)){if(page>0)--page;return;}if(Hit(JM_NEXT,0)){if((page+1)*PageSize()<total)++page;return;}
 MenuCard(qfalse);
}
static void DrawSandbox(void){
 const int mode=JAR_MenuToolIndex(tool);const jarMenuTool_t*spec=CurrentToolSpec();const char*hover=NULL;
 Widget(JM_PANEL,0,NULL,qfalse);Widget(JM_TITLE,0,"SANDBOX",qfalse);Widget(JM_HOLD,0,menuPinned?"Typing unlocked / Esc to close":va("Hold %s to browse / release to play",BindingName("+jar_menu")),qfalse);
 vec4_t switchBg=JAR_UI_PANEL;CG_FillRect(149,43,111,22,switchBg);
 CardText(155,47,largeCards?"Cards   /   Large":"Cards   /   Compact",.66f,largeCards||SizeHit());
 CG_FillRect(514,43,100,22,switchBg);
 CardText(520,47,hullGuide?"Hull guide   /   On":"Hull guide   /   Off",.64f,hullGuide||HullHit());
 for(int t=0;t<JAR_MENU_TABS;++t){
  qboolean active=!browserMode&&tab==t;
  Widget(JM_TAB,t,jarMenuTabs[t],active||Hit(JM_TAB,t));
  if(active){jarMenuRect_t r=JAR_MenuRect(JM_TAB,t);vec4_t mark=JAR_UI_ACCENT;CG_FillRect(r.x,r.y+17,r.w,2,mark);}
 }
 vec4_t input={.09f,.17f,.24f,1};CG_FillRect(26,106,202,21,input);
 // Tail scrolling keeps the caret visible without rendering over the tools.
 size_t len=strlen(searchText);Widget(JM_SEARCH,0,va("Search: %s%s",searchText+(len>23?len-23:0),searchEditing?"_":""),searchEditing);Widget(JM_CLEAR,0,"X",Hit(JM_CLEAR,0));
 Widget(JM_TOOLS,0,cg.snap->ps.weapon==WP_PHYSGUN?"Physgun in hand":cg.snap->ps.weapon==WP_TOOLGUN?"Toolgun in hand":"Tools",qfalse);
 int hovered=DrawCards();
 if(hovered>=0)hover=JAR_MPCatalogName(&jarMPCatalog[hovered]);
 if(page>0)Widget(JM_PREVIOUS,0,"< Previous",Hit(JM_PREVIOUS,0));Widget(JM_PAGE,0,!total?"0 results":va("%d / %d (%d)",page+1,(total?total-1:0)/PageSize()+1,total),qfalse);if((page+1)*PageSize()<total)Widget(JM_NEXT,0,"Next >",Hit(JM_NEXT,0));
 for(int row=0;row<JAR_MENU_TOOLS+2;++row)Widget(JM_TOOL,row,row<2?(row?"Toolgun":"Physgun"):jarMenuTools[row-2].name,(row==mode+2&&jarMenuTools[mode].mp==tool)||Hit(JM_TOOL,row));
 Widget(JM_PROPERTIES,0,va("Toolgun / %s",spec->name),qfalse);Widget(JM_DETAIL,0,va("Left: %s",spec->left),qfalse);Widget(JM_DETAIL,1,va("Right: %s",spec->right),qfalse);
 if(tool==JAR_MP_ARC_SLING_MODE){
  Widget(JM_DETAIL,2,"Mark a loose prop or actor.",qfalse);
  Widget(JM_DETAIL,3,"Shoot the landing surface.",qfalse);
  Widget(JM_DETAIL,4,"Allow headroom for the arc.",qfalse);
 }else if(tool==JAR_MP_GRAVITY_PULSE_MODE){
  Widget(JM_DETAIL,2,"Shoot the floor near a group.",qfalse);
  Widget(JM_DETAIL,3,"Walls shield bodies from a pulse.",qfalse);
  Widget(JM_DETAIL,4,"Freeze a prop to pin it in place.",qfalse);
 }else if(tool==JAR_MP_PORTALGUN_MODE){
  Widget(JM_DETAIL,2,"Aim at a flat map surface.",qfalse);
  Widget(JM_DETAIL,3,"Enter either portal to travel.",qfalse);
  Widget(JM_DETAIL,4,"Fire again to move that color.",qfalse);
 }else if(tool==JAR_MP_GEL_MODE){
  Widget(JM_DETAIL,2,"Aim at a solid map surface.",qfalse);
  Widget(JM_DETAIL,3,"Blue rebounds on impact.",qfalse);
  Widget(JM_DETAIL,4,"Run across orange to accelerate.",qfalse);
 }else{
  // Tool identifiers survive reordering the sidebar.
  const char *a="",*b="",*c="";
  switch(tool){
   case JAR_MP_FREEZE_MODE:a="Pin a prop or actor in place.";b="Right releases a frozen target.";break;
   case JAR_MP_GRAVITY_MODE:a="Restore gravity on a target.";b="Right holds it in place.";break;
   case JAR_MP_REMOVE_MODE:a="Removes the aimed target.";b="Undo only removes new creations.";break;
   case JAR_MP_THRUSTER_MODE:a="Aim at a face to mount.";b="Direction applies to new mounts.";c="The jet points opposite thrust.";break;
   case JAR_MP_DUPLICATE_MODE:a="Copy a target, then aim to place.";b="Right picks a different source.";break;
   case JAR_MP_ROPE_MODE:a="Choose two contact points.";b="Slack sets the initial length.";c="Corners use part of that length.";break;
   case JAR_MP_WELD_MODE:case JAR_MP_HINGE_MODE:a=tool==JAR_MP_WELD_MODE?"Keep the relative pose.":"First face sets the pivot and axis.";b="Use the world as a fixed anchor.";c="Player tools require consent.";break;
   case JAR_MP_UNLINK_MODE:a="Break the target's connections.";b="Distance triggers lose all links.";break;
   case JAR_MP_ACTIVATE_MODE:a="Test a switch, trigger or mover.";b="Inspect to check its state.";break;
   case JAR_MP_LINK_MODE:a="Choose an output below.";b="Mark source, then destination.";c="Right cancels the source.";break;
   default:a="Aim at a permitted target.";break;
  }
  Widget(JM_DETAIL,2,a,qfalse);Widget(JM_DETAIL,3,b,qfalse);Widget(JM_DETAIL,4,c,qfalse);
 }
 if(tool==JAR_MP_THRUSTER_MODE||tool==JAR_MP_ROPE_MODE||tool==JAR_MP_ROTATE_MODE){
  const char *label=tool==JAR_MP_THRUSTER_MODE?"Thrust (N)":tool==JAR_MP_ROPE_MODE?"Rope slack":"Rotation (degrees)";
  const float value=tool==JAR_MP_THRUSTER_MODE?thrustForce:tool==JAR_MP_ROPE_MODE?ropeSlack:rotationStep;
  Widget(JM_VALUE,0,toolEditing?va("%s: %s_",label,toolInput):va("%s: %.9g",label,value),Hit(JM_VALUE,0));
 }else if(tool==JAR_MP_LINK_MODE)Widget(JM_VALUE,0,linkOutput==JAR_DISTANCE_SUBJECT?"Distance input: NPC":linkOutput==JAR_DISTANCE_REFERENCE?"Distance input: Reference":linkOutput?"Secondary output":"Primary output",qfalse);
 if(tool==JAR_MP_ROPE_MODE||tool==JAR_MP_THRUSTER_MODE||tool==JAR_MP_LINK_MODE){Widget(JM_LESS,0,"-",Hit(JM_LESS,0));Widget(JM_MORE,0,"+",Hit(JM_MORE,0));}
 if(tool==JAR_MP_THRUSTER_MODE)Widget(JM_THRUST_DIRECTION,0,thrustReverse?JAR_THRUSTER_DIRECTION_OUT:JAR_THRUSTER_DIRECTION_IN,Hit(JM_THRUST_DIRECTION,0));
 DrawPreview(hovered);
 Widget(JM_UNDO,0,va("Undo (%s)",BindingName("jar_undo")),Hit(JM_UNDO,0));Widget(JM_CLEANUP,0,cleanupUntil>cg.time?"Confirm clear mine":"Despawn All (mine)",cleanupUntil>cg.time||Hit(JM_CLEANUP,0));Widget(JM_PHYSICS,0,menuPhysics?"Server physics on":"Server physics off",qfalse);
 Widget(JM_COUNT,0,va("Your spawns: %d | NPCs/vehicles: %d | Server props: %d / %d",menuOwned,menuActors,menuProps,JAR_MP_PROP_LIMIT),qfalse);
 if(cleanupUntil>cg.time)CardText(26,429,va("Click again to clear yours   /   Creations %d   /   Links and mounts %d (includes shared targets)",menuOwned,menuLinks),.62f,qtrue);
 else if(hover&&menuStatusUntil>cg.time)CardText(26,429,menuStatus,.58f,qtrue);
 if(hover)Widget(JM_STATUS,0,jarMPCatalog[hovered].tab==2?va("%s | Left click: equip in hands | Right click: spawn on ground",hover):
  !strcmp(hover,"Phase Warden")?"Phase Warden | Stops while watched. Can still take damage.":
  !strcmp(hover,"trigger_visible")?"trigger_visible | Fires Primary when seen. Activate to rearm.":
  !strcmp(hover,"trigger_entdist")?"trigger_entdist | Activate checks range once. C edits distance and links.":
  !strcmp(hover,"func_wall")?"func_wall | Activate toggles the wall. An off wall leaves a gizmo.":
  !strcmp(hover,"func_door")?"func_door | Activate opens or closes. C edits travel, direction and auto-close.":hover,qfalse);
 else Widget(JM_STATUS,0,menuStatusUntil>cg.time?menuStatus:"Choose a card to spawn. Click + to favorite it.",qfalse);
 DrawCursor();
}
