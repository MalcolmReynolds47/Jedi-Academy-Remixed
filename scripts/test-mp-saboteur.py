"""Check cloaking and attacks from the guest's live multiplayer snapshots."""
import copy
import json

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def patrol(args, mode, actor):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('spawner', f'"NPC_type" "{actor}"', 675, 0)])

    if mode == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        party = Party(server, 2)
        guest = party.clients[1]
        for client in party.clients:
            send(client, 'god')
            send(client, 'notarget')
        party.pump(.3)
        send(party.lead, 'setviewpos 3800 -800 24 180')
        send(guest, 'setviewpos 40 0 24 0')
        party.pump(.7)
        server.command('set d_npcfreeze 0')
        history = []

        def observe(duration, until_shot=False):
            start = int(party.latest[1][1])
            while int(party.latest[1][1]) < start + duration:
                party.pump(.045)
                rows = frame(guest)[2]
                # Co-op can add a second member as soon as the fight starts.
                units = [u for u in rows if u[0] == 'npc']
                assert units and all(int(u[9]) == 63 for u in units)
                shots = [u[0] for u in rows if u[0] in ('missile', 'beam', 'sniper')]
                history.append((int(party.latest[1][1]), min(int(u[19]) for u in units), shots))
                if until_shot and shots:
                    return

        observe(2500)
        hidden = history[-1]
        send(guest, 'notarget')
        observe(25000, until_shot=True)
        attack = history[-1]
        send(guest, 'notarget')
        party.pump(1.5)
        observe(3000)
        after = history[-1]
        (server.results/'stealth.json').write_text(json.dumps(history) + '\n')
        print(mode, actor, hidden, attack, after, flush=True)
        assert hidden[1:] == (1, [])
        assert ('sniper' if actor == 'saboteursniper' else 'missile') in attack[2] and not attack[1]
        revealed = next(t for t, cloak, _ in history if not cloak)
        assert all(not cloak for t, cloak, _ in history if revealed <= t < attack[0] + 1800)
        assert after[1:] == (1, [])


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'sandbox', 'ffa'):
        for variant in ('saboteur', 'saboteursniper'):
            trial = copy.copy(options)
            trial.results = options.results / f'{game}-{variant}'
            patrol(trial, game, variant)
