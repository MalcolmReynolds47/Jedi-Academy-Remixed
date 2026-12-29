// SPDX-License-Identifier: GPL-2.0-only
// Included once in g_client.c. Keep party state out of general MP userinfo
// and the Sandbox inventory. The host decides when a prepared offer commits.
#include "g_jar_campaign_loadout.h"
#include "w_saber.h"
#include "jar_campaign_loadout.h"
#include "jar_mp_emplaced.h"
#include "jar_saber_rgb.h"

extern qboolean JAR_CampaignActive(void);
extern qboolean WP_SaberParseParms(const char *name, saberInfo_t *saber);
extern saber_colors_t TranslateSaberColor(const char *name);
#include "g_jar_campaign_gear.inc"

typedef struct {
	jarCampaignCharacter_t character, outgoing;
	jarMissionOffer_t offer;
	qboolean valid, spawned, prepared, learned;
} jarLoadoutSlot_t;

static jarLoadoutSlot_t jarLoadouts[MAX_CLIENTS];
// Confirmed decisions belong to roster records, even while a new player
// occupies a departed member's seat. These stay private until commit.
static struct {
	jarMissionOffer_t offer;
	jarCampaignCharacter_t outgoing;
} jarWaitingChoices[JAR_CS_RECORDS];
static int jarLoadoutMap = JAR_CP_INVALID, jarLoadoutTarget = JAR_CP_INVALID;
enum { JAR_LO_MAX_SERIAL = 999999999 }; // Nine decimal digits in JAR_LO_Read.
static int jarLoadoutSequence, jarLoadoutEarned, jarLoadoutTraining, jarLoadoutReward[NUM_FORCE_POWERS];
static const char *const jarTintKeys[] = {"char_color_red","char_color_green","char_color_blue"};

static void JAR_LO_Send(int slot, const jarMissionOffer_t *o, int open);
static void JAR_LO_Invite(int slot);

static qboolean JAR_LO_Slot(int slot)
{
	return slot >= 0 && slot < MAX_CLIENTS && slot < level.maxclients &&
		jarLoadoutMap >= 0 && JAR_CampaignActive();
}

static qboolean JAR_LO_Player(int slot)
{
	const gentity_t *ent;
	if (!JAR_LO_Slot(slot))
		return qfalse;
	ent = &g_entities[slot];
	return ent->inuse && ent->client && ent->client->pers.connected == CON_CONNECTED &&
		ent->client->sess.sessionTeam != TEAM_SPECTATOR;
}

qboolean JAR_LoadoutManaged(int slot)
{
	return JAR_LO_Slot(slot) && jarLoadouts[slot].valid;
}

void JAR_LoadoutInit(int mapId)
{
	memset(jarLoadouts,0,sizeof(jarLoadouts));
	memset(jarWaitingChoices,0,sizeof(jarWaitingChoices));
	for (int i=0; i<NUM_FORCE_POWERS; ++i)
		jarLoadoutReward[i] = -1;
	jarLoadoutMap = JAR_CP_Map(mapId) ? mapId : JAR_CP_INVALID;
	jarLoadoutTarget = JAR_CP_INVALID;
	jarLoadoutTraining = 0;
	jarLoadoutEarned = 0;
	// Loading the same selection checkpoint can reset level.startTime
	// to zero. Space adjacent server generations apart so the previous
	// party's invites cannot ready new seats on the next map load.
	jarLoadoutSequence = 0;
	if (jarLoadoutMap != JAR_CP_INVALID) {
		const uint32_t generation = (uint32_t)trap->Cvar_VariableIntegerValue("sv_serverid");
		jarLoadoutSequence = (int)(((uint64_t)generation * 1024u) % JAR_LO_MAX_SERIAL);
	}
}

