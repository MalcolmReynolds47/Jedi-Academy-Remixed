// Multiplayer campaign ICARUS checkpoints. Included by GameInterface.cpp.
// The MP legacy serializers for tasks, sequences and variables are disabled.
// This codec preserves the live graph by integer IDs, validates all records
// before replacing anything, and keeps it independent of DLL addresses.
#include "icarus/Q3_Registers.h"
#include "qcommon/jar_checkpoint_stream.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

extern int numVariables;

struct JARScriptArchive {
	// Both controller objects must keep their queue and sequence ownership.
	// Move them together, leaving the departing slot its replacement's idle
	// pair so the normal cleanup path remains valid.
	static void handoff(int from, int to) {
		if (from < 0 || from >= MAX_CLIENTS || to < 0 || to >= MAX_CLIENTS || from == to)
			return;
		std::swap(gSequencers[from], gSequencers[to]);
		std::swap(gTaskManagers[from], gTaskManagers[to]);
		for (int slot : {from, to}) {
			if (gSequencers[slot]) gSequencers[slot]->m_ownerID = slot;
			if (gTaskManagers[slot]) gTaskManagers[slot]->m_ownerID = slot;
		}
		sharedEntity_t *a = SV_GentityNum(from);
		sharedEntity_t *b = SV_GentityNum(to);
		std::swap(a->taskID, b->taskID);
		std::swap(a->parms, b->parms);
	}

	static constexpr uint32_t magic = 0x5343494a; // JICS
	static constexpr uint32_t version = 1;
	static constexpr int maxBlocks = 262144;
	static constexpr int maxSequences = 65536;

	struct Member {
		int type, size;
		const unsigned char *bytes;
	};
	struct Command {
		int op, flags;
		std::vector<Member> members;
		CBlock *build() const {
			CBlock *block = new CBlock;
			block->Create(op);
			block->SetFlags((unsigned char)flags);
			for (const Member &field : members) {
				CBlockMember *m = new CBlockMember;
				m->SetID(field.type);
				m->SetData(const_cast<unsigned char *>(field.bytes), field.size);
				block->AddMember(m);
			}
			return block;
		}
	};
	struct Sequence {
		int id, parent, back, flags, iterations;
		std::vector<int> children;
		std::vector<Command> commands;
	};
	struct Task {
		int id;
		unsigned int stamp;
		Command block;
	};
	struct Group {
		int id, parent, sequence;
		std::string name;
		std::map<int, bool> callbacks;
	};
	struct Owner {
		int slot, guid, curSequence, curGroup, managerGroup;
		int taskIDs[NUM_TIDS];
		bool frozen;
		std::vector<Group> groups;
		std::vector<Sequence> sequences;
		std::vector<Task> tasks;
	};

	jarCheckpointStream_t stream{};
	int guid = 0, blocks = 0;
	unsigned int scriptTime = 0;
	std::set<int> sequenceIDs;
	std::vector<Owner> owners;
	entlist_t aliases;
	ICARUS_Instance::signal_m signals;
	varFloat_m varsFloat;
	varString_m varsString, varsVector;

	static bool active(const CSequencer *s, const sharedEntity_t *ent) {
		if (s->m_taskManager->m_resident || !s->m_taskManager->m_tasks.empty())
			return true;
		for (int id : ent->taskID)
			if (id >= 0)
				return true;
		return false;
	}

	static bool ready() {
		if (!iICARUS || !Cvar_VariableIntegerValue("jar_campaign"))
			return false;
		for (CSequencer *s : iICARUS->m_sequencers) {
			if (!s || !s->m_taskManager || s->m_taskManager->m_resident ||
				s->m_ownerID < 0 || s->m_ownerID >= ENTITYNUM_WORLD ||
				gSequencers[s->m_ownerID] != s || gTaskManagers[s->m_ownerID] != s->m_taskManager)
				return false; // never serialize the interpreter's C++ call stack
		}
		return true;
	}

