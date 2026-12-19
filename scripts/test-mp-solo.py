"""Exercise a private local world, reopen as a shared session and compare clients."""
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_local_lab import arguments, clock, laboratory, server_status
from mp_network_smoke import SECTION_MAP, player_origin, section_map_data, send, snapshot
from mp_scenario_server import scenario
from mp_world_smoke import decode


def starts(args, name):
    def coincident(mod):
        (mod/'maps').mkdir()
        body = section_map_data().replace(b'"0 -128 32"', b'"0  128 32"')
        (mod/'maps'/f'{SECTION_MAP}.bsp').write_bytes(body)
    folder = args.results/'starts'/name
    build = args.build or args.package
    with scenario(args.game_data, build, folder, name, coincident if name == SECTION_MAP else None) as server:
        party = [server.join('Player'+str(i)) for i in range(4)]
        now = int(snapshot(party[-1])[1])
        points = []
        for client in party:
            send(client, 'prime')
            state = snapshot(client, lambda s: int(s[1]) > now+200)
            assert int(state[4]) > 0, state[4]
            points.append(player_origin(state))
        for i, a in enumerate(points):
            assert all(math.dist(a, b) >= 30 for b in points[:i]), points
    assert 'MOD_TELEFRAG' not in (folder/'qconsole.log').read_text(errors='ignore')
    return points


def query(player, *commands):
    start = len(player.text())
    player.do(*commands)
    return re.sub(r'\^[0-9]', '', player.text()[start:])


def settings(player, **values):
    log = query(player, *values)
    for name, value in values.items():
        assert f'Cvar {name} = "{value}"' in log, (name, value, log)


def prop_count(player, number):
    end = clock()+10
    while clock() < end:
        result = query(player, 'cmd jar_setting show', 'wait 16')
        counts = re.findall(r' : jarstats \d+ (\d+) ', result)
        if counts and int(counts[-1]) == number:
            return
    raise AssertionError((player.name, number, result[-500:]))


def run(args):
    ensure_test_desktop()
    with laboratory(args) as test:
        result = {}
        solo = test.client('Control', 'jar_solo mp/ffa3 shared 120', test.port, settings=(
            'set developer 1', 'set jar_playerTools 0', 'set jar_hostCheats 0',
            'set jar_sharedEditing 0', 'set jar_worldEditing 0'))
        settings(solo, sv_maxclients=1, sv_jarSolo=1, jar_sandbox=1,
                 jar_playerTools=1, jar_hostCheats=1, jar_sharedEditing=1, sv_cheats=1)
        for _ in range(3):
            assert server_status(test.port) == ({}, [])
        result['private'] = True
        solo.do('centerview', '+lookdown', 'wait 18', '-lookdown', 'cmd jar_spawn 22609847')
        prop_count(solo, 1)
        solo.do('jar_world_save_now', 'writeconfig private', 'wait 15')
        saved = (solo.profile/'private.cfg').read_text(errors='ignore')
        for name in ('jar_playerTools', 'jar_sharedEditing', 'jar_worldEditing'):
            assert f'seta {name} "0"' in saved, name
        folder = solo.profile/'jar/worlds'
        data = [decode(p) for p in folder.glob('auto_*_shared.*.jrw')]
        assert any([row[0] for row in d['nodes']] == [22609847] for d in data), data
        result['saved'] = len(data)
        solo.do('killserver', 'wait 25')
        settings(solo, sv_maxclients=4, sv_jarSolo=0, jar_playerTools=0, jar_sharedEditing=0,
                 jar_worldEditing=0, jar_hostCheats=0, jar_worldAutoSave=0)
        result['host_settings_restored'] = True
        solo.do('set jar_worldSuffix shared', 'set jar_worldAutoSave 120',
                'set jar_worldAutoLoad 1', 'map mp/ffa3', 'wait 60')
        solo.wait('1 objects, 0 attachments as server-owned')
        profile, users = server_status(test.port)
        assert profile.get('mapname') == 'mp/ffa3' and users == ['Control'], (users, profile)
        guest = test.client('Guest', f'connect 127.0.0.1:{test.port}', settings=('set developer 1',))
        for player in (solo, guest):
            prop_count(player, 1)
        result['shared_scene'] = True
        guest.do('say scene_reopened')
        solo.wait('scene_reopened')
        guest.close()
        solo.close()
        if args.build:
            result['starts'] = {name: starts(args, name) for name in ('yavin1', SECTION_MAP)}
        (test.results/'result.json').write_text(json.dumps(result, indent=2)+'\n')
        print(result)


if __name__ == '__main__':
    run(arguments())