void JAR_LoadoutProgress(const jarCampaignProgress_t *progress)
{
	if (!progress)
		return;
	// The mission picker still runs on the Academy map after training.
	// Its entry tier understates what a returning or new member can use.
	jarLoadoutTraining = progress->selecting && progress->current == jarLoadoutMap &&
		JAR_CP_Done(progress,jarLoadoutMap) ? JAR_CP_OpensTier(jarLoadoutMap) : 0;
	jarLoadoutEarned = 0;
	for (int i=0; i<JAR_CP_COUNT; ++i)
		if ((JAR_CP_Map(i)->flags & JAR_CP_FORCE_POINT) &&
			(JAR_CP_Done(progress,i) || i == progress->current))
			++jarLoadoutEarned;
}

void JAR_LoadoutDisconnect(int slot)
{
	if (slot >= 0 && slot < MAX_CLIENTS)
		memset(&jarLoadouts[slot],0,sizeof(jarLoadouts[slot]));
}

static int JAR_LO_Asset(const char *s, int model)
{
	if (!s || !*s || *s == '/')
		return 0;
	for (int i=0; i<MAX_QPATH; ++i) {
		const char c = s[i];
		if (!c)
			return 1;
		if (c == '.' && i && s[i-1] == '.')
			return 0;
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
			c == '_' || c == '+' || c == '-' || c == '.' || (model && (c == '|' || c == '/')))
			continue;
		return 0;
	}
	return 0;
}

static void JAR_LO_Appearance(jarCampaignCharacter_t *p)
{
	byte rgb[3];
	saberInfo_t saber = {0};
	if (!JAR_LO_Asset(p->model,1))
		Q_strncpyz(p->model,"jedi_hm/default",sizeof(p->model));
	for (int i=0; i<2; ++i) {
		if (!JAR_LO_Asset(p->saber[i],0))
			Q_strncpyz(p->saber[i],i?"none":DEFAULT_SABER,sizeof(p->saber[i]));
		p->blade[i][sizeof(p->blade[i])-1] = '\0';
		if (p->blade[i][0] >= '0' && p->blade[i][0] <= '5' && !p->blade[i][1])
			p->saberColor[i] = p->blade[i][0]-'0';
		else if (JAR_ParseSaberRGB(p->blade[i],rgb))
			p->saberColor[i] = SABER_BLUE;
		else {
			// Save a named color in the same form as the MP picker.
			p->saberColor[i] = TranslateSaberColor(p->blade[i]);
			p->blade[i][0] = '0' + p->saberColor[i];
			p->blade[i][1] = '\0';
		}
	}
	for (int i=0; i<3; ++i)
		p->rgba[i] = JAR_LO_Clamp(p->rgba[i],0,255);
	p->rgba[3] = 255;
	// Keep the saved MP profile intact. A two-handed starting hilt falls
	// back to the stock single until the player builds a new saber.
	if (!WP_SaberParseParms(p->saber[0],&saber) ||
		(!(p->knownStyles & (1<<SS_STAFF)) && (saber.saberFlags & SFL_TWO_HANDED))) {
		Q_strncpyz(p->saber[0],DEFAULT_SABER,sizeof(p->saber[0]));
	} else {
		Q_strncpyz(p->saber[0],saber.name,sizeof(p->saber[0]));
	}
	if (!(p->knownStyles & (1<<SS_DUAL)) || (saber.saberFlags & SFL_TWO_HANDED))
		Q_strncpyz(p->saber[1],"none",sizeof(p->saber[1]));
}

static void JAR_LO_MPProfile(int slot, jarCampaignCharacter_t *p)
{
	char info[MAX_INFO_STRING];
	trap->GetUserinfo(slot,info,sizeof(info));
	Q_strncpyz(p->model,Info_ValueForKey(info,"model"),sizeof(p->model));
	for (int i=0; i<2; ++i) {
		Q_strncpyz(p->saber[i],Info_ValueForKey(info,i?"saber2":"saber1"),sizeof(p->saber[i]));
		Q_strncpyz(p->blade[i],Info_ValueForKey(info,i?"color2":"color1"),sizeof(p->blade[i]));
	}
	for (int i=0; i<3; ++i) {
		const char *v = Info_ValueForKey(info,jarTintKeys[i]);
		p->rgba[i] = *v ? JAR_LO_Clamp(atoi(v),0,255) : 255;
	}
	JAR_LO_Appearance(p);
}

