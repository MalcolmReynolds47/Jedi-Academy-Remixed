# Solo and co-op campaign verification

## Campaign combat and travel after 1.484.2

On December 28, 2026 (UTC), two or three automated clients used separate
profiles on one Windows computer. The comparisons used the published
1.484.2 game libraries and successive MP development builds.

- In a three-player saber fixture, a second attack reached the Jedi
  immediately while the current opponent's cut was still 148 ms away.
  All three clients showed the new upper-right guard 16 ms later.
  In a separate fight with cheats off, normal movement and stock damage,
  the three clients agreed on all 601 shared poses of a Reborn Master,
  51 clashes and 92 hit events. That 30-second sample ended mid-fight.
- A geometry test moved a guard across recorded cuts between damage
  samples. It caught all 1,602 crossings, including 318 previously
  missed. All 3,348 clear passes stayed clear. A separate test checked
  that a stopped cut could no longer wound a second target beyond
  the guard. It preserved hits that had already landed.
- Seven recordings contained 126 blade contacts. Some contacts produced
  a response on each side. All 72 scored rebounds and 57 new guards
  matched the solo direction choices for the same motion. MP uses the
  speed and direction of the rotating blade at the contact point.
  Substituting the solo motion estimate changed 24 rebound directions.
- A stock cultist chose one of two opponents before pursuit was paused.
  On 1.484.2 three bolts went back toward the shooter. On the revised
  build both clients saw three returns hit the other player. Moving
  that player farther away produced two returns at the original target
  and one at the nearer shooter. These trials used fixed positions and
  protected players to separate the two directions.
- In a second room with active AI and restricted pursuit, a taunt
  interrupted saber recovery. Five shots landed for 94 damage.
  After the fix both clients observed a fresh guard before all 16 shots
  at 20 Hz and all 16 at 40 Hz. Native movement tests reproduced and
  cleared 27 stalls at three frame intervals.
- A Classic client and a Rend2 client recorded the same blade states
  over 1,954 campaign ticks and 1,380 free-for-all ticks. Neither logged
  a prediction miss. The campaign observer logged two frames without
  movement near screenshot captures. Separate 20 and 40 Hz tests
  delayed and dropped guest traffic in both modes.
- With cheats off, the party walked through the normal exit from one
  Hoth test room to another. They started with the randomizer off or with
  custom rules and seed 73. A returning guest changed seats and kept
  297 blaster rounds. The new guest had 300. In a separate trial,
  the guest led travel while the host was away.
  Only the host could load a checkpoint or change randomizer rules.
  Reloading each slot restored its own inventory and next shot.
- Two clients finished both Korriban routes after a cold restore and
  a late join. After the boss taunt fix, three clients finished both
  routes, including a reload before the final opponent. Each route
  reached credits once and reopened the completed campaign. These
  runs used a mission entry fixture and positioning commands to reach
  the tomb, then normal damage and scripted boss transitions.
- A separate run brought a light-route 1.484.2 checkpoint into a server
  that started with the randomizer off. The save restored Fixed seed 74,
  the guest's bowcaster and saber style. The scepter beam fired once.
  Saving to another slot and loading it preserved both manual saves.

## Co-op recovery after 1.484.1

On December 27, 2026, a development build ran on one Windows computer.
Two or three automated clients used separate profiles. The staged
1.484.1 build provided the comparison.

- In a test room, a guest fought a Reborn Master. The host removed a floor
  panel during a natural saber lock. On the earlier build the falling guest
  went from descending at 320 units per second to rising at 150. In the
  revised fight the Master fell and both blades released within one 50 ms
  snapshot. A later airborne kick still dealt damage. Native movement tests
  covered falls by either or both fighters, steps and both command orders.
- A rescue started 19.15 seconds after the player fell. The earlier build
  regrouped them at 25 health. Holding Use through the deadline now
  revives them at 50. Letting go or disconnecting after the deadline
  still gives the ordinary regroup.
- On Taspir II, a positioning command set up a fatal save over a pit.
  The host missed the pause after a second wipe, rejoined and received
  the same recovery notice as the guest. Loading a healthy slot restored
  seed 73. Both manual saves stayed intact. On Korriban, the guest left
  while the host had the checkpoint list. An automatic retry resumed when
  the save became available and kept the previous generation intact.
