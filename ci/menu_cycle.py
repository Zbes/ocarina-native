"""Black-box navigation through the real activities and controls, on a disposable AVD."""
import re, struct, subprocess, sys, time, xml.etree.ElementTree as ET
from pathlib import Path

PKG = 'dev.ocarinanative.zbes'
JAVA = 'org.nxnative.android.'
GAME = '0400486024DEC000'
FG = '프레임 생성 2배 (실험)'


def adb(*args, check=True):
    result = subprocess.run(['adb', *map(str, args)], stdout=subprocess.PIPE,
                            text=True, timeout=90, check=check)
    return result.stdout.strip()


def shell(*args, **kwargs):
    return adb('shell', *args, **kwargs)


def start(action='android.intent.action.MAIN'):
    category = ['-c', 'android.intent.category.LAUNCHER'] if action.endswith('.MAIN') else []
    print(shell('am', 'start', '-W', '-n', PKG + '/' + JAVA + 'Launcher', '-a', action, *category))
    time.sleep(1.2)


def screen(name):
    with open('/tmp/' + name + '.png', 'wb') as f:
        subprocess.run(['adb', 'exec-out', 'screencap', '-p'], stdout=f, timeout=25, check=True)


def rotate_launcher(rotation, name):
    shell('wm','user-rotation','lock',rotation)
    for _ in range(12):
        time.sleep(.7)
        screen(name)
        w,h=struct.unpack('>II', Path('/tmp/' + name + '.png').read_bytes()[16:24])
        if (w>h)==(rotation==1): break
    print('Rotation',shell('wm','user-rotation'),shell('settings','get','system','user_rotation'),w,h)
    print([l for l in shell('dumpsys','window','displays').splitlines() if 'Rotation=' in l or 'Orientation=' in l][:8])
    ui = wait('게임 시작', '바로 실행', 'v0.6')
    assert ui['바로 실행'].get('checked') == 'true', ui['바로 실행'].attrib
    tasks('Launcher')
    screen(name)
    width, height = struct.unpack('>II', Path('/tmp/' + name + '.png').read_bytes()[16:24])
    assert (width > height) == (rotation == 1), (name, width, height)
    for label in ('게임 시작', '바로 실행'):
        x1, y1, x2, y2 = bounds(ui[label])
        assert 0 <= x1 < x2 <= width and 0 <= y1 < y2 <= height, ui[label].attrib
    print('PASS rotation', name, width, height, 'quick play retained')


