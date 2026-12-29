// SPDX-License-Identifier: GPL-2.0-only
// Headless campaign inventory fixture. Compile as _GAME alongside bg_weapons.c.
#include "game/g_local.h"
#include "game/jar_mp_emplaced.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define REQUIRE(a) do { ++checks; if (!(a)) { \
	fprintf(stderr,"Line %d failed: %s\n",__LINE__,#a); exit(1); } } while (0)

static gameImport_t api;
gameImport_t *trap = &api;
level_locals_t level;
gentity_t g_entities[MAX_GENTITIES];
gitem_t bg_itemlist[HI_NUM_HOLDABLE+WP_NUM_WEAPONS];
static gclient_t localClients[4];
static int campaign, count, sent[4];
static char command[256], reply[4][300];
static const char *profile[4];
qboolean WP_SaberStyleValidForSaber(saberInfo_t *a,saberInfo_t *b,int holstered,int style);
qboolean WP_UseFirstValidSaberStyle(saberInfo_t *a,saberInfo_t *b,int holstered,int *style);
#include "game/g_jar_campaign_loadout.inc"

qboolean JAR_CampaignActive(void) { return campaign ? qtrue : qfalse; }

// Give the weapon items indices distinct from both their IDs and the holdables.
static unsigned registeredWeapons;
static int tableReads, announcements;

gitem_t *BG_FindItemForWeapon(weapon_t weapon)
{
	REQUIRE(JAR_LO_Weapon(weapon,0,3)>=0 || JAR_LO_Weapon(weapon,1,3)>=0);
	gitem_t *item = &bg_itemlist[HI_NUM_HOLDABLE+weapon];
	item->giTag = weapon;
	return item;
}

static void ItemTable(int index,char *text,int size)
{
	++tableReads;
	REQUIRE(index == CS_ITEMS && size > ARRAY_LEN(bg_itemlist));
	memset(text,'0',ARRAY_LEN(bg_itemlist));
	text[ARRAY_LEN(bg_itemlist)] = 0;
	for (int i=1; i<WP_EMPLACED_GUN; ++i)
		if (registeredWeapons & (1u<<i)) text[HI_NUM_HOLDABLE+i] = '1';
}

void RegisterItem(gitem_t *item)
{
	REQUIRE(item == &bg_itemlist[HI_NUM_HOLDABLE+item->giTag]);
	REQUIRE(!(registeredWeapons & (1u<<item->giTag)));
	registeredWeapons |= 1u<<item->giTag;
}

void SaveRegisteredItems(void) { ++announcements; }

static int bonusDestination = -1;
static uint32_t bonus;
uint32_t JAR_CampaignArsenal(int destination)
{
	bonusDestination = destination;
	return bonus;
}

// Fixed rolls verified against the real pickup catalog by mp_campaign_pickups.
uint32_t JAR_CampaignArsenalFor(int destination, const jarCampaignRandom_t *rules)
{
	REQUIRE(destination == jarLoadoutMap);
	if (!(rules->flags & JAR_CR_ARSENAL)) return 0;
	return rules->seed == 73 ? (1u<<WP_CONCUSSION)|(1u<<WP_DEMP2)|(1u<<WP_ROCKET_LAUNCHER) :
		(1u<<WP_DISRUPTOR)|(1u<<WP_BOWCASTER)|(1u<<WP_BLASTER);
}

gitem_t *BG_FindItemForHoldable(holdable_t h)
{
	REQUIRE(h > HI_NONE && h < HI_NUM_HOLDABLE);
	return &bg_itemlist[h];
}

saber_colors_t TranslateSaberColor(const char *name)
{
	return !Q_stricmp(name, "green") ? SABER_GREEN : SABER_BLUE;
}

qboolean WP_SaberParseParms(const char *name, saberInfo_t *out)
{
	memset(out,0,sizeof(*out));
	Q_strncpyz(out->name,name,sizeof(out->name));
	if (!strcmp(name,"double"))
		out->saberFlags = SFL_TWO_HANDED;
	return qtrue;
}

qboolean WP_SaberStyleValidForSaber(saberInfo_t *a,saberInfo_t *b,int holstered,int style)
{
	return style >= SS_FAST && style < SS_NUM_SABER_STYLES;
}

qboolean WP_UseFirstValidSaberStyle(saberInfo_t *a,saberInfo_t *b,int holstered,int *style)
{
	return qtrue;
}

void Q_strncpyz(char *dest,const char *src,int size)
{
	snprintf(dest,size,"%s",src);
}

int Q_stricmp(const char *a,const char *b)
{
#ifdef _WIN32
	return _stricmp(a,b);
#else
	return strcasecmp(a,b);
#endif
}

char *QDECL va(const char *fmt,...)
{
	static char data[1024];
	va_list args;
	va_start(args,fmt);
	vsnprintf(data,sizeof(data),fmt,args);
	va_end(args);
	return data;
}

char *Info_ValueForKey(const char *info,const char *key)
{
	static char result[128];
	const size_t len = strlen(key);
	while (*info) {
		if (*info == '\\')
			++info;
		const char *end = strchr(info,'\\');
		if (!end)
			break;
		const char *value = end+1;
		const char *last = strchr(value,'\\');
		if (!last)
			last = value+strlen(value);
		if ((size_t)(end-info) == len && !strncmp(info,key,len)) {
			REQUIRE(last-value < sizeof(result));
			memcpy(result,value,last-value);
			result[last-value] = '\0';
			return result;
		}
		info = last;
	}
	return "";
}

void Info_SetValueForKey(char *s,const char *key,const char *value)
{
	const size_t n = strlen(s);
	snprintf(s+n,MAX_INFO_STRING-n,"\\%s\\%s",key,value);
}

static void GetUserinfo(int n, char *out,int size)
{
	REQUIRE(n>=0 && n<4);
	Q_strncpyz(out,profile[n],size);
}

static int Argc(void) { return count; }

static void Argv(int n,char *out,int size)
{
	REQUIRE(n>0 && n<count);
	const char *part=command;
	while (--n > 0)
		part = strchr(part,' ')+1;
	const char *end = strchr(part,' ');
	if (!end)
		end = part+strlen(part);
	REQUIRE(end-part < size);
	memcpy(out,part,end-part);
	out[end-part] = '\0';
}

static void Send(int n,const char *data)
{
	REQUIRE(n>=0 && n<4 && strlen(data)<sizeof(reply[n]));
	++sent[n];
	Q_strncpyz(reply[n],data,sizeof(reply[n]));
}

static void Init(int map, int members)
{
	campaign = 1;
	registeredWeapons = tableReads = announcements = 0;
	memset(g_entities,0,sizeof(g_entities[0])*4);
	memset(localClients,0,sizeof(localClients));
	memset(sent,0,sizeof(sent));
	memset(reply,0,sizeof(reply));
	level.startTime = 1337;
	level.maxclients = 4;
	JAR_LoadoutInit(map);
	for (int i=0;i<4;++i) {
		gentity_t *ent = &g_entities[i];
		ent->inuse = i<members;
		ent->s.number = i;
		ent->client = &localClients[i];
		ent->client->pers.connected = CON_CONNECTED;
		ent->client->sess.sessionTeam = TEAM_FREE;
	}
}

static void Join(int i)
{
	g_entities[i].inuse = qtrue;
	JAR_LO_Begin(i);
	JAR_LoadoutSpawn(&g_entities[i]);
}

static void Request(int i,const char *data)
{
	count = 2;
	for (const char *p=data; *p; ++p)
		count += *p==' ';
	Q_strncpyz(command,data,sizeof(command));
	REQUIRE(JAR_LoadoutCommand(&g_entities[i],"jar_loadout"));
}

static jarMissionOffer_t ReadReply(int n)
{
	char data[256];
	jarMissionOffer_t offer;
	REQUIRE(!strncmp(reply[n],"jar_loadout \"",13));
	const char *end = strchr(reply[n]+13,'"');
	REQUIRE(end && end-(reply[n]+13) < sizeof(data));
	memcpy(data,reply[n]+13,end-(reply[n]+13));
	data[end-(reply[n]+13)] = '\0';
	REQUIRE(JAR_LO_Decode(data,&offer));
	return offer;
}

static void Select(int i,const jarMissionOffer_t *o)
{
	const jarMissionPick_t *p = &o->pick;
	Request(i,va("%d %d %d %d %d %d %d",o->serial,p->gear[0],p->gear[1],p->gear[2],
		p->power,p->style,p->useProfile));
}

static void RuleMatrix(void)
{
	int jobs = 0, offers = 0, unarmed = 0, retained = 0;
	for (int map=0; map<JAR_CP_COUNT; ++map) {
		jarCampaignCharacter_t p = {0};
		const int flags = JAR_CP_Map(map)->flags, tier = JAR_LO_Tier(map);
		Init(map,1);
		Join(0);
		if (flags & JAR_CP_FORCE_POINT)
			++jobs;
		if (flags & JAR_CP_WEAPONS)
			++offers;
		if (JAR_LO_Unarmed(map))
			++unarmed;
		if (JAR_LO_KeepVitals(map))
			++retained;
		REQUIRE(JAR_LoadoutExport(0,&p));
		REQUIRE(p.missionSerial == map+1 && p.maxHealth==100 && p.health==100);
		REQUIRE(p.force[FP_LEVITATION]==tier && p.force[FP_SABER_OFFENSE]==(tier?tier:1));
		REQUIRE(!p.force[FP_TEAM_FORCE] && !p.force[FP_TEAM_HEAL]);
		REQUIRE(!(p.weapons & ((1u<<WP_TOOLGUN)|(1u<<WP_PHYSGUN))));
		if (JAR_LO_Unarmed(map))
			REQUIRE(p.weapon == WP_NONE && p.weapons == 1);
		else
			REQUIRE(p.weapon == WP_SABER && (p.weapons & (1u<<WP_SABER)));
		Request(0,"show");
		jarMissionOffer_t current = ReadReply(0);
		REQUIRE(!current.serial && current.map==map);
		for (int dest=0; dest<JAR_CP_COUNT; ++dest) {
			jarCampaignCharacter_t q = p;
			q.health=33;
			q.armor=7;
			REQUIRE(JAR_LoadoutTransition(&q,dest));
			REQUIRE(q.missionSerial == dest+1);
			jarCampaignCharacter_t once = q;
			REQUIRE(JAR_LoadoutTransition(&q,dest));
			REQUIRE(!memcmp(&q,&once,sizeof(q)));
			if (dest != map) {
				REQUIRE(q.health==(JAR_LO_KeepVitals(dest)?33:100));
				REQUIRE(q.armor==(JAR_LO_KeepVitals(dest)?7:100));
				if (JAR_LO_Unarmed(dest))
					REQUIRE(q.weapons==1 && q.weapon==WP_NONE);
			}
		}
		if (!(flags & JAR_CP_WEAPONS))
			continue;
		jarMissionOffer_t o;
		p.missionSerial = 0;
		JAR_LO_SetupOffer(&p,map,42,&o);
		for (int a=0; a<WP_NUM_WEAPONS; ++a) {
			for (int b=0; b<WP_NUM_WEAPONS; ++b) {
				for (int c=0;c<WP_NUM_WEAPONS;++c) {
					const int max = tier == 1 ? 4 : tier == 2 ? 6 : 8;
					int gunA=0,gunB=0;
					for (int w=0;w<max;++w) {
						gunA |= jarMissionWeapons[w].id == a;
						gunB |= jarMissionWeapons[w].id == b;
					}
					const int ok = a!=b && gunA && gunB &&
						(c==WP_THERMAL || c==WP_DET_PACK || c==WP_TRIP_MINE);
					o.pick.gear[0]=a;
					o.pick.gear[1]=b;
					o.pick.gear[2]=c;
					REQUIRE(JAR_LO_ValidPick(&o,&o.pick)==ok);
					if (ok) {
						jarCampaignCharacter_t q = p;
						JAR_LO_ApplyChoice(&q,&o);
						REQUIRE(JAR_LO_ForceTotal(&q) == !!(flags & JAR_CP_FORCE_POINT));
						// A new member may choose any valid kit, regardless of map pickups.
						registeredWeapons = tableReads = announcements = 0;
						REQUIRE(JAR_LoadoutImport(1,&q));
						Join(1);
						REQUIRE((unsigned)localClients[1].ps.stats[STAT_WEAPONS] == q.weapons);
						if (map == JAR_CP_T2_DPRED) {
							REQUIRE(!tableReads && !announcements && !registeredWeapons);
							REQUIRE(q.weapon == WP_NONE && q.weapons == 1);
							continue;
						}
						REQUIRE(q.weapon == WP_SABER && q.weapons ==
							((1u<<WP_SABER)|(1u<<WP_BRYAR_PISTOL)|(1u<<a)|(1u<<b)|(1u<<c)));
						REQUIRE(tableReads == 1 && announcements == 1);
						REQUIRE(registeredWeapons == ((1u<<a)|(1u<<b)|(1u<<c)));
						REQUIRE(q.ammo[weaponData[c].ammoIndex]==(c==WP_THERMAL?10:5));
						// Ensure every valid configuration leaves enough
						// ammunition for the client to select each firearm.
						for (int index=0;index<3;++index) {
							const int w = index==2 ? WP_BRYAR_PISTOL : o.pick.gear[index];
							const int ammo = q.ammo[weaponData[w].ammoIndex];
							REQUIRE(ammo>0 && (ammo>=weaponData[w].energyPerShot ||
								ammo>=weaponData[w].altEnergyPerShot));
						}
						for (int j=0;j<AMMO_MAX;++j)
							REQUIRE(q.ammo[j]>=0 && q.ammo[j]<=ammoData[j].max);
					}
				}
			}
		}
	}
	REQUIRE(jobs==15 && offers==18 && unarmed==2 && retained==5);
}

static int offerServerId;

static int OfferServerId(const char *name)
{
	REQUIRE(!strcmp(name,"sv_serverid"));
	return offerServerId;
}

static void ReloadOffers(void)
{
	// A full map reload can reuse the same startTime and the same two
	// seats. Both clients may still have the first invitation open.
	const int generations[] = { 370, 371, 99001, 999999998, 2147483647, (-2147483647-1), -1, 0 };
	jarMissionOffer_t old[2] = {0};
	for (int n=0; n<ARRAY_LEN(generations); ++n) {
		offerServerId = generations[n];
		Init(JAR_CP_T1_INTER,2);
		Join(0);
		Join(1);
		REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_DANGER));
		jarMissionOffer_t now[2] = { ReadReply(0), ReadReply(1) };
		REQUIRE(now[0].serial && now[1].serial && now[0].serial!=now[1].serial);
		for (int i=0; i<2; ++i) {
			if (n) {
				Select(i,&old[i]);
				REQUIRE(!JAR_LoadoutReady(i));
				Select(i,&old[1-i]);
				REQUIRE(!JAR_LoadoutReady(i));
			}
			Select(i,&now[i]);
			REQUIRE(JAR_LoadoutReady(i));
		}
		memcpy(old,now,sizeof(old));
	}
	offerServerId = 0;
}

