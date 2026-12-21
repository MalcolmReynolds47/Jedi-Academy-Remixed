"""Unarmed background actors stand naturally until the animation cue."""

import json
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def run(options):
    with mission(options, 't3_stamp') as server:
        party = Party(server, 2)
        history = [[], []]
        end = time.monotonic() + 31
        while time.monotonic() < end:
            party.pump(.013)
            for n, client in enumerate(party.clients):
                for row in frame(client)[2]:
                    if row[0] != 'npc' or abs(float(row[5]) - 852) > 2 or abs(float(row[6]) - 984) > 2:
                        continue
                    pose = [int(row[2]), int(row[12]), int(row[13])]
                    if not history[n] or pose != history[n][-1][1:]:
                        history[n].append([int(party.latest[n][1])] + pose)
        print('On cue', history)
        (server.results / 'stance.json').write_text(json.dumps(history) + '\n')
        for changes in history:
            assert all(weapon == 2 for _, weapon, _, _ in changes)
            poses = [(lower, upper) for _, _, lower, upper in changes]
            assert poses[:3] == [(915, 925), (916, 916), (915, 925)]
            assert poses[-1] == (1493, 1493)
            assert set(poses) == {(915, 925), (916, 916), (1493, 1493)}


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    run(args)
