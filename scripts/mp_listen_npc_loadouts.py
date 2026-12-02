"""Use the packaged C menu to arm a soldier on a listen server and a joined player."""
import re
import time

from PIL import Image

from mp_listen_alerts import arena
from mp_listen_context_players import WM_CHAR, join_context_players
from mp_listen_platforms import place


LOADOUT_ECHO = re.compile(r'serverCommand: \d+ : jarnpcloadout (\d+) (\d+) ([012]) ([01]) (-?\d+)\b')


TEAMS_ECHO = re.compile(r'serverCommand: \d+ : jarnpcteams (\d+) ([0-3]) ([0-3])\b')


def loadout(window, offset, weapon=None, mode=None, supply=None, ammo=None):
    end = time.monotonic() + 5
    while time.monotonic() < end:
        for columns in LOADOUT_ECHO.findall(window.client.text()[offset:]):
            state = tuple(map(int, columns))
            if all(want is None or want == got for want, got in zip((weapon, mode, supply, ammo), state[1:])):
                return state
        time.sleep(.05)
    raise AssertionError((window.client.name, weapon, mode, supply, ammo, window.client.text()[offset:][-1200:]))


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


def exercise_teams(a, b, identity):
    def received(window, offset, own, target):
        window.wait_text(offset, f' : jarnpcteams {identity} {own} {target}')

    for window in (a, b):
        received(window, 0, 1, 2)  # The stock soldier belongs to Enemy and targets Player.
        window.click(540, 104)
    states = [(1, 2)]
    # Include same-team values and individual property Revert. Each edit must
    # update both inspectors, including the peer whose cursor never moved.
    for window, point, own, target in (
        (a, (582, 178), 3, 2), (b, (474, 234), 3, 1), (b, (444, 450), 3, 2),
        (b, (527, 178), 2, 2), (a, (419, 234), 2, 0), (a, (582, 234), 2, 3),
        (b, (419, 178), 0, 3), (a, (474, 178), 1, 3), (b, (527, 234), 1, 2),
    ):
        offsets = [len(peer.client.text()) for peer in (a, b)]
        window.click(*point)
        for peer, offset in zip((a, b), offsets):
            received(peer, offset, own, target)
        if (own, target) == (3, 1):
            for peer in (a, b):
                selected_label(peer, 'npc-faction-neutral', 170, 190, 567, 53)
                selected_label(peer, 'npc-target-enemy', 226, 246, 457, 53)
        states.append((own, target))
    return states


