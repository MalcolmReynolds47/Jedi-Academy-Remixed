// SPDX-License-Identifier: GPL-2.0-only
// Only a managed worker's verified sleep/resume path exchanges these
// records. Journal bytes, ordinary saves and manual loads stay unchanged.
typedef char jarBuilderFits[(sizeof(jarAwayBuilder_t)<=JAR_SLEEP_EDITOR_BYTES)?1:-1];

static int SleepingEntity(const jarSleepSlot_t* slot){
 const int n=slot->number;
 return n>=MAX_CLIENTS&&n<level.num_entities&&g_entities[n].inuse&&
        slot->epoch==controllerEntityEpoch[n]&&objects[n].owner==MAX_CLIENTS+1?n:0;
}

static unsigned SleepPropertyRevision(int n,int field){
 const jarObject_t* o=&objects[n];
 if(field==JAR_PROPERTY_NPC_TEAM||field==JAR_PROPERTY_NPC_TARGET_TEAM)
  return o->npcTeamRevision[field==JAR_PROPERTY_NPC_TARGET_TEAM];
 if(field==JAR_PROPERTY_NPC_DISTANCE)return o->npcOrderDistanceRevision;
 if(field==JAR_PROPERTY_NPC_ORDER)return o->npcOrderModeRevision;
 if(field==JAR_PROPERTY_ARMOR)return o->npcArmorRevision;
 return o->propertyRevision;
}

static void CaptureClaim(jarSleepClaim_t* claim,int n){
 const jarObject_t* o=&objects[n];
 if(o->awayBuilder){
  claim->builder=o->awayBuilder;
  claim->creation=o->order;
 }
 if(o->thrustMounted&&thrustCreation[n].awayBuilder&&thrustCreation[n].order){
  claim->mountBuilder=thrustCreation[n].awayBuilder;
  claim->mountOrder=thrustCreation[n].order;
 }
}

static qboolean CaptureBuilders(void){
 int nodes[MAX_GENTITIES]={0};
 for(int i=0;i<sleepState.journal.nodes;++i){
  int n=SleepingEntity(&sleepNodes[i]);
  if(!n)return qfalse;
  nodes[n]=i+1;
  CaptureClaim(&sleepState.nodes[i],n);
 }
 for(int i=0;i<sleepState.journal.links;++i){
  int n=SleepingEntity(&sleepLinks[i]);
  if(!n)return qfalse;
  CaptureClaim(&sleepState.links[i],n);
 }
 for(int i=0;i<JAR_SLEEP_BUILDERS;++i){
  jarAwayBuilder_t keep=awayBuilders[i];
  if(!keep.id)continue;
  // Only a valid Undo against a journalled object can be rebased. Never
  // carry a player slot, a live control link or a stale entity address.
  jarPropertyUndo_t* u=&keep.property;
  int n=u->entity;
  if(!u->field||n<MAX_CLIENTS||n>=MAX_GENTITIES||!nodes[n]||
     u->field==JAR_PROPERTY_DISTANCE_LINK||u->previousOrderLeader||
     !u->identity||u->identity!=objects[n].contextIdentity||
     u->revision!=SleepPropertyRevision(n,u->field)||
     (u->field==JAR_PROPERTY_TRANSFORM&&u->poseRevision!=objects[n].poseRevision)){
   memset(u,0,sizeof(*u));
  }else{
   u->entity=nodes[n];
   u->identity=u->revision=u->poseRevision=0;
  }
  n=keep.poseEntity;
  keep.poseEntity=n>=MAX_CLIENTS&&n<MAX_GENTITIES&&nodes[n]&&
      keep.poseIdentity==PhysicsIdentity(n)&&keep.poseRevision==objects[n].poseRevision?nodes[n]:0;
  keep.poseIdentity=keep.poseRevision=0;
  sleepState.builders[i]=keep.id;
  memcpy(sleepState.editor[i],&keep,sizeof(keep));
 }
 return qtrue;
}

static void ResumeClaim(const jarSleepClaim_t* claim,int n){
 if(!n)return;
 if(claim->builder>0&&claim->creation){
  objects[n].awayBuilder=claim->builder;
  objects[n].order=claim->creation;
  if(order<claim->creation)order=claim->creation;
 }
 if(claim->mountBuilder>0&&claim->mountOrder&&objects[n].thrustMounted){
  thrustCreation[n].awayBuilder=claim->mountBuilder;
  thrustCreation[n].owner=MAX_CLIENTS+1;
  thrustCreation[n].order=claim->mountOrder;
  if(order<claim->mountOrder)order=claim->mountOrder;
 }
}

static int ResumedNode(int index){
 return index>0&&index<=sleepState.journal.nodes?SleepingEntity(&sleepNodes[index-1]):0;
}

static void ResumeEditors(const jarSleepState_t* saved){
 for(int i=0;i<JAR_SLEEP_BUILDERS;++i){
  if(!saved->builders[i])continue;
  jarAwayBuilder_t* b=&awayBuilders[i];
  memcpy(b,saved->editor[i],sizeof(*b));
  b->id=saved->builders[i];
  jarPropertyUndo_t* u=&b->property;
  int n=ResumedNode(u->entity);
  if(n){
   u->entity=n;
   u->identity=ContextIdentity(n);
   u->revision=SleepPropertyRevision(n,u->field);
   u->poseRevision=objects[n].poseRevision;
  }else memset(u,0,sizeof(*u));
  b->poseEntity=ResumedNode(b->poseEntity);
  if(b->poseEntity){
   b->poseIdentity=PhysicsIdentity(b->poseEntity);
   b->poseRevision=objects[b->poseEntity].poseRevision;
  }
 }
}

// Invoked in-process only, with the manager's local mapping locked. All
// entity remapping is complete before the worker starts accepting players.
Q_EXPORT int QDECL JAR_MP_SleepBuilders(jarSleepState_t* saved,unsigned bytes,int restore){
 if(!saved||bytes!=sizeof(*saved)||!sleepState.journal.generation)return 0;
 if(!restore){
  memcpy(saved,&sleepState,sizeof(*saved));
  return 1;
 }
 if(!JAR_SameSleepJournal(&sleepState.journal,&saved->journal))return -1;
 for(int i=0;i<saved->journal.nodes;++i)
  ResumeClaim(&saved->nodes[i],SleepingEntity(&sleepNodes[i]));
 for(int i=0;i<saved->journal.links;++i)
  ResumeClaim(&saved->links[i],SleepingEntity(&sleepLinks[i]));
 ResumeEditors(saved);
 return 1;
}
