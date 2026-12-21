"""Verify the foreground speaker remains visible in the opening shuttle shot."""
import functools
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission
from mp_local_lab import arguments, laboratory


def check(client):
    log = client.text()
    cue = re.search(r'JA:R voice (\d+) sound/chars/rebel_pilot1/01pil001 offset', log, re.I)
    assert cue, client.name
    slot = int(cue[1])
    eyes = [(int(t), float(y)) for t, y in re.findall(
        rf'JA:R eyes (\d+) {slot} 1 [^\r\n]*? ([-.\d]+)\r?$', log, re.M)]
    speaking = [int(t) for t in re.findall(rf'JA:R face (\d+) {slot} [1-4] [1-4] 1', log)]
    assert len(speaking) >= 3, (client.name, slot, speaking)
    framed = [t for t, height in eyes if abs(height) < .5 and abs(t - speaking[0]) < 900]
    assert len(framed) >= 3, (client.name, slot, eyes[:10])
    assert re.search(rf'JA:R playback \d+ {slot} model_root 1527 ', log)
    print(client.name, slot, len(framed), 'in-frame samples,', len(speaking), 'speech changes')


def run(options):
    options.players = 4
    with laboratory(options) as lab, mission(options, 'yavin1') as server:
        flags = ('set developer 1', 'set con_notifytime 0', 'set cg_debugAnim -2', 'set s_show 3')
        address = f'connect 127.0.0.1:{server.port}'
        host = lab.client('Control', address, settings=flags)
        lab.suite['Player'] = functools.partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
        guest = lab.client('Modern', address, settings=flags)
        for client in (host, guest):
            client.wait('SDL audio driver is "dummy".')
            client.wait('rebel_pilot1/01pil001 offset', 155)
        time.sleep(.75)
        for client in (host, guest):
            client.screenshot('pilot')
            check(client)
        lab.close(guest)
        lab.close(host)


if __name__ == '__main__':
    ensure_test_desktop()
    run(arguments())
