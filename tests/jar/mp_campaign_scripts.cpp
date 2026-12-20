// Multiplayer campaign checkpoint regression. Drives the actual MP ICARUS
// parser, sequencer, task manager, variables and archive with a small fake VM.
#include "game/g_public.h"
#include "server/server.h"
#include "icarus/interface.h"
#include "icarus/GameInterface.h"
#include "icarus/Q3_Interface.h"
#include "icarus/Q3_Registers.h"
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

static sharedEntity_t entities[128];
static unsigned int now = 5000;
static int campaign = 1;
static char mapName[32] = "test";
static int allocated;
ICARUS_Instance *iICARUS;
entlist_t ICARUS_EntList;
unsigned int jarScriptTimeOffset;

void *Z_Malloc(int size, memtag_t, qboolean zero, int) {
	++allocated;
	return zero ? calloc(1, size) : malloc(size);
}
void Z_Free(void *ptr) {
	if (ptr)
		--allocated;
	free(ptr);
}
sharedEntity_t *SV_GentityNum(int num) {
	CHECK(num >= 0 && num < (int)ARRAY_LEN(entities));
	return &entities[num];
}
char *Cvar_VariableString(const char *) { return mapName; }
int Cvar_VariableIntegerValue(const char *name) { return !strcmp(name, "jar_campaign") ? campaign : 0; }
void QDECL Com_OPrintf(const char *, ...) {}
void Q3_DebugPrint(int, const char *, ...) {}
void *ICARUS_Malloc(int n) { return Z_Malloc(n, TAG_ICARUS2, qtrue); }
void ICARUS_Free(void *p) { Z_Free(p); }
void COM_DefaultExtension(char *, int, const char *) {}
void COM_StripExtension(const char *s, char *out, int n) {
	std::snprintf(out, n, "%s", s);
	if (char *end = strrchr(out, '.'))
		*end = 0;
}
int QDECL Com_sprintf(char *out, int n, const char *format, ...) {
	va_list args;
	va_start(args, format);
	int result = std::vsnprintf(out, n, format, args);
	va_end(args);
	return result;
}

int ICARUS_LinkEntity(int slot, CSequencer *s, CTaskManager *tm) {
	gSequencers[slot] = s;
	gTaskManagers[slot] = tm;
	if (entities[slot].script_targetname)
		ICARUS_EntList[entities[slot].script_targetname] = slot;
	return true;
}

#include "icarus/jar_script_checkpoint.inc"

struct IBI {
	std::vector<char> data;
	void add(const void *p, size_t n) { const char *c = (const char *)p; data.insert(data.end(), c, c + n); }
	void integer(int i) { add(&i, 4); }
	IBI() { add(IBI_HEADER_ID, IBI_HEADER_ID_LENGTH); add(&IBI_VERSION, 4); }
	void op(int id, int n, unsigned char flags = 0) { integer(id); integer(n); add(&flags, 1); }
	void text(const char *s, int kind = TK_STRING) { integer(kind); integer((int)strlen(s) + 1); add(s, strlen(s) + 1); }
	void number(float f, int kind = TK_FLOAT) { integer(kind); integer(4); add(&f, 4); }
	void run(int slot) { CHECK(gSequencers[slot]->Run(data.data(), (long)data.size()) == SEQ_OK); }
};

static void start(interface_export_t *ie) {
	iICARUS = ICARUS_Instance::Create(ie);
	for (int i = 0; i < (int)ARRAY_LEN(entities); ++i)
		entities[i].s.number = i;
}
static void finish() {
	// Also exercise deleting restored sequences at level shutdown.
	for (int i = 0; i < (int)ARRAY_LEN(entities); ++i)
		if (gSequencers[i])
			iICARUS->DeleteSequencer(gSequencers[i]);
	iICARUS->Delete();
	iICARUS = nullptr;
	Q3_InitVariables();
	ICARUS_EntList.clear();
	jarScriptTimeOffset = 0;
}

static std::vector<unsigned char> save() {
	int n = JAR_ICARUSSave(nullptr, 0);
	CHECK(n > JAR_CHECKPOINT_HEADER);
	std::vector<unsigned char> bytes(n);
	CHECK(JAR_ICARUSSave(bytes.data(), n - 1) == 0);
	CHECK(JAR_ICARUSSave(bytes.data(), n) == n);
	return bytes;
}

