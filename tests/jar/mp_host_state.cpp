// SPDX-License-Identifier: GPL-2.0-only
#include "../../codemp/server/jar_host_state.h"
#include "../../codemp/server/jar_campaign_host.h"
#include "test_support.h"
#include "../../codemp/qcommon/jar_sleep_state.h"

using namespace jar::host;

static void CampaignControllerEntry() {
    using Entry = JAR_CampaignEntry;
    int owner = 1;
    Tick deadline = 0;
    // A reused seat cannot inherit control, even while ownership is
    // being verified. Repeated attempts must not extend the timeout.
    CHECK(CampaignEntry(CampaignRole::Unverified,1,owner,100,deadline) == Entry::Retry);
    CHECK(owner == -1 && deadline == 2100);
    CHECK(CampaignEntry(CampaignRole::Unverified,1,owner,2099,deadline) == Entry::Retry);
    CHECK(CampaignEntry(CampaignRole::Unverified,1,owner,2100,deadline) == Entry::Refuse);
    CHECK(owner == -1 && !deadline);

    // A new connection can be verified independently in that seat.
    CHECK(CampaignEntry(CampaignRole::Unverified,1,owner,4500,deadline) == Entry::Retry);
    CHECK(CampaignEntry(CampaignRole::Organizer,1,owner,4550,deadline) == Entry::Admit);
    CHECK(owner == 1 && !deadline);
    CHECK(CampaignEntry(CampaignRole::Unverified,2,owner,4560,deadline) == Entry::Retry);
    CHECK(owner == 1 && deadline == 6560);
    CHECK(CampaignEntry(CampaignRole::Guest,2,owner,4600,deadline) == Entry::Admit);
    CHECK(owner == 1 && !deadline);
    CHECK(CampaignEntry(CampaignRole::Guest,1,owner,4610,deadline) == Entry::Admit);
    CHECK(owner == -1 && !deadline);
}

static void CampaignWorkerSelection() {
    Settings original = {};
    original.campaign = true;
    original.capacity = 4;
    std::memcpy(original.party,"team",5);
    CampaignCheckpoints saved = {};
    CampaignRestore resume = {};
    char map[MapBytes] = "yavin1";
    Settings settings = original;
    CHECK(RestoreCampaign(saved,settings,map,resume) && !settings.load && !*resume.stamp);
    for (const char* bad : {"", "unverified", "other 1 hoth2 0000000000000001:abcdef01 - 0",
             "team 10 hoth2 0000000000000001:abcdef01 - 0", "team 2 mp/ffa3 0000000000000001:abcdef01 - 0",
             "team 3 hoth2 0000000000000000:abcdef01 - 0", "team 3 hoth2 0000000000000001:abcdef01 invalid 0",
             "team 3 hoth2 0000000000000001:abcdef01 - 1x"}) {
        saved.active = StageCheckpoint(saved,bad);
        CHECK(!RestoreCampaign(saved,settings,map,resume));
        CHECK(!settings.load && !std::strcmp(map,"yavin1"));
    }
    saved.active = StageCheckpoint(saved,"team 9 hoth2 ffffffffffffffff:01234567 none 1");
    CHECK(RestoreCampaign(saved,settings,map,resume));
    CHECK(settings.load && settings.slot == 9 && !std::strcmp(map,"hoth2"));
    CHECK(resume.uncertain && !std::strcmp(resume.priorAuto,"none"));
    settings.campaign = false;
    CHECK(!RestoreCampaign(saved,settings,map,resume));
}

