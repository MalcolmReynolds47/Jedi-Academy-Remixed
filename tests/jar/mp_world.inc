// Exercise the production file format and engine filesystem/console boundary.
typedef struct {char path[MAX_QPATH];byte *data;int size,capacity;} testWorldFile_t;
static testWorldFile_t worldFiles[32];static int worldFileCount,worldOpens,worldCloses,worldWrites,worldWriteFail,worldShortRead,worldArgs=2;
static unsigned worldChecksum=777;static char worldMessage[512];
static void WorldTestClearFiles(void){
 for(int i=0;i<worldFileCount;++i)free(worldFiles[i].data);
 memset(worldFiles,0,sizeof(worldFiles));worldFileCount=0;
}
static int WorldTestOpen(const char*path,fileHandle_t*out,fsMode_t mode){
 if(strncmp(path,"jar/worlds/",11))return Open(path,out,mode);++worldOpens;
 int i;for(i=0;i<worldFileCount;++i)if(!strcmp(path,worldFiles[i].path))break;
 if(i==worldFileCount){if(mode==FS_READ){*out=0;return -1;}assert(i<32);Q_strncpyz(worldFiles[i].path,path,MAX_QPATH);++worldFileCount;}
 *out=i+10;if(mode==FS_WRITE){worldFiles[i].size=0;return 0;}return worldFiles[i].size;
}
static int WorldTestRead(void*data,int size,fileHandle_t f){if(f==1)return Read(data,size,f);assert(f>=10&&f<10+worldFileCount);testWorldFile_t*file=&worldFiles[f-10];assert(size<=file->size);if(worldShortRead)--size;memcpy(data,file->data,size);return size;}
static int WorldTestWrite(const void*data,int size,fileHandle_t f){
 assert(f>=10 && f<10+worldFileCount && size>=0 && size<=WORLD_BYTES);
 ++worldWrites;if(worldWriteFail)size/=2;
 testWorldFile_t*file=&worldFiles[f-10];
 if(size>file->capacity){
  byte *replacement=(byte*)realloc(file->data,(size_t)size);
  if(!replacement)return 0;
  file->data=replacement;file->capacity=size;
 }
 if(size)memcpy(file->data,data,(size_t)size);
 file->size=size;return size;
}
static void WorldTestClose(fileHandle_t f){if(f>=10)++worldCloses;else Close(f);}
static void WorldTestCvar(const char*key,char*out,int size){
 if(!strcmp(key,"sv_jarMapBottom")){Q_strncpyz(out,"-65536",size);return;}
 assert(!strcmp(key,"sv_mapChecksum"));snprintf(out,size,"%d",(int)worldChecksum);
}
static int WorldTestArgc(void){return worldArgs;}
static void WorldTestPrint(const char*fmt,...){va_list args;va_start(args,fmt);vsnprintf(worldMessage,sizeof(worldMessage),fmt,args);va_end(args);}
static void WorldFixture(void){ActorFixture();Q_strncpyz(level.mapname,"maps/mp/ffa3.bsp",sizeof(level.mapname));worldWriteFail=worldShortRead=0;worldChecksum=777;}
static void WorldTestHash(byte*data,int size){int at=size-4;unsigned hash=WorldHash(data,at);WorldPut(data,&at,hash);}
// Construct authentic pre-armor layouts for the format-specific offset and checksum tests below.
static qboolean WorldTestCaptureLegacy(jarWorld_t *world){
 if(!WorldCapture(world))return qfalse;
 for(int i=0;i<world->copy.count;++i)world->copy.node[i].npcArmor=0;
 return qtrue;
}
static void SleepBuilderCases(void){
 static jarSleepState_t saved;
 WorldTestClearFiles();
 WorldFixture();
 gentity_t* prop=CopySpawn(1,0,100);
 gentity_t* npc=CopySpawn(2,1,240);
 CopyReady(npc);
 const int original=prop->s.number;
 CopyLink(0,original,npc->s.number);
 // A second builder mounts a thruster on the first builder's prop.
 jarObject_t* host=&objects[original];
 host->thruster=host->thrustMounted=1;
 host->thrustForce=5000;
 host->thrustBy=2;
 VectorSet(host->thrustAxis,0,0,1);
 thrustCreation[original].owner=2;
 thrustCreation[original].order=++order;
 SettingsDefaults(&players[0]);
 players[0].rotationStep=27;
 SettingsDefaults(&players[1]);
 players[1].rotationStep=42;
 BuilderLeave(0,17);
 JAR_MP_Disconnect(0);
 BuilderLeave(1,21);
 JAR_MP_Disconnect(1);
 assert(CopyCount(MAX_CLIENTS)==3);
 capturingBuilders=qtrue;
 assert(WorldSave("travel"));
 capturingBuilders=qfalse;
 assert(JAR_MP_SleepBuilders(&saved,sizeof(saved),0)==1);
 assert(saved.journal.nodes==2&&saved.journal.links==1);
 assert(WorldClear());

 WorldFixture();
 // Deliberately reuse the old prop slot for an unrelated map entity.
 gentity_t* authored=G_Spawn();
 assert(authored->s.number==original);
 worldResuming=qtrue;
 assert(WorldLoad("travel"));
 worldResuming=qfalse;
 int model=-1,actor=-1,rope=-1;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n){
  if(!g_entities[n].inuse||objects[n].owner!=MAX_CLIENTS+1)continue;
  if(g_entities[n].s.generic1==251)rope=n;
  else if(g_entities[n].client)actor=n;
  else model=n;
 }
 assert(model>original&&actor>original&&rope>original);
 CopyReady(&g_entities[actor]);
 ++saved.journal.generation;
 assert(JAR_MP_SleepBuilders(&saved,sizeof(saved),1)==-1);
 --saved.journal.generation;
 assert(!objects[model].awayBuilder&&!objects[actor].awayBuilder&&!objects[rope].awayBuilder);
 assert(JAR_MP_SleepBuilders(&saved,sizeof(saved),1)==1);
 // The first builder now occupies the second slot and vice versa.
 BuilderRestore(1,17,qtrue);
 BuilderRestore(0,21,qfalse);
 assert(players[0].rotationStep==42&&!players[0].noTools);
 assert(players[1].rotationStep==27&&players[1].noTools);
 assert(objects[model].owner==2&&objects[actor].owner==1&&objects[rope].owner==2);
 assert(objects[model].thrustMounted&&objects[model].thrustBy==1&&thrustCreation[model].owner==1);
 assert(!objects[original].owner&&!objects[original].awayBuilder&&authored->inuse);
 Undo(&g_entities[0],qfalse);
 assert(!objects[model].thrustMounted&&CopyCount(0)==1&&CopyCount(1)==2);
 Undo(&g_entities[1],qfalse);
 assert(!g_entities[rope].inuse&&g_entities[model].inuse&&g_entities[actor].inuse);
 Undo(&g_entities[0],qfalse);
 assert(!g_entities[actor].inuse&&g_entities[model].inuse);
 Undo(&g_entities[1],qfalse);
 assert(!g_entities[model].inuse&&authored->inuse);
 assert(WorldClear());
 puts("MP hibernation retained separate prop, NPC, rope and thruster ownership with reassigned entity and player slots.");
}

static void SleepAssemblyCases(void){
 static jarSleepState_t saved;
 WorldTestClearFiles();
 WorldFixture();
 gentity_t* first=CopySpawn(1,0,100);
 gentity_t* second=CopySpawn(1,0,170);
 CopyLink(0,first->s.number,second->s.number);
 CopyAssembly(&g_entities[0],first->s.number);
 assert(copies[0].count==2&&copies[0].ropes==1);
 aimed=ENTITYNUM_WORLD;
 PasteAssembly(&g_entities[0]);
 assert(CopyCount(0)==6);
 const unsigned group=objects[players[0].selected].order;
 BuilderLeave(0,41);
 JAR_MP_Disconnect(0);
 assert(!copies[0].count&&CopyCount(MAX_CLIENTS)==6);
 capturingBuilders=qtrue;
 assert(WorldSave("assembly"));
 capturingBuilders=qfalse;
 assert(JAR_MP_SleepBuilders(&saved,sizeof(saved),0)==1);
 assert(saved.journal.nodes==4&&saved.journal.links==2);
 assert(WorldClear());

 WorldFixture();
 worldResuming=qtrue;
 assert(WorldLoad("assembly"));
 worldResuming=qfalse;
 assert(JAR_MP_SleepBuilders(&saved,sizeof(saved),1)==1);
 BuilderRestore(1,41,qfalse);
 assert(CopyCount(1)==6&&CopyCount(0)==0&&copies[1].count==0);
 int pasted=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)
  if(objects[n].owner==2&&objects[n].order==group)++pasted;
 assert(pasted==3);
 Undo(&g_entities[1],qfalse);
 assert(CopyCount(1)==3);
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)
  if(objects[n].owner==2)assert(objects[n].order<group);
 Undo(&g_entities[1],qfalse);
 assert(CopyCount(1)==2);
 assert(WorldClear());
 puts("MP hibernation retained grouped Duplicate Undo independently from the original rope and props.");
}

