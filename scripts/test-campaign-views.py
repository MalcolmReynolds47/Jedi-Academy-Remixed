"""Check a late join, shared cinematic time and a two-player guest skip."""
import json
import math
import re
import time

from mp_listen_context_players import ContextWindow, VK_ESCAPE
from mp_listen_pause import tap
from mp_local_lab import arguments, laboratory, server_status


def common_cues(players, key):
    pattern = re.compile(r"serverCommand: [0-9]+ : " + key + r" ([^\r\n]+)")
    return set.intersection(*(set(pattern.findall(p.text())) for p in players))


def run(args):
    with laboratory(args) as lab:
        settings = ('set developer 1', 'set con_notifytime 0', 'cg_drawGun 0')
        owner = lab.client('Control', f'jar_manager_campaign yavin1 {lab.port} 2 scene 0', lab.port,
                           settings=settings)
        try:
            owner.do('cg_draw2D 1')
            owner.screenshot('opening')
            guest = lab.client('Guest', f'connect 127.0.0.1:{lab.port}', settings=settings)
            guest.do('cg_draw2D 1')
            players = owner, guest

            for client in players:
                client.wait(' : jar_scene ', 15)
                client.screenshot('joined')
            guest.do('cmd jar_campaign_catchup')
            guest.wait('Catch up when the mission resumes.', 6)
            fields, roster = server_status(lab.port)
            assert roster == ['Control', 'Guest'] and fields.get('mapname') == 'yavin1', (roster, fields)
            guest.wait(' : jar_skipvote 0 2 0 0', 6)
            guest.do('+use')
            guest.do('-use')
            guest.wait(' : jar_skipvote 1 2 1 1', 6)
            owner.wait(' : jar_skipvote 1 2 0 1', 6)

            # A skip follows the authored replacement, which can itself
            # have another skippable scene. Do not issue skips on map two.
            for step in range(8):
                fields, _ = server_status(lab.port)
                if fields.get('mapname') == 'yavin1b':
                    break
                if fields.get('mapname') == 'yavin1':
                    owner.do('cmd jar_campaign_skip')
                time.sleep(1.8)
                for player in players:
                    player.screenshot(f'skip{step}')
            arrivals = []
            for player in players:
                player.wait('CM_LoadMap( maps/yavin1b.bsp', 30)
                deadline = time.monotonic() + 25
                while True:
                    rows = re.findall(r' : jar_mission "([1-9][0-9]*) (31|32) ', player.text())
                    old = {serial for serial, mission in rows if mission == '31'}
                    new = {serial for serial, mission in rows if mission == '32'}
                    if new:
                        assert old and old.isdisjoint(new), rows
                        arrivals.append(new)
                        break
                    assert time.monotonic() < deadline, rows
                    time.sleep(.1)
            assert set.intersection(*arrivals), arrivals

            # Check identical camera entity, fade timing and speech cue on
            # the second map. A view flag distinguishes a camera from a reset.
            deadline = time.monotonic() + 28
            while time.monotonic() < deadline:
                views = common_cues(players, 'jar_scene')
                cameras = [v for v in views if int(v.split()[0]) & 1]
                voices = common_cues(players, 'jar_speech')
                if cameras and voices and all(' : jar_speech ' in p.text().split('maps/yavin1b.bsp')[-1]
                                              for p in players):
                    break
                time.sleep(.2)
            for player in players:
                player.screenshot('jungle')
            movies = {v.split()[2] for v in views if int(v.split()[2])}
            assert movies and cameras and voices, (movies, cameras, voices)
            fields, roster = server_status(lab.port)
            assert fields.get('mapname') == 'yavin1b' and roster == ['Control', 'Guest']
            # Wait for both clients to leave the opening cinematic.
            def on_foot():
                for client in players:
                    scene = re.findall(r' : jar_scene (\d+) \d+ (\d+) ', client.text())
                    if not scene or int(scene[-1][0]) & 1 or int(scene[-1][1]):
                        return False
                return True

            deadline = time.monotonic() + 28
            while not on_foot() and time.monotonic() < deadline:
                time.sleep(.25)
            assert on_foot()
            time.sleep(2)
            owner.do('cmd jar_campaign_catchup')
            owner.wait('You are leading the party.', 6)
            def position(client):
                mark = len(client.text())
                client.do('viewpos')
                result = re.search(r'maps/yavin1b.bsp \((-?\d+) (-?\d+) (-?\d+)\)', client.text()[mark:])
                assert result
                return tuple(map(int, result.groups()))

            # Neither a match command nor the original team menu should
            # turn a party member into a spectator with a live story role.
            guest.do('cmd team spectator')
            guest.wait('Match controls are unavailable during the campaign.', 5)
            leader = position(owner)
            # Idle framerates vary. Measure separation before using the
            # menu so we can verify an actual move, not just a receipt.
            before = position(guest)
            for step in range(5):
                if math.dist(leader, before) > 128:
                    break
                guest.do('+forward', 'wait 36', '-forward')
                time.sleep(.7)
                before = position(guest)
            assert math.dist(leader, before) > 128, (leader, before)
            window = ContextWindow(guest, sync_mouse=True)
            tap(window, VK_ESCAPE)
            guest.screenshot('party-pause')
            window.click(121, 394)
            guest.wait('You caught up with the party.', 6)
            guest.do('cmd jar_campaign_catchup')
            guest.wait('Wait a moment before catching up again.', 6)
            time.sleep(.5)
            after = position(guest)
            assert math.dist(leader, before) > 96 and math.dist(leader, after) < 96, (leader, before, after)
            assert math.dist(before, after) > 48, (before, after)
            guest.screenshot('regrouped')
            report = dict(lateJoin=True, guestUsePassed=True, guestCatchUp=True,
                          leader=leader, beforeRegroup=before, afterRegroup=after,
                          lockedDuringMovie=True, cooldown=True, sharedMovies=len(movies),
                          sharedViewCues=len(cameras), sharedSpeech=len(voices), destination='yavin1b')
            (lab.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
            print(report, flush=True)
        finally:
            if owner.process.poll() is None:
                lab.stop(owner)


if __name__ == '__main__':
    run(arguments())
