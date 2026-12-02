"""Exercise native RBSP floor/wall contact and keep occupied placements atomic."""
from hashlib import file_digest, sha256
import math
from pathlib import Path
import re
import struct

from mp_arsenal_smoke import menu_command
from mp_network_smoke import aim, position_wire_client, snapshot, snapshot_entities
from mp_world_smoke import checksum, decode, legacy_header


FRAGMENT = 16940136  # models/chunks/crate/crate2_1.md3
CONTACT = (312.32623291015625, 899.890869140625, 2.9820120334625244)
ANGLES = (-4.638280391693115, -0.4759495258331299, 2.2820932865142822)
MINS = (-2.6474318504333496, -6.5112199783325195, -3.30793833732605)
MAXS = (2.6790337562561035, 6.510139465332031, 3.240403413772583)


def seed_group(directory, slot, pose, angles=ANGLES):
    # Freeze the originally simulated fragment at the measured contact pose so
    # its frame and orientation survive every copy and journal comparison.
    data = legacy_header((directory / 'clearance_seed.0.jrw').read_bytes())
    struct.pack_into('<II', data, 12, 2, 0)
    for position, rotation in (((-700., -500., 64.), ANGLES), (pose, angles)):
        data.extend(struct.pack('<6I16f', FRAGMENT, 1, 1, 0, 0, 0, 5., *position,
                                *rotation, *MINS, *MAXS, 0., 0., 0.))
    data.extend(struct.pack('<I', checksum(data)))
    (directory / (slot + '.0.jrw')).write_bytes(data)


