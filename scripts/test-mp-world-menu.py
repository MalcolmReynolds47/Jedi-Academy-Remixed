"""Check real host and guest travel menus, including physical UI hit boxes."""
import json
import time

from mp_listen_context_players import ContextWindow, VK_ESCAPE
from mp_listen_pause import tap

from mp_local_lab import arguments, check_status, laboratory

def test_ui(args):
    with laboratory(args) as lab:
        owner = lab.start(settings=('set developer 1', 'set ui_jarWorldMap gm_flatgrass', 'set jar_worldIdleSeconds 0'))
        guest = lab.client('Guest', f'connect 127.0.0.1:{lab.port}', settings=('set developer 1',))
        current = check_status(lab.port, [owner.name, guest.name])
        session = current['jar_worldSession']
        for player in owner, guest:
            player.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
                      'cg_draw2D 1', 'cg_drawGun 0', 'con_notifytime 0', 'developer 1')
        ow = ContextWindow(owner, sync_mouse=True)
        gw = ContextWindow(guest, sync_mouse=True)
        tap(ow, VK_ESCAPE)
        owner.screenshot('pause')
        ow.click(106, 347)
        owner.wait(' : jar_world_player 1 "Guest', 8)
        owner.screenshot('worlds')
        ow.click(264, 455)
        owner.screenshot('create')
        ow.click(496, 455)
        guest.wait('World 2 is ready.', 25)
        tap(gw, VK_ESCAPE)
        guest.screenshot('invited')
        gw.click(527, 350)
        gw.cvar('ui_jarWorldOffer', '')
        check_status(lab.port, [owner.name, guest.name], session=session)
        owner.wait(' : jar_world_info 2 gm_flatgrass ', 8)
        time.sleep(2.6)
        ow.click(133, 185)
        owner.screenshot('destination')
        ow.click(518, 455)
        owner.wait('JA:R travel: Joined the new world.', 25)
        check_status(lab.port, [guest.name], session=session)
        check_status(lab.port+1, [owner.name], 2, 'gm_flatgrass', session=session)
        tap(gw, VK_ESCAPE)
        gw.click(106, 347)
        guest.wait(' : jar_world_player 2 "Control', 8)
        gw.click(133, 185)
        guest.screenshot('roster')
        gw.click(518, 455)
        guest.wait('JA:R travel: Joined the new world.', 25)
        check_status(lab.port+1, [owner.name, guest.name], 2, 'gm_flatgrass', session=session)
        for player in owner, guest:
            assert 'Unknown client game command: jar_world_' not in player.text()
        lab.stop(owner)
        result = dict(created_with_click=True, declined=True, joined_later=True, shared_roster=True)
        (lab.results/'result.json').write_text(json.dumps(result, indent=2)+'\n')
        print(result)


if __name__ == '__main__':
    test_ui(arguments())
