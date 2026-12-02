"""Check how a running multiplayer server applies client and host rate settings."""
import json
import re
import time
from statistics import median


def received_traffic(log, elapsed, limit):
    packets = re.findall(r'client recv\s+(\d+) : s=\d+( fragment=)?', log)
    # The engine logs UDP payload lengths. The graphical harness uses IPv4.
    wire_bytes = sum(int(size) + 28 for size, _ in packets)
    fragments = sum(bool(fragment) for _, fragment in packets)
    assert fragments and wire_bytes <= limit * elapsed + 2 * 1500, (len(packets), wire_bytes, elapsed, limit)
    return dict(seconds=round(elapsed, 3), datagrams=len(packets), fragments=fragments,
                ipv4_bytes=wire_bytes, ipv4_bytes_per_second=round(wire_bytes / elapsed))


def exercise_rates(mod, profile, run, stack, player, free_port, crowd_world):
    port = free_port()
    host = player('Host', mod, profile / 'host', run, port, 'devmap gm_flatgrass')
    stack.callback(host.close)
    host.ready()
    host.do('sv_lanForceRate 0', 'sv_ratePolicy 2', 'sv_minRate 0', 'sv_maxRate 0',
            'sv_snapsPolicy 2', 'sv_snapsMin 1', 'sv_snapsMax 40', 'notarget', 'god',
            'setviewpos 0 4900 -464 90', 'jar_world_clear', 'jar_world_save seed')
    worlds = host.profile / 'jar/worlds'
    seed = (worlds / 'seed.0.jrw').read_bytes()
    (worlds / 'rate_test.0.jrw').write_bytes(crowd_world(seed, 48, 16, offset=(0, 6000, -512)))
    host.do('jar_world_load rate_test')
    host.wait('Loaded rate_test revision 1: 112 objects')
    guest = player('Late', mod, profile / 'guest', run, free_port(), f'rate 25000\nconnect 127.0.0.1:{port}')
    stack.callback(guest.close)
    guest.ready()
    guest.do('notarget', 'god', 'setviewpos 40 4900 -464 90')
    rates, traffic = {}, {}

    def check(label, expected):
        deadline = time.monotonic() + 6
        while True:
            offset = len(host.text())
            host.do('status notrunc')
            status = re.sub(r'\^[0-9]', '', host.text()[offset:])
            row = re.search(r'\bLate\s+\S+\s+(\d+)\s*$', status, re.M)
            if row and int(row[1]) == expected:
                rates[label] = expected
                return
            assert time.monotonic() < deadline, (label, expected, status[-500:])

    def record(label, limit):
        time.sleep(2)
        guest.record(label)
        time.sleep(1)
        guest.do('showpackets 1')
        offset = len(guest.text())
        start = time.monotonic()
        time.sleep(10)
        log = guest.text()[offset:]
        traffic[label] = received_traffic(log, time.monotonic() - start, limit)
        guest.do('showpackets 0', 'stoprecord')

    check('join_without_ceiling', 25000)
    host.do('sv_maxRate 10000')
    check('cap', 10000)
    record('cap', 10000)
    host.do('sv_maxRate 18000')
    check('raised', 18000)
    host.do('sv_maxRate 0')
    check('removed', 25000)
    record('removed', 25000)
    assert traffic['removed']['ipv4_bytes_per_second'] > 11000, traffic['removed']
    guest.do('rate 12000')
    check('client_requested', 12000)
    host.do('sv_minRate 18000')
    check('floor', 18000)
    host.do('sv_minRate 0')
    check('floor_removed', 12000)
    host.do('sv_clientRate 32000', 'sv_ratePolicy 1')
    check('fixed', 32000)
    host.do('sv_ratePolicy 2')
    check('client_policy_restored', 12000)
    host.do('sv_lanForceRate 1')
    check('lan_override', 100000)
    host.do('sv_lanForceRate 0')
    check('lan_override_removed', 12000)
    guest.do('rate 100000', 'snaps 5')
    check('five_snaps', 100000)
    record('five_snaps', 100000)
    host.do('jar_world_clear')
    return dict(rates=rates, traffic=traffic)


def compare_rates(reader, run, read_demo, roster, props):
    phases = json.loads((run / 'observations.json').read_text())
    result = {}
    for label in phases['traffic']:
        frames = read_demo(reader, next(run.glob(f'Late-{label}.dm_*')))
        ticks = sorted(frames)
        assert len(ticks) >= 5 and ticks[-1] - ticks[0] >= 8000, label
        assert all(len(roster(f)) == 96 and len(props(f)) == 16 for f in frames.values()), label
        gaps = [b - a for a, b in zip(ticks, ticks[1:])]
        if label == 'five_snaps':
            assert min(gaps) >= 200 and median(gaps) <= 225, (min(gaps), median(gaps))
        result[label] = dict(snapshots=len(ticks), minimum_gap_ms=min(gaps), median_gap_ms=median(gaps))
    return dict(late_joined_existing_96_npcs=True, snapshots=result)