- With Fixed seed 74, a guest collected a randomized bowcaster and used
  300 power cells. Rejoining with 295 cells and again with zero preserved
  the count. The host saved and reloaded alone. The guest returned with
  zero, switched to the saber, collected another bowcaster for ammo and
  fired. The host kept all 300 cells.
- With cheats off, a Classic host and a Rend2 guest recorded ten thermal
  detonator throws. Both demos showed the guest automatically drawing a
  disruptor. The guest was ready to fire 1,300 ms after the last projectile
  first appeared, compared with 1,775 ms on 1.484.1. The guest fired a
  follow-up shot on both builds.

## JA:R 1.408.0

The Windows release passed the following checks on one computer. See
[Playing the campaign](JAR-campaign.md) for the controls.

- **Switching modes.** A private player hosted their solo checkpoint,
  saved with a guest, then loaded the shared slot alone in a fresh client.
  The saved files stayed unchanged. A returning host could still manage
  a full server and rejoin when a guest left.
- **Training.** One to four players reached the first assignment board
  from a new game without skipping scenes or using developer commands.
  Separate co-op tests brought down the host at the practice range. The
  nearest student fought the saber droid, another player could lead the
  scene, and the host kept the mission controls.
- **Recovery.** Players revived teammates, waited for automatic regrouping
  and reloaded with the expected health. A downed guest interrupted a save
  overwrite. Both renderers required fresh confirmation after recovery.
  On Corellia a guest stopped the train while the host was down. The host
  chose the next assignment and both entered Tatooine at full health.
- **Saves.** The release game restored all 34 maps at each party size,
  covering 136 restores and 340 player returns. Classic and Rend2 clients
  entered all 34 maps together. The host saved and confirmed an overwrite
  on each of the 26 playable maps. The other eight are briefings.
- **Endings.** After using positioning commands to reach the final
  encounter, each party size won both versions of the fight using player
  controls. Some fights took several attempts. A pair also loaded 1.407.0
  saves at the start of the last mission and played through both endings
  with cheats disabled.

Eight full routes covered all 34 maps and both endings at each party
size. A two-player route finished after four assignments per tier, for
31 maps. These runs used the assisted server described below. A complete
unassisted human playthrough and separate-computer sessions remain open.

## Earlier development audit

The figures below come from the development runs before 1.404.0 was
packaged. They describe the campaign implementation at that point.

The [mission audit](JAR-campaign-audit.csv) records separate results for
each of the 34 retail maps. These checks used the Windows multiplayer
game, local server processes and one to four clients. Game tests ran on
isolated desktops with sound disabled. They do not measure Internet
latency or represent playtests by people on separate computers.

### Story progression

Each party size went from the jungle to the credits twice, once for
each ending. The group completed all five assignments in each tier.
A run had to receive the next map on every connected client, retain
the selected branch through Taspir and Korriban and reach the matching
ending and credits. The participants changed maps together in a single
hosted session per route.

These were assisted routes. A private test module could move characters,
resolve combat and activate encounters or script targets. The routes
check the order of scenes, objectives, mission selection, transitions
and endings. They cannot prove that a person can solve every puzzle,
win every fight or travel every path unaided. The module and its
commands are absent from the release.

The numbers below count network snapshots received across the party.
They include each client separately. When comparing rows, a larger
party normally receives more snapshots.

| Players | Light route | Dark route | Checkpoint reloads |
|---:|---:|---:|---:|
| 1 | 83,229 | 82,826 | 7,896 |
| 2 | 163,869 | 164,499 | 17,491 |
| 3 | 246,572 | 249,462 | 27,344 |
| 4 | 331,682 | 328,985 | 37,959 |

### Recovery and player changes

- The checkpoint column comes from a separate run on the ordinary game
  module. The host saved and restored each mission at each party size.
  Each client had to receive its new game state and keep receiving
  live snapshots. The 136 tests covered 340 player returns. Guests could
  not write to the host's slots.
- In 37 assisted handoff tests across all maps, the lead character died
  17 times and left the server 20 times. A remaining player took over
  and the group reached the expected exit or mission menu. The audit
  lists which case ran on each map.
