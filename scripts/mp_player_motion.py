"""Decode player poses and surface effects from native multiplayer demo snapshots."""
import subprocess


def motion_frames(reader, demo, mode):
    frames = {}
    for row in subprocess.check_output([str(reader), mode, str(demo)], text=True).splitlines():
        stamp, *fields = row.split()
        players, objects = {}, {}
        for field in fields:
            kind, number, tag, *values = field.split(',')
            if kind == 'g':
                detail, *pose = values
                objects[int(number)] = (int(tag), int(detail), tuple(map(float, pose[:3])), tuple(map(float, pose[3:])))
            else:
                xyz, velocity, angles = (tuple(map(float, values[i:i+3])) for i in (0, 3, 6))
                players[int(number)] = (int(tag), xyz, velocity, angles)
        frames[int(stamp)] = (players, objects)
    return frames