static void Party(void)
{
	Init(JAR_CP_YAVIN2,2);
	Join(0);
	Join(1);
	REQUIRE(!JAR_LoadoutOffer(JAR_CP_HOTH3));
	REQUIRE(!JAR_LoadoutOffer(JAR_CP_ACADEMY3));
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_RAIL));
	jarMissionOffer_t a = ReadReply(0), b = ReadReply(1);
	REQUIRE(a.serial && b.serial && a.serial!=b.serial);
	Select(1,&a);
	REQUIRE(!JAR_LoadoutReady(1));
	b.pick.gear[1] = WP_ROCKET_LAUNCHER;
	Select(1,&b);
	REQUIRE(!JAR_LoadoutReady(1));
	b.pick.gear[1] = WP_BOWCASTER;
	b.pick.gear[2] = WP_TRIP_MINE;
	b.pick.power = 3;
	b.pick.useProfile = 1;
	Select(1,&b);
	REQUIRE(JAR_LoadoutReady(1));
	Request(1,"show");
	REQUIRE(ReadReply(1).pick.power==3);
	REQUIRE(!JAR_LoadoutCommit(JAR_CP_T1_RAIL,qfalse));
	REQUIRE(!jarLoadouts[1].prepared && jarLoadouts[1].character.force[FP_GRIP]==0);
	REQUIRE(!JAR_LoadoutCommit(JAR_CP_T1_SOUR,qtrue));
	Join(2);
	jarMissionOffer_t c=ReadReply(2);
	REQUIRE(c.map==JAR_CP_T1_RAIL && c.serial!=a.serial);
	Select(0,&a);
	REQUIRE(!JAR_LoadoutCommit(JAR_CP_T1_RAIL,qfalse));
	Select(2,&c);
	REQUIRE(JAR_LoadoutCommit(JAR_CP_T1_RAIL,qfalse));
	REQUIRE(!JAR_LoadoutCommit(JAR_CP_T1_RAIL,qtrue));
	jarCampaignCharacter_t profiles[3] = {0};
	for (int i=0;i<3;++i) {
		profiles[i].guid[0]='a'+i;
		REQUIRE(JAR_LoadoutExport(i,&profiles[i]));
		REQUIRE(profiles[i].guid[0]=='a'+i);
		REQUIRE(JAR_LO_ForceTotal(&profiles[i])==1);
		REQUIRE(profiles[i].missionSerial==JAR_CP_T1_RAIL+1);
	}
	// A failed world write lets the same party choose again. No one
	// should receive a second Force point or be stuck in a prepared slot.
	JAR_LoadoutAbortTravel();
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_RAIL));
	for (int i=0;i<3;++i) {
		jarMissionOffer_t repeat = ReadReply(i);
		REQUIRE(!jarLoadouts[i].prepared && JAR_LO_ForceTotal(&jarLoadouts[i].character) == 0);
		Select(i,&repeat);
	}
	REQUIRE(JAR_LoadoutCommit(JAR_CP_T1_RAIL,qfalse));
	for (int i=0;i<3;++i) {
		jarCampaignCharacter_t retry = {0};
		REQUIRE(JAR_LoadoutExport(i,&retry) && JAR_LO_ForceTotal(&retry)==1);
	}
	Init(JAR_CP_T1_RAIL,3);
	for (int i=0;i<3;++i) {
		REQUIRE(JAR_LoadoutImport(i,&profiles[i]));
		Join(i);
		REQUIRE(g_entities[i].client->ps.weapon==WP_SABER);
		REQUIRE(g_entities[i].client->ps.fd.forcePowerLevel[i==1?FP_GRIP:FP_HEAL]==1);
		REQUIRE(g_entities[i].client->ps.fd.forcePowerBaseLevel[i==1?FP_GRIP:FP_HEAL]==1);
	}
	REQUIRE(localClients[1].ps.ammo[AMMO_TRIPMINE]==5);
	REQUIRE(localClients[0].ps.ammo[AMMO_THERMAL]==10);
	REQUIRE(localClients[1].ps.fd.forceSide==FORCE_DARKSIDE);
	localClients[1].ps.stats[STAT_WEAPONS]|=(1<<WP_TOOLGUN)|(1<<WP_PHYSGUN);
	localClients[1].ps.stats[STAT_HOLDABLE_ITEMS]=1<<HI_MEDPAC;
	localClients[1].ps.fd.forcePowerLevel[FP_HEAL]=3;
	localClients[1].ps.ammo[AMMO_POWERCELL]=42;
	g_entities[1].health=35;
	REQUIRE(JAR_LoadoutExport(1,&profiles[1]));
	REQUIRE(!(profiles[1].weapons & ((1u<<WP_TOOLGUN)|(1u<<WP_PHYSGUN))));
	REQUIRE(profiles[1].force[FP_HEAL]==0 && profiles[1].health==35);
	JAR_LoadoutDisconnect(1);
	REQUIRE(!JAR_LoadoutManaged(1));
	REQUIRE(JAR_LoadoutImport(1,&profiles[1]));
	Join(1);
	REQUIRE(g_entities[1].health==35 && localClients[1].ps.ammo[AMMO_POWERCELL]==42);
	REQUIRE(localClients[1].ps.stats[STAT_HOLDABLE_ITEM]==HI_MEDPAC);
	JAR_LoadoutSpawn(&g_entities[1]);
	REQUIRE(g_entities[1].health==100 && localClients[1].ps.fd.forcePowerLevel[FP_GRIP]==1);
}

