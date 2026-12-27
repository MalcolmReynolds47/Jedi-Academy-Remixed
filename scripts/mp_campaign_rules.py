"""Check the active host settings at real campaign milestones."""
import argparse
from contextlib import contextmanager
import re


def remix_setting(text):
    if not re.fullmatch(r'[1-9][0-9]{0,9}:(0|[1-9][0-9]{0,9}):[01]', text):
        raise argparse.ArgumentTypeError('Expected a canonical FLAGS:SEED:MODE value')
    return text


def party_items(clients, expected):
    rows = [client[2].request('campaignrules').split() for client in clients]
    assert rows and all(row == rows[0] for row in rows), rows
    tag, applied, items = rows[0]
    assert tag == 'campaignrules' and applied == (expected or '-'), (applied, expected)
    assert '1' in items and set(items) <= {'0', '1'}, items
    return items


def include_weapon_items(items, masks):
    # CS_ITEMS indexes the MP item table, not the weapon enum. Co-op
    # preloads the carried kit independently of the map pickups.
    indices = {5: 25, 6: 26, 7: 27, 8: 28, 9: 29, 10: 30, 11: 31,
               12: 35, 13: 36, 14: 37, 15: 23}
    expected = list(items)
    for weapon, item in indices.items():
        if any(mask & (1 << weapon) for mask in masks):
            expected[item] = '1'
    return ''.join(expected)


@contextmanager
def unavailable_bank_file(root, name):
    """Hold one disposable Windows campaign file open without sharing."""
    assert (root.parent.parent / '.jar-test-runtime').is_file()
    assert root.name == 'campaign' and root.parent.name == 'JediAcademyRemixedMP'
    assert re.fullmatch(r'slot-0-[ab](?:-commit)?\.dat', name)
    import ctypes as c
    from ctypes import wintypes as w
    kernel = c.WinDLL('kernel32', use_last_error=True)
    create = kernel.CreateFileW
    create.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, c.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    create.restype = w.HANDLE
    close = kernel.CloseHandle
    close.argtypes = [w.HANDLE]
    close.restype = w.BOOL
    path = root / name
    assert path.is_file() and path.resolve().parent == root.resolve() and path.stat().st_nlink == 1
    handle = create(str(path), 0x80000000, 0, None, 3, 0, None)  # Read only, no sharing.
    if handle == c.c_void_p(-1).value:
        raise c.WinError(c.get_last_error())
    try:
        yield
    finally:
        if not close(handle):
            raise c.WinError(c.get_last_error())
