// SPDX-License-Identifier: GPL-2.0-only
#include "../../codemp/game/jar_campaign_progression.h"
#include "test_support.h"

#include <map>
#include <tuple>

namespace {
using State = jarCampaignProgress_t;
struct Before {
    bool operator()(const State &a, const State &b) const {
        return std::tie(a.completed, a.current, a.tier, a.side, a.ending, a.selecting) <
               std::tie(b.completed, b.current, b.tier, b.side, b.ending, b.selecting);
    }
};

bool Same(const State &a, const State &b) {
    return !Before()(a,b) && !Before()(b,a);
}

struct Paths {
    uint64_t endings[2][4] = {}; // Light/dark, 31..34 completed BSPs.
    void Add(const Paths &other) {
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 4; ++j) endings[i][j] += other.endings[i][j];
    }
};

std::map<State, Paths, Before> reachable;
uint64_t visited = 0;
unsigned stories = 0;

// Check transitions against the expected route independently of the manifest.
int Next(int from) {
    switch (from) {
        case JAR_CP_YAVIN1: return JAR_CP_YAVIN1B;
        case JAR_CP_YAVIN1B: return JAR_CP_ACADEMY1;
        case JAR_CP_ACADEMY1: return JAR_CP_YAVIN2;
        case JAR_CP_ACADEMY2: return JAR_CP_HOTH2;
        case JAR_CP_HOTH2: return JAR_CP_HOTH3;
        case JAR_CP_HOTH3: return JAR_CP_ACADEMY3;
        case JAR_CP_ACADEMY4: return JAR_CP_VJUN1;
        case JAR_CP_VJUN1: return JAR_CP_VJUN2;
        case JAR_CP_VJUN2: return JAR_CP_VJUN3;
        case JAR_CP_VJUN3: return JAR_CP_ACADEMY5;
        case JAR_CP_ACADEMY6: return JAR_CP_TASPIR1;
        case JAR_CP_TASPIR1: return JAR_CP_TASPIR2;
        case JAR_CP_TASPIR2: return JAR_CP_KOR1;
        case JAR_CP_KOR1: return JAR_CP_KOR2;
        default: return JAR_CP_INVALID;
    }
}

