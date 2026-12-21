"""Catch off-screen roots hiding a scripted speaker on either renderer."""
import functools
import re
import shutil
import time

from PIL import Image

from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def check(client):
    client.screenshot('close-up')
    source = client.profile / 'screenshots' / 'close-up.png'
    shutil.copyfile(source, client.evidence / f'{client.name}-close-up.png')
    with Image.open(source) as picture:
        width, height = picture.size
        # The speaker has warm skin and headgear against a blue ice ceiling.
        # Exclude both letterbox bars, including subtitles and notifications.
        warm = sum(1 for y in range(height // 5, 4 * height // 5, 2)
                   for x in range(width // 4, 3 * width // 4, 2)
                   for r, g, b in (picture.getpixel((x, y))[:3],)
                   if r > 18 and r > g + 5 and r > b + 5)
        print(client.name, width, height, 'warm samples', warm, flush=True)
        assert warm > width * height / 4000
    text = client.text()
    actor = re.search(r'JA:R voice (\d+) sound/chars/alora/10alo005 offset', text)[1]
    poses = re.findall(rf'JA:R face \d+ {actor} ([1-4]) (\d+) (\d+)', text)
    assert len(poses) > 12 and all(v == pose and ok == '1' for v, pose, ok in poses)


def exercise(args):
    args.players = 4
    with laboratory(args) as lab, mission(args, 'hoth3') as server:
        address = f'connect 127.0.0.1:{server.port}'
        flags = ('set developer 1', 'set con_notifytime 0', 'set cg_debugAnim -2', 'set s_show 3')
        host = lab.client('Control', address, settings=flags)
        lab.suite['Player'] = functools.partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
        guest = lab.client('Modern', address, settings=flags)
        for client in (host, guest):
            client.wait('SDL audio driver is "dummy".')
        # Walk through the duel trigger after both cinematic models have spawned.
        host.do('setviewpos 8450 -1390 -150 270')
        end = time.monotonic() + 10
        while 'spawn_bossintrojaden executed by NPC npc_alora' not in (
                server.mod / 'qconsole.log').read_text(errors='replace'):
            assert time.monotonic() < end, 'Duel did not start'
            time.sleep(.1)
        time.sleep(1.1)
        host.do('+forward')
        time.sleep(.9)
        host.do('-forward')
        for client in (host, guest):
            client.wait('alora/10alo005 offset', 35)
        time.sleep(.7)
        for client in (host, guest):
            check(client)


if __name__ == '__main__':
    exercise(arguments())
