# SPDX-License-Identifier: GPL-2.0-only
"""Compare a scripted Jedi's cuts against the leader on two native clients.

Run under the private playtest lock. The leader stands still and never fires.
The observer records the same attacks, clashes and directional guard changes.
God mode allows repeated samples of the pre-protection damage trace.
"""
import argparse
from copy import copy
from functools import partial
import json
import math
from pathlib import Path
import re
import runpy
import struct
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
import mp_campaign_play as play
from mp_network_smoke import player_origin, send


CONTACT = runpy.run_path(str(Path(play.__file__).with_name('test-mp-saber-contact.py')))
CASES = ('hostile', 'ally', 'turned')
MAP = 'hoth3'
TARGET = 1137
RANGE = 50
# A stationary medium stance holds the blade off the centreline. Look
# across successive vertical cuts, never attack or move into the NPC.
BEARINGS = (0, 20, 40, 60, 80, 100, -20, -40, -60, -80, -100)
SQUAD = re.compile(r'NPC (\d+) target (-?\d+).*?health (\d+)/\d+ weapon (\d+) origin (-?\d+) (-?\d+) (-?\d+)')
WOUND = re.compile(r'Campaign saber (\d+): actor (\d+) victim (\d+) raw (\d+) wound (\d+) motion held '
                   r'move (\d+) anim (\d+) flight 0 .*? type trial_jedi source blade', re.I)


def script(case):
    # The same two-string ID_SET blocks as tests/jar/mp_campaign_scripts.cpp.
    # Let G_SetEnemy turn the ally against the player, as in the campaign.
    # BS_CINEMATIC runs WeaponThink at a fixed post without the roaming AI.
    commands = [('SET_BEHAVIOR_STATE', 'BS_CINEMATIC'), ('SET_WATCHTARGET', 'player')]
    if case != 'ally':
        commands.extend([('SET_ENEMY', 'player'), ('SET_LOCKED_ENEMY', 'true')])
    commands.extend([('SET_SABERACTIVE', 'true'), ('SET_FIRE_WEAPON', 'true')])
    data = bytearray(struct.pack('<4sf', b'IBI\0', 1.57))
    for command in commands:
        data += struct.pack('<iiB', 26, 2, 0)  # ID_SET
        for value in command:
            data += struct.pack('<ii', 4, len(value) + 1) + value.encode('ascii') + b'\0'  # TK_STRING
    return data


def setup(mod, case):
    faction, enemy = ('ENEMY', 'PLAYER') if case == 'hostile' else ('PLAYER', 'ENEMY')
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'trial_jedi.npc').write_text(
        'trial_jedi\n{\nplayerModel reborn\nclass CLASS_JEDI\nrank ltjg\n'
        f'playerTeam TEAM_{faction}\nenemyTeam TEAM_{enemy}\nweapon WP_SABER\n'
        'saberStyle 1\nFP_SABER_OFFENSE 1\nFP_SABER_DEFENSE 3\n'
        'walkSpeed 0\nrunSpeed 0\nhealth 1000\n}\n', encoding='ascii')
    (mod / 'scripts').mkdir(exist_ok=True)
    (mod / 'scripts/trial_duel.ibi').write_bytes(script(case))
    fields = '"targetname" "go" "NPC_targetname" "duelist" "NPC_type" "trial_jedi" "spawnscript" "trial_duel"'
    play.arena(mod, MAP, [('spawner', fields, TARGET, 0)], wall=True,
               hurt_brush=(400, -96, 0, 700, 96, 128))
    # Reuse the fixture's inline trigger brush. Do not spawn until both
    # clients are active and "player" is bound to the campaign leader.
    path = mod / 'maps' / (MAP + '.bsp')
    data = path.read_bytes()
    original = b'"trigger_hurt" "model" "*1" "dmg" "9999" "spawnflags" "12"'
    trigger = b'"trigger_once" "model" "*1" "target" "go"'
    assert data.count(original) == 1 and len(trigger) <= len(original)
    path.write_bytes(data.replace(original, trigger.ljust(len(original))))


