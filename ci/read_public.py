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
            if out:
                for title in ('Install','Download','OK','Update available','Ready to install'):
                    for label,node in list(out.items()):
                        if label.casefold() == title.casefold():
                            out[title] = node
                return out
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

assert 'Success' in adb('install',apk)
assert 'versionName=1.30.6' in shell('dumpsys','package',pkg).split()
start()
# During first boot an Android configuration change can recreate the activity.
# Wait for the launcher layout to settle, then reacquire the button each time.
time.sleep(14)
for attempt in range(5):
    d=wait('Export logs')
    notice=next((key for key in d if key.startswith('Update available') and 'v1.3.7' in key),None)
    if not notice:
        print('Waiting for the automatic notice',list(d)[:10])
        shell('am','force-stop',pkg)
        start()
        time.sleep(12)
        continue
    print('PASS: existing 1.3.6 launcher automatically shows the 1.3.7 notice',d[notice].get('bounds'))
    touch(d[notice])
    for turn in range(10):
        d=view()
        print('After check', list(d)[:6])
        if 'Download' in d or 'OK' in d:break
        if turn>=2 and notice in d:break
        time.sleep(.5)
    if notice in d and 'Download' not in d and 'OK' not in d:
        time.sleep(3)
        continue
    if 'OK' in d:
        print('API response',list(d)[:6])
        touch(d['OK'])
        time.sleep(8)
        continue
    assert 'Download' in d and any('v1.3.7' in l for l in d),list(d)[:20]
    print('PASS: 1.30.6 found 1.30.7 on public GitHub')
    button=d['Download']
    assert button.get('resource-id')=='android:id/button1',button.attrib
    print('Ready',button.attrib)
    print('Foreground',next((l.strip() for l in shell('dumpsys','window').splitlines() if 'mCurrentFocus' in l),''))
    touch(button)
    for i in range(16):
        d=view()
        print('After Download',list(d)[:7])
        if 'Install' in d and 'Ready to install' in d:
            print('PASS: direct in-app download, checksum, package and certificate reached Ready to install')
            sys.exit(0)
        if notice in d: break
        if 'OK' in d:
            touch(d['OK'])
            break
        time.sleep(1)
    time.sleep(2)
raise AssertionError('1.30.6 did not offer installation')
