"""Check wind-up, steering and loss of the target on two network clients."""
import copy
import json
import math

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def exercise(args, mode, rate, target):
    name = 'hoth3' if mode == 'campaign' else SECTION_MAP

    def prepare(mod):
        fields = '"NPC_type" "rockettrooper2" "NPC_targetname" "pilot" "health" "800"'
        arena(mod, name, [('spawner', fields.replace('pilot', f'pilot{i}'), 1290, 265 * i) for i in range(-3, 4)], extra_entities=[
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
        held = [{}, {}]
        completed = [{}, {}]
        tracks = [{}, {}]
        events = []
        withdrawn = resumed = None
        while int(party.latest[target][1]) - start < 58000:
            party.pump(.016)
            for i, client in enumerate(party.clients):
                now = int(party.latest[i][1]) - start
                active = set()
                for row in frame(client)[2]:
                    if row[0] == 'npc' and row[9] == '58' and int(row[14]) & 1024:
                        active.add(row[1])
                        held[i].setdefault(row[1], now)
                    elif row[0] == 'missile' and row[2] == '11' and row[12] == '1':
                        if withdrawn and not resumed:
                            raise AssertionError(('fired after cancellation', withdrawn, now))
                        if resumed and now >= resumed:
                            speed = math.hypot(*map(float, row[9:12]))
                            assert 440 < speed < 460, speed
                            # A seeking missile has a new trajectory every 100 ms.
                            tracks[i].setdefault(row[1], set()).add(int(row[8]))
                for slot in set(held[i]) - active:
                    begin = held[i].pop(slot)
                    events.append((i, slot, begin, now))
                    if resumed and begin >= resumed and now - begin >= 850:
                        assert now - begin <= 3250, (slot, begin, now)
                        completed[i][slot] = now - begin

            now = int(party.latest[target][1]) - start
            if withdrawn is None:
                # Never let the first guided launch finish. The second
                # player has been hidden from the outset.
                if any(now - t >= 200 for t in held[target].values()):
                    send(viewer, 'notarget')
                    withdrawn = now
            elif resumed is None:
                if now - withdrawn > 550:
                    assert not any(held), held
                if now - withdrawn > 3100:
                    send(viewer, 'setviewpos 240 0 25 0')
                    send(viewer, 'notarget')
                    resumed = now
            elif (set(completed[0]) & set(completed[1]) and
                  any(len(tracks[0][m] & tracks[1][m]) >= 3 for m in tracks[0].keys() & tracks[1].keys())):
                break
        (server.results / 'guidance.json').write_text(json.dumps(
            [withdrawn, resumed, events, completed, tracks], default=sorted) + '\n')
        print(mode, rate, 'withdrew', withdrawn, 'resumed', resumed, 'held ms', completed,
              'course updates', [sum(map(len, group.values())) for group in tracks], flush=True)
        assert withdrawn and resumed and set(completed[0]) & set(completed[1])
        assert any(len(tracks[0][m] & tracks[1][m]) >= 3 for m in tracks[0].keys() & tracks[1].keys())


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game, tick, slot in (('campaign', 40, 0), ('sandbox', 20, 1), ('ffa', 60, 0)):
        run = copy.copy(options)
        run.results = options.results / game
        exercise(run, game, tick, slot)
