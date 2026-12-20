"""Compare two independent renderers to authored dialogue and synchronized motion."""
import collections
import json
import re
import time
import zipfile

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def clip(game_data, rig, name, looped):
    path = f'models/players/{rig}/animation.cfg'
    for archive in sorted((game_data / 'base').glob('assets*.pk3'), reverse=True):
        with zipfile.ZipFile(archive) as data:
            for member in data.namelist():
                if member.lower() != path:
                    continue
                for row in data.read(member).decode('latin1').splitlines():
                    fields = row.split()
                    if fields and fields[0] == name:
                        first, frames, loop, fps = map(int, fields[1:5])
                        assert (loop >= 0) == looped and frames > 1 and fps > 0
                        return (32768 if rig.startswith('_humanoid_') else 0) + first, frames, fps
    raise AssertionError((rig, name))


def measure(text, actor, animation):
    first, frames, fps = animation
    cues = re.findall(r' : jar_speech (\d+) (\d+) 01LUK013\b', text)
    assert cues and len(set(cues)) == 1
    start, length = map(int, cues[0])
    # The mixer must run on the speaker, including on a client with a
    # partially delivered line in its initial server command queue.
    lines = re.findall(r'JA:R voice (\d+) \S+/01luk013 offset (\d+) ms', text, re.I)
    assert len(lines) == 1 and int(lines[0][0]) == actor, lines
    offset = int(lines[0][1])
    assert 0 <= offset < length
    faces = collections.Counter()
    for t, slot, volume, pose, ok in re.findall(r'JA:R face (\d+) (\d+) (-?\d+) (\d+) (\d+)', text):
        if int(slot) == actor and start <= int(t) < start + length and int(volume):
            assert ok == '1' and int(pose) == max(0, int(volume))
            faces[int(pose)] += 1
    assert set(faces) == set(range(5)), faces
    samples = collections.Counter()
    errors = []
    # Query Ghoul2's actual playback frame, independently of the network
    # animation ID. Use modular distance at the boundary of a looping clip.
    for t, slot, bone, frame, elapsed in re.findall(
            r'JA:R playback (\d+) (\d+) (\w+) \d+ ([\d.]+) (\d+)', text):
        if int(slot) != actor or not start <= int(t) < start + length or float(frame) < first:
            continue
        assert first <= float(frame) < first + frames
        assert abs(int(t) - int(elapsed) - start) <= 25
        expected = (int(elapsed) * fps / 1000) % frames
        diff = abs(float(frame) - first - expected)
        errors.append(min(diff, frames - diff))
        samples[bone] += 1
    assert samples['model_root'] >= 5 and samples['lower_lumbar'] >= 5, samples
    assert max(errors) < 0.1, max(errors)
    # During the ramp close-up the speaker stays in the visible strip
    # between the letterbox bars. Check the animated eyes, not the feet.
    heights = []
    watching = set()
    for row in re.findall(r'JA:R eyes ([\d. -]+)', text):
        t, slot, attached, target, x, y, z, pitch, yaw, fov, height = map(float, row.split())
        if not 1600 <= t - start <= 6500:
            continue
        if slot == actor:
            assert attached and 29 < fov < 32 and abs(height) < .60, row
            assert abs(pitch) < 20 and abs(yaw - 90) < 22, row
            heights.append(height)
        elif target == actor and attached:
            watching.add(slot)
    assert len(heights) >= 4 and len(watching) >= 6, (heights, watching)
    return dict(start=start, length=length, offset=offset, faces=faces, samples=samples,
                eye_height=[min(heights), max(heights)], watching=len(watching),
                max_frame_error=round(max(errors), 4))