def snapshot(p, case):
    report = p.server.command('jar_squad')
    rows = SQUAD.findall(report)
    assert len(rows) == 1, report
    actor, target, hp, weapon, x, y, z = map(int, rows[0])
    assert target == (-1 if case == 'ally' else 0) and weapon == 3 and hp > 0, rows
    assert x == TARGET and y == 0, rows
    p.pump(.12)
    for seat, client in enumerate(p.clients):
        npc, = [r for r in frame(client)[2] if r[0] == 'npc']
        assert int(npc[1]) == actor and int(npc[9]) == 18 and not int(npc[14]) & 258, npc
        assert int(npc[2]) == 3 and int(npc[15]) == 0, (seat, npc)
    return dict(npc=actor, target=target, hp=hp, origin=(x, y, z))


def aim(yaw):
    angle = math.radians(yaw)
    x = TARGET - RANGE + RANGE * math.cos(angle)
    y = RANGE * math.sin(angle)
    return f'gunshot 3 0 {x:.2f} {y:.2f} 44'


def holstered(p, phase):
    state = p.lead[2].request('campaignstats').split()
    assert state[:2] == ['campaignstats', '3'], (phase, 'expected saber selected', state)
    return int(state[2])


def prepare(p, phase, expected):
    # Switching to another weapon can wait on several seconds of idle
    # torso animation. Use the actual saber toggle for both conditions.
    p.inputs[0] = aim(0)
    p.pump(.35)
    for _ in range(3):
        if holstered(p, phase) == expected:
            return
        p.inputs[0] = f'holster {TARGET} 0 44'
        p.pump(.1)
        # Briefly duck between phases to break a pre-existing standing
        # idle. Stand up and let the blade settle before measurement.
        p.inputs[0] = aim(0) + ' 0 0 -127'
        p.pump(.15)
        p.inputs[0] = aim(0)
        p.pump(.7)
    assert holstered(p, phase) == expected, (phase, 'saber toggle failed', expected,
                                            p.lead[2].request('campaignstats'),
                                            p.lead[2].request('saberstate'))


