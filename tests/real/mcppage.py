#!/usr/bin/env python3
"""Open TheBar's and Calendar's preference pages on Zune68, as Prefs does.

  mcppage.py --fixture FIX [--mui5 DIR] [--lib DIR] [--out DIR]

TheBar.mcp 26.22 and Calendar.mcp 18.3 create Popfrimage objects when
muimaster.library is version 20 or later. mcppage (mcppage.c) creates each
page with settings, shows it, opens and closes every Popfrimage editor,
reads the settings back, leaves the page and checks Exec's free memory
lists. The classes come from fetch.py's cache (keys thebar and calendar).

--mui5 DIR adds the .mui classes of a MUI 5 installation (DIR/Libs/mui)
that Zune68's build does not bring, as on a system where Zune68 was
installed over MUI 5: TheBar then crashed when its page was left
(8100 0005). FIX is a WinUAE fixture as for run.py; the guest output goes
to DIR/mcppage.txt (default build/real/mcppage). The exit status is 0 when
every page and editor opened and closed with the settings and memory
intact.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tests', 'native'))
sys.path.insert(0, HERE)
from uaefixture import Fixture, WINUAE, stage_zune  # noqa: E402
from fetch import CACHE  # noqa: E402

CLASSES = ('thebar/x/MCC_TheBar/Libs/MUI/AmigaOS3', 'calendar/x/MCC_Calendar/MUI')
PAGES = {'TheBar': 2, 'Calendar': 1}   # Popfrimage objects on each page
THEBAR_SPECS = {'groupback': '2:m3', 'buttonback': '0:131',
                'frame': '202211', 'buttonframe': '412222'}


def check(text):
    """The failures in mcppage's output, per page."""
    failures = []
    pages = re.split(r'^mcppage=1 ', text, flags=re.M)[1:]
    for name, count in PAGES.items():
        out = next((p for p in pages if p.startswith(name + '\n')), None)
        if out is None:
            failures.append('%s: did not run' % name)
            continue
        lines = dict(l.split('=', 1) for l in out.splitlines() if re.match(r'^[a-z ]+=', l))
        want = {'library': 'set', 'page': 'set', 'popfrimage': str(count),
                'left memory': 'ok', 'end memory': 'ok'}
        if name == 'TheBar':
            want.update(THEBAR_SPECS)
        for key, value in want.items():
            if lines.get(key) != value:
                failures.append('%s: %s=%s, not %s' % (name, key, lines.get(key), value))
        for i in range(count):
            if not re.search(r'^popup %d opened=yes ' % i, out, re.M):
                failures.append('%s: editor %d did not open' % (name, i))
            elif not re.search(r'^popup %d closed=yes$' % i, out, re.M):
                failures.append('%s: editor %d did not close' % (name, i))
        if not re.search(r'^result=0$', out, re.M):
            failures.append('%s: did not finish' % name)
    return failures


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--fixture', required=True, help='fixture directory')
    p.add_argument('--lib', default=os.path.join(ROOT, 'build', 'muimaster'),
                   help='Zune68 build (default build/muimaster)')
    p.add_argument('--cache', default=CACHE)
    p.add_argument('--mui5', help='MUI 5 installation whose .mui classes are added')
    p.add_argument('--out', default=os.path.join(ROOT, 'build', 'real', 'mcppage'))
    p.add_argument('--emulator', default=WINUAE)
    a = p.parse_args()

    fix = Fixture(a.fixture, a.emulator)
    lines = stage_zune(fix, a.lib)
    classes = os.path.join(fix.work, 'mui', 'Libs', 'MUI')
    ours = set(os.listdir(classes))
    for src in CLASSES:
        d = os.path.join(a.cache, src)
        if not os.path.isdir(d):
            raise SystemExit('%s: not fetched (fetch.py --ids thebar-demo1,calendar-demo1)' % d)
        for f in os.listdir(d):
            shutil.copy(os.path.join(d, f), classes)
    if a.mui5:
        d = os.path.join(a.mui5, 'Libs', 'mui')
        for f in sorted(os.listdir(d)):
            if f.endswith('.mui') and f not in ours:
                shutil.copy(os.path.join(d, f), classes)

    subprocess.run(['m68k-amigaos-gcc', '-noixemul', '-Os', '-s', '-DMUI_OBSOLETE',
                    '-I' + os.path.join(a.lib, 'include'), os.path.join(HERE, 'mcppage.c'),
                    '-o', os.path.join(fix.work, 'mcppage'), '-lamiga'], check=True)
    out = 'Work:mcppage.txt'
    try:
        os.remove(os.path.join(fix.work, 'mcppage.txt'))
    except FileNotFoundError:
        pass
    fix.boot(lines + ['FailAt 30', 'Version muimaster.library >%s' % out]
             + ['Work:mcppage %s >>%s' % (name, out) for name in PAGES]
             + ['Echo done >>%s' % out], ['cpu_speed=max', 'use_gui=no'])
    try:
        text, why = fix.wait('mcppage.txt', lambda t: t.rstrip().endswith('done'), 90)
    finally:
        fix.stop()
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, 'mcppage.txt'), 'w') as f:
        f.write(text or '')
    print(text or '', end='')
    failures = check(text or '') + ([] if why == 'done' else ['guest: ' + why])
    for f in failures:
        print('FAIL ' + f)
    print('PASS' if not failures else 'FAIL')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