	void put(int v) { JAR_CKPut(&stream, v); }
	void text(const std::string &s) { JAR_CKPutString(&stream, s.c_str(), 2048); }
	void count(size_t n) {
		if (n > maxBlocks)
			stream.ok = 0;
		else
			put((int)n);
	}

	void writeBlock(CBlock *block) {
		if (!block || ++blocks > maxBlocks) {
			stream.ok = 0;
			return;
		}
		put(block->GetBlockID());
		put(block->GetFlags());
		put(block->GetNumMembers());
		for (int i = 0; i < block->GetNumMembers(); ++i) {
			CBlockMember *member = block->GetMember(i);
			put(member->GetID());
			put(member->GetSize());
			JAR_CKWrite(&stream, member->GetData(), member->GetSize());
		}
	}

	void writeOwner(CSequencer *s) {
		sharedEntity_t *ent = SV_GentityNum(s->m_ownerID);
		CTaskManager *tm = s->m_taskManager;
		std::map<CSequence *, int> seqIDs;
		std::map<CTaskGroup *, int> groupIDs;
		std::map<CTaskGroup *, std::string> names;
		for (CSequence *seq : s->m_sequences)
			seqIDs.emplace(seq, seq->GetID());
		for (CTaskGroup *g : tm->m_taskGroups)
			groupIDs.emplace(g, g->GetGUID());
		for (const auto &entry : tm->m_taskGroupNameMap)
			names[entry.second] = entry.first;
		auto ref = [this](const auto &known, auto *object) {
			if (!object)
				return -1;
			auto found = known.find(object);
			if (found == known.end()) {
				stream.ok = 0;
				return -1;
			}
			return found->second;
		};

		put(s->m_ownerID);
		put(tm->m_GUID);
		put(ref(seqIDs, s->m_curSequence));
		put(ref(groupIDs, s->m_curGroup));
		put(ref(groupIDs, tm->m_curGroup));
		put((ent->r.svFlags & SVF_ICARUS_FREEZE) != 0);
		for (int id : ent->taskID)
			put(id);

		count(tm->m_taskGroups.size());
		for (CTaskGroup *g : tm->m_taskGroups) {
			auto link = s->m_taskSequences.find(g);
			put(g->GetGUID());
			put(ref(groupIDs, g->GetParent()));
			put(link != s->m_taskSequences.end() ? ref(seqIDs, link->second) : -1);
			text(names[g]);
			count(g->m_completedTasks.size());
			for (const auto &cb : g->m_completedTasks) {
				put(cb.first);
				put(cb.second);
			}
		}

		count(s->m_sequences.size());
		for (CSequence *seq : s->m_sequences) {
			put(seq->GetID());
			put(ref(seqIDs, seq->m_parent));
			put(ref(seqIDs, seq->m_return));
			put(seq->m_flags);
			put(seq->m_iterations);
			count(seq->m_children.size());
			for (CSequence *child : seq->m_children)
				put(ref(seqIDs, child));
			count(seq->m_commands.size());
			for (CBlock *block : seq->m_commands)
				writeBlock(block);
		}

		count(tm->m_tasks.size());
		for (CTask *task : tm->m_tasks) {
			put(task->GetGUID());
			put((int)task->GetTimeStamp());
			writeBlock(task->GetBlock());
		}
	}