static void WorldCases(void){
 assert(atexit(WorldTestClearFiles)==0);
 imports.FS_Open=WorldTestOpen;imports.FS_Read=WorldTestRead;imports.FS_Write=WorldTestWrite;imports.FS_Close=WorldTestClose;imports.Print=WorldTestPrint;imports.Cvar_VariableStringBuffer=WorldTestCvar;imports.Argc=WorldTestArgc;
 WorldFixture();worldChecksum=0x85fcb9a9u;assert(WorldChecksum()==worldChecksum);
 Q_strncpyz(level.mapname,"maps/gm_construct.bsp",sizeof(level.mapname));
 assert(WorldChecksum()==0x7ee6cc66u);worldChecksum=0x85fcb9a8u;assert(WorldChecksum()==worldChecksum);
 WorldFixture();gentity_t*prop=CopySpawn(1,0,100),*npc=CopySpawn(2,1,240);CopyReady(npc);npc->health=npc->client->ps.stats[STAT_HEALTH]=173;BeginActor(&g_entities[1],npc);objects[npc->s.number].frozen=1;objects[npc->s.number].thruster=1;objects[npc->s.number].thrustBy=2;
 objects[prop->s.number].mass=200;objects[prop->s.number].frozen=1;objects[prop->s.number].noGravity=1;objects[prop->s.number].thruster=1;VectorSet(objects[prop->s.number].velocity,12,34,0);
 CopyLink(0,prop->s.number,npc->s.number);gentity_t*worldRope=CopyLink(1,prop->s.number,ENTITYNUM_WORLD);VectorSet(objects[worldRope->s.number].anchorB,500,300,100);
 // File records are bounded and transactional even when a checksum is recomputed.
 static jarWorld_t captured,decoded;static byte good[WORLD_BYTES],bad[WORLD_BYTES];assert(WorldTestCaptureLegacy(&captured));assert(captured.copy.count==2&&captured.copy.ropes==2&&captured.copy.rope[1].second==-1);
 int size=WorldEncode(&captured,good);assert(size==WORLD_HEADER+2*WORLD_NODE+2*WORLD_ROPE+4&&WorldDecode(good,size,&decoded));assert(decoded.copy.node[1].health==173&&decoded.copy.node[1].thruster&&decoded.copy.rope[1].b[0]==500&&decoded.velocity[0][1]==34);
 // Spin roundtrip and old v1 records default to zero angular motion.
 captured.angular[0][2]=1.25f;int spinning=WorldEncode(&captured,bad);assert(WorldDecode(bad,spinning,&decoded)&&decoded.angular[0][2]==1.25f);
 int angularAt=WORLD_HEADER+88;WorldPut(bad,&angularAt,0x7fc00000u);WorldTestHash(bad,spinning);assert(!WorldDecode(bad,spinning,&decoded));
 memcpy(bad,good,WORLD_HEADER);int cursor=0;WorldPut(bad,&cursor,0x3157524au);cursor=WORLD_HEADER;
 for(int i=0;i<captured.copy.count;++i){memcpy(bad+cursor,good+WORLD_HEADER+i*WORLD_NODE,88);cursor+=88;}
 for(int r=0;r<captured.copy.ropes;++r){memcpy(bad+cursor,good+WORLD_HEADER+captured.copy.count*WORLD_NODE+r*WORLD_ROPE,36);cursor+=36;}cursor+=4;WorldTestHash(bad,cursor);
 assert(WorldDecode(bad,cursor,&decoded)&&VectorLength(decoded.angular[0])==0&&decoded.velocity[0][1]==34);
 const int positions[]={0,12,WORLD_HEADER,WORLD_HEADER+4,WORLD_HEADER+24,WORLD_HEADER+2*WORLD_NODE};
 const unsigned values[]={0,MAX_GENTITIES+1,0,2,0x7fc00000u,10000};
 for(int i=0;i<6;++i){memcpy(bad,good,size);int at=positions[i];WorldPut(bad,&at,values[i]);WorldTestHash(bad,size);decoded.generation=42;assert(!WorldDecode(bad,size,&decoded)&&decoded.generation==42);}
 memcpy(bad,good,size);memset(bad+20,'a',MAX_QPATH);WorldTestHash(bad,size);assert(!WorldDecode(bad,size,&decoded));assert(!WorldDecode(good,size-1,&decoded)&&!WorldDecode(good,size+1,&decoded));
 int opens=worldOpens;for(const char**v=(const char*[]){"","../bad","bad/name","bad;quit","bad name","abcdefghijklmnopqrstuvwxyz123456789",NULL};*v;++v){assert(!WorldSave(*v)&&!WorldLoad(*v));}assert(worldOpens==opens);
 assert(WorldSave("test"));assert(worldFileCount==2||worldFileCount==1); // Missing reads do not create revisions.
 objects[prop->s.number].mass=250;assert(WorldSave("test"));assert(worldFileCount==2);
 // A partial write only damages the older revision. Latest verified data survives.
 const int verifiedSize=worldFiles[1].size;worldWriteFail=1;assert(!WorldSave("test"));worldWriteFail=0;assert(worldFiles[1].size==verifiedSize);
 assert(!WorldLoad("test")&&CopyCount(0)==2&&CopyCount(1)==2); // Never overwrite a live world implicitly.
 // Holding or occupying any saved entity refuses the whole save.
 objects[prop->s.number].heldBy=1;int writes=worldWrites;assert(!WorldSave("test")&&worldWrites==writes);objects[prop->s.number].heldBy=0;
 assert(WorldClear());for(int n=0;n<3;++n){g_entities[n].inuse=qfalse;g_entities[n].client=NULL;}
 assert(WorldLoad("test"));int loadedProp=-1,loadedNpc=-1,ropes=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(g_entities[n].inuse&&objects[n].owner){assert(objects[n].owner==MAX_CLIENTS+1);if(g_entities[n].s.generic1==251){++ropes;assert(objects[n].first>0&&objects[n].second>0);}else if(g_entities[n].client)loadedNpc=n;else loadedProp=n;}
 assert(loadedProp>=0&&loadedNpc>=0&&ropes==2&&objects[loadedProp].mass==250&&objects[loadedProp].velocity[1]==34&&objects[loadedNpc].copyPending);
 writes=worldWrites;assert(!WorldSave("test")&&worldWrites==writes);CopyReady(&g_entities[loadedNpc]);assert(g_entities[loadedNpc].health==173&&objects[loadedNpc].frozen&&objects[loadedNpc].thruster&&objects[loadedNpc].thrustBy==MAX_CLIENTS+1&&actors[loadedNpc].controller==MAX_CLIENTS+1);assert(JAR_MP_ActorThink(&g_entities[loadedNpc],NULL));
 g_entities[0].inuse=qtrue;g_entities[0].client=&clients[0];assert(!Edit(&g_entities[0],loadedProp));worldEditing.integer=1;assert(Edit(&g_entities[0],loadedProp));worldEditing.integer=0;
 assert(WorldSave("test")); // Replaces the torn older revision with generation 3.
 assert(WorldClear());worldFiles[0].data[0]^=1;assert(WorldLoad("test"));assert(strstr(worldMessage,"Invalid other revision ignored"));assert(WorldClear());
 worldChecksum=778;assert(!WorldLoad("test")&&!CopyCount(MAX_CLIENTS));worldChecksum=777;Q_strncpyz(level.mapname,"maps/mp/ffa1.bsp",sizeof(level.mapname));assert(!WorldLoad("test"));Q_strncpyz(level.mapname,"maps/mp/ffa3.bsp",sizeof(level.mapname));
 // Both corrupt revisions are preserved instead of overwriting unknown content.
 byte saved=worldFiles[1].data[0];worldFiles[1].data[0]^=1;writes=worldWrites;assert(!WorldLoad("test")&&!WorldSave("test")&&worldWrites==writes);worldFiles[1].data[0]=saved;
 worldShortRead=1;assert(!WorldLoad("test"));worldShortRead=0;
 blocked=1;assert(!WorldLoad("test")&&!CopyCount(MAX_CLIENTS));blocked=0;
 // No player command forwards the administrative file/clear operations.
 for(const char**v=(const char*[]){"jar_world_save","jar_world_load","jar_world_clear","jar_world_status",NULL};*v;++v)assert(!JAR_MP_Command(&g_entities[0],*v));
 Q_strncpyz(argument,"test",sizeof(argument));worldArgs=3;writes=worldWrites;assert(JAR_MP_ServerCommand("jar_world_save")&&worldWrites==writes);worldArgs=2;assert(JAR_MP_ServerCommand("jar_world_load")&&CopyCount(MAX_CLIENTS)==4);assert(JAR_MP_ServerCommand("jar_world_status")&&strstr(worldMessage,"2 objects, 2 attachments"));worldArgs=1;assert(JAR_MP_ServerCommand("jar_world_clear")&&!CopyCount(MAX_CLIENTS));assert(!JAR_MP_ServerCommand("jar_world_save_extra"));
 // Optional map-start restore happens once per map and does not need a player.
 WorldReset();Q_strncpyz(worldLoad.string,"test",sizeof(worldLoad.string));WorldFrame();assert(CopyCount(MAX_CLIENTS)==4);assert(WorldClear());WorldFrame();assert(!CopyCount(MAX_CLIENTS));worldLoad.string[0]=0;
 // Authored entities and players survive clear; occupied vehicles block it.
 gentity_t*authored=G_Spawn();gentity_t*vehicle=CopySpawn(3,0,400);CopyReady(vehicle);vehicle->m_pVehicle->m_pPilot=(bgEntity_t*)&g_entities[0];assert(!WorldClear()&&authored->inuse&&vehicle->inuse);vehicle->m_pVehicle->m_pPilot=NULL;assert(WorldClear()&&authored->inuse&&g_entities[0].inuse);
 assert(WorldSave("empty"));assert(WorldLoad("empty"));assert(worldCloses>20);
 // Frozen vehicles also restore without a human controller, with native armor
 // and orientation available before the frame can resume vehicle dynamics.
 vehicle=CopySpawn(3,0,400);CopyReady(vehicle);BeginActor(&g_entities[0],vehicle);objects[vehicle->s.number].frozen=1;vehicle->health=230;VectorSet(vehicle->r.currentAngles,20,40,15);JAR_MP_ActorThink(vehicle,NULL);
 assert(WorldSave("vehicle")&&WorldClear()&&WorldLoad("vehicle"));int vehicleSlot=-1;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].owner==MAX_CLIENTS+1&&g_entities[n].m_pVehicle)vehicleSlot=n;
 assert(vehicleSlot>=0);vehicle=&g_entities[vehicleSlot];CopyReady(vehicle);assert(objects[vehicleSlot].frozen&&actors[vehicleSlot].controller==MAX_CLIENTS+1&&vehicle->m_pVehicle->m_iArmor==230);
 assert(JAR_MP_ActorThink(vehicle,NULL)&&vehicle->client->ps.pm_type==PM_FREEZE&&vehicle->client->ps.vehOrientation[ROLL]==15);assert(WorldClear());
 SleepBuilderCases();
 SleepAssemblyCases();
 puts("MP world persistence: bounded codec, journal recovery, filesystem failure, map identity, server-only commands, world anchors, playerless restore and native readiness passed.");
}

