# SPDX-License-Identifier: GPL-2.0-only
"""Reserve the first Vjun III conversation for either player, including on reload."""
from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, exit_arena, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send


def exercise(args, name):
    def fixture(mod):
        # An unarmed bystander enters the brush first. Use a second NPC
        # as a visible marker for dispatch, without any dialogue assets.
        marker = '{ "classname" "NPC_Kyle" "origin" "980 0 36" "targetname" "t208" }'
        exit_arena(mod, name, marker, [('Droid_R5D2', '', 540, 0)])
        path = mod / 'maps' / (name + '.bsp')
        data = path.read_bytes()
        old = b'"target" "go"  '
        assert data.count(old) == 1
        path.write_bytes(data.replace(old, b'"target" "t208"'))

    with mission(args, name, fixture=fixture, sv_fps=40, cheats=False) as server:
        p = Party(server, 2)
        p.pump(1.65)
        for client in p.clients:
            client[2].request('arsenal')
        p.pump(.25)

        def check(label, count):
            views = [len(p.actors(19, n)) for n in range(2)]
            print(name, label, views, flush=True)
            assert views == [count, count]

        assert all(len(p.actors(35, n)) == 1 for n in range(2))  # CLASS_R5D2
        check('bystander', int(name != 'vjun3'))
        if name != 'vjun3':
            return
        send(p.lead, 'campaign jar_campaign_save 1')
        p.pump(8, 'Campaign checkpoint saved 1')
        send(p.lead, 'campaign jar_campaign_load 1')
        p.pump(25, 'Campaign checkpoint restored 1, 2 returning, 2 players')
        p.pump(.4)
        check('restored', 0)
        # Let the guest walk around the host and into the brush first.
        p.controller = 1
        p.hold('gunshot 3 0 -48 256 50 100 0 0', .65)
        for seat, side in [(1, 56), (0, -56)]:
            p.controller = seat
            p.hold(f'gunshot 3 0 492 {side} 50 112 0 0', 3.1)
            p.pump(.45)
            x, y, _ = player_origin(p.latest[seat])
            assert 400 <= x <= 700 and abs(y) < 96, (seat, x, y)
            check('guest' if seat else 'once', 1)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 2
    exercise(options, 'hoth3')
    exercise(options, 'vjun3')
