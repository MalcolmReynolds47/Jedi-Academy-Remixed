"""Use the packaged C menu to arm a soldier on a listen server and a joined player."""
import re
import time

from PIL import Image

from mp_listen_alerts import arena
from mp_listen_context_players import join_context_players
from mp_listen_platforms import place


LOADOUT_ECHO = re.compile(r'serverCommand: \d+ : jarnpcloadout (\d+) (\d+) ([012])\b')


def loadout(window, offset, weapon=None, mode=None):
    end = time.monotonic() + 5
    while time.monotonic() < end:
        for columns in LOADOUT_ECHO.findall(window.client.text()[offset:]):
            identity, equipped, firing = map(int, columns)
            if (weapon is None or equipped == weapon) and (mode is None or firing == mode):
                return identity, equipped, firing
        time.sleep(.05)
    raise AssertionError((window.client.name, weapon, mode, window.client.text()[offset:][-1200:]))


def selected_label(window, name, top, bottom, left, width):
    # Move off the chooser and measure only the confirmed cyan label.
    window.point(310, 100)
    window.client.screenshot(name)
    with Image.open(window.client.profile / 'screenshots' / (name + '.png')) as image:
        sx, sy = image.width / 640, image.height / 480
        row = image.crop((round(398*sx), round(top*sy), round(630*sx), round(bottom*sy)))
        pixels = row.convert('RGB').load()
        visible = [x + round(398*sx) for y in range(row.height) for x in range(row.width)
                   for r, g, b in [pixels[x, y]] if g-r > 45 and b-r > 70 and b > 115]
    assert len(visible) >= 12, (window.client.name, name, 'missing selected label')
    assert abs(min(visible)/sx - left) < 3 and max(visible)/sx < left+width, (
        window.client.name, name, 'text overlaps its column', min(visible), max(visible))
    return round((max(visible) - min(visible) + 1) / sx, 1)


def exercise_npc_context(mod, profile, run, stack, player, free_port):
    host, a, guest, b = join_context_players(mod, profile, run, stack, player, free_port)
    host.do('d_npcfreeze 1', 'jar_worldEditing 1')
    place(host, -145, 0, 48, 0)
    place(guest, 145, 0, 48, 180)
    arena(host.profile / 'jar/worlds', host.do)
    host.do('jar_world_load sentry')
    time.sleep(1)
    for window in (a, b):
        window.client.do('centerview')
        window.open()
        offset = len(window.client.text())
        window.click(320, 240)
        identity, native, mode = loadout(window, offset)
        assert mode == 0
        if window is a:
            original = identity, native
        assert (identity, native) == original
        window.click(568, 55)

    # The menu presents stock and custom guns in two columns. Real clicks
    # must update both inspectors, including a peer whose menu stays open.
    guest.screenshot('soldier-stock')
    steps, widths = [], {}
    choices = [(b, 443, 290, 21), (a, 548, 340, 26), (a, 447, 450, 21),
               (a, 443, 200, 5), (b, 443, 363, 27), (b, 447, 450, 5),
               (a, 548, 363, 28), (a, 447, 450, 5)]
    assert native == 5, ('stock soldier loadout', native)
    for source, x, y, expected in choices:
        offsets = [len(w.client.text()) for w in (a, b)]
        source.click(x, y)
        for window, offset in zip((a, b), offsets):
            assert loadout(window, offset, expected, 0) == (identity, expected, 0)
        steps.append(expected)
        if expected == 26:
            guest.screenshot('soldier-mortar')
        if expected in (27, 28) and expected not in widths:
            name = 'soldier-emplaced' if expected == 27 else 'soldier-turret'
            left = 402 if expected == 27 else 514
            widths[expected] = {w.client.name: selected_label(w, name, 354, 374, left, 108) for w in (a, b)}
    guest.screenshot('soldier-loadout')
    modes, mode_widths = [], {}
    # An explicit Native choice can itself be reverted to Alternate.
    for source, x, y, chosen in ((a, 535, 160, 1), (b, 585, 160, 2), (a, 483, 160, 0),
                                  (a, 447, 450, 2), (b, 483, 160, 0)):
        offsets = [len(w.client.text()) for w in (a, b)]
        source.click(x, y)
        for window, offset in zip((a, b), offsets):
            assert loadout(window, offset, native, chosen) == (identity, native, chosen)
        modes.append(chosen)
        if chosen not in mode_widths:
            name = ('fire-native', 'fire-primary', 'fire-alternate')[chosen]
            left = 460 + 54 * chosen
            mode_widths[chosen] = {w.client.name: selected_label(w, name, 152, 169, left, 52) for w in (a, b)}
    for window in (a, b):
        window.close()
    return dict(map='jar_skyrelay', identity=identity, native_weapon=native, changes=steps, label_widths=widths,
                firing_modes=modes, firing_label_widths=mode_widths, host_renderer=host.renderer, guest_renderer=guest.renderer)


def compare_npc_context(reader, run):
    result = {}
    for name in ('Host', 'Late'):
        log = (run / (name + '-console.log')).read_text(errors='replace')
        replies = [tuple(map(int, columns)) for columns in LOADOUT_ECHO.findall(log)]
        changes = []
        for pair in replies:
            if not changes or changes[-1] != pair:
                changes.append(pair)
        expected = [(w, 0) for w in (5, 21, 26, 21, 5, 27, 5, 28, 5)]
        expected.extend((5, m) for m in (1, 2, 0, 2, 0))
        assert [(weapon, mode) for _, weapon, mode in changes] == expected, changes
        assert len({identity for identity, _, _ in changes}) == 1
        result[name] = changes
    assert result['Host'] == result['Late']
    return result
