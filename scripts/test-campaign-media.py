"""Compare a saved campaign's view, static props and audio on two isolated renderers."""
import argparse
from copy import copy
from functools import partial
import json
import os
from pathlib import Path
import re
import time

import jar_test_desktop as guard
from mp_campaign_arrival import (HARD_ERRORS, catalog, frame, party_ready, picture_stats,
                                 playable, shot_path, state)
from mp_campaign_play import mission
from mp_local_lab import laboratory, server_status


# Bakura has 49 eligible static props. Both digests use the installed BSP's
# entity order and the SP catalog and selection rules. The train mission has
# an explicit background cue, while Bakura intentionally has none.
CASES = {
    'fixed': ('t1_fatal', '130944:73:0'),
    'placement': ('t1_fatal', '130944:73:1'),
    'music': ('t1_rail', '2048:73:0'),
    'ordinary': ('t1_fatal', None),
}
VIEWS = {
    'fixed': ('2019714361', 'fov=83 brightness=1.210 sky=1 softlights=1'),
    'placement': ('3246565075', 'fov=87 brightness=0.926 sky=0 softlights=1'),
}
ORIGINAL = ['sound/interface/zoomstart', 'sound/weapons/saber/saberon']
CHOSEN = ['sound/weapons/rocket/tick', 'sound/movers/switches/switch2']
MUSIC = ('2048', 'music/t1_rail/rail_nowhere.mp3', 'music/yavin2_old/yavtemp_explore.mp3')
AUDIO = re.compile(r'JA:R campaign audio (\d+) (\S+) -> (\S+)')


def check_log(case, text):
    text = re.sub(r'\^[0-9]', '', text)
    assert not HARD_ERRORS.search(text), 'Client reported an engine or mission error'
    assert set(re.findall(r'SDL audio driver is "([^"]+)"', text)) == {'dummy'}
    props = set(re.findall(r'Campaign props ([^\r\n]+)', text))
    views = set(re.findall(r'Campaign view ([^\r\n]+)', text))
    audio = AUDIO.findall(text)
    if case in VIEWS:
        digest, look = VIEWS[case]
        assert props == {f't1_fatal: 49 changed, digest {digest}'}, props
        assert views == {f't1_fatal flags=122880 {look}'}, views
        expected = list(zip(('512', '256'), ORIGINAL, CHOSEN))
        assert [row for row in audio if row[0] in ('512', '256')] == expected, audio
        # Ambient loops or actor barks can already be in flight on a late join.
        for role, source, target in audio:
            assert role in ('256', '512', '1024', '4096') and source != target, audio
            if role == '1024':
                assert target in ('sound/weapons/force/speedloop', 'sound/interface/zoomloop',
                                  'sound/weapons/saber/saberhum1'), target
            if role == '4096':
                assert source.startswith('sound/chars/') and source[:-1] == target[:-1], audio
    else:
        assert not props and not views, (props, views)
        assert audio == ([MUSIC] if case == 'music' else []), audio

    # s_show 1 reports the actual sfx selected for the mixer. The ordinary
    # case must positively demonstrate original playback, even with no traces.
    assert 'MEDIA_PLAY_BEGIN' in text and 'MEDIA_PLAY_END' in text
    block, after = text.split('MEDIA_PLAY_BEGIN')[-1].split('MEDIA_PLAY_END', 1)
    played = re.findall(r'\d+ : (sound/\S+) on \(\d+\)', block)
    assert played == (CHOSEN if case in VIEWS else ORIGINAL), played
    variables = dict(re.findall(r'Cvar (\w+) = "([^"]+)"', after))
    for key, value in (('cg_fov', '95'), ('r_fastsky', '0'), ('r_dynamiclight', '1')):
        assert variables.get(key) == value, (key, variables.get(key))
    return dict(props=sorted(props), view=sorted(views), audio=audio, played=played)


def check_host(server, names, level, remix):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        fields, roster = server_status(server.port)
        if roster == names and fields.get('mapname') == level:
            assert fields.get('jar_campaign') == '1'
            assert fields.get('jar_remix', '') == (remix or ''), fields.get('jar_remix')
            return
        time.sleep(.3)
    raise AssertionError('The expected campaign roster did not appear')


