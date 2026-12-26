# SPDX-License-Identifier: GPL-2.0-only
"""Check a host reroll and a late guest's checkpoint over impaired loopback."""
import argparse
import json
from pathlib import Path
import re
import runpy
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import CAMPAIGN_VERSION, Party, mission
from mp_campaign_rules import party_items
from mp_network_smoke import send


HERE = Path(__file__).resolve().parent
GuestLink = runpy.run_path(str(HERE / 'test-mp-saber-contact.py'))['GuestLink']
pickups = runpy.run_path(str(HERE / 'test-campaign-pickups.py'))
MAP, SOURCES = pickups['NAME'], pickups['SOURCES']
FIXED, STOCK = pickups['CASES']['fixed']
WIDE = '39:74:1'
# Expected native classnames for the fixture's 16 loose items. Check the
# seed itself even if both peers and the host agree on a stale roll.
EXPECTED = {
    FIXED: ['weapon_concussion_rifle'] * 8 + list(SOURCES[8:]),
    WIDE: ['weapon_repeater', 'weapon_repeater', 'weapon_bowcaster', 'ammo_rockets',
           'ammo_powercell', 'weapon_trip_mine', 'weapon_demp2', 'weapon_disruptor',
           'ammo_rockets', 'weapon_blaster_pistol', 'weapon_det_pack', 'ammo_powercell',
           'weapon_rocket_launcher', 'weapon_repeater', 'weapon_blaster_pistol', 'ammo_metallic_bolts'],
}


class MapProbe:
    """Count active snapshots only after decoding a fresh map on this seat."""
    def __init__(self, probe, slot):
        self.probe, self.slot = probe, slot
        self.packet = probe.packet
        self.states = self.frames = 0
        self.expected = FIXED

    def request(self, command):
        reply = self.probe.request(command)
        if reply.startswith('gamestate '):
            row = reply.split()
            assert row[1] == MAP and int(row[3]) == self.slot and int(row[4]) > 0, row
            # Catch a stale initial value even if a later update repairs it.
            rules = self.probe.request('campaignrules').split()
            assert rules[:2] == ['campaignrules', self.expected], (self.slot, rules)
            self.states += 1
            self.frames = 0
        elif reply.startswith('snapshot '):
            assert int(reply.split()[2]) == self.slot
            self.frames += 1
        return reply


def inspect(p, rules, earned=False):
    log = p.log()
    applied = re.findall(r'Campaign randomizer flags (\d+) seed (\d+) mode (\d+) next shot', log)
    assert applied == [tuple(rules.split(':'))], applied
    rolls = pickups['CHOICE'].findall(log)
    assert len(rolls) == len({r[0] for r in rolls}) == len(SOURCES), rolls
    assert tuple(r[1] for r in rolls) == SOURCES
    choices = [r[2] for r in rolls]
    assert choices == EXPECTED[rules], (rules, choices)
    # Resolve native item IDs against the protected reference row in each
    # client's snapshot. A consumed weapon may persist as a placeholder.
    items = party_items(p.clients, rules)
    views = pickups['observe'](p, rules, False, earned)
    for seat, view in enumerate(views):
        expected = STOCK | ((1 << 15) if earned and seat == 1 else 0)
        assert view['inventory'] == expected and view['choices'] == choices[int(earned):], (seat, view)
        assert p.clients[seat][2].request('gameversion') == f'gameversion {CAMPAIGN_VERSION}'
    return dict(rules=rules, rolls=rolls, items=items, inventories=[v['inventory'] for v in views])


def transition(p, command, cue, rules):
    probes = [c[2] for c in p.clients]
    link = p.clients[1][1]
    queues = (link.commands, link.snapshots)
    before = [probe.states for probe in probes]
    loss = [q.dropped for q in queues]
    for probe in probes:
        probe.expected = rules
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_' + command)
    p.pump(25, cue)
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        p.pump(.15)
        states = [probe.states - old for probe, old in zip(probes, before)]
        frames = [probe.frames for probe in probes]
        drops = [q.dropped - old for q, old in zip(queues, loss)]
        if min(states) > 0 and min(frames) >= 12 and min(drops) > 0 and not p.entering:
            return dict(gamestates=states, activeFrames=frames, outboundDrops=drops[0], inboundDrops=drops[1])
    raise AssertionError((command, states, frames, drops, p.entering))


def restart_serial(p):
    rows = []
    for client in p.clients:
        log = Path(client[2].probe.log.name).read_text(encoding='utf8', errors='replace')
        rows.append(re.findall(r'jar_mission "(\d+) [^"]+" (\d+) ', log)[-1])
    (serial, owner), (other, guest) = rows
    assert int(serial) and serial == other and int(owner) & 28 == 24 and not int(guest) & 16, rows
    return serial


def trial(args):
    # Both the launch preference and its later edit conflict with the slot.
    with mission(args, MAP, fixture=pickups['setup'], remix=FIXED, jar_campaignRandom='39:97:1',
                 jar_hostCheats=1, sv_fps=40) as server:
        p = Party(server, 1)
        solo = inspect(p, FIXED)
        server.command('set jar_campaignRandom 1:999:0')
        name, sock, probe, info = server.join('Guest')
        probe.request('watchlife')
        probe.request('arsenal')
        # Keep the handshake intact. Delay and drop datagrams both ways
        # continuously from the late guest's first turn through both loads.
        link = GuestLink(sock, 40)
        p.clients.append((name, link, probe, info))
        p.frames.append(0)
        p.clients = [(n, s, MapProbe(w, meta['slot']), meta) for n, s, w, meta in p.clients]
        p.lead, guest = p.clients
        p.pump(1.8)
        assert min(c[2].frames for c in p.clients) >= 12
        assert link.commands.dropped and link.snapshots.dropped
        assert inspect(p, FIXED) == dict(solo, inventories=[STOCK, STOCK])
        send(guest, 'setviewpos 512 0 25 90')
        p.pump(.9)
        send(guest, 'setviewpos 250 -400 25 0')
        p.pump(.9)
        saved = inspect(p, FIXED, earned=True)
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(12, 'Campaign checkpoint saved 2')
        p.pump(.8)

        def manual():
            return {f.name: f.read_bytes() for f in (server.mod / 'campaign').glob('slot-2*')}

        files = manual()
        assert len(files) == 4
        restart = f'restart {restart_serial(p)} {WIDE}'
        send(guest, 'campaign jar_campaign_' + restart)
        p.pump(1)
        assert guest[2].request('pending') == '0' and 'Campaign restarting' not in p.log()
        assert inspect(p, FIXED, earned=True) == saved and manual() == files
        changed = transition(p, restart, 'Campaign ready ' + MAP, WIDE)
        assert p.log().count('Campaign restarting ' + MAP + ' from mission entry') == 1
        reroll = inspect(p, WIDE)
        assert reroll['rolls'] != saved['rolls'] and manual() == files
        cue = r'Campaign checkpoint restored 2, 2 returning, 2 players, leader 0\b'
        restored = transition(p, 'load 2', cue, FIXED)
        assert inspect(p, FIXED, earned=True) == saved and manual() == files
        return dict(saved=saved, reroll=reroll, restart=changed, restore=restored, frames=p.frames,
                    guestToServer=link.commands.report(), serverToGuest=link.snapshots.report())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + field, type=Path, required=True)
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Campaign checks require assertions')
    ensure_test_desktop()
    args.players = 2
    report = trial(args)
    (args.results / 'results.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print('Late join, reroll and checkpoint passed', report['restart'], report['restore'])
