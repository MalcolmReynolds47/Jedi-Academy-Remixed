"""Track rocket trooper flight on two clients at different simulation rates."""
import copy
import json

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def exercise(args, mode, rate, target, kind, *, sustained=False):
    name = 'hoth3' if mode == 'campaign' else SECTION_MAP

    def prepare(mod):
        fields = f'"NPC_type" "{kind}" "NPC_targetname" "pilot" "health" "800"'
        arena(mod, name, [('spawner', fields, 1000, 0)], extra_entities=[
            '{ "classname" "weapon_blaster" "origin" "240 0 32" }'])

    settings = dict(d_npcfreeze=1, sv_fps=rate)
    if mode == 'campaign':
        test = mission(args, name, fixture=prepare, **settings)
    else:
        test = scenario(args.game_data, args.build, args.results, name, prepare=prepare,
                        jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with test as server:
        party = Party(server, 2)
        viewer, other = party.clients[target], party.clients[1-target]
        send(viewer, 'god')
        send(other, 'notarget')
        send(other, 'setviewpos 1400 450 25 180')
        send(viewer, 'setviewpos 240 0 25 0')
        # Disable automatic saber deflections. A reflected burst can
        # interrupt the pilot before the first ascent is complete.
        party.controller = target
        party.command = 'gunshot 5 0 1000 0 50'
        party.pump(1.25)
        assert frame(viewer)[0] == 5, frame(viewer)[:2]
        start = int(party.latest[target][1])
        server.command('set d_npcfreeze 0')
        history, launch = [{}, {}], [{}, {}]
        withdrew = False
        duration = 9200 if sustained else 6300
        while int(party.latest[target][1]) - start <= duration:
            if not sustained and not withdrew and int(party.latest[target][1]) >= start + 3700:
                send(viewer, 'notarget')
                withdrew = True
            party.pump(.017)
            for i, client in enumerate(party.clients):
                state = party.latest[i]
                now = int(state[1]) - start
                for row in frame(client)[2]:
                    if row[0] == 'npc' and row[9] == '58':
                        history[i][now] = [*map(float, row[5:8]), int(row[14]), *map(int, row[12:14])]
                    elif row[0] == 'missile':
                        launch[i].setdefault(row[8], [now, *map(float, row[5:8])])
        (server.results / 'jetpack.json').write_text(json.dumps([history, launch]) + '\n')
        peaks = []
        for log, shots in zip(history, launch):
            active = [t for t, p in log.items() if p[3] & 2048]
            assert active and min(active) < 900
            flight = [p for t, p in log.items() if 300 < t < 3400]
            rise = max(p[2] for p in flight) - 24
            lateral = max(p[1] for p in flight) - min(p[1] for p in flight)
            print(mode, rate, kind, len(log), 'shots', len(shots), 'rise', round(rise),
                  'sweep', round(lateral), 'final height', round(log[max(log)][2]), flush=True)
            assert len(log) >= 80 and shots and max(active) - min(active) >= 2700
            assert 155 < rise < 220 and lateral > 64
            if sustained:
                # A recruit needs a recharge. Officers continue to fly while
                # the target is visible. Check the actual drops to the floor.
                late = [p for t, p in log.items() if t > 3200]
                idle = [p for p in late if not p[3] & 2048 and p[2] < 26]
                assert late and bool(idle) == (kind == 'rockettrooper2')
                assert max(abs(p[1]) for p in late) < 750
            else:
                assert max(active) < 5300 and abs(log[max(log)][2] - 24) < 2
            peaks.append(rise)
        assert abs(peaks[0] - peaks[1]) < 5
        return peaks[0]


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    heights = []
    for game, tick, slot in (('sandbox', 20, 1), ('campaign', 40, 1), ('ffa', 60, 0), ('campaign', 30, 0)):
        run = copy.copy(options)
        run.results = options.results / f'{game}-{tick}'
        heights.append(exercise(run, game, tick, slot, 'rockettrooper2officer'))
    assert max(heights) - min(heights) < 25, heights
    for npc in ('rockettrooper2', 'rockettrooper2officer'):
        run = copy.copy(options)
        run.results = options.results / npc
        exercise(run, 'campaign', 40, 1, npc, sustained=True)
