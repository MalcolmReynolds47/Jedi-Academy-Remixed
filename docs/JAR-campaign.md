# Playing the JA:R campaign

Start **Campaign** from the JA:R main menu. One person can play privately.
For co-op, each player needs a copy of Jedi Academy and a matching JA:R build.
Up to four people can play together.

## Start a party

1. Open **Switch party**, enter a name and choose **Use party**. You can
   return to a recent party here too. Names accept 1–16 letters, numbers,
   underscores or hyphens. Capitalization makes no difference. A new name
   gives your group a separate save history.
2. Choose **Customize character** to change your appearance and lightsaber.
3. For a private game, select **New campaign**, **Continue** or **Load save**
   on the left. **Continue** uses the automatic checkpoint. Use a separate
   party name before starting over if you want to keep that checkpoint.
4. To play with friends, open **Host co-op** and select the same starting
   options. You can start alone and have up to three friends join later.
   Share your host address and the UDP port shown there. The default is 29070.
5. Guests choose **Join co-op**, then **Browse LAN**, **Browse Internet** or
   **Direct connect**. For direct connections enter the host and port, or
   paste the combined address. You can join during a mission.

The host stores the party's progress. A private campaign can resume as a
hosted game on the same computer. A hosted server keeps running when the
owner disconnects. Use **Server options** to rejoin or stop it. When you
rejoin, check the port matches the running party. Private solo sessions close
when you leave.

If another player takes your place while you are away, **Rejoin server**
keeps you in Server options. Ask a guest to leave and choose **Rejoin server**
again. The game waits for the departing connection to close. You can also
stop the server from this menu while the party is full.

## Optional co-op randomizer

Leave **Randomizer** off for an ordinary campaign. To try a different
setup without replacing your group's automatic checkpoint, choose
**Switch party** and enter a new party name first.

For the shortest route to a custom game, choose **Randomizer** on the
main menu or **Co-op randomizer** under **Campaign**. Both open the same
editor as **Host co-op → Randomizer settings**. Opening the editor leaves
the party and its saves alone. **Display** and **Interface** are also
available directly on the main and pause menus.

1. Open **Campaign → Host co-op**. Click **Randomizer** once to enable the
   starting preset. It can change weapon, ammo and shield pickups,
   enemy squads and the bonus arsenal after training. The pause menu
   shows the seed from the beginning. The preset uses **Fixed** and
   seed **1**. Turning the randomizer off and back on restores your
   selection while this setup screen is open.
2. For a custom game, open **Randomizer settings**. Starting from Off gives
   you an empty selection. Choose options under **World**, **Sound**,
   **View** and **Movement**. Each tab shows its own count. The all-on and
   all-off buttons affect the current tab.
3. Enter a seed from 0 to 2147483647. Use the arrow keys to move between
   digits. **Insert** switches between inserting and replacing digits.
   **Check seed** disappears once the number is valid. With **Fixed**, a
   given source keeps the same choice within its eligible pool. With
   **Per event**, different placements can change independently.
   Eligible shots advance a shared sequence in the order the server
   fires them. Each map starts its own sequence. Both modes choose
   view and movement settings once per eligible map. Sounds always
   use a fixed mapping so players can hear events in different orders.
4. Choose **Enable and return**, review the groups and seed, then choose
   **New campaign**. Back discards edits. Guests join as usual. During a
   mission press **Esc** and choose **Party rules** as host or **View
   randomizer** as guest. You can see all 19 options even when every
   group is off.

**Continue** and **Load save** use the settings in that checkpoint. You can
see the saved seed and mode before loading, including changes the host
applied during play. If the host turned the randomizer off, the preview
says **Randomizer off**. When World or Sound changes are queued, the line
below the slots explains which rules this map keeps until the next map.

Rejoin with the same profile to keep your character if your seat changes.
Give each player a distinct profile. Two people who share one can keep
their own equipment across a restart while connected. Once both disconnect,
the game may have no way to tell them apart.

A checkpoint resumes the shot sequence.
An empty gun stays in your inventory. You can switch away from it or
use fresh ammo as soon as you pick it up.

Use the same updated build on every computer, including the host.
If you play alone, use **Host co-op** to keep movement changes, edit
the rules and collect duplicate randomized guns for ammo. A private
solo game keeps the saved choices but suspends those three features.