static void GalakWorldCases(void){
 static jarWorld_t world;
 byte bytes[WORLD_HEADER+2*WORLD_NODE+64];
 vec3_t origin={500,0,80},angles={0},destination={900,0,80};
 WorldFixture();
 gentity_t *host=&g_entities[0], *mech=SpawnAt(host,JAR_GALAK_NPC_ID,origin,angles);
 assert(mech && mech->client->NPC_class==CLASS_GALAKMECH);
 CopyReady(mech);
 assert(WorldCapture(&world) && world.copy.count==1);
 int at=0,size=WorldEncode(&world,bytes);
 assert(WorldGet(bytes,&at)==WORLD_JRW18 && WorldDecode(bytes,size,&world));
 assert(!GalakShieldChanged(&world.copy.node[0].shield));

 mech->client->ps.stats[STAT_ARMOR]=231;
 mech->locationDamage[HL_GENERIC1]=11;
 CopyAssembly(host,mech->s.number);
 assert(copies[0].node[0].shield.armorLost==269);
 assert(PlaceCopy(host,&copies[0],destination,NULL,NULL));
 gentity_t *clone=&g_entities[players[0].selected];
 CopyReady(clone);
 assert(clone!=mech && clone->client->ps.stats[STAT_ARMOR]==231 && clone->locationDamage[HL_GENERIC1]==11);

 mech->client->ps.stats[STAT_ARMOR]=0;
 mech->NPC->investigateCount=3;
 mech->NPC->investigateDebounceTime=level.time+12500;
 clone->locationDamage[HL_GENERIC1]=Q3_INFINITE;
 clone->client->ps.stats[STAT_ARMOR]=0;
 clone->client->ps.stats[STAT_JAR_ACTOR_FRICTION]=308;
 assert(WorldCapture(&world) && world.copy.count==2);
 at=0;size=WorldEncode(&world,bytes);
 assert(WorldGet(bytes,&at)==WORLD_JRW26 && WorldDecode(bytes,size,&world));
 assert(world.copy.node[0].shield.rechargeMs==12500 && world.copy.node[1].shield.generatorDamage==GALAK_GENERATOR_BROKEN);
 assert(WorldClear());level.time+=20000;
 assert(PlaceCopy(NULL,&world.copy,vec3_origin,world.velocity,world.angular));
 int actors=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n){
  gentity_t *e=&g_entities[n];if(!e->inuse||!e->client||e->client->NPC_class!=CLASS_GALAKMECH)continue;
  CopyReady(e);++actors;
  assert(!e->client->ps.stats[STAT_ARMOR] && !(e->flags&FL_SHIELDED) && e->r.maxs[0]==20 && e->client->ps.standheight==64);
  if(e->locationDamage[HL_GENERIC1]==Q3_INFINITE){
   assert(!e->NPC->investigateDebounceTime && (e->s.surfacesOn&(1<<8)) && (e->s.surfacesOff&(1<<7)));
   assert(e->client->ps.stats[STAT_JAR_ACTOR_FRICTION]==308);
  }else{
   assert(e->locationDamage[HL_GENERIC1]==11 && e->NPC->investigateDebounceTime==level.time+12500 && e->NPC->investigateCount==3);
  }
 }
 assert(actors==2 && WorldClear());
 const int first= WORLD_HEADER+2*WORLD_NODE;
 bytes[first+2]=GALAK_GENERATOR_BROKEN+1;WorldTestHash(bytes,size);
 assert(!WorldDecode(bytes,size,&world) && !WorldDecode(bytes,size-1,&world));
 puts("MP Galak journal: legacy default, partial armor and antenna duplication, broken generator, remaining cooldown and wide movement passed.");
}