def gameplay(players, level):
    mission_id = catalog().index(level)
    until = time.monotonic() + 100
    stable = last_vote = votes = 0
    while time.monotonic() < until:
        assert all(p.process.poll() is None for p in players)
        pair = [state(p.text()) for p in players]
        now = time.monotonic()
        if playable(pair, mission_id):
            stable = stable or now
            if now - stable >= 1.1:
                return
        else:
            stable = 0
            if (party_ready(pair, mission_id) and pair[0]['locked'] and pair[0]['actions'] & 1
                    and votes < 8 and now - last_vote >= 1.8):
                players[0].do('cmd jar_campaign_skip')
                votes += 1
                last_vote = now
        time.sleep(.2)
    raise AssertionError(('Gameplay did not unlock on both seats', pair))


def observe(players, case):
    # Enable diagnostics only at the first deliberate event of each role.
    # Queue both roles within one command batch, before any ambient update.
    play = tuple('play ' + name + '.wav' for name in ORIGINAL)
    pending = [p.queue('set s_show 3', *play, 'set s_show 1', 'echo MEDIA_PLAY_BEGIN',
                       *play, 'echo MEDIA_PLAY_END', 'set s_show 3', 'wait 12', 'set s_show 0',
                       'cg_fov', 'r_fastsky', 'r_dynamiclight', 'screenshot_png gameplay')
               for p in players]
    results = {}
    shared = {}
    for p, marker in zip(players, pending):
        p.wait(marker, 15)
        report = check_log(case, p.text())
        for role, source, target in report['audio']:
            assert shared.setdefault((role, source), target) == target, (role, source)
        image = picture_stats(frame(shot_path(p, 'gameplay')))
        assert image['visible'], (p.name, image)
        results[p.name] = dict(renderer=p.renderer, frame=image, **report)
    return results


def run(args, case):
    level, remix = CASES[case]
    clients = copy(args)
    clients.results = args.results / 'clients'
    # The fixture writer creates only a temporary slot zero. Deliberately
    # contradict its rules on the server and in both disposable client profiles.
    with mission(args, level, remix=remix, jar_campaignRandom='31:8:1') as server, laboratory(clients) as lab:
        address = f'connect 127.0.0.1:{server.port}'
        options = ('set developer 1', 'set con_notifytime 0', 'set cg_fov 95',
                   'set cg_fovAspectAdjust 0', 'set r_fastsky 0', 'set r_dynamiclight 1',
                   'set cl_allowDownload 0', 'set sv_master3 ""', 'set sv_master4 ""',
                   'set sv_master5 ""', 'set s_show ' + ('3' if case == 'music' else '0'))
        owner = lab.client('Control', address, settings=(*options, 'set jar_campaignRandom 1:1:1'))
        check_host(server, ['Control'], level, remix)
        server.command('set jar_campaignRandom 128:97:1')
        lab.suite['Player'] = partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
        guest = lab.client('Guest', address, settings=(*options, 'set jar_campaignRandom 512:2:0'))
        players = owner, guest
        for client in players:
            client.wait('SDL audio driver is "dummy".', 5)
            client.wait(f'CM_LoadMap( maps/{level}.bsp', 5)
        gameplay(players, level)
        results = observe(players, case)
        check_host(server, ['Control', 'Guest'], level, remix)
    assert all(p.process.poll() == 0 for p in players), 'Client shutdown failed'
    for p in players:
        output = (clients.results / f'{p.name}-stdout.log').read_text(encoding='utf8', errors='replace')
        assert 'SDL audio device shut down.' in output, p.name
    return dict(level=level, remix=remix, clients=results)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', nargs='+', choices=CASES, default=['fixed'])
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Assertions required')
    guard.ensure_test_desktop()
    guard.require_private_desktop()
    assert os.environ.get('JAR_TEST_SILENT') == '1'
    assert os.environ.get('SDL_AUDIODRIVER') == 'dummy' and os.environ.get('ALSOFT_DRIVERS') == 'null'
    os.environ.update(SDL_XINPUT_ENABLED='0', SDL_DIRECTINPUT_ENABLED='0', SDL_JOYSTICK_RAWINPUT='0',
                      SDL_JOYSTICK_HIDAPI='0', SDL_JOYSTICK_WGI='0')
    args.players = 2
    root = args.results
    root.mkdir(parents=True)
    reports = {}
    for case in dict.fromkeys(args.case):
        args.results = root / case
        reports[case] = run(args, case)
        (root / 'results.json').write_text(json.dumps(reports, indent=2) + '\n', encoding='utf8')
        print('Verified rendered campaign', case, reports[case], flush=True)


if __name__ == '__main__':
    main()
