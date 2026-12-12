"""Check multiplayer profile selection using an isolated copy of a Windows package."""
import argparse
from contextlib import ExitStack
import json
from pathlib import Path
import runpy
import zipfile

from PIL import Image

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_listen_context_players import ContextWindow, VK_ESCAPE, WM_KEYDOWN, WM_KEYUP
from mp_listen_legacy_actors import prepare
from mp_listen_pause import tap


def adapted_keys(mod):
    with zipfile.ZipFile(mod / 'jar-mp-player-models.pk3') as archive:
        models = json.loads(archive.read('jar/player-models.json'))['adapted']
        keys = []
        for name in archive.namelist():
            parts = name.split('/')
            if len(parts) != 4 or parts[2] not in models:
                continue
            if not parts[3].startswith('model_') or not parts[3].endswith('.skin'):
                continue
            skin = parts[3][6:-5]
            if skin not in ('red', 'blue', 'menu'):
                keys.append(parts[2] + '/' + skin)
        assert len(models) >= 26 and all(f'{name}/default' in keys for name in models)
        return sorted(keys)


def verify_picker(path, front, portraits=False):
    # The 800 x 600 test uses a fixed dark menu over a bright outdoor map.
    # A successful key press alone cannot detect a missing rendered menu.
    with Image.open(path) as frame:
        assert frame.size == (800, 600)
        panel = frame.convert('RGB')
        colors = panel.getcolors(800 * 600)
        if sum(n for n, rgb in colors if max(rgb) < 50) < 240000:
            raise AssertionError(f'Missing player menu in {path.name}')
        if portraits:
            x, y = (60, 286) if front else (74, 151)
            variants = []
            for left in (x, x + 120):
                body = panel.crop((left, y, left + 76, y + 76))
                if len(body.getcolors(76 * 76)) < 45:
                    raise AssertionError(f'Missing body in {path.name} at {left}')
                variants.append(body.tobytes())
            assert variants[0] != variants[1], 'Duplicate Rancor portraits'


def exercise(host, front, keys):
    if front:
        host.wait('LISTEN_TEST_ENTRY')
        host.do('wait 38')
    else:
        prepare(host)
        host.do('exec jar-mp-controls.cfg', 'cg_draw2D 1', 'bind F8 "execq watch.cfg"')
    view = ContextWindow(host, sync_mouse=True)
    if front:
        view.click(142, 290)
    else:
        tap(view, VK_ESCAPE)
        view.click(135, 234)
    x, y = (78, 260) if front else (90, 152)

    def navigation(key):
        # Navigation keys use the extended scancode, distinct from the keypad.
        view.focus()
        scan = view.user32.MapVirtualKeyW(key, 0)
        view.post(WM_KEYDOWN, key, 1 | scan << 16 | 0x01000000)
        view.post(WM_KEYUP, key, 1 | scan << 16 | 0xc1000000)

    def search(query):
        host.do(f'set ui_jarModelSearch "{query}"', 'wait 9')

    def expect(key):
        offset = len(host.text())
        host.do('model')
        lines = host.text()[offset:].splitlines()
        if not any(line.rstrip().endswith('model is set to ' + key) for line in lines):
            raise AssertionError((key, lines[-4:]))

    def choose(query, key, col=0, row=0):
        search(query)
        view.click(x + col * 96, y + row * 96)
        expect(key)
        print('Selected', key, flush=True)

    host.screenshot('picker')
    choose('rancor', 'jar_player_rancor/default', 1)
    view.point(x + 240, y + 96)
    host.screenshot('rancor')
    view.click(x + 192, y + 96)
    expect('jar_player_rancor/default')
    search('nothing matches here')
    view.click(x, y)
    expect('jar_player_rancor/default')
    host.screenshot('nomatch')
    choose('human merc', 'human_merc/default')
    host.screenshot('variants')
    for _ in range(3):
        view.click(106, 211 if front else 106)
        expect('human_merc/default')
        host.do('wait 4')
    search('jar_player_')
    view.point(x, y)
    navigation(0x23)  # End
    host.do('wait 5')
    host.screenshot('lastpage')
    expect('human_merc/default')
    view.click(x, y)
    expect(keys[((len(keys) + 3) // 4 - 2) * 4])
    navigation(0x24)  # Home
    host.do('wait 5')
    view.click(x, y)
    expect(keys[0])
    navigation(0x28)  # Down one row
    host.do('wait 5')
    expect(keys[4])
    host.screenshot('firstpage')
    for name in ('picker', 'rancor', 'nomatch', 'variants', 'lastpage', 'firstpage'):
        verify_picker(host.profile / 'screenshots' / (name + '.png'), front, name == 'rancor')
    for key in keys:
        choose(key, key)
    return keys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--results', type=Path, required=True)
    parser.add_argument('--renderer', choices=['vanilla', 'rend2'], default='vanilla')
    parser.add_argument('--front', action='store_true', help='Test the main menu instead of Escape')
    args = parser.parse_args()
    ensure_test_desktop()
    require_private_desktop()
    suite = runpy.run_path(str(Path(__file__).with_name('test-mp-listen-crowd.py')))
    results = args.results.resolve()
    results.mkdir(parents=True)
    game = results / 'game'
    game.mkdir()
    (game / '.jar-test-runtime').touch()
    with ExitStack() as stack:
        stack.callback(suite['remove_runtime'], game)
        mod = game / 'JediAcademyRemixedMP'
        mod.mkdir()
        (game / 'base').mkdir()
        for i in range(4):
            name = f'assets{i}.pk3'
            suite['link_asset'](args.game_data / 'base' / name, game / 'base' / name)
        for path in args.package.iterdir():
            if path.suffix.lower() in ('.exe', '.dll', '.cfg', '.pk3'):
                suite['link_asset'](path, mod / path.name)
        keys = adapted_keys(mod)
        host = suite['Player']('Host', mod, game / 'host', results, suite['free_port'](),
                               'wait 10' if args.front else 'devmap gm_flatgrass',
                               renderer='rdjar-mp-' + args.renderer,
                               startup={'in_nograb': 1, 'r_mode': -1,
                                        'r_customwidth': 800, 'r_customheight': 600})
        stack.callback(host.close)
        checked = exercise(host, args.front, keys)
    summary = dict(front=args.front, renderer=args.renderer, selected=checked)
    (results / 'results.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
    print(f'Checked {len(checked)} adapted multiplayer models and skins.')


if __name__ == '__main__':
    main()
