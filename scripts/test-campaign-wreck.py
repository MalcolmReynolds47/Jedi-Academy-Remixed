"""Check the three scripted poses at the crash site on both clients."""

import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def check(options):
    # The three actors share a script name. Identify them by their
    # individual positions, not by spawn order or entity number.
    clips = {(-2080, -4848): 55, (-3336, -4496): 61, (-2936, -3624): 77}
    with mission(options, 't1_fatal') as server:
        party = Party(server, 2)
        spans = [{}, {}]
        end = time.monotonic() + 32
        while time.monotonic() < end:
            party.pump(.06)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                for row in frame(client)[2]:
                    if row[0] != 'npc':
                        continue
                    xy = tuple(round(float(value)) for value in row[5:7])
                    if xy not in clips:
                        continue
                    pose = tuple(map(int, row[12:14]))
                    assert pose == (clips[xy],) * 2, (seat, now, xy, pose)
                    spans[seat].setdefault(xy, [now, now])[1] = now
            if all(len(span) == 3 and min(b - a for a, b in span.values()) >= 1700
                   for span in spans):
                print('Held death poses', spans)
                return
        raise AssertionError(spans)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    check(args)
