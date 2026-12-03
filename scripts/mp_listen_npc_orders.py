"""Compare NPC orders and guarded distance edits in the two real multiplayer inspectors."""
import re
import time

from mp_listen_alerts import arena
from mp_listen_context_players import WM_CHAR, join_context_players
from mp_listen_npc_loadouts import selected_label
from mp_listen_platforms import place


ORDERS = re.compile(r'serverCommand: \d+ : jarnpcorder (\d+) (\d+) ([012]) (\S+) (-?\d+) ([01])\b')


def order_states(log):
    for token, revision, mode, distance, leader, active in ORDERS.findall(log):
        yield int(token), int(revision), int(mode), float(distance), int(leader), int(active)


def observed(window, offset, desired, token=None, active=None):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        for state in order_states(window.client.text()[offset:]):
            if state[2:5] == desired and (token is None or token == state[0]) and (active is None or state[5] == active):
                return state
        time.sleep(.05)
    raise AssertionError((window.client.name, desired, window.client.text()[offset:][-1100:]))


def exercise_npc_orders(mod, profile, run, stack, player, free_port):
    host, a, guest, b = join_context_players(mod, profile, run, stack, player, free_port)
    host.do('d_npcfreeze 1', 'jar_worldEditing 1')
    place(host, -145, 0, 48, 0)
    place(guest, 145, 0, 48, 180)
    arena(host.profile / 'jar/worlds', host.do)
    host.do('jar_world_load friendly')
    time.sleep(1)
    identity = None
    for window in (a, b):
        window.sync_mouse = True
        window.client.do('centerview')
        window.verify_target()
        window.open()  # Verifies the C binding, live selection and jar_mpMenuOpen.
        # Opening C performs a level trace at eye height. Select the torso
        # through the world pane as a player would, including on short Rebels.
        offset = len(window.client.text())
        window.click(320, 265)
        state = observed(window, offset, (0, 0, -1), identity)
        identity = state[0]
        # C opens with relative mouse capture. Verify navigation before issuing
        # an order; the selected Autonomous label is distinct from both links.
        for attempt in range(1, 4):
            window.click(590, 104)
            try:
                selected_label(window, f'orders-open-{attempt}', 174, 194, 402, 72)
                break
            except AssertionError:
                if attempt == 3:
                    raise

    def click(source, point, mode, distance, leader):
        offsets = [len(w.client.text()) for w in (a, b)]
        source.click(*point)
        states = [observed(w, off, (mode, distance, leader), identity, active=int(mode == 2))
                  for w, off in zip((a, b), offsets)]
        assert states[0] == states[1], states
        return states[0][1]

    def draft(window, text):
        window.click(465, 222)
        window.key(ord('C'), False)
        window.cvar('jar_mpMenuOpen', 1)
        window.cvar('jar_mpMenuTyping', 1)
        for char in text:
            window.post(WM_CHAR, ord(char), 1)

    click(a, (502, 182), 1, 0, -1)
    selected_label(b, 'npc-orders-wait', 174, 194, 476, 72)
    click(b, (578, 182), 2, 0, 1)
    selected_label(b, 'npc-orders-follow-self', 174, 194, 550, 72)
    host.screenshot('npc-orders-follow-peer')
    click(a, (578, 182), 2, 0, 0)
    # Change allegiance in the GUI. The follow order should keep its bound
    # leader while paused and reject takeover by a player on the opposing side.
    a.click(540, 104)
    offsets = [len(w.client.text()) for w in (a, b)]
    a.click(474, 178)
    for w, off in zip((a, b), offsets):
        observed(w, off, (2, 0, 0), identity, active=0)
    guest.screenshot('npc-orders-waiting-for-peer')
    offset = len(guest.text())
    b.click(578, 182)
    b.wait_text(offset, "Set the NPC's allegiance to your team before asking it to follow.")
    observed(b, offset, (2, 0, 0), identity, active=0)
    click(a, (449, 453), 2, 0, 0)
    a.click(590, 104)
    draft(a, '62x.5')
    original_revision = click(a, (590, 221), 2, 62.5, 0)
    a.cvar('jar_mpMenuTyping', 0)
    draft(b, '90.125')
    draft(a, '17.75')
    current_revision = click(a, (590, 221), 2, 17.75, 0)
    assert current_revision != original_revision
    b.cvar('jar_mpMenuTyping', 1)
    guest.screenshot('npc-orders-pending')
    host_offset, guest_offset = len(host.text()), len(guest.text())
    b.click(590, 221)
    a.wait_text(host_offset, f'jar_property npcdistance_{original_revision}_90.125 {identity}')
    b.wait_text(guest_offset, 'NPC order changed. Check the current settings.')
    assert observed(b, guest_offset, (2, 17.75, 0), identity)[1] == current_revision
    b.cvar('jar_mpMenuTyping', 0)
    click(a, (449, 453), 2, 62.5, 0)
    draft(b, '0')
    click(b, (590, 221), 2, 0, 0)
    click(a, (435, 182), 0, 0, -1)
    a.close()
    b.close()
    return dict(identity=identity, stale_draft_revision=original_revision, current_revision=current_revision,
                host_renderer=host.renderer, guest_renderer=guest.renderer)


def compare_npc_orders(reader, run):
    result = {}
    expected = [(0, 0, -1, 0), (1, 0, -1, 0), (2, 0, 1, 1), (2, 0, 0, 1), (2, 0, 0, 0),
                (2, 0, 0, 1), (2, 62.5, 0, 1), (2, 17.75, 0, 1), (2, 62.5, 0, 1),
                (2, 0, 0, 1), (0, 0, -1, 0)]
    for name in ('Host', 'Late'):
        log = (run / (name + '-console.log')).read_text(errors='replace')
        changes = []
        for state in order_states(log):
            if not changes or state != changes[-1]:
                changes.append(state)
        assert len({state[0] for state in changes}) == 1
        assert [state[2:] for state in changes] == expected, changes
        result[name] = changes
    assert result['Host'] == result['Late']
    return result