// Overlay only the game module's local copy, after normal validation. Never
// write the campaign's stored cosmetics back to the user's MP profile.
void JAR_LoadoutUserinfo(int slot, char *userinfo)
{
	const jarCampaignCharacter_t *p;
	if (!userinfo || !JAR_LoadoutManaged(slot))
		return;
	p = &jarLoadouts[slot].character;
	Info_SetValueForKey(userinfo,"model",p->model);
	// A returning player may have changed their MP character. Match
	// the six campaign models' sounds.cfg files, including custom skins.
	// Other models keep the voice hint supplied by the client.
	char model[MAX_QPATH];
	Q_strncpyz(model,p->model,sizeof(model));
	char *skin = strchr(model,'/');
	if (skin)
		*skin = '\0';
	if (!Q_stricmp(model,"jedi_hf") || !Q_stricmp(model,"jedi_tf") || !Q_stricmp(model,"jedi_zf"))
		Info_SetValueForKey(userinfo,"sex","female");
	else if (!Q_stricmp(model,"jedi_hm") || !Q_stricmp(model,"jedi_rm") || !Q_stricmp(model,"jedi_kdm"))
		Info_SetValueForKey(userinfo,"sex","male");
	for (int i=0; i<2; ++i) {
		Info_SetValueForKey(userinfo,i?"saber2":"saber1",p->saber[i]);
		Info_SetValueForKey(userinfo,i?"color2":"color1",p->blade[i]);
	}
	for (int i=0; i<3; ++i)
		Info_SetValueForKey(userinfo,jarTintKeys[i],va("%d",p->rgba[i]));
	Info_SetValueForKey(userinfo,"handicap","100");
}

static void JAR_LO_CatchUp(jarCampaignCharacter_t *p)
{
	if (jarLoadoutTraining > 1)
		JAR_LO_Core(p,jarLoadoutTraining);
	// A late joiner receives the party's earned points exactly once.
	int missing = jarLoadoutEarned - JAR_LO_ForceTotal(p);
	while (missing-- > 0) {
		const int best = JAR_LO_DefaultPower(p);
		if (best < 0)
			break;
		++p->force[jarMissionPowers[best].id];
	}
	for (int i=0; i<NUM_FORCE_POWERS; ++i)
		if (jarLoadoutReward[i] >= 0)
			p->force[i] = jarLoadoutReward[i];
	JAR_LO_Side(p);
}

static void JAR_LO_Normalize(jarCampaignCharacter_t *p)
{
	p->maxHealth = 100;
	p->health = JAR_LO_Clamp(p->health,0,200);
	p->armor = JAR_LO_Clamp(p->armor,0,200);
	p->weapons &= JAR_LO_WeaponMask();
	if (!p->weapons)
		p->weapons = 1u<<WP_NONE;
	if (p->weapon < WP_NONE || p->weapon >= WP_EMPLACED_GUN || !(p->weapons & (1u<<p->weapon))) {
		p->weapon = WP_NONE;
		for (int i=WP_SABER; i<WP_EMPLACED_GUN; ++i) {
			if (p->weapons & (1u<<i)) {
				p->weapon = i;
				break;
			}
		}
		if (p->weapon == WP_NONE && (p->weapons & (1u<<WP_MELEE)))
			p->weapon = WP_MELEE;
		if (p->weapon == WP_NONE && (p->weapons & (1u<<WP_STUN_BATON)))
			p->weapon = WP_STUN_BATON;
	}
	p->holdables &= ((1u<<HI_NUM_HOLDABLE)-1u) & ~1u;
	for (int i=0; i<JAR_CS_AMMO; ++i)
		p->ammo[i] = i < AMMO_MAX ? JAR_LO_Clamp(p->ammo[i],0,ammoData[i].max) : 0;
	for (int i=0; i<NUM_FORCE_POWERS; ++i)
		p->force[i] = JAR_LO_Clamp(p->force[i],0,3);
	p->force[FP_TEAM_HEAL] = p->force[FP_TEAM_FORCE] = 0;
	p->forceRank = JAR_LO_Clamp(p->forceRank,0,MAX_FORCE_RANK);
	p->knownStyles &= JAR_LO_STYLES | (1<<SS_DUAL) | (1<<SS_STAFF);
	p->knownStyles |= 1<<SS_MEDIUM;
	if (p->saberStyle <= SS_NONE || p->saberStyle >= SS_NUM_SABER_STYLES ||
		!(p->knownStyles & (1<<p->saberStyle)))
		p->saberStyle = SS_MEDIUM;
	if (!JAR_LO_Gear(p->missionGear,3))
		memset(p->missionGear,0,sizeof(p->missionGear));
}