int main() {
    return RunTests("independent host lifecycle and endpoint checks", [] {
        CampaignControllerEntry();
        CampaignWorkerSelection();
        CHECK(Number("65535", 65535) == 65535);
        for (const char* bad : {"", "0", "65536", "123x", "-123", " 123", "000001", "1;quit"})
            CHECK(!Number(bad, 65535));
        CHECK(Session("00112233445566778899aabbccddeeff"));
        CHECK(!Session("00112233445566778899aabbccddeefg"));
        CHECK(!Session("00112233445566778899aabbccddeef"));
        CHECK(Same({11, 22}, {11, 22}));
        CHECK(!Same({11, 22}, {11, 23}));
        CHECK(!Same({11, 22}, {10, 22}));
        CHECK(!Same({}, {}));
        Settings rules = {};
        CHECK(CampaignRules(rules));
        CHECK(JAR_CR_Decode("31:2147483647:0",&rules.random));
        CHECK(!CampaignRules(rules));
        rules.campaign = true;
        rules.capacity = 1;
        CHECK(!CampaignRules(rules));
        rules.capacity = 4;
        CHECK(CampaignRules(rules));
        rules.load = true;
        CHECK(!CampaignRules(rules));
        rules.load = false;
        rules.slot = 1;
        CHECK(!CampaignRules(rules));
        rules.slot = 0;
        rules.random.flags = -1;
        CHECK(!CampaignRules(rules));
        for (int capacity = 1; capacity <= 4; ++capacity) {
            Worker party = {};
            party.capacity = capacity;
            CHECK(CampaignAdmission(party) == CampaignSeat::Open);
            party.occupants = party.population = capacity;
            CHECK(CampaignAdmission(party) == CampaignSeat::Full);
            --party.population;
            CHECK(CampaignAdmission(party) == CampaignSeat::Departing);
            --party.occupants;
            CHECK(CampaignAdmission(party) == CampaignSeat::Open);
            ++party.population;
            ++party.occupants;
            CHECK(CampaignAdmission(party) == CampaignSeat::Full);
            Start(party, 123);
            CHECK(CampaignAdmission(party) == CampaignSeat::Open);
        }
        Worker world = {};
        world.port = 29070;
        Start(world, 1000);
        CHECK(world.launch && world.phase == Starting && !world.quit);
        CHECK(Monitor(world, 1000 + BootTimeout));
        CHECK(!Monitor(world, 1001 + BootTimeout));
        CHECK(world.phase == Failed && world.error == TimedOut && world.quit && !world.launch);
        Start(world, 200000);
        CHECK(world.port == 29070 && world.error == None && !world.quit);
        world.phase = Ready;
        world.heartbeat = 210000;
        CHECK(Monitor(world, 205000 + BootTimeout));
        Fail(world, Exited, 340000);
        CHECK(world.phase == Failed && world.error == Exited);

        CHECK(CanTravel(29070, 1, 29070));
        CHECK(CanTravel(29070, Slots, 29070 + Slots - 1));
        CHECK(!CanTravel(29070, 2, 29070));
        CHECK(!CanTravel(29070, 0, 29069));
        CHECK(!CanTravel(29070, Slots + 1, 29070 + Slots));
        CHECK(!CanTravel(65535, 2, 65536));

        Worker entry = {};
        entry.port = 29070;
        entry.phase = Ready;
        entry.population = 2;
        Worker copy = entry;
        copy.port = 29071;
        CHECK(!CanSleep(copy, 1000, 1));
        copy.population = 0;
        CHECK(!CanSleep(copy, 2000, 0));
        copy.inbound = 4000;
        CHECK(!CanSleep(copy, 3000, 1));
        copy.departed[0] = {5000, 1234, 10, 2, 11, 0, false, {}};
        CHECK(Accepted(copy.departed[0], 1234, 10, 2, 11, 4000));
        CHECK(!Accepted(copy.departed[0], 1234, 10, 2, 12, 4000));
        CHECK(!Accepted(copy.departed[0], 7777, 10, 2, 11, 4000));
        CHECK(!Accepted(copy.departed[0], 1234, 10, 2, 11, 5000));
        CHECK(!CanSleep(copy, 4000, 1));
        CHECK(!CanSleep(copy, 5000, 1));
        CHECK(CanSleep(copy, 6000, 1));
        copy.phase = Saving;
        copy.changed = 6000;
        CHECK(!Hibernate(copy, 6100, 0) && copy.phase == Saving);
        CHECK(!Hibernate(copy, 6200, -1) && copy.phase == Ready && !copy.quit);
        copy.phase = Saving;
        CHECK(!Hibernate(copy, 6000 + SaveTimeout, 0) && copy.phase == Ready && !copy.quit);
        copy.phase = Saving;
        CHECK(Hibernate(copy, 30000, 1) && copy.phase == Stopping && copy.quit);
        FinishWorker(copy, 30001, false);
        CHECK(copy.phase == Sleeping && copy.resume);
        Start(copy, 31000);
        CHECK(copy.resume && copy.launch && !copy.quit && copy.port == 29071);
        copy.phase = Ready;
        copy.resume = false;
        FinishWorker(copy, 32000, false);
        CHECK(copy.phase == Failed && !copy.launch);
        CHECK(entry.population == 2 && entry.phase == Ready && entry.port == 29070);
        FinishWorker(entry, 32001, true);
        CHECK(entry.phase == Starting && entry.launch);
        FinishWorker(entry, 32002, true);
        CHECK(entry.phase == Failed && !entry.launch);

        char token[PartyBytes], home[PathBytes];
        CHECK(Party("Test_Party-4", token) && !std::strcmp(token, "test_party-4"));
        CHECK(Party("abcdefghijklmnop", token));
        for (const char* bad : {"", ".", "a/b", "a\\b", "two words", "a;quit", "abcdefghijklmnopq"})
            CHECK(!Party(bad, token));
        CHECK(CampaignHome("profile", "Team_1", home));
        CHECK(!std::strcmp(home, "profile/campaign/party-team_1"));
        CHECK(!CampaignHome("profile", "../default", home));
        CHECK(!Mission("mp/ffa3") && !Mission("gm_construct") && !Mission("yavin1;quit"));
        CHECK(Mission("academy1") && Mission("yavin1") && Mission("yavin1b") && Mission("kor2"));
        Registry busy = {};
        Worker& source = busy.worlds[0];
        Worker& destination = busy.worlds[1];
        source.capacity = destination.capacity = 2;
        source.population = source.occupants = 2;
        source.online[0] = {123, 888, 0};
        source.online[1] = {123, 777, 0};
        destination.occupants = 1;
        CHECK(Reserve(busy, 0, 1, 123, 777, 42, 100));
        CHECK(!Reserve(busy, 0, 1, 123, 888, 43, 101));
        CHECK(HasPlace(busy, 1, 123, 777, 101));
        CHECK(!HasPlace(busy, 1, 432, 777, 101));
        source.population = source.occupants = 1;
        CHECK(!HasPlace(busy, 0, 432, 111, 101));
        CHECK(HasPlace(busy, 0, 123, 777, 101));
        CHECK(LastInbound(busy, 1, 101) == 100 + ReturnWindow);
        CHECK(HasPlace(busy, 0, 432, 111, 100 + ReturnWindow));
        CHECK(HasPlace(busy, 1, 432, 111, 100 + ReturnWindow));
        CHECK(!LastInbound(busy, 1, 100 + ReturnWindow));

        const Tick now = 200 + ReturnWindow;
        const char proof[] = "00112233445566778899aabbccddeeff";
        Transfer& trip = source.departed[0];
        trip = {now + 50, 123, 777, 2, 11, 17, true, {}};
        std::memcpy(trip.receipt, proof, sizeof(proof));
        CHECK(!Accepted(trip, 123, 778, 2, 11, now));
        CHECK(!Accepted(trip, 123, 777, 1, 11, now));
        CHECK(Accepted(trip, 123, 777, 2, 11, now));
        CHECK(!Reserve(busy, 0, 1, 123, 777, 19, now));
        CHECK(!Receipt(trip, nullptr));
        CHECK(!Receipt(trip, ""));
        CHECK(!Receipt(trip, "00112233445566778899aabbccddeef0"));
        CHECK(Receipt(trip, proof));
        CHECK(!BuilderPresent(busy, 0, now));
        CHECK(BuilderPresent(busy, 17, now));
        CHECK(!BuilderPresent(busy, 17, now + 50));
        destination.phase = Ready;
        destination.population = 1;
        destination.online[0] = {123, 777, 17};
        trip = {};
        CHECK(!Receipt(trip, proof));
        CHECK(BuilderPresent(busy, 17, now + 50));
        destination.online[0] = {123, 777, 0};
        CHECK(!BuilderPresent(busy, 17, now + 50));
        CHECK(Reserve(busy, 0, 1, 123, 777, 19, now + 50));

        const jarSleepJournal_t journal = {43, 100, 332, 3, 1};
        CHECK(JAR_SameSleepJournal(&journal, &journal));
        for (const auto& other : {jarSleepJournal_t{}, jarSleepJournal_t{42, 100, 332, 3, 1},
                jarSleepJournal_t{43, 200, 332, 3, 1}, jarSleepJournal_t{43, 100, 322, 3, 1},
                jarSleepJournal_t{43, 100, 332, 2, 1}, jarSleepJournal_t{43, 100, 332, 3, 0}})
            CHECK(!JAR_SameSleepJournal(&journal, &other));
    });
}
