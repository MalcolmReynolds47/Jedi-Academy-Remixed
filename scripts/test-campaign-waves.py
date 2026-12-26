"""Exercise the optional enemy shuffle with two UDP clients on retail T3 Rift."""
import argparse
import json
import math
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_network_smoke import player_origin, send


# Independent expectations for the unmodified BSP and stock NPC files. In
# particular, the dialogue pair (9, 536), the talk counter (328, 335) and
# the three guards who gate the objective (261, 394, 424) must never roll.
ELIGIBLE = {73, 275, 289, 294, 301, 309, 310, 317, 318, 324, 326, 340, 341,
            342, 344, 346, 347, 348, 486, 488, 495, 535, 711}
# Each case names the entry mercenary and the bowcaster guard in squad1.
CASES = {
    'fixed': ('8:42:0', 'human_merc_rep', 'impcommander'),
    'other': ('8:43:0', 'human_merc', 'human_merc_flc'),
    'placement': ('8:42:1', 'human_merc_bow', 'human_merc_flc'),
    'default': (None, 'human_merc', 'human_merc_bow'),
}
# NPC class and primary weapon from the stock definitions.
LOADOUTS = {'human_merc': (44, 5), 'human_merc_rep': (44, 8), 'human_merc_bow': (44, 7),
            'human_merc_flc': (44, 10), 'human_merc_cnc': (44, 15), 'impcommander': (14, 5)}
ANCHORS = {535: (2254, 6021, 2928), 9: (1144, 6140, 2328), 536: (1056, 6220, 2328),
           294: (464, 1712, -344)}
OBJECTIVE = 'Campaign event SET_OBJECTIVE_SHOW T3_RIFT_OBJ'


def decisions(log, case):
    rules, entry, guard = CASES[case]
    rows = re.findall(r'Campaign enemy map t3_rift ordinal (\d+) source (\w+) choice (\w+)', log)
    if not rules:
        assert 'Campaign enemy ' not in log and 'Campaign randomizer flags' not in log
        return {}
    assert 'Campaign enemy catalog admitted 45/45' in log
    by_id = {int(n): (source, choice) for n, source, choice in rows}
    assert set(by_id) == ELIGIBLE and len(rows) == len(ELIGIBLE), rows
    assert by_id[535] == ('human_merc', entry) and by_id[294] == ('human_merc_bow', guard), rows
    choices = {choice for source, choice in by_id.values() if source == 'human_merc'}
    if case == 'placement':
        assert len(choices) > 1, choices
    else:
        for source, choice in by_id.values():
            assert all(c == choice for s, c in by_id.values() if s == source), rows
    return by_id


def check_rules(party, rules):
    rows = [client[2].request('campaignrules').split() for client in party.clients]
    for tag, actual, items in rows:
        assert tag == 'campaignrules' and actual == (rules or '-'), rows
        assert '1' in items and set(items) <= {'0', '1'}, rows
    assert rows[0] == rows[-1], rows
    return rows[0][2]


def nearby(ordinal, origin):
    x, y, z = ANCHORS[ordinal]
    return math.dist(origin[:2], (x, y)) < 32 and abs(origin[2] - z) < 56


def server_actors(party):
    report = party.server.command('jar_squad')
    rows = re.findall(r'NPC (\d+) target -?\d+ action \w+ squad \d+ rank \d+ '
                      r'health \d+/\d+ weapon (\d+) origin (-?\d+) (-?\d+) (-?\d+)', report)
    assert rows, report
    return {int(n): (int(weapon), tuple(map(int, xyz))) for n, weapon, *xyz in rows}


def observe(party, label, expected):
    # Require new snapshots on both sockets. Cached arsenal rows from the
    # previous gamestate are not evidence of a restored or restarted actor.
    last = party.frames.copy()
    party.pump(.65)
    assert all(a > b for a, b in zip(party.frames, last)), (last, party.frames)
    actors = server_actors(party)
    views = [frame(client)[2] for client in party.clients]
    evidence = {}
    for ordinal, kind in expected.items():
        matches = [n for n, (_, xyz) in actors.items() if nearby(ordinal, xyz)]
        assert len(matches) == 1, (label, ordinal, matches, actors)
        entity = matches[0]
        weapon, origin = actors[entity]
        npc_class, primary = LOADOUTS[kind]
        assert weapon == primary, (label, ordinal, kind, weapon)
        peers = []
        for view in views:
            rows = [r for r in view if r[0] == 'npc' and int(r[1]) == entity and not int(r[14]) & (2 | 256)]
            assert len(rows) == 1, (label, ordinal, entity, [r for r in view if r[0] == 'npc'])
            row = rows[0]
            assert (int(row[9]), int(row[2])) == (npc_class, primary), (label, ordinal, row)
            assert math.dist(tuple(map(float, row[5:8])), origin) < 4, (label, ordinal, origin, row)
            peers.append(dict(entity=entity, model=int(row[4]), team=int(row[8]),
                              npcClass=int(row[9]), weapon=int(row[2])))
        assert peers[0] == peers[-1], (label, ordinal, peers)
        evidence[ordinal] = dict(template=kind, serverOrigin=origin, serverWeapon=weapon, peers=peers)
    return dict(label=label, actors=evidence, frames=party.frames.copy(),
                positions=[player_origin(party.latest[n]) for n in range(len(views))])


