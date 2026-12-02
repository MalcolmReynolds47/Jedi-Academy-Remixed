"""Exercise the multiplayer prop limit through a connected player's Duplicator and spawn card."""
import time
from statistics import median

from mp_listen_platforms import listen_players, place
from mp_listen_prop_grip import frames, write_grip_scene
from mp_world_smoke import decode


def exercise_prop_limit(mod, profile, run, stack, player, free_port):
    host, guest = listen_players(mod, profile, run, stack, player, free_port)
    sequence = []
    cargo_crate = 24888884

    def check_count(action, expected):
        start = len(host.text())
        host.do('jar_world_status')
        reply = host.text()[start:]
        assert f'World: {expected} objects, 0 attachments, 0 pending native members' in reply, (action, reply)
        sequence.append((action, expected))

    def shot(button, expected):
        start = len(guest.text())
        guest.do('+' + button, 'wait 6', '-' + button)
        deadline = time.monotonic() + 6
        while expected not in guest.text()[start:]:
            assert time.monotonic() < deadline, (expected, guest.text()[start:][-500:])
            time.sleep(.1)

    def aim_at_ground(y):
        place(guest, -750, y, 48, 0)
        guest.do('centerview', 'cl_pitchspeed 110', '+lookdown', 'wait 32', '-lookdown')

    place(host, -850, -850, 48, 60)
    place(guest, -750, -500, 48, 0)
    host.do('jar_world_clear', 'jar_world_save seed')
    worlds = host.profile / 'jar/worlds'
    # Only the source crate and player creations are in the work area.
    distant = tuple((5000 + 96*(i % 64), 5000 + 96*(i // 64), 12000) for i in range(4093))
    write_grip_scene(worlds, catalog=cargo_crate, other_positions=distant)
    host.do('jar_world_load grip')
    check_count('loaded', 4094)
    guest.do('centerview', 'cmd jar_tool 3')
    time.sleep(1.3)
    shot('altattack', 'Copied 1 objects')
    aim_at_ground(-650)
    shot('attack', 'Pasted 1 objects')
    check_count('guest_paste', 4095)
    aim_at_ground(-850)
    guest.do(f'cmd jar_spawn {cargo_crate}')
    time.sleep(.6)
    check_count('guest_spawn_card', 4096)
    for client in (host, guest):
        client.record('atlimit')
    time.sleep(4)
    for client in (host, guest):
        client.do('stoprecord')

    aim_at_ground(-450)
    shot('attack', 'Not enough entity, NPC, attachment or model capacity')
    check_count('over_limit_paste_refused', 4096)
    guest.do('jar_undo')
    time.sleep(.4)
    check_count('undo_after_refusal', 4095)
    shot('attack', 'Pasted 1 objects')
    check_count('space_reused', 4096)
    for _ in range(2):
        guest.do('jar_undo')
        time.sleep(.4)
    check_count('both_pastes_undone', 4094)
    host.do('jar_world_save survivors')
    nodes = decode(worlds / 'survivors.0.jrw')['nodes']
    assert len(nodes) == 4094 and all(n[0] == cargo_crate for n in nodes)
    assert {tuple(n[7:10]) for n in nodes} == {(-550, -490, 18), *distant}
    host.do('jar_world_clear')
    check_count('clear', 0)
    host.do('jar_world_load survivors')
    check_count('reload', 4094)
    host.do('jar_world_clear')
    check_count('final_clear', 0)
    return dict(map='gm_flatgrass', stages=sequence)


def compare_prop_limit(tool, run):
    host, guest = (frames(tool, next(run.glob(f'{peer}-atlimit.dm_*'))) for peer in ('Host', 'Late'))
    common = sorted(host.keys() & guest.keys())
    assert len(common) >= 5, common
    for stamp in common:
        local = [{n: pose for n, pose in track[stamp][4].items() if pose[2] < 1000}
                 for track in (host, guest)]
        assert local[0] == local[1] and len(local[0]) == 3, stamp
    cadence = {}
    for name, track in (('host', host), ('guest', guest)):
        ticks = sorted(track)
        cadence[name] = median(b-a for a, b in zip(ticks, ticks[1:]))
    return dict(shared_snapshots=len(common), local_props_replicated=3, median_snapshot_gap_ms=cadence)
