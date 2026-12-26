// SPDX-License-Identifier: GPL-2.0-only
// Native info-string routines, including the original prepend and size limit.
#include "qcommon/jar_campaign_serverinfo.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%d: %s\n",__LINE__,#x); exit(1); } } while (0)
static int notices;
void QDECL Com_Printf(const char *format, ...) { ++notices; }
void NORETURN QDECL Com_Error(int code, const char *format, ...) { abort(); }

static cvar_t fields[20];
static int count;
static cvar_t *Add(char *name, char *value, uint32_t flags) {
    CHECK(count < ARRAY_LEN(fields));
    cvar_t *v = fields + count;
    if (count) fields[count-1].next = v;
    ++count;
    v->name = name;
    v->string = value;
    v->flags = flags;
    return v;
}

static void Stock(char *info) {
    *info = 0;
    for (const cvar_t *v=fields; v; v=v->next)
        if (!(v->flags & CVAR_INTERNAL) && v->name && (v->flags & CVAR_SERVERINFO))
            Info_SetValueForKey(info,v->name,v->string);
}

static void Unchanged(void) {
    char info[MAX_INFO_STRING] = "unchanged";
    CHECK(!JAR_PackCampaignServerInfo(info,fields) && !strcmp(info,"unchanged"));
}

static void Retained(const char *optional) {
    char info[MAX_INFO_STRING], again[MAX_INFO_STRING];
    notices = 0;
    CHECK(JAR_PackCampaignServerInfo(info,fields) && strlen(info) < MAX_INFO_STRING);
    CHECK(JAR_PackCampaignServerInfo(again,fields) && !strcmp(info,again) && notices == 0);
    for (const cvar_t *v=fields; v; v=v->next) {
        const char *value = Info_ValueForKey(info,v->name);
        if ((v->flags & CVAR_INTERNAL) || !(v->flags & CVAR_SERVERINFO) || !strcmp(v->name,"invalid") ||
            ((!strcmp(v->name,"sv_keywords") || !strcmp(v->name,"tail")) && strcmp(v->name,optional)))
            CHECK(!*value);
        else CHECK(!strcmp(value,v->string));
    }
}

int main(void) {
    const uint32_t visible = CVAR_SERVERINFO;
    char description[MAX_INFO_STRING+32], info[MAX_INFO_STRING];
    Add("sv_keywords",description,visible);
    cvar_t *campaign = Add("jar_campaign","1",visible);
    cvar_t *game = Add("g_gametype","0",visible);
    cvar_t *sandbox = Add("jar_sandbox","0",visible);
    cvar_t *map = Add("mapname","t1_surprise",visible);
    Add("protocol","26",visible);
    cvar_t *remix = Add("jar_remix","524287:2147483647:1",visible | CVAR_ROM);
    cvar_t *seats = Add("sv_maxclients","4",visible);
    Add("tail","ok",visible);
    Add("hidden","excluded",visible | CVAR_INTERNAL);
    Add("profile","excluded",CVAR_USERINFO);

    *description = 0;
    Stock(info);
    const int room = MAX_INFO_STRING-1-(int)strlen(info)-(int)strlen("\\sv_keywords\\");
    memset(description,'a',sizeof(description));
    description[room] = 0;
    Stock(info);
    CHECK(strlen(info) == MAX_INFO_STRING-1);
    Unchanged();
    description[room] = 'a';
    description[room+1] = 0;
    Retained("sv_keywords");

    // With a longer description, the stock packer drops the seat count.
    description[room+1] = 'a';
    description[room+12] = 0;
    Stock(info);
    CHECK(!*Info_ValueForKey(info,"sv_maxclients"));
    Retained("tail");
    memset(description,'x',sizeof(description)-1);
    description[sizeof(description)-1] = 0;
    Add("invalid","contains;separator",visible);
    Retained("tail");

    // No fallback for other modes, malformed settings, or hidden rules.
    cvar_t *controls[] = {campaign,game,sandbox,map,seats,remix,remix,remix};
    char *values[] = {"0","4","1","mp/duel1","8","","0:0:0","524287:2147483648:1"};
    for (int i=0; i<ARRAY_LEN(controls); ++i) {
        char *saved = controls[i]->string;
        controls[i]->string = values[i];
        Unchanged();
        controls[i]->string = saved;
    }
    remix->flags |= CVAR_INTERNAL;
    Unchanged();
    puts("Campaign serverinfo size boundary, capacity, privacy and mode guards passed.");
    return 0;
}