def sample(p, case, label, expected, bearings):
    phase = f'{case}/{label}'
    prepare(p, phase, expected)
    p.states = [{}, {}]
    p.offset += len(p.log())
    first = int(p.latest[0][1])
    # The scripted fast cut repeats about every 700 ms at 40 Hz.
    duration = 750 * len(bearings)
    deadline = time.monotonic() + duration / 1000 + 5
    try:
        while (elapsed := int(p.latest[0][1]) - first) < duration:
            assert time.monotonic() < deadline, (phase, 'snapshot stalled', elapsed, duration)
            yaw = bearings[elapsed // 750]
            p.inputs[0] = aim(yaw)
            p.pump(.016)
            state = holstered(p, phase)
            tick = int(p.latest[0][1])
            assert state == expected, (phase, 'holster changed', tick, expected, state)
            p.record()
            p.states[0][tick].update(holster=state, requestedYaw=yaw)
            x, y, _ = player_origin(p.latest[0])
            assert abs(TARGET - x - RANGE) < 2 and abs(y) < 2, (phase, 'leader moved', tick, x, y)
    finally:
        (p.server.results / f'{label}-frames.json').write_text(json.dumps(p.states) + '\n')
    return p.states, p.log()


def summarize(states, log, npc):
    evidence = CONTACT['evidence'](states, log)
    cuts = []
    events = []
    for track in states:
        cuts.append({tick for tick, row in track.items() if row['actors'].get(npc, (0, ''))[1] == 'cut'})
        events.append({e for row in track.values() for e in row['events']
                       if e.startswith('clash,') and int(e.split(',')[2]) == npc})
    contacts = CONTACT['CONTACT'].findall(log)
    assert all(int(row[0]) == npc and int(row[3]) == 0 for row in contacts), contacts
    guards = [r for r in evidence['reactions'] if r[1] == 0 and r[3].startswith('parry-')]
    wounds = [tuple(map(int, row)) for row in WOUND.findall(log)]
    assert len(wounds) == len(re.findall(r'Campaign saber \d+:', log)), wounds
    assert all(row[1] == npc and row[2] == 0 for row in wounds), wounds
    return dict(frames=evidence['frames'], commonCutTicks=len(cuts[0] & cuts[1]),
                contacts=len(contacts), sharedClashes=sorted(events[0] & events[1]),
                sharedGuards=guards, wounds=wounds, peakRaw=max((r[3] for r in wounds), default=0))


def trial(args, case):
    local = copy(args)
    local.results /= case
    with play.mission(local, MAP, fixture=partial(setup, case=case), sv_fps=40,
                      d_npcfreeze=1, g_debugDamage=2) as server:
        server.command('set d_JediAI 1')
        server.command('set g_saberLocking 0')
        server.command('set g_knockback 0')
        p = CONTACT['Duel'](server)
        host, observer = p.clients
        send(observer, 'setviewpos 1540 360 25 180')
        send(host, 'setviewpos 510 0 25 0')
        p.pump(8, 'trial_duel executed by NPC duelist')
        # The back wall ends at 1072. Stop the teleport impulse against
        # it before facing the attacker, with neither blade obstructed.
        send(host, 'setviewpos 1091 0 25 180')
        p.pump(.7)
        server.command('set d_npcfreeze 0')
        p.pump(.65)
        result = snapshot(p, case)
        for label, expected, bearings in (('holstered', 2, (0,) * 4), ('guard', 0, BEARINGS)):
            tracks, log = sample(p, case, label, expected, bearings)
            result[label] = summarize(tracks, log, result['npc'])
            report = result[label]
            print(case, label, 'npc', result['npc'], 'target', result['target'],
                  'frames', report['frames'], 'shared cut ticks', report['commonCutTicks'],
                  'contacts', report['contacts'], 'shared clashes', len(report['sharedClashes']),
                  'shared guards', len(report['sharedGuards']), 'peak raw', report['peakRaw'], flush=True)
        assert not p.entering
        after = snapshot(p, case)
        assert all(result[k] == v for k, v in after.items()), (result, after)
        assert 'MOD_TELEFRAG' not in (server.mod / 'qconsole.log').read_text(errors='replace')
        return result


def verify(results, baseline):
    for case, result in results.items():
        guard, control = result['guard'], result['holstered']
        for label, phase in (('guard', guard), ('holstered', control)):
            assert min(phase['frames']) > 20 and phase['commonCutTicks'] > 0, (
                case, label, 'insufficient shared cuts', phase['frames'], phase['commonCutTicks'])
        assert control['wounds'], (case, 'missing holstered hits')
        assert not control['contacts'] and not control['sharedClashes'], (case, 'clash while holstered')
        friendly = case == 'ally' or (baseline and case == 'turned')
        # Friendly damage is discounted before sub-hit aggregation.
        assert (control['peakRaw'] <= 5) == friendly, (
            case, 'unexpected raw damage', control['peakRaw'], 'friendly', friendly)
        observed = (guard['contacts'], len(guard['sharedClashes']), len(guard['sharedGuards']))
        assert (not any(observed) if friendly else all(observed)), (
            case, 'expected no guard' if friendly else 'missing guarded exchange',
            'contacts, shared clashes, shared parries', observed, 'wounds', len(guard['wounds']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + arg, type=Path, required=True)
    parser.add_argument('--cases', choices=CASES, nargs='+', default=CASES)
    parser.add_argument('--baseline', action='store_true', help='Expect no turned Jedi clashes before the fix')
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Campaign checks require assertions')
    ensure_test_desktop()
    args.players = 2
    args.results.mkdir(parents=True)
    results = {}
    for case in args.cases:
        result = results[case] = trial(args, case)
        (args.results / 'results.json').write_text(json.dumps(results, indent=2) + '\n')
    verify(results, args.baseline)


if __name__ == '__main__':
    main()
