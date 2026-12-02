"""Compare the new multiplayer Toolgun actions in recordings from both players."""
import time

from mp_listen_platforms import listen_players, place
from mp_listen_prop_grip import frames, write_grip_scene


def exercise_play_tools(mod, profile, run, stack, player, free_port):
    host, guest = listen_players(mod, profile, run, stack, player, free_port)
    worlds = host.profile / 'jar/worlds'
    host.do('jar_world_clear', 'jar_world_save seed')
    write_grip_scene(worlds, loose=True)
    for shooter, observer in ((host, guest), (guest, host)):
        place(observer, -1050, -1150 if observer is host else -1340, 48, 55)
        for mode in ('sling', 'repel', 'pull'):
            host.do('jar_world_clear')
            place(shooter, -750, -490 if mode == 'sling' else -555, 48, 0)
            shooter.do('centerview', 'cl_pitchspeed 85', 'cl_yawspeed 100',
                       'cmd jar_tool 15' if mode == 'sling' else 'cmd jar_tool 16')
            host.do('jar_world_load grip')
            time.sleep(.75)
            if mode == 'sling':
                offset = len(shooter.text())
                shooter.do('+attack', 'wait 4', '-attack')
                time.sleep(.4)
                assert 'Body marked' in shooter.text()[offset:], shooter.name
                shooter.do('+left', 'wait 19', '-left')
            shooter.do('+lookdown', 'wait 10' if mode == 'sling' else 'wait 25', '-lookdown')
            label = shooter.name.lower() + mode
            for client in (shooter, observer):
                client.record(label)
            time.sleep(.45)
            button = 'altattack' if mode == 'pull' else 'attack'
            shooter.do('+' + button, 'wait 4', '-' + button)
            time.sleep(1)
            for client in (shooter, observer):
                client.do('stoprecord')
    return dict(map='gm_flatgrass', shooters=['Host', 'Late'])


def compare_play_tools(reader, run):
    result = {}
    for name in ('host', 'late'):
        for mode in ('sling', 'repel', 'pull'):
            label = name + mode
            host, guest = [frames(reader, next(run.glob(f'{client}-{label}.dm_*')))
                           for client in ('Host', 'Late')]
            common = sorted(host.keys() & guest.keys())
            assert len(common) >= 10, label
            positions = []
            for t in common:
                first, second = host[t][4], guest[t][4]
                assert first == second and len(first) == 1, (label, t, first, second)
                positions.append(next(iter(first.values()))[:3])
            x, y, z = positions[0]
            if mode == 'sling':
                assert max(p[2]-z for p in positions) > 15, (label, positions)
                assert max(abs(p[1]-y) for p in positions) > 35, (label, positions)
            else:
                sign = -1 if mode == 'pull' else 1
                assert max(sign*(p[1]-y) for p in positions) > 12, (label, positions)
            result[label] = dict(shared_snapshots=len(common), initial=positions[0],
                                 final=positions[-1], peak_z=max(p[2] for p in positions))
    return result
