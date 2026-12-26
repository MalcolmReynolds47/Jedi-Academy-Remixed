// SPDX-License-Identifier: GPL-2.0-only
// Use the train's two authored shock strengths and half-second ramp.
static gentity_t *rail(int strength) {
	gentity_t *e=reset("trigger_hurt",64);
	level.maxclients=4;
	e->damage=strength;
	kv("delay",".5");
	CHECK(JAR_CampaignPuzzleSpawn(e));
	return e;
}

static int shock(gentity_t *e, int who, int time) {
	level.time=time;
	const int before=damage;
	e->touch(e,g_entities+who,NULL);
	return damage-before;
}

static void testRamps(void) {
	for(int strength=7;strength<=21;strength+=14) {
		for(int a=0;a<4;++a) for(int b=0;b<4;++b) {
			if(a==b) continue;
			gentity_t *e=rail(strength);
			for(int step=0;step<=5;++step)
				CHECK(shock(e,a,1000+step*100)==strength*step/5);
			// Join half a tick out of phase. Neither touch can reset,
			// advance or inherit the other character's damage clock.
			for(int step=0;step<=5;++step) {
				CHECK(shock(e,b,1550+step*100)==strength*step/5);
				CHECK(shock(e,b,1550+step*100)==0);
				CHECK(shock(e,a,1600+step*100)==strength);
			}
			CHECK(shock(e,b,2300)==0);
			CHECK(shock(e,a,2300)==strength);
		}
	}

	gentity_t *e=rail(21);
	for(int step=0;step<=2;++step) shock(e,0,1000+step*100);
	CHECK(shock(e,1,1250)==0);
	CHECK(shock(e,0,1300)==12);
	CHECK(shock(e,1,1350)==4);
	unsigned char blob[512];
	jarCheckpointStream_t stream;
	int total=0;
	JAR_CKBegin(&stream,blob,sizeof(blob));
	CHECK(JAR_CW_Timers(&stream,e,&total,qfalse) && total==4);
	const int bytes=JAR_CKFinish(&stream,1,1);
	TIMER_Clear2(e);
	// Restore into a younger map with the old leader in a new seat.
	// The replacement at slot zero owns a fresh campaign character.
	level.time=40;
	records[2]=0;
	records[0]=JAR_CS_RECORDS-1;
	total=0;
	CHECK(JAR_CKOpen(&stream,blob,bytes,1,1));
	CHECK(JAR_CW_Timers(&stream,e,&total,qtrue) && total==4);
	CHECK(shock(e,2,40)==0 && shock(e,1,40)==0 && shock(e,0,40)==0);
	CHECK(shock(e,2,90)==16 && shock(e,1,90)==0);
	CHECK(shock(e,1,140)==8 && shock(e,0,140)==4);
	CHECK(shock(e,2,190)==21);
	CHECK(shock(e,2,391)==0 && shock(e,2,491)==4);

	// Keep a legacy cooldown, but never infer personal exposure from the
	// old shared clock. An NPC must not heat the rail for a later arrival.
	e=rail(21);
	e->timestamp=1050;
	e->genericValue13=1;
	e->attackDebounceTime=950;
	e->painDebounceTime=500;
	CHECK(shock(e,0,1000)==0 && shock(e,0,1050)==0 && shock(e,0,1150)==4);
	for(int i=0;i<=5;++i) shock(e,MAX_CLIENTS,1600+100*i);
	CHECK(shock(e,1,2150)==0 && shock(e,1,2250)==4);
}
