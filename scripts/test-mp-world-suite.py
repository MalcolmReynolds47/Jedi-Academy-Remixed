"""Run independent native world scenarios; report every failure before exiting."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryFile

from jar_test_desktop import ensure_test_desktop, game_popen


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--game-data', required=True)
    parser.add_argument('--build', required=True)
    args = parser.parse_args()
    ensure_test_desktop()

    def check(name):
        command = [sys.executable, str(Path(__file__).with_name('test-mp-server.py')),
                   '--game-data', args.game_data, '--build', args.build, '--'+name]
        with TemporaryFile(mode='w+', errors='replace') as stream:
            with game_popen(command, stdout=stream, stderr=subprocess.STDOUT) as child:
                returncode = child.wait()
            stream.seek(0)
            return name, returncode, stream.read()

    failures=[]
    with ThreadPoolExecutor(max_workers=2) as pool:
        for name, returncode, output in pool.map(check, ('world','autosave','rigid','attachments','joints')):
            print(f'[{name}] exit {returncode}\n{output}', flush=True)
            if returncode:
                failures.append(name)
    if failures:
        raise SystemExit('Failed native scenarios: '+', '.join(failures))


if __name__ == '__main__':
    main()
