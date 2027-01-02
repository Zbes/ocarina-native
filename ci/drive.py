"""Exercise the public launcher on a clean test AVD. No game data is needed."""
import subprocess as sh
import time,re,xml.etree.ElementTree as ET
import sys
pkg='dev.ocarinanative.zbes'
component=pkg+'/org.nxnative.android.Launcher'
apk=sys.argv[1]

def adb(*cmd):
    return sh.check_output(['adb',*cmd],timeout=100,text=True).strip()
def shell(*cmd):
    return adb('shell',*cmd)
def start(action='android.intent.action.MAIN'):
    category=['-c','android.intent.category.LAUNCHER'] if action.endswith('.MAIN') else []
    print(shell('am','start','-W','-n',component,'-a',action,*category))
    time.sleep(3.0)
def view():
    for _ in range(5):
        shell('rm','-f','/sdcard/layout.xml')
        try:
            shell('uiautomator','dump','/sdcard/layout.xml')
            data=shell('cat','/sdcard/layout.xml')
        except sh.CalledProcessError:
            time.sleep(1)
            continue
        if '<hierarchy' in data:
            root=ET.fromstring(data)
            out={}
            for node in root.iter('node'):
                for key in ('text','content-desc'):
                    name=node.get(key)
                    if name:out[name]=node
            # A just-booted Google APIs AVD can still have Pixel's home process starting.
            if "Pixel Launcher isn't responding" in out and "Wait" in out:
                touch(out.get("Close app",out["Wait"]))
                time.sleep(3)
                continue
            if out:return out
        time.sleep(0.6)
    raise RuntimeError('Missing launcher layout')
def wait(*labels):
    for _ in range(4):
        d=view()
        if all(label in d for label in labels):return d
        time.sleep(1)
    raise AssertionError((labels, list(d)[:22]))
def touch(n):
    x,y,u,v=map(int,re.findall(r'\d+',n.get('bounds')))
    shell('input','tap',str((x+u)//2),str((y+v)//2))
    time.sleep(0.8)
def screen(name):
    with open('/tmp/'+name+'.png','wb') as s:
        sh.run(['adb','exec-out','screencap','-p'],stdout=s,timeout=25,check=True)
def uid():return shell('pm','list','packages','-U',pkg)

def assert_installed(version,code):
    data=shell('dumpsys','package',pkg).split()
    assert 'versionName='+version in data, version
    assert 'versionCode='+str(code) in data, code
    assert shell('getprop','ro.build.version.sdk')=='34'

assert 'Success' in adb('install',apk)
assert_installed('1.90.14',76)
start()
# Let Android finish its initial display configuration before the first tap.
time.sleep(9)
wait('Choose game file','Export logs')
logdir='/sdcard/Android/data/'+pkg+'/files'
shell('mkdir','-p',logdir)
with open('/tmp/diag.txt','w') as f:
    f.write('[perf] game_workers frame=300 cap=30 wake_cpu_ms=6.99\n[perf] draw_window draws_peak=4242 source_disjoint=39\n')
adb('push','/tmp/diag.txt',logdir+'/log.txt')
drive='com.google.android.apps.docs'
def click():
    d=wait('Export logs')
    for attempt in range(3):
        if 'Share to Google Drive' in d:break
        touch(d['Export logs'])
        d=view()
    touch(wait('Share to Google Drive')['Share to Google Drive'])
    time.sleep(3)
if 'package:'+drive in shell('pm','list','packages',drive).splitlines():
    click()
    # Stop before authentication or any save. The AVD has no Google account.
    for _ in range(12):
        launch=adb('logcat','-d','-s','ActivityTaskManager:I')
        if any('android.intent.action.SEND' in line and drive in line and 'text/plain' in line for line in launch.splitlines()):break
        time.sleep(.75)
    assert any('android.intent.action.SEND' in line and drive in line and 'text/plain' in line for line in launch.splitlines()),[s[:190] for s in launch.splitlines() if 'android.intent.action.SEND' in s][-3:]
    assert 'FATAL EXCEPTION' not in adb('logcat','-d','-b','crash')
    print('PASS: Drive accepted the text/plain ACTION_SEND intent on the empty AVD')
    # Leave the share/account task before disabling Drive. While it is
    # closing, am start -W can return the resolver instead of the app.
    shell('input','keyevent','KEYCODE_HOME')
    time.sleep(2)
    shell('am','force-stop',drive)
    shell('am','force-stop',pkg)
    shell('pm','disable-user','--user','0',drive)
    assert 'package:'+drive in shell('pm','list','packages','-d',drive).splitlines()
    shell('input','keyevent','KEYCODE_HOME')
    time.sleep(2)
    for attempt in range(3):
        start()
        active=[l for l in shell('dumpsys','window').splitlines() if 'mCurrentFocus=' in l]
        print('Fallback test focus',active)
        assert 'FATAL EXCEPTION' not in adb('logcat','-d','-b','crash')
        if any(component in l for l in active): break
        if attempt==2: raise AssertionError('Launcher did not resume')
        time.sleep(2)
    wait('Choose game file','Export logs')
click()
for _ in range(8):
    focused=[l for l in shell('dumpsys','window').splitlines() if 'mCurrentFocus=' in l]
    if any('documentsui' in l.lower() for l in focused):break
    time.sleep(.5)
else: raise AssertionError(focused)
assert 'FATAL EXCEPTION' not in adb('logcat','-d','-b','crash')
print('PASS: No Drive handler, local file picker opened')
