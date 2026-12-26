"""Compare campaign shot selection and native snapshots on two loopback clients."""
from copy import copy
import json
import re
import time
import uuid

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send


# Independent reference vectors for the full retail MP pool at seed 73.
CYCLE = (
    'bowcaster-volley-3', 'blaster-primary', 'blaster-pistol-charged-3',
    'blaster-pistol-primary', 'disruptor-charged-beam-2', 'flechette-scatter',
    'bowcaster-bounce', 'bowcaster-volley-1', 'blaster-pistol-charged-5',
    'blaster-pistol-charged-2', 'disruptor-charged-beam-4', 'disruptor-charged-beam-1',
    'demp-bolt', 'bowcaster-volley-5', 'blaster-alt', 'blaster-pistol-charged-4',
    'blaster-pistol-charged-1', 'disruptor-charged-beam-3', 'disruptor-beam', 'repeater-bolt',
)
TRACE = re.compile(r'Campaign shot player=(\d+) mode=(\d) sequence=(\d+) source=([^ ]+) chosen=([\w-]+)')


def pack(client):
    return tuple(map(int, client[2].request('campaignpack').split()[1:]))


def payload(name):
    """Native snapshot kind, weapon, projectile count, alt flag and charge."""
    if name == 'disruptor-beam':
        return 'beam', 0, 1, 0, 0
    if name.startswith('disruptor-charged-'):
        return 'sniper', 0, 1, 0, 0
    if name.startswith('blaster-pistol-'):
        tier = int(name[-1]) if name[-1].isdigit() else 0
        return 'missile', 4, 1, int(tier > 0), tier
    if name.startswith('bowcaster-volley-'):
        # Native MP encodes the charged volley with EF_ALT_FIRING.
        return 'missile', 7, int(name[-1]), 1, 0
    weapon, count = {
        'blaster-primary': (5, 1), 'blaster-alt': (5, 1), 'bowcaster-bounce': (7, 1),
        'repeater-bolt': (8, 1), 'demp-bolt': (9, 1), 'flechette-scatter': (10, 5),
    }[name]
    return 'missile', weapon, count, int(name == 'blaster-alt'), 0


def effects(client):
    return {tuple(row) for row in frame(client)[2] if row[0] in ('beam', 'sniper', 'missile')}


class Shots(Party):
    def __init__(self, server, mode):
        super().__init__(server, 1)
        self.mode = mode
        self.sequence = 0
        self.history = []
        self.ready(0)

    def join_guest(self):
        guest = self.server.join('Crew1', ('kyle/default', 'single_1', '4', '2'))
        self.clients.append(guest)
        self.frames.append(0)
        guest[2].request('watchlife')
        guest[2].request('arsenal')
        self.pump(.7)
        self.ready(1)

    def aim(self, seat, trigger):
        x, y, z = player_origin(self.latest[seat])
        # Fire away from the other seat, above the fixture's flat floor.
        sign = 1
        if len(self.clients) == 2 and x < player_origin(self.latest[1-seat])[0]:
            sign = -1
        return f'gunshot 5 {trigger} {x + sign*3000} {y} {z+310} 0 0 0 50'

    def ready(self, seat):
        self.controller = seat
        self.hold(self.aim(seat, 0), .9)
        weapon, inventory, _ = frame(self.clients[seat])
        assert weapon == 5 and inventory & (1 << 5), (seat, weapon, inventory)

    def shot(self, seat, expected, trigger=1):
        kind, weapon, count, alt, tier = payload(expected)
        before = [pack(c) for c in self.clients]
        previous = [effects(c) for c in self.clients]
        observed = [set() for c in self.clients]
        marker = len(self.log())
        self.controller = seat
        self.command = self.aim(seat, trigger)
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            self.pump(.018)
            paid = pack(self.clients[seat])[0] < before[seat][0]
            if paid:
                self.command = 'move 0 0 0'
            for i, client in enumerate(self.clients):
                for row in effects(client) - previous[i]:
                    if row[0] == kind:
                        observed[i].add(row)
            if paid and all(len(rows) >= count for rows in observed):
                break
        self.command = 'move 0 0 0'
        self.pump(.42)
        trace = TRACE.findall(self.log()[marker:])
        source = 'WP_BLASTER/' + ('alternate' if trigger == 2 else 'primary')
        expected_trace = [] if self.mode is None else [
            (str(seat), str(self.mode), str(self.sequence), source, expected)]
        assert trace == expected_trace, (trace, expected_trace)
        if self.mode:
            self.sequence += 1
        assert all(rows == observed[0] for rows in observed), (expected, observed)
        assert len(observed[0]) == count, (expected, observed)
        for row in observed[0]:
            if kind == 'missile':
                assert (int(row[2]), int(row[12]), int(row[13])) == (weapon, alt, tier), row
            else:
                assert int(row[8]) == seat, row
        after = [pack(c) for c in self.clients]
        for i, client in enumerate(self.clients):
            cost = (3 if trigger == 2 else 2) if i == seat else 0
            assert after[i] == (before[i][0]-cost, *before[i][1:]), (before, after)
            assert frame(client)[0] == 5, (i, frame(client))
        self.history.append(dict(seat=seat, trigger=trigger, expected=expected, trace=trace,
                                 before=before, after=after, snapshots=[sorted(rows) for rows in observed]))
        (self.server.results / 'shots.json').write_text(json.dumps(self.history, indent=2) + '\n')

    def save(self, slot):
        self.offset += len(self.log())
        send(self.lead, f'campaign jar_campaign_save {slot}')
        self.pump(10, f'Campaign checkpoint saved {slot},')
        self.pump(.3)
        return self.sequence, [pack(c) for c in self.clients]

    def load(self, slot, bookmark):
        self.offset += len(self.log())
        send(self.lead, f'campaign jar_campaign_load {slot}')
        self.pump(30, f'Campaign checkpoint restored {slot}, 2 returning, 2 players')
        self.pump(.7)
        self.sequence, saved = bookmark
        assert [pack(c) for c in self.clients] == saved
        assert all(frame(c)[0] == 5 for c in self.clients)


