"""Drive the packaged multiplayer Context menu through two isolated Windows game windows."""
import ctypes
from ctypes import wintypes
import re
from pathlib import Path
import subprocess
import time

import jar_test_desktop
from mp_listen_platforms import place

WM_ACTIVATE, WM_SETFOCUS = 0x0006, 0x0007
WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x0100, 0x0101, 0x0102
WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP = 0x0200, 0x0201, 0x0202
WM_RBUTTONDOWN, WM_RBUTTONUP = 0x0204, 0x0205
VK_F8, VK_ESCAPE = 0x77, 0x1b
GWL_STYLE, WS_VISIBLE = -16, 0x10000000


def replace_watch(watch: Path, commands: str):
    temporary = watch.with_suffix('.next')
    temporary.write_text(commands)
    deadline = time.monotonic() + 3
    while True:
        try:
            temporary.replace(watch)
            return
        except PermissionError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(.02)


class ContextWindow:
    def __init__(self, client, *, sync_mouse=False):
        self.client = client
        self.sync_mouse = sync_mouse
        jar_test_desktop.require_private_desktop()
        self.user32 = ctypes.WinDLL('user32', use_last_error=True)
        self.user32.PostMessageW.argtypes = (wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
        self.user32.GetWindowThreadProcessId.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.DWORD))
        self.user32.GetWindowThreadProcessId.restype = wintypes.DWORD
        self.user32.GetClassNameW.argtypes = (wintypes.HWND, wintypes.LPWSTR, ctypes.c_int)
        visit_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        self.user32.GetWindowLongW.argtypes = (wintypes.HWND, ctypes.c_int)
        self.user32.GetWindowLongW.restype = wintypes.LONG
        self.user32.EnumDesktopWindows.argtypes = (wintypes.HANDLE, visit_type, wintypes.LPARAM)
        windows = []

        @visit_type
        def visit(hwnd, unused):
            pid = wintypes.DWORD()
            thread = self.user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            if thread and pid.value == client.process.pid:
                name = ctypes.create_unicode_buffer(128)
                self.user32.GetClassNameW(hwnd, name, len(name))
                # The private desktop is intentionally invisible. Check the window's own WS_VISIBLE style.
                if name.value == 'SDL_app' and self.user32.GetWindowLongW(hwnd, GWL_STYLE) & WS_VISIBLE:
                    windows.append((hwnd, thread))
            return True

        desktop = jar_test_desktop.checked(jar_test_desktop.thread_desktop(jar_test_desktop.thread_id()))
        if not self.user32.EnumDesktopWindows(desktop, visit, 0):
            raise ctypes.WinError(ctypes.get_last_error())
        if len(windows) != 1:
            raise RuntimeError(f'Expected one shown SDL window on the private desktop for PID {client.process.pid}, found {len(windows)}')
        self.hwnd, self.window_thread = windows[0]

    def verify_target(self):
        jar_test_desktop.require_private_desktop()
        pid = wintypes.DWORD()
        thread = self.user32.GetWindowThreadProcessId(self.hwnd, ctypes.byref(pid))
        if pid.value != self.client.process.pid or thread != self.window_thread:
            raise RuntimeError('The test window is gone or has changed owners.')

    def post(self, message, wparam, lparam):
        self.verify_target()
        if not self.user32.PostMessageW(self.hwnd, message, wparam, lparam):
            raise ctypes.WinError(ctypes.get_last_error())

    def key(self, code, down):
        scan = self.user32.MapVirtualKeyW(code, 0)
        self.post(WM_KEYDOWN if down else WM_KEYUP, code, 1 | scan << 16 | (0 if down else 0xc0000000))

    def focus(self):
        # Deliver focus messages only to the selected private SDL window.
        self.post(WM_ACTIVATE, 1, 0)
        self.post(WM_SETFOCUS, 0, 0)
        time.sleep(.15)

    def send_binding(self, code, *, hold=False):
        def send():
            self.key(code, True)
            if not hold:
                self.key(code, False)

        return self.dispatch_binding(send)

    def dispatch_binding(self, send):
        self.focus()
        # Binds run after queued commands. Let the CFG poller finish first,
        # then resume it with F8 after the game receives the requested key.
        watch = self.client.profile / 'watch.cfg'
        contents = watch.read_text()
        offset = len(self.client.text())
        marker = 'TEST_BINDING_READY'
        replace_watch(watch, f'echo {marker}\n')
        try:
            self.wait_text(offset, marker, resume_watch=True)
        finally:
            replace_watch(watch, contents)
        offset = len(self.client.text())
        send()
        self.key(VK_F8, True)
        self.key(VK_F8, False)
        return offset

    def open(self):
        offset = self.send_binding(ord('C'), hold=True)
        self.wait_text(offset, ' : jarselection ')
        self.cvar('jar_mpMenuOpen', 1)

    def wait_text(self, offset, marker, *, resume_watch=False):
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            pending = self.client.text()[offset:]
            if marker in pending:
                return
            # Windows can briefly deny the engine's read across replace().
            # Restart only the failed poll, once, while the file contains
            # just the ready marker. Never repeat the requested game input.
            if resume_watch and "couldn't exec watch.cfg" in pending:
                resume_watch = False
                self.key(VK_F8, True)
                self.key(VK_F8, False)
            time.sleep(.05)
        raise AssertionError((self.client.name, marker, self.client.text()[offset:][-1200:]))

    def cvar(self, name, value):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            offset = len(self.client.text())
            self.client.do(name)
            lines = re.sub(r'\^[0-9]', '', self.client.text()[offset:])
            if f'Cvar {name} = "{value}"' in lines:
                return
        raise AssertionError((name, value, lines))

    def point(self, x, y):
        self.focus()
        # Bound the relative in-game cursor against both corners of its 640x480 canvas.
        for ax, ay in ((2, 2), (795, 595), (1, 1), (x+1, y+1)):
            self.post(WM_MOUSEMOVE, 0, ax | ay << 16)
            if self.sync_mouse:
                # Let the native input loop consume each delta separately under load.
                self.client.do("wait 2")
            else:
                time.sleep(.055)

    def press_mouse(self, x, y, *, right=False):
        pos = (x+1) | (y+1) << 16
        down, up, mask = (WM_RBUTTONDOWN, WM_RBUTTONUP, 2) if right else (WM_LBUTTONDOWN, WM_LBUTTONUP, 1)
        self.post(down, mask, pos)
        if self.sync_mouse:
            self.client.do("wait 2")
        else:
            time.sleep(.07)
        self.post(up, 0, pos)
        time.sleep(.15)

    def click(self, x, y, *, right=False):
        self.point(x, y)
        self.press_mouse(x, y, right=right)

    def select(self, slot, own=False):
        offset = len(self.client.text())
        self.click(447 if own else 320, 125 if own else 240)
        if not own:
            self.wait_text(offset, 'Player selected.')
        return self.selection(offset, slot)

    def selection(self, offset, slot, *, health=None, armor=None):
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            for row in re.findall(r'serverCommand: \d+ : jarselection ([^\r\n]+)', self.client.text()[offset:]):
                fields = row.split()
                if int(fields[0]) != slot:
                    continue
                if slot < 0:
                    return None
                if len(fields) < 21 or int(fields[4]) != 4:
                    continue
                result = dict(identity=int(fields[3]), health=int(fields[10]), armor=int(fields[20]))
                if (health is None or health == result['health']) and (armor is None or armor == result['armor']):
                    return result
            time.sleep(.05)
        raise AssertionError((self.client.name, slot, health, armor, self.client.text()[offset:][-1200:]))

    def edit(self, field, draft, *, release=False, submit=True, player=False):
        self.click(430 if field == 'health' else 550, 160 if player else 332)
        if release:
            self.key(ord('C'), False)
            self.cvar('jar_mpMenuOpen', 1)
            self.cvar('jar_mpMenuTyping', 1)
        for char in draft:
            self.post(WM_CHAR, ord(char), 1)
        if submit:
            self.click(452, 216 if player else 351)
            self.cvar('jar_mpMenuTyping', 0)

    def close(self):
        self.key(ord('C'), False)
        self.key(VK_ESCAPE, True)
        self.key(VK_ESCAPE, False)
        self.cvar('jar_mpMenuOpen', 0)


