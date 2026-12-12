"""Multiplayer transport arrival, pilot handoff and empty-seat cleanup."""
import time

from mp_listen_context_players import ContextWindow
from mp_listen_legacy_actors import prepare
from mp_listen_platforms import place
from mp_world_smoke import decode


def exercise_crew(mod, profile, run, stack, player, free_port):
    port = free_port()

    def connect(name, renderer):
        hosting = name == 'Host'
        entry = 'devmap gm_flatgrass' if hosting else f'connect 127.0.0.1:{port}'
        peer = player(name, mod, profile/name.lower(), run, port if hosting else free_port(),
                      entry, renderer='rdjar-mp-' + renderer,
                      startup={'in_nograb': 1, 'jar_sandbox': 1})
        stack.callback(peer.close)
        prepare(peer)
        peer.do('developer 1', 'exec jar-mp-controls.cfg', 'cg_draw2D 1', 'bind F8 "execq watch.cfg"')
        return peer

    def check_world(expected):
        start = len(host.text())
        host.do('jar_world_status')
        menu.wait_text(start, f'World: {expected} objects, 0 attachments')

    def use(peer):
        peer.do('+use', 'wait 5', '-use')
        time.sleep(2)

    def approach(peer):
        place(peer, -743, -500, 36, 0)
        peer.do('centerview')
        time.sleep(.5)
        use(peer)

    def capture(label):
        for peer in crew:
            peer.screenshot(label)

    host = connect('Host', 'vanilla')
    menu = ContextWindow(host, sync_mouse=True)
    host.do('god', 'notarget', 'g_doWarmup 0', 'jar_world_clear')
    place(host, -760, -500, 44, 0)
    time.sleep(1)
    host.do('centerview', 'wait 10', 'cmd jar_spawn 54684651')
    time.sleep(2)
    host.do('jar_world_save parked')
    node, = decode(host.profile/'jar/worlds/parked.0.jrw')['nodes']
    assert node[0] == 54684651
    check_world(1)
    place(host, -1300, -550, 201, 0, leave_in_noclip=True)
    host.do('centerview')

    # No protection on arrival. Expose a stationary player outside the hull
    # even when this run happens to choose a spawn hidden from the ship.
    pilot = connect('Pilot', 'rend2')
    passenger = connect('Passenger', 'vanilla')
    crew = host, pilot, passenger
    place(passenger, 670, -500, 49, 180)
    passenger.do('centerview')
    time.sleep(4)
    capture('arrival')
    # After the empty-ship check, isolate seat state from combat.
    for peer in (pilot, passenger):
        peer.do('god', 'notarget')
    place(passenger, -790, -270, 44, 0)
    for peer in crew:
        peer.record('crew')
    approach(pilot)
    capture('pilot')
    approach(passenger)
    capture('crew')
    denial = 'Dismount or leave the supported section before Undo or cleanup.'
    start = len(host.text())
    menu.send_binding(ord('Z'))
    menu.wait_text(start, denial)
    check_world(1)
    menu.send_binding(ord('Q'), hold=True)
    menu.cvar('jar_mpMenuOpen', 1)
    start = len(host.text())
    menu.click(421, 394)
    host.screenshot('first')
    check_world(1)
    assert ' : jar_cleanup' not in host.text()[start:]
    menu.press_mouse(421, 394)
    menu.wait_text(start, denial)
    host.screenshot('second')
    assert host.text()[start:].count(' : jar_cleanup') == 1
    check_world(1)
    menu.key(ord('Q'), False)
    menu.cvar('jar_mpMenuOpen', 0)

    use(pilot)
    capture('handoff')
    use(passenger)
    capture('empty')
    start = len(host.text())
    menu.send_binding(ord('Z'))
    menu.wait_text(start, 'Undo: last spawned object or assembly removed')
    check_world(0)
    time.sleep(1)
    capture('removed')
    for peer in crew:
        peer.do('stoprecord')
    return dict(aircraft=node[0], late_arrivals=2, protected_undo=True,
                confirmed_cleanup_denied=True, empty_undo=True)


def compare_crew(tool, run, read_demo):
    log = (run/'games.log').read_text(errors='replace')
    assert 'Kill:' not in log and log.count('ClientBegin:') >= 3, log[-1200:]
    host, pilot, passenger = [
        read_demo(tool, next(run.glob(f'{name}-crew.dm_*')), '--vehicle-demo')
        for name in ('Host', 'Pilot', 'Passenger')]
    times = sorted(host.keys() & pilot.keys() & passenger.keys())
    hull, = [n for n, row in host[times[0]].items() if row[0] == 'v']
    # Hidden riders can disappear from another client's snapshot. Use each
    # rider's own seat and the host's pilot number at the same server time.
    stages = [('pilot', (2, hull, 0)), ('both', (2, hull, hull)),
              ('handoff', (3, 0, hull)), ('empty', (0, 0, 0)), ('removed', (-1, 0, 0))]
    counts = {}
    step = 0
    for t in times:
        state = (host[t][hull][1] if hull in host[t] else -1, pilot[t][1][1], passenger[t][2][1])
        if step < len(stages) and state == stages[step][1]:
            step += 1
        if step and state == stages[step-1][1]:
            name = stages[step-1][0]
            counts[name] = counts.get(name, 0) + 1
    assert step == len(stages) and min(counts.values()) >= 5, counts
    return dict(shared_snapshots=len(times), seat_snapshots=counts, deaths=0)