static void DownedInventory(void)
{
	for (int map=0; map<JAR_CP_COUNT; ++map) {
		Init(map,2);
		Join(0);
		Join(1);
		jarCampaignCharacter_t start = {0}, down = {0};
		REQUIRE(JAR_LoadoutExport(1,&start));
		gentity_t *ent = &g_entities[1];
		playerState_t *ps = &ent->client->ps;
		const int gun = start.weapons & (1u<<WP_BLASTER) ? WP_ROCKET_LAUNCHER : WP_BLASTER;
		const int ammo = weaponData[gun].ammoIndex;
		ps->weapon = gun;
		ps->stats[STAT_WEAPONS] |= (1<<gun) | (1<<WP_TOOLGUN);
		ps->stats[STAT_HOLDABLE_ITEMS] = 1<<HI_MEDPAC;
		ps->ammo[ammo] = 2;
		ps->ammo[AMMO_THERMAL] = 0;
		ps->fd.forcePowerLevel[FP_HEAL] = 3;
		ent->health = -1;
		REQUIRE(JAR_LoadoutKeepsWeapon(ent));
		JAR_LoadoutDowned(ent);
		// The death path clears holdables. ClientSpawn resets playerState.
		memset(ps,0,sizeof(*ps));
		REQUIRE(JAR_LoadoutExport(1,&down));
		REQUIRE(down.weapons == (start.weapons | (1u<<gun)) && down.weapon == gun);
		REQUIRE(down.holdables == (1u<<HI_MEDPAC) && down.force[FP_HEAL] == start.force[FP_HEAL]);
		REQUIRE(down.ammo[ammo]==2 && down.ammo[AMMO_THERMAL]==0);
		JAR_LoadoutSpawn(ent);
		REQUIRE(ps->weapon==gun && ps->stats[STAT_WEAPONS]==down.weapons);
		REQUIRE(ps->stats[STAT_HOLDABLE_ITEM]==HI_MEDPAC && ps->ammo[ammo]==2);
		REQUIRE(!ps->ammo[AMMO_THERMAL] && ps->fd.forcePowerLevel[FP_HEAL]==start.force[FP_HEAL]);
		REQUIRE(localClients[0].ps.stats[STAT_WEAPONS]==start.weapons);
		// Use the medpac and last rounds, then disconnect while down.
		ps->stats[STAT_HOLDABLE_ITEMS] = ps->ammo[ammo] = 0;
		ent->health = 0;
		JAR_LoadoutDowned(ent);
		REQUIRE(JAR_LoadoutExport(1,&down));
		JAR_LoadoutDisconnect(1);
		REQUIRE(JAR_LoadoutKeepsWeapon(ent));
		REQUIRE(JAR_LoadoutImport(2,&down));
		Join(2);
		REQUIRE(g_entities[2].health==25 && !localClients[2].ps.stats[STAT_ARMOR]);
		REQUIRE(!localClients[2].ps.stats[STAT_HOLDABLE_ITEMS] && !localClients[2].ps.ammo[ammo]);
		// Wiping and reading the original mission entry rolls back pickups.
		Init(map,2);
		REQUIRE(JAR_LoadoutImport(1,&start));
		Join(1);
		REQUIRE(ps->stats[STAT_WEAPONS]==start.weapons && ps->ammo[AMMO_THERMAL]==start.ammo[AMMO_THERMAL]);
	}
	Init(JAR_CP_T2_DPRED,2);
	Join(0);
	Join(1);
	JAR_LoadoutScriptWeapon(&g_entities[0],WP_NONE);
	JAR_LoadoutDowned(&g_entities[1]);
	JAR_LoadoutSpawn(&g_entities[1]);
	REQUIRE(localClients[1].ps.stats[STAT_WEAPONS]==1 && localClients[1].ps.weapon==WP_NONE);
	g_entities[1].r.svFlags |= SVF_BOT;
	REQUIRE(!JAR_LoadoutKeepsWeapon(&g_entities[1]));
	g_entities[1].r.svFlags &= ~SVF_BOT;
	localClients[1].sess.sessionTeam=TEAM_SPECTATOR;
	REQUIRE(!JAR_LoadoutKeepsWeapon(&g_entities[1]));
	campaign=0;
	REQUIRE(!JAR_LoadoutKeepsWeapon(&g_entities[0]));
}