def join_context_players(mod, profile, run, stack, player, free_port, *, map_name='jar_skyrelay'):
    port = free_port()

    def join(name, entry, listen=False):
        client = player(name, mod, profile / name, run, port if listen else free_port(), entry,
                        renderer='rdjar-mp-vanilla' if listen else 'rdjar-mp-rend2', startup={'in_nograb': 1})
        stack.callback(client.close)
        client.ready()
        client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
                  'exec jar-mp-controls.cfg', 'cmd jar_tool 15', 'cg_draw2D 1', 'cg_drawGun 0',
                  'cg_thirdPerson 0', 'con_notifytime 0', 'developer 1', 'bind F8 "execq watch.cfg"')
        return client, ContextWindow(client)

    host, a = join('Host', 'devmap ' + map_name, True)
    guest, b = join('Late', f'connect 127.0.0.1:{port}')
    return host, a, guest, b


def exercise_player_context(mod, profile, run, stack, player, free_port):
    host, a, guest, b = join_context_players(mod, profile, run, stack, player, free_port)
    host.do('g_forcerespawn 1')
    place(host, 120, 0, 48, 180)
    place(guest, -120, 0, 48, 0)
    for client in (host, guest):
        client.do('centerview')
        client.record('contextplayers')

    a.open()
    a.select(0, own=True)
    offset = len(host.text())
    a.edit('health', '7q3', release=True, player=True)
    a.selection(offset, 0, health=73)
    offset = len(host.text())
    a.edit('armor', '31', player=True)
    original = a.selection(offset, 0, health=73, armor=31)
    host.screenshot('your-player')

    b.open()
    b.select(1, own=True)
    selected = b.select(0)
    assert selected == original
    offset = len(guest.text())
    b.edit('health', '64', release=True, player=True)
    b.selection(offset, 0, health=64, armor=31)
    guest.screenshot('remote-player')
    time.sleep(.45)
    offset = len(guest.text())
    b.click(446, 344)  # Revert property.
    b.selection(offset, 0, health=73, armor=31)
    time.sleep(.45)
    offset = len(guest.text())
    b.edit('armor', '46', player=True)
    b.selection(offset, 0, armor=46)
    b.edit('armor', '99', submit=False, player=True)
    b.cvar('jar_mpMenuTyping', 1)
    guest.screenshot('pending-armor')
    offset = len(guest.text())
    # Personal consent is a single stateful button above the HUD.
    a.click(100, 365)  # Block tools on me.
    b.selection(offset, -1)
    b.cvar('jar_mpMenuTyping', 0)
    b.click(452, 216)
    b.click(320, 240)
    b.wait_text(offset, 'That player blocked tools on themselves.')
    guest.screenshot('consent-revoked')
    offset = len(host.text())
    a.click(550, 125)  # Refresh the target player's own panel.
    a.selection(offset, 0, health=73, armor=46)
    a.click(100, 365)  # Allow tools on me again.
    host.do('jar_playerTools 0')
    offset = len(guest.text())
    b.click(320, 240)
    b.wait_text(offset, 'The server disabled tools on other players.')
    b.select(1, own=True)
    offset = len(guest.text())
    b.edit('health', '81', player=True)
    b.selection(offset, 1, health=81)
    host.do('jar_playerTools 1')
    b.close()

    # A delayed click from the prior life must fail even if its network slot is reused.
    old = a.select(1)
    guest.do('kill')
    time.sleep(4)
    place(guest, -120, 0, 48, 0)
    new = a.select(1)
    assert old['identity'] != new['identity']
    offset = len(host.text())
    host.do(f"cmd jar_property armor_999 {old['identity']}")
    a.wait_text(offset, 'Selection changed')
    a.selection(offset, 1, armor=new['armor'])
    offset = len(host.text())
    a.edit('armor', '57', player=True)
    a.selection(offset, 1, armor=57)
    a.close()
    time.sleep(.4)
    for client in (host, guest):
        client.do('stoprecord')
    return dict(map='jar_skyrelay', host_renderer=host.renderer, guest_renderer=guest.renderer,
                before_remote=original, remote_health=64, reverted_health=73,
                armor_after_revocation=46, guest_self_health_server_disabled=81,
                old_guest=old, respawned_guest=new, respawned_guest_armor=57)


def compare_player_context(reader, run):
    result = {}
    for name, expected in [('Host', [(73, 31), (64, 31), (73, 31), (73, 46)]),
                           ('Late', [(81, None), (None, 57)])]:
        demo, = run.glob(f'{name}-contextplayers.dm_*')
        output = subprocess.check_output([str(reader), '--actor-combat-demo', str(demo)], text=True)
        rows = [tuple(map(int, row.split()[:3])) for row in output.splitlines()]
        if name == 'Host':
            assert all(armor != 99 for _, _, armor in rows)
        if name == 'Late':
            assert all(armor != 999 for _, _, armor in rows)
        at = 0
        checkpoints = []
        for health, armor in expected:
            while at < len(rows):
                stamp, hp, ap = rows[at]
                at += 1
                if (health is None or hp == health) and (armor is None or ap == armor):
                    checkpoints.append(dict(time=stamp, health=hp, armor=ap))
                    break
            else:
                raise AssertionError((name, health, armor, checkpoints, rows[-5:]))
        result[name] = dict(snapshots=len(rows), checkpoints=checkpoints)
    return result
