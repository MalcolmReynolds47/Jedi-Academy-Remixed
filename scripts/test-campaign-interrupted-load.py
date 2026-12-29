"""Leave the server empty during checkpoint restoration, then return together."""
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def inventory(client):
    tag, *counts = client[2].request('campaignammo').split()
    assert tag == 'campaignammo'
    ammo = {name: int(value) for name, value in (field.split('=') for field in counts)}
    assert set(ammo) == {'blaster', 'powercell', 'metal_bolts', 'rockets', 'emplaced',
                         'thermal', 'tripmine', 'detpack'}
    pack = tuple(map(int, client[2].request('campaignpack').split()[1:]))
    assert pack[:3] == (ammo['blaster'], ammo['powercell'], ammo['thermal'])
    return ammo, pack[3:]


def exercise(args):
    def setup(mod):
        arena(mod, 'kor1', [], extra_entities=[
            '{ "classname" "ammo_metallic_bolts" "origin" "388 160 48" }',
            '{ "classname" "ammo_rockets" "origin" "412 160 48" }',
        ])

    with mission(args, 'kor1', fixture=setup, sv_zombietime=1) as server:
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

        # Only the guest collects the ammo. Save away from the pickups so
        # touching them on return cannot conceal a lost inventory.
        initial = [inventory(c) for c in party.clients]
        send(party.clients[1], 'setviewpos 400 160 25 0')
        party.pump(.6)
        send(party.clients[1], 'setviewpos 620 160 25 0')
        party.pump(.85)
        saved = [position(i) for i in range(2)]
        assert math.dist(*saved) > 550, saved
        gear = [inventory(c) for c in party.clients]
        assert gear[0] == initial[0]
        for kind in ('metal_bolts', 'rockets'):
            assert gear[1][0][kind] > initial[1][0][kind], (kind, initial, gear)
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
        restored = [inventory(c) for c in party.clients]
        assert restored == gear, (gear, restored)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    exercise(options)