static void NPCLoadoutPolicyCases(int weapon,int mounted,char *classname,jarWorld_t *revision){
 vec3_t source={200,0,80},destination={600,0,80};
 WorldFixture();
 const int oldItems=bg_numItems;gitem_t oldItem=bg_itemlist[3];
 bg_itemlist[3]=(gitem_t){.classname=classname,.giType=IT_WEAPON,.giTag=weapon};bg_numItems=4;
 gentity_t *host=&g_entities[0],*other=&g_entities[1];
 gentity_t *mapEntity=G_Spawn(),*trooper=SpawnAt(host,3001,source,vec3_origin);
 assert(trooper);CopyReady(trooper);
 gentity_t *prop=CopySpawn(1,0,285);assert(prop);
 CopyLink(0,trooper->s.number,prop->s.number);
 // Keep a valid older generation with the native loadout to detect an accidental fallback.
 assert(WorldSave("npc-policy"));
 assert(JAR_MP_NPCEquipLoadout(trooper,weapon));objects[trooper->s.number].npcLoadout=weapon;
 assert(WorldSave("npc-policy"));
 CopyAssembly(other,trooper->s.number);assert(!copies[1].count);
 CopyAssembly(host,trooper->s.number);
 assert(copies[0].count==2 && copies[0].ropes==1 && copies[0].node[0].npcLoadout==weapon);
 const int owned=CopyCount(0),live=LiveCount(),writes=worldWrites;
 g_weaponDisable.integer=1<<mounted;
 assert(!PlaceCopy(host,&copies[0],destination,NULL,NULL));
 assert(CopyCount(0)==owned && LiveCount()==live && mapEntity->inuse && prop->inuse && trooper->inuse);
 assert(copies[0].node[0].npcLoadout==weapon && copies[0].ropes==1);
 g_weaponDisable.integer=0;
 assert(PlaceCopy(host,&copies[0],destination,NULL,NULL));
 gentity_t *clone=&g_entities[players[0].selected];assert(objects[clone->s.number].copyPending);
 gentity_t *goal=clone->NPC->tempGoal;
 const playerState_t *cloneState=&clone->client->ps;
 g_weaponDisable.integer=1<<weapon;
 CopyReady(clone);
 assert(!clone->inuse && !goal->inuse && LiveCount()==live && CopyCount(0)==owned);
 assert(cloneState->weapon==WP_BLASTER && !(cloneState->stats[STAT_WEAPONS]&(1<<weapon)));
 assert(trooper->inuse && prop->inuse && copies[0].node[0].npcLoadout==weapon);
 assert(WorldClear() && mapEntity->inuse);
 const int empty=LiveCount();
 assert(!WorldLoad("npc-policy"));
 assert(!CopyCount(MAX_CLIENTS) && LiveCount()==empty && worldWrites==writes);
 // Parse the newest revision while the server ban is active; a policy refusal is not corruption.
 int newest=0,latestWeapon=0;
 for(int i=0;i<2;++i){
  char path[MAX_QPATH];WorldPath("npc-policy",i,path,sizeof(path));
  assert(WorldRead(path,revision)==1);
  if((int)revision->generation>newest){
   newest=(int)revision->generation;
   latestWeapon=revision->copy.node[0].npcLoadout;
  }
 }
 assert(latestWeapon==weapon && mapEntity->inuse);
 g_weaponDisable.integer=0;assert(WorldLoad("npc-policy"));
 int npc=-1;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].npcLoadout==weapon)npc=n;
 assert(npc>=0 && objects[npc].copyPending && g_entities[npc].s.weapon==WP_BLASTER);
 const playerState_t *restoreState=&g_entities[npc].client->ps;
 itemDisabled=1;CopyReady(&g_entities[npc]);itemDisabled=0;
 assert(restoreState->weapon==WP_BLASTER && !(restoreState->stats[STAT_WEAPONS]&(1<<weapon)));
 assert(worldAutoBlocked && !CopyCount(MAX_CLIENTS) && LiveCount()==empty && mapEntity->inuse);
 assert(WorldLoad("npc-policy"));
 npc=-1;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].npcLoadout==weapon)npc=n;
 assert(npc>=0 && objects[npc].copyPending);CopyReady(&g_entities[npc]);
 assert(g_entities[npc].s.weapon==weapon && !worldAutoBlocked && worldWrites==writes);
 assert(WorldClear() && mapEntity->inuse);
 bg_itemlist[3]=oldItem;bg_numItems=oldItems;
}

static void NPCFireModeWorldCases(jarWorld_t *world,jarWorld_t *decoded){
 byte bytes[WORLD_HEADER+2*WORLD_FIRE_MODE_NODE+4],legacy[WORLD_HEADER+WORLD_NODE+4];
 vec3_t source={200,0,80},destination={550,0,80};
 WorldFixture();
 const int oldItems=bg_numItems;gitem_t oldItem=bg_itemlist[3];
 bg_itemlist[3]=(gitem_t){.classname="weapon_prism_carbine",.giType=IT_WEAPON,.giTag=WP_PRISM_CARBINE};
 bg_numItems=4;
 gentity_t *host=&g_entities[0],*first=SpawnAt(host,3001,source,vec3_origin);
 assert(first);CopyReady(first);
 assert(WorldTestCaptureLegacy(world));
 int at=0,legacySize=WorldEncode(world,legacy);
 assert(legacySize==sizeof(legacy) && WorldGet(legacy,&at)==WORLD_JRW18);
 for(int mode=JAR_NPC_FIRE_PRIMARY;mode<=JAR_NPC_FIRE_ALTERNATE;++mode){
  objects[first->s.number].npcFireMode=mode;
  CopyAssembly(host,first->s.number);
  assert(copies[0].count==1 && copies[0].node[0].npcFireMode==mode && !copies[0].node[0].npcLoadout);
  assert(PlaceCopy(host,&copies[0],destination,NULL,NULL));
  gentity_t *clone=&g_entities[players[0].selected];
  assert(clone!=first && objects[clone->s.number].copyPending);
  // A mode-only paste must preserve the weapon, inventory and ammunition assigned by native initialization.
  clone->client->ps.stats[STAT_WEAPONS]=(1<<WP_BLASTER)|(1<<WP_BRYAR_PISTOL);
  clone->client->ps.ammo[AMMO_BLASTER]=37;
  CopyReady(clone);
  assert(clone->inuse && !objects[clone->s.number].copyPending && objects[clone->s.number].npcFireMode==mode);
  assert(clone->s.weapon==WP_BLASTER && clone->client->ps.stats[STAT_WEAPONS]==((1<<WP_BLASTER)|(1<<WP_BRYAR_PISTOL)));
  assert(clone->client->ps.ammo[AMMO_BLASTER]==37);
  Undo(host,qfalse);assert(!clone->inuse && !objects[clone->s.number].npcFireMode && first->inuse);
 }
 assert(WorldTestCaptureLegacy(world));
 int size=WorldEncode(world,bytes);at=0;
 assert(size==WORLD_HEADER+WORLD_FIRE_MODE_NODE+4 && WorldGet(bytes,&at)==WORLD_JRW28);
 assert(WorldDecode(bytes,size,decoded) && decoded->copy.node[0].npcFireMode==JAR_NPC_FIRE_ALTERNATE);
 assert(!decoded->copy.node[0].npcLoadout);
 const unsigned badModes[]={0,3,UINT_MAX};
 decoded->generation=42;
 for(int i=0;i<ARRAY_LEN(badModes);++i){
  at=WORLD_HEADER+WORLD_LOADOUT_NODE;WorldPut(bytes,&at,badModes[i]);WorldTestHash(bytes,size);
  assert(!WorldDecode(bytes,size,decoded) && decoded->generation==42);
 }
 size=WorldEncode(world,bytes);at=WORLD_HEADER;
 WorldPut(bytes,&at,CopyId(1));WorldTestHash(bytes,size);
 assert(!WorldDecode(bytes,size,decoded) && !WorldDecode(bytes,size-1,decoded));
 objects[first->s.number].npcFireMode=JAR_NPC_FIRE_NATIVE;
 assert(WorldTestCaptureLegacy(world) && WorldEncode(world,bytes)==legacySize && !memcmp(legacy,bytes,legacySize));
 assert(WorldDecode(bytes,legacySize,decoded) && !decoded->copy.node[0].npcFireMode);

 objects[first->s.number].npcFireMode=JAR_NPC_FIRE_ALTERNATE;
 gentity_t *second=SpawnAt(host,3001,destination,vec3_origin);assert(second);CopyReady(second);
 assert(JAR_MP_NPCEquipLoadout(second,WP_PRISM_CARBINE));objects[second->s.number].npcLoadout=WP_PRISM_CARBINE;
 assert(WorldTestCaptureLegacy(world) && world->copy.count==2);
 for(int i=0;i<2;++i){
  at=0;size=WorldEncode(world,bytes);
  assert(WorldGet(bytes,&at)==WORLD_JRW28 && WorldDecode(bytes,size,decoded));
  assert(decoded->copy.node[i].npcFireMode==JAR_NPC_FIRE_ALTERNATE && !decoded->copy.node[i].npcLoadout);
  assert(!decoded->copy.node[1-i].npcFireMode && decoded->copy.node[1-i].npcLoadout==WP_PRISM_CARBINE);
  jarCopyNode_t firstNode=world->copy.node[0];world->copy.node[0]=world->copy.node[1];world->copy.node[1]=firstNode;
 }
 objects[second->s.number].npcFireMode=JAR_NPC_FIRE_PRIMARY;
 assert(WorldSave("npc-fire-mode") && WorldClear() && WorldLoad("npc-fire-mode"));
 int failed=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].npcFireMode==JAR_NPC_FIRE_ALTERNATE){
  assert(objects[n].copyPending && !objects[n].npcLoadout);
  g_entities[n].client->NPC_class=CLASS_RANCOR;CopyReady(&g_entities[n]);++failed;break;
 }
 assert(failed==1 && !CopyCount(MAX_CLIENTS) && worldAutoBlocked);
 assert(WorldLoad("npc-fire-mode"));
 int actors=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].npcFireMode){
  gentity_t *e=&g_entities[n];assert(objects[n].copyPending);CopyReady(e);
  assert(e->inuse && !objects[n].copyPending);
  if(objects[n].npcFireMode==JAR_NPC_FIRE_ALTERNATE)assert(e->s.weapon==WP_BLASTER && !objects[n].npcLoadout);
  else assert(objects[n].npcFireMode==JAR_NPC_FIRE_PRIMARY && e->s.weapon==WP_PRISM_CARBINE);
  ++actors;
 }
 assert(actors==2 && WorldClear());bg_itemlist[3]=oldItem;bg_numItems=oldItems;
 puts("MP NPC fire modes: primary/alternate copy, native equipment, legacy bytes, mixed JRW28 and deferred rollback passed.");
}

