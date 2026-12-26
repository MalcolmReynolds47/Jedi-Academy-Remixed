"""Exercise co-op arrival, catch-up and monster release near lethal floors."""
import copy
from importlib import import_module
import math

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def landings(args):
    # With the leader at x=0 facing east, the first choice is x=-48.
    # The guest's feet touch this brush there, but their origin does not.
    strip = (-55, -512, 0, -42, 512, 6)
    with mission(args, 'kor1', fixture=lambda mod: arena(mod, 'kor1', [], hurt_brush=strip)) as server:
        party = Party(server, 1, allow_down=True)
        x, y, z = party.position()
        assert abs(x) < 1 and abs(y) < 256, (x, y, z)
        party.hold(f'look 1024 {y} {z+26}', .25)
        guest = server.join('Guest')
        party.clients.append(guest)
        party.frames.append(0)
        guest[2].request('watchlife')
        guest[2].request('arsenal')

        def check(label):
            party.pump(.85)
            snap = party.latest[1]
            u, v, w = map(float, snap[19].split(',')[:3])
            print(label, 'guest', u, v, w, 'health', snap[4], 'leader', party.position())
            assert int(snap[4]) > 0 and u < strip[0] - 15 and math.dist((x, y), (u, v)) <= 97

        check('Late join')
        send(guest, 'setviewpos 600 0 25 0')
        party.pump(.85)
        assert float(party.latest[1][19].split(',')[0]) >= 590
        send(guest, 'campaign jar_campaign_catchup')
        check('Catch-up')
        # Prove this is a live damage brush by walking across it deliberately.
        party.controller = 1
        party.hold(f'look 1024 {y} {z+26}', .25)
        party.hold('move 127 0 0', .65)
        party.pump(2, 'Campaign down player 1')
        assert int(party.latest[1][4]) <= 0 and int(party.latest[0][4]) > 0
        print('Confirmed damage by stepping into the avoided brush.')


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    landings(options)
    rancor = import_module('test-mp-rancor')
    for case in ('restore', 'blocked'):
        local = copy.copy(options)
        local.results = options.results / case
        rancor.examine(local, 'campaign', 1, case, 40)
