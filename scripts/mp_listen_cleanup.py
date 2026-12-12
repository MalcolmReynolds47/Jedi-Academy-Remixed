"""Confirm guest cleanup in the Q menu on two isolated graphical clients."""
import re
import time

from mp_listen_context_players import ContextWindow, VK_ESCAPE
from mp_listen_pause import tap


def exercise_cleanup(mod, profile, run, stack, player, free_port):
    port = free_port()

    def join(name, entry, listen):
        client = player(name, mod, profile / name, run, port if listen else free_port(), entry,
                        renderer='rdjar-mp-vanilla' if listen else 'rdjar-mp-rend2',
                        startup={'in_nograb': 1, 'jar_sandbox': 1, 'jar_worldAutoSave': 120})
        stack.callback(client.close)
        client.ready()
        client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
                  'cl_paused 0', 'exec jar-mp-controls.cfg', 'cg_draw2D 1',
                  'con_notifytime 0', 'developer 1', 'bind F8 "execq watch.cfg"')
        return client, ContextWindow(client, sync_mouse=True)

    def open_menu(window):
        window.send_binding(ord('Q'), hold=True)
        window.cvar('jar_mpMenuOpen', 1)

    def close_menu(window):
        window.key(ord('Q'), False)
        time.sleep(.25)
        window.cvar('jar_mpMenuOpen', 0)

    def stats(client, owned, total):
        until = time.monotonic() + 3
        while time.monotonic() < until:
            client.do('wait 7')
            rows = re.findall(r' : jarstats (\d+) (\d+) ', client.text())
            if rows and tuple(map(int, rows[-1])) == (owned, total):
                return
        raise AssertionError((client.name, owned, total, rows[-3:]))

    host, a = join('Host', 'devmap jar_skyrelay', True)
    host.do('cmd jar_spawn 1002')
    stats(host, 1, 1)
    guest, b = join('Late', f'connect 127.0.0.1:{port}', False)
    open_menu(b)
    stats(guest, 0, 1)
    b.click(43, 148)
    stats(guest, 1, 2)
    stats(host, 1, 2)
    b.click(421, 394)
    guest.screenshot('armed')
    time.sleep(4.2)
    b.press_mouse(421, 394)
    stats(guest, 1, 2)
    assert ': jar_cleanup' not in host.text(), 'An expired confirmation sent cleanup'

    close_menu(b)
    open_menu(b)
    b.click(421, 394)
    stats(guest, 1, 2)
    assert ': jar_cleanup' not in host.text(), 'A closed menu carried a confirmation'
    # Switching tabs must cancel the request even if we come straight back.
    b.click(74, 85)
    b.click(421, 394)
    stats(guest, 1, 2)
    assert ': jar_cleanup' not in host.text(), 'A tab change carried a confirmation'
    # Second click with no cursor movement, on exactly the same button.
    b.press_mouse(421, 394)
    stats(guest, 0, 1)
    stats(host, 1, 1)
    guest.screenshot('cleared')
    close_menu(b)
    # Z cannot recover the guest's cleanup or take the host's creation.
    offset = len(host.text())
    b.send_binding(ord('Z'))
    a.wait_text(offset, ' : jar_undo')
    stats(guest, 0, 1)
    stats(host, 1, 1)

    for client, window in ((host, a), (guest, b)):
        tap(window, VK_ESCAPE)
        window.click(468, 126)
        client.do('wait 12')
        client.screenshot('diagnostics')
        tap(window, VK_ESCAPE)
        tap(window, VK_ESCAPE)
    a.send_binding(ord('Z'))
    stats(host, 0, 0)
    stats(guest, 0, 0)
    # Repeat as the host with an ordinary prop after exercising single Undo.
    host.do('cmd jar_spawn 1002')
    stats(host, 1, 1)
    stats(guest, 0, 1)
    open_menu(a)
    a.click(421, 394)
    stats(host, 1, 1)
    assert host.text().count(': jar_cleanup') == 1, 'Host cleared on the first click'
    a.press_mouse(421, 394)
    stats(host, 0, 0)
    stats(guest, 0, 0)
    close_menu(a)
    return dict(guest_joined_after_host_spawn=True, timeout_cancelled=True, tab_cancelled=True,
                close_cancelled=True, host_prop_preserved=True, immediate_undo=True,
                guest_cleanup_permanent=True, host_confirmed=True)


def compare_cleanup(reader, run):
    log = (run / 'Host-console.log').read_text(encoding='utf-8', errors='replace')
    actions = re.findall(r'clientCommand: (\S+) : \d+ : (jar_cleanup|jar_undo)\b', log)
    assert actions == [('Late', 'jar_cleanup'), ('Late', 'jar_undo'),
                       ('Host', 'jar_undo'), ('Host', 'jar_cleanup')], actions
    for shot in ('Late-armed', 'Late-cleared', 'Host-diagnostics', 'Late-diagnostics'):
        assert (run / (shot + '.png')).stat().st_size > 1024
    return dict(cleanup_commands=2, cleanup_per_player=1, host_undo=True, guest_undo=True)