static void MountedInventory(void)
{
	for (int eweb=0; eweb<2; ++eweb) for (int remix=0; remix<2; ++remix) {
		const int slot = eweb ^ remix;
		const int weapon = remix ? WP_ROCKET_LAUNCHER : WP_DISRUPTOR;
		const int ammo = weaponData[weapon].ammoIndex;
		bonus = remix ? (1u<<WP_CONCUSSION)|(1u<<WP_DEMP2)|(1u<<WP_ROCKET_LAUNCHER) : 0;
		Init(eweb ? JAR_CP_HOTH2 : JAR_CP_VJUN1,2);
		Join(0);
		Join(1);
		gentity_t *rider = &g_entities[slot], *gun = &g_entities[MAX_CLIENTS+1];
		playerState_t *ps = &rider->client->ps;
		ps->clientNum = slot;
		ps->weapon = weapon;
		ps->ammo[ammo] = 2;
		jarCampaignCharacter_t before = {0}, saved = {0};
		REQUIRE(JAR_LoadoutExport(slot,&before) && before.weapon == weapon);

		// The authored chair swaps s.weapon. A tagged E-Web keeps the
		// rider's previous weapon privately and leaves its own weapon unset.
		memset(gun,0,sizeof(*gun));
		gun->inuse = qtrue;
		gun->s.number = rider->r.ownerNum = ps->emplacedIndex = MAX_CLIENTS+1;
		gun->s.activeForcePass = NUM_FORCE_POWERS+1;
		gun->activator = rider;
		gun->s.emplacedOwner = rider->s.number;
		if (eweb) {
			gun->s.generic1 = 250;
			gun->s.bolt2 = JAR_MP_EWEB_TAG;
			gun->genericValue11 = weapon;
		} else {
			gun->s.weapon = weapon;
		}
		ps->weapon = WP_EMPLACED_GUN;
		ps->stats[STAT_WEAPONS] |= 1<<WP_EMPLACED_GUN;
		REQUIRE(JAR_LoadoutExport(slot,&saved) && saved.weapon == weapon);
		REQUIRE(saved.weapons == before.weapons && saved.ammo[ammo] == 2);
		REQUIRE(ps->weapon == WP_EMPLACED_GUN && ps->emplacedIndex == gun->s.number);
		// A stale seat cannot equip another player's gun or give one back.
		gun->activator = &g_entities[1-slot];
		REQUIRE(JAR_LoadoutExport(slot,&saved) && saved.weapon == WP_SABER);
		gun->activator = rider;
		gun->s.emplacedOwner = 1-slot;
		REQUIRE(JAR_LoadoutExport(slot,&saved) && saved.weapon == WP_SABER);
		gun->s.emplacedOwner = slot;
		ps->emplacedIndex = MAX_CLIENTS+2;
		REQUIRE(JAR_LoadoutExport(slot,&saved) && saved.weapon == WP_SABER);
		ps->emplacedIndex = gun->s.number;
		ps->stats[STAT_WEAPONS] &= ~(1<<weapon);
		REQUIRE(JAR_LoadoutExport(slot,&saved) && saved.weapon == WP_SABER);
		REQUIRE(!(saved.weapons & (1u<<weapon)) && saved.ammo[ammo] == 2);
		ps->stats[STAT_WEAPONS] |= 1<<weapon;
		// Pmove may clear the index before the native detach. Death and
		// disconnect both capture the inventory before detach runs.
		ps->emplacedIndex = 0;
		rider->health = 0;
		JAR_LoadoutDowned(rider);
		REQUIRE(JAR_LoadoutExport(slot,&saved));
		JAR_LoadoutDisconnect(slot);
		REQUIRE(JAR_LoadoutImport(2,&saved));
		Join(2);
		REQUIRE(localClients[2].ps.weapon == weapon && localClients[2].ps.ammo[ammo] == 2);
		REQUIRE(localClients[2].ps.stats[STAT_WEAPONS] == before.weapons);
	}
	bonus = 0;
}

static void LeaveOffer(int slot, int record, jarCampaignSave_t *party)
{
	REQUIRE(JAR_LoadoutExport(slot,&party->character[record]));
	JAR_LoadoutHoldChoice(slot,record);
	JAR_LoadoutDisconnect(slot);
	g_entities[slot].inuse = qfalse;
}

