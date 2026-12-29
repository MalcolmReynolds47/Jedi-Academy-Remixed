// Headless wire adapter for scripts/mp_network_smoke.py; no platform or renderer initialization.
#include "../../codemp/client/cl_net_chan.cpp"
#include "../../codemp/game/anims.h"
#include "../../codemp/game/jar_campaign_view.h"
#include "../../codemp/game/jar_mp_prop.h"
#include "../../codemp/game/jar_mp_searchlight.h"
#include "../../codemp/game/jar_mp_portal.h"
#include "../../codemp/game/jar_mp_portalgun.h"
#include "../../codemp/game/jar_mp_gel.h"
#include "../../codemp/game/jar_mp_section_scenery.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <sstream>
#include <string>

clientConnection_t clc{};

static std::string ProbeHex(const byte*data,size_t size){
 static constexpr char hex[]="0123456789abcdef";
 std::string wire;
 for(size_t i=0;i<size;++i){const byte value=data[i];wire+=hex[value>>4];wire+=hex[value&15];}
 return wire;
}

static void ProbePacket(){
 assert(packets.size()==1);
 const auto wire=ProbeHex(packets[0].data(),packets[0].size());
 packets.clear();
 std::cout<<"packet "<<wire<<std::endl;
}

static std::string ProbeValue(const std::string&value){
 return value.empty()?"-":ProbeHex(reinterpret_cast<const byte*>(value.data()),value.size());
}

static std::string ProbeBladeMove(int move){
 static const char *directions[]={"BR","R","TR","T","TL","L","BL","B"};
 static const char *guards[]={"T","UR","UL","LR","LL"};
 if(move>=LS_A_TL2BR&&move<=LS_A_T2B)return "cut";
 if(move>=LS_B1_BR&&move<=LS_B1_BL)return std::string("bounce-")+directions[move-LS_B1_BR];
 if(move>=LS_D1_BR&&move<=LS_D1_B_)return std::string("deflect-")+directions[move-LS_D1_BR];
 if(move>=LS_V1_BR&&move<=LS_V1_B_)return std::string("reflect-")+directions[move-LS_V1_BR];
 if(move>=LS_PARRY_UP&&move<=LS_PARRY_LL)return std::string("parry-")+guards[move-LS_PARRY_UP];
 return "other";
}

static std::string ProbeBspSlots(const std::array<std::string,MAX_SUB_BSP>& models){
 std::string slots;
 for(int slot=1;slot<MAX_SUB_BSP;++slot){
  if(models[slot].empty())continue;
  if(!slots.empty())slots+=';';
  slots+=std::to_string(slot)+','+ProbeValue(models[slot]);
 }
 return slots.empty()?"-":slots;
}

static int ProbeHash(const char*text){
 // Match CL_WritePacket's key for the latest reliable server command.
 int sum=0;
 for(int i=0;i<32&&text[i];++i)sum+=text[i]*(119+i);
 return sum^(sum>>10)^(sum>>20);
}