static void NPCAmmoWorldCases(jarWorld_t *world,jarWorld_t *decoded){
 vec3_t source={200,0,80},dest={550,0,80};
 byte legacy[WORLD_HEADER+WORLD_NODE+4],bytes[WORLD_HEADER+2*WORLD_AMMO_NODE+4],damaged[sizeof(bytes)];
 WorldFixture();
 gentity_t *host=&g_entities[0],*trooper=SpawnAt(host,3001,source,vec3_origin);
 assert(trooper);CopyReady(trooper);
 jarObject_t *object=&objects[trooper->s.number];
 int *ammo=trooper->client->ps.ammo;
 ammo[AMMO_BLASTER]=0;ammo[AMMO_POWERCELL]=-1;ammo[AMMO_METAL_BOLTS]=129;ammo[AMMO_ROCKETS]=INT_MAX;
 assert(WorldTestCaptureLegacy(world) && WorldEncode(world,legacy)==sizeof(legacy));
 assert(WorldDecode(legacy,sizeof(legacy),decoded) && !decoded->copy.node[0].npcManualAmmo && !decoded->copy.node[0].npcAmmoPools);

 // Manual saves all native handheld pools, even if none was explicitly edited.
 for(int manual=1;manual>=0;--manual){
  object->npcManualAmmo=manual;
  object->npcAmmoPools=manual?0:(1u<<AMMO_BLASTER)|(1u<<AMMO_POWERCELL);
  CopyAssembly(host,trooper->s.number);
  const jarCopyNode_t *node=&copies[0].node[0];
  assert(copies[0].count==1 && node->npcManualAmmo==manual && node->npcAmmoPools==object->npcAmmoPools);
  assert(node->npcAmmo[0]==0 && node->npcAmmo[1]==-1 && node->npcAmmo[2]==(manual?129:0) && node->npcAmmo[3]==(manual?INT_MAX:0));
  ammo[AMMO_POWERCELL]=88; // The clipboard is a snapshot, independent of later shots or edits.
  assert(PlaceCopy(host,&copies[0],dest,NULL,NULL));
  gentity_t *clone=&g_entities[players[0].selected];
  assert(clone!=trooper && objects[clone->s.number].copyPending);
  for(int i=0;i<AMMO_MAX;++i)clone->client->ps.ammo[i]=71;
  CopyReady(clone);
  const int *restored=clone->client->ps.ammo;
  assert(clone->inuse && !objects[clone->s.number].copyPending && clone->s.weapon==WP_BLASTER);
  assert(restored[AMMO_BLASTER]==0 && restored[AMMO_POWERCELL]==-1);
  assert(restored[AMMO_METAL_BOLTS]==(manual?129:71) && restored[AMMO_ROCKETS]==(manual?INT_MAX:71));
  assert(restored[AMMO_THERMAL]==71 && restored[AMMO_NONE]==71);
  Undo(host,qfalse);assert(trooper->inuse && !clone->inuse && !objects[clone->s.number].npcAmmoPools);
  ammo[AMMO_POWERCELL]=-1;
 }
 assert(WorldTestCaptureLegacy(world));
 int size=WorldEncode(world,bytes),at=0;
 assert(size==WORLD_HEADER+WORLD_AMMO_NODE+4 && WorldGet(bytes,&at)==WORLD_JRW29);
 assert(WorldDecode(bytes,size,decoded) && !decoded->copy.node[0].npcManualAmmo && decoded->copy.node[0].npcAmmo[1]==-1);
 const struct {int word;unsigned value;} invalid[]={
  {0,2},{0,UINT_MAX},{1,1u<<AMMO_THERMAL},{1,0},{2,INT_MAX+1u},{3,UINT_MAX-1u},{4,50}
 };
 decoded->generation=123;
 for(int i=0;i<ARRAY_LEN(invalid);++i){
  memcpy(damaged,bytes,size);at=WORLD_HEADER+WORLD_FIRE_MODE_NODE+4*invalid[i].word;
  WorldPut(damaged,&at,invalid[i].value);WorldTestHash(damaged,size);
  assert(!WorldDecode(damaged,size,decoded) && decoded->generation==123);
 }
 memcpy(damaged,bytes,size);at=WORLD_HEADER;WorldPut(damaged,&at,CopyId(1));WorldTestHash(damaged,size);
 assert(!WorldDecode(damaged,size,decoded) && !WorldDecode(bytes,size-1,decoded));
 object->npcAmmoPools=0;
 assert(WorldTestCaptureLegacy(world) && WorldEncode(world,bytes)==sizeof(legacy) && !memcmp(bytes,legacy,sizeof(legacy)));
 object->npcManualAmmo=1;object->npcAmmoPools=1u<<AMMO_POWERCELL;object->npcFireMode=JAR_NPC_FIRE_ALTERNATE;
 gentity_t *prop=CopySpawn(1,0,850);assert(prop);
 assert(WorldTestCaptureLegacy(world) && world->copy.count==2);
 for(int i=0;i<2;++i){
  at=0;size=WorldEncode(world,bytes);
  assert(WorldGet(bytes,&at)==WORLD_JRW29 && WorldDecode(bytes,size,decoded));
  assert(decoded->copy.node[i].npcManualAmmo==1 && decoded->copy.node[i].npcAmmoPools==(1u<<AMMO_POWERCELL));
  assert(decoded->copy.node[i].npcAmmo[3]==INT_MAX && decoded->copy.node[i].npcFireMode==JAR_NPC_FIRE_ALTERNATE);
  assert(!decoded->copy.node[1-i].npcManualAmmo && !decoded->copy.node[1-i].npcAmmoPools);
  jarCopyNode_t tmp=world->copy.node[0];world->copy.node[0]=world->copy.node[1];world->copy.node[1]=tmp;
 }

 // Ammo alone still requires an eligible native NPC; a refused actor rolls back the entire restore.
 object->npcFireMode=JAR_NPC_FIRE_NATIVE;
 assert(WorldSave("npc-ammo") && WorldClear() && WorldLoad("npc-ammo"));
 int failed=0;
 for(int i=MAX_CLIENTS;i<level.num_entities;++i)if(objects[i].npcManualAmmo){
  assert(objects[i].copyPending);g_entities[i].client->NPC_class=CLASS_RANCOR;CopyReady(&g_entities[i]);++failed;break;
 }
 assert(failed==1 && !CopyCount(MAX_CLIENTS) && worldAutoBlocked);
 assert(WorldLoad("npc-ammo"));
 int actors=0;
 for(int i=MAX_CLIENTS;i<level.num_entities;++i)if(objects[i].npcManualAmmo){
  gentity_t *e=&g_entities[i];CopyReady(e);assert(e->inuse && e->s.weapon==WP_BLASTER && !objects[i].npcLoadout);
  assert(objects[i].npcAmmoPools==(1u<<AMMO_POWERCELL));
  assert(e->client->ps.ammo[AMMO_BLASTER]==0 && e->client->ps.ammo[AMMO_POWERCELL]==-1 &&
         e->client->ps.ammo[AMMO_METAL_BOLTS]==129 && e->client->ps.ammo[AMMO_ROCKETS]==INT_MAX);
  ++actors;
 }
 assert(actors==1 && CopyCount(MAX_CLIENTS)==2 && WorldClear());
 puts("MP NPC ammunition: legacy bytes, manual and native pools, signed JRW29, frozen clipboard and deferred rollback passed.");
}