static int plays;
static int play(int task, int owner, const char *sound, const char *channel) {
	CHECK(!strcmp(sound, "dialogue") && !strcmp(channel, "CHAN_VOICE"));
	CHECK(JAR_ICARUSActive() && JAR_ICARUSSave(nullptr, 0) == 0);
	entities[owner].taskID[TID_CHAN_VOICE] = task;
	++plays;
	return false;
}

static void groupAndSignals(interface_export_t &ie) {
	start(&ie);
	ie.I_PlaySound = play;
	ie.I_GetEntityByName = [](const char *name) -> sharedEntity_t * {
		auto slot = ICARUS_EntList.find(name);
		return slot == ICARUS_EntList.end() ? nullptr : &entities[slot->second];
	};
	JARScriptArchive::attach(1);
	JARScriptArchive::attach(2);
	ICARUS_EntList["PARTNER"] = 2;
	iICARUS->Signal("persist");
	Q3_DeclareVariable(TK_STRING, "name");
	Q3_DeclareVariable(TK_FLOAT, "number");
	Q3_DeclareVariable(TK_VECTOR, "point");
	Q3_SetStringVariable("name", "value");
	Q3_SetFloatVariable("number", -7.25f);
	Q3_SetVectorVariable("point", "3.0 4.0 5.0");
	IBI b;
	b.op(ID_TASK, 1); b.text("line");
	b.op(ID_SOUND, 2); b.text("CHAN_VOICE", TK_IDENTIFIER); b.text("dialogue");
	b.op(ID_BLOCK_END, 0);
	b.op(ID_DO, 1); b.text("line");
	b.op(ID_WAIT, 1); b.text("line");
	b.op(ID_AFFECT, 2); b.text("PARTNER"); b.number(TYPE_FLUSH);
	b.op(ID_SIGNAL, 1); b.text("acted");
	b.op(ID_BLOCK_END, 0);
	b.op(ID_WAITSIGNAL, 1); b.text("go");
	b.op(ID_SIGNAL, 1); b.text("done");
	b.run(1);
	gTaskManagers[1]->Update();
	CHECK(plays == 1 && JAR_ICARUSActive() && !iICARUS->CheckSignal("acted"));
	CHECK(!gTaskManagers[1]->GetTaskGroup("line")->Complete());
	const int voice = entities[1].taskID[TID_CHAN_VOICE];
	CHECK(voice >= 0);
	entities[1].r.svFlags |= SVF_ICARUS_FREEZE;
	auto bytes = save();
	const int n = (int)bytes.size();
	int map[] = {-1, 8, 9};
	int missing[] = {-1, 8, -1};
	int duplicate[] = {-1, 8, 8};
	CHECK(!JAR_ICARUSLoad(bytes.data(), n, missing, 3, qtrue));
	CHECK(!JAR_ICARUSLoad(bytes.data(), n, duplicate, 3, qfalse));
	CHECK(!JAR_ICARUSLoad(bytes.data(), n - 1, map, 3, qfalse));
	bytes.back() ^= 1;
	CHECK(!JAR_ICARUSLoad(bytes.data(), n, map, 3, qfalse));
	bytes.back() ^= 1;
	strcpy(mapName, "other");
	CHECK(!JAR_ICARUSLoad(bytes.data(), n, map, 3, qfalse));
	strcpy(mapName, "test");
	campaign = 0;
	CHECK(!JAR_ICARUSLoad(bytes.data(), n, map, 3, qfalse));
	CHECK(!JAR_ICARUSSave(nullptr, 0) && !JAR_ICARUSActive());
	campaign = 1;
	CHECK(save() == bytes);
	finish();
	start(&ie);
	now = 100;
	JARScriptArchive::attach(7);
	CHECK(JAR_ICARUSLoad(bytes.data(), n, map, 3, qtrue));
	CHECK(!gSequencers[8] && varStrings.empty() && !iICARUS->CheckSignal("persist"));
	CHECK(JAR_ICARUSLoad(bytes.data(), n, map, 3, qfalse));
	CHECK(gSequencers[7] && gTaskManagers[8] && gTaskManagers[9]);
	CHECK(ICARUS_EntList["PARTNER"] == 9 && iICARUS->CheckSignal("persist"));
	CHECK(numVariables == 3 && varStrings["name"] == "value" && varFloats["number"] == -7.25f);
	CHECK(varVectors["point"] == "3.0 4.0 5.0");
	CHECK(entities[8].taskID[TID_CHAN_VOICE] == voice && (entities[8].r.svFlags & SVF_ICARUS_FREEZE));
	gTaskManagers[8]->Completed(voice);
	entities[8].taskID[TID_CHAN_VOICE] = -1;
	gTaskManagers[8]->Update();
	CHECK(!iICARUS->CheckSignal("acted"));
	entities[8].r.svFlags &= ~SVF_ICARUS_FREEZE;
	gTaskManagers[8]->Update();
	CHECK(iICARUS->CheckSignal("acted") && plays == 1 && !iICARUS->CheckSignal("done"));
	bytes = save();
	CHECK(JAR_ICARUSLoad(bytes.data(), (int)bytes.size(), nullptr, 0, qfalse));
	CHECK(gTaskManagers[8]->GetTaskGroup("line")->Complete());
	iICARUS->Signal("go");
	gTaskManagers[8]->Update();
	CHECK(iICARUS->CheckSignal("done") && !iICARUS->CheckSignal("go") && !JAR_ICARUSActive());
	finish();
	CHECK(!allocated);
}

