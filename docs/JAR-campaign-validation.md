# Solo and co-op campaign verification

## Four-player checks after 1.484.2

On December 28, 2026 (UTC), four automated clients ran with separate
profiles on one computer. These checks used successive MP development
builds. The solo comparison used the local source and recorded motion.

### Fighting in a crowd

- With cheats off, the party defeated a Reborn Master, Alora and
  dual-saber Alora in three test rooms. The four clients agreed on
  1,575 shared NPC poses, 160 distinct saber hit events and 85 clashes.
  In 17 snapshots a player stood between a teammate and a guarding Jedi
  while at least two players swung. All four swung together for 14
  snapshots in the dual-saber fight.
- Earlier fights showed hit effects on protected teammates without
  damage. Two paired tests isolated 12 false hits at 20 Hz and 47 at
  40 Hz. Both dropped to zero. Optional friendly blade clashes still
  worked. Throws by player four passed on both sides of a teammate and
  hit an enemy. A direct collision brought the saber back early.
- A cultist faced one player while another fired. With two players
  staggered between the cultist and its opponent, three aimed returns
  went toward the shooter and missed. After the fix all four clients
  saw six returns hit the nearer player across two mirrored setups.
  The cultist kept its opponent. Positions and health were controlled.
- A scepter strike knocked down all four players. Holding a diagonal
  started a forward or backward roll after 1.1 seconds. Previously those
  players waited 5.15 seconds for an ordinary recovery. Sideways and
  idle controls kept their original timing.
- Three Classic clients and one Rend2 client approached the same Jedi
  from different directions. One run used ordinary play at 20 Hz and
  the other used seed 74 at 40 Hz. In nine shared snapshots all four
  swung while player four stood between the host and the Jedi. Across
  368 shared snapshots, each player's position, velocity and view
  angles matched all three observers. Neither run logged a prediction
  miss. The direct collision test is covered separately below.
  A two-client free-for-all control matched over 1,389 shared ticks.

### Following a teammate through a doorway

The December 28 follow-up found repeated local stops when one player
ran close behind another. The client had used the teammate's previous
rendered position for collision. It now takes both players from the
same snapshot and evaluates the teammate's trajectory at each movement
step. If the projected body would overlap the local player at the start
of the step, the client uses the teammate's recorded position.

- In a 20 Hz room two pairs ran through separate doors, stopped at a
  wall and reversed. Across the four clients, exact position differences
  dropped from 742 to 53. Corrections over 0.1 units fell from 620 to
  seven. All seven came at a start or stop. The four recordings agreed
  on all 4,704 shared player pose comparisons.
- Live command timing varies. An offline replay of steady motion from
  three earlier runs used the same recorded positions, velocities and
  command intervals for both versions. The old model reproduced all
  489 warning times across 5,472 comparisons. The new one had no
  differences in those samples. Snapshot arrival times were inferred.
  Very close followers can still be corrected when the teammate's
  50 ms trajectory expires.
- A runner passed a downed fourth player, stopped against the revived
  player and followed when the path opened. A separate seeded
  40 Hz run with 8 ms movement steps covered three 16-unit stairs in
  both directions. All 9,420 shared pose comparisons matched.
- The existing four-player saber controls at 20 Hz and seeded 40 Hz
  still passed, with no position differences in 2,720 prediction reports.
  Both players in a free-for-all matched saber states for 783 shared
  ticks, also with no position differences.
- A controlled lock beside a rail produced one 1.505-unit correction
  as the server positioned the fighters. The player's height settled
  within 200 ms. Horizontal position held for all 400 paired snapshots
  and the lock ended on time. An earlier lock showed the same pattern.
- The direct contact test at the rail still fails its strict check. A
  repeat logged nine host differences, one above 0.1 units. Both players
  advanced 0.115967 units together on the server. Replaying the front
  player's 16, 52, 7 and 10 ms commands reproduced the movement. Neither
  hull crossed the rail or the other player. The original 0.109680-unit
  correction matched a change in the displayed position. The two rail-only
  warnings were consistent with a single float step during a saber block.

`jar_mp_snapshot_tests` covers player four leaving, returning, going down,
reviving and riding. It also checks crossing and receding players,
crouched bounds and repeated traces within a movement step.

### Returning to the party

- Player four left a seeded Hoth test room with a flechette gun and
  296 blaster rounds. The other three crossed the exit on foot. The
  returning player kept the gun and rounds, including after a seat
  swap and a reload. The next shot matched the saved sequence.
- At the mission board, player four or the host left during equipment
  selection. The other players traveled once when everyone present
  was ready. Confirmed choices survived. A player who left the last
  offer unanswered received the offered defaults and kept their
  appearance. Everyone got one Force upgrade, including after a reload.
  The ordinary control had no randomizer bonuses.
- Four players finished both Korriban routes. On the light route, saving
  with four players and reloading with three took Tavion from 764/820
  health to 634/680. The fourth player's return restored exactly 764/820.
  A second run saved after player four left. A fresh server restored
  679/680 with three and 819/820 with four, whether the guest joined
  before or after loading. The guest kept their strong stance and gear.
- On the dark route, the original fourth player joined after the scepter
  beam and kept their medium stance and gear. The protagonist changed
  after the host fell. Save control stayed with the host. Each route
  reached credits once and reopened with 34 missions complete. These
  runs used a mission entry fixture and setup positions, then ordinary
  damage, player controls and scripted boss transitions.
- Across the last two routes, 23 blade contacts after the returning
  guest joined gave 43 directional choices. All matched the solo
  choices with the same motion. Using the older solo motion estimate
  changed 14 of 21 rebounds. In two dark-route exchanges the NPC
  defended against player four and switched opponents 25 ms later.

Human play and separate computers remain untested in this series.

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
| `test-campaign-rules-travel.py --case four` | Seeded Hoth travel with a returning fourth player, a seat swap and a four-player restore |
| `test-campaign-party-ready.py` | Leave before or after confirming equipment, as host or fourth player. Use `--ordinary` for a control |
| `test-campaign-party-sabers.py` | Four players, close cuts and throws near a teammate. Add `--friendly` for blade clashes and `--seeded` for custom rules |
| `test-campaign-getup.py --rate 40 --seeded --equal --mirror` | Compare two diagonal recoveries with side and idle controls after one slam |
| `test-campaign-jedi-speed.py` | Cast Force Speed as the teammate and then the current opponent. Compare both views of Alora with one and two sabers, a Shadowtrooper and Tavion |
| `test-campaign-jedi-reflect.py --screen` | Place a fourth player on the return path. Use `--staggered` separately for two intervening players |
| `test-mp-rendered-party.py --rate 40 --seeded` | Compare four rendered views of a Jedi fight, including saber reactions, player movement and local prediction |
| `test-campaign-korriban.py --players 4 --sides dark --cold-resume --late-guest --remix 8822:73:1` | Save with all four players, start a new server with three, then restore the fourth player in the tomb |
| `test-campaign-korriban.py --players 4 --sides light --cold-resume --late-guest --save-after-drop --remix 8822:74:0` | Save with three players after wounding Tavion. Load with three, bring the fourth player back and retry with all four |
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
