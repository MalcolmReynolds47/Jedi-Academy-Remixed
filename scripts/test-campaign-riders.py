"""Check Zonju's mounted ambushes on a local multiplayer campaign server.

Use a production-format mission save and real player input on the first
ramp. The canyon cases position a guest beyond the midpoint. Long trials
protect the observer. No NPC, vehicle or script is forced.
"""
import argparse
import json
import math
from pathlib import Path
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import Party, mission
from mp_network_smoke import send


class Ambush(Party):
    def setup(self, size):
        self.controller = size - 1
        self.observer = self.clients[self.controller]
        for c in self.clients:
            c[2].request('mounts')
        self.pump(65, 'Campaign scene idle')
        assert 'SET_OBJECTIVE_SHOW T2_TRIP_OBJ1' in self.log()
        self.pump(.4)

    def inspect(self, i):
        _, seat, mounts = self.clients[i][2].request('mounts').split()
        frame = self.clients[i][2].request('arsenal').split()[3]
        links = {}
        if mounts != '-':
            for token in mounts.split(';'):
                n, paired, owner = map(int, token.split(','))
                links[n] = (paired, owner)
        actors, bikes, shots, firing = {}, set(), 0, False
        for token in frame.split(';'):
            row = token.split(',')
            if row[0] == 'missile' and row[2] == '5':  # WP_BLASTER
                shots += 1
            if row[0] != 'npc' or int(row[14]) & 258:  # EF_DEAD | EF_NODRAW
                continue
            n = int(row[1])
            actors[n] = tuple(float(x) for x in row[5:8])
            if row[9] == '53':  # CLASS_VEHICLE
                bikes.add(n)
            elif n in links and int(row[14]) & 512:  # EF_FIRING
                firing = True
        pairs = {}
        for bike in bikes.intersection(links):
            tag, pilot = links[bike]
            if pilot in actors and tag == pilot + 1 and links.get(pilot) == (bike, bike):
                assert math.dist(actors[pilot], actors[bike]) < 64
                pairs[pilot] = (bike, actors[bike])
        state = self.latest[i]
        return dict(clock=int(state[1]), hp=int(state[4]), seat=int(seat),
                    observer=tuple(float(x) for x in state[19].split(',')[:3]),
                    bikes=len(bikes), pairs=pairs, shots=shots, firing=firing)

    def capture(self, duration, stop=None):
        samples = []
        deadline = time.monotonic() + duration * 2 + 8
        while True:
            assert time.monotonic() < deadline, samples[-1:]
            self.pump(.075)
            data = self.inspect(self.controller)
            samples.append(data)
            if stop and stop(data):
                return samples
            if data['clock'] - samples[0]['clock'] >= 1000 * duration:
                assert not stop, samples[-1:]
                return samples


def opening(p):
    # Use the actual lead bike to cross the opening ramp trigger.
    p.controller = 0
    p.observer = p.lead
    p.pump(.3)
    start = p.inspect(0)
    assert start['seat'] and not start['pairs'], start
    p.hold('look -5568 -20000 1724', .4)
    p.command = 'move 127 0 0'
    frames = p.capture(5, lambda s: s['observer'][1] > -21800)
    p.hold('move -127 0 0', .65)
    frames += p.capture(7)
    last = frames[-1]
    guest = p.inspect(len(p.clients) - 1)
    assert len(last['pairs']) == 2 and last['seat'] == start['seat'], last
    assert set(guest['pairs']) == set(last['pairs']), (last, guest)
    assert any(s['shots'] and s['firing'] for s in frames)
    travel = []
    for pilot, (bike, pos) in last['pairs'].items():
        assert bike != start['seat']
        origin = next(s['pairs'][pilot][1] for s in frames if pilot in s['pairs'])
        travel.append(round(math.dist(pos, origin)))
    assert min(travel) > 1500, travel
    return dict(lead_seat=start['seat'], shared_pilots=sorted(guest['pairs']), travel=travel)