static void NPCTeamWorldCases(jarWorld_t *world,jarWorld_t *decoded){
 byte bytes[WORLD_HEADER+2*WORLD_TEAM_NODE+4],legacy[WORLD_HEADER+WORLD_AMMO_NODE+4],damaged[sizeof(bytes)];
 vec3_t source={200,0,80},dest={550,0,80};
 WorldFixture();
 const int oldItems=bg_numItems;gitem_t oldItem=bg_itemlist[3];
 bg_itemlist[3]=(gitem_t){.classname="weapon_prism_carbine",.giType=IT_WEAPON,.giTag=WP_PRISM_CARBINE};
 bg_numItems=4;
 gentity_t *host=&g_entities[0],*trooper=SpawnAt(host,3001,source,vec3_origin);assert(trooper);CopyReady(trooper);
 jarObject_t *object=&objects[trooper->s.number];
 assert(JAR_MP_NPCSetTeams(trooper,NPCTEAM_ENEMY,NPCTEAM_PLAYER));
 assert(JAR_MP_NPCEquipLoadout(trooper,WP_PRISM_CARBINE));
 object->npcLoadout=WP_PRISM_CARBINE;object->npcFireMode=JAR_NPC_FIRE_ALTERNATE;
 object->npcManualAmmo=1;object->npcAmmoPools=1u<<AMMO_POWERCELL;
 trooper->client->ps.ammo[AMMO_POWERCELL]=-1;trooper->client->ps.ammo[AMMO_METAL_BOLTS]=231;
 assert(WorldTestCaptureLegacy(world) && WorldEncode(world,legacy)==sizeof(legacy));
 int at=0;assert(WorldGet(legacy,&at)==WORLD_JRW29 && WorldDecode(legacy,sizeof(legacy),decoded));
 assert(!decoded->copy.node[0].npcTeamOverrides);

 const struct {unsigned mask;npcteam_t faction,target,nativeFaction,nativeTarget;} cases[]={
  {JAR_NPC_TEAM_FACTION,NPCTEAM_FREE,NPCTEAM_PLAYER,NPCTEAM_ENEMY,NPCTEAM_NEUTRAL},
  {JAR_NPC_TEAM_TARGET,NPCTEAM_ENEMY,NPCTEAM_FREE,NPCTEAM_PLAYER,NPCTEAM_ENEMY},
  {JAR_NPC_TEAM_FACTION|JAR_NPC_TEAM_TARGET,NPCTEAM_NEUTRAL,NPCTEAM_PLAYER,NPCTEAM_ENEMY,NPCTEAM_FREE},
  {JAR_NPC_TEAM_FACTION|JAR_NPC_TEAM_TARGET,NPCTEAM_PLAYER,NPCTEAM_ENEMY,NPCTEAM_NEUTRAL,NPCTEAM_FREE}
 };
 for(int i=0;i<ARRAY_LEN(cases);++i){
  assert(JAR_MP_NPCSetTeams(trooper,cases[i].faction,cases[i].target));object->npcTeamOverrides=cases[i].mask;
  CopyAssembly(host,trooper->s.number);const jarCopyNode_t *node=&copies[0].node[0];
  assert(copies[0].count==1 && node->npcTeamOverrides==cases[i].mask);
  assert(node->npcTeam==((cases[i].mask&JAR_NPC_TEAM_FACTION)?cases[i].faction:0));
  assert(node->npcTarget==((cases[i].mask&JAR_NPC_TEAM_TARGET)?cases[i].target:0));
  assert(PlaceCopy(host,&copies[0],dest,NULL,NULL));
  gentity_t *clone=&g_entities[players[0].selected];assert(clone!=trooper && objects[clone->s.number].copyPending);
  clone->client->playerTeam=cases[i].nativeFaction;clone->client->enemyTeam=cases[i].nativeTarget;
  CopyReady(clone);assert(clone->inuse && !objects[clone->s.number].copyPending);
  assert(clone->client->playerTeam==((cases[i].mask&JAR_NPC_TEAM_FACTION)?cases[i].faction:cases[i].nativeFaction));
  assert(clone->client->enemyTeam==((cases[i].mask&JAR_NPC_TEAM_TARGET)?cases[i].target:cases[i].nativeTarget));
  assert(clone->s.weapon==WP_PRISM_CARBINE && objects[clone->s.number].npcFireMode==JAR_NPC_FIRE_ALTERNATE);
  assert(clone->client->ps.ammo[AMMO_POWERCELL]==-1 && clone->client->ps.ammo[AMMO_METAL_BOLTS]==231);
  Undo(host,qfalse);assert(trooper->inuse && !clone->inuse && !objects[clone->s.number].npcTeamOverrides);
 }
 object->npcTeamOverrides=0;
 assert(WorldTestCaptureLegacy(world) && WorldEncode(world,bytes)==sizeof(legacy) && !memcmp(bytes,legacy,sizeof(legacy)));
 // A deliberately selected Free faction differs from an unassigned field although both store a zero value.
 assert(JAR_MP_NPCSetTeams(trooper,NPCTEAM_FREE,NPCTEAM_PLAYER));object->npcTeamOverrides=JAR_NPC_TEAM_FACTION;
 assert(WorldTestCaptureLegacy(world));
 const int size=WorldEncode(world,bytes);at=0;
 assert(size==WORLD_HEADER+WORLD_TEAM_NODE+4 && WorldGet(bytes,&at)==WORLD_JRW30 && WorldDecode(bytes,size,decoded));
 assert(decoded->copy.node[0].npcTeamOverrides==JAR_NPC_TEAM_FACTION && !decoded->copy.node[0].npcTeam && !decoded->copy.node[0].npcTarget);
 const struct {int word;unsigned value;} bad[]={{0,0},{0,4},{0,UINT_MAX},{1,NPCTEAM_NUM_TEAMS},{2,NPCTEAM_PLAYER},{2,UINT_MAX}};
 decoded->generation=42;
 for(int i=0;i<ARRAY_LEN(bad);++i){
  memcpy(damaged,bytes,size);at=WORLD_HEADER+WORLD_AMMO_NODE+4*bad[i].word;
  WorldPut(damaged,&at,bad[i].value);WorldTestHash(damaged,size);
  assert(!WorldDecode(damaged,size,decoded) && decoded->generation==42);
 }
 memcpy(damaged,bytes,size);at=WORLD_HEADER;WorldPut(damaged,&at,CopyId(1));WorldTestHash(damaged,size);
 assert(!WorldDecode(damaged,size,decoded) && !WorldDecode(bytes,size-1,decoded));

 assert(CopySpawn(1,0,850) && WorldSave("npc-teams") && WorldClear() && WorldLoad("npc-teams"));
 int rejected=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].npcTeamOverrides){
  assert(objects[n].copyPending);fixtureTeamLocked=&g_entities[n];CopyReady(&g_entities[n]);fixtureTeamLocked=NULL;++rejected;break;
 }
 assert(rejected==1 && !CopyCount(MAX_CLIENTS) && worldAutoBlocked);
 assert(WorldLoad("npc-teams"));
 int verified=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].npcTeamOverrides){
  gentity_t *clone=&g_entities[n];clone->client->enemyTeam=NPCTEAM_NEUTRAL;CopyReady(clone);
  assert(clone->inuse && clone->client->playerTeam==NPCTEAM_FREE && clone->client->enemyTeam==NPCTEAM_NEUTRAL);
  assert(clone->s.weapon==WP_PRISM_CARBINE && objects[n].npcManualAmmo && clone->client->ps.ammo[AMMO_POWERCELL]==-1);
  ++verified;
 }
 assert(verified==1 && CopyCount(MAX_CLIENTS)==2 && WorldClear());bg_itemlist[3]=oldItem;bg_numItems=oldItems;
 puts("MP NPC teams: independent Free/faction/target, neutral gear, legacy bytes, JRW30 integrity and locked-group rollback passed.");
}

