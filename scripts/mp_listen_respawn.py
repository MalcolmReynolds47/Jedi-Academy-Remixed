"""Check multiplayer death, native respawn and Sandbox ownership from both clients."""
import re
import subprocess
import time
from itertools import groupby
from typing import NamedTuple

from mp_listen_context_players import join_context_players
from mp_listen_platforms import place

# Catalog IDs used by the spawn and equipment cards.
CARGO_CRATE, ROCKET_LAUNCHER, PRISM_CARBINE = 24888884, 70342423, 79400838
# Native weapon slots used by the client's ordinary weaponclean command.
PISTOL_SLOT, PHYSGUN_SLOT, TOOLGUN_SLOT = 4, 19, 20


def settings(client):
    offset = len(client.text())
    client.do('cmd jar_setting show')
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        lines = client.text()[offset:]
        tuning = re.findall(r'serverCommand: \d+ : jarsettings ([^\r\n]+)', lines)
        mode = re.findall(r'serverCommand: \d+ : jartool (\d+) 0', lines)
        stats = re.findall(r'serverCommand: \d+ : jarstats (\d+) (\d+) (\d+) (\d+)', lines)
        if tuning and mode and stats:
            return dict(tuning=list(map(float, tuning[-1].split())), tool=int(mode[-1]),
                        owned=int(stats[-1][0]), props=int(stats[-1][1]))
        time.sleep(.05)
    raise AssertionError((client.name, 'missing server settings', lines[-1200:]))


def exercise_respawn(mod, profile, run, stack, player, free_port):
    host, _, guest, _ = join_context_players(mod, profile, run, stack, player, free_port)
    host.do('g_forcerespawn 1')
    seats = ((host, -160, 2, 1.5, 673, 37), (guest, 160, 4, 2.75, 924, 43))
    baseline = {}
    for client, x, mode, slack, force, health in seats:
        place(client, x, 0, 48, 90)
        client.record('respawn')
        before = settings(client)
        assert before['owned'] == 0
        client.do('+lookdown', 'wait 18', '-lookdown', f'cmd jar_spawn {CARGO_CRATE}')
        client.do(f'cmd jar_tool {mode}', 'wait 15', f'cmd jar_setting force_{force}',
                  'wait 15', f'cmd jar_setting slack_{slack}', 'wait 15', 'cmd jar_setting thrust_out')
        client.do('wait 15', f'cmd jar_equip {ROCKET_LAUNCHER}', 'wait 15', f'cmd jar_equip {PRISM_CARBINE}',
                  'wait 15', f'give health {health}')
        baseline[client.name] = settings(client)
        state = baseline[client.name]
        assert state['tool'] == mode and state['owned'] == 1, state
        assert state['tuning'][:2] == [slack, force] and state['tuning'][3] == 1, state

    restored = {}
    for client, x, *_ in seats:
        if client is host:
            client.do('kill')
        else:
            # Face the guest's crate while the other player fires from the side.
            place(guest, 134, 0, 48, 90)
            guest.do('centerview', 'give armor 0', f'weaponclean {PHYSGUN_SLOT}', 'wait 45',
                     '+lookdown', 'wait 14', '-lookdown', '+attack')
            place(host, -160, 0, 48, 0)
            offset = len(guest.text())
            host.do('centerview', f'weaponclean {PISTOL_SLOT}', 'wait 45', '+attack')
            try:
                deadline = time.monotonic() + 10
                while time.monotonic() < deadline:
                    log = re.sub(r'\^[0-9]', '', guest.text()[offset:])
                    if re.search(r'\bLate [^\r\n]+ Host\s*$', log, re.M):
                        break
                    time.sleep(.1)
                else:
                    raise AssertionError('The guest did not report a combat death')
            finally:
                host.do('-attack')
                guest.do('-attack')
        time.sleep(4)
        place(client, x, 0, 48, 90)
        restored[client.name] = settings(client)
        assert restored[client.name] == {**baseline[client.name], 'props': 2}, restored
        # Switch to each tool through ordinary weapon selection, without granting it again.
        client.do(f'weaponclean {PHYSGUN_SLOT}', 'wait 80', f'weaponclean {TOOLGUN_SLOT}', 'wait 80')

    for client, *_ in seats:
        before = settings(client)
        client.do('cmd jar_undo')
        time.sleep(.6)
        after = settings(client)
        assert before['owned'] == 1 and after['owned'] == 0 and after['props'] == before['props'] - 1
    for client, *_ in seats:
        client.do('stoprecord')
    return dict(map='jar_skyrelay', before_death=baseline, after_respawn=restored)


