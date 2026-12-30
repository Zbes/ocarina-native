"""Exercise the public launcher on a clean test AVD. No game data is needed."""
import subprocess as sh
import os
import time,re,xml.etree.ElementTree as ET
import sys
pkg='dev.ocarinanative.zbes.bench2'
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
assert 'Success' in adb('install',apk)
both=shell('pm','list','packages','-U',stable).splitlines()
assert before in both and len(both)==2 and len({row.split('uid:')[-1] for row in both})==2,both
assert 'versionName=1.40' in shell('dumpsys','package',stable).split()
assert 'versionName=1.5-lab2' in shell('dumpsys','package',pkg).split()
print('PASS: independent 1.4 and Lab Android packages and UIDs')
start()
d=wait('Choose game file','Export logs')
touch(d['Export logs'])
d=wait('Transition benchmark','Share to Google Drive')
touch(d['Transition benchmark'])
d=wait('Start')
touch(d['Start'])
for _ in range(35):
    d=view()
    if 'Share results' in d:break
    if any('Could not complete this test' in z or 'Requires 2 GiB' in z for z in d):break
    time.sleep(1)
assert 'Share results' in d,list(d)[:12]
summary=next(k for k in d if 'medians in ms' in k)
print(summary)
assert 'Vertex' in summary and 'Texture' in summary and 'Failed' not in summary
assert 'Vertex · sparse (2)' in ' '.join(summary.split()) and 'Vertex · heavy overlap (2)' in ' '.join(summary.split())
assert 'Texture · 1.4 vs trial (4)' in ' '.join(summary.split())
touch(d['Share results'])
wait('Benchmark results only','Save a text file…')
print('PASS: synthetic JNI pairs, verification, medians and share menu')
shell('am','force-stop',pkg)
start()
d=wait('Export logs')
touch(d['Export logs'])
wait('Share last benchmark only')
print('PASS: report persists across restart without game files')
