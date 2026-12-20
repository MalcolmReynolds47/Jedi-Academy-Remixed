"""Check the multiplayer title-screen hosting controls through a graphical game window."""
from io import BytesIO
import time
from zipfile import ZipFile

from PIL import Image
from mp_listen_context_players import ContextWindow, replace_watch, WM_CHAR

TITLES = {'jar_switchyard': 'Ashfall Freight Switchyard', 'jar_skyrelay': 'Cirrus Relay',
          'gm_construct': 'gm_construct', 'gm_flatgrass': 'gm_flatgrass'}


def preview_score(screenshot, package, name):
    original = name.startswith('jar_')
    with ZipFile(package / ('jar-play-maps.pk3' if original else 'jar-gmod-maps.pk3')) as archive:
        with Image.open(BytesIO(archive.read('levelshots/' + name + ('.jpg' if original else '.png')))) as image:
            # Match HostMapsPaint: 128 wide, 80 high for the original maps
            # and 85.33 high for the two 3:2 GMod previews.
            height = 128 * image.height / image.width
            artwork = image.convert('L').resize((32, round(height / 4)), Image.Resampling.BOX)
    with Image.open(screenshot) as image:
        w, h = image.size
        box = tuple(round(v * scale) for v, scale in zip((37, 128, 165, 128 + height), (w/640, h/480, w/640, h/480)))
        card = image.crop(box).convert('L').resize(artwork.size, Image.Resampling.BOX)
    a, b = list(artwork.tobytes()), list(card.tobytes())
    am, bm = sum(a)/len(a), sum(b)/len(b)
    numerator = sum((v-am)*(u-bm) for v, u in zip(a, b))
    denominator = (sum((v-am)**2 for v in a) * sum((u-bm)**2 for u in b))**.5
    return numerator / denominator if denominator else 0


def press(window, key):
    window.key(key, True)
    window.key(key, False)
    time.sleep(.18)  # Let SDL apply the input before the next submitted render command.


def focus_label(window, label, rect):
    """Tab through the actual native controls until their painted label has focus."""
    host = window.client
    window.focus()
    path = host.profile / 'screenshots' / 'menu-focus.png'
    for step in range(25):
        path.unlink(missing_ok=True)
        host.screenshot('menu-focus')
        with Image.open(path) as image:
            w, h = image.size
            x1, y1, x2, y2 = rect
            crop = image.crop((round(x1*w/640), round(y1*h/480),
                               round(x2*w/640), round(y2*h/480))).convert('RGB')
            # The native menu paints only its focused label in the cyan accent.
            accent = sum(count for count, (r, g, b) in crop.getcolors(crop.width*crop.height)
                         if g-r > 45 and b-r > 70 and b > 112)
            if accent >= 9:
                image.save(path.with_name("focus-" + label.replace(" ", "-").replace(":", "") + ".png"))
                return
        press(window, 0x09)  # Tab
    raise AssertionError(f'{host.renderer}: keyboard focus never reached {label}')


def launch_from_card(host, package, name):
    host.wait('LISTEN_TEST_ENTRY', 60)
    window = ContextWindow(host)
    host.screenshot('title')
    focus_label(window, "Sandbox", (40, 218, 115, 246))
    press(window, 0x0d)
    host.screenshot('sandbox')
    focus_label(window, "Host JA:R Sandbox", (40, 218, 155, 246))
    press(window, 0x0d)
    host.screenshot('host-settings')
    focus_label(window, "Browse maps", (278, 178, 348, 197))
    press(window, 0x0d)
    host.screenshot('browse')
    focus_label(window, "Search", (312, 55, 355, 77))
    press(window, 0x0d)
    for ch in TITLES[name]:
        window.post(WM_CHAR, ord(ch), 1)
    window.cvar('ui_jarHostMapSearch', TITLES[name])
    # Map inspection and painting continue across UI frames after text input.
    deadline = time.monotonic() + 6
    while True:
        image = host.profile / 'screenshots/map-card.png'
        image.unlink(missing_ok=True)
        host.screenshot('map-card')
        score = preview_score(image, package, name)
        if score >= .75 or time.monotonic() >= deadline:
            break
        time.sleep(.15)
    if score < .75:
        raise AssertionError(f'{name}: rendered preview does not match its levelshot ({score:.3f})')
    press(window, 0x0d)  # Finish editing the search field.
    focus_label(window, "first map card", (40, 213, 163, 227))
    press(window, 0x0d)
    window.cvar('ui_jarHostMap', name)

    # The menu appends the map command. Let the test CFG loop drain first.
    focus_label(window, "Start server", (460, 444, 563, 467))
    host.do('set activeAction "execq watch.cfg;"')  # Resume polling at the first active snapshot.
    watch = host.profile / 'watch.cfg'
    original = watch.read_text()
    replace_watch(watch, 'echo HOST_MENU_READY_TO_START\n')
    host.wait('HOST_MENU_READY_TO_START')
    replace_watch(watch, original)
    press(window, 0x0d)
    host.wait('CL_InitCGame', 40)
    return {'search': TITLES[name], 'preview_correlation': round(score, 4)}