- Further checks exercised a party wipe, a checkpoint saved during a
  lethal fall, a missing checkpoint and starting a mission again. A
  restart from the mission entrance requires a record of that entrance.
  Older saves without the record can still load.
- The arrival test starts at each mission using a prepared party save.
  It compares a host and a guest using different renderers. Both need a
  visible scene and working status displays when play resumes. The
  briefing maps have their own checks.

## Repeating specific tests

Use a Release build with matching game libraries and native tests,
a staged multiplayer folder, and a local copy of the retail game.
Choose a new results directory for every test. The Windows scripts
isolate game processes from the active desktop. They use temporary
profiles, with results stored separately.

| Script in `scripts` | Coverage |
|---|---|
| `test-campaign-rules-travel.py` | Hoth exit, changed seats, guest-led travel, host restart and off or seeded saves |
| `test-campaign-jedi-reflect.py --shooter 0` | Pair both views of a stock Jedi returning bolts toward a different opponent |
| `test-campaign-jedi-reflect.py --baseline` | Confirm the earlier shooter-only behavior on 1.484.2 |
| `test-campaign-jedi-reflect.py --distant` | Move the current opponent farther away than the shooter and observe both return choices |
| `test-mp-shell.py --case campaign_switch` | Start privately, continue with a guest, then reopen their shared save alone and check that the manual slot is unchanged |
| `test-world-roundtrip.py --full-party` | Try to return as host while every seat is taken, then rejoin after a guest leaves |
| `test-campaign-arrivals.py --all --swap --overwrite` | Both renderers, scene entry, controls and the confirmation before overwriting a manual save |
| `test-campaign-arrivals.py --maps taspir2 --regroup` | Keep the host's save page open while a guest falls. Verify the previous slot survives and a fresh confirmation works after regrouping |
| `test-campaign-checkpoints.py` | All 34 maps at each party size. Use `--maps` and `--players` to select cases |
| `test-campaign-checkpoints.py --test-retry` | A failed write at the Yavin exit and a retry after storage becomes available |
| `test-campaign-yavin.py --players 4` | Walk the opening missions without skips or cheats. Choose one to four players and verify that everyone receives the same mission board |
| `test-campaign-yavin.py --players 4 --range-handoff` | Let the host fall at the practice range. Verify a guest leads the rest of training and the host still controls the shared mission board. Use two to four players |
| `test-campaign-tier-one.py` | Repair parts, bombs, rescue, train and hangar |
| `test-campaign-tier-two.py` | Weapon recovery, vehicles, force fields and shared disarms |
| `test-campaign-tier3.py --retry-trap` | The five later assignments, including a missed attempt and a reset of the conveyor trap |
| `test-campaign-tier3.py --maps t3_byss --players 1` | Destroy the fighters and clear the hangar. Repeat with two, three and four players |
| `test-campaign-riders.py` | Bike ambushes, enemy fire and pursuit after a reload |
| `test-campaign-sabers.py --maps vjun1 taspir2 kor1` | Vjun, Taspir and Korriban encounters |
| `test-campaign-sabers.py --maps hoth3 --players 4` | Finish the Hoth duel and reach the Academy together |
| `test-campaign-korriban.py --players 4` | Play both finale fights, reload during combat and verify each player's ending |
| `test-campaign-kit-return.py --play` | Equipment, Academy promotions, player departure and return |
| `test-campaign-restart.py --players 4 --reconnect` | Failure recovery and mission restarts with four players |
| `test-campaign-revival.py --players 4` | Block a manual overwrite while a player is down. Check interrupted rescues, a full revive, timed regroup and health after reloading |
| `test-campaign-revive-leave.py` | Drop the rescuer, the downed player or the last survivor. Check replacement helpers and the regroup deadline |
| `test-campaign-retry-return.py` | Return as host after retries pause, then drop a guest while browsing checkpoints during an automatic retry |
| `test-campaign-empty-return.py` | Spend all the ammo from a randomized pickup. Rejoin directly and after a host-only save and reload, switch weapons and refill |
| `test-mp-managed-campaign.py` | Party selection, saved games and an independent server |

Some mission tests use developer commands for travel or protection
before exercising the actual controls. The graphical tests use the
real UI. The remaining automated clients send network commands and
read the game state without drawing a screen.
