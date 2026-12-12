// Server-confirmed selection details and typed property input. GPL-2.0-only.
#include "../game/jar_mp_npc_loadout.h"
#include "../game/teams.h"
enum { CONTEXT_NPC_TEAMS_PAGE = 3, CONTEXT_NPC_ORDERS_PAGE };
static int contextOrderSuspended;
static int contextOrderMode = -1, contextOrderLeader = -1, contextOrderActive;
static unsigned contextOrderRevision, contextDistanceExpected;
static float contextFollowDistance;
static int contextNPCTeam = -1, contextNPCTarget = -1;
static int contextWeapon;
enum { CONTEXT_NPC_AMMO = 106, CONTEXT_FOLLOW_DISTANCE };
static int contextManualSupply = -1;
static int contextAmmo, contextAmmoExpected;
static int contextFireMode = -1; // Older servers only report the weapon.

static const char*contextKinds[]={"No selection","Prop","NPC","Vehicle","Player","Pickup","Entity"};
static int contextOwner,discardDraftUntil,contextRiders=-1;
static unsigned contextIdentity,contextCatalog;
static int contextKind,contextCaps,contextFrozen,contextGravity,contextHealth,contextArmor,contextQuantity;
static int contextActorGravity,contextActorFriction;
static int contextArmorExpected;
static float contextMass;
static char contextInput[JAR_MUSIC_CUE_SIZE];
static int contextPage,contextControllerKind;static jarControllerState_t contextController;
#include "../../shared/qcommon/jar_context_menu.h"
static qboolean ControllerInputKey(int key);
static void MenuClose(void);
static void MenuStatus(const char*message);
static void ContextProperty(const char*action);
#include "cg_jar_transform.inc"
static void ContextClearNPCTeams(void) {
 contextNPCTeam = contextNPCTarget = -1;
 if (contextPage == CONTEXT_NPC_TEAMS_PAGE) contextPage = 0;
}
static void ContextClearNPCOrder(void) {
 contextOrderMode = contextOrderLeader = -1;
 if (contextEditing == CONTEXT_FOLLOW_DISTANCE) contextEditing = 0;
 if (contextPage == CONTEXT_NPC_ORDERS_PAGE) contextPage = 0;
}
static void ContextClear(void){discardDraftUntil=contextOwner=0;ContextClearNPCOrder();ContextClearNPCTeams();contextIdentity=contextCatalog=0;contextWeapon=WP_NONE;contextManualSupply=contextFireMode=-1;contextKind=contextCaps=contextEditing=contextTransformPage=contextPage=contextControllerKind=0;}
static int ContextField(void){return contextCaps&JAR_CONTEXT_MASS?JAR_PROPERTY_MASS:contextCaps&JAR_CONTEXT_HEALTH?JAR_PROPERTY_HEALTH:contextCaps&JAR_CONTEXT_QUANTITY?JAR_PROPERTY_QUANTITY:0;}
void CG_JAR_Selection(void){
 int entity,frame,frames,kind,caps,frozen,gravity,health,quantity;unsigned identity,catalog;float mass;
 if(!SelectionNumber(CG_Argv(1),-1,ENTITYNUM_WORLD-1,&entity)||!SelectionNumber(CG_Argv(2),0,65535,&frame)||
  !SelectionNumber(CG_Argv(3),0,65536,&frames)||(frames&&frame>=frames)||!JAR_MP_ParseId(CG_Argv(4),&identity)||
  !SelectionNumber(CG_Argv(5),0,JAR_CONTEXT_OTHER,&kind)||!JAR_MP_ParseId(CG_Argv(6),&catalog)||
  !SelectionNumber(CG_Argv(7),0,8191,&caps)||!SelectionNumber(CG_Argv(8),0,1,&frozen)||!SelectionNumber(CG_Argv(9),0,1,&gravity)||
  !JAR_ParseInt(CG_Argv(11),&health)||!JAR_ParseInt(CG_Argv(12),&quantity))return;
 if(!JAR_ParseFloat(CG_Argv(10),&mass)||mass<0)return;
 float transform[6];for(int i=0;i<6;++i)if(!JAR_ParseFloat(CG_Argv(13+i),&transform[i]))return;
 int actorGravity=-1,actorFriction=-1,armor=0;
 // Older servers end after the transform. Preserve their selection reply.
 if((kind==JAR_CONTEXT_PLAYER||kind==JAR_CONTEXT_NPC)&&
    SelectionNumber(CG_Argv(19),-1,JAR_MP_ACTOR_MOVEMENT_MAX,&actorGravity)&&
    SelectionNumber(CG_Argv(20),-1,JAR_MP_ACTOR_MOVEMENT_MAX,&actorFriction))caps|=JAR_CONTEXT_MOVEMENT;
 if((kind==JAR_CONTEXT_PLAYER||kind==JAR_CONTEXT_NPC)&&
    SelectionNumber(CG_Argv(21),0,kind==JAR_CONTEXT_PLAYER?SHRT_MAX:INT_MAX,&armor))caps|=JAR_CONTEXT_ARMOR;
 int loadout;
 if(kind==JAR_CONTEXT_NPC&&SelectionNumber(CG_Argv(22),1,1,&loadout))caps|=JAR_CONTEXT_LOADOUT;
 int teamsAllowed;
 if(kind==JAR_CONTEXT_NPC&&SelectionNumber(CG_Argv(23),1,1,&teamsAllowed))caps|=JAR_CONTEXT_NPC_TEAMS;
 int orderAllowed;
 if(kind==JAR_CONTEXT_NPC&&SelectionNumber(CG_Argv(24),1,1,&orderAllowed))caps|=JAR_CONTEXT_NPC_ORDER;
 if((entity>=0&&(!identity||!kind))||(entity<0&&(identity||kind||caps)))return;
 if(!(caps&JAR_CONTEXT_NPC_ORDER)||selectedEntity!=entity||contextIdentity!=identity)ContextClearNPCOrder();
 if(!(caps&JAR_CONTEXT_NPC_TEAMS)||selectedEntity!=entity||contextIdentity!=identity)ContextClearNPCTeams();
 if(selectedEntity!=entity||contextIdentity!=identity){poseEditing=qfalse;contextWeapon=WP_NONE;contextManualSupply=contextFireMode=-1;contextEditing=contextTransformPage=contextPage=contextControllerKind=0;}
 if(contextEditing==JAR_PROPERTY_ARMOR&&kind!=contextKind)contextEditing=0;
 if(selectedEntity!=entity||contextIdentity!=identity)discardDraftUntil=0;
 int policy;
 contextOwner=SelectionNumber(CG_Argv(25),0,2,&policy)?policy:0;
 if(SelectionNumber(CG_Argv(26),0,1,&policy))serverTools=policy;
 contextRiders=SelectionNumber(CG_Argv(27),0,MAX_CLIENTS,&policy)?policy:-1;
 selectedEntity=entity;poseFrame=frame;poseFrames=frames;contextIdentity=identity;contextCatalog=catalog;
 contextKind=kind;contextCaps=caps;contextFrozen=frozen;contextGravity=gravity;contextMass=mass;contextHealth=health;contextArmor=armor;contextQuantity=quantity;
 contextActorGravity=actorGravity;contextActorFriction=actorFriction;
 memcpy(contextTransform,transform,sizeof(transform));
 if(!contextEditing&&!contextTransformPage)ContextTransformReload();
 if(!(caps&JAR_CONTEXT_TRANSFORM)&&contextEditing>=100&&contextEditing<106)contextEditing=0;
 if(!(caps&JAR_CONTEXT_CONTROLLER))contextControllerKind=0;
 if(!(caps&JAR_CONTEXT_LOADOUT)){
  contextWeapon=WP_NONE;contextManualSupply=contextFireMode=-1;
  if(contextEditing==CONTEXT_NPC_AMMO)contextEditing=0;
  if(contextPage==2&&!poseFrames)contextPage=0;
 }
 if(!(caps&(JAR_CONTEXT_CONTROLLER|JAR_CONTEXT_MOVEMENT))&&contextEditing>=200)contextEditing=0;
 if(contextEditing&&contextEditing<100&&contextEditing!=ContextField()&&
    !(contextEditing==JAR_PROPERTY_ARMOR&&(caps&JAR_CONTEXT_ARMOR)))contextEditing=0;
}
void CG_JAR_NPCTeams(void) {
 unsigned identity;
 int team, target;
 if (!(contextCaps & JAR_CONTEXT_NPC_TEAMS) || !JAR_MP_ParseId(CG_Argv(1), &identity) || identity != contextIdentity ||
     !SelectionNumber(CG_Argv(2), NPCTEAM_FREE, NPCTEAM_NUM_TEAMS - 1, &team) ||
     !SelectionNumber(CG_Argv(3), NPCTEAM_FREE, NPCTEAM_NUM_TEAMS - 1, &target)) return;
 contextNPCTeam = team;
 contextNPCTarget = target;
}
void CG_JAR_NPCOrder(void) {
 unsigned identity, revision;
 int mode, leader;
 float distance;
 if (!(contextCaps & JAR_CONTEXT_NPC_ORDER) || !JAR_MP_ParseId(CG_Argv(1), &identity) || identity != contextIdentity ||
     !JAR_MP_ParseId(CG_Argv(2), &revision) || !SelectionNumber(CG_Argv(3), JAR_NPC_ORDER_AUTONOMOUS, JAR_NPC_ORDER_FOLLOW, &mode) ||
     !JAR_ParseFloat(CG_Argv(4), &distance) || distance < 0 ||
     !SelectionNumber(CG_Argv(5), -1, MAX_CLIENTS - 1, &leader) || (mode != JAR_NPC_ORDER_FOLLOW && leader != -1)) return;
 int active = leader >= 0;
 if (*CG_Argv(6) && !SelectionNumber(CG_Argv(6), 0, 1, &active)) return;
 if (contextOrderMode >= 0 && revision - contextOrderRevision > UINT_MAX / 2) return;
 contextOrderRevision = revision;
 contextOrderMode = mode;
 contextOrderLeader = leader;
 contextOrderActive = active;
 int eligible;
 contextOrderSuspended=SelectionNumber(CG_Argv(7),0,1,&eligible)&&!eligible&&mode!=JAR_NPC_ORDER_AUTONOMOUS;
 contextFollowDistance = distance;
}
void CG_JAR_NPCLoadout(void){
 unsigned identity;
 int weapon, mode = -1, manual = -1, ammo = 0;
 if (!(contextCaps & JAR_CONTEXT_LOADOUT) || !JAR_MP_ParseId(CG_Argv(1), &identity) || identity != contextIdentity ||
     !JAR_ParseInt(CG_Argv(2), &weapon) || JAR_MP_NPCWeaponIndex(weapon) < 0) return;
 const char *field = CG_Argv(3);
 if (*field && !SelectionNumber(field, JAR_NPC_FIRE_NATIVE, JAR_NPC_FIRE_ALTERNATE, &mode)) return;
 if (*CG_Argv(4) || *CG_Argv(5)) {
  if (mode < 0 || !SelectionNumber(CG_Argv(4), 0, 1, &manual) ||
      !SelectionNumber(CG_Argv(5), -1, INT_MAX, &ammo)) return;
 }
 if (contextEditing == CONTEXT_NPC_AMMO && (contextWeapon != weapon || manual < 0)) contextEditing = 0;
 contextWeapon = weapon;
 contextFireMode = mode;
 contextManualSupply = manual;
 contextAmmo = ammo;
}
static void ContextProperty(const char*action){if(selectedEntity>=0&&contextIdentity){char command[192];Com_sprintf(command,sizeof(command),"jar_property %s %u",action,contextIdentity);trap->SendClientCommand(command);}}
static void ContextAmmoApply(void) {
 int amount;
 if (contextEditing != CONTEXT_NPC_AMMO || contextManualSupply < 0) return;
 if (!SelectionNumber(contextInput, -1, INT_MAX, &amount)) {
  MenuStatus("Enter -1 for unlimited ammo, or a nonnegative whole number.");
  return;
 }
 ContextProperty(va("npcammo_%d_%d_%d", contextWeapon, contextAmmoExpected, amount));
 contextEditing = 0;
}
static void ContextDistanceApply(void) {
 float distance;
 if (contextEditing != CONTEXT_FOLLOW_DISTANCE || contextOrderMode < 0) return;
 if (!JAR_ParseFloat(contextInput, &distance) || distance < 0) {
  MenuStatus("Enter a nonnegative follow distance.");
  return;
 }
 ContextProperty(va("npcdistance_%u_%.9g", contextDistanceExpected, distance == 0 ? 0.f : distance));
 contextEditing = 0;
}
static qboolean ContextInputKey(int key){
 if(contextEditing>=200)return ControllerInputKey(key);
 if(!contextEditing)return qfalse;
 if(key&K_CHAR_FLAG){
  JAR_NumberAppend(contextInput,sizeof(contextInput),key&~K_CHAR_FLAG,contextEditing==JAR_PROPERTY_MASS||contextEditing==CONTEXT_FOLLOW_DISTANCE||(contextEditing>=100&&contextEditing<106));
  return qtrue;
 }
 if(key==A_BACKSPACE){size_t len=strlen(contextInput);if(len)contextInput[len-1]=0;return qtrue;}
 if(key==A_ENTER||key==A_KP_ENTER){
  if(contextEditing==CONTEXT_NPC_AMMO){ContextAmmoApply();return qtrue;}
  if(contextEditing==CONTEXT_FOLLOW_DISTANCE){ContextDistanceApply();return qtrue;}
  if(contextEditing>=100){ContextTransformCommit();return qtrue;}
  char action[48];
  if(contextEditing==JAR_PROPERTY_MASS){
   float value;
   if(!JAR_ParseFloat(contextInput,&value)){MenuStatus("Enter a valid number for mass.");return qtrue;}
   Com_sprintf(action,sizeof(action),"mass_%.9g",value);
  }else if(contextEditing==JAR_PROPERTY_ARMOR&&contextKind==JAR_CONTEXT_NPC){
   int value;
   if(!SelectionNumber(contextInput,0,INT_MAX,&value)){MenuStatus("Enter a nonnegative whole number for armor.");return qtrue;}
   Com_sprintf(action,sizeof(action),"npcarmor_%d_%d",contextArmorExpected,value);
  }else{
   int value;
   if(!JAR_ParseInt(contextInput,&value)){MenuStatus("Enter a valid whole number.");return qtrue;}
   const char*field=contextEditing==JAR_PROPERTY_ARMOR?"armor":contextEditing==JAR_PROPERTY_HEALTH?"health":"quantity";
   Com_sprintf(action,sizeof(action),"%s_%d",field,value);
  }
  ContextProperty(action);contextEditing=0;return qtrue;
 }
 return qfalse;
}
#include "cg_jar_context_panel.inc"
