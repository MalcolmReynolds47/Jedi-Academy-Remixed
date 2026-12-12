"""Click a multiplayer Q tab on Flatgrass and verify each saved, undone and reloaded ID."""
import argparse
from contextlib import ExitStack
import csv
import hashlib
import json
from pathlib import Path
import re
import runpy
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_listen_context_players import ContextWindow
from mp_listen_legacy_actors import prepare
from mp_listen_platforms import place
from mp_world_smoke import decode


ROOT = Path(__file__).resolve().parents[1]
# Tab ID, horizontal click location in the 640 by 480 canvas.
TABS = {'props': (0, 40), 'npcs': (1, 74), 'weapons': (2, 112),
        'entities': (3, 155), 'vehicles': (4, 248)}
PAGE = 12


def catalog(tab):
    source = (ROOT / 'codemp/game/jar_mp_catalog.h').read_text(encoding='utf-8')
    body = source.split('jarMPCatalog[]', 1)[1].split('};', 1)[0]
    visibility = source.split('int JAR_MPCatalogVisible(', 1)[1].split('default:', 1)[0]
    hidden = set(re.findall(r'case (\d+): return 0;', visibility))
    aliases = source.split('jarMPAliases[]', 1)[1].split('};', 1)[0]
    titles = dict(re.findall(r'\{(\d+),\d+,"([^"]+)"\}', aliases))
    titles.update(re.findall(r'case (\d+): return "([^"]+)";', source.split('char *JAR_MPCatalogName(', 1)[1]))
    cards = {}
    for line in body.splitlines():
        if not line.startswith(' {'):
            continue
        ident, kind, group, name, model, *_ = next(csv.reader([line.strip()[1:-2]]))
        if int(group) != tab or ident in hidden or (group == '3' and kind == '2'):
            continue
        assert int(ident) not in cards
        cards[int(ident)] = dict(name=name, model=model, title=titles.get(ident, name), kind=int(kind))
    assert cards
    return cards


def saved(path):
    if not path.exists():
        return []
    return [node[0] for node in decode(path)['nodes']]


WORLD = re.compile(r'World: (\d+) objects, (\d+) attachments, (\d+) pending native members;')


def tail(host, start):
    with host.log.open('rb') as log:
        log.seek(start)
        return log.read().decode('utf-8', errors='replace')


def check_world(host, key, start, tab):
    # A restored native actor can still be initializing when the server
    # accepts the load. Keep pending observations separate from the settled
    # count, and never try to save (or clear) a half-initialized actor.
    commands = ['wait 9', f'jar_world_save {key}', 'wait 2', 'cmd jar_undo', 'wait 9',
                'jar_world_status', f'jar_world_load {key}', 'wait 12', 'jar_world_status']
    pending = []
    if tab in (1, 3, 4):
        host.do(*commands)
        commands.clear()
        deadline = time.monotonic() + 6
        while True:
            observed = WORLD.findall(tail(host, start))
            assert len(observed) >= 2, (key, observed)
            if int(observed[-1][2]) == 0:
                break
            pending.append(int(observed[-1][2]))
            assert time.monotonic() < deadline, (key, 'initialization stalled', observed)
            host.do('wait 6', 'jar_world_status')
    host.do(*commands, f'jar_world_save {key}', 'jar_world_clear', 'wait 6', 'jar_world_status')
    text = tail(host, start)
    counts = [tuple(map(int, row)) for row in WORLD.findall(text)]
    assert len(counts) == 3 + len(pending), (key, counts)
    return text, [counts[0], counts[-2], counts[-1]], pending