static void NPCArmorWorldCases(jarWorld_t *world,jarWorld_t *decoded){
 byte bytes[WORLD_HEADER+2*WORLD_ARMOR_NODE+4],damaged[sizeof(bytes)];
 WorldFixture();
 gentity_t *host=&g_entities[0],*actor=SpawnAt(host,3001,(float[3]){200,0,80},vec3_origin);
 assert(actor);CopyReady(actor);assert(JAR_MP_NPCArmorEditable(actor));
 const int balances[]={83,0,INT_MAX};
 for(int i=0;i<ARRAY_LEN(balances);++i){
  actor->client->ps.stats[STAT_ARMOR]=balances[i];
  CopyAssembly(host,actor->s.number);assert(copies[0].count==1);
  const unsigned encoded=(unsigned)balances[i]+1u;
  assert(copies[0].node[0].npcArmor==encoded);
  assert(WorldCapture(world) && world->copy.node[0].npcArmor==encoded);
  int at=0,size=WorldEncode(world,bytes);
  assert(size==WORLD_HEADER+WORLD_ARMOR_NODE+4 && WorldGet(bytes,&at)==WORLD_JRW31);
  assert(WorldDecode(bytes,size,decoded) && decoded->copy.node[0].npcArmor==encoded);
  actor->client->ps.stats[STAT_ARMOR]=13;
  assert(PlaceCopy(host,&copies[0],(float[3]){650,0,80},NULL,NULL));
  gentity_t *clone=&g_entities[players[0].selected];assert(clone!=actor && objects[clone->s.number].copyPending);
  clone->client->ps.stats[STAT_ARMOR]=51;CopyReady(clone);
  assert(clone->inuse && !objects[clone->s.number].copyPending && clone->client->ps.stats[STAT_ARMOR]==balances[i]);
  Undo(host,qfalse);assert(actor->inuse && !clone->inuse);
 }
 const unsigned badWords[]={0,0x80000001u,UINT_MAX};
 int size=WorldEncode(world,bytes);decoded->generation=91;
 for(int i=0;i<ARRAY_LEN(badWords);++i){
  memcpy(damaged,bytes,size);int at=WORLD_HEADER+WORLD_TEAM_NODE;
  WorldPut(damaged,&at,badWords[i]);WorldTestHash(damaged,size);
  assert(!WorldDecode(damaged,size,decoded) && decoded->generation==91);
 }
 const unsigned invalidIds[]={CopyId(1),CopyId(3)};
 for(int i=0;i<ARRAY_LEN(invalidIds);++i){
  memcpy(damaged,bytes,size);int at=WORLD_HEADER;WorldPut(damaged,&at,invalidIds[i]);WorldTestHash(damaged,size);
  assert(!WorldDecode(damaged,size,decoded) && decoded->generation==91);
 }
 // ICARUS can assign negative native armor. Capture it as an exhausted balance.
 actor->client->ps.stats[STAT_ARMOR]=-13;
 assert(WorldCapture(world) && world->copy.node[0].npcArmor==1u);
 // An older journal omits the balance, so a native spawn can retain nonzero armor.
 assert(WorldTestCaptureLegacy(world));size=WorldEncode(world,bytes);
 assert(WorldDecode(bytes,size,decoded) && !decoded->copy.node[0].npcArmor);
 assert(PlaceCopy(host,&decoded->copy,(float[3]){650,0,80},NULL,NULL));
 gentity_t *native=&g_entities[players[0].selected];native->client->ps.stats[STAT_ARMOR]=51;
 CopyReady(native);assert(native->inuse && native->client->ps.stats[STAT_ARMOR]==51);Undo(host,qfalse);
 // The saved zero is authoritative, including when native spawn later supplies armor.
 actor->client->ps.stats[STAT_ARMOR]=0;
 assert(CopySpawn(1,0,900) && WorldSave("npc-armor") && WorldClear() && WorldLoad("npc-armor"));
 int processed=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].copyNPCArmor){
  gentity_t *pending=&g_entities[n];assert(pending->inuse && objects[n].copyPending);
  pending->client->NPC_class=CLASS_GALAKMECH;CopyReady(pending);++processed;break;
 }
 assert(processed==1 && !CopyCount(MAX_CLIENTS) && worldAutoBlocked && WorldLoad("npc-armor"));
 processed=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].copyNPCArmor){
  gentity_t *pending=&g_entities[n];pending->client->ps.stats[STAT_ARMOR]=18;CopyReady(pending);
  assert(pending->inuse && !objects[n].copyPending && !pending->client->ps.stats[STAT_ARMOR]);++processed;
 }
 assert(processed==1 && CopyCount(MAX_CLIENTS)==2 && WorldClear());
 puts("MP NPC armor persistence: spent, zero and full-width balances, native defaults, JRW31 and deferred rollback passed.");
}

static void NPCOrderWorldCases(jarWorld_t *world,jarWorld_t *decoded){
 byte bytes[WORLD_HEADER+WORLD_ORDER_NODE+4],saved[sizeof(bytes)];
 WorldFixture();sharedEditing.integer=1;
 gentity_t *owner=&g_entities[0],*guest=&g_entities[1];
 gentity_t *npc=SpawnAt(owner,3001,(float[3]){200,0,80},vec3_origin);assert(npc);CopyReady(npc);
 assert(JAR_MP_NPCSetTeams(npc,NPCTEAM_PLAYER,NPCTEAM_ENEMY));
 objects[npc->s.number].npcTeamOverrides=JAR_NPC_TEAM_FACTION|JAR_NPC_TEAM_TARGET;
 // A stock order does not upgrade a current JRW31 journal.
 assert(WorldCapture(world));int at=0,size=WorldEncode(world,bytes);
 assert(WorldGet(bytes,&at)==WORLD_JRW31 && WorldDecode(bytes,size,decoded));
 assert(decoded->copy.node[0].npcOrderMode==JAR_NPC_ORDER_AUTONOMOUS && !decoded->copy.node[0].npcOrderDistance);
 const struct {int mode;float distance;} cases[]={
  {JAR_NPC_ORDER_AUTONOMOUS,37.25f},{JAR_NPC_ORDER_WAIT,0},{JAR_NPC_ORDER_WAIT,3.402823466e+38F},{JAR_NPC_ORDER_FOLLOW,185.5f}
 };
 for(int i=0;i<ARRAY_LEN(cases);++i){
  const int mode=cases[i].mode;const float distance=cases[i].distance;
  assert(JAR_MP_SetNPCOrderState(npc,mode,distance,mode==JAR_NPC_ORDER_FOLLOW?owner:NULL));
  assert(WorldCapture(world));at=0;size=WorldEncode(world,bytes);
  assert(size==sizeof(bytes) && WorldGet(bytes,&at)==WORLD_JRW32 && WorldDecode(bytes,size,decoded));
  assert(decoded->copy.node[0].npcOrderMode==mode && decoded->copy.node[0].npcOrderDistance==distance);
  CopyAssembly(guest,npc->s.number);assert(copies[1].count==1);
  assert(PlaceCopy(guest,&copies[1],(float[3]){800,0,80},NULL,NULL));
  gentity_t *clone=&g_entities[players[1].selected];CopyReady(clone);
  gentity_t *leader=NULL;float actual=-1;
  assert(clone->inuse && JAR_MP_NPCOrder(clone,&leader,&actual)==mode && actual==distance);
  assert(leader==(mode==JAR_NPC_ORDER_FOLLOW?guest:NULL));
  Undo(guest,qfalse);assert(!clone->inuse && npc->inuse);
 }
 // Changing the live leader leaves every serialized byte identical.
 memcpy(saved,bytes,size);assert(JAR_MP_SetNPCOrderState(npc,JAR_NPC_ORDER_FOLLOW,185.5f,guest));
 assert(WorldCapture(world) && WorldEncode(world,bytes)==size && !memcmp(saved,bytes,size));
 assert(objects[npc->s.number].npcOrderLeader==guest->s.number+1);
 // Slot reuse or a newly hostile paste owner must not inherit a pending Follow claim.
 for(int i=0;i<2;++i){
  CopyAssembly(guest,npc->s.number);
  assert(PlaceCopy(guest,&copies[1],(float[3]){800,0,80},NULL,NULL));
  if(!i)++controllerClientEpoch[1];
  else{level.gametype=GT_TEAM;guest->client->sess.sessionTeam=TEAM_RED;}
  gentity_t *clone=&g_entities[players[1].selected],*leader=NULL;float distance=0;
  CopyReady(clone);assert(clone->inuse && JAR_MP_NPCOrder(clone,&leader,&distance)==JAR_NPC_ORDER_FOLLOW && !leader && distance==185.5f);
  Undo(guest,qfalse);assert(!clone->inuse);
 }
 level.gametype=GT_FFA;guest->client->sess.sessionTeam=TEAM_FREE;
 // Both the mode and the IEEE distance are untrusted file input.
 const struct {int offset;unsigned value;} invalid[]={{0,3},{0,UINT_MAX},{4,0x7f800000u},{4,0x7fc00000u},{4,0xbf800000u}};
 decoded->generation=53;
 for(int i=0;i<ARRAY_LEN(invalid);++i){
  memcpy(bytes,saved,size);at=WORLD_HEADER+WORLD_ARMOR_NODE+invalid[i].offset;
  WorldPut(bytes,&at,invalid[i].value);WorldTestHash(bytes,size);
  assert(!WorldDecode(bytes,size,decoded) && decoded->generation==53);
 }
 memcpy(bytes,saved,size);at=WORLD_HEADER+WORLD_ARMOR_NODE;WorldPut(bytes,&at,0);WorldPut(bytes,&at,0);WorldTestHash(bytes,size);
 assert(!WorldDecode(bytes,size,decoded) && decoded->generation==53);
 memcpy(bytes,saved,size);at=WORLD_HEADER;WorldPut(bytes,&at,CopyId(1));
 memset(bytes+WORLD_HEADER+WORLD_AMMO_NODE,0,WORLD_ARMOR_NODE-WORLD_AMMO_NODE);WorldTestHash(bytes,size);
 assert(!WorldDecode(bytes,size,decoded) && decoded->generation==53);

 assert(CopySpawn(1,0,900) && WorldSave("npc-orders") && WorldClear() && WorldLoad("npc-orders"));
 int checked=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].copyNPCOrderMode){
  gentity_t *pending=&g_entities[n];assert(objects[n].owner==MAX_CLIENTS+1);
  pending->client->NPC_class=CLASS_RANCOR;CopyReady(pending);++checked;break;
 }
 assert(checked==1 && !CopyCount(MAX_CLIENTS) && worldAutoBlocked && WorldLoad("npc-orders"));
 checked=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n)if(objects[n].copyNPCOrderMode){
  gentity_t *restored=&g_entities[n],*leader=NULL;float distance=0;
  CopyReady(restored);
  assert(restored->inuse && JAR_MP_NPCOrder(restored,&leader,&distance)==JAR_NPC_ORDER_FOLLOW && !leader && distance==185.5f);
  assert(JAR_MP_SetNPCOrderState(restored,JAR_NPC_ORDER_FOLLOW,distance,owner));
  assert(JAR_MP_NPCOrder(restored,&leader,&distance)==JAR_NPC_ORDER_FOLLOW && leader==owner);++checked;
 }
 assert(checked==1 && CopyCount(MAX_CLIENTS)==2 && WorldClear());
 puts("MP NPC order persistence: legacy autonomy, Wait, Follow claims, slot reuse, unassigned world restore and JRW32 validation passed.");
}

