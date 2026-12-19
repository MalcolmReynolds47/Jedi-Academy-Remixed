// SPDX-License-Identifier: GPL-2.0-only
#include "../../codemp/server/jar_host_state.h"
#include "test_support.h"

using namespace jar::host;

int main() {
    return RunTests("independent host lifecycle and endpoint checks", [] {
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
    });
}