### Change the rules in an existing party

1. As the co-op host, press **Esc → Edit randomizer** during a mission.
   You can also open **Campaign → Randomizer settings**. During saving,
   loading or travel, wait for the mission to become available again.
2. Change individual options, the mode or the seed. **All groups off**
   clears the draft. **Pending** means the party is still using its
   previous rules. If a checkpoint saves while you edit, you can finish
   the same draft once saving ends. The save contains the rules that were
   active when it began. Back discards edits you have not sent.
3. Choose **Apply changes**. **Applied** means the server has accepted the
   rules for everyone. You stay connected and keep your position and gear.

**View** and **Movement** take effect in ordinary gameplay on supported
maps. The editor marks an inactive group when the current map cannot use
it. The opening sequence, briefings and scripted cameras keep their own
view. **World** and **Sound** wait for the next map. Existing enemies,
items, shots and sound mappings stay stable. When a change is queued,
choose **Show next map** on the party rules screen to compare it with
**This map**. Guests can inspect both sets of rules. A teammate acting
as leader while the host is away cannot change them.

Applying changes leaves existing saves untouched. To keep the settings
for a later load, choose **Campaign → Save in a slot** and use a new
manual slot. Rejoining the running party picks up its current rules.
Loading or retrying a checkpoint restores its own rules, including any
changes it had queued.

To regenerate a mission immediately when a mission start is available,
choose **Restart...** in the editor, then **Confirm restart** within six
seconds. **Cancel review** leaves the mission running. A change of host,
mission or settings cancels the confirmation. An ordinary **Restart
mission** also uses the last accepted rules. A mission restart replaces
the automatic save and preserves manual slots, completed missions and
Force upgrades. A fresh mission kit keeps your weapon choices and
recalculates bonus guns. Continuation maps keep the gear you brought in.

### What can change

- **World** can mix eligible pickups within a category or across the wider
  pool. The mixed pool needs at least one pickup category. Within a
  category, some rolls keep the original item. With stock items the
  starting preset keeps both shield sizes. Try **Fixed** seed **7**
  with only **Shield pickups** on to turn eligible shields into medpacks.
  Existing medpacks, keys, named items and scripted actors stay in place.
  Bonus arsenal adds up to three distinct gun choices where the mission
  allows guns. Some may already be in your kit. The prison starts unarmed.
  In a hosted game with weapon respawns, a pickup that turns into a gun
  you already have supplies ammo when you have room. Your teammates can
  take it when it respawns.
- **Bolts and beams** changes eligible shots while keeping the weapon in
  your hands and its usual ammo cost. Explosives, placed charges, alternate
  ion pulses, vehicles and emplaced guns keep their normal functions.
- **Sound** covers supported effects, interface sounds, loops, map music
  and combat barks. Barks stay with the original speaker. Scripted dialogue
  and movies keep their timing. An unavailable replacement leaves the
  original sound in use.
- **View** can vary brightness, field of view, decorative sky and light
  spill during ordinary play. Your saved video settings stay intact.
- **Movement** can lower player gravity or raise run speed on five stock
  missions. These are Bakura, Tatooine Mercenary Activity, Echo Base on
  Hoth, Byss and Ord Mantell. Other maps, replacement layouts, cutscenes,
  vehicles and remote turrets keep their usual movement.

## Play together

- **Current mission** on the pause menu shows the mission and objectives.
  During selection, **Next mission** offers briefings. Complete at least four
  of the five jobs in each group. Take the fifth before advancing if you want
  to see every mission.
- At **Campaign equipment**, choose your own loadout. When offered, pick two
  different guns, a throwable and a Force upgrade. Click a numbered gun to
  replace it. Choose **Ready**. **Update choices** lets you change a choice
  while the party is still deciding. The game uses defaults for anyone still
  waiting after 90 seconds. Training and story missions can supply their own
  equipment. Dual sabers and staffs unlock after Bast Castle.
- One player takes the leading role in scripted scenes. If that player falls
  or leaves, another can take over. The host keeps story decisions while
  connected. When the host is away, the acting leader can choose the next
  mission and handle story decisions. Returning characters keep their own
  equipment and powers. A party can remember up to 16 character records.