def run(args):
    args.players = 4
    animation = clip(args.game_data, '_humanoid_academy1', 'BOTH_CIN_1', True)
    with laboratory(args) as lab, mission(args, 'academy1') as server:
        options = ('set developer 1', 'set con_notifytime 0', 'set cg_drawGun 0',
                   'set cg_debugAnim -2', 'set s_show 3')
        command = f'connect 127.0.0.1:{server.port}'
        launch = time.monotonic()
        host = lab.client('Control', command, settings=options)
        load_time = time.monotonic() - launch
        host.wait('SDL audio driver is "dummy".')
        host.wait('01LUK012', 25)
        host.screenshot('opening')
        # Line 13 starts about nine seconds after line 12. Aim to join
        # two seconds into that walk, allowing for this PC's map load.
        time.sleep(max(0, min(8, 11 - load_time)))
        guest = lab.client('Guest', command, settings=options)
        guest.wait('SDL audio driver is "dummy".')
        for client in (host, guest):
            client.wait('01LUK013', 18)
            client.screenshot('midline')
        host.wait('01LUK014', 15)
        guest.wait('01LUK014', 15)
        logs = [client.text() for client in (host, guest)]
        for client in (guest, host):
            lab.close(client)
    server_text = (server.results / 'qconsole.log').read_text(errors='replace')
    cue = re.search(r'\((\d+)\): sound\("CHAN_VOICE", "\S+/01luk013\.mp3".*?\[(\d+)\]', server_text, re.I)
    actor, start = map(int, cue.groups())
    # The dialogue waits for the actor to walk down the ramp. A correct
    # playback rate alone won't catch ground friction delaying the next cue.
    after = server_text[cue.end():]
    stop = re.search(rf'\({actor}\): set\( "SET_ANIM_BOTH", "BOTH_STAND4".*?\[(\d+)\]', after)
    following = re.search(rf'\({actor}\): sound\("CHAN_VOICE", "\S+/01luk014\.mp3".*?\[(\d+)\]', after, re.I)
    walk = int(stop[1]) - start
    gap = int(following[1]) - start
    # The reference reaches BOTH_STAND4 after roughly 6.25 seconds.
    assert 5950 <= walk <= 6940 and 10000 <= gap <= 11400, (walk, gap)
    results = [measure(log, actor, animation) for log in logs]
    assert results[0]['start'] == results[1]['start']
    assert '01LUK011' not in re.findall(r' : jar_speech \d+ \d+ (\w+)', logs[1])
    (args.results / 'playback.json').write_text(json.dumps(results, indent=2) + '\n')
    print('Verified both speaking faces, root and torso playback', results)


def ride(args):
    """Zonju's rider and vehicle use matching clips in different skeletons."""
    clips = {
        'introswoop': clip(args.game_data, 'swoop', 'BOTH_CIN_1', False),
        'introjaden': clip(args.game_data, '_humanoid_t2_trip', 'BOTH_CIN_5', False),
    }
    with laboratory(args) as lab, mission(args, 't2_trip') as server:
        options = ('set developer 1', 'set con_notifytime 0', 'set cg_debugAnim -2')
        address = f'connect 127.0.0.1:{server.port}'
        host = lab.client('Rider', address, settings=options)
        host.wait('SDL audio driver is "dummy".')
        host.wait('JA:R pose ', 30)
        guest = lab.client('Observer', address, settings=options)
        guest.wait('SDL audio driver is "dummy".')
        guest.wait('JA:R playback ', 30)
        time.sleep(1.25)
        logs = [client.text() for client in (host, guest)]
        for client in (guest, host):
            lab.close(client)
    events = (server.results / 'qconsole.log').read_text(errors='replace')
    actors = {int(n): role.lower() for role, n in re.findall(
        r'(introswoop|introjaden)\((\d+)\): set\( "SET_ANIM_BOTH"', events, re.I)}
    assert set(actors.values()) == set(clips)
    report = []
    for index, log in enumerate(logs):
        roots = collections.defaultdict(dict)
        for t, n, frame, elapsed in re.findall(
                r'JA:R playback (\d+) (\d+) model_root \d+ ([\d.]+) (\d+)', log):
            if int(n) in actors:
                role = actors[int(n)]
                first, frames, fps = clips[role]
                expected = first + min(frames - 1, int(elapsed) * fps / 1000)
                assert abs(float(frame) - expected) < .1, (index, role, frame, expected)
                roots[role][int(t)] = int(elapsed)
        rider, bike = roots['introjaden'], roots['introswoop']
        common = sorted(bike.keys() & rider.keys())
        assert len(common) >= 3, (index, len(rider), len(bike))
        assert all(bike[t] == rider[t] for t in common)
        report.append(dict(samples=len(common), first_ms=bike[common[0]]))
    assert report[1]['first_ms'] > report[0]['first_ms'] + 500, report
    (args.results / 'ride.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Verified simultaneous vehicle and rider playback', report)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    run(args)
    args.results = args.results / 'vehicle'
    ride(args)