def check_fragment_clearance(clients, save, evidence, modules):
    owner, guest = clients
    rcon, directory = save
    def clear():
        assert 'world cleared' in rcon('jar_world_clear')

    def journal(slot, count):
        reply = rcon('jar_world_save ' + slot)
        assert f'Saved {slot} revision 1: {count} objects, 0 attachments' in reply, reply
        path = directory / (slot + '.0.jrw')
        return decode(path), sha256(path.read_bytes()).hexdigest()

    def refused(slot):
        reply = rcon('jar_world_load ' + slot)
        assert 'Not enough clear space' in reply, reply
        status = rcon('jar_world_status')
        assert 'World: 0 objects, 0 attachments, 0 pending' in status, status
        return reply.splitlines()[-1]

    def load(slot, count):
        reply = rcon('jar_world_load ' + slot)
        assert f'Loaded {slot} revision 1: {count} objects, 0 attachments' in reply, reply

    position_wire_client(*owner[1:3], (312, 780, 24), 90, 6)
    position_wire_client(*guest[1:3], (1600, -1200, 24), 180, 6)
    _, empty_digest = journal('clearance_seed', 0)
    for name, dz in (('penetrating', -12), ('above', 4), ('resting', 0)):
        seed_group(directory, name, (*CONTACT[:2], CONTACT[2] + dz))

    seed_group(directory, 'inside_wall', (1048., 0., 55.))
    # The unobstructed first member must not be left behind by a later rejection.
    buried = refused('penetrating')
    wall = refused('inside_wall')
    _, unchanged = journal('after_buried', 0)
    assert unchanged == empty_digest
    # The same geometry must still reject a connected player even above the floor.
    position_wire_client(*guest[1:3], (*CONTACT[:2], 24), 0, 5)
    occupied = refused('above')
    _, unchanged = journal('after_occupied', 0)
    assert unchanged == empty_digest
    position_wire_client(*guest[1:3], (1600, -1200, 24), 180, 6)

    load('above', 2)
    # Select the nearer native prop by its real authoritative entity number.
    listing = rcon('entitylist')
    numbers = list(map(int, re.findall(r'\b(\d+):\s*ET_GENERAL\s+jar_prop\b', listing)))
    assert len(numbers) == 2, numbers
    for client in clients:
        snapshot(client, lambda f: set(snapshot_entities(f[13])) == set(numbers))
    menu_command(owner, f'select {numbers[1]}')
    selection = snapshot(owner, lambda f: int(f[10]) == numbers[1] and int(f[12]) == FRAGMENT)
    token = int(selection[11])
    menu_command(owner, f'copy {token}')
    # Aim at the upright BSP brush while standing on its approach floor.
    position_wire_client(*owner[1:3], (800, 0, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=5)
    menu_command(owner, f'paste {token}')
    snapshot(owner, lambda f: f[42] == '1')
    pasted, _ = journal('pasted_wall', 3)
    copies = [n for n in pasted['nodes'] if 990 < n[7] < 1024]
    assert len(copies) == 1, [n[7:10] for n in pasted['nodes']]
    copy, = copies
    assert copy[0] == FRAGMENT and copy[1] == 1 and copy[10:13] == ANGLES
    assert 0 < 1024 - (copy[7] + copy[16]) < 4 and 0 < copy[9] < 220, copy
    menu_command(owner, 'undo')
    snapshot(owner, lambda f: f[42] == '0')
    _, before_paste = journal('before_occupied_paste', 2)
    # Undo clears Context selection; select the still-existing source again.
    position_wire_client(*owner[1:3], (312, 780, 24), 90, 6)
    menu_command(owner, f'select {numbers[1]}')
    snapshot(owner, lambda f: int(f[11]) == token and int(f[12]) == FRAGMENT)
    position_wire_client(*owner[1:3], (800, 0, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=5)
    # Keep the native player just off the aiming ray but inside the near edge
    # of the fragment's projected destination. The ray still reaches the wall.
    position_wire_client(*guest[1:3], (1008, 18, 24), 0, 5)
    wire_log = Path(owner[2].log.name)
    offset = wire_log.stat().st_size
    menu_command(owner, f'paste {token}')
    snapshot(owner, lambda _: b'Not enough clear space for the whole assembly' in wire_log.read_bytes()[offset:])
    _, after_paste = journal('after_occupied_paste', 2)
    assert after_paste == before_paste
    position_wire_client(*guest[1:3], (1600, -1200, 24), 180, 6)
    clear()
    position_wire_client(*owner[1:3], (312, 780, 24), 90, 6)

    # y >= -8192 and z <= 0 is solid. At 45 degrees of roll the difference
    # between world Z and Y offsets is sqrt(2) * local Z. The MD3's lowest
    # local vertex is -2.953125: every point inside the side plane is above
    # the top, even though both faces overlap the rotated enclosure.
    corner = (120., -8194.5, 3.3)
    gap = (corner[2] + (-8192-corner[1])) / math.sqrt(2) - 2.953125
    assert gap > 1.1
    seed_group(directory, 'corner', corner, (0., 0., 45.))
    load('corner', 2)
    accepted, _ = journal('corner_full', 2)
    edge, = [n for n in accepted['nodes'] if n[10:13] == (0., 0., 45.)]
    corner_overlap = (edge[8] + edge[17] + 8192, -(edge[9] + edge[15]))
    assert min(corner_overlap) > 1, corner_overlap
    clear()
    load('resting', 2)
    restored, full_digest = journal('clearance_roundtrip', 2)
    contact = [n for n in restored['nodes'] if n[7:10] == CONTACT]
    assert len(contact) == 1 and contact[0][0] == FRAGMENT and contact[0][10:13] == ANGLES, restored['nodes']
    assert restored['version'] > 1 and contact[0][9] + contact[0][15] < -.3, restored
    clear()
    load('clearance_roundtrip', 2)
    again, digest = journal('clearance_resaved', 2)
    assert digest == full_digest and again['nodes'] == restored['nodes']
    artifact = evidence / 'clearance-roundtrip.jrw'
    artifact.write_bytes((directory / 'clearance_roundtrip.0.jrw').read_bytes())
    clear()
    module_sha256 = {}
    for path in modules:
        with path.open('rb') as stream:
            module_sha256[path.name] = file_digest(stream, 'sha256').hexdigest()
    return dict(module_sha256=module_sha256, model='models/chunks/crate/crate2_1.md3', contact=CONTACT, angles=ANGLES,
                saved_bounds_bottom=contact[0][9] + contact[0][15], full_save=artifact.name, full_save_sha256=full_digest,
                saved_nodes=len(restored['nodes']), journal_version=restored['version'],
                rejected_buried=buried, rejected_wall=wall, rejected_occupied=occupied, unchanged_empty_sha256=empty_digest,
                blocked_clipboard_preserved_sha256=after_paste,
                pasted_at_wall=copy[7:10], clear_corner=corner, enclosing_overlap=corner_overlap, separating_gap=gap)