def encounter(party, entry, guard, samples, stage):
    # Use the retail trigger itself. There should be no live squad1 guard
    # after mission entry until a player crosses the trigger.
    assert not any(nearby(294, xyz) for _, xyz in server_actors(party).values()), stage
    for n, client in enumerate(party.clients):
        send(client, f'setviewpos {912 + n*72} 6016 2336 90')
    samples.append(observe(party, stage + '-dialogue', {9: 'human_merc', 536: 'human_merc_cnc'}))
    for n, client in enumerate(party.clients):
        send(client, f'setviewpos {2200 + n*112} 6232 2912 270')
    samples.append(observe(party, stage + '-entry', {535: entry}))
    send(party.clients[1], 'setviewpos 1312 3450 994 180')
    party.pump(1.2)
    for n, client in enumerate(party.clients):
        send(client, f'setviewpos 236 {1680 + n*64} -338 0')
    samples.append(observe(party, stage + '-wave', {294: guard}))


def run(args, case):
    rules, entry, guard = CASES[case]
    # Freeze NPC decisions to keep the BSP anchors valid. Keep devmap
    # positioning available after the campaign queues a normal map command.
    with mission(args, 't3_rift', remix=rules, jar_campaignRandom='8:999:1',
                 d_npcfreeze=1, jar_hostCheats=1) as server:
        p = Party(server, 1)
        p.pump(90, OBJECTIVE + '1')
        rolled = decisions(p.log(), case)
        items = check_rules(p, rules)
        send(p.lead, 'setviewpos 2200 6232 2912 270')
        samples = [observe(p, 'solo', {535: entry})]
        server.command('set jar_campaignRandom 8:101:0')
        guest = server.join('Guest')
        guest[2].request('watchlife')
        guest[2].request('arsenal')
        p.clients.append(guest)
        p.frames.append(0)
        p.pump(.8)
        assert check_rules(p, rules) == items
        encounter(p, entry, guard, samples, 'joined')
        assert decisions(p.log(), case) == rolled
        assert samples[0]['actors'][535]['peers'][0] == samples[2]['actors'][535]['peers'][0]
        if case == 'fixed':
            p.offset += len(p.log())
            send(p.lead, 'campaign jar_campaign_save 2')
            p.pump(12, r'Campaign checkpoint saved 2, \d+ bytes, 2 players')
            p.pump(.35)
            directory = server.mod / 'campaign'
            manual = {path: path.read_bytes() for path in directory.glob('slot-2*')}
            assert len(manual) == 4
            p.offset += len(p.log())
            send(p.lead, 'campaign jar_campaign_load 2')
            p.pump(35, 'Campaign checkpoint restored 2, 2 returning, 2 players')
            p.pump(.8)
            assert decisions(p.log(), case) == rolled
            assert check_rules(p, rules) == items
            # No teleport here. Both saved bodies must return beside the
            # already activated wave, with exactly one guard at its anchor.
            samples.append(observe(p, 'restored-wave', {294: guard}))
            assert all(math.dist(a, b) < 8 for a, b in zip(samples[-2]['positions'], samples[-1]['positions']))
            p.offset += len(p.log())
            send(p.lead, 'campaign jar_campaign_restart')
            p.pump(10, 'Campaign restarting t3_rift from mission entry')
            p.pump(35, 'Campaign ready t3_rift, 2 places')
            p.pump(90, OBJECTIVE + '1')
            p.pump(.8)
            assert decisions(p.log(), case) == rolled
            assert check_rules(p, rules) == items
            encounter(p, entry, guard, samples, 'restart')
            assert all(path.read_bytes() == data for path, data in manual.items())
            # Follow the mission's own objective transition and confirm
            # that the trigger for the protected boss encounter still fires.
            send(p.lead, 'setviewpos 2412 -2176 -2712 90')
            p.pump(1.5)
            for n, client in enumerate(p.clients):
                send(client, f'setviewpos {2400 + n*55} -352 -2150 90')
            p.pump(10, OBJECTIVE + '2')
        return dict(rules=rules, rolls=rolled, samples=samples, frames=p.frames)


def main():
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', nargs='+', choices=CASES, default=list(CASES))
    args = parser.parse_args()
    args.players = 2
    root = args.results
    root.mkdir(parents=True)
    results = {}
    for case in args.case:
        args.results = root / case
        result = results[case] = run(args, case)
        (root / 'results.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf-8')
        print(case, len(result['rolls']), 'decisions', len(result['samples']), 'encounters',
              result['frames'], 'snapshots', flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