	int save(void *out, int capacity) {
		if (!ready())
			return 0;
		JAR_CKBegin(&stream, out, capacity);
		text(Cvar_VariableString("mapname"));
		put((int)iICARUS->GetInterface()->I_GetTime());
		put(iICARUS->m_GUID);
		count(varFloats.size());
		for (const auto &p : varFloats) {
			int bits;
			memcpy(&bits, &p.second, sizeof(bits));
			text(p.first);
			put(bits);
		}
		for (const varString_m *table : { &varStrings, &varVectors }) {
			count(table->size());
			for (const auto &p : *table) {
				text(p.first);
				text(p.second);
			}
		}
		count(iICARUS->m_signals.size());
		for (const auto &p : iICARUS->m_signals)
			text(p.first);
		count(ICARUS_EntList.size());
		for (const auto &p : ICARUS_EntList) {
			text(p.first);
			put(p.second);
		}
		count(iICARUS->m_sequencers.size());
		for (CSequencer *s : iICARUS->m_sequencers)
			writeOwner(s);
		return JAR_CKFinish(&stream, magic, version);
	}

	int get() { return JAR_CKGet(&stream); }
	int readCount(int limit = maxBlocks) { return JAR_CKCount(&stream, limit); }
	std::string readString() {
		char buffer[2048];
		return JAR_CKGetString(&stream, buffer, sizeof(buffer)) ? std::string(buffer) : std::string();
	}

	bool readBlock(Command &b) {
		if (++blocks > maxBlocks)
			return false;
		b.op = get();
		b.flags = readCount(BF_ELSE);
		int fields = readCount(128), minimum;
		switch (b.op) {
		case ID_BLOCK_END: case ID_FLUSH: minimum = 0; break;
		case ID_MOVE: case ID_ROTATE: minimum = 2; break;
		case ID_AFFECT: minimum = 3; break;
		case ID_IF: minimum = 4; break;
		case ID_SOUND: case ID_PLAY: case ID_DECLARE: case ID_SET:
		case ID_LOOP: case ID_RUN: minimum = 2; break;
		case ID_WAIT: case ID_PRINT: case ID_USE: case ID_KILL: case ID_REMOVE:
		case ID_CAMERA: case ID_DO: case ID_FREE: case ID_SIGNAL: case ID_WAITSIGNAL:
			minimum = 1; break;
		default: return false;
		}
		if (!stream.ok || fields < minimum)
			return false;
		for (int i = 0; i < fields; ++i) {
			Member m;
			m.type = get();
			m.size = readCount(2048);
			m.bytes = JAR_CKRead(&stream, m.size);
			if (!m.bytes || !m.size)
				return false;
			switch (m.type) {
			case TK_STRING: case TK_IDENTIFIER: case TK_CHAR:
				if (m.bytes[m.size-1] != 0 || memchr(m.bytes, 0, m.size-1))
					return false;
				break;
			case TK_VECTOR: case TK_VECTOR_START:
				// The IBI vector marker is one float followed by three
				// separate members. Never reinterpret it as a vec3_t.
				if (m.size != 4 && m.size != 12)
					return false;
				break;
			case TK_INT: case TK_FLOAT: case ID_TAG: case ID_GET: case ID_RANDOM:
			case TK_EQUALS: case TK_GREATER_THAN: case TK_LESS_THAN: case TK_NOT:
				if (m.size != 4)
					return false;
				break;
			default: return false;
			}
			b.members.push_back(m);
		}
		return true;
	}

	// No task manager walks parent or return links during load. Check
	// them here so malformed links cannot create circular runtime walks.
	static bool acyclic(const std::map<int, int> &links) {
		std::set<int> done;
		for (const auto &entry : links) {
			int id = entry.first;
			std::set<int> path;
			while (id != -1 && !done.count(id)) {
				auto found = links.find(id);
				if (found == links.end() || !path.insert(id).second)
					return false;
				id = found->second;
			}
			done.insert(path.begin(), path.end());
		}
		return true;
	}

