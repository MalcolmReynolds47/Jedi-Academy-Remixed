#include "../../codemp/game/jar_mp_policy.h"
#include <cassert>
#include <initializer_list>
int main(){
 assert(JAR_MP_IsCommand("jar_release")&&JAR_MP_IsCommand("jar_allowTools"));
 assert(JAR_MP_IsCommand("jar_select")&&JAR_MP_IsCommand("jar_distance"));
 assert(!JAR_MP_IsCommand("jar_spawn_extra")&&!JAR_MP_IsCommand("quit")&&!JAR_MP_IsCommand("jar_spawn;quit"));
 assert(JAR_MP_CampaignMenu("jar_loadout")&&JAR_MP_CampaignMenu("jar_campaign_choose"));
 assert(JAR_MP_CampaignMenu("jar_campaign_slots")&&JAR_MP_CampaignMenu("jar_campaign_save"));
 assert(JAR_MP_CampaignMenu("jar_campaign_restart")&&!JAR_MP_CampaignMenu("jar_campaign_restart_all"));
 assert(!JAR_MP_IsCommand("jar_campaign_restart"));
 assert(JAR_MP_CampaignMenu("jar_campaign_apply")&&!JAR_MP_CampaignMenu("jar_campaign_apply_all"));
 assert(!JAR_MP_IsCommand("jar_campaign_apply"));
 assert(!JAR_MP_CampaignMenu("jar_campaign")&&!JAR_MP_CampaignMenu("jar_campaign_x"));
 assert(!JAR_MP_CampaignMenu("say")&&!JAR_MP_CampaignMenu("jar_setting"));
 unsigned start=0,count=0;
 for(unsigned i=0;i<12;++i)assert(JAR_MP_MenuReady(120+i,&start,&count));
 assert(!JAR_MP_MenuReady(1119,&start,&count));
 assert(JAR_MP_MenuReady(1120,&start,&count)&&count==1);
 assert(JAR_MP_MenuReady(UINT_MAX-98,&start,&count)&&count==1);
 assert(JAR_MP_MenuReady(102,&start,&count)&&count==2);
 unsigned id=0;assert(JAR_MP_ParseId("16783728",&id)&&id==16783728);
 for(const char*s:{"","-1","1;quit","1.0","4294967296"," 2"})assert(!JAR_MP_ParseId(s,&id));
 assert(JAR_MP_CanEdit(0,1,0));assert(!JAR_MP_CanEdit(1,1,0));assert(JAR_MP_CanEdit(1,1,1));assert(!JAR_MP_CanEdit(1,0,1));
 int next=0;assert(JAR_MP_RequestReady(100,&next));assert(!JAR_MP_RequestReady(101,&next));assert(JAR_MP_RequestReady(200,&next));
}