qboolean JAR_LoadoutImport(int slot, const jarCampaignCharacter_t *profile)
{
	jarCampaignCharacter_t p;
	if (!profile || !JAR_LO_Slot(slot) || profile->missionSerial < 0 ||
		profile->missionSerial > JAR_CP_COUNT)
		return qfalse;
	p = *profile;
	JAR_LO_Normalize(&p);
	if (p.missionSerial != jarLoadoutMap+1 && !JAR_LoadoutTransition(&p,jarLoadoutMap))
		return qfalse;
	JAR_LO_CatchUp(&p);
	JAR_LO_Appearance(&p);
	JAR_LoadoutDisconnect(slot);
	jarLoadouts[slot].character = p;
	jarLoadouts[slot].valid = qtrue;
	return qtrue;
}

static void JAR_LO_Begin(int slot)
{
	jarLoadoutSlot_t *s;
	if (!JAR_LO_Slot(slot))
		return;
	s = &jarLoadouts[slot];
	if (!s->valid) {
		jarCampaignCharacter_t *p = &s->character;
		p->saberStyle = SS_MEDIUM;
		JAR_LO_Enter(p,jarLoadoutMap,1);
		JAR_LO_CatchUp(p);
		JAR_LO_MPProfile(slot,p);
		s->valid = qtrue;
	}
}

static int JAR_LO_CarriedWeapon(const gentity_t *player)
{
	const playerState_t *ps = &player->client->ps;
	const int seat = player->r.ownerNum;
	// A disconnect or death can be captured before the native dismount.
	// Pmove can already have cleared emplacedIndex at this point.
	if (ps->weapon != WP_EMPLACED_GUN || seat < MAX_CLIENTS || seat >= ENTITYNUM_WORLD ||
		(ps->emplacedIndex && ps->emplacedIndex != seat) || ps->clientNum != player->s.number)
		return ps->weapon;
	const gentity_t *gun = &g_entities[seat];
	if (!gun->inuse || gun->s.number != seat || gun->activator != player ||
		gun->s.emplacedOwner != player->s.number || gun->s.activeForcePass != NUM_FORCE_POWERS+1)
		return ps->weapon;
	// Mirror the chair and E-Web detach paths. Normalization still requires
	// an owned weapon and strips the temporary emplacement from the mask.
	return JAR_MP_EWebState(&gun->s) ? gun->genericValue11 : gun->s.weapon;
}

static void JAR_LO_Inventory(int slot, jarCampaignCharacter_t *out)
{
	const playerState_t *ps = &g_entities[slot].client->ps;
	out->weapon = JAR_LO_CarriedWeapon(&g_entities[slot]);
	out->weapons = (uint32_t)ps->stats[STAT_WEAPONS];
	out->holdables = (uint32_t)ps->stats[STAT_HOLDABLE_ITEMS];
	for (int i=0; i<AMMO_MAX; ++i)
		out->ammo[i] = ps->ammo[i];
	if (!jarLoadouts[slot].learned)
		out->saberStyle = ps->fd.saberAnimLevel;
	// Persist the learned ranks. Temporary Force boons, suppressed levels
	// and spectator states must never become permanent campaign ranks.
	JAR_LO_Normalize(out);
}