	bool readOwner(Owner &o, const int *map, int slots, std::set<int> &oldIDs, bool live) {
		int old = get();
		if (old < 0 || old >= ENTITYNUM_WORLD || !oldIDs.insert(old).second)
			return false;
		o.slot = JAR_CKMapSlot(old, map, slots);
		o.guid = get();
		o.curSequence = get();
		o.curGroup = get();
		o.managerGroup = get();
		o.frozen = readCount(1) != 0;
		if (o.guid < 0)
			return false;
		bool required = o.frozen;
		for (int &id : o.taskIDs) {
			id = get();
			if (id < -1 || id >= o.guid)
				return false;
			required = required || id >= 0;
		}

		std::map<int, int> groups, parents, returns, children;
		std::set<std::string> names;
		std::set<int> tasks;
		int ng = readCount(maxSequences);
		for (int i = 0; i < ng; ++i) {
			Group g;
			g.id = get();
			g.parent = get();
			g.sequence = get();
			g.name = readString();
			if (!stream.ok || g.id < 0 || g.id >= o.guid || !groups.emplace(g.id, g.parent).second ||
				g.name.empty() || !names.insert(g.name).second)
				return false;
			int n = readCount();
			for (int j = 0; j < n; ++j) {
				int id = get();
				bool complete = readCount(1) != 0;
				if (!stream.ok || id < 0 || id >= o.guid || !g.callbacks.emplace(id, complete).second)
					return false;
				required = required || !complete;
			}
			o.groups.push_back(std::move(g));
		}
		if (!acyclic(groups) || (o.curGroup != -1 && !groups.count(o.curGroup)) ||
			(o.managerGroup != -1 && !groups.count(o.managerGroup)))
			return false;

		int ns = readCount(maxSequences);
		for (int i = 0; i < ns; ++i) {
			Sequence seq;
			seq.id = get();
			seq.parent = get();
			seq.back = get();
			seq.flags = readCount(127);
			seq.iterations = get();
			if (!stream.ok || seq.id < 0 || seq.id >= guid ||
				sequenceIDs.size() >= maxSequences || !sequenceIDs.insert(seq.id).second)
				return false;
			parents.emplace(seq.id, seq.parent);
			returns.emplace(seq.id, seq.back);
			int nc = readCount(ns);
			for (int k = 0; k < nc; ++k) {
				int child = get();
				if (child < 0 || child >= guid || !children.emplace(child, seq.id).second)
					return false;
				seq.children.push_back(child);
			}
			int nb = readCount();
			required = required || nb != 0;
			for (int k = 0; k < nb; ++k) {
				Command b;
				if (!readBlock(b))
					return false;
				seq.commands.push_back(std::move(b));
			}
			o.sequences.push_back(std::move(seq));
		}
		if (!acyclic(parents) || !acyclic(returns))
			return false;
		for (const auto &p : children) {
			auto found = parents.find(p.first);
			if (found == parents.end() || found->second != p.second)
				return false;
		}
		for (const Group &g : o.groups)
			if (g.sequence != -1 && !parents.count(g.sequence))
				return false;
		if (o.curSequence != -1 && !parents.count(o.curSequence))
			return false;

		int nt = readCount();
		if (nt > 1 && o.curSequence < 0)
			return false;
		required = required || nt != 0;
		for (int i = 0; i < nt; ++i) {
			Task t;
			t.id = get();
			t.stamp = (unsigned int)get();
			if (t.id < 0 || t.id >= o.guid || groups.count(t.id) ||
				!tasks.insert(t.id).second || !readBlock(t.block))
				return false;
			// A cinematic skip can leave its last timed WAIT in the manager
			// after the sequence ends (Vjun's boss intro). Callback consumes
			// it without fetching another command. Keep other queues invalid.
			if (o.curSequence < 0) {
				if (t.block.op != ID_WAIT || t.block.members.size() != 1 ||
					t.block.members.front().type != TK_FLOAT)
					return false;
				float duration;
				memcpy(&duration, t.block.members.front().bytes, sizeof(duration));
				if (!std::isfinite(duration) || duration < 0.0f || duration >= 2147483648.0f)
					return false;
			}
			o.tasks.push_back(std::move(t));
		}
		if (o.slot < 0)
			return !required;
		if (!live)
			return stream.ok;
		sharedEntity_t *ent = SV_GentityNum(o.slot);
		return stream.ok && ent && ent->s.number == o.slot;
	}

