"""Compare the same multiplayer runs before and after firing gel onto the floor."""
import math

from mp_network_smoke import player_origin, position, send, snapshot, step


def patches(frame):
    result = {}
    if frame[47] != '-':
        for record in frame[47].split(';'):
            entity, kind, serial, x, y, z, nx, ny, nz = record.split(',')
            result[int(entity)] = dict(kind=int(kind), serial=int(serial),
                                       center=list(map(float, (x, y, z))),
                                       normal=list(map(float, (nx, ny, nz))))
    return result


def paint(client, trigger, target, previous):
    coordinates = ' '.join(map(str, target))
    frame = step(client, snapshot(client), f'toolshot 0 {coordinates}')
    for _ in range(48):
        frame = step(client, frame, f'toolshot {trigger} {coordinates}')
        current = patches(frame)
        created = current.keys() - previous.keys()
        if created:
            assert len(created) == 1 and all(current[k] == v for k, v in previous.items()), current
            patch = current[created.pop()]
            assert patch['kind'] == (72 if trigger == 1 else 73)
            assert patch['serial'] > max((p['serial'] for p in previous.values()), default=0)
            assert math.dist(patch['center'], target) < 10 and math.dist(patch['normal'], (0, 0, 1)) < .02, patch
            step(client, frame, f'toolshot 0 {coordinates}')
            return current
    raise AssertionError(('no new gel after firing', trigger, target, patches(frame)))


def fall(client, point, height):
    # setviewpos adds one unit of height and 400 units/sec of horizontal speed.
    # Aim the natural 800 units/sec² fall at the center of the same patch each time.
    step(client, snapshot(client), 'move 0 0 0')
    flight_time = math.sqrt(2 * (height + 1 - 24) / 800)
    frame = position(client, (point[0] - 400 * flight_time, point[1], height))
    minimum = 0
    for _ in range(math.ceil(flight_time / .025) + 15):
        health_before = int(frame[4])
        frame = step(client, frame, 'move 0 0 0 25')
        vz = float(frame[26])
        minimum = min(vz, minimum)
        if minimum < -100 and vz >= 0:
            impact = player_origin(frame)
            assert math.dist(impact[:2], point[:2]) < 32, (impact, point)
            for _ in range(6):
                frame = step(client, frame, 'move 0 0 0 25')
            return dict(incoming=minimum, outgoing=vz, impact=impact, height_after=player_origin(frame)[2],
                        health_before=health_before, health_after=int(frame[4]))
    raise AssertionError(('no landing', minimum, player_origin(frame)))


def speed(frame):
    return math.hypot(*map(float, frame[48].split(',')))


def run_forward(client):
    # Stop the standard teleport push before collecting the matched runs.
    step(client, snapshot(client), 'move 0 0 0')
    frame = position(client, (-680, 400, 24))
    for _ in range(70):
        frame = step(client, frame, 'move 0 0 0 25')
        if speed(frame) < .1 and float(frame[26]) == 0:
            break
    else:
        raise AssertionError(('runner did not settle', player_origin(frame), speed(frame)))
    start = player_origin(frame)
    start_time = int(frame[29])
    peak = 0
    while int(frame[29]) - start_time < 325:
        frame = step(client, frame, 'move 127 0 0 25')
        peak = max(peak, speed(frame))
    finish = player_origin(frame)
    assert finish[0] > start[0] and abs(finish[1] - start[1]) < 1, (start, finish)
    return dict(start=start, finish=finish, elapsed=int(frame[29]) - start_time, peak=peak,
                distance=math.dist(start[:2], finish[:2]))


def check_gel(clients, join_late):
    owner, runner = clients
    blue = (300, -256, 0)
    assert not patches(snapshot(owner))
    dry_fall = fall(runner, blue, 64)
    dry_high = fall(runner, blue, 1024)
    assert dry_high['health_before'] - dry_high['health_after'] >= 10 and dry_high['outgoing'] == 0, dry_high
    dry_run = run_forward(runner)
    assert dry_fall['outgoing'] == 0 and dry_fall['height_after'] < 28, dry_fall
    assert dry_run['peak'] > 100 and dry_run['distance'] > 20, dry_run
    orange = (round(dry_run['start'][0] + 64), round(dry_run['start'][1]), 0)
    position(runner, (-800, -300, 24))
    send(owner, 'toolmode 14')
    snapshot(owner, lambda frame: int(frame[24]) > 0 and frame[46] == '14')
    blue_only = paint(owner, 1, blue, {})
    snapshot(runner, lambda frame: patches(frame) == blue_only)
    both = paint(owner, 2, orange, blue_only)
    snapshot(runner, lambda frame: patches(frame) == both)
    # Free both spawn points before the third connection.
    position(owner, (-400, -500, 24))
    late = join_late()
    snapshot(late, lambda frame: patches(frame) == both)

    wet_fall = fall(runner, blue, 64)
    assert abs(wet_fall['incoming'] - dry_fall['incoming']) <= 25, (dry_fall, wet_fall)
    assert wet_fall['outgoing'] > 200 and wet_fall['height_after'] > dry_fall['height_after'] + 20, wet_fall
    wet_high = fall(runner, blue, 1024)
    assert abs(wet_high['incoming'] - dry_high['incoming']) <= 25 and wet_high['outgoing'] > 900, wet_high
    assert wet_high['health_before'] == wet_high['health_after'], wet_high
    wet_run = run_forward(runner)
    assert math.dist(dry_run['start'], wet_run['start']) < 3, (dry_run, wet_run)
    assert abs(wet_run['elapsed'] - dry_run['elapsed']) <= 25, (dry_run, wet_run)
    assert wet_run['peak'] > dry_run['peak'] * 1.5, (dry_run, wet_run)
    assert wet_run['distance'] > dry_run['distance'] * 1.25, (dry_run, wet_run)

    send(owner, 'undo')
    undone = snapshot(owner, lambda frame: patches(frame) == blue_only)
    for client in (runner, late):
        snapshot(client, lambda frame: patches(frame) == blue_only)
    snapshot(owner, lambda frame: int(frame[1]) >= int(undone[1]) + 150)
    send(owner, 'cleanup')
    for client in (owner, runner, late):
        snapshot(client, lambda frame: not patches(frame))
    return dict(observed_by=3, coatings=both, dry_fall=dry_fall, blue_fall=wet_fall,
                dry_high_fall=dry_high, blue_high_fall=wet_high,
                dry_run=dry_run, orange_run=wet_run, undo_left=blue_only, cleanup_removed_all=True)