def exercise(args, seed, mode, fps):
    name = 't1_fatal'
    trial = copy(args)
    trial.players = 2
    trial.results = args.results / f'seed-{seed}-mode-{mode}-{fps}hz'
    remix = None if mode is None else f'64:{seed}:{mode}'
    with mission(trial, name, fixture=lambda mod: arena(mod, name, []),
                 remix=remix, sv_fps=fps, cheats=False) as server:
        p = Shots(server, mode)
        if mode is None:
            assert 'Campaign shot catalog' not in p.log()
            p.shot(0, 'blaster-primary')
            p.join_guest()
            p.shot(1, 'blaster-alt', 2)
        elif mode == 0:
            assert f'Campaign shot catalog seed={seed} mode=0 variants=20' in p.log()
            primary, other = ('disruptor-charged-beam-3', 'bowcaster-bounce') if seed == 73 else (
                'repeater-bolt', 'bowcaster-volley-3')
            p.shot(0, primary)
            p.join_guest()
            p.shot(1, primary)
            p.shot(0, other, 2)
            if seed == 73:
                saved = p.save(2)
                p.shot(1, other, 2)
                p.load(2, saved)
                p.shot(1, other, 2)
        else:
            assert f'Campaign shot catalog seed={seed} mode=1 variants=20' in p.log()
            p.shot(0, CYCLE[0])
            p.join_guest()
            p.shot(1, CYCLE[1])
            p.shot(0, CYCLE[2], 2)
            saved = p.save(2)
            p.shot(1, CYCLE[3])
            p.load(2, saved)
            # Load and immediately re-save before firing. The SP implementation
            # once lost its sequence marker on this exact path.
            copied = p.save(3)
            p.load(3, copied)
            for index in range(3, len(CYCLE) + 1):
                p.shot(index % 2, CYCLE[index % len(CYCLE)])
            p.offset += len(p.log())
            send(p.lead, 'campaign jar_campaign_restart')
            p.pump(10, f'Campaign restarting {name} from mission entry')
            p.pump(30, f'Campaign ready {name}, 2 places')
            p.pump(1.5)
            p.sequence = 0
            p.ready(0)
            p.ready(1)
            p.shot(1, CYCLE[0])
        print('Campaign shots', remix or 'off', fps, len(p.history), 'verified events', flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.results /= 'campaign-shots-' + uuid.uuid4().hex[:12]
    print(options.results, flush=True)
    for case in ((0, None, 40), (73, 0, 40), (74, 0, 30), (73, 1, 40)):
        exercise(options, *case)