Paths Walk(const State &p) {
    auto cached = reachable.find(p);
    if (cached != reachable.end()) return cached->second;
    CHECK(JAR_CP_Validate(&p));
    const int from = p.current;
    visited |= JAR_CP_Bit(from);
    const auto *m = JAR_CP_Map(from);
    CHECK(m && m->next == Next(from));
    const int count = JAR_CP_Count(&p);
    const int story = JAR_CP_StoryIndex(&p);
    CHECK(story >= 0 && story <= 18);
    if (story) {
        const std::string key = "TIER" + std::to_string(p.tier) + "_" + std::to_string(story);
        CHECK(key == JAR_CP_StoryKey(&p));
        stories |= 1u << (story-1);
    }
    State q = p;
    CHECK(!JAR_CP_Exit(&q, from, "kor2;quit"));
    CHECK(!JAR_CP_Exit(&q, (from+1) % JAR_CP_COUNT, m->exitTarget));
    CHECK(!JAR_CP_Exit(&q, from, nullptr));
    CHECK(!JAR_CP_Choose(&q, -1));
    CHECK(!JAR_CP_Choose(&q, JAR_CP_COUNT));
    CHECK(!JAR_CP_SetSide(&q, 0));
    CHECK(!JAR_CP_SetSide(&q, -1));
    CHECK(!JAR_CP_Objective(&q, from, "SET_OBJECTIVE_FAILED", "OTHER"));
    CHECK(!JAR_CP_Objective(&q, from, "SET_OBJECTIVE_HIDE", "LIGHTSIDE_OBJ"));
    CHECK(!JAR_CP_Objective(&q, JAR_CP_KOR1, "SET_OBJECTIVE_FAILED", "LIGHTSIDE_OBJ"));
    if (from != JAR_CP_TASPIR2 || p.side) {
        CHECK(!JAR_CP_SetSide(&q, JAR_CP_LIGHT));
        CHECK(!JAR_CP_SetSide(&q, JAR_CP_DARK));
    }
    CHECK(Same(q,p));

    Paths paths;
    if (p.ending) {
        CHECK(from == JAR_CP_KOR2 && p.side == p.ending && !p.selecting);
        CHECK(count >= 31 && count <= 34);
        CHECK(!JAR_CP_Exit(&q, from, m->exitTarget) && Same(q,p));
        ++paths.endings[p.side-1][count-31];
    } else if (p.selecting) {
        CHECK(JAR_CP_Done(&p, from) && !p.side);
        CHECK(!JAR_CP_Exit(&q, from, m->exitTarget) && Same(q,p));
        const int jobsDone = JAR_CP_TierCount(&p, p.tier);
        int choices = 0;
        for (int id = 0; id < JAR_CP_COUNT; ++id) {
            const bool allowed = JAR_CP_Available(&p,id) != 0;
            q = p;
            CHECK(allowed == (JAR_CP_Choose(&q,id) != 0));
            if (!allowed) {
                CHECK(Same(q,p));
                continue;
            }
            CHECK(id != JAR_CP_T1_INTER && !JAR_CP_Done(&p,id));
            if (id == JAR_CP_Academy(p.tier)) CHECK(jobsDone >= 4 && !q.tier);
            else CHECK(q.tier == p.tier && (JAR_CP_Map(id)->flags & JAR_CP_FORCE_POINT));
            CHECK(q.current == id && !q.selecting && JAR_CP_Count(&q) == count);
            CHECK(!JAR_CP_Choose(&q,id));
            CHECK(!JAR_CP_Exit(&q, from, m->exitTarget));
            paths.Add(Walk(q));
            ++choices;
        }
        CHECK(choices == 5 - jobsDone + (jobsDone >= 4 ? 1 : 0));
        CHECK((jobsDone >= 4) == (JAR_CP_Available(&p,JAR_CP_Academy(p.tier)) != 0));
    } else if (from == JAR_CP_TASPIR2 && !p.side) {
        CHECK(!JAR_CP_Exit(&q, from, m->exitTarget) && Same(q,p));
        for (int side = JAR_CP_LIGHT; side <= JAR_CP_DARK; ++side) {
            q = p;
            const char *key = side == JAR_CP_LIGHT ? "SET_OBJECTIVE_SUCCEEDED_NO_UPDATE" : "SET_OBJECTIVE_FAILED";
            CHECK(JAR_CP_Objective(&q, from, key, "LIGHTSIDE_OBJ"));
            CHECK(q.side == side && !JAR_CP_SetSide(&q, 3-side));
            CHECK(!JAR_CP_Objective(&q, from, key, "LIGHTSIDE_OBJ"));
            CHECK(q.current == from && !JAR_CP_Done(&q, from));
            paths.Add(Walk(q));
        }
    } else {
        CHECK(!JAR_CP_Done(&p, from));
        CHECK(JAR_CP_Exit(&q, from, m->exitTarget));
        CHECK(JAR_CP_Done(&q, from) && JAR_CP_Count(&q) == count+1);
        CHECK(q.side == p.side);
        State duplicate = q;
        CHECK(!JAR_CP_Exit(&duplicate, from, m->exitTarget) && Same(duplicate,q));
        if (Next(from) != JAR_CP_INVALID) CHECK(q.current == Next(from) && !q.selecting);
        else if (from == JAR_CP_KOR2) CHECK(q.ending == p.side && q.ending);
        else if (p.tier == 1 && from != JAR_CP_T1_INTER && JAR_CP_TierCount(&q,1) == 2)
            CHECK(q.current == JAR_CP_T1_INTER && !q.selecting && JAR_CP_StoryIndex(&q) == 3);
        else CHECK(q.current == from && q.selecting);
        if (from == JAR_CP_T1_INTER) CHECK(JAR_CP_StoryIndex(&q) == 0 && JAR_CP_TierCount(&q,1) == 2);
        paths.Add(Walk(q));
    }
    reachable.emplace(p, paths);
    return paths;
}

// Validate every reachable state and every single-field variation against
// membership in the independently traversed graph, including truncated saves.
void Mutation(const State &q) {
    const bool valid = reachable.find(q) != reachable.end();
    CHECK(valid == (JAR_CP_Validate(&q) != 0));
    if (!valid) {
        State mutableState = q;
        CHECK(!JAR_CP_Complete(&mutableState));
        CHECK(!JAR_CP_Choose(&mutableState, JAR_CP_T1_SURPRISE));
        CHECK(!JAR_CP_SetSide(&mutableState, JAR_CP_LIGHT));
        CHECK(Same(q,mutableState));
    }
}

