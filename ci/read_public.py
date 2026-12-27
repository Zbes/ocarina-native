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
    time.sleep(1.3)
def view():
    for _ in range(5):
        shell('uiautomator','dump','/sdcard/layout.xml')
        data=shell('cat','/sdcard/layout.xml')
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
assert 'versionName=0.9' in shell('dumpsys','package',pkg)
shell('wm','user-rotation','lock','1')
start()
d=wait('Check for updates')
touch(d['Check for updates'])
for i in range(5):
    d=view()
    if 'Download' in d: break
    if any('Could not check GitHub' in l for l in d):
        print('Public check unavailable. Retry after the system network starts.')
        touch(d['OK'])
        time.sleep(8)
        touch(wait('Check for updates')['Check for updates'])
    else: time.sleep(1)
assert 'Download' in d and any('v1.0' in l for l in d),list(d)[:20]
print('PASS: 0.9 found 1.0 on public GitHub')
touch(d['Download'])
for i in range(40):
    d=view()
    if 'Ready to install' in d or any('Could not download' in l for l in d): break
    time.sleep(1)
assert 'Install' in d and 'Ready to install' in d,list(d)[:20]
print('PASS: direct in-app download, checksum, package and certificate reached Ready to install')
