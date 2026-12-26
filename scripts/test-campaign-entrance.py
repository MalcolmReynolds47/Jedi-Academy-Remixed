"""Check that a guest joining or reviving never touches an unused entrance."""
from importlib import import_module
import math

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import arena, mission
from mp_local_lab import arguments
from mp_network_smoke import open_wire_client, player_origin, send, snapshot
from mp_scenario_server import PROTOCOL


def exercise(args):
    danger = (-150, -512, 0, 150, 512, 84)
    with mission(args, 'kor1', fixture=lambda mod: arena(mod, 'kor1', [], hurt_brush=danger)) as server:
        # Move clear before the campaign enables entrance triggers. The guest
        # should only touch the floor beside the waiting player.
        party = import_module('test-campaign-kit-return').Party(server)
        owner = party.join('Owner')
        send(owner, 'setviewpos 800 0 25 0')
        party.advance(.9)
        leader = player_origin(snapshot(owner))
        assert leader[0] > 750 and 'Campaign down' not in party.log(), leader

        # Watch the very first snapshot, including a possible death in the
        # initial physics step before the game moves the guest to the party.
        guest = ('Guest', *open_wire_client(server.stack, server.port, args.build / 'jar_mp_transport_tests.exe',
                                            server.results, PROTOCOL, 'Guest', map_name='kor1'))
        guest[2].request('watchlife')
        send(guest, 'enter')
        party.members[guest[1]] = guest
        first = snapshot(guest)
        party.advance(.65)
        current = snapshot(guest)
        print('Joined', player_origin(first), 'health', first[4], current[4], 'leader', leader, flush=True)
        assert min(int(first[4]), int(current[4])) > 0 and math.dist(player_origin(current), leader) < 100
        assert 'Campaign down' not in party.log()

        send(guest, 'kill')
        party.wait(lambda: 'Campaign down player 1' in party.log(), 5)
        party.advance(.4)
        x, y, z = player_origin(snapshot(guest))
        party.wait(lambda: 'Campaign revived player 1 helper 0' in party.log(), 5, owner, f'use {x} {y} {z}')
        party.advance(.45)
        revived = snapshot(guest)
        print('Revived', player_origin(revived), 'health', revived[4], flush=True)
        assert int(revived[4]) == 50 and math.dist(player_origin(revived), leader) < 100
        assert party.log().count('Campaign down player 1') == 1
        send(guest, 'setviewpos 0 0 25 0')
        party.wait(lambda: party.log().count('Campaign down player 1') == 2, 4)
        print('Confirmed entrance damage on intentional return.')


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    exercise(options)
