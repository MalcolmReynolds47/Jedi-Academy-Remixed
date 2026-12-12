static void ContextType(const char*text){for(;*text;++text)CG_JAR_Key(*text|K_CHAR_FLAG,qtrue);}
static jarPortablePortalView_t portalView;
static int portalDraws;
static void PortalViewCapture(const jarPortablePortalView_t* view){portalView=*view;++portalDraws;}
static int portalFrameQuads;
static void PortalFrameCapture(qhandle_t shader,int count,const polyVert_t* verts,int polys){
 assert(shader&&count==4&&polys==1);
 for(int i=0;i<4;++i){
  assert(verts[i].xyz[0]==48.f);
  assert(verts[i].modulate[2]>verts[i].modulate[0]);
 }
 ++portalFrameQuads;
}
static void PortalMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();args[1]="64";args[2]=args[3]="0";args[4]="99";args[5]="1";args[6]="88142876";
 args[7]="4096";args[8]=args[9]="0";args[10]="80";args[11]=args[12]="0";CG_JAR_Selection();
 args[1]="99";args[2]=va("%d",JAR_PORTAL_SURFACE_CONTROLLER);for(int i=3;i<=9;++i)args[i]="0";
 args[10]="-";args[11]="128";args[12]="1";args[13]="0";args[14]="192";
 CG_JAR_Controller();assert(contextControllerKind==JAR_PORTAL_SURFACE_CONTROLLER&&contextController.pushSpeed==192);
 Click(480,55);Click(460,178);ContextType("256");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_portal_height_256 99"));
 Click(460,152);ContextType("1152");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_portal_width_1152 99"));
 Click(460,178);ContextType("12");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_portal_height_12 99"));
 Click(460,209);assert(!strcmp(request,"jar_property controller_portal_mode 99"));
 Click(460,237);assert(!strcmp(request,"jar_property controller_portal_power 99"));
 CG_JAR_Key(A_ESCAPE,qtrue);args[14]="0";
 imports.R_AddPortalToScene=PortalViewCapture;
 centity_t cent={0};
 cent.currentState.eType=ET_GENERAL;cent.currentState.generic1=250;cent.currentState.bolt2=JAR_MP_PORTAL_SURFACE_TAG;
 cent.currentState.speed=128;cent.currentState.eventParm=192;cent.currentState.time=JAR_PORTAL_VIEW_CAMERA;
 VectorSet(cent.lerpOrigin,100,200,300);VectorSet(cent.currentState.origin,500,600,700);
 assert(CG_JAR_Entity(&cent)&&portalDraws==1&&!portalView.mirror&&portalView.height==192);
 assert(portalView.origin[0]==100&&portalView.cameraOrigin[0]==500);
 cent.currentState.time=JAR_PORTAL_VIEW_MIRROR;
 assert(CG_JAR_Entity(&cent)&&portalDraws==2&&portalView.mirror&&portalView.cameraOrigin[0]==100);
 cent.currentState.speed=WORLD_SIZE;
 cent.currentState.eventParm=1;
 assert(CG_JAR_Entity(&cent)&&portalDraws==3&&portalView.width==WORLD_SIZE&&portalView.height==1);
 cent.currentState.speed=1;
 cent.currentState.eventParm=USHRT_MAX;
 assert(CG_JAR_Entity(&cent)&&portalDraws==4&&portalView.width==1&&portalView.height==USHRT_MAX);
 cent.currentState.eventParm=USHRT_MAX+1;
 assert(CG_JAR_Entity(&cent)&&portalDraws==4);
 cent.currentState.eventParm=192;
 cent.currentState.speed=WORLD_SIZE+1;
 assert(CG_JAR_Entity(&cent)&&portalDraws==4);
 cent.currentState.bolt2=JAR_MP_PORTALGUN_BLUE;
 cent.currentState.otherEntityNum=ENTITYNUM_NONE;
 VectorSet(cent.currentState.pos.trBase,48,0,0);
 VectorClear(cent.currentState.apos.trBase);
 void (*oldPolys)(qhandle_t,int,const polyVert_t*,int)=imports.R_AddPolysToScene;
 imports.R_AddPolysToScene=PortalFrameCapture;
 assert(CG_JAR_Entity(&cent)&&portalFrameQuads==6&&portalDraws==4);
 cent.currentState.otherEntityNum=MAX_CLIENTS+1;
 VectorSet(cent.currentState.origin2,24,64,80);
 VectorSet(cent.currentState.angles2,0,90,0);
 assert(CG_JAR_Entity(&cent)&&portalFrameQuads==11&&portalDraws==5);
 assert(portalView.mirror==JAR_PORTABLE_LINKED&&portalView.width==64&&portalView.height==104);
 assert(portalView.origin[0]==48&&portalView.cameraOrigin[1]==64&&fabsf(portalView.cameraAxis[0][1]-1)<.001f);
 imports.R_AddPolysToScene=oldPolys;
 imports.R_AddPortalToScene=NULL;
}
static void SearchlightMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();args[1]="64";args[2]=args[3]="0";args[4]="99";args[5]="1";args[6]="95681750";
 args[7]="4096";args[8]=args[9]="0";args[10]="80";args[11]=args[12]="0";CG_JAR_Selection();
 args[1]="99";args[2]=va("%d",JAR_SEARCHLIGHT_CONTROLLER);for(int i=3;i<=9;++i)args[i]="0";
 args[5]="33554431";args[10]="-";args[11]="8192";args[12]="1";args[13]="8";args[14]="225";
 CG_JAR_Controller();assert(contextControllerKind==JAR_SEARCHLIGHT_CONTROLLER&&contextController.speed==8192);
 Click(480,55);Click(460,234);ContextType("80c0ff");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_searchlight_color_80c0ff 99"));
 Click(460,182);ContextType("30");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_searchlight_angle_30 99"));
 Click(460,266);assert(!strcmp(request,"jar_property controller_searchlight_track 99"));
 Click(460,292);assert(!strcmp(request,"jar_property controller_searchlight_power 99"));
 CG_JAR_Key(A_ESCAPE,qtrue);args[13]=args[14]="0";
}
static void DirectionalMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();args[1]="64";args[2]=args[3]="0";args[4]="99";args[5]="1";args[6]="89652619";
 args[7]="4096";args[8]=args[9]="0";args[10]="80";args[11]=args[12]="0";CG_JAR_Selection();
 args[1]="99";args[2]=va("%d",JAR_DIRECTIONAL_CONTROLLER);for(int i=3;i<=9;++i)args[i]="0";
 args[3]="3600000";args[7]=args[8]="100000";args[10]="-";args[11]="64";args[12]="1";
 CG_JAR_Controller();assert(contextControllerKind==JAR_DIRECTIONAL_CONTROLLER&&contextController.waitMs==3600000);
 Click(480,55);Click(460,182);ContextType("-1");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_directional_wait_-1 99"));
 Click(460,210);ContextType("100001");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property controller_directional_uses_100001 99"));
 Click(460,210);ContextType("10");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_directional_uses_10 99"));
 Click(460,238);assert(!strcmp(request,"jar_property controller_directional_players 99"));
 Click(460,266);assert(!strcmp(request,"jar_property controller_playing 99"));
 CG_JAR_Key(A_ESCAPE,qtrue);
}
static void MovementMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();args[1]="64";args[2]=args[3]="0";args[4]="99";args[5]="2";args[6]="0";
 args[7]="128";args[8]=args[9]="0";args[10]="80";args[11]="100";args[12]="0";args[19]="125";args[20]="-1";
 CG_JAR_Selection();assert(contextActorGravity==125&&contextActorFriction==-1);
 Click(480,55);Click(460,154);ContextType("3200");CG_JAR_Selection();assert(contextEditing==CONTEXT_ACTOR_GRAVITY);
 CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property actor_gravity_3200 99"));
 Click(460,180);ContextType("0");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property actor_friction_0 99"));
 Click(460,210);assert(!strcmp(request,"jar_property actor_map_gravity 99"));
 Click(460,239);assert(!strcmp(request,"jar_property actor_map_friction 99"));
 args[4]="100";args[5]="1";args[6]="92295820";args[7]="4096";CG_JAR_Selection();
 args[1]="100";args[2]=va("%d",JAR_FRICTION_CONTROLLER);for(int i=3;i<=9;++i)args[i]="0";
 args[10]="-";args[11]="2";CG_JAR_Controller();assert(contextControllerKind==JAR_FRICTION_CONTROLLER&&contextController.speed==2);
 Click(480,55);Click(460,154);ContextType("10");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property controller_movement_value_10 100"));
 Click(460,180);assert(!strcmp(request,"jar_property controller_enabled 100"));
 Click(460,210);assert(!strcmp(request,"jar_property activate 100"));
 CG_JAR_Key(A_ESCAPE,qtrue);
 args[19]=args[20]="";
}
static int npcModesDrawn, npcModesSelected, npcSupplyDrawn, npcSupplySelected;
static void NPCModeFont(int x,int y,const char *text,const float *color,int font,int limit,float scale){
 const char *labels[]={"Native","Primary","Alternate"};
 for(int mode=0;mode<3;++mode)if(y==154&&!strcmp(text,labels[mode])){
  npcModesDrawn|=1<<mode;
  if(color[1]-color[0]>.2f)npcModesSelected|=1<<mode;
 }
 if(y==171&&(!strcmp(text,"Native")||!strcmp(text,"Manual"))){
  int bit=!strcmp(text,"Manual")?2:1;
  npcSupplyDrawn|=bit;
  if(color[1]-color[0]>.2f)npcSupplySelected|=bit;
 }
 FontDraw(x,y,text,color,font,limit,scale);
}
static void CheckNPCModes(int mode){
 npcModesDrawn=npcModesSelected=npcSupplyDrawn=npcSupplySelected=0;
 imports.R_Font_DrawString=NPCModeFont;
 CG_JAR_Draw();
 imports.R_Font_DrawString=FontDraw;
 assert(npcModesDrawn==(mode<0?0:7));
 assert(npcModesSelected==(mode<0?0:1<<mode));
 assert(npcSupplyDrawn==(contextManualSupply<0?0:3));
 assert(npcSupplySelected==(contextManualSupply<0?0:1<<contextManualSupply));

}
static void NPCLoadoutMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();
 args[1]="64";args[2]=args[3]="0";args[4]="101";args[5]="2";args[6]="3001";args[7]="195";
 args[8]=args[9]=args[10]=args[11]=args[12]="0";args[22]="1";
 CG_JAR_Selection();assert(contextKind==JAR_CONTEXT_NPC&&(contextCaps&JAR_CONTEXT_LOADOUT));
 Click(568,55);assert(contextPage==2);CG_JAR_Draw();
 args[4]=args[5]="";
 args[1]="100";args[2]="21";CG_JAR_NPCLoadout();assert(contextWeapon==WP_NONE);
 args[1]="101";args[2]="-1";CG_JAR_NPCLoadout();assert(contextWeapon==WP_NONE);
 // Legacy replies keep the gun picker and omit all firing mode controls.
 args[2]="21";args[3]="";CG_JAR_NPCLoadout();assert(contextWeapon==WP_PRISM_CARBINE);CheckNPCModes(-1);
 int sent=requests;Click(540,160);assert(requests==sent);
 for(int i=0;i<JAR_MP_NPC_WEAPON_COUNT;++i){
  jarContextRect_t rect=ContextWeaponRect(i);
  assert(rect.x+rect.w<=622&&rect.y+rect.h<=374);
  Click((int)rect.x+5,(int)rect.y+4);
  char expected[64];snprintf(expected,sizeof(expected),"jar_property weapon_%d 101",jarMPNPCWeapons[i].weapon);
  assert(!strcmp(request,expected)&&contextWeapon==WP_PRISM_CARBINE);
 }
 args[3]="0";CG_JAR_NPCLoadout();CheckNPCModes(JAR_NPC_FIRE_NATIVE);
 for(int mode=0;mode<=2;++mode){
  jarContextRect_t rect=ContextFireModeRect(mode);
  jarContextRect_t gun=ContextWeaponRect(0);
  assert(rect.y>=138&&rect.y+rect.h<=gun.y&&rect.x+rect.w<=622);
  sent=requests;Click((int)rect.x+10,(int)rect.y+4);
  if(mode==0){assert(requests==sent);continue;}
  char expected[64];snprintf(expected,sizeof(expected),"jar_property npcfire_21_%d 101",mode);
  assert(requests==sent+1&&!strcmp(request,expected));
  CheckNPCModes(JAR_NPC_FIRE_NATIVE); // A request cannot update the confirmed mode.
 }
 args[3]="1";CG_JAR_NPCLoadout();CheckNPCModes(JAR_NPC_FIRE_PRIMARY);
 args[1]="102";args[3]="2";CG_JAR_NPCLoadout();CheckNPCModes(JAR_NPC_FIRE_PRIMARY);
 args[1]="101";args[2]="28";args[3]="3";CG_JAR_NPCLoadout();CheckNPCModes(JAR_NPC_FIRE_PRIMARY);
 assert(contextWeapon==WP_PRISM_CARBINE);
 args[2]="21";args[3]="2";CG_JAR_NPCLoadout();CheckNPCModes(JAR_NPC_FIRE_ALTERNATE);
 Click(483,160);assert(!strcmp(request,"jar_property npcfire_21_0 101"));CheckNPCModes(JAR_NPC_FIRE_ALTERNATE);
 args[3]="";CG_JAR_NPCLoadout();CheckNPCModes(-1); // Never retain mode support from a previous echo.
 args[3]="2";args[4]="0";args[5]="8";CG_JAR_NPCLoadout();
 assert(contextManualSupply==0&&contextAmmo==8);CheckNPCModes(JAR_NPC_FIRE_ALTERNATE);
 for(int i=0;i<JAR_MP_NPC_WEAPON_COUNT;++i){
  jarContextRect_t r=ContextWeaponRect(i);
  assert(r.y>=contextAmmoField.y+contextAmmoField.h&&r.y+r.h<=374);
  Click((int)r.x+4,(int)r.y+4);
  char expected[64];snprintf(expected,sizeof(expected),"jar_property weapon_%d 101",jarMPNPCWeapons[i].weapon);
  assert(!strcmp(request,expected));
 }
 sent=requests;Click(482,174);assert(requests==sent);
 Click(535,174);assert(!strcmp(request,"jar_property npcsupply_21_1 101")&&contextManualSupply==0);
 args[4]="1";CG_JAR_NPCLoadout();assert(contextManualSupply==1);CheckNPCModes(JAR_NPC_FIRE_ALTERNATE);
 Click(455,194);keyHeld=0;CG_JAR_Key(menuKey,qfalse);CG_JAR_MenuUp();CG_JAR_Draw();keyHeld=1;
 assert(contextEditing==CONTEXT_NPC_AMMO&&menuPinned);
 ContextType("3a.7");
 args[5]="6";CG_JAR_NPCLoadout();
 assert(!strcmp(contextInput,"37")&&contextAmmo==6&&contextAmmoExpected==8);
 Click(590,194);assert(!strcmp(request,"jar_property npcammo_21_8_37 101")&&!contextEditing);
 sent=requests;Click(590,194);assert(requests==sent);
 Click(440,194);ContextType("-2");CG_JAR_Key(A_ENTER,qtrue);assert(contextEditing&&requests==sent);
 Click(440,194);ContextType("2147483648");CG_JAR_Key(A_ENTER,qtrue);assert(contextEditing&&requests==sent);
 Click(440,194);ContextType("2147483647");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property npcammo_21_6_2147483647 101")&&!contextEditing);
 Click(440,194);ContextType("-1");CG_JAR_Key(A_KP_ENTER,qtrue);assert(!strcmp(request,"jar_property npcammo_21_6_-1 101"));
 Click(440,194);ContextType("0");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property npcammo_21_6_0 101"));
 Click(440,194);args[5]="-2";CG_JAR_NPCLoadout();assert(contextEditing&&contextAmmo==6);
 args[5]="";CG_JAR_NPCLoadout();assert(contextEditing&&contextAmmo==6);
 args[2]="28";args[5]="0";CG_JAR_NPCLoadout();assert(!contextEditing&&contextWeapon==28);
 Click(440,194);args[4]=args[5]="";CG_JAR_NPCLoadout();assert(!contextEditing&&contextManualSupply<0);
 CheckNPCModes(JAR_NPC_FIRE_ALTERNATE);
 args[2]="21";CG_JAR_NPCLoadout();
 args[1]="64";args[2]=args[3]="0";args[4]="101";args[5]="2";CG_JAR_Selection();assert(contextPage==2&&contextWeapon==WP_PRISM_CARBINE);
 args[4]="102";CG_JAR_Selection();assert(contextPage==0&&contextWeapon==WP_NONE&&contextFireMode<0);
 args[1]="101";args[2]="21";CG_JAR_NPCLoadout();assert(contextWeapon==WP_NONE);
 args[1]="64";args[2]="0";args[22]="";CG_JAR_Selection();Click(568,55);
 assert(!(contextCaps&JAR_CONTEXT_LOADOUT)&&contextPage==0);
 args[1]="102";args[2]="21";CG_JAR_NPCLoadout();assert(contextWeapon==WP_NONE);
 CG_JAR_Key(A_ESCAPE,qtrue);
}
static void SelectNPCForTeams(const char *identity,const char *kind,const char *allowed){
 args[1]="64";args[2]=args[3]="0";args[4]=identity;args[5]=kind;args[6]="3001";args[7]="195";
 args[8]=args[9]=args[10]=args[11]=args[12]="0";args[22]="1";args[23]=allowed;
 CG_JAR_Selection();
}
static void EchoNPCTeams(const char *identity,const char *own,const char *target){
 args[1]=identity;args[2]=own;args[3]=target;CG_JAR_NPCTeams();
}
static int teamLinkDrawn,teamChoicesDrawn,teamHighlights[2];
static void NPCTeamFont(int x,int y,const char *text,const float *color,int font,int limit,float scale){
 if(!strcmp(text,"Teams"))++teamLinkDrawn;
 for(int row=0;row<2;++row)for(int team=0;team<NPCTEAM_NUM_TEAMS;++team){
  jarContextRect_t r=ContextTeamChoice(row,team);
  if(x!=(int)r.x+4||y!=(int)r.y+2)continue;
  static const char*const labels[]={"Free","Enemy","Player","Neutral"};
  assert(!strcmp(text,labels[team]));++teamChoicesDrawn;
  if(color[1]-color[0]>.2f)teamHighlights[row]|=1<<team;
 }
 FontDraw(x,y,text,color,font,limit,scale);
}
static void CheckTeamPage(int own,int target){
 teamLinkDrawn=teamChoicesDrawn=teamHighlights[0]=teamHighlights[1]=0;
 imports.R_Font_DrawString=NPCTeamFont;CG_JAR_Draw();imports.R_Font_DrawString=FontDraw;
 assert(teamLinkDrawn==(own>=0)&&teamChoicesDrawn==(own>=0?8:0));
 assert(teamHighlights[0]==(own>=0?1<<own:0)&&teamHighlights[1]==(target>=0?1<<target:0));
}
static void NPCTeamMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();
 SelectNPCForTeams("102","2","");EchoNPCTeams("102","1","2");
 Click(540,105);assert(contextPage==0);CheckTeamPage(-1,-1);
 SelectNPCForTeams("102","2","1");CheckTeamPage(-1,-1);
 EchoNPCTeams("101","1","2");EchoNPCTeams("102","1","4");EchoNPCTeams("102","-1","2");
 Click(540,105);assert(contextPage==0);CheckTeamPage(-1,-1);
 EchoNPCTeams("102","1","2");Click(540,105);assert(contextPage==CONTEXT_NPC_TEAMS_PAGE);
 CheckTeamPage(NPCTEAM_ENEMY,NPCTEAM_PLAYER);
 for(int row=0;row<2;++row)for(int team=0;team<NPCTEAM_NUM_TEAMS;++team){
  int confirmed=row?NPCTEAM_PLAYER:NPCTEAM_ENEMY;
  int sent=requests;
  jarContextRect_t r=ContextTeamChoice(row,team);
  Click((int)r.x+8,(int)r.y+4);
  if(team==confirmed){assert(requests==sent);continue;}
  char expected[64];snprintf(expected,sizeof(expected),"jar_property %s_%d_%d 102",row?"npctarget":"npcteam",confirmed,team);
  assert(requests==sent+1&&!strcmp(request,expected));
  CheckTeamPage(NPCTEAM_ENEMY,NPCTEAM_PLAYER);
 }
 EchoNPCTeams("102","3","0");CheckTeamPage(NPCTEAM_NEUTRAL,NPCTEAM_FREE);
 SelectNPCForTeams("102","2","0");assert(contextPage==0);EchoNPCTeams("102","1","2");CheckTeamPage(-1,-1);
 SelectNPCForTeams("102","2","1");EchoNPCTeams("102","1","2");Click(540,105);
 SelectNPCForTeams("109","2","1");EchoNPCTeams("102","3","1");assert(contextPage==0);CheckTeamPage(-1,-1);
 SelectNPCForTeams("109","4","1");EchoNPCTeams("109","1","2");CheckTeamPage(-1,-1);
 args[22]=args[23]="";CG_JAR_Key(A_ESCAPE,qtrue);
}
static char npcArmorLabel[48];
static void NPCArmorFont(int x,int y,const char *text,const float *color,int font,int limit,float scale){
 if(x==518&&y==324)Q_strncpyz(npcArmorLabel,text,sizeof(npcArmorLabel));
 FontDraw(x,y,text,color,font,limit,scale);
}
static void CheckNPCArmorLabel(const char *expected){
 npcArmorLabel[0]=0;imports.R_Font_DrawString=NPCArmorFont;CG_JAR_Draw();imports.R_Font_DrawString=FontDraw;
 assert(!strcmp(npcArmorLabel,expected));
}
static void NPCArmorMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();
 args[21]="-1";SelectNPCForTeams("105","2","");CheckNPCArmorLabel("");
 args[21]="";CG_JAR_Selection();CheckNPCArmorLabel("");
 args[21]="16777217";CG_JAR_Selection();CheckNPCArmorLabel("Armor: 16777217");
 Click(565,328);ContextType("2x14.7483647");CheckNPCArmorLabel("Armor: 2147483647_");
 keyHeld=0;CG_JAR_Key(menuKey,qfalse);CG_JAR_MenuUp();CG_JAR_Draw();keyHeld=1;
 assert(contextEditing==JAR_PROPERTY_ARMOR&&menuPinned);
 args[21]="39";CG_JAR_Selection();assert(contextArmor==39);CheckNPCArmorLabel("Armor: 2147483647_");
 Click(460,350);assert(!strcmp(request,"jar_property npcarmor_16777217_2147483647 105"));
 CheckNPCArmorLabel("Armor: 39");
 Click(565,328);ContextType("-1");int sent=requests;CG_JAR_Key(A_ENTER,qtrue);
 assert(requests==sent&&contextEditing==JAR_PROPERTY_ARMOR);
 Click(565,328);ContextType("2147483648");CG_JAR_Key(A_ENTER,qtrue);assert(requests==sent&&contextEditing);
 args[21]="2147483647";CG_JAR_Selection();Click(565,328);ContextType("0");CG_JAR_Key(A_KP_ENTER,qtrue);
 assert(!strcmp(request,"jar_property npcarmor_2147483647_0 105"));
 Click(565,328);ContextType("8");args[21]="2147483648";CG_JAR_Selection();assert(!contextEditing);CheckNPCArmorLabel("");
 args[21]="10";CG_JAR_Selection();Click(565,328);ContextType("9");
 args[5]="4";CG_JAR_Selection();assert(!contextEditing); // A player's armor uses a different wire command.
 args[5]="2";CG_JAR_Selection();Click(565,328);ContextType("9");args[4]="106";CG_JAR_Selection();assert(!contextEditing);
 Click(565,328);args[21]="-1";CG_JAR_Selection();assert(!contextEditing);
 sent=requests;Click(460,350);assert(requests==sent);
 args[21]="";args[22]="";CG_JAR_Key(A_ESCAPE,qtrue);
}
static void EchoOrder(const char *identity,const char *revision,const char *mode,const char *distance,const char *leader,const char *active){
 args[1]=identity;args[2]=revision;args[3]=mode;args[4]=distance;args[5]=leader;args[6]=active;CG_JAR_NPCOrder();
}
static char orderStatus[64],followDistance[80];
static int orderLinkDrawn,selectedOrders;
static void OrderFont(int x,int y,const char *text,const float *color,int font,int limit,float scale){
 if(x==574&&y==98&&!strcmp(text,"Orders"))++orderLinkDrawn;
 if(x==402&&y==148)Q_strncpyz(orderStatus,text,sizeof(orderStatus));
 if(x==406&&y==216)Q_strncpyz(followDistance,text,sizeof(followDistance));
 for(int mode=0;mode<=2;++mode){
  jarContextRect_t r=ContextOrderChoice(mode);
  if(x==(int)r.x+4&&y==(int)r.y+2&&color[1]-color[0]>.2f)selectedOrders|=1<<mode;
 }
 FontDraw(x,y,text,color,font,limit,scale);
}
static void DrawOrderFixture(void){
 orderLinkDrawn=selectedOrders=0;orderStatus[0]=followDistance[0]=0;
 imports.R_Font_DrawString=OrderFont;CG_JAR_Draw();imports.R_Font_DrawString=FontDraw;
}
static void NPCOrderMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();args[24]="";SelectNPCForTeams("110","2","");
 EchoOrder("110","1","1","48","-1","0");Click(593,104);DrawOrderFixture();assert(!orderLinkDrawn&&!contextPage);
 args[24]="1";SelectNPCForTeams("110","2","1");EchoNPCTeams("110","2","1");
 EchoOrder("111","0","0","0","-1","0");EchoOrder("110","-1","0","0","-1","0");
 EchoOrder("110","0","3","0","-1","0");EchoOrder("110","0","0","inf","-1","0");
 EchoOrder("110","0","2","24","9999","0");EchoOrder("110","0","0","0","2","0");
 DrawOrderFixture();assert(!orderLinkDrawn);
 EchoOrder("110","0","0","0","-1","");Click(540,104);assert(contextPage==CONTEXT_NPC_TEAMS_PAGE);
 Click(593,104);DrawOrderFixture();
 assert(orderLinkDrawn==1&&selectedOrders==1&&!strcmp(orderStatus,"Using native AI")&&!strcmp(followDistance,"Follow (units): Default (112)"));
 int sent=requests;Click(430,180);assert(requests==sent);Click(490,180);
 assert(!strcmp(request,"jar_property npcorder_0_1 110")&&contextOrderMode==JAR_NPC_ORDER_AUTONOMOUS);
 EchoOrder("110","1","1","0","-1","1");DrawOrderFixture();assert(selectedOrders==2&&!strcmp(orderStatus,"Holding position"));
 Click(438,220);ContextType("1a2.5");keyHeld=0;CG_JAR_Key(menuKey,qfalse);CG_JAR_MenuUp();CG_JAR_Draw();keyHeld=1;
 assert(contextEditing==CONTEXT_FOLLOW_DISTANCE&&menuPinned);
 EchoOrder("110","2","2","77.25","1","1");EchoOrder("110","1","1","0","-1","0");DrawOrderFixture();
 assert(contextOrderRevision==2&&contextFollowDistance==77.25f&&!strcmp(followDistance,"Follow (units): 12.5_"));
 Click(590,220);assert(!strcmp(request,"jar_property npcdistance_1_12.5 110")&&!contextEditing);
 cg.clientNum=0;cgs.clientinfo[1].infoValid=qtrue;Q_strncpyz(cgs.clientinfo[1].cleanname,"Partner",sizeof(cgs.clientinfo[1].cleanname));
 DrawOrderFixture();assert(!selectedOrders&&!strcmp(orderStatus,"Following Partner"));
 EchoOrder("110","2","2","77.25","1","0");DrawOrderFixture();assert(!strcmp(orderStatus,"Waiting for Partner"));
 Click(570,180);assert(!strcmp(request,"jar_property npcorder_2_2 110"));
 EchoOrder("110","3","2","0","0","1");DrawOrderFixture();assert(selectedOrders==4&&!strcmp(orderStatus,"Following you"));
 sent=requests;Click(570,180);assert(requests==sent);
 EchoOrder("110","3","2","0","0","0");DrawOrderFixture();assert(!strcmp(orderStatus,"Waiting for you"));
 EchoOrder("110","4","2","0","-1","0");DrawOrderFixture();assert(!selectedOrders&&!strcmp(orderStatus,"Follow order: no leader"));
 EchoOrder("110","5","2","4","-1","2");assert(contextOrderRevision==4);
 Click(438,220);ContextType("-1");CG_JAR_Key(A_ENTER,qtrue);assert(contextEditing&&requests==sent);
 Click(438,220);ContextType("1e100");CG_JAR_Key(A_ENTER,qtrue);assert(contextEditing&&requests==sent);
 Click(438,220);ContextType("-0");CG_JAR_Key(A_KP_ENTER,qtrue);assert(!strcmp(request,"jar_property npcdistance_4_0 110"));
 Click(438,220);SelectNPCForTeams("112","2","1");assert(!contextEditing&&!contextPage);
 EchoOrder("110","8","1","10","-1","0");DrawOrderFixture();assert(!orderLinkDrawn);
 EchoOrder("112","4294967295","1","0","-1","0");EchoOrder("112","0","0","8","-1","0");
 assert(contextOrderMode==JAR_NPC_ORDER_AUTONOMOUS&&contextOrderRevision==0);
 Click(593,104);Click(438,220);args[24]="0";SelectNPCForTeams("112","2","1");
 EchoOrder("112","1","1","4","-1","0");DrawOrderFixture();assert(!orderLinkDrawn&&!contextEditing&&!contextPage);
 args[24]="1";SelectNPCForTeams("112","4","");EchoOrder("112","1","1","4","-1","0");DrawOrderFixture();assert(!orderLinkDrawn);
 cgs.clientinfo[1].infoValid=qfalse;cgs.clientinfo[1].cleanname[0]=0;args[22]=args[23]=args[24]="";CG_JAR_Key(A_ESCAPE,qtrue);
}
static void ContextMenuCases(void){
 args[1]="81";CG_JAR_ContextDown();args[1]="64";args[2]="1";args[3]="3";args[4]="99";args[5]="1";args[6]="0";args[7]="639";args[8]="0";args[9]="0";args[10]="80.25";args[11]="0";args[12]="0";
 CG_JAR_Selection();assert(ContextField()==JAR_PROPERTY_MASS&&contextMass==80.25f);
 Click(480,328);assert(contextEditing==JAR_PROPERTY_MASS);keyHeld=0;CG_JAR_Key(81,qfalse);CG_JAR_MenuUp();CG_JAR_Draw();assert(menu&&contextEditing&&menuPinned);keyHeld=1;ContextType("1e-");int count=requests;CG_JAR_Key(A_ENTER,qtrue);assert(requests==count&&contextEditing);
 Click(480,328);ContextType("2.5.0x;0");CG_JAR_Key(A_ENTER,qtrue);
 assert(!strcmp(request,"jar_property mass_2.5 99"));
 Click(480,328);ContextType("2.5e4");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property mass_25000 99"));
 Click(480,328);ContextType("432.5");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property mass_432.5 99")&&!contextEditing&&contextMass==80.25f);
 args[10]="432.5";args[7]="1663";CG_JAR_Selection();assert(contextMass==432.5f);Click(480,55);Click(480,155);Click(410,55);assert(!strcmp(request,"jar_property gravity 99"));
 Click(440,452);assert(!strcmp(request,"jar_property property_undo 99"));
 // The identity token, rather than merely the reused slot number, cancels drafts.
 Click(480,328);ContextType("200");args[4]="100";CG_JAR_Selection();assert(!contextEditing);count=requests;CG_JAR_Key(A_ENTER,qtrue);assert(requests==count);
 // Context refreshes on the same entity do not steal a numeric/pose draft.
 Click(480,328);ContextType("200");CG_JAR_Selection();assert(contextEditing&&contextInput[0]=='2');Click(560,55);Click(450,155);assert(poseEditing&&!contextEditing);Click(410,55);Click(480,328);assert(contextEditing&&!poseEditing);
 args[5]="2";args[7]="195";args[2]="0";args[3]="0";args[11]="333";CG_JAR_Selection();assert(!contextEditing&&ContextField()==JAR_PROPERTY_HEALTH);
 Click(480,328);ContextType("2147483648");count=requests;CG_JAR_Key(A_ENTER,qtrue);assert(requests==count&&contextEditing);
 Click(480,328);ContextType("173");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property health_173 100"));CG_JAR_Draw();
 args[5]="5";args[7]="352";args[11]="0";args[12]="17";CG_JAR_Selection();assert(ContextField()==JAR_PROPERTY_QUANTITY);
 Click(480,328);ContextType("0");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property quantity_0 100"));
 Click(580,380);assert(!strcmp(request,"jar_property remove 100")); // First applicable pickup action, no actor/prop controls.
 args[7]="96";CG_JAR_Selection();count=requests;Click(480,328);assert(!contextEditing&&requests==count); // native holdable/armor: no unsupported amount editor
 args[5]="4";args[7]="195";args[11]="100";args[12]="0";CG_JAR_Selection();assert(!(contextCaps&JAR_CONTEXT_REMOVE));
 args[10]="nan";CG_JAR_Selection();assert(contextKind==JAR_CONTEXT_PLAYER&&contextMass==432.5f);args[10]="80";
 args[4]="0";CG_JAR_Selection();assert(contextIdentity==100);args[4]="100";args[7]="8192";CG_JAR_Selection();assert(contextCaps==195);
 args[1]="0";args[7]="194";args[21]="27";CG_JAR_Selection();assert((contextCaps&JAR_CONTEXT_ARMOR)&&contextArmor==27);
 assert(CompactPlayerPanel()&&ContextPartRect(JC_PANEL,0).h==278);
 assert(ContextPartRect(JC_ACTION,1).y<ContextPartRect(JC_CLOSE,0).y);
 Click(420,328);assert(!contextEditing);
 Click(512,158);assert(!contextEditing); // The gap is not an input.
 Click(420,158);ContextType("80");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property health_80 100"));
 Click(565,158);assert(contextEditing==JAR_PROPERTY_ARMOR);ContextType("33");CG_JAR_ContextDown();CG_JAR_Selection();
 assert(contextEditing==JAR_PROPERTY_ARMOR&&!strcmp(contextInput,"33"));Click(460,216);assert(!strcmp(request,"jar_property armor_33 100"));
 count=requests;Click(410,380);assert(requests==count); // Self Freeze is unavailable.
 args[1]="1";args[4]="101";args[7]="195";CG_JAR_Selection();
 assert(ContextPartRect(JC_PANEL,0).h==322);
 assert(!ContextPartHit(JC_CLOSE,0));
 const int actorCaps=contextCaps;
 contextCaps|=JAR_CONTEXT_TRANSFORM;assert(!CompactPlayerPanel()&&PropertyTop()==322);
 contextPage=1;assert(CompactPlayerPanel()&&ContextPartRect(JC_ACTION,0).y>=252);
 contextPage=0;contextCaps=actorCaps;
 assert(ContextPartRect(JC_ACTION,10).y+ContextPartRect(JC_ACTION,10).h<ContextPartRect(JC_UNDO,0).y);
 Click(565,158);ContextType("41");CG_JAR_Key(A_ENTER,qtrue);assert(!strcmp(request,"jar_property armor_41 101"));
 Click(565,158);ContextType("99");args[21]="";CG_JAR_Selection();assert(!contextEditing&&!(contextCaps&JAR_CONTEXT_ARMOR));
 args[1]="-1";args[2]=args[3]=args[4]=args[5]=args[6]=args[7]=args[8]=args[9]=args[10]=args[11]=args[12]="0";
 CG_JAR_Selection();assert(selectedEntity==-1&&!contextIdentity&&!ContextField());count=requests;Click(480,328);assert(requests==count);
 CG_JAR_Key(A_ESCAPE,qtrue);assert(!strcmp(request,"jar_select close"));
 puts("MP context UI: type-specific actions, valid numeric input, server-confirmed values, token commands, stale-draft cancellation and close passed.");
}