// Disconnect exports and clears the slot before the regular MP drop runs.
// Identify the departing player without relying on the cleared loadout.
qboolean JAR_LoadoutKeepsWeapon(const gentity_t *ent)
{
	return JAR_LO_Player(ent->s.number) && ent == &g_entities[ent->s.number] &&
		!(ent->r.svFlags & SVF_BOT);
}

void JAR_LoadoutDowned(const gentity_t *ent)
{
	if (!JAR_LoadoutKeepsWeapon(ent))
		return;
	jarLoadoutSlot_t *s = &jarLoadouts[ent->s.number];
	if (!s->spawned || s->prepared)
		return;
	// Capture before death clears the holdables. The next life keeps
	// pickups and spent ammunition, even if the player leaves while down.
	JAR_LO_Inventory(ent->s.number,&s->character);
	s->character.health = JAR_REGROUP_HEALTH;
	s->character.armor = 0;
}

static void JAR_LO_Snapshot(int slot, jarCampaignCharacter_t *out)
{
	const jarLoadoutSlot_t *s = &jarLoadouts[slot];
	*out = s->prepared ? s->outgoing : s->character;
	if (s->spawned && !s->prepared && JAR_LO_Player(slot) && g_entities[slot].health > 0) {
		out->health = g_entities[slot].health;
		out->armor = g_entities[slot].client->ps.stats[STAT_ARMOR];
		JAR_LO_Inventory(slot,out);
	}
}

qboolean JAR_LoadoutExport(int slot, jarCampaignCharacter_t *profile)
{
	jarCampaignCharacter_t p;
	if (!profile || !JAR_LoadoutManaged(slot))
		return qfalse;
	JAR_LO_Snapshot(slot,&p);
	// Keep the destination record's host-resolved identity.
	memcpy(p.guid,profile->guid,sizeof(p.guid));
	*profile = p;
	return qtrue;
}

static void JAR_LO_Force(gclient_t *client, const jarCampaignCharacter_t *p)
{
	forcedata_t *fd = &client->ps.fd;
	fd->forcePowersKnown = 0;
	for (int i=0; i<NUM_FORCE_POWERS; ++i) {
		fd->forcePowerLevel[i] = fd->forcePowerBaseLevel[i] = p->force[i];
		if (p->force[i])
			fd->forcePowersKnown |= 1<<i;
	}
	fd->forceSide = p->forceSide;
	fd->forceRank = p->forceRank;
	fd->forcePower = fd->forcePowerMax = FORCE_POWER_MAX;
	if (fd->forcePowerSelected < 0 || fd->forcePowerSelected >= NUM_FORCE_POWERS ||
		!(fd->forcePowersKnown & (1<<fd->forcePowerSelected)))
		fd->forcePowerSelected = p->force[FP_PUSH] ? FP_PUSH : FP_HEAL;
	client->sess.selectedFP = fd->forcePowerSelected;
}

void JAR_LoadoutRestoreHolster(gentity_t *ent, int holster)
{
	gclient_t *client = ent->client;
	forcedata_t *fd = &client->ps.fd;
	client->ps.saberHolstered = ent->s.saberHolstered = holster;
	// Spawn selected the base stance for both blades. Match ClientThink
	// before the first restored snapshot, even if guest input arrives late.
	if (holster != 1)
		return;
	if (fd->saberAnimLevelBase == SS_DUAL)
		fd->saberAnimLevel = fd->saberDrawAnimLevel = SS_FAST;
	else if (fd->saberAnimLevelBase == SS_STAFF && client->saber[0].singleBladeStyle != SS_NONE)
		fd->saberAnimLevel = fd->saberDrawAnimLevel = client->saber[0].singleBladeStyle;
}

int JAR_LoadoutNextStyle(gentity_t *ent, int current)
{
	const int slot = ent->s.number;
	if (!ent->client || !JAR_LoadoutManaged(slot))
		return 0;
	const int known = jarLoadouts[slot].character.knownStyles;
	for (int i=1; i<=3; ++i) {
		const int next = SS_FAST + (current + i - SS_FAST + 3)%3;
		if ((known & (1<<next)) && WP_SaberStyleValidForSaber(&ent->client->saber[0],
			&ent->client->saber[1],ent->client->ps.saberHolstered,next))
			return next;
	}
	return current;
}