static void NPCLoadoutWorldCases(void){
 static jarWorld_t world,decoded;
 byte bytes[WORLD_HEADER+2*WORLD_LOADOUT_NODE+WORLD_GALAK_BYTES+WORLD_ACTOR_MOVEMENT_BYTES+4];
 vec3_t source={200,0,80},destination={500,0,80};
 WorldFixture();
 const int oldItems=bg_numItems;gitem_t oldItem=bg_itemlist[3];
 bg_itemlist[3]=(gitem_t){.classname="weapon_prism_carbine",.giType=IT_WEAPON,.giTag=WP_PRISM_CARBINE};
 bg_numItems=4;
 gentity_t *host=&g_entities[0], *trooper=SpawnAt(host,3001,source,vec3_origin);
 assert(trooper);
 CopyReady(trooper);
 assert(trooper->client->ps.weapon==WP_BLASTER);
 CopyAssembly(host,trooper->s.number);
 assert(copies[0].count==1 && !copies[0].node[0].npcLoadout);
 assert(WorldTestCaptureLegacy(&world));
 int size=WorldEncode(&world,bytes),at=0;
 assert(size==WORLD_HEADER+WORLD_NODE+4 && WorldGet(bytes,&at)==WORLD_JRW18);
 assert(WorldDecode(bytes,size,&decoded) && !decoded.copy.node[0].npcLoadout);

 assert(JAR_MP_NPCEquipLoadout(trooper,WP_PRISM_CARBINE));
 objects[trooper->s.number].npcLoadout=WP_PRISM_CARBINE;
 CopyAssembly(host,trooper->s.number);
 assert(copies[0].count==1 && copies[0].node[0].npcLoadout==WP_PRISM_CARBINE);
 assert(PlaceCopy(host,&copies[0],destination,NULL,NULL));
 gentity_t *clone=&g_entities[players[0].selected];
 assert(clone!=trooper && objects[clone->s.number].copyPending && clone->client->ps.weapon==WP_BLASTER);
 CopyReady(clone);
 assert(!objects[clone->s.number].copyPending && clone->client->ps.weapon==WP_PRISM_CARBINE);
 const int cloneSlot=clone->s.number;
 Undo(host,qfalse);
 assert(!g_entities[cloneSlot].inuse && !objects[cloneSlot].npcLoadout && trooper->inuse);

 assert(WorldTestCaptureLegacy(&world));
 at=0;size=WorldEncode(&world,bytes);
 assert(size==WORLD_HEADER+WORLD_LOADOUT_NODE+4 && WorldGet(bytes,&at)==WORLD_JRW27);
 assert(WorldDecode(bytes,size,&decoded) && decoded.copy.node[0].npcLoadout==WP_PRISM_CARBINE && !decoded.copy.node[0].npcFireMode);
 const unsigned badGear[]={0,WP_SABER,0xffffffffu};
 decoded.generation=42;
 for(int i=0;i<ARRAY_LEN(badGear);++i){
  at=WORLD_HEADER+WORLD_NODE;WorldPut(bytes,&at,badGear[i]);WorldTestHash(bytes,size);
  assert(!WorldDecode(bytes,size,&decoded) && decoded.generation==42);
 }
 size=WorldEncode(&world,bytes);at=WORLD_HEADER;
 WorldPut(bytes,&at,CopyId(1));WorldTestHash(bytes,size);
 assert(!WorldDecode(bytes,size,&decoded));
 assert(!WorldDecode(bytes,size-1,&decoded));

 // A higher journal revision retains earlier optional sections in either order.
 gentity_t *mech=SpawnAt(host,JAR_GALAK_NPC_ID,destination,vec3_origin);
 CopyReady(mech);mech->client->ps.stats[STAT_ARMOR]=300;
 trooper->client->ps.stats[STAT_JAR_ACTOR_FRICTION]=30;
 assert(WorldTestCaptureLegacy(&world));
 for(int i=0;i<2;++i){
  at=0;size=WorldEncode(&world,bytes);
  assert(WorldGet(bytes,&at)==WORLD_JRW27 && WorldDecode(bytes,size,&decoded));
  assert(decoded.copy.node[i].npcLoadout==WP_PRISM_CARBINE && decoded.copy.node[i].actorFriction==30);
  assert(decoded.copy.node[1-i].shield.armorLost==GALAK_SHIELD_HEALTH-300);
  jarCopyNode_t first=world.copy.node[0];world.copy.node[0]=world.copy.node[1];world.copy.node[1]=first;
 }
 assert(WorldSave("npc-loadout") && WorldClear() && WorldLoad("npc-loadout"));
 int restored=0;
 for(int n=MAX_CLIENTS;n<level.num_entities;++n){
  if(!objects[n].npcLoadout)continue;
  gentity_t *e=&g_entities[n];
  assert(objects[n].copyPending && e->client->ps.weapon==WP_BLASTER);
  CopyReady(e);++restored;
  assert(e->client->ps.weapon==WP_PRISM_CARBINE && e->s.weapon==WP_PRISM_CARBINE);
 }
 assert(restored==1 && WorldClear());
 // A native refusal also removes the other members of the new world group.
 assert(WorldLoad("npc-loadout"));
 for(int n=MAX_CLIENTS;n<level.num_entities;++n){
  if(!objects[n].npcLoadout)continue;
  g_entities[n].client->NPC_class=CLASS_RANCOR;
  CopyReady(&g_entities[n]);break;
 }
 assert(!CopyCount(MAX_CLIENTS) && worldAutoBlocked);
 bg_itemlist[3]=oldItem;bg_numItems=oldItems;
 NPCLoadoutPolicyCases(WP_PORTABLE_EMPLACED,WP_EMPLACED_GUN,"weapon_portable_emplaced",&decoded);
 NPCLoadoutPolicyCases(WP_PORTABLE_TURRET,WP_TURRET,"weapon_portable_turret",&decoded);
 NPCFireModeWorldCases(&world,&decoded);
 NPCAmmoWorldCases(&world,&decoded);
 NPCTeamWorldCases(&world,&decoded);
 NPCArmorWorldCases(&world,&decoded);
 NPCOrderWorldCases(&world,&decoded);
 puts("MP NPC loadouts: native defaults, duplication, journal integrity, server weapon rules and deferred rollback passed.");
}
