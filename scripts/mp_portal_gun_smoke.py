"""Fire the tool and cross the linked floor portals on a real loopback server."""
import math

from mp_network_smoke import await_state


def endpoints(frame):
    result = {}
    if frame[44] == '-':
        return result
    for record in frame[44].split(';'):
        number, color, peer, *pose = record.split(',')
        assert int(color) not in result, frame[44]
        assert len(pose) == 12
        origin, camera, angles, camera_angles = [tuple(map(float, pose[i:i + 3])) for i in range(0, 12, 3)]
        result[int(color)] = (int(number), int(peer), origin, camera, angles, camera_angles)
    return result


def player_origin(frame):
    return tuple(map(float, frame[19].split(',')[:3]))


def send(client, command):
    client[1].send(client[2].packet(command))


def snapshot(client, predicate=lambda frame: True):
    return await_state(client[1], client[2], 'snapshot', predicate)


def step(client, frame, command):
    send(client, command)
    last_command = int(frame[29])
    return snapshot(client, lambda new: int(new[29]) > last_command)


def shoot(client, trigger, target, expected):
    coordinates = ' '.join(map(str, target))
    frame = snapshot(client)
    frame = step(client, frame, f'portalshot 0 {coordinates}')
    for _ in range(48):
        frame = step(client, frame, f'portalshot {trigger} {coordinates}')
        if expected(endpoints(frame)):
            return endpoints(frame)
    raise AssertionError(('portal shot failed', trigger, target, player_origin(frame), endpoints(frame)))


def position(client, point):
    x, y, z = (round(value) for value in point)
    send(client, f'setviewpos {x} {y} {z} 0')
    return snapshot(client, lambda frame: math.dist(player_origin(frame), (x, y, z + 1)) < 8)


def drop(client, entrance, exit_point, blocker=None):
    # Native setviewpos adds 400 units/sec horizontally. From 64 above the
    # floor the standing hull lands ~128 units downrange, centered on blue.
    # Idle headless clients may have last moved seconds ago. A normal current
    # command prevents the server's stale-command catch-up from replacing the first timed step.
    step(client, snapshot(client), 'move 0 0 0')
    frame = position(client, (entrance[0] - 128, entrance[1], 64))
    initial_bit = frame[45]
    lowest_velocity = 0
    closest_xy = math.inf
    for _ in range(52):
        frame = step(client, frame, 'move 0 0 0 25')
        origin = player_origin(frame)
        vertical_speed = float(frame[26])
        if math.dist(origin[:2], exit_point[:2]) < 90:
            if blocker:
                seen = snapshot(blocker, lambda state: int(state[1]) >= int(frame[1]))
                raise AssertionError(('occupied exit allowed travel', origin, exit_point, player_origin(seen)))
            assert frame[45] != initial_bit, (origin, frame[45])
            assert lowest_velocity < -100 and vertical_speed > 100, (lowest_velocity, vertical_speed)
            return dict(exit=origin, incoming_z=lowest_velocity, outgoing_z=vertical_speed)
        lowest_velocity = min(lowest_velocity, vertical_speed)
        closest_xy = min(closest_xy, math.dist(origin[:2], entrance[:2]))
        if blocker and origin[2] < 28 and vertical_speed == 0:
            assert frame[45] == initial_bit and closest_xy < 25, (origin, entrance, closest_xy)
            return dict(stopped=origin, health=int(frame[4]))
    raise AssertionError(('no landing or traversal', bool(blocker), player_origin(frame), entrance, exit_point, lowest_velocity))


def check_portal_gun(clients, join_late):
    owner, observer = clients
    send(owner, 'portaltool')
    snapshot(owner, lambda frame: int(frame[24]) > 0 and frame[46] == '13')
    blue, orange = 70, 71
    original_target = (180, -100, 0)
    orange_target = (160, 400, 0)
    replacement = (300, -256, 0)

    def near(pair, color, target):
        return color in pair and math.dist(pair[color][2], target) < 9

    single = shoot(owner, 1, original_target, lambda pair: len(pair) == 1 and near(pair, blue, original_target))
    pair = shoot(owner, 2, orange_target, lambda pair: len(pair) == 2 and near(pair, orange, orange_target))
    assert pair[blue][1] == pair[orange][0] and pair[orange][1] == pair[blue][0], pair
    snapshot(observer, lambda frame: endpoints(frame) == pair)
    replacement_pair = shoot(owner, 1, replacement, lambda value: len(value) == 2 and near(value, blue, replacement))
    assert replacement_pair[orange][0] == pair[orange][0] and replacement_pair[orange][2] == pair[orange][2]
    assert replacement_pair[orange][1] == replacement_pair[blue][0] and replacement_pair[blue][1] == replacement_pair[orange][0]
    for entry, partner in ((blue, orange), (orange, blue)):
        source, destination = replacement_pair[entry], replacement_pair[partner]
        assert math.dist(source[3], destination[2]) < 1.5, replacement_pair
        assert all(abs(math.remainder(a-b, 360)) < 1.5 for a, b in zip(source[5], destination[4])), replacement_pair
    snapshot(observer, lambda frame: endpoints(frame) == replacement_pair)
    # Free a spawn point before the third connection so joining cannot telefrag the shooter.
    position(owner, (-400, -500, 24))
    late = join_late()
    snapshot(late, lambda frame: endpoints(frame) == replacement_pair)
    entrance, exit_point = replacement_pair[blue][2], replacement_pair[orange][2]

    # An occupied exit must stop travel, with both players still alive.
    blocker = position(observer, (exit_point[0], exit_point[1], 24))
    blocked = drop(owner, entrance, exit_point, blocker=observer)
    assert int(snapshot(observer)[4]) == int(blocker[4])
    position(observer, (-400, 500, 24))
    travelled = drop(owner, entrance, exit_point)
    position(owner, (-400, -500, 24))
    guest = drop(observer, entrance, exit_point)

    send(owner, 'undo')
    after_undo = snapshot(owner, lambda frame: len(endpoints(frame)) == 1)
    remaining = endpoints(after_undo)
    # An unpaired endpoint must no longer link to either of the old entities.
    remaining_peer = next(iter(remaining.values()))[1]
    assert remaining_peer == single[blue][1], (remaining, single)
    for client in (observer, late):
        snapshot(client, lambda frame: endpoints(frame) == remaining)
    snapshot(owner, lambda frame: int(frame[1]) >= int(after_undo[1]) + 150)
    send(owner, 'cleanup')
    for client in (owner, observer, late):
        snapshot(client, lambda frame: not endpoints(frame))
    return dict(first_pair=pair, replaced_pair=replacement_pair, observed_by=3, occupied_exit=blocked,
                owner_traversal=travelled, guest_traversal=guest, undo_left=remaining, cleanup_removed_all=True)
