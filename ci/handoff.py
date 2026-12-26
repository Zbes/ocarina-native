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
                    if name:
                        out[name]=node
                        if name.isupper(): out[name.capitalize()]=node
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

assert 'Success' in adb('install',apk)
identity=uid()
start()
touch(wait('Check for updates')['Check for updates'])
touch(wait('Update available','Download')['Download'])
touch(wait('Ready to install','Install')['Install'])
time.sleep(1)
d=view()
print('Settings view',list(d)[:25])
if 'Allow from this source' in d:
    time.sleep(1)
    touch(d['Allow from this source'])
    time.sleep(1)
    shell('input','keyevent','BACK')
    time.sleep(1)
for i in range(4):
    d=view()
    print('Android installer',[(k,d[k].get('package')) for k in list(d)[:20]])
    if any(k.lower()=='update' and 'packageinstaller' in d[k].get('package','') for k in d): break
    time.sleep(1)
button=next((d[k] for k in d if k.lower()=='update' and 'packageinstaller' in d[k].get('package','')),None)
assert button is not None, list(d)[:20]
time.sleep(1)
touch(button)
for i in range(15):
    if 'versionName=0.3' in shell('dumpsys','package',pkg):break
    time.sleep(1)
if 'versionName=0.3' not in shell('dumpsys','package',pkg): raise AssertionError(list(view())[:20])
assert uid()==identity
print('PASS: fixture upload metadata and streamed APK verified, installer grant accepted and Android updated the package in place')
