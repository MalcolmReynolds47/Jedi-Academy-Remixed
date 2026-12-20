"""Compare two independent renderers to an authored mission clip and voice."""
import collections
import json
import re
import time
import zipfile

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def clip(game_data):
    path = 'models/players/_humanoid_academy1/animation.cfg'
    for archive in sorted((game_data / 'base').glob('assets*.pk3'), reverse=True):
        with zipfile.ZipFile(archive) as data:
            for member in data.namelist():
                if member.lower() != path:
                    continue
                for row in data.read(member).decode('latin1').splitlines():
                    fields = row.split()
                    if fields and fields[0] == 'BOTH_CIN_1':
                        first, frames, loop, fps = map(int, fields[1:5])
                        assert loop == 0 and fps > 0
                        return 32768 + first, frames, fps
    raise AssertionError('Missing local Academy clip')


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
    return dict(start=start, length=length, offset=offset, faces=faces, samples=samples,
                max_frame_error=round(max(errors), 4))


def run(args):
    args.players = 4
    animation = clip(args.game_data)
    with laboratory(args) as lab, mission(args, 'academy1') as server:
        options = ('set developer 1', 'set con_notifytime 0', 'set cg_drawGun 0',
                   'set cg_debugAnim -2', 'set s_show 3')
        command = f'connect 127.0.0.1:{server.port}'
        host = lab.client('Control', command, settings=options)
        host.wait('SDL audio driver is "dummy".')
        host.wait('01LUK012', 25)
        host.screenshot('opening')
        # Join after the opening. The exact loading time varies across PCs.
        time.sleep(3.8)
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
    actor = int(re.search(r'\((\d+)\): sound\("CHAN_VOICE", "\S+/01luk013\.mp3"', server_text, re.I)[1])
    results = [measure(log, actor, animation) for log in logs]
    assert results[0]['start'] == results[1]['start']
    assert '01LUK011' not in re.findall(r' : jar_speech \d+ \d+ (\w+)', logs[1])
    (args.results / 'playback.json').write_text(json.dumps(results, indent=2) + '\n')
    print('Verified both speaking faces, root and torso playback', results)


if __name__ == '__main__':
    ensure_test_desktop()
    run(arguments())