class Frame(NamedTuple):
    time: int
    slot: int
    life: int
    health: int
    max_health: int
    dead: int
    inventory: int
    physgun: int
    toolgun: int
    rocket: int
    prism: int
    weapon: int
    held: int
    props: tuple


def compare_respawn(reader, run):
    result = {}
    rosters = []
    log = (run / 'games.log').read_text(encoding='utf-8', errors='replace')
    kills = re.findall(r'Kill: (\d+ \d+) \d+: [^\n]*? by (\w+)', log)
    assert kills == [('0 0', 'MOD_SUICIDE'), ('0 1', 'MOD_BRYAR_PISTOL')], kills
    for slot, (name, health) in enumerate((('Host', 37), ('Late', 43))):
        demo = next(run.glob(name + '-respawn.dm_*'))
        output = subprocess.check_output([str(reader), '--respawn-demo', str(demo)], text=True)
        rows = []
        for line in output.splitlines():
            values = list(map(int, line.split()))
            rows.append(Frame(*values[:13], tuple(values[13:])))
        first = rows[0]
        assert all(row.slot == slot for row in rows)
        assert [n for n, _ in groupby(r.life for r in rows)] == [first.life, first.life+1]
        assert first.physgun and first.toolgun and not (first.rocket or first.prism)
        armed = next(row for row in rows if row.life == first.life and row.health == health
                     and not row.dead and row.physgun and row.toolgun and row.rocket and row.prism)
        dying = [row for row in rows if row.time > armed.time and row.dead and row.health <= 0]
        assert dying, (name, 'no dead player snapshots')
        alive = [row for row in rows if row.life != first.life and not row.dead]
        spawn = alive[0]
        assert spawn.time > dying[-1].time and spawn.health == 125 and spawn.max_health == 100, spawn
        assert all(row.inventory == first.inventory and row.held == -1 for row in alive)
        assert {PHYSGUN_SLOT, TOOLGUN_SLOT} <= {row.weapon for row in alive}, (name, 'could not switch to both retained tools')
        props = spawn.props
        assert len(props) == 2 and all(row.props == props for row in dying)
        assert not rows[-1].props
        rosters.append({row.time: row.props for row in rows})
        result[name] = dict(before_health=armed.health, respawn_health=spawn.health, before_life=first.life,
                            after_life=spawn.life, baseline_inventory=first.inventory, respawn_inventory=spawn.inventory,
                            props_through_death=props, snapshots=len(rows))
        if name == 'Late':
            grips = [row for row in rows if armed.time <= row.time < dying[0].time and row.held in props]
            assert grips and dying[0].time-grips[-1].time <= 150, 'guest did not hold the crate up to death'
            assert all(row.held == -1 for row in dying), 'dead player retained a Physgun hold'
            result[name]['released_crate'] = grips[-1].held
    common = sorted(rosters[0].keys() & rosters[1].keys())
    assert common and all(rosters[0][t] == rosters[1][t] for t in common)
    both = result['Host']['props_through_death']
    assert both == result['Late']['props_through_death']
    host_crate = next(props[0] for props in rosters[0].values() if len(props) == 1)
    guest_crate, = (p for p in both if p != host_crate)
    assert result['Late']['released_crate'] == guest_crate
    visible = [rosters[0][t] for t in common]
    assert [props for props, _ in groupby(visible[visible.index(both):])] == [both, (guest_crate,), ()]
    result['shared_snapshots'] = len(common)
    return result
