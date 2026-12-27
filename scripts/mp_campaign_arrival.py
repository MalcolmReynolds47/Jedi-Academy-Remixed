"""Read the MP campaign wire state and assess private screenshots from two clients."""
from collections import Counter
from hashlib import sha256
from pathlib import Path
import csv
import re
import time

from PIL import Image, ImageChops


# Same eight exceptions as PlayableChapter in g_jar_campaign.c.
BRIEFINGS = {'yavin1', 't1_inter', *(f'academy{n}' for n in range(1, 7))}
SIZES = (800, 600)
MISSION = re.compile(r' : jar_mission "([0-9 -]+)" (\d+) (\d+) (\d+)')
SCENE = re.compile(r' : jar_scene ([\d +.eE-]+)')
POSITION = re.compile(r'maps/([a-z0-9_]+)\.bsp \((-?\d+) (-?\d+) (-?\d+)\) : (-?\d+)')
HARD_ERRORS = re.compile(
    r'(?i)(?:Campaign (?:camera path|skip script) unavailable|Campaign could not record mission start|'
    r'Com_Error:|ERROR: .*?MAX_[A-Z_]+|RE_Drop|Server connection timed out|'
    r'reliable command buffer overflow|could not load (?:map|collision map)|CL_Parse.*bad command|'
    r'VM_Create on .* failed|Bad cgame system trap|unhandled exception)')
ASSET_WARNING = re.compile(
    r"(?i)(?:not found|cannot (?:open|load)|can.t (?:find|open|load)|couldn.t (?:find|open|load|register)|"
    r"failed to (?:open|load|register|parse)|effect file load failed|missing (?:shader|texture|model|sound)|"
    r"no image|invalid shader|"
    r"using default|file .* doesn.t exist|could not (?:open|load|find|register)|unknown token)")
ASSET_NAME = re.compile(r'(?i)\b(?:sound|models|scripts|video|gfx|textures|sprites|effects|menu|'
                        r'levelshots|maps|ui|music|shaders|ext_data|fonts|jar)/[\w./-]+')


def catalog():
    source = Path(__file__).resolve().parents[1] / 'docs/JAR-campaign-audit.csv'
    with source.open(encoding='utf8', newline='') as records:
        maps = [row['map'] for row in csv.DictReader(records)]
    assert len(maps) == len(set(maps)) == 34 and BRIEFINGS <= set(maps)
    assert all(re.fullmatch('[a-z0-9_]+', name) for name in maps)
    return maps


def state(text):
    # Server commands name the map by its fixed numeric save ID. Do not use
    # the printed level title or the presence of a loading screen as evidence.
    missions = MISSION.findall(text)
    scenes = SCENE.findall(text)
    if not missions or not scenes:
        return None
    record, actions, catch_up, roles = missions[-1]
    menu = list(map(int, record.split()))
    fields = scenes[-1].split()
    if len(menu) != 10 or len(fields) != 18:
        return None
    flags, camera, movie, start, length = map(int, fields[:5])
    return dict(mission=menu[1], serial=menu[0], controller=menu[8], actions=int(actions),
                catch_up=int(catch_up), roles=int(roles), choosing=bool(menu[6] or menu[7] or menu[9] >= 0),
                flags=flags, camera=camera, movie=movie, movie_start=start, movie_length=length,
                fade_ms=int(fields[6]), fade_to=float(fields[14]),
                locked=bool(movie or flags & 3), hide_hud=bool(movie or flags & 9))


def same_scene(pair):
    if not all(pair):
        return False
    keys = ('serial', 'mission', 'roles', 'flags', 'camera', 'movie', 'movie_start', 'movie_length')
    return all(pair[0][key] == pair[1][key] for key in keys)


def party_ready(pair, map_id, *, restarted=False):
    if not same_scene(pair):
        return False
    owner, guest = pair
    if owner['mission'] != map_id or (owner['controller'], guest['controller']) != (1, 0):
        return False
    # Four bits per seat. Ignore DOWN here so a party can still skip a scene.
    roles = owner['roles'] & ~0x88
    if not restarted:
        return roles == 0x17
    # On a playable map restart the faster client can lead the opening
    # scene. Only its partner can catch up. Ownership stays with seat zero.
    follow = (owner['catch_up'], guest['catch_up'])
    return (roles == 0x17 and follow == (0, 1)) or (roles == 0x35 and follow == (1, 0))


