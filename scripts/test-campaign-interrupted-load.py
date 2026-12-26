"""Leave the server empty during checkpoint restoration, then return together."""
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def exercise(args):
    with mission(args, 'kor1', fixture=lambda mod: arena(mod, 'kor1', []), sv_zombietime=1) as server:
        profiles = {0: ('jedi_hm/default', 'single_1', '4', '1'),
                    1: ('jedi_tf/default', 'single_4', '3', '2')}
        party = Party(server, 2, appearances=profiles)

        def position(n):
            return tuple(map(float, party.latest[n][19].split(',')[:3]))

        def leave():
            n = len(party.clients) - 1
            send(party.clients.pop(), 'disconnect')
            party.frames.pop()
            party.latest.pop(n)
            party.entering.discard(n)

        def rejoin(name):
            n = len(party.clients)
            client = server.join(name, profiles[n])
            assert client[3]['slot'] == n
            client[2].request('watchlife')
            client[2].request('arsenal')
            party.clients.append(client)
            party.frames.append(0)
            party.pump(.65)

        # An ordinary late join lands beside the leader. Save visibly distinct
        # positions so this test cannot pass if the guest misses restoration.
        send(party.clients[1], 'setviewpos 620 160 25 0')
        party.pump(.85)
        saved = [position(i) for i in range(2)]
        assert math.dist(*saved) > 550, saved
        send(party.lead, 'campaign jar_campaign_save 2')
        party.pump(10, 'Campaign checkpoint saved 2, [0-9]+ bytes, 2 players')
        leave()
        party.pump(4, 'ClientDisconnect: 1')
        party.pump(1.3)
        party.offset += len(party.log())
        send(party.lead, 'campaign jar_campaign_load 2')
        party.pump(24, 'ClientBegin: 0')
        party.pump(.55)
        assert 'Campaign checkpoint restored' not in party.log()
        leave()
        # No sockets remain to pump. Let the original four-second return
        # window expire while the dedicated server has no players.
        time.sleep(4.75)
        assert 'ClientDisconnect: 0' in party.log() and 'Campaign checkpoint restored' not in party.log()
        rejoin('OwnerBack')
        rejoin('GuestBack')
        party.pump(8, 'Campaign checkpoint restored 2')
        party.pump(.6)
        actual = [position(i) for i in range(2)]
        messages = re.findall('Campaign checkpoint restored 2.*', party.log())
        print(messages, 'saved', saved, 'restored', actual, flush=True)
        assert messages == ['Campaign checkpoint restored 2, 2 returning, 2 players, leader 0']
        assert all(math.dist(a, b) < 3 for a, b in zip(saved, actual))


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    exercise(options)