static void ReturningChoices(void)
{
	jarCampaignSave_t party = {0};
	party.records = JAR_CS_RECORDS;
	const int record = JAR_CS_RECORDS-1;
	jarCampaignCharacter_t *p = &party.character[record];
	p->guid[0] = 'f';
	Init(JAR_CP_T1_INTER,2);
	Join(0);
	Join(1);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_DANGER));
	jarMissionOffer_t o = ReadReply(1);
	o.pick.gear[0] = WP_BOWCASTER;
	o.pick.gear[1] = WP_DEMP2;
	o.pick.gear[2] = WP_DET_PACK;
	o.pick.power = 3;
	Select(1,&o);
	LeaveOffer(1,record,&party);
	JAR_LoadoutSaveChoices(&party,JAR_CP_T1_DANGER);
	REQUIRE(p->missionSerial == JAR_CP_T1_INTER+1 && !p->force[FP_GRIP]);
	// A newcomer occupies the old seat. Restore the confirmed offer to
	// another seat and permit the original player to change their mind.
	Join(1);
	REQUIRE(!JAR_LoadoutReady(1) && ReadReply(1).pick.gear[0] == WP_BLASTER);
	REQUIRE(JAR_LoadoutImport(3,p));
	JAR_LoadoutResumeChoice(3,record);
	Join(3);
	jarMissionOffer_t again = ReadReply(3);
	REQUIRE(again.ready && again.serial != o.serial && !memcmp(&again.pick,&o.pick,sizeof(o.pick)));
	again.pick.gear[2] = WP_TRIP_MINE;
	again.pick.power = 5;
	Select(3,&again);
	LeaveOffer(3,record,&party);
	REQUIRE(JAR_LoadoutCommit(JAR_CP_T1_DANGER,qtrue));
	JAR_LoadoutSaveChoices(&party,JAR_CP_T1_DANGER);
	REQUIRE(p->guid[0]=='f' && p->missionSerial == JAR_CP_T1_DANGER+1);
	REQUIRE(p->force[FP_LIGHTNING]==1 && !p->force[FP_GRIP] && JAR_LO_ForceTotal(p)==1);
	REQUIRE(!memcmp(p->missionGear,again.pick.gear,sizeof(p->missionGear)));
	REQUIRE(!strcmp(p->model,"jedi_hf/head_a1|torso_a1|lower_a1") && !strcmp(p->blade[0],"#6D42af"));
	REQUIRE(JAR_LoadoutTransition(p,JAR_CP_T1_DANGER));
	REQUIRE(JAR_LO_ForceTotal(p)==1 && p->ammo[AMMO_TRIPMINE]==5);
	// Cancellation and a failed write discard only the next kit.
	for (int retry=0; retry<2; ++retry) {
		Init(JAR_CP_T1_INTER,2);
		Join(0);
		Join(1);
		REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_DANGER));
		o = ReadReply(1);
		o.pick.power = 3;
		Select(1,&o);
		LeaveOffer(1,record,&party);
		if (retry) {
			REQUIRE(JAR_LoadoutCommit(JAR_CP_T1_DANGER,qtrue));
			JAR_LoadoutAbortTravel();
		} else {
			JAR_LoadoutCancel();
		}
		JAR_LoadoutSaveChoices(&party,JAR_CP_T1_DANGER);
		REQUIRE(p->missionSerial==JAR_CP_T1_INTER+1 && !p->force[FP_GRIP]);
	}
	// The Academy unlock and selected hilt should also survive departure.
	Init(JAR_CP_ACADEMY5,2);
	Join(0);
	Join(1);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_ACADEMY5));
	o = ReadReply(1);
	o.pick.useProfile = 1;
	Select(1,&o);
	LeaveOffer(1,record,&party);
	REQUIRE(JAR_LoadoutCommit(JAR_CP_ACADEMY5,qtrue));
	JAR_LoadoutSaveChoices(&party,JAR_CP_ACADEMY5);
	REQUIRE(p->force[FP_LEVITATION]==3 && p->saberStyle==o.pick.style);
	REQUIRE(!strcmp(p->saber[1],"secondary"));
}

static void StylesAndAppearance(void)
{
	Init(JAR_CP_ACADEMY3,2);
	Join(0);
	Join(1);
	REQUIRE(!strcmp(jarLoadouts[0].character.saber[0],DEFAULT_SABER));
	REQUIRE(!strcmp(jarLoadouts[1].character.saber[1],"none"));
	REQUIRE(!strcmp(jarLoadouts[1].character.blade[0],"#6D42af"));
	REQUIRE(!strcmp(jarLoadouts[1].character.blade[1],"3"));
	REQUIRE(JAR_LoadoutNextStyle(&g_entities[0],SS_MEDIUM)==SS_MEDIUM);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_ACADEMY3));
	jarMissionOffer_t o=ReadReply(1);
	o.pick.style=SS_MEDIUM;
	Select(1,&o);
	REQUIRE(!JAR_LoadoutReady(1));
	o.pick.style=SS_STRONG;
	Select(1,&o);
	REQUIRE(JAR_LoadoutCommit(JAR_CP_ACADEMY3,qtrue));
	REQUIRE(JAR_LoadoutNextStyle(&g_entities[1],SS_MEDIUM)==SS_STRONG);
	REQUIRE(JAR_LoadoutNextStyle(&g_entities[1],SS_STRONG)==SS_MEDIUM);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T2_WEDGE));
	REQUIRE(JAR_LoadoutCommit(JAR_CP_T2_WEDGE,qtrue));
	jarCampaignCharacter_t p = {0};
	REQUIRE(JAR_LoadoutExport(1,&p));
	REQUIRE(p.saberStyle==SS_STRONG && p.force[FP_SEE]==2);
	Init(JAR_CP_ACADEMY5,2);
	REQUIRE(JAR_LoadoutImport(1,&p));
	Join(0);
	Join(1);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_ACADEMY5));
	for (int n=0;n<2;++n) {
		o=ReadReply(n);
		o.pick.useProfile=1;
		Select(n,&o);
	}
	REQUIRE(JAR_LoadoutCommit(JAR_CP_ACADEMY5,qfalse));
	REQUIRE(!strcmp(jarLoadouts[0].character.saber[0],"double"));
	REQUIRE(!strcmp(jarLoadouts[1].character.saber[1],"secondary"));
	REQUIRE((jarLoadouts[1].character.knownStyles & JAR_LO_STYLES) == JAR_LO_STYLES);
	REQUIRE(jarLoadouts[1].character.force[FP_SEE]==3);
	char info[MAX_INFO_STRING] = "";
	JAR_LoadoutUserinfo(1,info);
	REQUIRE(!strcmp(Info_ValueForKey(info,"saber2"),"secondary"));
	REQUIRE(!strcmp(Info_ValueForKey(info,"color1"),"#6D42af"));
	REQUIRE(!strcmp(Info_ValueForKey(info,"model"),"jedi_hf/head_a1|torso_a1|lower_a1"));
	REQUIRE(!strcmp(Info_ValueForKey(info,"char_color_red"),"202"));
	REQUIRE(!strcmp(Info_ValueForKey(info,"char_color_green"),"155"));
	REQUIRE(!strcmp(Info_ValueForKey(info,"char_color_blue"),"99"));
}