	bool read(const void *src, int bytes, const int *map, int slots, bool live = true) {
		if (!ready() || slots < 0 || slots > MAX_GENTITIES ||
			!JAR_CKOpen(&stream, src, bytes, magic, version))
			return false;
		if (readString() != Cvar_VariableString("mapname"))
			return false;
		scriptTime = (unsigned int)get();
		guid = get();
		if (guid < 0)
			return false;
		std::set<std::string> variableNames;
		for (int type = 0; type < 3; ++type) {
			int n = readCount(MAX_VARIABLES + 1);
			for (int i = 0; i < n; ++i) {
				std::string name = readString();
				if (!stream.ok || name.empty() || !variableNames.insert(name).second ||
					variableNames.size() > MAX_VARIABLES + 1)
					return false;
				if (!type) {
					int raw = get();
					float value;
					memcpy(&value, &raw, sizeof(value));
					if (!std::isfinite(value))
						return false;
					varsFloat.emplace(name, value);
				} else {
					(type == 1 ? varsString : varsVector).emplace(name, readString());
				}
			}
		}
		int events = readCount();
		for (int i = 0; i < events; ++i) {
			std::string name = readString();
			if (!stream.ok || name.empty() || !signals.emplace(name, 1).second)
				return false;
		}
		int na = readCount(maxSequences);
		for (int i = 0; i < na; ++i) {
			std::string name = readString();
			int old = get(), slot = JAR_CKMapSlot(old, map, slots);
			if (!stream.ok || name.empty() || old < 0 || old >= ENTITYNUM_WORLD)
				return false;
			if (slot >= 0 && !aliases.emplace(name, slot).second)
				return false;
		}
		std::set<int> oldIDs, mapped;
		int count = readCount(ENTITYNUM_WORLD);
		for (int i = 0; i < count; ++i) {
			Owner owner;
			if (!readOwner(owner, map, slots, oldIDs, live))
				return false;
			if (owner.slot >= 0) {
				if (!mapped.insert(owner.slot).second)
					return false;
				owners.push_back(std::move(owner));
			}
		}
		return stream.ok && stream.pos == stream.size;
	}

	static bool hasTasks() {
		if (!iICARUS || !Cvar_VariableIntegerValue("jar_campaign"))
			return false;
		for (CSequencer *s : iICARUS->m_sequencers)
			if (active(s, SV_GentityNum(s->m_ownerID)))
				return true;
		return false;
	}

	static CSequencer *attach(int slot) {
		CSequencer *s = iICARUS->GetSequencer(slot);
		ICARUS_LinkEntity(slot, s, s->m_taskManager);
		sharedEntity_t *ent = SV_GentityNum(slot);
		for (int &id : ent->taskID)
			id = -1;
		ent->r.svFlags &= ~SVF_ICARUS_FREEZE;
		return s;
	}