def exercise(host, run, args):
    tab, target = TABS[args.tab]
    cards = catalog(tab)
    order = sorted(entry['title'] for entry in cards.values())
    first = (args.page - 1) * PAGE
    last = min(len(order), first + PAGE * args.pages) if args.pages else len(order)
    if not 0 <= first < last:
        raise ValueError('Empty page range')
    prepare(host)
    host.do('god', 'notarget', 'd_npcfreeze 1', 'g_doWarmup 0', 'developer 1',
            'exec jar-mp-controls.cfg', 'cg_draw2D 1', 'bind F8 "execq watch.cfg"')
    place(host, -760, -500, 48, 0)
    host.do('centerview', 'wait 9')
    if not args.level:
        host.do('cl_pitchspeed 110', '+lookdown', 'wait 8', '-lookdown', 'wait 9')
    panel = ContextWindow(host)
    panel.send_binding(ord('Q'), hold=True)
    panel.cvar('jar_mpMenuOpen', 1)
    panel.click(target, 88)
    for _ in range(args.page - 1):
        panel.click(238, 375)
    directory = host.profile / 'jar/worlds'
    seen = set()
    failures = []
    with (run / 'cards.jsonl').open('x', encoding='utf-8') as record:
        for index in range(first, last):
            slot = index % PAGE
            if not slot:
                if index != first:
                    panel.click(238, 375)
                host.do('wait 14')
                host.screenshot(f'page{index // PAGE + 1:02d}')
            start = host.log.stat().st_size
            panel.click(52 + 80 * (slot % 3), 153 + 57 * (slot // 3), right=tab == 2)
            # The menu stays open for the entire pass. Submit the same Undo
            # command as Z and check the live count before attempting restore.
            key = f'card{index:04d}'
            text, counts, pending = check_world(host, key, start, tab)
            requests = re.findall(r' : jar_spawn (\d+)', text)
            assert len(requests) == 1, (index, requests, text[-800:])
            ident = int(requests[0])
            card = cards[ident]
            # Some names compare equal. Their relative order is unspecified.
            assert ident not in seen and card['title'] == order[index], (index, ident, card, order[index])
            seen.add(ident)
            before = saved(directory / (key + '.0.jrw'))
            after = saved(directory / (key + '.1.jrw'))
            stats = [tuple(map(int, row)) for row in re.findall(r' : jarstats (\d+) (\d+) \d+ (\d+)', text)]
            undo = 'Undo: last spawned object or assembly removed.' in text
            loaded = f'Loaded {key} revision 1: {len(before)} objects' in text
            empty = (0, 0, 0)
            passed = (ident in before and sorted(before) == sorted(after) and loaded and undo
                      and counts == [empty, (len(before), 0, 0), empty]
                      and any(row[0] > 0 for row in stats)
                      and (tab != 0 or (before == [ident] and (1, 1, 0) in stats))
                      and (tab != 1 or any(row[2] > 0 for row in stats)))
            result = dict(index=index, id=ident, **card, saved=before, restored=after, loaded=loaded,
                          undo=undo, world=counts, pending=pending, stats=stats, passed=passed,
                          messages=re.findall(r' : jarstatus "([^"]+)"', text))
            print(json.dumps(result), file=record, flush=True)
            if not passed:
                print('Failed card', index, ident, card['name'], flush=True)
                failures.append(ident)
            assert counts and counts[-1] == empty, (result, text[-800:])
            if (index + 1) % PAGE == 0 or index + 1 == last:
                print(args.tab, index + 1, 'of', last, 'failures', len(failures), flush=True)
    panel.key(ord('Q'), False)
    time.sleep(.3)
    panel.cvar('jar_mpMenuOpen', 0)
    if first == 0 and last == len(cards):
        assert seen == set(cards)
    return dict(tab=args.tab, first=first, end=last, available=len(cards), clicks=len(seen), failures=failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--results', type=Path, required=True)
    parser.add_argument('--tab', choices=TABS, required=True)
    parser.add_argument('--page', type=int, default=1, help='First page, numbered from 1')
    parser.add_argument('--pages', type=int, help='Limit a diagnostic pass to this many pages')
    parser.add_argument('--level', action='store_true', help='Aim farther away for wide models')
    parser.add_argument('--rend2', action='store_true')
    args = parser.parse_args()
    if args.page < 1 or (args.pages is not None and args.pages < 1):
        parser.error('Page numbers and counts must be positive')
    ensure_test_desktop()
    require_private_desktop()
    harness = runpy.run_path(str(ROOT / 'scripts/test-mp-listen-crowd.py'))
    run = args.results.resolve()
    run.mkdir(parents=True, exist_ok=False)
    package = args.package.resolve()
    renderer = 'rdjar-mp-rend2' if args.rend2 else 'rdjar-mp-vanilla'
    hashes = {}
    with ExitStack() as stack:
        game = run / 'game'
        game.mkdir()
        (game / '.jar-test-runtime').touch()
        stack.callback(harness['remove_runtime'], game)
        mod = game / package.name
        mod.mkdir()
        (game / 'base').mkdir()
        for i in range(4):
            name = f'assets{i}.pk3'
            harness['link_asset'](args.game_data.resolve() / 'base' / name, game / 'base' / name)
        for path in package.iterdir():
            if path.suffix.lower() in ('.pk3', '.cfg', '.dll', '.exe'):
                harness['link_asset'](path, mod / path.name)
                with (mod / path.name).open('rb') as stream:
                    hashes[path.name] = hashlib.file_digest(stream, 'sha256').hexdigest()
        host = harness['Player']('Host', mod, game / 'host', run, harness['free_port'](),
                                 'devmap gm_flatgrass', renderer=renderer,
                                 startup={'in_nograb': 1, 'jar_mpLargeCards': 0})
        stack.callback(host.close)
        try:
            result = exercise(host, run, args)
        except Exception:
            code = host.process.poll()
            if code is not None:
                print(f'Host exited with code {code:#x}', flush=True)
            raise
    result.update(renderer=renderer, level_aim=args.level, module_sha256=hashes, frozen_ai=True)
    (run / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    if result['failures']:
        raise AssertionError(result['failures'])


if __name__ == '__main__':
    main()