static int draws;
static void retainedTasks(interface_export_t &ie) {
	start(&ie);
	ie.I_Random = [](float a, float b) { ++draws; return (a + b) * 0.5f; };
	JARScriptArchive::attach(3);
	IBI b;
	b.op(ID_TASK, 1); b.text("pause");
	b.op(ID_LOOP, 1); b.number(2);
	b.op(ID_WAIT, 3); b.number(Q3_INFINITE, ID_RANDOM); b.number(300); b.number(500);
	b.op(ID_BLOCK_END, 0);
	b.op(ID_BLOCK_END, 0);
	b.op(ID_DO, 1); b.text("pause");
	b.op(ID_WAIT, 1); b.text("pause");
	b.op(ID_SIGNAL, 1); b.text("looped");
	b.run(3);
	gTaskManagers[3]->Update();
	CHECK(draws == 1);
	for (int i = 0; i < 2; ++i) {
		now += 100;
		auto bytes = save();
		now += 3000;
		CHECK(JAR_ICARUSLoad(bytes.data(), (int)bytes.size(), nullptr, 0, qfalse));
		CHECK(save() == bytes);
		now += 299;
		gTaskManagers[3]->Update();
		CHECK(!iICARUS->CheckSignal("looped") && draws == 1 + i);
		now += 2;
		gTaskManagers[3]->Update();
	}
	CHECK(draws == 2 && iICARUS->CheckSignal("looped") && !JAR_ICARUSActive());
	finish();
	CHECK(!allocated);
}

