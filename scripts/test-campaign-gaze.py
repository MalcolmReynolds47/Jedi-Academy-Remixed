"""Follow a scripted look across invisible points, a save and a speaking actor."""

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import mission, Party
from mp_local_lab import arguments
from mp_network_smoke import send


LEFT = (-392, 1248, 56)
RIGHT = (-480, 936, 56)


def targets(client):
    rows = {}
    for record in client[2].request('gaze').split()[1].split(';'):
        if record != '-':
            slot, target, *xyz = record.split(',')
            rows[int(slot)] = (int(target), tuple(map(float, xyz)))
    return rows


def check(party, point):
    party.pump(.23)
    for n, client in enumerate(party.clients):
        rows = targets(client)
        marks = {slot: pos for slot, (dest, pos) in rows.items() if dest == -1 and pos in (LEFT, RIGHT)}
        watching = [(slot, dest) for slot, (dest, _) in rows.items() if dest in marks]
        print('View', n, 'points', marks, 'actors', watching)
        if point is None:
            assert not marks
        else:
            assert list(marks.values()) == [point] and watching


def run(options):
    with mission(options, 't2_dpred') as server:
        party = Party(server, 2)
        for client in party.clients:
            targets(client)
        for name, goal in (('left', LEFT), ('right', RIGHT), ('none', None), ('right', RIGHT)):
            target = 'jaden_look_' + name if goal else name
            party.pump(25, rf'npc_fakeplayer1\(\d+\): set\( "SET_LOOK_TARGET", "{target}"')
            check(party, goal)
            party.offset += len(party.log())
        send(party.lead, 'campaign jar_campaign_save 1')
        party.pump(6, 'Campaign checkpoint saved 1')
        send(party.lead, 'campaign jar_campaign_load 1')
        party.pump(35, 'Campaign checkpoint restored 1, 2 returning, 2 players')
        check(party, RIGHT)
        party.pump(30, r'npc_fakeplayer1\(\d+\): set\( "SET_LOOK_TARGET", "npc_rax"')
        check(party, None)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    run(args)