void Exercise() {
    static_assert(JAR_CP_COUNT == 34, "The campaign audit currently covers 34 maps");
    CHECK(!JAR_CP_Map(-1) && !JAR_CP_Map(JAR_CP_COUNT));
    CHECK(JAR_CP_MapId(nullptr) == -1 && JAR_CP_MapId("") == -1);
    CHECK(JAR_CP_MapId("yAvIn1B") == JAR_CP_YAVIN1B);
    CHECK(JAR_CP_MapId("maps/yavin1.bsp") == -1 && JAR_CP_MapId("yavin1;quit") == -1);
    CHECK(JAR_CP_TierMap(0,0) == -1 && JAR_CP_TierMap(4,1) == -1);
    CHECK(JAR_CP_TierMap(2,-1) == -1 && JAR_CP_TierMap(1,5) == -1);
    CHECK(JAR_CP_Academy(0) == -1 && JAR_CP_Academy(4) == -1);
    CHECK(!JAR_CP_Validate(nullptr) && !JAR_CP_New(nullptr));
    CHECK(!JAR_CP_Complete(nullptr) && !JAR_CP_Choose(nullptr,0));
    CHECK(!JAR_CP_Bit(-1) && !JAR_CP_Bit(64));
    for (int i = 0; i < JAR_CP_COUNT; ++i) {
        CHECK(JAR_CP_MapId(JAR_CP_MapName(i)) == i);
        CHECK(*JAR_CP_Title(i));
    }
    State initial = {};
    CHECK(!JAR_CP_Validate(&initial));
    CHECK(JAR_CP_New(&initial) && initial.current == JAR_CP_YAVIN1);
    auto paths = Walk(initial);
    CHECK(visited == (uint64_t(1)<<34)-1 && stories == (1u<<18)-1);
    uint64_t total = 0;
    for (int side = 0; side < 2; ++side) {
        for (int j = 0; j < 4; ++j) {
            // Each tier has 5P4 = 5! = 120 routes whether early or full.
            CHECK(paths.endings[side][j] == 120u * 120u * 120u * (j==1 || j==2 ? 3u : 1u));
            total += paths.endings[side][j];
        }
    }
    CHECK(total == 27648000);
    for (const auto &entry : reachable) {
        const State &p = entry.first;
        for (int i = 0; i < 64; ++i) {
            State q = p;
            q.completed ^= uint64_t(1) << i;
            Mutation(q);
        }
        for (int i = -1; i <= JAR_CP_COUNT; ++i) {
            State q = p;
            q.current = i;
            Mutation(q);
        }
        for (int i = -1; i <= 4; ++i) {
            State q = p;
            q.tier = i; Mutation(q);
            q = p; q.side = i; Mutation(q);
            q = p; q.selecting = i; Mutation(q);
            q = p; q.ending = i; Mutation(q);
        }
    }
    std::printf("34 maps, 18 story beats, %zu distinct states, %llu paths across both endings\n",
                reachable.size(), static_cast<unsigned long long>(total));
}

void Manifest() {
    for (int i = 0; i < JAR_CP_COUNT; ++i) {
        const auto *m = JAR_CP_Map(i);
        std::printf("%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\n",
            i, m->name, m->exitTarget, m->levelshot, m->titleKey, m->planetKey, m->planetShader,
            m->briefingKey, m->victoryKey, m->acceptKey, m->acceptVoice, m->victoryVoice, m->next,
            m->tier, m->flags, m->markerX, m->markerY, m->markerSize);
    }
    for (int tier = 1; tier <= 3; ++tier) {
        std::printf("tier\t%d",tier);
        for (int j = 0; j < 5; ++j) std::printf("\t%s",JAR_CP_MapName(JAR_CP_TierMap(tier,j)));
        std::printf("\t%s\n",JAR_CP_MapName(JAR_CP_Academy(tier)));
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && !std::strcmp(argv[1],"--manifest")) { Manifest(); return 0; }
    return RunTests("campaign progression and save reachability", Exercise);
}
