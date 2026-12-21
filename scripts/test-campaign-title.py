"""Check the title crawl, score seek and a guest Use vote on both MP renderers."""
import functools
import re
import time

from PIL import Image

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def gold_text(path):
    # Ignore the top edge with the voting prompt and any debug messages.
    with Image.open(path) as source:
        rgb = source.convert('RGB')
        rgb = rgb.crop((0, rgb.height // 4, rgb.width, rgb.height))
        pixels = rgb.load()
        gold = 0
        for y in range(rgb.height):
            for x in range(rgb.width):
                red, green, blue = pixels[x, y]
                if red > 100 and green > 90 and blue < green * .8:
                    gold += 1
        return gold


def opening(args):
    args.players = 4
    with laboratory(args) as lab, mission(args, 'yavin1') as server:
        options = ('set developer 1', 'set con_notifytime 0', 'set s_show 3', 'bind e +use')
        address = f'connect 127.0.0.1:{server.port}'
        host = lab.client('Control', address, settings=options)
        host.wait('SDL audio driver is "dummy".')
        host.wait('JA:R opening score offset', 30)
        # Join after the last video frame, well into the scrolling text.
        time.sleep(19)
        lab.suite['Player'] = functools.partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
        guest = lab.client('Modern', address, settings=options)
        guest.wait('SDL audio driver is "dummy".')
        guest.wait('JA:R opening score offset', 20)
        time.sleep(1.5)
        for client in (host, guest):
            client.wait('jar_skipvote 0 2 0 0')
            client.screenshot('title')
        guest.do('+use', 'wait 10', '-use')
        for client in (host, guest):
            client.wait('JA:R opening score stopped', 10)
            client.wait('trFMV::play(), playing ja01', 10)
            data = client.text()
            score, = re.findall(r'JA:R opening score offset (\d+) ms, sample (\d+) of (\d+)', data)
            offset, first, samples = map(int, score)
            assert first < samples and data.count('JA:R opening score stopped') == 1
            if client is guest:
                assert 18000 < offset < 79000 and first > 0, score
            else:
                assert offset < 5000, score
            assert 'jar_skipvote 1 2 ' in data
            print(client.name, 'score start', offset, 'ms', flush=True)
        lab.close(guest)
        lab.close(host)
    for name in ('Control', 'Modern'):
        gold = gold_text(args.results / f'{name}-title.png')
        print(name, gold, 'title pixels')
        assert gold > 1500, (name, gold)


if __name__ == '__main__':
    ensure_test_desktop()
    opening(arguments())
