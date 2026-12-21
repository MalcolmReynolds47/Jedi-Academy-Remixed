"""Keep a runner on the linked path to the switch and through the rising door."""

import copy
import json
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def run(options, rate):
    with mission(options, 't3_stamp', sv_fps=rate) as server:
        party = Party(server, 2)
        before = r'sneaker\((\d+)\): set\( "SET_NAVGOAL", "sneaker_pos2"'
        party.pump(45, before)
        actor = re.search(before, party.log())[1]
        seats = [{}, {}]
        end = time.monotonic() + 8
        while time.monotonic() < end:
            party.pump(.022)
            for n, client in enumerate(party.clients):
                now = int(party.latest[n][1])
                for row in frame(client)[2]:
                    if row[0] == 'npc' and row[1] == actor and not int(row[14]) & 256:
                        seats[n][now] = (float(row[5]), float(row[6]), int(row[12]), int(row[13]), float(row[17]))

        (server.results / 'run.json').write_text(json.dumps(seats) + '\n')
        for samples in seats:
            rows = list(samples.values())
            switch = [(x, y) for x, y, legs, torso, yaw in rows if legs == torso == 1328]
            corner = [(x, y, yaw) for x, y, legs, torso, yaw in rows if 630 < x < 700]
            crossing = [(x, y) for x, y, legs, torso, yaw in rows if 735 < y < 810]
            print(rate, 'button', switch[-1:], 'corner', corner[:1], 'door', crossing[-1:],
                  'poses', sorted(set(row[2] for row in rows)))
            assert switch and 556 < switch[-1][0] < 600 and 595 < switch[-1][1] < 640
            # The actor watches a creature to the left without turning away from the path.
            assert corner and all(592 < y < 651 and 55 < yaw < 95 for _, y, yaw in corner)
            assert crossing and all(767 < x < 850 for x, _ in crossing)
            assert all(legs == torso == 1111 for x, y, legs, torso, _ in rows if 620 < x and y < 820)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for rate in (20, 40, 60):
        trial = copy.copy(args)
        trial.results = args.results / str(rate)
        run(trial, rate)
