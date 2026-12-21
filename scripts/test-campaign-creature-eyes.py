"""Track a stationary creature's moving head through its cinematic animation."""
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def run(options):
    with laboratory(options) as lab, mission(options, 't3_stamp') as server:
        host = lab.client('Control', f'connect 127.0.0.1:{server.port}', settings=(
            'set developer 1', 'set cg_debugAnim -2'))
        host.wait('SDL audio driver is "dummy".')
        deadline = time.monotonic() + 80
        while time.monotonic() < deadline:
            log = host.text()
            match = re.search(r'JA:R pose (\d+) (\d+) model_root 1494 [\d.]+ \d+ 1', log)
            if match:
                start, number = map(int, match.groups())
                samples = re.findall(rf'JA:R eyes (\d+) {number} (\d) -?\d+ ([\d.-]+) ([\d.-]+) ([\d.-]+)', log)
                if samples and int(samples[-1][0]) > start + 13200:
                    break
            time.sleep(.2)
        else:
            raise AssertionError('Missing cinematic creature or eye samples')
        points = [(int(t)-start, int(bolt), float(x), float(y), float(z)) for t, bolt, x, y, z in samples]
        during = [p for p in points if 0 < p[0] < 13000]
        assert len(during) >= 38 and all(p[1] for p in during), during
        # The root stays put. The head sweeps down and then advances
        # toward the camera by more than 500 units during the take.
        y0 = [y for t, _, _, y, _ in points if -1400 < t < -150]
        assert y0 and all(abs(y - 1348) < 10 for y in y0), y0
        y1 = min(p[3] for p in during)
        z1 = min(p[4] for p in during)
        print('Eye samples', len(during), 'first Y', y0[0], 'nearest Y', y1, 'lowest Z', z1)
        assert 670 < y1 < 860 and 70 < z1 < 170, (y1, z1)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    run(args)