static int NetworkProbe(){
 struct PropTarget {int number;vec3_t center;};
 static std::vector<entityState_t> baselines(MAX_GENTITIES);
 int serverId=0;
 int snapshotTime=0;
 playerState_t latestPlayer{};
 std::string arsenalFrame, mountFrame, gazeFrame, lineFrame;
 bool inspectLines = false;
 std::string saberFrame;
 bool inspectSabers = false;
 std::string speedFrame;
 bool inspectSpeed = false;
 bool inspectGaze = false;
 bool inspectMounts = false;
 bool inspectArsenal = false, inspectImpacts = false, includeDeaths = false;
 std::string music,pakNames,pakSums,campaignRules,registeredItems,gameVersion;
 std::array<std::string,MAX_SUB_BSP> bspModels;
 std::array<std::string,MAX_SOUNDS> sounds;
 std::array<std::string,MAX_FX> effects;
 std::array<std::string,MAX_MODELS> models;
 std::array<std::string,MAX_CLIENTS> playerInfo;
 std::array<std::string,3> constructLight;
 constexpr int constructStyle=CS_LIGHT_STYLES+32*3;
 const auto config=[&](int index,const char*value){
  if(index==CS_SERVERINFO)campaignRules=Info_ValueForKey(value,"jar_remix");
  if(index==CS_GAME_VERSION)gameVersion=value;
  if(index==CS_ITEMS)registeredItems=value;
  if(index==CS_MUSIC)music=value;
  if(index>=CS_BSP_MODELS&&index<CS_BSP_MODELS+MAX_SUB_BSP)bspModels[index-CS_BSP_MODELS]=value;
  if(index>=CS_SOUNDS&&index<CS_SOUNDS+MAX_SOUNDS)sounds[index-CS_SOUNDS]=value;
  if(index>=CS_EFFECTS&&index<CS_EFFECTS+MAX_FX)effects[index-CS_EFFECTS]=value;
  if(index>=CS_MODELS&&index<CS_MODELS+MAX_MODELS)models[index-CS_MODELS]=value;
  if(index>=CS_PLAYERS&&index<CS_PLAYERS+MAX_CLIENTS)playerInfo[index-CS_PLAYERS]=value;
  if(index>=constructStyle&&index<constructStyle+3)constructLight[index-constructStyle]=value;
 };
 bool pureServer=false,sectionFixture=false,constructMap=false;
 int selectedEntity=-1, selectedHealth=0, selectedArmor=-1;
 unsigned teamIdentity=0;int faction=-1,targetTeam=-1;
 unsigned orderIdentity=0,orderRevision=0;
 int orderMode=-1,orderLeader=-1;
 float orderDistance=0;
 unsigned loadoutIdentity=0;
 int loadoutWeapon=0,loadoutMode=-1,loadoutManual=-1,loadoutAmmo=0;
 unsigned selectedIdentity=0,selectedCatalog=0;
 float selectedMass=0;
 int equippedWeapon=0;
 int activeTool=-1;
 int forwardCrossings=0,reverseCrossings=0;
 int searchlightNotices=0;
 int duelRefusals=0;
 int sandboxOwned=-1;
 int switchClicks=0, previousSwitchEvent=0;
 std::vector<PropTarget> latestProps;
 std::array<int,MAX_CLIENTS> latestTeleports{};
 netadr_t address{};address.type=NA_IP;
 std::string line;
 while(std::getline(std::cin,line)){
  std::istringstream request(line);std::string action;request>>action;
  const bool aimedCommand=action=="forcepull"||action=="forcepush"||action=="forcespeed"||action=="forcesight"||
                          action=="forceheal"||action=="holster"||action=="stance"||action=="duel"||action=="shield";
  if(action=="connect"){
   int protocol,challenge,port;std::string name;
   if(!(request>>protocol>>challenge>>port>>name)||port<1||port>65535||name.size()>24||name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")!=std::string::npos)return 2;
   std::string model="kyle/default",saber="single_1",offhand="none",color="4";
   std::string selection,fixture;
   if(request>>selection){
    if(!(request>>saber>>color)||selection.size()>=MAX_QPATH||saber.size()>=MAX_QPATH||color.size()>7||
       selection.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-/")!=std::string::npos||
       saber.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-+")!=std::string::npos||
       color.find_first_not_of("#0123456789abcdefABCDEF")!=std::string::npos)return 2;
    const auto split=saber.find('+');
    if(split!=std::string::npos){
     if(!split||split+1==saber.size()||saber.find('+',split+1)!=std::string::npos)return 2;
     offhand=saber.substr(split+1);
     saber.resize(split);
    }
    model=selection;
    // Four synthetic local characters can share a visible name. The
    // harness still uses distinct file names for each member's wire log.
    int profile;
    if(request>>profile){
     if(profile<1||profile>4)return 2;
     name="Pilot";
     fixture="\\ja_guid\\"+std::string(31,'a')+std::to_string(profile);
    }
   }
   clc.challenge=challenge;qport->integer=port;
   Netchan_Setup(NS_CLIENT,&clc.netchan,&address,port);
   std::string command="connect \"\\protocol\\"+std::to_string(protocol)+"\\qport\\"+std::to_string(port)+"\\challenge\\"+std::to_string(challenge)+"\\name\\"+name+fixture+
    "\\rate\\25000\\snaps\\20\\model\\"+model+"\\forcepowers\\7-1-032330000000001333\\color1\\"+color+"\\color2\\4\\handicap\\100"
    "\\cg_predictItems\\1\\saber1\\"+saber+"\\saber2\\"+offhand+"\\char_color_red\\255\\char_color_green\\255\\char_color_blue\\255\"";
   NET_OutOfBandData(NS_CLIENT,&address,reinterpret_cast<byte*>(&command[0]),static_cast<int>(command.size()));ProbePacket();
  }else if(action=="pending"){
   std::cout<<(clc.reliableSequence-clc.reliableAcknowledge)<<std::endl;
  }else if(action=="teleportstate"){
   int slot;
   if(!(request>>slot)||slot<0||slot>=MAX_CLIENTS||!snapshotTime)return 2;
   std::cout<<"teleportstate "<<latestTeleports[slot]<<std::endl;
  }else if(action=="playerinfo"){
   int index;
   if(!(request>>index)||index<0||index>=MAX_CLIENTS)return 2;
   std::cout<<"playerinfo "<<ProbeValue(playerInfo[index])<<std::endl;
  }else if(action=="pureinfo"){
   if(!serverId)return 2;
   std::cout<<"pureinfo "<<pureServer<<' '<<static_cast<uint32_t>(clc.checksumFeed)<<' '
    <<ProbeValue(pakNames)<<' '<<ProbeValue(pakSums)<<std::endl;
  }else if(action=="mounts"){
   inspectMounts=true;
   std::cout<<"mounts "<<latestPlayer.m_iVehicleNum<<' '<<(mountFrame.empty()?"-":mountFrame)<<std::endl;
  }else if(action=="order"){
   std::cout<<"order "<<orderIdentity<<' '<<orderRevision<<' '<<orderMode<<' '<<orderDistance<<' '<<orderLeader<<std::endl;
  }else if(action=="armor"){
   std::cout<<"armor "<<selectedIdentity<<' '<<selectedEntity<<' '<<selectedHealth<<' '<<selectedArmor<<std::endl;
  }else if(action=="npcteams"){
   std::cout<<"npcteams "<<teamIdentity<<' '<<faction<<' '<<targetTeam<<std::endl;
  }else if(action=="loadoutammo"){
   std::cout<<"loadoutammo "<<loadoutIdentity<<' '<<loadoutWeapon<<' '<<loadoutMode<<' '<<loadoutManual<<' '<<loadoutAmmo<<std::endl;
  }else if(action=="loadoutmode"){
   std::cout<<"loadoutmode "<<loadoutIdentity<<' '<<loadoutWeapon<<' '<<loadoutMode<<std::endl;
  }else if(action=="loadout"){
   std::cout<<"loadout "<<loadoutIdentity<<' '<<loadoutWeapon<<std::endl;
  }else if(action=="gameversion"){
   std::cout<<"gameversion "<<gameVersion<<std::endl;
  }else if(action=="duelstate"){
   std::cout<<"duelstate "<<int(latestPlayer.duelInProgress)<<' '<<latestPlayer.duelIndex<<' '
            <<latestPlayer.duelTime<<' '<<duelRefusals<<std::endl;
  }else if(action=="campaignrules"){
   std::cout<<"campaignrules "<<(campaignRules.empty()?"-":campaignRules)<<' '
            <<(registeredItems.empty()?"-":registeredItems)<<std::endl;
  }else if(action=="campaignmove"){
   std::cout<<"campaignmove "<<snapshotTime<<' '<<latestPlayer.commandTime<<' '<<latestPlayer.clientNum<<' '
            <<latestPlayer.gravity<<' '<<latestPlayer.basespeed<<' '<<latestPlayer.speed<<' '
            <<int(latestPlayer.groundEntityNum!=ENTITYNUM_NONE)<<' '<<latestPlayer.pm_type;
   for(float coord:latestPlayer.origin)std::cout<<' '<<coord;
   for(float component:latestPlayer.velocity)std::cout<<' '<<component;
   std::cout<<std::endl;
  }else if(action=="campaignpack"){
   std::cout<<"campaignpack "<<latestPlayer.ammo[AMMO_BLASTER]<<' '<<latestPlayer.ammo[AMMO_POWERCELL]<<' '
            <<latestPlayer.ammo[AMMO_THERMAL]<<' '<<latestPlayer.stats[STAT_HEALTH]<<' '<<latestPlayer.stats[STAT_ARMOR]<<' '
            <<latestPlayer.stats[STAT_WEAPONS]<<' '<<latestPlayer.stats[STAT_HOLDABLE_ITEMS]<<std::endl;
  }else if(action=="campaignammo"){
   // Keep campaignpack's positional fields stable for existing clients.
   const auto &ammo=latestPlayer.ammo;
   std::cout<<"campaignammo blaster="<<ammo[AMMO_BLASTER]<<" powercell="<<ammo[AMMO_POWERCELL]
            <<" metal_bolts="<<ammo[AMMO_METAL_BOLTS]<<" rockets="<<ammo[AMMO_ROCKETS]
            <<" emplaced="<<ammo[AMMO_EMPLACED]<<" thermal="<<ammo[AMMO_THERMAL]
            <<" tripmine="<<ammo[AMMO_TRIPMINE]<<" detpack="<<ammo[AMMO_DETPACK]<<std::endl;
  }else if(action=="campaigncharge"){
   const int state=latestPlayer.weaponstate;
   const int charge=state==WEAPON_CHARGING?1:state==WEAPON_CHARGING_ALT?2:0;
   bool shot=false;
   for(int event:latestPlayer.events)shot|=event==EV_FIRE_WEAPON||event==EV_ALT_FIRE;
   std::cout<<"campaigncharge "<<latestPlayer.weapon<<' '<<charge<<' '<<latestPlayer.weaponChargeTime<<' '
            <<int(state==WEAPON_READY)<<' '<<int(shot)<<std::endl;
  }else if(action=="campaignstats"){
   std::cout<<"campaignstats "<<latestPlayer.weapon<<' '<<latestPlayer.saberHolstered<<' '<<latestPlayer.fd.saberAnimLevel<<' '
            <<latestPlayer.fd.forcePower<<' '<<latestPlayer.persistant[PERS_SCORE]<<' '<<latestPlayer.fd.forcePowerSelected<<' '
            <<latestPlayer.stats[STAT_HOLDABLE_ITEM]<<std::endl;
  }else if(action=="watchlife"){
   includeDeaths = true;
   std::cout<<"watchlife"<<std::endl;
  }else if(action=="seat"){
   std::cout<<"seat "<<latestPlayer.m_iVehicleNum<<' '<<latestPlayer.emplacedIndex;
   for(float coord:latestPlayer.origin)std::cout<<' '<<coord;
   std::cout<<std::endl;
  }else if(action=="shock"){
   std::cout<<"shock "<<latestPlayer.stats[STAT_ARMOR]<<' '<<latestPlayer.electrifyTime<<std::endl;
  }else if(action=="pose"){
   std::cout<<"pose "<<latestPlayer.legsAnim<<' '<<latestPlayer.torsoAnim<<' '
            <<latestPlayer.legsTimer<<' '<<latestPlayer.torsoTimer<<' '<<latestPlayer.weaponTime<<std::endl;
  }else if(action=="testlines"){
   inspectLines = true;
   std::cout<<"testlines "<<(lineFrame.empty()?"-":lineFrame)<<std::endl;
  }else if(action=="gaze"){
   inspectGaze = true;
   std::cout<<"gaze "<<(gazeFrame.empty()?"-":gazeFrame)<<std::endl;
  }else if(action=="impacts"){
   inspectImpacts = inspectArsenal = true;
   std::cout<<"impacts"<<std::endl;
  }else if(action=="arsenal"){
   inspectArsenal = true;
   std::cout << "arsenal " << latestPlayer.weapon << ' ' << latestPlayer.stats[STAT_WEAPONS] << ' ' << (arsenalFrame.empty()?"-":arsenalFrame) << std::endl;
  }else if(action=="saberlock"){
   std::cout<<"saberlock "<<snapshotTime<<' '<<latestPlayer.commandTime<<' '<<latestPlayer.clientNum<<' '
            <<latestPlayer.saberLockTime<<' '<<latestPlayer.saberLockFrame<<' '<<latestPlayer.saberLockEnemy<<' '
            <<latestPlayer.legsAnim<<' '<<latestPlayer.torsoAnim<<' '<<latestPlayer.forceHandExtend;
   for(float component:latestPlayer.velocity)std::cout<<' '<<component;
   std::cout<<std::endl;
  }else if(action=="speedstate"){
   inspectSpeed = true;
   std::cout<<"speedstate "<<snapshotTime<<' '<<latestPlayer.clientNum<<' '
            <<int((latestPlayer.fd.forcePowersActive & (1<<FP_SPEED))!=0)<<' '
            <<(speedFrame.empty()?"-":speedFrame)<<std::endl;
  }else if(action=="saberstate"){
   inspectSabers = true;
   std::cout<<"saberstate "<<snapshotTime<<' '<<latestPlayer.commandTime<<' '<<latestPlayer.clientNum<<' '
            <<latestPlayer.saberMove<<' '<<ProbeBladeMove(latestPlayer.saberMove)<<' '<<latestPlayer.saberBlocked<<' '
            <<latestPlayer.weaponTime<<' '<<latestPlayer.torsoAnim<<' '<<latestPlayer.torsoTimer<<' '
            <<(saberFrame.empty()?"-":saberFrame)<<std::endl;
  }else if(action=="blockchecksum"){
   std::string hex;request>>hex;
   if(hex.empty()||hex.size()%8||hex.size()>MAX_MSGLEN*2||hex.find_first_not_of("0123456789abcdef")!=std::string::npos)return 2;
   for(size_t i=0;i<hex.size();i+=2)output[i/2]=static_cast<byte>(std::stoi(hex.substr(i,2),nullptr,16));
   std::cout<<"blockchecksum "<<Com_BlockChecksum(output.data(),static_cast<int>(hex.size()/2))<<std::endl;
  }else if(action=="prime"||action=="enter"||action=="aim"||action=="disconnect"||action=="spawn"||action=="undo"||action=="follow"||action=="select"||action=="activate"||action=="pure"||action=="campaign"||action=="setviewpos"||action=="equip"||action=="physgun"||action=="move"||action=="use"||action=="look"||aimedCommand||action=="npcspawn"||action=="endgrip"||action=="cleanup"||action=="space_height"||action=="notarget"||action=="toolmode"||action=="toolshot"||action=="gunshot"||action=="npcweapon"||action=="npcfire"||action=="npcammo"||action=="npcsupply"||action=="npcteam"||action=="npctarget"||action=="npchealth"||action=="npcarmor"||action=="npcorder"||action=="npcdistance"||action=="revert"||action=="god"||action=="kill"||action=="copy"||action=="paste"){
   byte data[MAX_PACKETLEN]{};msg_t message;MSG_Init(&message,data,sizeof data);
   MSG_WriteLong(&message,serverId);MSG_WriteLong(&message,clc.netchan.incomingSequence);MSG_WriteLong(&message,clc.serverCommandSequence);
   // As in CL_WritePacket, a missing datagram must not strand a selection
   // or skip an action. Preserve the sequence number on every retransmit.
   for(int seq=clc.reliableAcknowledge+1;seq<=clc.reliableSequence;++seq){
    MSG_WriteByte(&message,clc_clientCommand);MSG_WriteLong(&message,seq);
    MSG_WriteString(&message,clc.reliableCommands[seq&(MAX_RELIABLE_COMMANDS-1)]);
   }
   if(action=="enter"||action=="aim"||action=="physgun"||action=="move"||action=="use"||action=="look"||aimedCommand||action=="toolshot"||action=="gunshot"){
    if(!serverId)return 2;
    usercmd_t zero{},idle{};idle.weapon=WP_SABER;
    if(action=="aim"){
     int yawOffset;if(!(request>>yawOffset)||yawOffset< -180||yawOffset>180||!snapshotTime)return 2;
     float pitch=35;request>>std::ws;
     if(!request.eof()&&(!(request>>pitch)||!(pitch>=0&&pitch<=89)))return 2;
     idle.serverTime=snapshotTime;
     idle.angles[PITCH]=ANGLE2SHORT(pitch)-latestPlayer.delta_angles[PITCH];
     idle.angles[YAW]=ANGLE2SHORT(latestPlayer.viewangles[YAW]+yawOffset)-latestPlayer.delta_angles[YAW];
    }
    if(action=="physgun"){
     int number,buttons;
     float lift, targetHeight=0;
     if(!snapshotTime||!(request>>number>>buttons>>lift)||buttons<0||buttons>3||!std::isfinite(lift)||std::fabs(lift)>45)return 2;
     request>>std::ws;
     if(!request.eof()&&(number<0||!(request>>targetHeight)||!std::isfinite(targetHeight)||std::fabs(targetHeight)>64))return 2;
     idle.weapon=WP_PHYSGUN;idle.serverTime=snapshotTime;
     if(buttons&1)idle.buttons|=BUTTON_ATTACK;
     if(buttons&2)idle.buttons|=BUTTON_ALT_ATTACK;
     vec3_t angles;VectorCopy(latestPlayer.viewangles,angles);
     if(number>=0){
      const auto target=std::find_if(latestProps.begin(),latestProps.end(),[number](const PropTarget&prop){return prop.number==number;});
      if(target==latestProps.end())return 2;
      vec3_t eye,direction;VectorCopy(latestPlayer.origin,eye);eye[2]+=latestPlayer.viewheight;
      VectorSubtract(target->center,eye,direction);
      direction[2]+=targetHeight;
      vectoangles(direction,angles);
     }
     angles[PITCH]-=lift;
     for(int a=0;a<3;++a)idle.angles[a]=ANGLE2SHORT(angles[a])-latestPlayer.delta_angles[a];
    }
    if(action=="use"||action=="look"||aimedCommand||action=="toolshot"||action=="gunshot"){
     vec3_t target,eye,direction,angles;
     int trigger=0;
     int slot = latestPlayer.weapon;
     if(action=="gunshot" && (!(request>>slot) || slot<=WP_NONE || slot>=WP_NUM_WEAPONS))return 2;
     if(action!="use"&&action!="look"&&!aimedCommand&&(!(request>>trigger)||trigger<0||trigger>2))return 2;
     if(!snapshotTime||!(request>>target[0]>>target[1]>>target[2])||
        !std::all_of(target,target+3,[](float value){return std::isfinite(value);}))return 2;
     VectorCopy(latestPlayer.origin,eye);eye[2]+=latestPlayer.viewheight;
     VectorSubtract(target,eye,direction);vectoangles(direction,angles);
     idle.weapon=action=="toolshot"?WP_TOOLGUN:slot;idle.serverTime=snapshotTime;
     // A delayed snapshot must not turn a click into several automatic
     // shots. The aim and release commands still catch up to server time.
     if(action=="toolshot"&&trigger)idle.serverTime=std::min(snapshotTime,latestPlayer.commandTime+50);
     idle.buttons=action=="use"?BUTTON_USE:trigger==1?BUTTON_ATTACK:trigger==2?BUTTON_ALT_ATTACK:0;
     if(action=="forcepull") idle.generic_cmd=GENCMD_FORCE_PULL;
     if(action=="forcepush") idle.generic_cmd=GENCMD_FORCE_THROW;
     if(action=="forcespeed") idle.generic_cmd=GENCMD_FORCE_SPEED;
     if(action=="forcesight") idle.generic_cmd=GENCMD_FORCE_SEEING;
     if(action=="forceheal") idle.generic_cmd=GENCMD_FORCE_HEAL;
     if(action=="holster") idle.generic_cmd=GENCMD_SABERSWITCH;
     if(action=="stance") idle.generic_cmd=GENCMD_SABERATTACKCYCLE;
     if(action=="duel") idle.generic_cmd=GENCMD_ENGAGE_DUEL;
     if(action=="shield") idle.generic_cmd=GENCMD_USE_FIELD;
     for(int a=0;a<3;++a)idle.angles[a]=ANGLE2SHORT(angles[a])-latestPlayer.delta_angles[a];
    }
    // A real usercmd can move and aim or attack on the same frame.
    // Keep the old stationary shot syntax for existing scenarios.
    if(action=="gunshot")request>>std::ws;
    if(action=="move"||(action=="gunshot"&&!request.eof())){
     int forward,right,up,maxStep=0;
     if(!snapshotTime||!(request>>forward>>right>>up)||
        forward< -127||forward>127||right< -127||right>127||up< -127||up>127)return 2;
     request>>std::ws;
     if(!request.eof()&&(!(request>>maxStep)||maxStep<1||maxStep>200))return 2;
     if(action=="move"){
      idle.weapon=latestPlayer.weapon;idle.serverTime=snapshotTime;
      for(int a=0;a<3;++a)idle.angles[a]=ANGLE2SHORT(latestPlayer.viewangles[a])-latestPlayer.delta_angles[a];
     }
     if(maxStep)idle.serverTime=std::min(idle.serverTime,latestPlayer.commandTime+maxStep);
     idle.forwardmove=forward;idle.rightmove=right;idle.upmove=up;
    }
    MSG_WriteByte(&message,clc_moveNoDelta);MSG_WriteByte(&message,1);
    const auto*latest=clc.serverCommands[clc.serverCommandSequence&(MAX_RELIABLE_COMMANDS-1)];
    MSG_WriteDeltaUsercmdKey(&message,clc.checksumFeed^clc.netchan.incomingSequence^ProbeHash(latest),&zero,&idle);
   }else if(action!="prime"){
    std::string text=action=="undo"?"jar_undo":"disconnect";
    if(action=="cleanup")text="jar_cleanup";
    if(action=="toolmode"){
     int mode;if(!(request>>mode)||mode<0||mode>255)return 2;
     text="jar_tool "+std::to_string(mode);
    }
    if(action=="endgrip")text="npc kill test_grip";
    if(action=="npcspawn"){
     std::string kind;
     if(request>>kind){
      if(kind!="swoop")return 2;
      text="npc spawn vehicle swoop";
     }else text="npc spawn stormtrooper2";
    }
    if(action=="notarget"||action=="god"||action=="kill")text=action;
    if(action=="spawn"){
     unsigned id;if(!(request>>id)||!id)return 2;
     text="jar_spawn "+std::to_string(id);
    }
    if(action=="equip"){
     unsigned id;if(!(request>>id)||!id)return 2;
     text="jar_equip "+std::to_string(id);
    }
    if(action=="setviewpos"){
     int x,y,z,yaw;
     if(!(request>>x>>y>>z>>yaw))return 2;
     text="setviewpos "+std::to_string(x)+' '+std::to_string(y)+' '+std::to_string(z)+' '+std::to_string(yaw);
    }
    if(action=="follow"){
     int slot;if(!(request>>slot)||slot<0||slot>=MAX_CLIENTS||slot==clc.clientNum)return 2;
     text="follow "+std::to_string(slot);
    }
    if(action=="select"){
     int number;if(!(request>>number))return 2;
     const auto target=std::find_if(latestProps.begin(),latestProps.end(),[number](const PropTarget&prop){return prop.number==number;});
     if(target==latestProps.end())return 2;
     vec3_t eye,direction;VectorCopy(latestPlayer.origin,eye);eye[2]+=latestPlayer.viewheight;
     VectorSubtract(target->center,eye,direction);if(VectorNormalize(direction)<1)return 2;
     char ray[160];
     Com_sprintf(ray,sizeof ray,"jar_select ray_%.4f_%.4f_%.4f_%.6f_%.6f_%.6f",
      eye[0],eye[1],eye[2],direction[0],direction[1],direction[2]);
     selectedEntity=-1;selectedIdentity=selectedCatalog=0;selectedMass=0;
     selectedHealth=0;selectedArmor=-1;
     orderIdentity=orderRevision=0;orderMode=orderLeader=-1;orderDistance=0;
     teamIdentity=0;faction=targetTeam=-1;
     loadoutIdentity=0;loadoutWeapon=0;loadoutMode=loadoutManual=-1;loadoutAmmo=0;
     text=ray;
    }
    if(action=="npcorder"||action=="npcdistance"){
     unsigned revision,identity;std::string value;
     if(!(request>>revision>>value>>identity)||!identity||value.empty()||value.size()>24||
        value.find_first_not_of("0123456789.eE+-")!=std::string::npos)return 2;
     text="jar_property "+action+'_'+std::to_string(revision)+'_'+value+' '+std::to_string(identity);
    }
    if(action=="npcarmor"){
     int expected,value;unsigned identity;
     if(!(request>>expected>>value>>identity)||!identity||expected<0||value<0)return 2;
     text="jar_property npcarmor_"+std::to_string(expected)+'_'+std::to_string(value)+' '+std::to_string(identity);
    }
    if(action=="npchealth"){
     int value;unsigned identity;
     if(!(request>>value>>identity)||!identity||value<=0||value>32767)return 2;
     text="jar_property health_"+std::to_string(value)+' '+std::to_string(identity);
    }
    if(action=="npcteam"||action=="npctarget"){
     int expected,value;unsigned identity;
     if(!(request>>expected>>value>>identity)||!identity||expected<0||expected>3||value<0||value>3)return 2;
     text="jar_property "+action+'_'+std::to_string(expected)+'_'+std::to_string(value)+' '+std::to_string(identity);
    }
    if(action=="npcammo"||action=="npcsupply"){
     int weapon,expected=0,value;unsigned identity;
     if(!(request>>weapon)||weapon<=WP_NONE||weapon>=WP_NUM_WEAPONS)return 2;
     const bool amount=action=="npcammo";
     if(amount&&(!(request>>expected)||expected < -1))return 2;
     if(!(request>>value>>identity)||!identity||(amount?value < -1:value<0||value>1))return 2;
     text="jar_property "+action+'_'+std::to_string(weapon)+'_';
     if(amount)text+=std::to_string(expected)+'_';
     text+=std::to_string(value)+' '+std::to_string(identity);
    }
    if(action=="npcfire"){
     int weapon,mode;unsigned identity;
     if(!(request>>weapon>>mode>>identity)||weapon<=WP_NONE||weapon>=WP_NUM_WEAPONS||mode<0||mode>2||!identity)return 2;
     text="jar_property npcfire_"+std::to_string(weapon)+'_'+std::to_string(mode)+' '+std::to_string(identity);
    }
    if(action=="npcweapon"||action=="copy"||action=="paste"||action=="revert"){
     unsigned identity;
     int weapon=0;
     if(action=="npcweapon"&&(!(request>>weapon)||weapon<=WP_NONE||weapon>=WP_NUM_WEAPONS))return 2;
     if(!(request>>identity)||!identity)return 2;
     text="jar_property "+(action=="npcweapon"?"weapon_"+std::to_string(weapon):action=="revert"?"property_undo":action)+' '+std::to_string(identity);
    }
    if(action=="activate"){
     unsigned identity;if(!(request>>identity)||!identity||identity!=selectedIdentity)return 2;
     text="jar_property activate "+std::to_string(identity);
    }
    if(action=="space_height"){
     unsigned height;if(!(request>>height)||height<8||height>8192||!selectedIdentity)return 2;
     text="jar_property controller_space_height_"+std::to_string(height)+' '+std::to_string(selectedIdentity);
    }
    if(action=="campaign"){
     std::string command;std::getline(request,command);
     const bool equipment=command==" jar_loadout show"||
      (command.rfind(" jar_loadout ",0)==0&&command.find_first_not_of("0123456789 ",13)==std::string::npos);
     const bool rules=command.rfind(" jar_campaign_restart ",0)==0||command.rfind(" jar_campaign_apply ",0)==0;
     if(command.size()>140||(!equipment&&command.rfind(" jar_campaign_",0)!=0)||
        command.find_first_not_of(rules?"abcdefghijklmnopqrstuvwxyz_0123456789 :":"abcdefghijklmnopqrstuvwxyz_0123456789 ")!=std::string::npos)return 2;
     text=command.substr(1);
    }
    if(action=="pure"){
     std::string proof;std::getline(request,proof);
     if(!pureServer||proof.empty()||proof.size()>MAX_INFO_VALUE-4||proof.find_first_not_of("0123456789-@ ")!=std::string::npos)return 2;
     text="cp"+proof;
    }
    if(clc.reliableSequence-clc.reliableAcknowledge>=MAX_RELIABLE_COMMANDS-1)return 2;
    const auto command=++clc.reliableSequence;
    Q_strncpyz(clc.reliableCommands[command&(MAX_RELIABLE_COMMANDS-1)],text.c_str(),MAX_STRING_CHARS);
    MSG_WriteByte(&message,clc_clientCommand);MSG_WriteLong(&message,command);MSG_WriteString(&message,text.c_str());
   }
   if(message.overflowed||message.cursize+4>=FRAGMENT_SIZE)return 2;
   CL_Netchan_Transmit(&clc.netchan,&message);ProbePacket();
  }else if(action=="read"){
   std::string hex;request>>hex;
   if(hex.size()<8||hex.size()>MAX_PACKETLEN*2||hex.size()%2||hex.find_first_not_of("0123456789abcdef")!=std::string::npos)return 2;
   for(size_t i=0;i<hex.size();i+=2)output[i/2]=static_cast<byte>(std::stoi(hex.substr(i,2),nullptr,16));
   msg_t message;MSG_InitOOB(&message,output.data(),static_cast<int>(output.size()));message.cursize=static_cast<int>(hex.size()/2);
   if(!CL_Netchan_Process(&clc.netchan,&message)){std::cout<<"partial"<<std::endl;continue;}
   MSG_Bitstream(&message);
   const int acknowledged=MSG_ReadLong(&message);
   if(acknowledged<0||acknowledged>clc.reliableSequence)return 3;
   clc.reliableAcknowledge=std::max(clc.reliableAcknowledge,acknowledged);
   // Ignore standalone directory announcements. A late joiner must
   // still get the directory before the baselines in this message.
   std::string response="message",dropReason,gameDir;
   for(;;){
    const int command=MSG_ReadByte(&message);
    if(command==svc_EOF)break;
    if(command==svc_nop||command==svc_mapchange)continue;
    if(command==svc_setgame){gameDir=MSG_ReadString(&message);continue;}
    if(command==svc_serverCommand){
     const int sequence=MSG_ReadLong(&message);const char*text=MSG_ReadString(&message);
     if(sequence>clc.serverCommandSequence){
      clc.serverCommandSequence=sequence;Q_strncpyz(clc.serverCommands[sequence&(MAX_RELIABLE_COMMANDS-1)],text,MAX_STRING_CHARS);
      if(!strncmp(text,"jarstatus ",10))std::cerr<<text<<std::endl;
      if(!strncmp(text,"jar_skipvote ",13))std::cerr<<text<<std::endl;
      if(!strncmp(text,"jar_mission \"",13)||!strncmp(text,"jar_loadout \"",13)||
         !strncmp(text,"jar_rules ",10))std::cerr<<text<<std::endl;
      // Observe campaign progress without recording general chat or slot contents.
      if(!strncmp(text,"jar_goals ",10)||!strncmp(text,"jar_moregoals ",14))
       std::cerr<<text<<std::endl;
      if(!strcmp(text,"cp \"Hold USE to revive your teammate.\"")||
         !strcmp(text,"cp \"Security key required\"")||
         !strcmp(text,"cp \"Security key acquired\"")||
         !strcmp(text,"cp \"Reviving teammate...\"")||
         !strcmp(text,"cp \"Repeated failure. The host can restart the mission or load another save from Campaign.\"")||
         !strcmp(text,"cp \"Repeated failure. The host can load another save from Campaign.\""))
       std::cerr<<text<<std::endl;
      if(!strncmp(text,"jar_campaign_slots ",19))std::cerr<<"jar_campaign_slots received"<<std::endl;
      if(!strcmp(text,"cp \"Forward crossing\""))++forwardCrossings;
      if(!strcmp(text,"cp \"Reverse crossing\""))++reverseCrossings;
      if(!strcmp(text,"cp \"Searchlight detected you\""))++searchlightNotices;
      if(strstr(text,"print \"Private duels are unavailable during the campaign.")==text)++duelRefusals;
      if(!strncmp(text,"jarstats ",9))sandboxOwned=atoi(text+9);
      if(!strncmp(text,"jarequip ",9))equippedWeapon=atoi(text+9);
      if(!strncmp(text,"jartool ",8))activeTool=atoi(text+8);
      if(!strncmp(text,"disconnect ",11))dropReason=text;
      if(!strncmp(text,"cs ",3)){
       std::istringstream fields(text+3);int index;
       if(fields>>index&&(index==CS_SERVERINFO||index==CS_GAME_VERSION||index==CS_ITEMS||index==CS_MUSIC||(index>=CS_SOUNDS&&index<CS_SOUNDS+MAX_SOUNDS)
                         ||(index>=CS_EFFECTS&&index<CS_EFFECTS+MAX_FX)
                         ||(index>=CS_PLAYERS&&index<CS_PLAYERS+MAX_CLIENTS)
                         ||(index>=CS_MODELS&&index<CS_MODELS+MAX_MODELS)
                         ||(index>=CS_BSP_MODELS&&index<CS_BSP_MODELS+MAX_SUB_BSP)
                         ||(index>=constructStyle&&index<constructStyle+3))){
        const std::string update(text);const auto begin=update.find('"'),end=update.rfind('"');
        if(begin==std::string::npos||begin==end)return 3;
        config(index,update.substr(begin+1,end-begin-1).c_str());
       }
      }
      if(!strncmp(text,"jarnpcorder ",12)){
       std::istringstream fields(text+12);
       if(!(fields>>orderIdentity>>orderRevision>>orderMode>>orderDistance>>orderLeader))return 3;
      }
      if(!strncmp(text,"jarnpcteams ",12)){
       std::istringstream fields(text+12);
       if(!(fields>>teamIdentity>>faction>>targetTeam))return 3;
      }
      if(!strncmp(text,"jarnpcloadout ",14)){
       std::istringstream fields(text+14);
       if(!(fields>>loadoutIdentity>>loadoutWeapon))return 3;
       if(!(fields>>loadoutMode))loadoutMode=-1;
       if(!(fields>>loadoutManual>>loadoutAmmo)){loadoutManual=-1;loadoutAmmo=0;}
      }
      if(!strncmp(text,"jarselection ",13)){
       std::istringstream fields(text+13);int frame,frameCount,kind,capabilities,frozen,noGravity;
       if(!(fields>>selectedEntity>>frame>>frameCount>>selectedIdentity>>kind>>selectedCatalog>>capabilities>>frozen>>noGravity>>selectedMass))return 3;
       int quantity,gravity,friction;float x,y,z,pitch,yaw,roll;
       selectedHealth=0;selectedArmor=-1;
       if(fields>>selectedHealth>>quantity>>x>>y>>z>>pitch>>yaw>>roll>>gravity>>friction){
        if(!(fields>>selectedArmor))selectedArmor=-1;
       }
      }
     }
     continue;
    }
    if(command==svc_gamestate){
     clc.serverCommandSequence=MSG_ReadLong(&message);
     // The old map's clock, actor numbers and delta baselines no
     // longer describe this gamestate. Enter without a movement time.
     serverId = snapshotTime = 0;
     latestPlayer = {};
     latestProps.clear();
     arsenalFrame.clear();
     saberFrame.clear();
     speedFrame.clear();
     lineFrame.clear();
     gazeFrame.clear();
     mountFrame.clear();
     std::fill(baselines.begin(), baselines.end(), entityState_t{});
     equippedWeapon = selectedHealth = 0;
     activeTool = selectedEntity = selectedArmor = -1;
     selectedIdentity = selectedCatalog = teamIdentity = loadoutIdentity = 0;
     selectedMass = 0;
     faction = targetTeam = orderMode = orderLeader = -1;
     orderIdentity = orderRevision = 0;
     orderDistance = 0;
     loadoutWeapon = loadoutAmmo = 0;
     loadoutMode = loadoutManual = -1;
     forwardCrossings = reverseCrossings = searchlightNotices = duelRefusals = 0;
     sandboxOwned = -1;
     campaignRules.clear();registeredItems.clear();gameVersion.clear();
     std::string map;int protocol=0,count=0;music.clear();bspModels.fill({});sounds.fill({});effects.fill({});models.fill({});playerInfo.fill({});
     constructLight.fill({});switchClicks=previousSwitchEvent=0;
     for(;;){
      const int field=MSG_ReadByte(&message);
      if(field==svc_EOF)break;
      if(field==svc_configstring){
       const int index=MSG_ReadShort(&message);const char*value=MSG_ReadBigString(&message);
       if(index<0||index>=MAX_CONFIGSTRINGS)return 3;
       if(index==CS_SYSTEMINFO){
        serverId=atoi(Info_ValueForKey(value,"sv_serverid"));
        pureServer=atoi(Info_ValueForKey(value,"sv_pure"))!=0;
        pakNames=Info_ValueForKey(value,"sv_pakNames");
        pakSums=Info_ValueForKey(value,"sv_paks");
       }
       if(index==CS_SERVERINFO){map=Info_ValueForKey(value,"mapname");protocol=atoi(Info_ValueForKey(value,"protocol"));}
       config(index,value);
      }else if(field==svc_baseline){
       const int index=MSG_ReadBits(&message,GENTITYNUM_BITS);entityState_t empty{};
       if(index<0||index>=ENTITYNUM_WORLD||++count>ENTITYNUM_WORLD)return 3;
       MSG_ReadDeltaEntity(&message,&empty,&baselines[index],index);
      }else return 3;
     }
     clc.clientNum=MSG_ReadLong(&message);clc.checksumFeed=MSG_ReadLong(&message);
     if(MSG_ReadShort(&message)!=0||clc.clientNum<0||clc.clientNum>=MAX_CLIENTS||!serverId||protocol!=PROTOCOL_VERSION)return 3;
     sectionFixture=map=="jar_wire_section";
     constructMap=map=="gm_construct";
     response="gamestate "+map+" "+(gameDir.empty()?"-":gameDir)+" "+std::to_string(clc.clientNum)+" "+std::to_string(count)+" "+ProbeValue(music)+" "+ProbeBspSlots(bspModels);
     if(constructMap)
      for(const auto& value:constructLight)response+=' '+ProbeValue(value);
     continue;
    }
    if(command==svc_snapshot){
     const int time=MSG_ReadLong(&message),delta=MSG_ReadByte(&message),flags=MSG_ReadByte(&message),length=MSG_ReadByte(&message);
     if(delta||length<0||length>MAX_MAP_AREA_BYTES)return 3;
     byte areas[MAX_MAP_AREA_BYTES]{};MSG_ReadData(&message,areas,length);
     playerState_t player{};MSG_ReadDeltaPlayerstate(&message,nullptr,&player);
     if(player.m_iVehicleNum){playerState_t vehicle{};MSG_ReadDeltaPlayerstate(&message,nullptr,&vehicle,qtrue);}
     int count=0,last=-1;
     std::string lights,props,sections,speakers,torches,unclassified,bobbers,brushes,furniture,lifts,pickups,scenery,dust,searchlights;
     std::string constructMirror,portablePortals,angularMovers,sandboxActors,gunEndpoints,gelPatches;
     std::vector<PropTarget> propTargets;
     std::array<int,MAX_CLIENTS> teleports;
     teleports.fill(-1);
     if(inspectArsenal)arsenalFrame.clear();
     if(inspectSabers)saberFrame.clear();
     if(inspectSpeed)speedFrame.clear();
     if(inspectLines)lineFrame.clear();
     if(inspectGaze)gazeFrame.clear();
     if(inspectMounts)mountFrame.clear();
     for(;;){
      const int index=MSG_ReadBits(&message,GENTITYNUM_BITS);
      if(index==ENTITYNUM_NONE)break;
      if(index<=last||index>=ENTITYNUM_WORLD)return 3;
      entityState_t current{};MSG_ReadDeltaEntity(&message,&baselines[index],&current,index);++count;last=index;
      if(index<MAX_CLIENTS)teleports[index]=(current.eFlags&EF_TELEPORT_BIT)!=0;
      const bool active=serverId&&!(flags&SNAPFLAG_NOT_ACTIVE);
      if(inspectSpeed && active && (current.eType==ET_NPC || current.eType==ET_PLAYER)){
       if(!speedFrame.empty())speedFrame+=';';
       speedFrame+=std::to_string(index)+','+std::to_string((current.forcePowersActive & (1<<FP_SPEED))!=0);
      }
      if(inspectSabers&&active){
       if(current.eType==ET_PLAYER||current.eType==ET_NPC){
        if(!saberFrame.empty())saberFrame+=';';
        saberFrame+="actor,"+std::to_string(index)+','+std::to_string(current.saberMove)+','+
                    ProbeBladeMove(current.saberMove)+','+std::to_string(current.torsoAnim)+','+
                    std::to_string(current.fireflag);
       }else if(current.eType==ET_EVENTS+EV_SABER_BLOCK||current.eType==ET_EVENTS+EV_SABER_HIT){
        if(!saberFrame.empty())saberFrame+=';';
        saberFrame+=current.eType==ET_EVENTS+EV_SABER_BLOCK?"clash,":"hit,";
        saberFrame+=std::to_string(index)+','+std::to_string(current.otherEntityNum2)+','+
                    std::to_string(current.otherEntityNum)+','+std::to_string(current.weapon)+','+std::to_string(current.legsAnim);
        for(float coord:current.pos.trBase)saberFrame+=','+std::to_string(coord);
       }
      }
      // Decode the existing debug draw events, including d_npcai's
      // commander-to-member lines. This uses the normal wire snapshot.
      if(inspectLines && active && current.eType==ET_EVENTS+EV_TESTLINE) {
       if(!lineFrame.empty())lineFrame+=';';
       lineFrame+=std::to_string(index)+','+std::to_string(current.weapon)+','+std::to_string(current.time2);
       for(float coord:current.origin)lineFrame+=','+std::to_string(coord);
       for(float coord:current.origin2)lineFrame+=','+std::to_string(coord);
      }
      if(inspectMounts && active && current.eType==ET_NPC && current.m_iVehicleNum) {
       if(!mountFrame.empty())mountFrame+=';';
       mountFrame+=std::to_string(index)+','+std::to_string(current.m_iVehicleNum)+','+std::to_string(current.owner);
      }
      if(inspectGaze && active && ((current.eType==ET_NPC && current.hasLookTarget) ||
         (current.eType==ET_GENERAL && !current.modelindex))) {
       if(!gazeFrame.empty())gazeFrame+=';';
       gazeFrame+=std::to_string(index)+','+std::to_string(current.eType==ET_NPC?current.lookTarget:-1);
       for(float coord:current.pos.trBase)gazeFrame+=','+std::to_string(coord);
      }
      if(inspectArsenal && active) {
       const bool panel=current.eType==ET_INVISIBLE && current.time2==JAR_CAMPAIGN_VIEW_TAG && (current.frame&JAR_VIEW_TURRET);
       const bool tie=current.modelindex>0 && current.modelindex<MAX_MODELS &&
        models[current.modelindex]=="models/map_objects/ships/tie_fighter.md3" && !(current.eFlags&EF_NODRAW);
       const bool shield=current.eType==ET_SPECIAL && current.modelindex==HI_SHIELD;
       // The missile keeps its entity number when it becomes the impact
       // event. Match the recipient even after the shooter disconnects.
       const int hit = current.event & ~EV_EVENT_BITS;
       const bool impact=inspectImpacts && current.eType==ET_GENERAL &&
        (hit==EV_MISSILE_HIT || hit==EV_MISSILE_MISS || hit==EV_MISSILE_MISS_METAL);
       const char *kind = impact?"impact":shield?"shield":panel?"panel":tie?"tie":current.eType==ET_PLAYER?"player":current.eType==ET_NPC?"npc":current.eType==ET_MISSILE?"missile":
        current.eType==ET_ITEM?"item":current.eType==ET_EVENTS+EV_DISRUPTOR_MAIN_SHOT?"beam":
        current.eType==ET_EVENTS+EV_DISRUPTOR_SNIPER_SHOT?"sniper":NULL;
       if(kind) {
        if(!arsenalFrame.empty())arsenalFrame+=';';
        arsenalFrame+=std::string(kind)+','+std::to_string(index)+','+std::to_string(current.weapon)+','+std::to_string(current.pos.trType)+','+std::to_string(current.modelindex);
        for(float coord:current.pos.trBase)arsenalFrame+=','+std::to_string(coord);
        if(impact) {
         arsenalFrame+=','+std::to_string(hit==EV_MISSILE_HIT?current.otherEntityNum:-1);
        }else if(shield) {
         // CreateShield packs the facing, height and spans into time2.
         // ShieldPain sets trickedentindex while the field flickers.
         arsenalFrame+=','+std::to_string(current.owner)+','+std::to_string(current.time2)+','+std::to_string(current.solid);
         arsenalFrame+=','+std::to_string((current.eFlags&EF_NODRAW)!=0)+','+std::to_string(current.trickedentindex);
        }else if(panel) {
         // Match the operator's actual view, independent of player body angles.
         for(float coord:current.origin2)arsenalFrame+=','+std::to_string(coord);
         for(float angle:current.apos.trBase)arsenalFrame+=','+std::to_string(angle);
         arsenalFrame+=','+std::to_string(current.otherEntityNum)+','+std::to_string(current.health)+','+std::to_string(current.owner);
        }else if(current.eType==ET_NPC){
         arsenalFrame+=','+std::to_string(current.teamowner)+','+std::to_string(current.NPC_class);
         arsenalFrame+=','+std::to_string(current.surfacesOn)+','+std::to_string(current.surfacesOff);
         arsenalFrame+=','+std::to_string(current.legsAnim)+','+std::to_string(current.torsoAnim);
         arsenalFrame+=','+std::to_string(current.eFlags)+','+std::to_string(current.saberHolstered);
         for(float angle:current.apos.trBase)arsenalFrame+=','+std::to_string(angle);
         arsenalFrame+=','+std::to_string((current.powerups & (1 << PW_CLOAKED)) != 0);
         if(current.NPC_class==CLASS_RANCOR)
          arsenalFrame+=','+std::to_string(current.loopSound)+','+std::to_string(current.iModelScale);
        }else if(current.eType==ET_MISSILE){
         arsenalFrame+=','+std::to_string(current.pos.trTime);
         for(float coord:current.pos.trDelta)arsenalFrame+=','+std::to_string(coord);
         arsenalFrame+=','+std::to_string((current.eFlags&EF_ALT_FIRING)!=0)+','+std::to_string(current.generic1);
        }else if(current.eType==ET_EVENTS+EV_DISRUPTOR_MAIN_SHOT||current.eType==ET_EVENTS+EV_DISRUPTOR_SNIPER_SHOT){
         arsenalFrame+=','+std::to_string(current.eventParm);
        }
       }
      }
      if(sectionFixture&&active&&JAR_MP_PortalGunEndpoint(&current)){
       if(!gunEndpoints.empty())gunEndpoints+=';';
       gunEndpoints+=std::to_string(index)+','+std::to_string(current.bolt2)+','+std::to_string(current.otherEntityNum);
       for(float coord:current.pos.trBase)gunEndpoints+=','+std::to_string(coord);
       for(float coord:current.origin2)gunEndpoints+=','+std::to_string(coord);
       for(float angle:current.apos.trBase)gunEndpoints+=','+std::to_string(angle);
       for(float angle:current.angles2)gunEndpoints+=','+std::to_string(angle);
      }
      if(sectionFixture&&active&&JAR_MP_GelPatch(&current)){
       if(!gelPatches.empty())gelPatches+=';';
       gelPatches+=std::to_string(index)+','+std::to_string(current.bolt2)+','+std::to_string(current.time);
       for(float coord:current.pos.trBase)gelPatches+=','+std::to_string(coord);
       for(float normal:current.origin2)gelPatches+=','+std::to_string(normal);
      }
      const bool sectionRoot=current.eType==ET_MOVER&&current.generic1==255;
      const bool owned=current.otherEntityNum>=MAX_CLIENTS&&current.otherEntityNum<ENTITYNUM_WORLD;
      const bool speaker=current.eType==ET_SPEAKER&&owned;
      if(constructMap&&active&&current.eType==ET_PORTAL&&VectorCompare(current.pos.trBase,current.origin2)){
       constructMirror=std::to_string(index);
       for(float coordinate:current.pos.trBase)constructMirror+=','+std::to_string(coordinate);
      }
      if(constructMap&&active&&current.eType==ET_SPEAKER&&current.eventParm>0&&current.eventParm<MAX_SOUNDS&&
         sounds[current.eventParm]=="sound/jg/gm_construct/room_switch.wav"){
       if((current.event&~EV_EVENT_BITS)==EV_GENERAL_SOUND&&current.event!=previousSwitchEvent)++switchClicks;
       previousSwitchEvent=current.event;
      }
      if(sectionFixture&&current.eType==ET_NPC){
       PropTarget target{};target.number=index;VectorCopy(current.pos.trBase,target.center);
       propTargets.push_back(target);
       if(!sandboxActors.empty())sandboxActors+=';';
       sandboxActors+=std::to_string(index)+','+std::to_string(current.eFlags);
       for(float coordinate:current.pos.trBase)sandboxActors+=','+std::to_string(coordinate);
      }
      const bool torch=sectionFixture&&current.eType==ET_FX&&owned;
      const bool bobber=sectionFixture&&current.eType==ET_MOVER&&!sectionRoot&&owned&&current.pos.trType==TR_SINE;
      const bool breakable=sectionFixture&&current.eType==ET_MOVER&&current.generic1==249&&owned;
      const bool lift=sectionFixture&&current.eType==ET_MOVER&&!sectionRoot&&owned&&!bobber&&!breakable;
      const bool pickup=sectionFixture&&current.eType==ET_ITEM&&owned;
      const bool scenic=sectionFixture&&JAR_MP_SectionScenery(&current);
      const bool dustEvent=sectionFixture&&owned&&current.eType==ET_EVENTS+EV_PLAY_EFFECT_ID&&
        current.eventParm>0&&current.eventParm<MAX_FX&&!Q_stricmp(effects[current.eventParm].c_str(),"chunks/dustFall.efx");
      if(active&&sectionRoot){
       if(current.solid!=SOLID_BMODEL){
        std::cerr<<"Portable BSP root arrived without a solid brush model\n";return 3;
       }
       if(!sections.empty())sections+=';';
       sections+=std::to_string(index)+','+std::to_string(current.modelindex);
       for(float coord:current.pos.trBase)sections+=','+std::to_string(coord);
       sections+=','+std::to_string(current.apos.trBase[YAW]);
      }
      if(active&&speaker){
       if(current.loopSound<=0||current.loopSound>=MAX_SOUNDS||current.loopSound!=current.eventParm||
          current.loopIsSoundset||sounds[current.loopSound].empty()){
        std::cerr<<"Portable speaker arrived without its localized native sound configstring\n";return 3;
       }
       if(!speakers.empty())speakers+=';';
       speakers+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+
        std::to_string(current.loopSound)+','+ProbeValue(sounds[current.loopSound]);
       for(float coord:current.pos.trBase)speakers+=','+std::to_string(coord);
      }
      if(active&&torch){
       const int effect=current.modelindex,sound=current.loopSound;
       if(effect<=0||effect>=MAX_FX||effects[effect].empty()||sound<=0||sound>=MAX_SOUNDS||
          sounds[sound].empty()||current.loopIsSoundset||current.modelindex2!=FX_STATE_CONTINUOUS||
          current.speed!=200||current.time!=0){
        std::cerr<<"Portable torch arrived without its native effect, loop or cadence\n";return 3;
       }
       if(!torches.empty())torches+=';';
       torches+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+
        std::to_string(effect)+','+ProbeValue(effects[effect])+','+std::to_string(sound)+','+ProbeValue(sounds[sound]);
       for(float coord:current.pos.trBase)torches+=','+std::to_string(coord);
       vec3_t direction;AngleVectors(current.angles,direction,nullptr,nullptr);
       for(float coord:direction)torches+=','+std::to_string(coord);
      }
      if(active&&bobber){
       const int model=current.modelindex2;
       if(current.solid!=SOLID_BMODEL||model<=0||model>=MAX_MODELS||
          models[model].empty()||current.pos.trDuration!=3000){
        std::cerr<<"Portable bobber arrived without its native brush, visual model or cadence\n";return 3;
       }
       if(!bobbers.empty())bobbers+=';';
       bobbers+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+
        std::to_string(current.modelindex)+','+std::to_string(model)+','+ProbeValue(models[model])+','+
        std::to_string(current.pos.trTime)+','+std::to_string(current.pos.trDuration);
       for(float coord:current.pos.trBase)bobbers+=','+std::to_string(coord);
       for(float coord:current.pos.trDelta)bobbers+=','+std::to_string(coord);
       bobbers+=','+std::to_string(current.apos.trBase[YAW]);
      }
      if(active&&breakable){
       if(current.solid!=SOLID_BMODEL||current.pos.trType!=TR_STATIONARY||current.apos.trType!=TR_STATIONARY){
        std::cerr<<"Portable breakable arrived without its stationary solid brush model\n";return 3;
       }
       if(!brushes.empty())brushes+=';';
       brushes+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+std::to_string(current.modelindex);
       for(float coord:current.pos.trBase)brushes+=','+std::to_string(coord);
       brushes+=','+std::to_string(current.apos.trBase[YAW]);
      }
      if(active&&lift){
       if(current.solid!=SOLID_BMODEL||current.apos.trType!=TR_STATIONARY)return 3;
       if(!lifts.empty())lifts+=';';
       lifts+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+std::to_string(current.modelindex)+','+
        std::to_string(current.pos.trType)+','+std::to_string(current.pos.trDuration);
       for(float coord:current.pos.trBase)lifts+=','+std::to_string(coord);
      }
      if(active&&pickup){
       if(!pickups.empty())pickups+=';';
       pickups+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+std::to_string(current.modelindex)+','+
        std::to_string(current.eFlags);
       for(float coord:current.pos.trBase)pickups+=','+std::to_string(coord);
      }
      if(active&&scenic){
       const int model=current.modelindex;
       if(current.solid||model<=0||model>=MAX_MODELS||models[model].empty())return 3;
       if(!scenery.empty())scenery+=';';
       scenery+=std::to_string(index)+','+std::to_string(current.otherEntityNum)+','+ProbeValue(models[model]);
       for(float coord:current.pos.trBase)scenery+=','+std::to_string(coord);
       for(float scale:current.origin2)scenery+=','+std::to_string(scale);
       scenery+=','+std::to_string(current.apos.trBase[YAW]);
      }
      if(active&&dustEvent){
       if(!dust.empty())dust+=';';
       dust+=std::to_string(index)+','+std::to_string(current.otherEntityNum);
       for(float coord:current.pos.trBase)dust+=','+std::to_string(coord);
       vec3_t direction;AngleVectors(current.angles,direction,nullptr,nullptr);
       for(float coord:direction)dust+=','+std::to_string(coord);
      }
      if(active&&sectionFixture&&index>=MAX_CLIENTS&&current.eType<ET_EVENTS&&
         !sectionRoot&&!speaker&&!torch&&!bobber&&!breakable&&!lift&&!pickup&&!scenic){
       if(!unclassified.empty())unclassified+=';';
       unclassified+=std::to_string(index)+','+std::to_string(current.eType)+','+
        std::to_string(current.modelindex)+','+std::to_string(current.otherEntityNum);
      }
      if(current.eType==ET_GENERAL&&current.generic1==250){
       if(JAR_MP_PortalSurface(&current)){
        if(!portablePortals.empty())portablePortals+=';';
        portablePortals+=std::to_string(index)+','+std::to_string(current.time)+','+
         std::to_string(current.speed)+','+std::to_string(current.eventParm);
        for(float coordinate:current.pos.trBase)portablePortals+=','+std::to_string(coordinate);
        for(float coordinate:current.origin)portablePortals+=','+std::to_string(coordinate);
       }
       if(JAR_MP_Searchlight(&current)){
        if(!searchlights.empty())searchlights+=';';
        searchlights+=std::to_string(index)+','+std::to_string(current.time)+','+std::to_string(current.eventParm);
        for(float coordinate:current.pos.trBase)searchlights+=','+std::to_string(coordinate);
        for(float coordinate:current.origin)searchlights+=','+std::to_string(coordinate);
       }
       if(JAR_MP_AngularMover(&current)){
        if(!angularMovers.empty())angularMovers+=';';
        angularMovers+=std::to_string(index);
        for(float angle:current.apos.trBase)angularMovers+=','+std::to_string(angle);
       }
       if(!props.empty())props+=',';
       props+=std::to_string(index);
       PropTarget target{};target.number=index;
       for(int i=0;i<3;++i)target.center[i]=current.pos.trBase[i]+(current.origin2[i]+current.angles2[i])*.5f;
       propTargets.push_back(target);
       if(current.modelindex>0&&current.modelindex<MAX_MODELS&&
          models[current.modelindex].rfind("models/jg/gm_construct/p",0)==0){
        vec3_t mins,maxs;
        if(!current.solid||!JAR_MP_PropBounds(&current,mins,maxs))return 3;
        if(!furniture.empty())furniture+=';';
        furniture+=std::to_string(index)+','+ProbeValue(models[current.modelindex]);
        for(float coord:current.pos.trBase)furniture+=','+std::to_string(coord);
        for(float coord:mins)furniture+=','+std::to_string(coord);
        for(float coord:maxs)furniture+=','+std::to_string(coord);
       }
       if(current.constantLight==0x28ffb27f){
        if(!lights.empty())lights+=',';
        lights+=std::to_string(index);
       }
      }
     }
     const bool following=(player.pm_flags&PMF_FOLLOW)!=0;
     if(!(flags&SNAPFLAG_NOT_ACTIVE)&&time>0&&(player.clientNum==clc.clientNum||following)&&(includeDeaths||player.stats[STAT_HEALTH]>0)){
      snapshotTime=time;latestPlayer=player;latestProps=std::move(propTargets);
      if(player.clientNum>=0&&player.clientNum<MAX_CLIENTS)teleports[player.clientNum]=(player.eFlags&EF_TELEPORT_BIT)!=0;
      latestTeleports=teleports;
      response="snapshot "+std::to_string(time)+" "+std::to_string(player.clientNum)+" "+std::to_string(count)+" "+std::to_string(player.stats[STAT_HEALTH])+" "+(lights.empty()?"-":lights)+" "+std::to_string(player.viewangles[PITCH])+" "+std::to_string(following)+" "+std::to_string(player.viewangles[YAW])+" "+ProbeValue(music)+" "+std::to_string(selectedEntity)+" "+std::to_string(selectedIdentity)+" "+std::to_string(selectedCatalog)+" "+(props.empty()?"-":props);
      response+=' '+ProbeBspSlots(bspModels)+' '+(sections.empty()?"-":sections)+' '+(speakers.empty()?"-":speakers);
      response+=' '+(torches.empty()?"-":torches)+' '+(unclassified.empty()?"-":unclassified);
      response+=' ';
      for(float coord:player.origin)response+=std::to_string(coord)+',';
      response+=std::to_string(player.viewheight)+' '+(bobbers.empty()?"-":bobbers)+' '+(brushes.empty()?"-":brushes);
      response+=' '+(furniture.empty()?"-":furniture);
      response+=' '+std::to_string(selectedMass)+' '+std::to_string(equippedWeapon)+' '+std::to_string(player.stats[STAT_JAR_PHYSGUN_HOLD]);
      const auto ladderAnim=[](int anim){
       switch(anim){
        case BOTH_LADDER_UP1:return "up";
        case BOTH_LADDER_DWN1:return "down";
        case BOTH_LADDER_IDLE:return "idle";
        case BOTH_HANG_IDLE:return "hang";
        default:return "-";
       }
      };
      response+=' '+std::to_string(player.velocity[2])+' '+ladderAnim(player.legsAnim)+' '+ladderAnim(player.torsoAnim);
      response+=' '+std::to_string(player.commandTime);
      response+=' '+(lifts.empty()?"-":lifts)+' '+(pickups.empty()?"-":pickups)+' '+(scenery.empty()?"-":scenery);
      response+=' '+(dust.empty()?"-":dust);
      response+=' '+std::to_string(player.gravity)+' '+std::to_string(player.stats[STAT_JAR_ACTOR_FRICTION]);
      response+=' '+std::to_string(forwardCrossings)+' '+std::to_string(reverseCrossings);
      response+=' '+(searchlights.empty()?"-":searchlights)+' '+std::to_string(searchlightNotices);
      if(constructMap){
       for(const auto& value:constructLight)response+=' '+ProbeValue(value);
       response+=' '+std::to_string(switchClicks);
       response+=' '+(constructMirror.empty()?"-":constructMirror);
      }
      if(sectionFixture)response+=' '+(portablePortals.empty()?"-":portablePortals)+' '+(angularMovers.empty()?"-":angularMovers);
      if(sectionFixture)response+=' '+std::to_string(sandboxOwned)+' '+(sandboxActors.empty()?"-":sandboxActors);
      if(sectionFixture)response+=' '+(gunEndpoints.empty()?"-":gunEndpoints)+' '+std::to_string((player.eFlags&EF_TELEPORT_BIT)!=0)+' '+std::to_string(activeTool);
      if(sectionFixture)response+=' '+(gelPatches.empty()?"-":gelPatches)+' '+std::to_string(player.velocity[0])+','+std::to_string(player.velocity[1]);
     }
     continue;
    }
    return 3;
   }
   if(message.readcount>message.cursize)return 3;
   std::cout<<(dropReason.empty()?response:dropReason)<<std::endl;
  }else return 2;
 }
 return 0;
}
