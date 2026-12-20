"""Optional full Zonju campaign drive using two clients and normal controls.

Place beside test-campaign-tier-two.py and use the same four path arguments.
The map starts with cheats disabled. The only campaign action is the host
skipping the midpoint cinematic. The route is sensitive to obstacle timing
and enemy fire. A failed drive needs manual review before filing a bug.
"""
from pathlib import Path
import math
import runpy
import sys

from jar_test_desktop import ensure_test_desktop

tier = runpy.run_path(str(Path(__file__).with_name('test-campaign-tier-two.py')))

# Follow the main canyon, enter the ruins from the south and take the right
# arch toward the final ramp. Coordinates are steering goals, never warps.
TRACK = (
    (-17664, -3808), (-17664, -3136), (-17664, -2304), (-17664, -1472), (-17664, -640),
    (-17437, 192), (-17443, 1024), (-17757, 1856), (-18176, 2688), (-18665, 3520),
    (-19025, 4352), (-19823, 5184), (-20032, 6016), (-20445, 6848), (-20649, 7680),
    (-21137, 8512), (-21248, 9344), (-21248, 10176), (-21027, 11008), (-20596, 11840),
    (-19904, 12672), (-19072, 13504), (-18240, 14336), (-17408, 15168), (-16576, 16000),
    (-15744, 16832), (-14912, 17664), (-14080, 18496), (-13248, 19148), (-12416, 19968),
    (-11584, 20742), (-10752, 21207), (-9920, 21859), (-9088, 21952), (-8256, 21952),
    (-7424, 21661), (-6592, 21295), (-5783, 20544), (-5428, 19712), (-5248, 18880),
    (-5248, 18048), (-5248, 17216), (-5248, 16384), (-4992, 15552), (-4992, 14720),
    (-4992, 13888), (-4992, 13056), (-4992, 12384), (-6086, 11392), (-6464, 10560),
    (-6976, 9728), (-7308, 8896), (-7744, 8064), (-7936, 7232), (-7988, 6400),
    (-8355, 5568), (-8850, 4736), (-9090, 3904), (-9088, 3072), (-9064, 2096),
    (-8352, 1060), (-6784, 412), (-5824, -47), (-4992, -64), (-4160, -64),
    (-3328, -58), (-2496, 512), (-1664, 1344), (-832, 2176), (-303, 3008),
    (506, 3840), (809, 4672), (849, 5504), (1210, 6336), (1216, 7168),
    (1216, 8000), (1216, 8832), (1216, 9664), (1216, 10496), (1711, 11328),
    (2217, 12160), (2944, 12992), (3776, 13696), (4608, 13946), (5440, 14511),
    (6272, 14703), (7104, 14848), (7936, 14813), (8768, 14336), (9900, 13900),
    (10112, 13000), (10112, 11900), (10900, 10900), (12160, 11287), (12992, 11008),
    (14000, 10624), (15256, 9900), (15776, 9536), (16256, 10784), (16256, 12288),
    (16256, 13952), (16256, 14784), (16256, 15808), (14807, 16448), (14511, 17280),
    (13923, 18112), (13254, 18944), (12992, 19776), (12992, 20608), (13114, 21440),
    (13888, 22063), (14720, 22080), (15552, 22080), (16384, 22022), (17216, 21969),
    (18048, 21807), (18880, 21347), (19712, 20649), (20544, 20253), (21190, 19456),
    (21772, 18624), (22470, 17792), (22528, 16960), (22528, 16128), (22656, 15296),
    (22656, 14464), (22557, 13632), (22336, 12800), (22051, 11968), (21841, 11136),
    (21568, 10304), (21440, 9472), (21137, 8640), (20951, 7808), (20800, 6976),
    (20800, 6144), (20800, 5312), (20800, 4480), (20800, 3648), (20637, 2816),
    (19962, 1984), (19200, 1152), (18880, 320), (18758, -512), (17984, -1303),
    (17152, -1681), (16320, -1798), (15488, -2193), (14656, -2880), (14086, -3712),
    (14191, -4544), (14272, -5376), (14272, -6208), (14278, -7040), (14639, -7872),
    (14784, -8704), (14784, -9536), (14784, -10368), (14784, -11200), (14778, -12032),
    (14592, -12864), (14592, -13696), (14528, -14528), (14470, -15360), (14128, -16480),
)