def layout():
    for _ in range(7):
        shell('rm', '-f', '/sdcard/layout.xml')
        shell('uiautomator', 'dump', '/sdcard/layout.xml', check=False)
        xml = shell('cat', '/sdcard/layout.xml', check=False)
        if '<hierarchy' in xml:
            nodes = list(ET.fromstring(xml).iter('node'))
            names = {n.get(k): n for n in nodes for k in ('text', 'content-desc') if n.get(k)}
            if "Pixel Launcher isn't responding" in names and "Wait" in names:
                btn = names.get("Close app", names["Wait"])
                x, y, x2, y2 = bounds(btn)
                shell("input", "tap", (x+x2)//2, (y+y2)//2)
                time.sleep(3)
                continue
            if 'Viewing full screen' in names and 'Got it' in names:
                x,y,r,b = bounds(names['Got it'])
                shell('input', 'tap', (x+r)//2, (y+b)//2)
                time.sleep(1.6)
                continue
            if names:
                return names, nodes
        time.sleep(.75)
    raise AssertionError('No interactive UI found')


def wait(*names):
    for _ in range(5):
        ui, _ = layout()
        if all(name in ui for name in names):
            return ui
        time.sleep(.65)
    raise AssertionError((names, list(ui)[:40]))


def bounds(node):
    return tuple(map(int, re.findall(r'-?\d+', node.get('bounds'))))


def tap(node):
    assert node.get('package') == PKG, node.attrib
    x, y, x2, y2 = bounds(node)
    print('Tap', node.get('text') or node.get('content-desc'), (x, y, x2, y2))
    shell('input', 'tap', (x+x2)//2, (y+y2)//2)
    time.sleep(.7)


def scroll_to(label):
    for _ in range(20):
        ui, nodes = layout()
        if label in ui:
            x, y, x2, y2 = bounds(ui[label])
            if y2-y >= 8:
                return ui[label]
        # A short landscape screen can also have a scrollable cover panel.
        candidates = [bounds(n) for n in nodes if n.get('scrollable') == 'true'
                      and n.get('package') == PKG and 'Horizontal' not in n.get('class', '')]
        scroll = max(candidates, key=lambda b: ((b[2]-b[0])*(b[3]-b[1]), b[2]), default=None)
        if scroll is None:
            break
        x, y, x2, y2 = scroll
        mid = x + (x2-x)//6
        shell('input', 'swipe', mid, y+(y2-y)*8//10, mid, y+(y2-y)*3//10, 450)
        time.sleep(.6)
    raise AssertionError((label, list(ui)[:35]))


def tasks(expected):
    # Count recent task roots separately from living activities and :game process.
    for _ in range(30):
        recent = shell('dumpsys', 'activity', 'recents')
        items = re.split(r'(?m)^\s*\*\s+Recent #\d+:\s*', recent)[1:]
        roots = [r.splitlines()[0] for r in items if PKG in r.splitlines()[0]]
        activities = shell('dumpsys', 'activity', 'activities')
        live = re.findall(r'(?m)^.*\bHist\s+#\d+:\s+ActivityRecord\{[^\n]*?'
                          + re.escape(PKG + '/' + JAVA) + r'(GameActivity|Launcher)\b', activities)
        pid = shell('pidof', PKG + ':game', check=False)
        wanted = [expected] if expected else []
        if len(roots) == len(wanted) and live == wanted and bool(pid) == (expected == 'GameActivity'):
            print('PASS recent roots', roots, 'live', live, 'game pid', pid or 'none')
            return
        time.sleep(.3)
    print('\n'.join(x for x in (recent + '\n' + activities).splitlines()
                    if 'Recent #' in x or 'Hist #' in x or PKG in x)[:5000])
    raise AssertionError((expected, roots, live, pid))


def enter():
    tap(wait('게임 시작')['게임 시작'])
    ui, _ = layout()
    if '이 드라이버로 처음 시작해요' in ui:
        tap(ui['시작'])
    wait('런처', '종료')
    tasks('GameActivity')


def confirm(label, cancel=False):
    tap(wait('런처', '종료')[label])
    ui = wait(label, '취소')
    assert ('게임을 종료할까요?' if label == '런처' else '앱을 종료할까요?') in ui, list(ui)
    if cancel:
        screen('confirmation')
    tap(ui['취소' if cancel else label])
    if cancel:
        wait('런처', '종료')
        tasks('GameActivity')
    elif label == '런처':
        tasks('Launcher')
        wait('게임 시작', '바로 실행', 'v0.6')
    else:
        tasks(None)


def test():
    assert 'Success' in adb('install', sys.argv[1])
    shell('settings', 'put', 'secure', 'immersive_mode_confirmations', 'confirmed')
    start()
    tap(wait('Launcher language, English')['Launcher language, English'])
    tap(wait('한국어')['한국어'])
    wait('런처 언어, 한국어', 'v0.6')
    # A single empty metadata fixture is enough for Launcher.scan.
    dest = '/sdcard/Android/data/' + PKG + '/files/games/' + GAME + '/code'
    shell('mkdir', '-p', dest)
    Path('/tmp/limits.tsv').write_text('# FPS_UNLOCK\t1\n# RENDER_SCALE\t2\n')
    adb('push', '/tmp/limits.tsv', dest + '/main.fixups.tsv')
    shell('am', 'force-stop', PKG)
    start('org.nxnative.android.RETURN_TO_LAUNCHER')
    ui = wait('게임 시작', '바로 실행')
    if ui['바로 실행'].get('checked') != 'true':
        tap(ui['바로 실행'])
    tasks('Launcher')
    rotate_launcher(0, 'portrait')
    rotate_launcher(1, 'landscape')
    tap(scroll_to('진동 테스트'))
    ui, _ = layout()
    assert {'게임패드를 연결한 뒤 다시 시도하세요.', 'Android에서 패드 진동 장치를 찾지 못했어요.'}.intersection(ui), list(ui)[:40]
    print('PASS controller test without a paired controller')
    enter()
    screen('menu')
    tap(scroll_to('GSR 선명도'))
    tap(wait('2.2')['2.2'])
    wait('2.2', '런처', '종료')
    assert 'mock-live 9=22' in adb('logcat', '-d', '-s', 'OcarinaTest:I')
    print('PASS GSR sharpness 2.2')
    tap(scroll_to('성능 HUD'))
    ui = wait('가로형')
    screen('hud')
    tap(ui['가로형'])
    wait('가로형', '런처', '종료')
    assert 'mock-live 6=3' in adb('logcat', '-d', '-s', 'OcarinaTest:I')
    tap(scroll_to(FG))
    assert 'mock-fg=1' in adb('logcat', '-d', '-s', 'OcarinaTest:I')
    tap(scroll_to(FG))
    assert 'mock-fg=0' in adb('logcat', '-d', '-s', 'OcarinaTest:I')
    confirm('런처', cancel=True)
    confirm('런처')
    enter()
    confirm('런처')
    enter()
    confirm('종료', cancel=True)
    confirm('종료')
    crash = adb('logcat', '-d', '-b', 'crash')
    assert PKG not in crash, crash[:3000]
    print('PASS Korean game menu, HUD, frame generation control, both cancellations, two returns and quit')


try:
    test()
except Exception:
    screen('failure')
    raise