- If you get separated, pause and choose **Catch up to leader**. It moves
  only you. Both players must be alive, standing on foot, with room near
  the leader. Wait for any cutscene to finish. You can use it again after
  five seconds.
- Hold **Use** next to a downed teammate for 1.25 seconds to revive them at
  50 health. With a survivor still up, the downed player can regroup at
  25 health after 20 seconds. If you start a rescue before that deadline,
  keep holding **Use** to finish it. If you let go or disconnect after
  the deadline, the downed player regroups.
  A party wipe restarts from a checkpoint.

## How fights adapt

The campaign counts players in the mission, including downed teammates.
Spectators and bots do not count. A save records who was playing. You
can load it with a different party size.

Ordinary enemies keep their solo health. Each extra player adds about
one reinforcement per three eligible enemies. A full party can face up
to twice the original squad. The game checks for space and keeps scripted
roles, keys and objectives with their original actors. When someone leaves,
surplus fighters can withdraw out of sight. A defeated fighter stays down.

Each additional player adds 35% of the boss's original maximum health and
10% of its original attack damage against players. A wounded boss stays at
the same percentage of health when the party changes. Scripted defeats
and phase changes still work at the last health point.

A saber parry depends on where the blades meet and how they move
through contact. A turning cut can catch the guard between snapshots.
If two players try to parry the same swing, the first blade that can
stop it protects the player behind it. A saber lock can stop the cut
too. Hits that landed earlier still count. Heavy attacks can still
break a weak defense.

Watch the attacking blade after you parry. A Jedi can cut straight
back from the rebound or swing around to another angle. If you knock
the blade straight down, watch for a low sweep into a rising cut.
A quick sidestep can carry you out of reach before the next cut.
If the Jedi moves with you, keep your guard up.

Check the ceiling before crossing a doorway. A waiting Reborn can
spot either player and light a saber on the way down. From a distance,
aiming directly at an uncloaked Reborn can give you away. Looking past
them or firing a bolt wide can leave the ambush intact. A direct hit
can hurt the Reborn and trigger the drop. A checkpoint taken during
the descent resumes the fall. An older save can also put a waiting
Reborn back on the ceiling if the original spot is clear.

You can fight shoulder to shoulder without wounding your teammates.
The host can enable friendly blade clashes with `g_friendlySaber 1`.
Leave room for a saber throw. It can pass beside a teammate, but a
direct collision sends it back early.

If two players swing at once, a Jedi can turn aside the more urgent
threat. A blade caught on another player can leave the Jedi free to
guard the other side. After a successful parry the Jedi may turn on that
attacker. A dropped saber no longer draws their guard. A blade flying
back to its owner can still be a threat.
If your primary saber is away, you can still cut with a second saber.
An opponent can parry that swing. Your own regular parry needs the
primary saber back in hand. Watch the direction of a roll. A Jedi facing
away from a roll stab may dodge to the side if there is room to land.

Watch for a quick return cut from a Reborn Master, a Shadowtrooper or
Alora with two sabers. They can attack as they turn aside a nearby
player's swing. If you use Force Speed, a Shadowtrooper or dual-saber
Alora fighting you can match it, even on easy. Alora fights differently
with one saber on Hoth.

Repeated guards now restart the defensive motion on dual and staff
fighters. The length of the pose alone won't tell you when it is safe
to attack again.

Watch your partner's position before firing past them. A Jedi with
rank three in saber defense can send a bolt from the front toward the
opponent they're fighting. A rank-two defender can sometimes do this
too. A Reborn that dropped from the ceiling can return your shot at
your partner while they're fighting in plain sight.

If you step between a Jedi and their opponent, you can draw the
return without changing who the Jedi pursues. A closer player in view
can also draw the return. A taunting Jedi can still react to a shot,
and dual and staff fighters can keep their blades lit through the gesture.

When blades lock with a Jedi, **tap Attack**. Release between presses.
Holding the button won't repeat a push. Stronger opponents
can press back more often. Be ready to defend after a loss. The winner
can strike again as the loser recovers. Saber droids can parry and
strike without entering a lock.