	void restoreOwner(const Owner &o) const {
		CSequencer *s = attach(o.slot);
		CTaskManager *tm = s->m_taskManager;
		sharedEntity_t *ent = SV_GentityNum(o.slot);
		memcpy(ent->taskID, o.taskIDs, sizeof(o.taskIDs));
		if (o.frozen)
			ent->r.svFlags |= SVF_ICARUS_FREEZE;
		tm->m_GUID = o.guid;

		std::map<int, CSequence *> seqs;
		seqs[-1] = nullptr;
		for (const Sequence &q : o.sequences) {
			CSequence *seq = iICARUS->GetSequence();
			seq->SetID(q.id);
			seq->m_flags = q.flags;
			seq->m_iterations = q.iterations;
			seqs.emplace(q.id, seq);
			s->m_sequences.push_back(seq);
			for (const Command &cmd : q.commands)
				seq->PushCommand(cmd.build(), PUSH_BACK);
			s->m_numCommands += (int)q.commands.size();
		}
		for (const Sequence &q : o.sequences) {
			CSequence *seq = seqs.at(q.id);
			seq->m_parent = seqs.at(q.parent);
			seq->m_return = seqs.at(q.back);
			for (int child : q.children)
				seq->m_children.push_back(seqs.at(child));
		}

		std::map<int, CTaskGroup *> groups;
		groups[-1] = nullptr;
		for (const Group &record : o.groups) {
			CTaskGroup *g = new CTaskGroup;
			g->SetGUID(record.id);
			g->m_completedTasks = record.callbacks;
			g->m_numCompleted = 0;
			for (const auto &callback : record.callbacks)
				if (callback.second)
					++g->m_numCompleted;
			tm->m_taskGroups.push_back(g);
			tm->m_taskGroupIDMap[record.id] = g;
			tm->m_taskGroupNameMap[record.name] = g;
			groups.emplace(record.id, g);
			if (record.sequence != -1)
				s->m_taskSequences[g] = seqs.at(record.sequence);
		}
		for (const Group &record : o.groups)
			groups.at(record.id)->SetParent(groups.at(record.parent));
		s->m_curSequence = seqs.at(o.curSequence);
		s->m_curGroup = groups.at(o.curGroup);
		tm->m_curGroup = groups.at(o.managerGroup);
		for (const Task &record : o.tasks) {
			CTask *task = CTask::Create(record.id, record.block.build());
			task->SetTimeStamp(record.stamp);
			tm->m_tasks.push_back(task);
		}
	}

	void apply() {
		// A fresh BSP may register extra entities, including new players.
		// Preserve their bindings, but discard jobs from the restarted map.
		std::set<int> extra;
		while (!iICARUS->m_sequencers.empty()) {
			CSequencer *s = iICARUS->m_sequencers.front();
			int slot = s->m_ownerID;
			if (SV_GentityNum(slot)->s.number == slot)
				extra.insert(slot);
			iICARUS->DeleteSequencer(s);
		}
		iICARUS->Free();
		iICARUS->m_GUID = 0;
		ICARUS_EntList.clear();
		for (const Owner &o : owners) {
			restoreOwner(o);
			extra.erase(o.slot);
		}
		for (int slot : extra)
			attach(slot);
		for (const auto &entry : aliases)
			ICARUS_EntList[entry.first] = entry.second;
		iICARUS->m_GUID = guid;
		iICARUS->m_signals.swap(signals);
		varFloats.swap(varsFloat);
		varStrings.swap(varsString);
		varVectors.swap(varsVector);
		numVariables = (int)(varFloats.size() + varStrings.size() + varVectors.size());

		// The map and movie clocks may differ from the saved session.
		// Resume all WAITs together without altering the server/network clock.
		jarScriptTimeOffset = 0;
		jarScriptTimeOffset = scriptTime - iICARUS->GetInterface()->I_GetTime();
	}
};

void JAR_ICARUSHandoff(int from, int to)
{
	JARScriptArchive::handoff(from, to);
}

qboolean JAR_ICARUSActive(void)
{
	return JARScriptArchive::hasTasks() ? qtrue : qfalse;
}

int JAR_ICARUSSave(void *out, int capacity)
{
	const int n = JARScriptArchive().save(out, capacity);
	// Never commit a save with an unsupported live script record.
	if (n && out && !JARScriptArchive().read(out, n, nullptr, 0))
		return 0;
	return n;
}

qboolean JAR_ICARUSLoad(const void *src, int bytes, const int *slotMap, int numSlots, qboolean validateOnly)
{
	JARScriptArchive checkpoint;
	if (!checkpoint.read(src, bytes, slotMap, numSlots, !validateOnly))
		return qfalse;
	if (!validateOnly)
		checkpoint.apply();
	return qtrue;
}
