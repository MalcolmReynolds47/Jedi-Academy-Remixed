"""Check player and observer teleport flags on regroup and rescue."""
import math

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send


def flags(party, slot):
    # The same slot arrives as player state for its owner and entity state
    # for the observer. A missing entity is a separate result (-1).
    return tuple(int(c[2].request(f'teleportstate {slot}').split()[1]) for c in party.clients)


def exercise(args):
    # One visibility cluster keeps both players in each other's snapshots.
    with mission(args, 'kor1', fixture=lambda mod: arena(mod, 'kor1', [])) as server:
        party = Party(server, 2, allow_down=True)
        party.pump(.6)
        send(party.clients[1], 'setviewpos -1800 0 25 180')
        party.pump(.7)
        assert math.dist(player_origin(party.latest[0]), player_origin(party.latest[1])) > 1500
        results = []
        for slot in (1, 0):
            send(party.clients[slot], 'kill')
            party.pump(5, f'Campaign down player {slot}')
            party.pump(.35)
            assert int(party.latest[slot][4]) <= 0
            old = player_origin(party.latest[slot])
            before = flags(party, slot)
            if slot == 1:
                party.pump(23, 'Campaign regrouped player 1 helper -1')
            else:
                party.controller = 1
                party.hold('use ' + ' '.join(map(str, old)), 1.7)
                party.pump(3, 'Campaign revived player 0 helper 1')
            party.pump(.4)
            assert int(party.latest[slot][4]) == (25 if slot else 50)
            new = player_origin(party.latest[slot])
            assert math.dist(new, player_origin(party.latest[1-slot])) < 112
            if slot:
                assert math.dist(old, new) > 1500
            after = flags(party, slot)
            print('Recovery', slot, old, new, 'host/guest bits', before, after, flush=True)
            results.append((before, after))
        for before, after in results:
            assert before in ((0, 0), (1, 1)), results
            assert after == tuple(1 - bit for bit in before), results


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    exercise(options)
