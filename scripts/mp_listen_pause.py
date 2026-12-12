"""Drive the multiplayer Escape menu with mouse and keyboard on two isolated clients."""
import re
import time
from contextlib import ExitStack
from shutil import copyfile

from mp_listen_context_players import (VK_ESCAPE, WM_LBUTTONDOWN,
                                      WM_LBUTTONUP, join_context_players, replace_watch)


def tap(window, key):
    window.focus()
    window.key(key, True)
    window.key(key, False)
    if key == VK_ESCAPE:
        window.client.do("wait 4")


def navigate(player, window):
    tap(window, VK_ESCAPE)
    window.cvar('cl_paused', 0)
    player.screenshot('pause')
    window.click(430, 179)
    player.screenshot('settings')
    tap(window, VK_ESCAPE)
    window.click(430, 234)
    player.screenshot('controls')
    tap(window, VK_ESCAPE)
    window.click(135, 290)
    player.screenshot('session')
    # Use the native tab strip from the open panel. Do not issue a vote or
    # add a bot when checking whether those panels are available.
    window.click(161, 12)
    player.screenshot('team')
    window.click(471, 12)
    player.screenshot('vote')
    window.click(531, 12)
    player.screenshot('proposal')
    window.click(130, 230)
    player.screenshot('vote-map')
    window.click(595, 12)
    player.screenshot('leave')
    if player.name == 'Host':
        window.click(280, 12)
        player.screenshot('bot')
    window.click(96, 12)
    player.screenshot('overview')
    tap(window, VK_ESCAPE)
    player.screenshot('sessionback')
    window.click(135, 290)
    window.click(120, 456)
    player.screenshot('backbutton')
    window.click(135, 290)
    window.click(460, 385)
    player.screenshot('outside')
    window.click(430, 290)
    player.screenshot('setup')
    tap(window, VK_ESCAPE)
    window.click(135, 234)
    player.screenshot('player')
    tap(window, VK_ESCAPE)
    window.click(120, 456)
    player.screenshot('disconnect')
    window.click(120, 240)
    player.screenshot('cancel')
    window.click(530, 456)
    player.screenshot('quit')
    tap(window, VK_ESCAPE)
    player.screenshot('escape')
    window.click(120, 179)
    player.screenshot('resumed')


def live_vote(host, host_window, guest, guest_window):
    # A local test vote is harmless even if it passes. Keep the guest on the
    # panel while the host starts it and the host there as the guest votes.
    for window in (host_window, guest_window):
        tap(window, VK_ESCAPE)
        window.click(135, 290)
        window.click(471, 12)
    host.do('g_allowVote -1', 'cmd callvote timelimit 19')
    time.sleep(.55)
    host.screenshot('active-vote')
    guest.screenshot('active-vote')
    offset = len(host.text())
    guest_window.point(433, 275)
    guest_window.dispatch_binding(lambda: guest_window.press_mouse(433, 275))
    host_window.wait_text(offset, ' : vote no')
    host_window.wait_text(offset, 'VOTEFAILED (timelimit 19)')
    time.sleep(.25)
    host.screenshot('ended-vote')
    tap(host_window, VK_ESCAPE)
    host_window.click(120, 179)


def confirm(player, window, quit_game):
    tap(window, VK_ESCAPE)
    window.click(530 if quit_game else 120, 456)
    window.point(430, 240)
    # Yield the command buffer so the game's queued disconnect/quit can execute.
    watch = player.profile / 'watch.cfg'
    offset = len(player.text())
    replace_watch(watch, 'echo PAUSE_TEST_INPUT_READY\n')
    window.wait_text(offset, 'PAUSE_TEST_INPUT_READY')
    pos = 431 | 241 << 16
    window.post(WM_LBUTTONDOWN, 1, pos)
    window.post(WM_LBUTTONUP, 0, pos)


def main_menu_after_disconnect(player, window, run):
    from PIL import Image

    # F12 takes an ordinary screenshot through the menu's keyboard handler.
    captures = player.profile / 'screenshots'
    previous = set(captures.glob('*'))
    for _ in range(16):
        tap(window, 0x7b)
        time.sleep(.4)
        for fresh in sorted(set(captures.glob('*')) - previous):
            try:
                with Image.open(fresh) as im:
                    im.load()
            except OSError:
                continue
            copyfile(fresh, run / ('main-menu-after-disconnect' + fresh.suffix))
            return
    raise AssertionError('Disconnected client did not reach a responsive main menu')


def close_private_window(player, window):
    if player.process.poll() is None:
        window.post(0x0010, 0, 0)
        assert player.process.wait(timeout=20) == 0