def depart(p):
    # Ride out the full population. After the whole party has left, the
    # server should retire those pursuers and allow a new ambush.
    send(p.observer, 'god')
    send(p.observer, 'setviewpos -17200 1700 1496 -90')
    chase = p.capture(25, lambda s: len(s['pairs']) == 3)[-1]
    send(p.observer, 'setviewpos -6016 -22328 1728 90')
    p.pump(24)
    assert not p.inspect(p.controller)['pairs']
    send(p.observer, 'setviewpos -17200 1700 1496 -90')
    again = p.capture(7, lambda s: bool(s['pairs']))[-1]
    count = p.log().count('Script scripts/common/mad_at_player executed by NPC swoop_rider')
    assert count == 4 and len(again['pairs']) == 1, (count, again)
    return dict(waves=count, seen=len(chase['pairs']), second=len(again['pairs']))


def watch(p):
    send(p.observer, 'god')
    send(p.observer, 'setviewpos -17200 2080 1496 123')
    p.pump(.6)
    p.hold('look -18328 3304 1490', .45)
    # Enter the trigger backwards, keeping both spawn points in sight.
    p.command = 'move -127 0 0'
    p.capture(8, lambda s: s['observer'][1] < 1760)
    p.hold('look -18328 3304 1490', 1.5)
    visible = p.inspect(p.controller)
    assert not visible['bikes'] and 'mad_at_player executed' not in p.log(), visible
    p.hold('look -17000 725 1490', .35)
    frames = p.capture(25)
    pressure = max(len(t['pairs']) for t in frames)
    assert pressure == 3 and max(t['bikes'] for t in frames) == 3, pressure
    first = next(t for t in frames if t['pairs'])
    pilot = next(iter(first['pairs']))
    path = [t['pairs'][pilot][1] for t in frames if pilot in t['pairs']]
    distance = max(math.dist(path[0], pos) for pos in path)
    assert distance > 1200, distance
    shots = sum(t['shots'] > 0 for t in frames)
    assert shots and any(t['firing'] for t in frames)
    return dict(visible_ambushes=visible['bikes'], peak_pairs=pressure,
                travel=round(distance), shot_frames=shots, observed_ms=frames[-1]['clock'] - frames[0]['clock'])


def resume(p):
    send(p.observer, 'setviewpos -17200 1700 1496 -90')
    arrival = p.capture(6, lambda s: bool(s['pairs']))[-1]
    initial = next(iter(arrival['pairs'].values()))[1]
    observed = p.capture(6, lambda s: any(math.dist(x, initial) > 260 for _, x in s['pairs'].values()))[-1]
    send(p.lead, 'campaign jar_campaign_save 1')
    p.pump(15, 'Campaign checkpoint saved 1,')
    p.pump(.2)
    send(p.lead, 'campaign jar_campaign_load 1')
    p.pump(35, 'Campaign checkpoint restored 1,')
    p.pump(.5)
    recovered = p.capture(3, lambda s: bool(s['pairs']))[-1]
    assert len(recovered['pairs']) == 1, recovered
    shots = p.capture(6, lambda s: bool(s['shots'] or s['firing']))
    hit = p.capture(9, lambda s: s['hp'] < 100)[-1]
    assert hit['pairs'] and shots[-1]['pairs'], hit
    return dict(before=observed['pairs'], after=recovered['pairs'], hit_hp=hit['hp'])


def main():
    cases = {'opening': opening, 'depart': depart, 'watch': watch, 'resume': resume}
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=(2, 3, 4), default=2)
    parser.add_argument('--case', choices=cases, default='watch')
    args = parser.parse_args()
    args.results.mkdir(parents=True, exist_ok=True)
    with mission(args, 't2_trip') as server:
        party = Ambush(server, args.players, allow_down=True)
        party.setup(args.players)
        result = cases[args.case](party)
        assert 'Campaign failed' not in party.log() and all(party.frames)
        report = dict(case=args.case, frames=party.frames, **result)
        print(report, flush=True)
        (args.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')


if __name__ == '__main__':
    ensure_test_desktop()
    require_private_desktop()
    main()
