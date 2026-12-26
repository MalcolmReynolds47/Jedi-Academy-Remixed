"""See the actual rolled item IDs and earned equipment on two MP connections."""
import argparse
import copy
import json
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import send


ITEMS = ('weapon_blaster_pistol', 'weapon_blaster', 'weapon_bowcaster', 'weapon_repeater',
         'weapon_flechette', 'weapon_concussion_rifle', 'ammo_blaster', 'ammo_metallic_bolts',
         'item_medpak_instant', 'item_shield_sm_instant', 'item_shield_lrg_instant',
         'weapon_disruptor', 'weapon_demp2', 'weapon_rocket_launcher', 'weapon_thermal',
         'weapon_trip_mine', 'weapon_det_pack', 'ammo_powercell', 'ammo_rockets')
SOURCES = ('weapon_blaster',) * 8 + ('ammo_blaster',) * 4 + ('item_shield_lrg_instant',) * 4
# The mission's normal loadout is saber, pistol, blaster, disruptor and thermals.
STOCK = sum(1 << w for w in (3, 4, 5, 6, 12))
CASES = {
    'off': (None, STOCK),
    'fixed': ('7:73:0', STOCK),
    'arsenal': ('31:73:0', STOCK | (1 << 9) | (1 << 11) | (1 << 15)),
    'other': ('31:74:0', STOCK | (1 << 7)),
    'placement': ('7:73:1', STOCK),
    'mixed': ('39:73:1', STOCK),
    'disabled': ('31:73:0', None),
}
NAME = 't1_surprise'
CHOICE = re.compile(r'Campaign pickup map t1_surprise ordinal (\d+) source (\S+) choice (\S+)')


def setup(mod):
    # Protect one of every native definition with mapper-specified timing.
    # Reference each actual model index by its known location, independent of
    # catalog ordering and without relying on server decision logs alone.
    rows = []
    for i, name in enumerate(ITEMS):
        rows.append(f'{{ "classname" "{name}" "origin" "{512 + i*96} 640 48" "wait" "-1" }}')
    for i, name in enumerate(SOURCES):
        rows.append(f'{{ "classname" "{name}" "origin" "{512 + i*96} 0 48" }}')
    rows.extend(('{ "classname" "item_medpak_instant" "origin" "512 -640 48" }',
                 '{ "classname" "weapon_blaster" "origin" "608 -640 48" "count" "2" }'))
    arena(mod, NAME, [], extra_entities=rows)


def observe(party, rules, disabled, consumed=False):
    records = []
    for client in party.clients:
        tag, applied, items = client[2].request('campaignrules').split()
        assert tag == 'campaignrules' and applied == (rules or '-'), (client[0], applied)
        active, inventory, rows = frame(client)
        assert active > 0
        models = {(round(float(r[5])), round(float(r[6]))): int(r[4]) for r in rows if r[0] == 'item'}
        refs = {}
        for i, name in enumerate(ITEMS):
            pos = 512+i*96, 640
            if disabled and name == 'weapon_concussion_rifle':
                assert pos not in models
                continue
            model = models[pos]
            assert items[model] == '1' and model not in refs
            refs[model] = name
        assert refs[models[512, -640]] == 'item_medpak_instant'
        assert refs[models[608, -640]] == 'weapon_blaster'
        choices = [refs[models[512+i*96, 0]] for i in range(int(consumed), len(SOURCES))]
        records.append(dict(choices=choices, inventory=inventory & 0xffff, items=items))
    assert all(r['choices'] == records[0]['choices'] and r['items'] == records[0]['items'] for r in records)
    return records


def test(args, case):
    rules, loadout = CASES[case]
    disabled = case == 'disabled'
    opts = dict(disable_weapon_concussion_rifle=1) if disabled else {}
    with mission(args, NAME, fixture=setup, remix=rules, jar_hostCheats=1, **opts) as server:
        p = Party(server, 1)
        first = observe(p, rules, disabled)[0]
        decisions = CHOICE.findall(p.log())
        choices = first['choices']
        if rules:
            assert len(decisions) == len(SOURCES) and len({d[0] for d in decisions}) == len(SOURCES)
            assert list(zip(SOURCES, choices)) == [(d[1], d[2]) for d in decisions]
        if case == 'off':
            assert not decisions and choices == list(SOURCES)
        elif case in ('fixed', 'arsenal'):
            assert choices[:8] == ['weapon_concussion_rifle'] * 8
        elif case == 'other':
            assert len(set(choices[:8])) == 1 and choices[0] != 'weapon_concussion_rifle'
        elif case == 'placement':
            assert len(set(choices[:8])) > 1 and set(choices[:8]) <= set(ITEMS[:6])
        elif case == 'mixed':
            assert all(x != y for x, y in zip(choices, SOURCES))
            assert not set(choices[:8]) <= set(ITEMS[:6])
        elif disabled:
            assert 'weapon_concussion_rifle' not in choices and not first['inventory'] & (1 << 15)
        if loadout is not None:
            assert loadout == first['inventory'], first
        server.command('set jar_campaignRandom 31:999:1')
        guest = server.join('Guest')
        guest[2].request('watchlife')
        guest[2].request('arsenal')
        p.clients.append(guest)
        p.frames.append(0)
        p.pump(1)
        assert observe(p, rules, disabled) == [first, first]
        picked = case == 'fixed'
        if picked:
            send(guest, 'setviewpos 512 0 25 0')
            p.pump(.7)
            send(guest, 'setviewpos 250 -400 25 0')
            p.pump(.5)
        saved = observe(p, rules, disabled, picked)
        assert saved[0]['inventory'] == first['inventory']
        assert saved[1]['inventory'] == first['inventory'] | (int(picked) << 15)
        if case in ('fixed', 'arsenal', 'placement', 'mixed'):
            p.offset += len(p.log())
            send(p.lead, 'campaign jar_campaign_save 2')
            p.pump(12, 'Campaign checkpoint saved 2')
            p.pump(.3)
            send(p.lead, 'campaign jar_campaign_load 2')
            p.pump(25, 'Campaign checkpoint restored 2, 2 returning, 2 players')
            p.pump(1)
            assert observe(p, rules, disabled, picked) == saved
            assert CHOICE.findall(p.log()) == decisions
            p.offset += len(p.log())
            send(p.lead, 'campaign jar_campaign_restart')
            p.pump(25, 'Campaign ready t1_surprise')
            p.pump(2)
            assert observe(p, rules, disabled) == [first, first]
            assert CHOICE.findall(p.log()) == decisions
        print(case, rules, 'weapons', first['inventory'], 'items', len(choices),
              'distinct', len(set(choices)), 'snapshots', p.frames, flush=True)
        return dict(rules=rules, decisions=decisions, initial=first, saved=saved, frames=p.frames)


if __name__ == '__main__':
    ensure_test_desktop()
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--'+field, type=Path, required=True)
    parser.add_argument('--case', nargs='+', choices=CASES, default=list(CASES))
    args = parser.parse_args()
    args.players = 2
    results = {}
    for case in args.case:
        local = copy.copy(args)
        local.results /= case
        results[case] = test(local, case)
        (args.results/'results.json').write_text(json.dumps(results, indent=2)+'\n')
