// SPDX-License-Identifier: GPL-2.0-only
// Client and server read the same local animation table. Only cinematic
// sequences override the humanoid defaults. Ordinary movement, face and
// weapon clips continue to use the primary skeleton.
#include "qcommon/jar_campaign_clips.h"
#include "jar_campaign_progression.h"

void BG_CampaignClips(const char *map)
{
	const int id = map && *map ? JAR_CP_MapId(map) : -1;
	const char *levelName = id>=0 ? JAR_CP_MapName(id) : NULL;
	fileHandle_t f=0;
	char path[MAX_QPATH];
	char file[16384];
	int size,count=0;
	trap->Cvar_Set(JAR_CIN_BANK,"");
	if (!levelName) return;
	Com_sprintf(path,sizeof(path),JAR_CIN_FOLDER "animation.cfg",levelName);
	size = trap->FS_Open(path,&f,FS_READ);
	if (size<=0 || size>=(int)sizeof(file)) {
		if (f) trap->FS_Close(f);
		return;
	}
	trap->FS_Read(file,size,f);
	trap->FS_Close(f);
	file[size] = 0;
	if (BG_ParseAnimationFile("models/players/_humanoid/animation.cfg",bgHumanoidAnimations,qtrue)<0) return;
	for (char *row=file; row && *row; ) {
		char name[MAX_QPATH];
		int first,frames,loop,number;
		float fps;
		char *next = strchr(row,'\n');
		if (next) *next++ = 0;
		if (sscanf(row,"%63s %d %d %d %f",name,&first,&frames,&loop,&fps)==5 &&
		    !Q_stricmpn(name,"BOTH_CIN_",9) && first>=0 && frames>0 &&
		    frames<=JAR_CIN_FRAME && first<=JAR_CIN_FRAME-frames &&
		    loop>=-1 && loop<=frames && isfinite(fps) && fabsf(fps)>=1 && fabsf(fps)<=1000 &&
		    (number=GetIDForString(animTable,name))>=BOTH_CIN_1 && number<=BOTH_CIN_50) {
			animation_t *anim=&bgHumanoidAnimations[number];
			anim->firstFrame = (unsigned short)(JAR_CIN_FRAME+first);
			anim->numFrames = (unsigned short)frames;
			anim->loopFrames = loop;
			anim->frameLerp = (int)(fps<0 ? floor(1000.0f/fps) : ceil(1000.0f/fps));
			++count;
		}
		row=next;
	}
	if (count) {
		trap->Cvar_Set(JAR_CIN_BANK,levelName);
		Com_Printf("Campaign animations %s: %i clips\n",levelName,count);
	}
}
