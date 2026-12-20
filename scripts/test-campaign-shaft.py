"""Verify both players can ride the Bast Castle air shaft on a private server."""
import argparse
import json
from pathlib import Path
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_network_smoke import send


class AirParty(Party):
    def __init__(self, server, count):
        self.riding = False
        self.high = [0] * count
        super().__init__(server, count)

    def position_of(self, n):
        return tuple(float(x) for x in self.latest[n][19].split(',')[:3])

    def action(self, n):
        if not self.riding:
            return super().action(n)
        _, y, z = self.position_of(n)
        self.high[n] = max(self.high[n], round(z))
        # Leave some distance between the riders in the narrow shaft.
        if (n and self.high[n - 1] < 1460) or (z > 2700 and y < -106):
            return 'move 0 0 0'
        x, y = (781, 155) if z < 2240 else (643 + (47*n if y < 25 else 0), -172)
        return f'gunshot 3 0 {x} {y} {z + 26} 127 0 0'

    def climb(self):
        self.pump(35, 'SET_OBJECTIVE_SHOW VJUN2_OBJ1')
        # Staging only, before the shaft. No scripted companion is needed
        # in this player-only regression.
        for n, client in enumerate(self.clients):
            send(client, f'setviewpos 1180 {67 + 50*n} 524 180')
            self.pump(.74)
        members = range(len(self.clients))
        start = [self.position_of(n) for n in members]
        assert all(x > 975 and 500 < z < 540 for x, _, z in start), start
        self.offset += len(self.log())
        self.riding = True
        limit = time.monotonic() + 26
        while time.monotonic() < limit:
            self.pump(.08)
            if all(self.position_of(n)[2] > 2700 and self.position_of(n)[1] < -106 for n in members):
                break
        self.riding = False
        self.pump(.25)
        finish = [self.position_of(n) for n in members]
        assert all(z > 2700 and y < -64 for _, y, z in finish), (self.high, finish)
        self.pump(5, 'vjun2/rotator executed')
        self.pump(5, 'vjun2/beam executed')
        return dict(start=start, peak=self.high, exit=finish, frames=self.frames)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=(1, 2), default=2)
    args = parser.parse_args()
    with mission(args, 'vjun2') as server:
        result = AirParty(server, args.players).climb()
    (args.results / 'result.json').write_text(json.dumps({'vjun2': result}, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