def exercise_npc_context(mod, profile, run, stack, player, free_port):
    host, a, guest, b = join_context_players(mod, profile, run, stack, player, free_port)
    for window in (a, b):
        window.sync_mouse = True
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
        identity, native, mode, manual, _ = loadout(window, offset)
        assert (mode, manual) == (0, 0)
        if window is a:
            original = identity, native
        assert (identity, native) == original
        # Opening C can recenter SDL's relative pointer. Check the initial tab
        # on screen before any weapon edits so a lost navigation click is visible.
        for attempt in range(1, 4):
            window.click(568, 55)
            try:
                selected_label(window, f'loadout-open-{attempt}', 152, 169, 460, 52)
                break
            except AssertionError:
                if attempt == 3:
                    raise

    # The menu presents stock and custom guns in two columns. Real clicks
    # must update both inspectors, including a peer whose menu stays open.
    guest.screenshot('soldier-stock')
    steps, widths = [], {}
    choices = [(b, 443, 304, 21), (a, 548, 339, 26), (a, 447, 450, 21),
               (a, 443, 232, 5), (b, 443, 358, 27), (b, 447, 450, 5),
               (a, 548, 358, 28), (a, 447, 450, 5)]
    assert native == 5, ('stock soldier loadout', native)
    for source, x, y, expected in choices:
        offsets = [len(w.client.text()) for w in (a, b)]
        source.click(x, y)
        for window, offset in zip((a, b), offsets):
            assert loadout(window, offset, expected, 0)[:3] == (identity, expected, 0)
        steps.append(expected)
        if expected == 26:
            guest.screenshot('soldier-mortar')
        if expected in (27, 28) and expected not in widths:
            name = 'soldier-emplaced' if expected == 27 else 'soldier-turret'
            left = 402 if expected == 27 else 514
            widths[expected] = {w.client.name: selected_label(w, name, 350, 367, left, 108) for w in (a, b)}
    guest.screenshot('soldier-loadout')
    modes, mode_widths = [], {}
    # An explicit Native choice can itself be reverted to Alternate.
    for source, x, y, chosen in ((a, 535, 160, 1), (b, 585, 160, 2), (a, 483, 160, 0),
                                  (a, 447, 450, 2), (b, 483, 160, 0)):
        offsets = [len(w.client.text()) for w in (a, b)]
        source.click(x, y)
        for window, offset in zip((a, b), offsets):
            confirmed = loadout(window, offset, native, chosen)
            assert confirmed[:3] == (identity, native, chosen)
        modes.append(chosen)
        if chosen not in mode_widths:
            name = ('fire-native', 'fire-primary', 'fire-alternate')[chosen]
            left = 460 + 54 * chosen
            mode_widths[chosen] = {w.client.name: selected_label(w, name, 152, 169, left, 52) for w in (a, b)}
    # Release C while typing, then edit from the other inspector. The pinned
    # draft must retain the original balance even while both inspectors refresh.
    def draft(window, text):
        window.click(452, 195)
        window.key(ord('C'), False)
        window.cvar('jar_mpMenuOpen', 1)
        window.cvar('jar_mpMenuTyping', 1)
        for char in text:
            window.post(WM_CHAR, ord(char), 1)

    supply_steps = []
    def apply(source, x, y, manual, amount):
        offsets = [len(w.client.text()) for w in (a, b)]
        source.click(x, y)
        for window, offset in zip((a, b), offsets):
            assert loadout(window, offset, native, 0, manual, amount) == (identity, native, 0, manual, amount)
        supply_steps.append((manual, amount))

    assert confirmed[3] == 0
    initial_ammo = confirmed[4]
    draft(a, '3a7')
    apply(a, 585, 195, 0, 37)
    a.cvar('jar_mpMenuTyping', 0)
    apply(b, 530, 176, 1, 37)
    supply_widths = {w.client.name: selected_label(w, 'supply-manual', 169, 186, 514, 52) for w in (a, b)}
    draft(a, '11')
    draft(b, '9')
    apply(b, 585, 195, 1, 9)
    a.cvar('jar_mpMenuTyping', 1)
    host.screenshot('ammo-pending')
    offset = len(host.text())
    a.click(585, 195)
    a.wait_text(offset, f'jar_property npcammo_{native}_37_11 {identity}')
    a.wait_text(offset, 'The gun or ammo count changed.')
    assert loadout(a, offset, native, 0, 1, 9) == (identity, native, 0, 1, 9)
    a.cvar('jar_mpMenuTyping', 0)
    draft(a, '-1')
    apply(a, 585, 195, 1, -1)
    guest.screenshot('ammo-unlimited')
    apply(a, 447, 450, 1, 9)
    apply(b, 482, 176, 0, 9)
    apply(b, 447, 450, 1, 9)
    team_states = exercise_teams(a, b, identity)
    for window in (a, b):
        window.close()
    return dict(map='jar_skyrelay', identity=identity, native_weapon=native, changes=steps, label_widths=widths,
                firing_modes=modes, firing_label_widths=mode_widths, initial_ammo=initial_ammo,
                supply_and_ammo=supply_steps, supply_label_widths=supply_widths, rejected_stale_draft=[37, 11, 9],
                npc_teams=team_states, host_renderer=host.renderer, guest_renderer=guest.renderer)


def compare_npc_context(reader, run):
    result, teams = {}, {}
    for name in ('Host', 'Late'):
        log = (run / (name + '-console.log')).read_text(errors='replace')
        replies = [tuple(map(int, columns)) for columns in LOADOUT_ECHO.findall(log)]
        changes = []
        for pair in replies:
            if not changes or changes[-1] != pair:
                changes.append(pair)
        expected = [(w, 0) for w in (5, 21, 26, 21, 5, 27, 5, 28, 5)]
        expected.extend((5, m) for m in (1, 2, 0, 2, 0))
        weapons = []
        for state in changes:
            if not weapons or weapons[-1] != state[1:3]:
                weapons.append(state[1:3])
        assert weapons == expected, changes
        assert [row[3:] for row in changes[-7:]] == [(0, 37), (1, 37), (1, 9), (1, -1), (1, 9), (0, 9), (1, 9)]
        assert len({row[0] for row in changes}) == 1
        result[name] = changes
        team_changes = []
        for columns in TEAMS_ECHO.findall(log):
            token, own, target = map(int, columns)
            assert token == changes[0][0]
            if not team_changes or team_changes[-1] != (own, target):
                team_changes.append((own, target))
        assert team_changes == [(1, 2), (3, 2), (3, 1), (3, 2), (2, 2), (2, 0), (2, 3), (0, 3), (1, 3), (1, 2)]
        teams[name] = team_changes
    assert result['Host'] == result['Late'] and teams['Host'] == teams['Late']
    result['npc_teams'] = teams
    return result
