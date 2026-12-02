"""Exercise the Phase Warden's line-of-sight rule with two independent player views."""
import math
from mp_network_smoke import aim, player_origin, position_wire_client, send, snapshot
from mp_world_smoke import decode


def actor(frame):
    if frame[43] != '-':
        visible = [row.split(',') for row in frame[43].split(';') if not int(row.split(',')[1]) & (1 << 8)]
        if len(visible) == 1:
            number, _, *origin = visible[0]
            return int(number), tuple(map(float, origin))
    return None


def look(client, target, away=False):
    frame = snapshot(client)
    eye = player_origin(frame)
    yaw = math.degrees(math.atan2(target[1] - eye[1], target[0] - eye[0])) + (180 if away else 0)
    yaw_change = round((yaw - float(frame[8]) + 180) % 360 - 180)
    return aim(client[1], client[2], yaw_change, pitch=0)


def check_phase_warden(clients, save, join_late):
    owner, lookout = clients
    rcon, directory = save
    position_wire_client(*lookout[1:3], (0, -320, 24), 90, 5)
    position_wire_client(*owner[1:3], (0, 0, 24), 0, 5)
    aim(*owner[1:3], 0, pitch=15)
    send(owner, 'spawn 3013')
    spawned = snapshot(owner, lambda f: f[42] == '1' and actor(f))
    number, start = actor(spawned)
    snapshot(lookout, lambda f: actor(f) and actor(f)[0] == number)
    look(owner, start)
    look(lookout, start)
    assert '1 objects' in rcon('jar_world_save warden')
    journal = decode(directory / 'warden.0.jrw')
    assert [node[0] for node in journal['nodes']] == [3013]

    # A second watcher must independently hold the lock after the spawner turns away.
    look(owner, start, away=True)
    first = snapshot(lookout)
    settled = snapshot(lookout, lambda f: int(f[1]) >= int(first[1]) + 800)
    locked = actor(settled)[1]
    assert math.dist(actor(first)[1], locked) < 2, (actor(first), locked)
    rcon('jar_world_clear')
    snapshot(lookout, lambda f: not actor(f))
    assert 'Loaded warden' in rcon('jar_world_load warden')
    restored = snapshot(lookout, lambda f: actor(f) and math.dist(actor(f)[1], locked) < 8)
    look(lookout, actor(restored)[1], away=True)
    advanced = snapshot(owner, lambda f: actor(f) and math.dist(actor(f)[1], locked) > 40)
    before = int(advanced[4])
    hurt = snapshot(owner, lambda f: int(f[4]) <= before - 8)
    look(lookout, actor(hurt)[1])
    calm = snapshot(owner, lambda f: int(f[1]) >= int(hurt[1]) + 500)
    end = snapshot(owner, lambda f: int(f[1]) >= int(calm[1]) + 1000)
    # Initial overhealth decays by one per second even without attacks.
    assert 0 <= int(calm[4]) - int(end[4]) <= 1 and math.dist(actor(calm)[1], actor(end)[1]) < 2, (
        int(hurt[1]), int(calm[1]), int(end[1]), calm[4], end[4], actor(hurt), actor(calm), actor(end))
    late = join_late()
    visible = snapshot(late, lambda f: actor(f) and actor(f)[0] == actor(end)[0])
    return dict(menu_id=3013, both_observed_entity=number, restored_entity=actor(end)[0],
                late_observed_entity=actor(visible)[0], saved_and_restored=True,
                watched_drift=math.dist(actor(first)[1], locked),
                unwatched_advance=math.dist(actor(advanced)[1], locked), health_before=before,
                health_after=int(hurt[4]), stopped_by_second_player=True)
