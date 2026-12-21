"""Exercise mixed-rank troop movement, blocked lanes and timed shoves with two clients."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def exercise(args, mode, case, rate, target):
    name = 'hoth3' if mode == 'campaign' else SECTION_MAP

    def prepare(mod):
        positions = [(900, 0)]
        if case == 'line':
            positions = [(900, 100), (900, 0), (900, -100)]
        elif case in ('open', 'wall'):
            positions = [(850, 0), (1290, 50)]
        actors = []
        for slot, (x, y) in enumerate(positions):
            kind = 'hazardtrooperofficer' if slot == 1 else 'hazardtrooper'
            fields = f'"NPC_type" "{kind}" "NPC_targetname" "guard{slot}"'
            actors.append(('spawner', fields, x, y))
        arena(mod, name, actors, wall=case == 'wall')

    settings = dict(d_npcfreeze=1, sv_fps=rate)
    if mode == 'campaign':
        test = mission(args, name, fixture=prepare, **settings)
    else:
        test = scenario(args.game_data, args.build, args.results, name, prepare=prepare,
                        jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with test as server:
        party = Party(server, 2, allow_down=True)
        viewer, other = party.clients[target], party.clients[1-target]
        send(other, 'notarget')
        send(other, 'setviewpos 1800 500 25 180')
        close = case in ('shove', 'miss')
        if not close:
            send(viewer, 'god')
        if case in ('open', 'wall'):
            send(viewer, 'setviewpos 640 510 25 0')
        elif case == 'line':
            send(viewer, 'setviewpos 180 0 25 0')
        else:
            send(viewer, 'setviewpos 850 0 25 0')
        party.pump(.8)
        state = party.latest[target]
        start = int(state[1])
        before = tuple(map(float, state[19].split(',')[:3]))
        server.command('set d_npcfreeze 0')
        print(mode, case, rate, target, before, flush=True)
        history, reports = [], []
        swung = False
        witnesses = []
        duration = 2100 if close else 6200 if case == 'line' else 3100
        while True:
            party.pump(.022)
            now = int(party.latest[target][1]) - start
            position = tuple(map(float, party.latest[target][19].split(',')[:3]))
            actors = {int(n[1]): list(map(float, (n[5], n[6], n[12], n[13], n[2])))
                      for n in frame(viewer)[2] if n[0] == 'npc' and n[9] == '57'}
            history.append((now, position, actors))
            if close and any(n[0] == 'npc' and n[9] == '57' and n[12:14] == ['122', '122']
                             for n in frame(other)[2]):
                witnesses.append(now)
            if case == 'miss' and not swung and any(a[2] == 122 for a in actors.values()):
                send(viewer, 'setviewpos 590 0 25 0')
                swung = True
            if now >= 800 and (not reports or now - reports[-1][0] >= 900):
                reports.append((now, server.command('jar_squad')))
            if now > duration:
                break

        (server.results / 'troop.json').write_text(json.dumps([history, reports, witnesses]) + '\n')
        if close:
            swings = [t for t, pos, rows in history if any(a[2:4] == [122, 122] for a in rows.values())]
            assert swings and witnesses, (swings, witnesses)
            assert abs(swings[0] - witnesses[0]) <= 220 and swings[-1] - swings[0] >= 500
            if case == 'shove':
                contact = [t for t, p, _ in history if before[0] - p[0] > 10]
                assert contact and 70 <= contact[0] - swings[0] <= 530, (swings[:3], contact[:3])
                assert before[0] - min(p[0] for t, p, _ in history) > 70
                print('Both clients saw the swing. Contact after', contact[0] - swings[0], 'ms', flush=True)
            else:
                escaped = [p[0] for t, p, _ in history if swings[0] + 440 < t < swings[0] + 900]
                assert escaped and min(escaped) > 645 and max(escaped) < 720, escaped
                print('Out of reach', round(min(escaped)), round(max(escaped)), flush=True)
            return

        teams = [re.findall(r'NPC (\d+) target (\d+) action \w+ squad (\d+) rank (\d+)', text)
                 for _, text in reports]
        size = 3 if case == 'line' else 1 if case == 'wall' else 2
        assert len(teams) >= 2, teams
        for group in teams[:2]:
            assert len(group) == (3 if case == 'line' else 2), teams
            assert all(int(n) == target and int(count) == size for _, n, count, _ in group), teams
        print('Teams', teams[:2], flush=True)
        if case == 'line':
            first, last = history[0][2], history[-1][2]
            leader, = [unit for unit, values in first.items() if values[4] == 10]
            assert (str(leader), str(target), '3', '0') in teams[1], teams
            x, y = last[leader][:2]
            print('Formation', {k: [round(n) for n in v] for k, v in last.items()}, flush=True)
            assert 685 < x < 805 and abs(y) < 18
            for unit in first:
                if unit != leader:
                    assert first[unit][1] * last[unit][1] > 0
                    assert 25 < abs(last[unit][1]) < 90 and 22 < last[unit][0] - x < 130
                assert any(a[unit][2] == 1543 for t, _, a in history if unit in a)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game, trial_name, tick, slot in (
            ('campaign', 'line', 40, 1), ('ffa', 'shove', 60, 1), ('sandbox', 'miss', 20, 0),
            ('campaign', 'open', 40, 0), ('campaign', 'wall', 40, 0)):
        run = copy.copy(options)
        run.results = options.results / f'{game}-{trial_name}-{tick}'
        exercise(run, game, trial_name, tick, slot)
