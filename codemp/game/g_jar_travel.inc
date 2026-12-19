// SPDX-License-Identifier: GPL-2.0-only
// One map's suspended builder state. No entity or grip crosses a world
// boundary. The manager only supplies a live, session-local numeric key.
typedef struct {
 int id, tool, output, reverse;
 float slack, force, rotation;
 jarPropertyUndo_t property;
 int poseEntity, poseFrame;
 unsigned poseIdentity, poseRevision;
} jarAwayBuilder_t;

#include "../qcommon/jar_sleep_state.h"
static jarAwayBuilder_t awayBuilders[JAR_SLEEP_BUILDERS];
typedef struct { int number; unsigned epoch; } jarSleepSlot_t;
static jarSleepSlot_t sleepNodes[MAX_GENTITIES],sleepLinks[JAR_MP_ATTACHMENT_LIMIT];
static jarSleepState_t sleepState;
static qboolean capturingBuilders;
static qboolean CaptureBuilders(void);
static void RememberSlot(jarSleepSlot_t* slot,int n){
 slot->number=n;
 slot->epoch=controllerEntityEpoch[n];
}
static int travelDeparture[MAX_CLIENTS];
static void SettingsDefaults(jarPlayer_t*);
static void SettingsEcho(gentity_t*);

static void BuilderLeave(int client,int id){
 jarPlayer_t* p=&players[client];
 SettingsDefaults(p);
 for(unsigned i=0;i<sizeof(awayBuilders)/sizeof(awayBuilders[0]);++i){
  jarAwayBuilder_t* b=&awayBuilders[i];
  if(b->id)continue;
  b->id=id;
  b->tool=p->tool;b->output=p->linkOutput;b->reverse=p->thrustReverse;
  b->slack=p->ropeSlack;b->force=p->thrustForce;b->rotation=p->rotationStep;
  b->property=p->propertyUndo;
  b->poseEntity=p->poseUndoEntity;b->poseFrame=p->poseUndoFrame;
  b->poseIdentity=p->poseUndoIdentity;b->poseRevision=p->poseUndoRevision;
  travelDeparture[client]=id;
  return;
 }
}

static void BuilderRestore(int client,int id,qboolean blocked){
 jarPlayer_t* p=&players[client];
 p->noTools=blocked;
 for(unsigned i=0;i<sizeof(awayBuilders)/sizeof(awayBuilders[0]);++i){
  jarAwayBuilder_t* b=&awayBuilders[i];
  if(b->id!=id)continue;
  p->tool=b->tool;p->linkOutput=b->output;p->thrustReverse=b->reverse;
  p->ropeSlack=b->slack;p->thrustForce=b->force;p->rotationStep=b->rotation;
  p->settingsInitialized=qtrue;
  p->propertyUndo=b->property;
  p->poseUndoEntity=b->poseEntity;p->poseUndoFrame=b->poseFrame;
  p->poseUndoIdentity=b->poseIdentity;p->poseUndoRevision=b->poseRevision;
  b->id=0;
  break;
 }
 for(int n=MAX_CLIENTS;n<level.num_entities;++n){
  jarObject_t* o=&objects[n];
  if(!g_entities[n].inuse)continue;
  if(o->awayBuilder==id){
   o->awayBuilder=0;
   if(o->owner==MAX_CLIENTS+1){
    o->owner=client+1;
    if(JAR_MP_PortalGunEndpoint(&g_entities[n].s))
     portalGunSlots[client][g_entities[n].s.bolt2==JAR_MP_PORTALGUN_ORANGE]=n;
   }
  }
  if(thrustCreation[n].awayBuilder==id){
   thrustCreation[n].awayBuilder=0;
   if(thrustCreation[n].order&&thrustCreation[n].owner==MAX_CLIENTS+1&&o->thrustMounted){
    thrustCreation[n].owner=client+1;
    if(o->thrustBy==MAX_CLIENTS+1)o->thrustBy=client+1;
   }
  }
 }
 spawnStatsDirty=qtrue;
 GelRefreshPermissions();
 SettingsEcho(&g_entities[client]);
}

// A player who leaves the server in another world must also lose the old
// claim here. Keep every occupied assembly under the usual cleanup policy.
static void BuilderForget(int id){
 byte remove[MAX_GENTITIES]={0};
 for(unsigned i=0;i<sizeof(awayBuilders)/sizeof(awayBuilders[0]);++i)
  if(awayBuilders[i].id==id)awayBuilders[i].id=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n){
  jarObject_t* o=&objects[n];
  if(thrustCreation[n].awayBuilder==id){
   thrustCreation[n].awayBuilder=0;
   if(thrustCreation[n].owner==MAX_CLIENTS+1)thrustCreation[n].order=0;
  }
  if(o->awayBuilder!=id)continue;
  if(cleanupDisconnect.integer&&o->owner==MAX_CLIENTS+1&&g_entities[n].inuse)
   remove[n]=!CopyBusyExcept(MAX_CLIENTS+1,o->order,-1);
  if(!remove[n])o->awayBuilder=0;
 }
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)
  if(remove[n]&&objects[n].awayBuilder==id&&g_entities[n].inuse)G_FreeEntity(&g_entities[n]);
}

// Only called by the server console interface, never the user command path.
static void BuilderEvent(void){
 char action[16],clientText[16],idText[16],blocked[4];
 if(trap->Argc()!=5)return;
 trap->Argv(1,action,sizeof(action));trap->Argv(2,clientText,sizeof(clientText));
 trap->Argv(3,idText,sizeof(idText));trap->Argv(4,blocked,sizeof(blocked));
 int client=atoi(clientText),id=atoi(idText);
 if(id<=0||client<0||client>=MAX_CLIENTS)return;
 if(!strcmp(action,"forget")){BuilderForget(id);return;}
 if(!g_entities[client].inuse||!g_entities[client].client)return;
 if(!strcmp(action,"leave"))BuilderLeave(client,id);
 else if(!strcmp(action,"return"))BuilderRestore(client,id,blocked[0]=='1'?qtrue:qfalse);
}