static void RestoredBlade(void)
{
	// A guest can receive many snapshots before their first command.
	// Check the stance immediately after restoring their blade selection.
	static const struct { int base, single, holster, expected; } cases[] = {
		{ SS_DUAL, SS_NONE, 1, SS_FAST },
		{ SS_STAFF, SS_MEDIUM, 1, SS_MEDIUM },
		{ SS_STAFF, SS_STRONG, 1, SS_STRONG },
		{ SS_STAFF, SS_NONE, 1, SS_STAFF },
		{ SS_STRONG, SS_NONE, 1, SS_STRONG },
		{ SS_MEDIUM, SS_FAST, 1, SS_MEDIUM },
		{ SS_DUAL, SS_NONE, 0, SS_DUAL },
		{ SS_DUAL, SS_NONE, 2, SS_DUAL },
		{ SS_STAFF, SS_MEDIUM, 0, SS_STAFF },
		{ SS_STAFF, SS_MEDIUM, 2, SS_STAFF }
	};
	for (int i=0; i<ARRAY_LEN(cases); ++i) {
		Init(JAR_CP_KOR1,2);
		Join(0);
		gclient_t *guest = &localClients[1];
		guest->saber[0].model[0] = 'a';
		if (cases[i].base == SS_DUAL)
			guest->saber[1].model[0] = 'b';
		if (cases[i].base == SS_STAFF)
			guest->saber[0].saberFlags |= SFL_TWO_HANDED;
		guest->saber[0].singleBladeStyle = cases[i].single;
		JAR_LO_Begin(1);
		jarLoadouts[1].character.saberStyle = cases[i].base;
		JAR_LoadoutSpawn(&g_entities[1]);
		const forcedata_t *fd = &guest->ps.fd;
		REQUIRE(fd->saberAnimLevelBase == cases[i].base);
		JAR_LoadoutRestoreHolster(&g_entities[1],cases[i].holster);
		REQUIRE(guest->ps.saberHolstered == cases[i].holster);
		REQUIRE(g_entities[1].s.saberHolstered == cases[i].holster);
		REQUIRE(fd->saberAnimLevel == cases[i].expected && fd->saberDrawAnimLevel == cases[i].expected);
		REQUIRE(fd->saberAnimLevelBase == cases[i].base && guest->sess.saberLevel == cases[i].base);
		REQUIRE(!guest->saberCycleQueue && localClients[0].ps.saberHolstered == 2);
	}
}

static void CurrentStance(void)
{
	Init(JAR_CP_T2_TRIP,1);
	Join(0);
	REQUIRE(JAR_LoadoutNextStyle(&g_entities[0],SS_MEDIUM)==SS_FAST);
	localClients[0].ps.fd.saberAnimLevel = SS_FAST;
	Request(0,"show");
	REQUIRE(ReadReply(0).pick.style==SS_FAST);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T2_WEDGE));
	jarMissionOffer_t o = ReadReply(0);
	REQUIRE(o.pick.style==SS_FAST);
	o.pick.style = SS_MEDIUM;
	Select(0,&o);
	Request(0,"show");
	REQUIRE(ReadReply(0).pick.style==SS_MEDIUM);
	REQUIRE(JAR_LoadoutCommit(JAR_CP_T2_WEDGE,qfalse));
	jarCampaignCharacter_t p = {0};
	REQUIRE(JAR_LoadoutExport(0,&p) && p.saberStyle==SS_MEDIUM);
}

static void OfflineAndScript(void)
{
	Init(JAR_CP_YAVIN1,0);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_DANGER));
	Join(0);
	REQUIRE(ReadReply(0).map==JAR_CP_T1_DANGER);
	JAR_LoadoutCancel();
	REQUIRE(!JAR_LoadoutReady(0));
	JAR_LoadoutDisconnect(0);
	g_entities[0].inuse=qfalse;
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_FATAL));
	REQUIRE(JAR_LoadoutCommit(JAR_CP_T1_FATAL,qfalse));
	jarCampaignCharacter_t p = {0};
	REQUIRE(JAR_LoadoutTransition(&p,JAR_CP_T1_FATAL));
	REQUIRE(JAR_LO_ForceTotal(&p)==1);
	REQUIRE(JAR_LoadoutTransition(&p,JAR_CP_T1_FATAL));
	REQUIRE(JAR_LO_ForceTotal(&p)==1);
	Init(JAR_CP_YAVIN2,3);
	Join(0);
	Join(1);
	g_entities[2].client->sess.sessionTeam=TEAM_SPECTATOR;
	Join(2);
	JAR_LoadoutForceReward(&g_entities[0],FP_PUSH,2);
	REQUIRE(localClients[1].ps.fd.forcePowerLevel[FP_PUSH]==2);
	REQUIRE(localClients[2].ps.fd.forcePowerLevel[FP_PUSH]==0);
	Join(3);
	REQUIRE(localClients[3].ps.fd.forcePowerLevel[FP_PUSH]==2);
	JAR_LoadoutScriptWeapon(&g_entities[0],WP_BLASTER);
	REQUIRE(localClients[1].ps.weapon==WP_BLASTER);
	REQUIRE(localClients[2].ps.weapon==WP_NONE);
	campaign=0;
	REQUIRE(!JAR_LoadoutManaged(0));
	REQUIRE(!JAR_LoadoutOffer(JAR_CP_T1_DANGER));
	localClients[1].ps.weapon=WP_PHYSGUN;
	JAR_LoadoutSpawn(&g_entities[1]);
	JAR_LoadoutScriptWeapon(&g_entities[0],WP_SABER);
	REQUIRE(localClients[1].ps.weapon==WP_PHYSGUN);
	Init(JAR_CP_T2_DPRED,2);
	Join(0);
	Join(1);
	JAR_LoadoutScriptWeapon(&g_entities[0],WP_NONE);
	REQUIRE(localClients[1].ps.stats[STAT_WEAPONS]==1);
	REQUIRE(localClients[1].ps.weapon==WP_NONE);
	Init(JAR_CP_T2_TRIP,1);
	jarCampaignProgress_t pr={0};
	pr.current=JAR_CP_T2_TRIP;
	pr.completed=JAR_CP_Bit(JAR_CP_T1_FATAL)|JAR_CP_Bit(JAR_CP_T1_SOUR)|JAR_CP_Bit(JAR_CP_T1_RAIL)|
		JAR_CP_Bit(JAR_CP_T1_DANGER);
	JAR_LoadoutProgress(&pr);
	Join(0);
	REQUIRE(JAR_LO_ForceTotal(&jarLoadouts[0].character)==5);
	Join(0);
	REQUIRE(JAR_LO_ForceTotal(&jarLoadouts[0].character)==5);
}

