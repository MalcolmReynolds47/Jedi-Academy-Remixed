"""Measure a trooper's response to a guest's live thermal detonator."""
import copy
import json
import math

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, section_map_data, send
from mp_scenario_server import scenario


def challenge(args, mode, kind):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        entities = ['{ "classname" "info_player_start" "origin" "0 0 24" }',
                    '{ "classname" "weapon_thermal" "origin" "360 0 32" }',
                    f'{{ "classname" "NPC_spawner" "NPC_type" "{kind}" '
                    '"origin" "900 70 36" "angle" "180" }']
        path = mod / 'maps' / f'{name}.bsp'
        path.parent.mkdir(parents=True)
        path.write_bytes(section_map_data(extra_entities=entities, opaque_floor=True, wall=True))

    if mode == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1, g_spawnInvulnerability=0)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, developer=1,
                         g_spawnInvulnerability=0)
    with match as server:
        party = Party(server, 2, allow_down=True)
        guest = party.clients[1]
        party.controller = 1
        send(party.lead, 'setviewpos 1120 0 25 180')
        send(guest, 'setviewpos 360 0 25 0')
        party.pump(.65)
        assert frame(guest)[1] & (1 << 12)
        party.hold('gunshot 12 0 775 0 50', .75)
        party.hold('gunshot 12 1 775 0 50', .36)
        first = int(party.latest[1][1])
        released = False
        history = []
        for _ in range(113):
            party.hold('gunshot 12 0 775 0 50', .05)
            elapsed = int(party.latest[1][1]) - first
            rows = frame(guest)[2]
            actors = [tuple(map(float, r[5:8] + r[12:14])) for r in rows if r[0] == 'npc']
            shots = [tuple(map(float, r[5:12])) for r in rows if r[0] == 'missile' and int(r[2]) == 12]
            history.append((elapsed, actors, shots))
            if elapsed >= 2350 and not released:
                server.command('set d_npcfreeze 0')
                released = True
            if elapsed > 5000:
                break
        (server.results/'danger.json').write_text(json.dumps(history) + '\n')
        # Inspect the same guard before AI resumes and in the final
        # snapshot before detonation, relative to the resting grenade.
        live = [(t, a[0][:3], s[0]) for t, a, s in history if t >= 2050 and a and s]
        assert live and live[-1][0] >= 3250 and not history[-1][2]
        blast = live[-1][2][:3]
        before = math.dist(live[0][1], blast)
        after = math.dist(live[-1][1], blast)
        print(mode, kind, round(before, 1), 'to', round(after, 1), 'units', flush=True)
        assert before < 128
        if kind == "rebel":
            assert abs(after - before) < 10
        elif kind == "reelo":
            # The solo class can strafe and fight but never flees the blast.
            assert after < 128
        else:
            assert after > 128 and after > before + 60


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for mode, npc in [('campaign', 'rebel'), ('campaign', 'reelo'),
                      ('campaign', 'stormtrooper'), ('sandbox', 'stormtrooper'), ('ffa', 'stormtrooper')]:
        trial = copy.copy(options)
        trial.results = options.results / f'{mode}-{npc}'
        challenge(trial, mode, npc)
