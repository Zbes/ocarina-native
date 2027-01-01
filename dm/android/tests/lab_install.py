"""Exercise the public launcher on a clean test AVD. No game data is needed."""
import subprocess as sh
import os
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
                    if name:
                        out[name]=node
                        if name.casefold() in ('start','share results'):out[name.capitalize()]=node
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

stable='dev.ocarinanative.zbes'
assert 'Success' in adb('install',sys.argv[2])
before=shell('pm','list','packages','-U',stable).strip()
assert 'package:'+stable+' uid:' in before
start()
shell('am','force-stop',pkg)
root='/sdcard/Android/data/'+pkg+'/files'
marker=root+'/lab-retention.txt'
shell('mkdir','-p',root)
shell('echo','retained','>',marker)
def replace(path):
    assert 'Success' in adb('install','-r',path)
    assert before==shell('pm','list','packages','-U',stable).strip()
    assert shell('cat',marker)=='retained'
replace(apk)
assert 'versionName=1.80.8' in shell('dumpsys','package',pkg).split()
print('PASS: 1.8.8 to Lab 2 replacement retained the package UID and file')
start()

buttons = ['Lab '+mode for mode in 'ABCDE']
def selected(mode):
    d=wait(*buttons)
    assert [k for k in buttons if d[k].get('selected')=='true']==['Lab '+mode], list(d)[:26]
    print('PASS selection', mode)
    return d

d=selected('A')
for mode in 'BCDE':
    touch(d['Lab '+mode])
    d=selected(mode)
shell('am','force-stop',pkg)
start()
d=selected('E')
touch(d['Compare results'])
d=view()
assert any('Latest measured run' in k for k in d),list(d)[:18]
shell('input','keyevent','4')
time.sleep(1)
d=selected('E')
touch(d['Lab A'])
selected('A')
print('PASS: five modes, persistent selection, comparison dialog and return to baseline')
shell('am','force-stop',pkg)
replace(sys.argv[2])
start()
assert not any(k in view() for k in buttons[:1])
print('PASS: stable 1.8.8 reinstall retained the package UID and file')
