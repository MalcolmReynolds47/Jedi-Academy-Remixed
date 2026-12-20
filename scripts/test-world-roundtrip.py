"""Check world-specific creation and player state through live return trips."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import threading

import jar_test_desktop as isolation
from mp_local_lab import laboratory
from world_return import pick_world_ports, roundtrip


def worker(args):
    isolation.ensure_test_desktop()
    isolation.require_private_desktop()
    report = dict(cleanup=args.cleanup, rollback=args.rollback, sleep=args.sleep, fallback=args.fallback,
                  property=args.property, pids=[], workers=[], managers=[], private_desktop=True)
    try:
        with laboratory(args) as lab:
            pick_world_ports(lab)
            if args.full_party:
                from campaign_full import full_party
                full_party(lab, report)
            elif args.sleep:
                from world_sleep import sleep_return
                sleep_return(lab, report, args)
            elif args.save_policy:
                from world_save_menu import check_menu
                check_menu(lab, report, args)
            else:
                roundtrip(lab, report, args)
        # The completed client logs cover initialization through shutdown.
        drivers = {p.stem: re.findall(r'SDL audio driver is "([^"]+)"', p.read_text(errors='replace'))
                   for p in args.results.glob('*-console.log')}
        report['audio'] = drivers
        assert len(drivers) == len(report['pids']) and all(set(d) == {'dummy'} for d in drivers.values())
    finally:
        if args.results.is_dir():
            (args.results / 'steps.json').write_text(json.dumps(report, indent=2) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--cleanup', action='store_true', help='Enable cleanup on intentional disconnect')
    parser.add_argument('--rollback', action='store_true', help='Also test returning from a refused destination')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--full-party', action='store_true', help='Rejoin after a full co-op party frees a place')
    mode.add_argument('--sleep', action='store_true', help='Exercise repeated sleep, wake, quit and manager restart')
    mode.add_argument('--save-policy', choices=['on', 'off'], help='Click managed host save controls')
    parser.add_argument('--fallback', action='store_true', help='Check an older verified revision after sleep')
    parser.add_argument('--property', action='store_true', help='Exercise prop mass Revert across sleep')
    args = parser.parse_args()
    if args.property and not args.sleep:
        parser.error('--property requires --sleep')
    if args.fallback and not args.sleep:
        parser.error('--fallback requires --sleep')
    if not __debug__:
        parser.error('Assertions must be enabled')
    if 'JAR_TEST_DESKTOP' in os.environ:
        return worker(args)
    if args.results.exists() or not isolation.station_desktop()[2]:
        parser.error('Start with fresh results and the read-only observer on the input desktop')
    observe = runpy.run_path(str(Path(isolation.__file__).with_name('test-mp-desktop-lifecycle.py')))['observe']
    ready, stop, seen, errors = threading.Event(), threading.Event(), set(), []
    stats = dict(samples=0, clip_changes=0, pointer_position_changes=0)

    def observe_input():
        try:
            observe(ready, stop, stats, seen)
        except Exception as error:
            errors.append(error)
            ready.set()

    thread = threading.Thread(target=observe_input, daemon=True)
    thread.start()
    try:
        if not ready.wait(5) or errors:
            raise RuntimeError(errors or 'Observer unavailable')
        try:
            isolation.ensure_test_desktop()
        except SystemExit as exc:
            code = exc.code
        else:
            raise RuntimeError('Worker requires an isolated desktop')
    finally:
        stop.set()
        thread.join()
    if errors or not stats['samples'] or not seen:
        raise RuntimeError(errors or 'Observer unavailable')
    if (args.results / 'steps.json').exists():
        report = json.loads((args.results / 'steps.json').read_text())
        stats['worker_exit'] = code
        processes = report['pids'] + report['workers'] + report['managers']
        stats['observed_test_foreground_or_keyboard_events'] = len(seen.intersection(processes))
        print(stats, flush=True)
        binaries = [args.build / file for file in ('jar_mp.x86_64.exe', 'jar_server.x86_64.exe',
                    'cgamex86_64.dll', 'jampgamex86_64.dll', 'uix86_64.dll')]
        binaries.extend(args.package.glob('rdjar-mp-*.dll'))
        stats['modules'] = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in binaries}
        (args.results / 'result.json').write_text(json.dumps(stats, indent=2) + '\n')
        assert not stats['observed_test_foreground_or_keyboard_events'] and not stats['clip_changes']
    elif not code:
        raise RuntimeError('Missing observer evidence')
    if code:
        raise SystemExit(code)


if __name__ == '__main__':
    main()
