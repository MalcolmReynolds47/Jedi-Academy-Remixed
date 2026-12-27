"""Compare real campaign NPC clashes and ordinary two-player FFA over loopback.

Use the private desktop and disposable server homes from mp_campaign_play.
Only map setup, placement and survival are assisted. Inputs, blade samples,
combat decisions, events and player/entity snapshots come from the game.
"""
import argparse
import collections
import copy
import json
import math
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import CONTACT, Party, arena, blade_vectors, mission
from mp_network_smoke import OOB, SECTION_MAP, send
from mp_scenario_server import scenario


class PacketQueue:
    """Delay by whole datagrams, then drop a fixed subset before delivery."""
    def __init__(self, depth, interval):
        self.depth, self.interval = depth, interval
        self.pending = collections.deque()
        self.received = self.dropped = 0
        self.times = []

    def push(self, data):
        now = time.monotonic()
        self.received += 1
        self.pending.append((now, data))
        if len(self.pending) <= self.depth:
            return None
        start, ready = self.pending.popleft()
        if (self.received-self.depth) % self.interval == 0:
            self.dropped += 1
            return None
        self.times.append((now-start)*1000)
        return ready

    def report(self):
        assert self.dropped > 0 and len(self.times) > 20
        assert self.received == self.dropped + len(self.times) + len(self.pending)
        times = sorted(self.times)
        return dict(delivered=len(times), dropped=self.dropped, queued=len(self.pending),
                    median_ms=round(times[len(times)//2], 2), p95_ms=round(times[95*len(times)//100], 2))


class GuestLink:
    """Only affect the guest's already connected loopback socket during combat."""
    def __init__(self, sock, rate):
        assert sock.getpeername()[0] == '127.0.0.1'
        self.sock = sock
        self.snapshots = PacketQueue(max(1, round(rate*.05)), 13)
        self.commands = PacketQueue(2, 17)

    def fileno(self):
        return self.sock.fileno()

    def send(self, data):
        ready = self.commands.push(data)
        if ready is not None:
            sent = self.sock.send(ready)
            assert sent == len(ready)
        return len(data)

    def recv(self, size):
        # Party.pump ignores out-of-band packets. Never feed placeholders
        # to the delta decoder, and leave actual out-of-band data alone.
        data = self.sock.recv(size)
        if data.startswith(OOB):
            return data
        return self.snapshots.push(data) or OOB


class Duel(Party):
    def __init__(self, server):
        self.inputs = ['move 0 0 0'] * 2
        super().__init__(server, 2)
        self.states = [{}, {}]
        for client in self.clients:
            client[2].request('saberstate')
            send(client, 'god')

    def action(self, n):
        return self.inputs[n]

    def record(self):
        for seat, client in enumerate(self.clients):
            stamp = int(self.latest[seat][1])
            if stamp in self.states[seat]:
                continue
            row = client[2].request('saberstate').split()
            assert row[0] == 'saberstate' and int(row[1]) == stamp and int(row[3]) == seat, row
            actors = {seat: (int(row[4]), row[5], int(row[8]))}
            events = []
            for entry in row[10].split(';') if row[10] != '-' else []:
                fields = entry.split(',')
                if fields[0] == 'actor':
                    actors.setdefault(int(fields[1]), (int(fields[2]), fields[3], int(fields[4])))
                else:
                    events.append(entry)
            self.states[seat][stamp] = dict(cmd=int(row[2]), blocked=int(row[6]), remaining=int(row[7]),
                                            torso=int(row[9]), actors=actors, events=events)

    def position_of(self, n):
        return tuple(map(float, self.latest[n][19].split(',')[:3]))

    def fight(self, campaign, elapsed):
        phase = int(elapsed / 1.6) % 4
        for seat in ([1] if campaign else [0, 1]):
            if campaign:
                targets = [r for r in frame(self.clients[seat])[2] if r[0] == 'npc' and r[2] == '3']
                if not targets:
                    continue
                target = tuple(map(float, targets[0][5:8]))
            else:
                target = self.position_of(1-seat)
            x, y, z = target
            distance = math.dist(self.position_of(seat), target)
            # Alternate the aggressor, then let both players cut together.
            attack = int(phase == seat or phase >= 2)
            forward = 105 if distance > 65 else 45 if distance > 51 else -38 if distance < 35 else 0
            side = (23 if phase % 2 else -23) if attack and distance < 74 else 0
            self.inputs[seat] = f'gunshot 3 {attack} {x} {y} {z+19} {forward} {side} 0'


def evidence(states, log):
    """Match independent viewpoints by tick and compare actual command time with recovery."""
    events = [{event for s in frames.values() for event in s['events']} for frames in states]
    common = events[0] & events[1]
    seen = collections.Counter()
    matched = []
    timers = []
    for seat, frames in enumerate(states):
        previous = None
        for stamp, state in frames.items():
            move, name, anim = state['actors'][seat]
            seen[f'{seat}:{name}'] += 1
            remote = states[1-seat].get(stamp, {}).get('actors', {}).get(seat)
            if remote and remote[0] == move and remote[2] == anim and name != 'other':
                matched.append((seat, stamp, name))
            if previous and not state['blocked'] and not previous['blocked'] and name != 'other':
                dt = state['cmd'] - previous['cmd']
                decrease = previous['remaining'] - state['remaining']
                if (previous['actors'][seat] == state['actors'][seat] and
                        0 < dt <= 100 and state['remaining'] > 0 and abs(dt-decrease) <= 1):
                    timers.append((seat, stamp, name, dt, previous['remaining'], state['remaining']))
            previous = state
    contacts = CONTACT.findall(log)
    reactions = []
    for contact in contacts:
        when = int(contact[6])
        assert 0 <= float(contact[7]) <= 1, contact
        # Player state can be queued one tick before entity state is rebuilt.
        for who, before, after, blocked in ((0, 8, 9, 12), (3, 10, 11, 13)):
            actor, move = int(contact[who]), int(contact[after])
            if contact[before] == contact[after] or contact[blocked] != '1':
                continue
            samples = []
            for frames in states:
                samples.append(next(((t-when, s['actors'][actor][1]) for t, s in frames.items()
                                     if when <= t <= when+250 and actor in s['actors']
                                     and s['actors'][actor][0] == move), None))
            if all(samples) and samples[0][1] == samples[1][1] != 'other':
                reactions.append((when, actor, move, samples[0][1], samples[0][0], samples[1][0]))
    # Distinguish blade-to-blade events, cuts on another player, and hits
    # against scenery. Only the first two demonstrate a PvP exchange.
    pvp_hits = sum(fields[0] == 'hit' and set(fields[2:4]) == {'0', '1'}
                   for fields in (event.split(',') for event in common))
    reaction_timers = [row for row in timers if row[2] != 'cut']
    return dict(frames=list(map(len, states)), directions=seen, contacts=len(contacts), reactions=reactions,
                clashes=sum(event.startswith('clash,') for event in common),
                hits=sum(event.startswith('hit,') for event in common),
                pvp_hits=pvp_hits, mirrored=matched, countdowns=timers, reaction_timers=reaction_timers)


def verify(result, campaign):
    assert all(n > 20 for n in result['frames']), result['frames']
    assert result['countdowns'], 'No observed move counted down with player command time'
    if campaign:
        assert result['clashes'] and result['contacts'], 'No shared campaign saber clash'
        assert result['reactions'], 'Neither seat pair saw the selected response after a clash'
    else:
        assert not result['contacts'], 'Campaign resolver ran in FFA'
        assert result['clashes'] or result['pvp_hits'], 'No common PvP hit event in FFA'
        assert {s for s, t, name in result['mirrored'] if name == 'cut'} == {0, 1}, 'Missing PvP cuts'


def run(options, mode, rate):
    campaign = mode == 'campaign'
    name = 'hoth3' if campaign else SECTION_MAP

    def setup(mod):
        actors = [('spawner', '"NPC_type" "RebornMaster" "NPC_targetname" "guard" "spawnflags" "1"', 965, 0)]
        arena(mod, name, actors if campaign else [])

    trial = copy.copy(options)
    trial.players = 4
    trial.results = options.results / f'{mode}-{rate}'
    settings = dict(sv_fps=rate)
    if campaign:
        match = mission(trial, name, fixture=setup, d_npcfreeze=1, g_npcspskill=2, **settings)
    else:
        match = scenario(trial.game_data, trial.build, trial.results, name, prepare=setup,
                         jar_sandbox=0, jar_campaign=0, developer=1, **settings)
    with match as server:
        # Keep +devmap below the engine's startup command limit.
        server.command('set d_saberSPStyleDamage 1')
        if campaign:
            server.command('set g_saberLocking 0')
        party = Duel(server)
        host, guest = party.clients
        send(host, 'setviewpos 1300 300 25 225' if campaign else 'setviewpos 933 0 25 180')
        send(guest, 'setviewpos 870 0 25 0')
        if campaign:
            send(host, 'notarget')
        party.pump(.75)
        server.command('set d_JediAI 2' if options.vectors else 'set d_JediAI 1')
        if campaign:
            server.command('set g_saberDamageScale .025')
            server.command('set d_npcfreeze 0')
        if options.guest_link:
            link = GuestLink(guest[1], rate)
            party.clients[1] = (guest[0], link, *guest[2:])
        start = time.monotonic()
        sample = 6
        while (elapsed := time.monotonic()-start) < options.seconds:
            party.fight(campaign, elapsed)
            party.pump(.018)
            party.record()
            if elapsed >= sample and not (options.vectors and campaign):
                sample += 2
                result = evidence(party.states, party.log())
                if campaign and len(result['reactions']) >= 3 and result['clashes'] and result['reaction_timers']:
                    break
                if not campaign and result['clashes'] and result['countdowns'] and (
                        {s for s, t, name in result['mirrored'] if name == 'cut'} == {0, 1}):
                    break
        if options.vectors:
            server.command('set d_JediAI 0')
            party.pump(.25)
        log = party.log()
        result = evidence(party.states, log)
        if options.vectors:
            result['vectors'] = blade_vectors(log, campaign)
        if options.guest_link:
            result['link'] = dict(snapshots=link.snapshots.report(), commands=link.commands.report())
            print('Guest combat link', result['link'], flush=True)
        (server.results/'saber-frames.json').write_text(json.dumps(party.states) + '\n', encoding='utf8')
        (server.results/'saber-result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')
        print(mode, rate, result['frames'], 'shared clashes', result['clashes'], 'hits', result['hits'],
              'contacts', result['contacts'], 'reactions', result['reactions'][:6],
              'timers', len(result['countdowns']), 'recovery', result['reaction_timers'][:3], flush=True)
        verify(result, campaign)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError("This test requires assertions")
    ensure_test_desktop()
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--'+key, required=True, type=Path)
    parser.add_argument('--rates', nargs='+', choices=(20, 30, 40, 60), type=int, default=[40])
    parser.add_argument('--modes', nargs='+', choices=('campaign', 'ffa'), default=['campaign', 'ffa'])
    parser.add_argument('--seconds', type=int, choices=range(6, 61), default=28)
    parser.add_argument('--guest-link', action='store_true',
                        help='Buffer guest traffic during combat and drop every 13th snapshot datagram and 17th command packet')
    parser.add_argument('--vectors', action='store_true',
                        help='Record both blade trajectories for the full campaign duel and check each response')
    args = parser.parse_args()
    for mode in args.modes:
        for rate in args.rates:
            run(args, mode, rate)