A lock ends if either fighter leaves or falls off a ledge. A normal
step down can keep the blades locked. You can save during a lock.
Loading that checkpoint releases both fighters without pushing your
character away from the saved position.

After a knockdown, hold a movement direction to roll as you get up.
Holding forward or back together with a strafe key gives you a forward
or backward roll. Use the strafe key alone for a sideways roll.

Troopers who turn to fight different players split into separate squads
and regroup when their targets change.

In standard combat an enemy Jedi's blade and thrown hilt share a
damage limit for about 50 milliseconds. The limit depends on difficulty
and applies separately to each player. Party size, armor and hit location
still affect the final damage. Stay on guard through long swings.
Finishers can still kill. An enemy's ordinary returning saber stops
doing damage once it stops spinning. Some sabers can still hit you
on the way back.

With friendly fire off, a stray player rocket blast spares eligible allied
NPCs even if the shooter disconnects before impact. A direct hit can
still hurt them. Story deaths and mission failures
still apply.

## Skip a cutscene

Press **Use** once during a movie or camera scene. Anyone in the party
can vote. The top of the screen shows how many players have voted and
how many more votes are needed. Half the active party, rounded up, passes the vote.
One of two players can skip, as can two of three or two of four. The
tally updates when someone joins or leaves. Release Use before voting
in another scene. If the mission has no skip script, the scene advances
quickly until the next return to play.

## Save and recover

Open **Campaign** from the pause menu as the host. **Save in a slot** writes
one of nine manual checkpoints. **Load checkpoint** chooses a save for the
whole group. **Restart checkpoint** goes back to the automatic save in slot 0.
If the mission start is available, **Restart mission** returns everyone to
that point and replaces the automatic save. Both restart buttons ask you to
click again to confirm. Your manual saves stay intact.
**Vote to skip** and **Accept remaining defaults** appear when applicable.

If the whole party falls again within three seconds of regaining control
after an automatic retry, the game tries the previous copy of that
checkpoint when available. This also applies at a mission entrance.
The game keeps the older copy during those three seconds unless you
reach a new checkpoint. After a manual save it can also try an automatic
checkpoint on the same mission and story branch. If there is no safe
retry, automatic attempts pause.
Check **Campaign** for the retry status, even if you just rejoined. The
host can load another save or choose **Restart mission** when available.
If a checkpoint is temporarily unavailable, the party can also wait for
the game to retry it automatically.

Save while in control of your character. If anyone falls, revive them or
wait for them to regroup. The automatic checkpoint waits for everyone to
be back up. If you were about to overwrite a slot, confirm it again after
the revive. You can still load a checkpoint while someone is down.

Some scenes and transitions have to finish before you can save. A manual
checkpoint before a major choice is a convenient way to try another route.

If the file list looks wrong, check the party name and use **Refresh**.
An **Unavailable** slot contains data the game cannot currently load.
Try another slot before saving over one you still need. The game checks
both copies of each checkpoint and keeps a verified copy during the party's
arrival. If the server cannot save the next mission, it holds the transition.
Check the host has free disk space and access to its save folder, then
select the mission again.

Once the game accepts the exit, the party is protected from further
hits on that map. You can still chat and make equipment and mission
choices. Attacks and movement resume in the next playable mission.
A shot charging as the mission ends is canceled. Ammo already spent
building the charge stays spent. This also applies when you return to
mission selection or the credits from a save.

When mission selection opens, the server tries to save the completed
mission. If a write fails, it tries up to three more times at one-second
intervals. Leave the server running for those attempts. You can still
choose your next mission. If saving stays blocked, the last verified
checkpoint may put you back before the mission ended.

### Finishing the campaign

If **Final save pending** appears at the credits, give the server a few
seconds to try again. The party can see the ending while the result is
still being saved. Wait for confirmation before stopping the server,
loading another checkpoint or leaving a private game.

After three automatic retries, the host can choose **Retry saving** from
**Party result**. Check free space and access to the party folder first.
The server uses the characters and progress from the moment the party
finished. If it needs to verify a write, it checks that exact save again.
Keep the checkpoint files together. Closing the server before the write
succeeds can lose the result. The earlier manual slots stay available.

Original single-player saves are separate. Keep those saves and the original
game data when updating JA:R.
