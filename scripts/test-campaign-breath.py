"""Check breath effects on the head bolt in a cold scene and under water."""
import copy
import re
import time

from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def puffs(client):
    return [(int(t), int(n), int(v), fx) for t, n, v, fx in
            re.findall(r'JA:R breath (\d+) (\d+) (-?\d+) misc/(\w+)', client.text())]


def immersion(options):
    args = copy.copy(options)
    args.results = options.results / 'pool'
    with laboratory(args) as lab:
        host = lab.client('Control', 'devmap yavin2', settings=(
            'set developer 1', 'set cg_debugAnim -2', 'set cg_thirdPerson 1'))
        host.wait('SDL audio driver is "dummy".')
        host.do('god', 'notarget', 'noclip', 'setviewpos -1510 1400 -714 0')
        time.sleep(4.4)
        wet = puffs(host)
        print('Pool', wet[:8], flush=True)
        assert (0, 'waterbreath') in [(n, fx) for _, n, _, fx in wet]
        assert all(fx == 'waterbreath' for _, _, _, fx in wet)
        host.do('setviewpos -1510 1400 -170 0')
        time.sleep(.4)
        dry = len([r for r in puffs(host) if r[1] == 0])
        time.sleep(3.4)
        assert len([r for r in puffs(host) if r[1] == 0]) == dry


def speech(options):
    args = copy.copy(options)
    args.results = options.results / 'speech'
    args.players = 4
    with laboratory(args) as lab, mission(args, 'hoth2') as server:
        host = lab.client('Control', f'connect 127.0.0.1:{server.port}', settings=(
            'set developer 1', 'set cg_debugAnim -2'))
        host.wait('SDL audio driver is "dummy".')
        deadline = time.monotonic() + 85
        while time.monotonic() < deadline:
            samples = puffs(host)
            assert all(fx == 'breath' for _, _, _, fx in samples)
            # Find the speaking cinematic actor without assuming an entity slot.
            for speaker in {n for _, n, v, _ in samples if n >= 64 and v > 0}:
                actor = [(t, v) for t, n, v, _ in samples if n == speaker]
                gaps = [(b-a, v, w) for (a, v), (b, w) in zip(actor, actor[1:])]
                if sum(v > 0 and w > 0 for _, v, w in gaps) < 4:
                    continue
                print('Speaking actor', speaker, 'intervals', gaps, flush=True)
                assert any(3000 <= ms < 3200 and v == w == 0 for ms, v, w in gaps)
                assert all(ms >= 300 for ms, v, w in gaps if v > 0)
                assert any(300 <= ms < 400 and v > 0 and w > 0 for ms, v, w in gaps)
                assert any(ms < 3000 and v <= 0 < w for ms, v, w in gaps)
                assert re.search(
                    rf'JA:R face \d+ {speaker} [1-4] [1-4] 1', host.text())
                return
            time.sleep(.7)
        raise AssertionError('No speaking actor in the Hoth scene')


if __name__ == '__main__':
    settings = arguments()
    immersion(settings)
    speech(settings)
