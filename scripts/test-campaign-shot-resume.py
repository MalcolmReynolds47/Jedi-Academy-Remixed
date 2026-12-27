# SPDX-License-Identifier: GPL-2.0-only
"""Carry a co-op projectile sequence through two fresh server processes.

Use --previous-build for a compatible earlier build with the same MP assets.
The shooting range and all three servers use disposable campaign data.
"""
import argparse
from copy import copy
import hashlib
import json
from pathlib import Path
import re
import runpy

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import arena, mission
from mp_campaign_rules import party_items

SHOTS = runpy.run_path(str(Path(__file__).with_name('test-campaign-shots.py')))
CYCLE = SHOTS['CYCLE']
MAP = 't1_fatal'
RULES = '64:73:1'


def running_build(server):
    # The server banner identifies the engine. Also record the actual
    # module copied to this fixture, since the game writes the save.
    log = (server.mod / 'qconsole.log').read_text(encoding='utf8', errors='replace')
    version, = set(re.findall(r'gamename: Jedi Academy Remixed Multiplayer ([\d.]+):', log))
    name = 'jampgamex86_64.dll'
    game = (server.mod / name).read_bytes()
    assert game == (server.build / name).read_bytes()
    writer = (server.build / 'jar_mp_campaign_save_tests.exe').read_bytes()
    return dict(version=version, game=hashlib.sha256(game).hexdigest(), writer=hashlib.sha256(writer).hexdigest(),
                server=hashlib.sha256((server.build / 'jar_server.x86_64.exe').read_bytes()).hexdigest())


def manual(mod, slot):
    stem = f'slot-{slot}'
    data = {p.name: p.read_bytes() for p in (mod / 'campaign').glob(stem + '*')}
    assert set(data) == {stem + suffix for suffix in ('.txt', '-a.dat', '-a-commit.dat', '-a-entry.dat')}
    return data


def fire(p, start, end):
    for index in range(start, end):
        assert p.sequence == index
        p.shot(index % 2, CYCLE[index % len(CYCLE)], 2 if index % 5 == 2 else 1)


def trial(args, label, launch, fps, previous=None):
    setup = copy(args)
    setup.players = 2
    setup.results = args.results / label
    if not previous and args.previous_build:
        setup.build = args.previous_build

    def prepare(mod):
        arena(mod, MAP, [])
        if previous:
            for filename, body in previous['files'].items():
                (mod / 'campaign' / filename).write_bytes(body)

    with mission(setup, MAP, fixture=prepare, remix=launch, sv_fps=fps, cheats=False) as server:
        # Use the same snapshot decoder on both builds. The original
        # server and game module are already running at this point.
        build = running_build(server)
        if previous:
            if label == 'resume' and args.previous_build:
                assert build['game'] != previous['build']['game'], 'Both builds use the same game module'
            else:
                assert build == previous['build']
        server.build = args.build.resolve()
        p = SHOTS['Shots'](server, 1)
        p.join_guest()
        party_items(p.clients, launch)
        if previous:
            p.load(previous['slot'], previous['bookmark'])
        else:
            fire(p, 0, len(CYCLE) - 3)
        items = party_items(p.clients, RULES)
        if previous:
            assert items == previous['items']

        # The first load must be re-savable without firing to initialize
        # the sequence. Keep the old slot intact through the entire trial.
        slot = previous['slot'] + 1 if previous else 2
        bookmark = p.save(slot)
        if previous:
            assert bookmark == previous['bookmark']
        saved = manual(server.mod, slot)
        begin = len(p.history)
        fire(p, len(CYCLE) - 3, len(CYCLE) + 3)
        stream = [{k: shot[k] for k in ('trace', 'before', 'after')} for shot in p.history[begin:]]
        if previous:
            assert stream == previous['stream']
            assert manual(server.mod, previous['slot']) == previous['files']
        assert manual(server.mod, slot) == saved
        return dict(slot=slot, files=saved, bookmark=bookmark, items=items, stream=stream,
                    frames=p.frames, launch=launch, fps=fps, build=build)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--previous-build', type=Path, help='Write the original manual save with this build')
    args = parser.parse_args()
    if not __debug__:
        parser.error('The shot comparison requires assertions')
    ensure_test_desktop()
    args.results.mkdir(parents=True)
    result = {}
    previous = None
    for name, launch, fps in (('original', RULES, 40), ('resume', None, 30), ('copy', '64:74:0', 20)):
        previous = trial(args, name, launch, fps, previous)
        result[name] = {k: v for k, v in previous.items() if k != 'files'}
        result[name]['manual'] = {path: hashlib.sha256(data).hexdigest()
                                  for path, data in previous['files'].items()}
        (args.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')
        print(name, 'saved at', previous['bookmark'][0], 'frames', previous['frames'], flush=True)


if __name__ == '__main__':
    main()
