"""Check SP definitions after spawning over the MP protocol in each mode."""
import copy
import json

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP
from mp_scenario_server import scenario


# Network class and weapon numbers. Keep existing class numbers stable.
ACTORS = {
    'saboteur': (63, 5),
    'saboteursniper': (63, 6),
    'saboteurpistol': (63, 4),
    'saboteurcommando': (63, 5),
    'noghri': (62, 5),
    'alora_dual': (37, 3),
    'jawa_armed': (50, 4),
    'mark1': (23, 5),
    'mark2': (24, 5),
    'probe': (32, 5),
    'atst': (1, 11),
    'MonMothma': (27, 0),
}


def check(args, mode):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP
    roster = [('spawner', f'"NPC_type" "{kind}"', 600, 190 * (i-6))
              for i, kind in enumerate(ACTORS)]

    def setup(mod):
        arena(mod, name, roster)

    if mode == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         developer=1, jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1)
    with match as server:
        group = Party(server, 1)
        group.pump(.7)
        positions = {y: kind for kind, (_, _, _, y) in zip(ACTORS, roster)}
        observed = {}
        for row in group.lead[2].request('arsenal').split()[3].split(';'):
            fields = row.split(',')
            if fields[0] == 'npc':
                kind = positions[round(float(fields[6]))]
                assert kind not in observed, (mode, kind, row)
                observed[kind] = int(fields[9]), int(fields[2])
        print(mode, observed, flush=True)
        (server.results/'actors.json').write_text(json.dumps(observed, indent=2))
        assert observed == ACTORS, (mode, {k: (v, observed.get(k)) for k, v in ACTORS.items()
                                           if v != observed.get(k)})


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'sandbox', 'ffa'):
        trial = copy.copy(options)
        trial.results = options.results / game
        check(trial, game)