static void CompletedTraining(void)
{
	for (int tier=2; tier<=3; ++tier) {
		const int id = tier==2 ? JAR_CP_ACADEMY3 : JAR_CP_ACADEMY5;
		jarCampaignProgress_t p = {0};
		p.current = id;
		Init(id,2);
		JAR_LoadoutProgress(&p);
		Join(0);
		Join(1);
		REQUIRE(!strcmp(jarLoadouts[0].character.saber[0],DEFAULT_SABER));
		REQUIRE(!strcmp(jarLoadouts[1].character.saber[1],"none"));
		REQUIRE(localClients[1].ps.fd.forcePowerLevel[FP_PUSH] == tier-1);
		jarCampaignCharacter_t returning = {0};
		REQUIRE(JAR_LoadoutExport(1,&returning));
		Q_strncpyz(returning.saber[1],"secondary",sizeof(returning.saber[1]));
		p.selecting = 1;
		p.completed = JAR_CP_Bit(id);
		p.tier = tier;
		Init(id,3);
		JAR_LoadoutProgress(&p);
		Join(0);
		Join(1);
		REQUIRE(JAR_LoadoutImport(2,&returning));
		Join(2);
		const int expected = tier==2 ? (1<<SS_FAST)|(1<<SS_MEDIUM) :
			JAR_LO_STYLES|(1<<SS_DUAL)|(1<<SS_STAFF);
		for (int i=0; i<3; ++i) {
			REQUIRE(jarLoadouts[i].character.knownStyles == expected);
			REQUIRE(localClients[i].ps.fd.forcePowerLevel[FP_PUSH] == tier);
			REQUIRE(JAR_LO_ForceTotal(&jarLoadouts[i].character)==0);
		}
		REQUIRE(!strcmp(jarLoadouts[0].character.saber[0],tier==2 ? DEFAULT_SABER : "double"));
		REQUIRE(!strcmp(jarLoadouts[1].character.saber[1],tier==2 ? "none" : "secondary"));
		REQUIRE(!strcmp(jarLoadouts[2].character.saber[1],tier==2 ? "none" : "secondary"));
		REQUIRE(JAR_LoadoutOffer(JAR_CP_TierMap(tier,0)));
		jarMissionOffer_t o = ReadReply(2);
		REQUIRE(o.core==tier && o.known==expected);
		o.pick.style = tier==2 ? SS_FAST : SS_STRONG;
		Select(2,&o);
		REQUIRE(JAR_LoadoutReady(2));
	}
}

static void BadInputs(void)
{
	int n;
	REQUIRE(!JAR_LO_Read("0x20",&n,1));
	REQUIRE(!JAR_LO_Read("-1",&n,1));
	REQUIRE(!JAR_LO_Read("0.5",&n,1));
	REQUIRE(!JAR_LO_Read("1000000000",&n,1));
	REQUIRE(!JAR_LO_Read("0 1",&n,1));
	REQUIRE(!JAR_LO_Read("",&n,1));
	REQUIRE(!JAR_LO_Asset("../character",1));
	REQUIRE(!JAR_LO_Asset("hilt/white",0));
	REQUIRE(!JAR_LO_Asset("/model",1));
	REQUIRE(!JAR_LO_Asset("blue;set",0));
	Init(JAR_CP_YAVIN2,1);
	Join(0);
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_RAIL));
	jarMissionOffer_t o=ReadReply(0);
	JAR_LoadoutCancel();
	REQUIRE(JAR_LoadoutOffer(JAR_CP_T1_SOUR));
	Select(0,&o);
	REQUIRE(!JAR_LoadoutReady(0));
	o=ReadReply(0);
	o.pick.style=SS_DUAL;
	Select(0,&o);
	REQUIRE(!JAR_LoadoutReady(0));
	o.pick.style=SS_MEDIUM;
	o.pick.power=99;
	Select(0,&o);
	REQUIRE(!JAR_LoadoutReady(0));
	o.pick.power=0;
	o.pick.useProfile=2;
	Select(0,&o);
	REQUIRE(!JAR_LoadoutReady(0));
}

static void BonusGear(void)
{
	const int chain[] = {JAR_CP_HOTH3,JAR_CP_VJUN2,JAR_CP_VJUN3,JAR_CP_TASPIR2,JAR_CP_KOR1,JAR_CP_KOR2};
	const int origins[] = {JAR_CP_HOTH2,JAR_CP_VJUN1,JAR_CP_VJUN1,JAR_CP_TASPIR1,JAR_CP_TASPIR1,JAR_CP_TASPIR1};
	bonus = (1u<<WP_CONCUSSION) | (1u<<WP_DEMP2) | (1u<<WP_ROCKET_LAUNCHER);
	for (int i=0; i<ARRAY_LEN(chain); ++i) {
		jarCampaignCharacter_t p = {0};
		bonusDestination = -1;
		JAR_LO_Enter(&p,chain[i],1);
		REQUIRE(bonusDestination == origins[i] && (p.weapons & bonus) == bonus);
		REQUIRE(p.weapon == WP_SABER && (p.weapons & (1u<<WP_SABER)));
		REQUIRE(p.missionGear[0] == WP_BLASTER && p.missionGear[1] == WP_DISRUPTOR);
		REQUIRE(p.ammo[AMMO_ROCKETS] == ammoData[AMMO_ROCKETS].max);
		p.ammo[AMMO_ROCKETS] = 1;
		REQUIRE(JAR_LoadoutTransition(&p,chain[i]) && p.ammo[AMMO_ROCKETS] == 1);
	}
	jarCampaignCharacter_t p = {0};
	REQUIRE(JAR_LoadoutTransition(&p,JAR_CP_T1_RAIL) && bonusDestination == JAR_CP_T1_RAIL);
	REQUIRE((p.weapons & bonus) == bonus);
	bonusDestination = -1;
	JAR_LO_Enter(&p,JAR_CP_T2_DPRED,1);
	REQUIRE(p.weapons == (1u<<WP_NONE) && p.ammo[AMMO_ROCKETS] == 0 && bonusDestination == -1);
	JAR_LO_Enter(&p,JAR_CP_YAVIN2,1);
	REQUIRE(p.weapons == (1u<<WP_SABER) && bonusDestination == -1);
	bonus = 0;
}

static void CarriedWeaponMedia(void)
{
	const unsigned kit = (1u<<WP_BLASTER)|(1u<<WP_DISRUPTOR)|(1u<<WP_THERMAL);
	const int chain[] = {JAR_CP_HOTH3,JAR_CP_VJUN2,JAR_CP_VJUN3,JAR_CP_TASPIR2,JAR_CP_KOR1,JAR_CP_KOR2};
	const jarCampaignRandom_t roll = {JAR_CR_DEFAULT,73,0}, off = {0};
	for (int i=0; i<ARRAY_LEN(chain); ++i) for (int seat=0; seat<2; ++seat) {
		Init(chain[i],2);
		jarCampaignSave_t entry = {0};
		jarCampaignCharacter_t *p = &entry.character[0];
		entry.progress.current = chain[i];
		entry.records = entry.players = 1;
		entry.random = roll;
		bonus = (1u<<WP_CONCUSSION)|(1u<<WP_DEMP2)|(1u<<WP_ROCKET_LAUNCHER);
		JAR_LO_Enter(p,chain[i],1);
		p->ammo[AMMO_ROCKETS] = 1;
		JAR_LoadoutRestartArsenal(&entry,&off);
		const unsigned retained = bonus;
		bonus = 0;
		REQUIRE((p->weapons & retained) == retained);
		// The map already carries the ion rifle. Only publish missing items
		// as each character joins. A repeat spawn adds no traffic.
		registeredWeapons = 1u<<WP_DEMP2;
		Join(1-seat);
		REQUIRE(announcements == 1 && registeredWeapons == (kit|(1u<<WP_DEMP2)));
		for (int n=0; n<2; ++n) {
			REQUIRE(JAR_LoadoutImport(seat,p));
			Join(seat);
			REQUIRE(registeredWeapons == (kit|retained) && announcements == 2);
			const playerState_t *ps = &localClients[seat].ps;
			REQUIRE((unsigned)ps->stats[STAT_WEAPONS] == p->weapons && ps->ammo[AMMO_ROCKETS] == 1);
		}
	}

	// The active arsenal already registered the repeater. Identical kits
	// across two players and a respawn only need one update in total.
	bonus = 1u<<WP_REPEATER;
	Init(JAR_CP_TASPIR1,2);
	registeredWeapons = bonus;
	Join(0);
	Join(1);
	Join(0);
	REQUIRE(registeredWeapons == (kit|bonus) && announcements == 1);

	// Only human players in multiplayer campaigns need this update.
	Init(JAR_CP_KOR1,1);
	level.maxclients = 1;
	Join(0);
	REQUIRE(!tableReads && !registeredWeapons && !announcements);
	Init(JAR_CP_KOR1,2);
	g_entities[0].r.svFlags |= SVF_BOT;
	Join(0);
	REQUIRE(!tableReads && !registeredWeapons && !announcements);
	Init(JAR_CP_KOR1,2);
	static gNPC_t actor;
	g_entities[0].NPC = &actor;
	localClients[1].sess.sessionTeam = TEAM_SPECTATOR;
	Join(0);
	Join(1);
	REQUIRE(!tableReads && !registeredWeapons && !announcements);
	Init(JAR_CP_KOR1,2);
	campaign = 0;
	JAR_LoadoutSpawn(&g_entities[1]);
	REQUIRE(!tableReads && !registeredWeapons && !announcements);

	// A saved inventory can differ from the original equipment offer.
	// Advertise only what the character is actually carrying.
	bonus = 0;
	Init(JAR_CP_KOR1,2);
	jarCampaignCharacter_t custom = {0};
	custom.missionGear[0] = WP_FLECHETTE;
	custom.missionGear[1] = WP_CONCUSSION;
	custom.missionGear[2] = WP_TRIP_MINE;
	JAR_LO_Enter(&custom,JAR_CP_KOR1,1);
	custom.weapons &= ~(1u<<WP_FLECHETTE);
	custom.weapons |= 1u<<WP_BOWCASTER;
	REQUIRE(JAR_LoadoutImport(1,&custom));
	Join(1);
	REQUIRE(registeredWeapons == ((1u<<WP_BOWCASTER)|(1u<<WP_CONCUSSION)|(1u<<WP_TRIP_MINE)));
	REQUIRE(announcements == 1);
}

