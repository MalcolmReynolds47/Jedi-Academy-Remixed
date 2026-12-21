"""Exercise both prison approaches at several server rates."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def check(args, rate):
    with mission(args, 't2_dpred', sv_fps=rate) as server:
        party = Party(server, 2)
        party.pump(37, r'16raj002.mp3')
        party.pump(.32)
        log = party.log()

        def clock(pat):
            found = re.search(pat + r'.*?\[(\d+)\]', log, re.I)
            assert found, pat
            return int(found[1])

        start = clock(r'camera\( ENABLE')
        reveal = clock(r'signal\( "sab1_uninvis"')
        first = clock('16raj001.mp3')
        walk = clock(r'"SET_NAVGOAL", "intro_rax_nav2"')
        speech = clock('16raj002.mp3')
        actor = re.search(r'npc_rax\((\d+)\): set\( "SET_NAVGOAL", "intro_rax_nav2"', log)[1]
        marks = []
        for client in party.clients:
            row, = [v for v in frame(client)[2] if v[0] == 'npc' and v[1] == actor]
            marks.append([*map(float, row[5:8]), *map(int, row[12:14])])
        times = [reveal-start, first-start, walk-start, speech-walk, speech-start]
        print('Prison', rate, times, marks, flush=True)
        (server.results / 'approach.json').write_text(json.dumps([times, marks]) + '\n')
        # The first walk reveals the sentries. The second starts the
        # conversation that cues the long pan across the cell block.
        assert abs(reveal - start - 3150) <= 150
        assert abs(speech - walk - 2950) <= 150
        assert abs(speech - start - 29500) <= 190
        for x, y, z, legs, torso in marks:
            assert abs(x + 2073.89) <= 2 and abs(y + 3953.32) <= 2 and abs(z - 24) <= 1
            assert legs == torso == 915


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for fps in (40, 20, 30, 60):
        trial = copy.copy(args)
        trial.results = args.results / str(fps)
        check(trial, fps)
