"""Compare first hits on the train's two matching electric rails."""
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send


def vitality(client):
    # The first shock can be absorbed by shields.
    return sum(map(int, client[2].request('campaignpack').split()[4:6]))


def on_rail(position, side):
    x, y, z = position
    return -320 < x < -72 and abs(y - side) < 34 and 110 < z < 166


def first_shock(party, side):
    guest = party.clients[1]
    initial = vitality(guest)
    send(guest, f'setviewpos -210 {side} 138 180')
    deadline = time.monotonic() + 1.5
    samples = []
    while time.monotonic() < deadline:
        party.pump(.014)
        frame = party.latest[1]
        at = player_origin(frame)
        if not on_rail(at, side) or (samples and samples[-1][0] == frame[1]):
            continue
        lost = initial - vitality(guest)
        samples.append((frame[1], at, lost))
        if lost > 0:
            print('First shock', side, samples, flush=True)
            return lost
    raise AssertionError((side, player_origin(party.latest[1]), samples))


def exercise(args):
    with mission(args, 't1_rail') as server:
        party = Party(server, 2)
        party.skip_to('T1_RAIL_OBJ1')
        host, guest = party.clients
        for client in party.clients:
            send(client, 'notarget')
        party.pump(.4)
        send(host, 'god')
        party.pump(.4)
        # Same guest, same 21 damage, same 500 ms ramp. Only the second
        # volume has another player already standing in it.
        cold = first_shock(party, -190)
        send(guest, 'setviewpos -640 0 138 180')
        send(host, 'setviewpos -185 190 138 0')
        party.pump(.9)
        leader = player_origin(party.latest[0])
        assert on_rail(leader, 190), leader
        assert abs(player_origin(party.latest[1])[1]) < 120
        warm = first_shock(party, 190)
        assert on_rail(player_origin(party.latest[0]), 190)
        print('Rail damage without/with teammate', cold, warm, 'leader', leader, flush=True)
        assert 0 < cold <= 8 and 0 < warm <= 8, (cold, warm)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    exercise(options)
