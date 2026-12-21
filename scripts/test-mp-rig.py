"""Check skeletal capabilities and facial playback after recycling a droid's slot."""
import re
import time

from mp_crowd_session import REBEL
from mp_listen_platforms import place
from mp_local_lab import arguments, laboratory


def spawn(player, card):
    start = len(player.text())
    player.do('centerview', f'cmd jar_spawn {card}')
    end = time.monotonic() + 5
    while time.monotonic() < end:
        match = re.search(r'JA:R rig \d+ (\d+) (\d+) (\d) (\d)', player.text()[start:])
        if match:
            slot, animation, lumbar, face = map(int, match.groups())
            print('catalog', card, 'slot', slot, 'animation', animation, 'lumbar', lumbar, 'face', face)
            return slot, lumbar, face, start
        time.sleep(.1)
    raise AssertionError(f'No rendered actor for {card}')


def exercise(options):
    with laboratory(options) as lab:
        client = lab.client('Control', 'devmap gm_flatgrass', settings=(
            'set developer 1', 'set cg_debugAnim -2', 'set d_npcfreeze 1'))
        client.wait('SDL audio driver is "dummy".')
        client.do('notarget', 'god', 'g_doWarmup 0')
        place(client, -800, -500, 48, 0)
        old, lumbar, face, _ = spawn(client, 41275459)  # Mark I
        assert not face and not lumbar
        client.do('cmd jar_undo')
        time.sleep(1.5)
        new, lumbar, face, offset = spawn(client, REBEL)
        assert new == old and lumbar and face
        deadline = time.monotonic() + 13
        while time.monotonic() < deadline:
            poses = re.findall(rf'JA:R face \d+ {new} -?\d+ (\d+) (\d)', client.text()[offset:])
            if poses:
                assert all(ok == '1' for _, ok in poses), poses
                print('Recycled slot', new, 'applied', poses, flush=True)
                return
            time.sleep(.2)
        raise AssertionError('No facial animation applied to replacement')


if __name__ == '__main__':
    exercise(arguments())