// Gate the script at its first command. This exercises every normalized
// command kind without treating a fake VM as proof of gameplay behavior.
static void commands(interface_export_t &ie) {
	static IBI nested;
	nested.op(ID_SIGNAL, 1); nested.text("nested");
	ie.I_LoadFile = [](const char *name, void **out) {
		CHECK(!strcmp(name, "nested"));
		*out = nested.data.data();
		return (int)nested.data.size();
	};
	start(&ie);
	JARScriptArchive::attach(1);
	JARScriptArchive::attach(2);
	ICARUS_EntList["PARTNER"] = 2;
	IBI b;
	b.op(ID_WAIT, 1); b.number(5000);
	b.op(ID_DECLARE, 2); b.number(TK_STRING); b.text("var");
	b.op(ID_SET, 4); b.text("var"); b.number(ID_GET, ID_GET); b.number(TK_STRING); b.text("SET_PARM1");
	b.op(ID_FREE, 1); b.text("var");
	b.op(ID_IF, 3); b.number(1); b.number(0, TK_EQUALS); b.number(1);
	b.op(ID_PRINT, 1); b.text("branch");
	b.op(ID_BLOCK_END, 0);
	b.op(ID_ELSE, 0);
	b.op(ID_USE, 1); b.text("target");
	b.op(ID_BLOCK_END, 0);
	b.op(ID_RUN, 1); b.text("nested");
	b.op(ID_SOUND, 2); b.text("CHAN_VOICE", TK_IDENTIFIER); b.text("line");
	b.op(ID_PLAY, 2); b.text("PLAY_ROFF"); b.text("path");
	b.op(ID_CAMERA, 5); b.number(TYPE_MOVE); b.number(ID_TAG, ID_TAG); b.text("shot"); b.number(TYPE_ORIGIN); b.number(0);
	b.op(ID_LOOP, 1); b.number(3);
	b.op(ID_MOVE, 5); b.number(TK_VECTOR, TK_VECTOR); b.number(0); b.number(1); b.number(2); b.number(100);
	b.op(ID_ROTATE, 4); b.number(ID_TAG, ID_TAG); b.text("turn"); b.number(TYPE_ANGLES); b.number(200);
	b.op(ID_BLOCK_END, 0);
	b.op(ID_TASK, 1); b.text("task");
	b.op(ID_SIGNAL, 1); b.text("complete");
	b.op(ID_BLOCK_END, 0);
	b.op(ID_DO, 1); b.text("task");
	b.op(ID_WAITSIGNAL, 1); b.text("complete");
	b.op(ID_AFFECT, 2); b.text("PARTNER"); b.number(TYPE_INSERT);
	b.op(ID_KILL, 1); b.text("target");
	b.op(ID_REMOVE, 1); b.text("target");
	b.op(ID_BLOCK_END, 0);
	b.op(ID_FLUSH, 0);
	b.run(1);
	gTaskManagers[1]->Update();
	auto bytes = save();
	const int n = (int)bytes.size();
	JARScriptArchive ck;
	CHECK(ck.read(bytes.data(), n, nullptr, 0));
	std::set<int> kinds;
	for (const auto &owner : ck.owners) {
		for (const auto &seq : owner.sequences)
			for (const auto &block : seq.commands)
				kinds.insert(block.op);
		for (const auto &task : owner.tasks)
			kinds.insert(task.block.op);
	}
	CHECK(kinds.size() == 22);
	CHECK(JAR_ICARUSLoad(bytes.data(), n, nullptr, 0, qfalse));
	CHECK(save() == bytes);
	auto bad = bytes;
	// Valid framing with an impossible declared variable count.
	const size_t countPos = JAR_CHECKPOINT_HEADER + 4 + strlen(mapName) + 8;
	JAR_CKPut32(bad.data() + countPos, 0x7fffffff);
	JAR_CKPut32(bad.data() + 12, JAR_CKChecksum(bad.data() + JAR_CHECKPOINT_HEADER, n - JAR_CHECKPOINT_HEADER));
	CHECK(!JAR_ICARUSLoad(bad.data(), n, nullptr, 0, qfalse));
	CHECK(save() == bytes);
	finish();
	CHECK(!allocated);
}

int main() {
	interface_export_t ie{};
	ie.I_GetTime = []() { return now + jarScriptTimeOffset; };
	ie.I_GetTimeScale = []() { return 1u; };
	ie.I_DPrintf = Q3_DebugPrint;
	ie.I_CenterPrint = Com_OPrintf;
	start(&ie);
	CHECK(!JAR_ICARUSActive());
	JARScriptArchive::attach(1);

	IBI ibi;
	ibi.op(ID_WAIT, 1);
	ibi.number(1000);
	ibi.op(ID_SIGNAL, 1);
	ibi.text("success");
	ibi.run(1);
	gTaskManagers[1]->Update();
	CHECK(JAR_ICARUSActive());
	now += 300;
	const int n = JAR_ICARUSSave(nullptr, 0);
	CHECK(n > 16);
	std::vector<unsigned char> bytes(n);
	CHECK(JAR_ICARUSSave(bytes.data(), n) == n);
	int map[] = {0, 5};
	now += 8000;
	CHECK(JAR_ICARUSLoad(bytes.data(), n, map, 2, qfalse));
	now += 600;
	gTaskManagers[5]->Update();
	CHECK(!iICARUS->CheckSignal("success"));
	now += 101;
	gTaskManagers[5]->Update();
	CHECK(iICARUS->CheckSignal("success"));
	CHECK(!JAR_ICARUSActive());
	finish();
	CHECK(!allocated);
	groupAndSignals(ie);
	retainedTasks(ie);
	commands(ie);
	return 0;
}
