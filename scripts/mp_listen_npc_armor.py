"""Edit one ordinary NPC's armor from two independent multiplayer Context inspectors."""
import re
import time

from mp_listen_alerts import arena
from mp_listen_context_players import join_context_players
from mp_listen_platforms import place


SELECTION = re.compile(r'serverCommand: \d+ : jarselection ([^\r\n]+)')


def npc_armor(log):
    for reply in SELECTION.findall(log):
        fields = reply.split()
        if len(fields) >= 21 and fields[4] == '2':
            yield int(fields[3]), int(fields[20])


def observed(window, offset, identity=None, value=None):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        for token, armor in npc_armor(window.client.text()[offset:]):
            if (identity is None or token == identity) and (value is None or value == armor):
                return token, armor
        time.sleep(.05)
    raise AssertionError((window.client.name, identity, value, window.client.text()[offset:][-1200:]))


def exercise_npc_armor(mod, profile, run, stack, player, free_port):
    host, a, guest, b = join_context_players(mod, profile, run, stack, player, free_port)
    host.do('d_npcfreeze 1', 'jar_worldEditing 1')
    place(host, -145, 0, 48, 0)
    place(guest, 145, 0, 48, 180)
    arena(host.profile / 'jar/worlds', host.do)
    host.do('jar_world_load sentry')
    time.sleep(1)
    identity = None
    for window in (a, b):
        window.sync_mouse = True
        window.client.do('centerview')
        offset = len(window.client.text())
        window.open()
        identity, _ = observed(window, offset, identity, 0)

    def apply(window, amount, *, revert=False):
        offsets = [len(peer.client.text()) for peer in (a, b)]
        point = (446, 454) if revert else (452, 351)
        window.click(*point)
        for peer, offset in zip((a, b), offsets):
            observed(peer, offset, identity, amount)
        window.cvar('jar_mpMenuTyping', 0)

    a.edit('armor', '3x7', release=True, submit=False)
    apply(a, 37)
    b.edit('armor', '52', release=True, submit=False)
    a.edit('armor', '9', submit=False)
    apply(a, 9)
    b.cvar('jar_mpMenuTyping', 1)
    guest.screenshot('npc-armor-pending')
    host_offset, guest_offset = len(host.text()), len(guest.text())
    b.click(452, 351)
    a.wait_text(host_offset, f'jar_property npcarmor_37_52 {identity}')
    b.wait_text(guest_offset, 'NPC armor changed. Check the current amount.')
    observed(b, guest_offset, identity, 9)
    b.cvar('jar_mpMenuTyping', 0)

    maximum = 2147483647
    b.edit('armor', str(maximum), submit=False)
    apply(b, maximum)
    # Cross the one-second timer that normally drains player over-armor.
    time.sleep(1.3)
    for peer in (a, b):
        offset = len(peer.client.text())
        peer.click(550, 125)
        observed(peer, offset, identity, maximum)
        peer.client.screenshot('npc-armor-maximum')
    apply(b, 9, revert=True)
    a.edit('armor', '0', submit=False)
    apply(a, 0)
    a.close()
    b.close()
    return dict(identity=identity, armor=[0, 37, 9, maximum, 9, 0], stale_draft=[37, 52, 9],
                host_renderer=host.renderer, guest_renderer=guest.renderer)


def compare_npc_armor(reader, run):
    states = {}
    for name in ('Host', 'Late'):
        log = (run / (name + '-console.log')).read_text(errors='replace')
        sequence = []
        for pair in npc_armor(log):
            if not sequence or pair != sequence[-1]:
                sequence.append(pair)
        assert len({token for token, _ in sequence}) == 1, sequence
        assert [value for _, value in sequence] == [0, 37, 9, 2147483647, 9, 0], sequence
        states[name] = sequence
    assert states['Host'] == states['Late']
    return states
