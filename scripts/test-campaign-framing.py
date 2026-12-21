"""Verify the unpanned wreck-site shot with both renderers."""

import copy
import functools
import shutil
import time

from PIL import Image

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def opening(args, modern):
    with laboratory(args) as lab, mission(args, 't1_fatal') as server:
        if modern:
            lab.suite['Player'] = functools.partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
        host = lab.client('Control', f'connect 127.0.0.1:{server.port}',
                          settings=('set con_notifytime 0', 'set cg_drawGun 0'))
        host.wait('SDL audio driver is "dummy".')
        end = time.monotonic() + 16
        while 'camera( ZOOM, 20.' not in (server.mod / 'qconsole.log').read_text(errors='replace'):
            assert time.monotonic() < end, 'Missing opening zoom'
            time.sleep(.05)
        time.sleep(2.5)
        host.screenshot('wreck')
        source = host.profile / 'screenshots' / 'wreck.png'
        shutil.copyfile(source, host.evidence / 'wreck.png')
        with Image.open(source) as image:
            width, height = image.size
            # The ship spans the upper part of the shot. Inheriting the
            # spawn facing shows a blank dark wall 135 degrees away.
            bright = sum(1 for y in range(height // 7, 2 * height // 5, 2)
                         for x in range(width // 10, 9 * width // 10, 2)
                         if min(image.getpixel((x, y))[:3]) > 125)
            print('Modern' if modern else 'Classic', width, height, bright, flush=True)
            assert bright > width * height // 500


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for renderer in ('classic', 'modern'):
        case = copy.copy(options)
        case.results = options.results / renderer
        opening(case, renderer == 'modern')
