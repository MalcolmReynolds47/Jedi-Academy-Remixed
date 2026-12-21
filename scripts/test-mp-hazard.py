"""Check a hazard trooper survives light fire while heavy shots and lightsabers still connect."""
import copy
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def exercise(args, mode, rate, seat):
    name = 'hoth3' if mode == 'campaign' else SECTION_MAP

    def prepare(mod):
        fields = '"NPC_type" "hazardtrooper" "NPC_targetname" "sentinel" "health" "900"'
        arena(mod, name, [('spawner', fields, 800, 0)], extra_entities=[
            '{ "classname" "weapon_blaster" "origin" "360 0 32" }',
            '{ "classname" "weapon_demp2" "origin" "360 0 32" }'])

    settings = dict(d_npcfreeze=1, sv_fps=rate)
    if mode == 'campaign':
        test = mission(args, name, fixture=prepare, **settings)
    else:
        test = scenario(args.game_data, args.build, args.results, name, prepare=prepare,
                        jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with test as server:
        server.command('set g_debugDamage 2')
        party = Party(server, 2)
        party.controller = seat
        shooter = party.clients[seat]
        for client in party.clients:
            send(client, 'god')
            send(client, 'notarget')
        send(party.clients[1-seat], 'setviewpos 1500 400 25 180')
        send(shooter, 'setviewpos 360 0 25 0')
        party.pump(.9)

        def health():
            text = server.command('jar_squad')
            return int(re.search(r'health (\d+)/\d+ ', text)[1])

        def attack(weapon, length):
            action = ' 800 0 43 0 0 0'
            party.hold(f'gunshot {weapon} 0' + action, .8)
            assert frame(shooter)[0] == weapon, frame(shooter)[:2]
            party.hold(f'gunshot {weapon} 1' + action, length)
            party.hold(f'gunshot {weapon} 0' + action, .55)
            return health()

        initial = health()
        blaster = attack(5, .55)
        ion = attack(9, .18)
        send(shooter, 'setviewpos 752 0 25 0')
        party.pump(.55)
        saber = attack(3, .95)
        print(mode, rate, initial, blaster, ion, saber, flush=True)
        assert blaster == initial and ion < blaster and 0 < ion - saber < 65


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game, tick, player in (('campaign', 40, 1), ('sandbox', 20, 0), ('ffa', 60, 1)):
        trial = copy.copy(options)
        trial.results = options.results / game
        exercise(trial, game, tick, player)