static void RestartArsenal(void)
{
	const jarCampaignRandom_t rules[] = {
		{0}, {JAR_CR_DEFAULT,73,0}, {JAR_CR_ARSENAL,73,0}, {JAR_CR_DEFAULT,74,0}, {0}
	};
	int reissued = 0;
	for (int id=0; id<JAR_CP_COUNT; ++id) {
		Init(id,1);
		Join(0);
		jarCampaignSave_t entry = {0};
		entry.players = 1;
		entry.records = JAR_CS_RECORDS;
		entry.progress.current = id;
		REQUIRE(JAR_LoadoutExport(0,&entry.character[0]));
		// Include offline profiles with the chosen DEMP2 overlapping seed
		// 73 and the bowcaster overlapping seed 74.
		for (int n=1; n<entry.records; ++n) {
			jarCampaignCharacter_t *p = &entry.character[n];
			p->missionGear[0] = WP_BOWCASTER;
			p->missionGear[1] = WP_DEMP2;
			p->missionGear[2] = WP_DET_PACK;
			JAR_LO_Enter(p,id,1);
			p->health = 47+n;
			p->armor = 8;
			p->holdables = 1u<<HI_MEDPAC;
			p->force[FP_HEAL] = 2;
			if (p->weapons & (1u<<WP_DEMP2)) p->weapon = WP_DEMP2;
		}
		const int issued = (JAR_CP_Map(id)->flags & JAR_CP_WEAPONS) && id!=JAR_CP_T2_DPRED;
		reissued += issued;
		for (int step=1; step<ARRAY_LEN(rules); ++step) {
			jarCampaignSave_t expected = entry;
			if (issued) {
				bonus = JAR_CampaignArsenalFor(id,&rules[step]);
				for (int n=0; n<entry.records; ++n) {
					jarCampaignCharacter_t *p = &expected.character[n];
					jarCampaignCharacter_t fresh = *p;
					JAR_LO_Enter(&fresh,id,1);
					p->weapons = fresh.weapons;
					memcpy(p->ammo,fresh.ammo,sizeof(p->ammo));
				}
				bonus = 0;
			}
			JAR_LoadoutRestartArsenal(&entry,&rules[step]);
			REQUIRE(!memcmp(&entry,&expected,sizeof(entry)));
			if (issued && step == 1) {
				// The stock and player-selected masks from the two-client fixtures.
				REQUIRE(entry.character[0].weapons == 39544 && entry.character[15].weapons == 51864);
				REQUIRE(entry.character[0].ammo[AMMO_ROCKETS] == ammoData[AMMO_ROCKETS].max);
			}
			entry.random = rules[step];
			expected = entry;
			JAR_LoadoutRestartArsenal(&entry,&rules[step]);
			REQUIRE(!memcmp(&entry,&expected,sizeof(entry)));
		}
	}
	REQUIRE(reissued == 17);

	// Mixed entries must not lose earned equipment or regain spent rounds.
	Init(JAR_CP_T1_RAIL,1);
	jarCampaignSave_t entry = {0};
	entry.records = 7;
	entry.players = 1;
	entry.progress.current = JAR_CP_T1_RAIL;
	bonus = JAR_CampaignArsenalFor(entry.progress.current,&rules[1]);
	for (int i=0; i<entry.records; ++i) JAR_LO_Enter(&entry.character[i],entry.progress.current,1);
	bonus = 0;
	entry.random = rules[1];
	entry.character[0].missionSerial = 0;
	entry.character[1].ammo[AMMO_ROCKETS]--;
	entry.character[2].weapons |= 1u<<WP_FLECHETTE;
	entry.character[3].missionGear[0] = 0;
	entry.character[4].missionGear[0] = WP_FLECHETTE;
	entry.character[5].weapon = WP_NONE;
	entry.character[6].weapon = WP_ROCKET_LAUNCHER;
	jarCampaignSave_t expected = entry;
	JAR_LO_Equip(&expected.character[6]);
	JAR_LoadoutRestartArsenal(&entry,&rules[0]);
	REQUIRE(!memcmp(&entry,&expected,sizeof(entry)));
}

int main(void)
{
	api.Cvar_VariableIntegerValue=OfferServerId;
	api.GetUserinfo=GetUserinfo;
	api.GetConfigstring=ItemTable;
	api.SendServerCommand=Send;
	api.Argv=Argv;
	api.Argc=Argc;
	profile[0]="\\model\\jedi_hm/default\\saber1\\double\\saber2\\none\\color1\\0";
	profile[1]="\\model\\jedi_hf/head_a1|torso_a1|lower_a1\\saber1\\straight\\saber2\\secondary"
		"\\color1\\#6D42af\\color2\\Green\\char_color_red\\202\\char_color_green\\155\\char_color_blue\\99";
	profile[2]="\\model\\jedi_rm/default\\saber1\\single\\color1\\1";
	profile[3]="\\model\\jedi_tf/default\\saber1\\single\\color1\\4";
	RuleMatrix();
	BonusGear();
	CarriedWeaponMedia();
	RestartArsenal();
	ReloadOffers();
	Party();
	DownedInventory();
	MountedInventory();
	ReturningChoices();
	StylesAndAppearance();
	RestoredBlade();
	CurrentStance();
	OfflineAndScript();
	CompletedTraining();
	BadInputs();
	printf("Campaign equipment: %u checks across %d map starts and %d map pairs.\n",
		checks,JAR_CP_COUNT,JAR_CP_COUNT*JAR_CP_COUNT);
	return 0;
}