// A teammate can see a projectile before seeing its shooter. The map's
// pickups need not cover the player's chosen kit or carried bonus weapons.
static void JAR_LO_RegisterWeapons(uint32_t weapons)
{
	if (level.maxclients < 2) return;
	char items[MAX_ITEMS+1] = {0};
	qboolean changed = qfalse;
	for (int i=0; i<ARRAY_LEN(jarMissionWeapons); ++i) {
		const int id = jarMissionWeapons[i].id;
		if (!(weapons & (1u<<id))) continue;
		if (!*items) trap->GetConfigstring(CS_ITEMS,items,sizeof(items));
		gitem_t *item = BG_FindItemForWeapon((weapon_t)id);
		if (items[item-bg_itemlist] == '1') continue;
		RegisterItem(item);
		changed = qtrue;
	}
	if (changed) SaveRegisteredItems();
}

void JAR_LoadoutSpawn(gentity_t *ent)
{
	const int slot = ent->s.number;
	if (!JAR_LO_Player(slot))
		return;
	JAR_LO_Begin(slot);
	jarLoadoutSlot_t *s = &jarLoadouts[slot];
	if (s->prepared)
		return;
	gclient_t *client = ent->client;
	playerState_t *ps = &client->ps;
	jarCampaignCharacter_t *p = &s->character;
	JAR_LO_CatchUp(p);
	JAR_LO_Force(client,p);
	client->pers.maxHealth = ps->stats[STAT_MAX_HEALTH] = 100;
	ent->health = ps->stats[STAT_HEALTH] = s->spawned || p->health <= 0 ? 100 : p->health;
	ps->stats[STAT_ARMOR] = s->spawned ? 100 : p->armor;
	ps->stats[STAT_WEAPONS] = (int)p->weapons;
	if (!ent->NPC && !(ent->r.svFlags & SVF_BOT)) JAR_LO_RegisterWeapons(p->weapons);
	ps->stats[STAT_HOLDABLE_ITEMS] = (int)p->holdables;
	ps->stats[STAT_HOLDABLE_ITEM] = 0;
	for (int i=1; i<HI_NUM_HOLDABLE; ++i) {
		if (p->holdables & (1u<<i)) {
			gitem_t *item = BG_FindItemForHoldable((holdable_t)i);
			if (item)
				ps->stats[STAT_HOLDABLE_ITEM] = (int)(item-bg_itemlist);
			break;
		}
	}
	memset(ps->ammo,0,sizeof(ps->ammo));
	for (int i=0; i<AMMO_MAX; ++i)
		ps->ammo[i] = p->ammo[i];
	ps->weapon = ent->s.weapon = p->weapon;
	client->pers.cmd.weapon = (byte)p->weapon;
	ps->weaponstate = WEAPON_READY;
	ps->weaponTime = 0;
	ps->saberHolstered = 2;
	int style = p->saberStyle;
	if (client->saber[1].model[0])
		style = SS_DUAL;
	else if (client->saber[0].saberFlags & SFL_TWO_HANDED)
		style = SS_STAFF;
	else if (style == SS_DUAL || style == SS_STAFF)
		style = SS_MEDIUM;
	WP_UseFirstValidSaberStyle(&client->saber[0],&client->saber[1],0,&style);
	client->saberCycleQueue = 0;
	ps->fd.saberAnimLevelBase = ps->fd.saberAnimLevel = ps->fd.saberDrawAnimLevel =
		client->sess.saberLevel = style;
	if (!(ent->r.svFlags & SVF_BOT) && p->weapon > WP_NONE)
		trap->SendServerCommand(slot,va("jarequip %d",p->weapon));
	s->spawned = qtrue;
	if (jarLoadoutTarget >= 0 && !(ent->r.svFlags & SVF_BOT))
		JAR_LO_Invite(slot);
}

#include "g_jar_campaign_offers.inc"