def exercise_pause(mod, profile, run, stack, player_class, free_port):
    for host_disconnects in (False, True):
        evidence = run / 'host-disconnect' if host_disconnects else run
        evidence.mkdir(exist_ok=True)
        with ExitStack() as clients:
            host, host_window, guest, guest_window = join_context_players(
                mod, profile / evidence.name, evidence, clients, player_class, free_port)
            if not host_disconnects:
                for player, window in ((host, host_window), (guest, guest_window)):
                    navigate(player, window)
                live_vote(host, host_window, guest, guest_window)
            # After the poller yields, a failed assertion still needs to close
            # the private windows before the normal log-collection callbacks.
            clients.callback(close_private_window, host, host_window)
            clients.callback(close_private_window, guest, guest_window)
            offset = len(host.text())
            confirm(guest, guest_window, quit_game=host_disconnects)
            if host_disconnects:
                assert guest.process.wait(timeout=20) == 0
            else:
                main_menu_after_disconnect(guest, guest_window, evidence)
                close_private_window(guest, guest_window)
            host_window.wait_text(offset, 'disconnected')
            offset = len(host.text())
            host.do('clientinfo')
            assert 'state: 8' in host.text()[offset:], 'Host left the game with the guest'
            tap(host_window, VK_ESCAPE)
            host_window.cvar('sv_paused', 0)
            tap(host_window, VK_ESCAPE)
            confirm(host, host_window, quit_game=not host_disconnects)
            if host_disconnects:
                main_menu_after_disconnect(host, host_window, evidence)
            else:
                assert host.process.wait(timeout=20) == 0
    return {'host_and_guest_disconnected_to_main_menu': True, 'host_and_guest_quit': True}


def compare_pause(reader, run):
    from PIL import Image, ImageChops

    for player in ('Host', 'Late'):
        def region(name, area):
            with Image.open(run / f'{player}-{name}.png') as im:
                return im.convert('RGB').crop(area)

        header = (35, 44, 300, 81)
        def changed(first, second, area=header):
            # Rend2 dithering can change the lowest bits of identical glyphs.
            diff = ImageChops.difference(region(first, area), region(second, area))
            return sum(diff.convert('L').histogram()[24:])

        for name in ('cancel', 'escape', 'sessionback', 'backbutton', 'outside'):
            assert changed('pause', name) < 10, (player, name)
        for name in ('disconnect', 'quit', 'settings', 'controls', 'resumed'):
            assert changed('pause', name) > 300, (player, name)
        assert changed('disconnect', 'quit') > 300
        panel_title = (56, 75, 334, 108)
        assert changed('pause', 'session') > 300, player
        for page in ('team', 'vote', 'proposal', 'leave'):
            assert changed('session', page, panel_title) > 300, (player, page)
        assert changed('session', 'overview', panel_title) < 10, (player, 'session tab')
        if player == 'Host':
            assert changed('session', 'bot', panel_title) > 300
        # Both light glyphs and a darker background must survive the selection
        # overlay on the first map row. A solid highlight hid the whole name.
        selected = region('vote-map', (288, 200, 365, 217)).convert('L').histogram()
        assert sum(selected[:100]) > 500 and sum(selected[157:]) > 50, (player, 'map highlight')
        for page in ('vote', 'active-vote', 'ended-vote') if player == 'Host' else ('vote', 'active-vote'):
            buttons = region(page, (72, 320, 735, 370)).convert('L').histogram()
            assert (sum(buttons[157:]) > 65) == (page == 'active-vote'), (player, page)
        # Hostname, map, and player limit are drawn below the navigation strip.
        panel = region('session', (20, 50, 600, 310)).convert('L')
        assert sum(panel.histogram()[100:]) > 400, (player, 'invisible session panel')
        for name in ('setup', 'player'):
            panel = region(name, (80, 85, 690, 420)).convert('L')
            assert sum(panel.histogram()[100:]) > 1000, (player, name)
    log = (run / 'Host-console.log').read_text(encoding='utf-8', errors='replace')
    assert re.findall(r'clientCommand: (\w+) : \d+ : (callvote timelimit 19|vote no)\b', log) == [
        ('Host', 'callvote timelimit 19'), ('Late', 'vote no')]
    assert 'VOTEFAILED (timelimit 19)' in log
    for evidence in (run, run / 'host-disconnect'):
        capture, = evidence.glob('main-menu-after-disconnect.*')
        with Image.open(capture) as im:
            # The front end places Play Together and Configuration headings here.
            for area in ((38, 152, 180, 183), (417, 152, 580, 183)):
                assert sum(im.convert('L').crop(area).histogram()[100:]) > 60, capture
    return {'rendered_menus': ['pause', 'settings', 'controls', 'session', 'setup', 'player',
                               'team', 'vote', 'proposal', 'vote-map', 'leave', 'bot', 'disconnect', 'quit'],
            'cancel_returned_to_pause': True, 'guest_vote_recorded': True, 'ended_vote_hidden': True}