def second_bike(p, driver):
    def approach(x, y, stop):
        for _ in range(70):
            point = p.seat(driver)[2]
            remaining = math.dist(point[:2], (x, y))
            if remaining < stop:
                break
            speed = min(127, max(30, int(remaining * .9)))
            p.advance(.105, actions={driver: f'gunshot 3 0 {x} {y} {point[2]+24} {speed} 0 0'})
        p.advance(.28)

    # Pass through the door, drop from the platform and walk around the ramp.
    approach(-18240, -5110, 27)
    approach(-18216, -4660, 48)
    approach(-18216, -3910, 48)
    approach(-17632, -4000, 52)
    for _ in range(3):
        p.advance(.19, actions={driver: 'look -17632 -4000 1492'})
        p.advance(.115, actions={driver: 'use -17632 -4000 1492'})
        p.advance(.35)
        if p.seat(driver)[0]:
            return p.seat(driver)[0]
        approach(-17632, -4000, 52)
    raise AssertionError(('second bike', p.state()))


def canyon(p, driver, bike):
    reached = 0
    history = []
    recoveries = 0
    distance = 0
    last = p.seat(driver)[2]
    for tick in range(2100):
        occupied, _, point = p.seat(driver)
        assert occupied == bike, ('seat lost', reached, p.state())
        distance += math.dist(last, point)
        last = point
        # Steer a short distance ahead. Keep the bike centered through the
        # narrow arch even when the next turn is already in view.
        reached = min(range(reached, min(reached + 7, len(TRACK))),
                      key=lambda i: math.dist(point[:2], TRACK[i]))
        goal = reached
        while goal + 1 < len(TRACK) and math.dist(point[:2], TRACK[goal]) < 1040:
            goal += 1
        if 96 <= reached <= 101:
            goal = min(goal, 102)
        x, y = TRACK[goal]
        if 43 <= reached <= 47 and point[1] > 12630:
            x, y = -4992, 12340
        if 56 <= reached <= 59 and point[1] > 2150:
            x, y = -9088, 1640
        if 89 <= reached <= 91 and point[1] > 11980:
            x, y = 10112, 11584
        if 98 <= reached <= 102 and point[1] < 15200:
            x, y = 16256, min(point[1] + 864, 15600)
        if tick % 100 == 0:
            print('canyon', reached, point, flush=True)
        if goal == len(TRACK) - 1 and math.dist(point[:2], TRACK[goal]) < 470:
            return dict(canyon=round(distance), recoveries=recoveries)
        history.append(point)
        if len(history) > 12 and math.dist(point, history[-11]) < 73:
            recoveries += 1
            assert recoveries < 6, ('blocked', reached, p.state())
            p.advance(4.2, actions={driver: f'gunshot 3 0 {x} {y} {point[2]+24} -127 0 0'})
            p.advance(.55, actions={driver: f'gunshot 3 0 {x} {y} {point[2]+24} 127 0 0'})
            history.clear()
            continue
        turbo = 2 if reached in (0, 13, 24, 39, 51, 66, 79, 104, 116, 123, 135, 149) else 0
        p.advance(.124, actions={driver: f'gunshot 3 {turbo} {x} {y} {point[2]+24} 127 0 0'})
    raise AssertionError(('incomplete canyon', reached, p.state()))


def full_route(p):
    first = tier['journey'](p)
    driver = max(range(p.size), key=lambda i: p.seat(i)[2][1])
    bike = second_bike(p, driver)
    p.show('second bike')
    middle = canyon(p, driver, bike)
    last = tier['finish_ride'](p, driver, bike)
    assert not any(command in p.log() for command in ('setviewpos', 'notarget', ' : god'))
    return dict(first=first, middle=middle, finish=last)


if __name__ == '__main__':
    ensure_test_desktop()
    if any(s == '--case' or s.startswith('--case=') for s in sys.argv):
        raise SystemExit('The full-route test always runs the complete mission.')
    sys.argv.extend(['--case', 'journey'])
    tier['ROUTES']['t2_trip'] = full_route
    tier['main']()
