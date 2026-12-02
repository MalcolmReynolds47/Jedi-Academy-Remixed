"""Use the packaged C menu to arm a soldier on a listen server and a joined player."""
import re
import time

from PIL import Image

from mp_listen_alerts import arena
from mp_listen_context_players import join_context_players
from mp_listen_platforms import place


def gun(window, offset, weapon=None):
    end = time.monotonic() + 5
    while time.monotonic() < end:
        echoes = re.findall(r'serverCommand: \d+ : jarnpcloadout (\d+) (\d+)', window.client.text()[offset:])
        for identity, equipped in echoes:
            if weapon is None or int(equipped) == weapon:
                return int(identity), int(equipped)
        time.sleep(.05)
    raise AssertionError((window.client.name, weapon, window.client.text()[offset:][-1200:]))


def handheld_label(window, slot):
    # Move off the chooser so the cyan pixels mark only the current weapon.
    window.point(310, 100)
    name = 'soldier-emplaced' if slot == 27 else 'soldier-turret'
    window.client.screenshot(name)
    with Image.open(window.client.profile / 'screenshots' / (name + '.png')) as image:
        sx, sy = image.width / 640, image.height / 480
        row = image.crop((round(398*sx), round(354*sy), round(630*sx), round(374*sy)))
        pixels = row.convert('RGB').load()
        visible = [x + round(398*sx) for y in range(row.height) for x in range(row.width)
                   for r, g, b in [pixels[x, y]] if g-r > 45 and b-r > 70 and b > 115]
    x = 402 if slot == 27 else 514
    assert len(visible) >= 12, (window.client.name, slot, 'missing selected label')
    assert abs(min(visible)/sx - x) < 3 and max(visible)/sx < x+108, (
        window.client.name, slot, 'text overlaps its column', min(visible), max(visible))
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
        identity, native = gun(window, offset)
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
            assert gun(window, offset, expected) == (identity, expected)
        steps.append(expected)
        if expected == 26:
            guest.screenshot('soldier-mortar')
        if expected in (27, 28) and expected not in widths:
            widths[expected] = {w.client.name: handheld_label(w, expected) for w in (a, b)}
    guest.screenshot('soldier-loadout')
    for window in (a, b):
        window.close()
    return dict(map='jar_skyrelay', identity=identity, native_weapon=native, changes=steps, label_widths=widths,
                host_renderer=host.renderer, guest_renderer=guest.renderer)


def compare_npc_context(reader, run):
    result = {}
    for name in ('Host', 'Late'):
        log = (run / (name + '-console.log')).read_text(errors='replace')
        replies = [(int(identity), int(weapon)) for identity, weapon in
                   re.findall(r'serverCommand: \d+ : jarnpcloadout (\d+) (\d+)', log)]
        changes = []
        for pair in replies:
            if not changes or changes[-1] != pair:
                changes.append(pair)
        assert [w for _, w in changes[1:]] == [21, 26, 21, 5, 27, 5, 28, 5], changes
        assert len({identity for identity, _ in changes}) == 1
        result[name] = changes
    assert result['Host'] == result['Late']
    return result