def playable(pair, map_id, *, restarted=False):
    return (party_ready(pair, map_id, restarted=restarted) and not pair[0]['roles'] & 0x88
            and all(not (s['choosing'] or s['locked'] or s['hide_hud']) and s['fade_to'] < .95
                    for s in pair))


def shot_path(player, label):
    return player.profile / 'screenshots' / (label + '.png')


def frame(path):
    # The console acknowledgement can precede the final PNG block.
    stop = time.monotonic() + 12
    while True:
        if path.is_file() and path.stat().st_size >= 12:
            with path.open('rb') as stream:
                stream.seek(-8, 2)
                if stream.read() == b'IEND\xaeB\x60\x82':
                    break
        if time.monotonic() > stop:
            raise AssertionError(f'Incomplete frame {path.name}')
        time.sleep(.06)
    with Image.open(path) as picture:
        assert picture.size == SIZES, picture.size
        return picture.convert('RGB')


def picture_stats(image):
    # Ignore the cinematic bars, subtitles, crosshair margins and HUD gutters.
    pixels = image.crop((80, 88, 720, 474)).convert('L')
    hist = pixels.histogram()
    total = sum(hist)
    low = high = occupied = 0
    for i, count in enumerate(hist):
        occupied += count
        if occupied <= total * .01:
            low = i + 1
        if occupied < total * .99:
            high = i + 1
    dominant = max(sum(hist[i:i+8]) for i in range(0, 256, 8)) / total
    return dict(p01=low, p99=high, dominant=round(dominant, 4),
                visible=high - low >= 10 and dominant < .965,
                black=round(sum(hist[:5]) / total, 4), white=round(sum(hist[-5:]) / total, 4),
                fingerprint=sha256(pixels.tobytes()).hexdigest()[:16])


def hud_pixels(before, hidden, restored):
    # A static colored pixel that vanishes only in the middle frame provides
    # stronger evidence than a position check or a cvar query on its own.
    def distance(a, b):
        r, g, b = ImageChops.difference(a, b).split()
        return ImageChops.lighter(ImageChops.lighter(r, g), b)

    def count(box):
        a, b, c = (picture.crop(box) for picture in (before, hidden, restored))
        change = ImageChops.darker(distance(a, b), distance(c, b))
        stable = distance(a, c).point(lambda d: 255 if d <= 28 else 0)
        return sum(ImageChops.darker(change, stable).histogram()[42:])

    # Restrict the check to the two arcs. Score text and numeric labels
    # alone do not establish that either meter is present.
    return dict(left=count((17, 470, 133, 575)), right=count((666, 470, 782, 575)))


def turn(text, level):
    rows = [list(map(int, m[1:])) for m in POSITION.findall(text) if m[0] == level]
    assert len(rows) == 3, rows
    a, b, c = [r[-1] for r in rows]
    # Use signed, wrapped yaw so a turn through zero still counts.
    return dict(origin=rows[0][:3], yaw=[a, b, c], right=(b - a + 180) % 360 - 180,
                left=(c - b + 180) % 360 - 180)


def diagnostics(paths):
    # Keep full local logs separately. Put only asset tokens and counts in
    # the report, without echoing the installation path or host settings.
    result = {}
    for path in paths:
        missing, errors, probes = Counter(), Counter(), 0
        text = re.sub(r'\^[0-9]', '', path.read_text(encoding='utf8', errors='replace'))
        for line in text.splitlines():
            fatal = HARD_ERRORS.search(line)
            if fatal:
                errors[fatal[0].split(':', 1)[0][:64]] += 1
            # The filesystem probes every candidate extension before opening
            # the first match. Report actual loader diagnostics separately.
            if "Can't find " in line:
                probes += 1
            elif ASSET_WARNING.search(line):
                missing.update(t.lower().rstrip('.') for t in ASSET_NAME.findall(line))
        result[path.name] = dict(assets=dict(missing), errors=dict(errors), probes=probes)
    return result
