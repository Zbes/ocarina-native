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

previous=sys.argv[2] if len(sys.argv)>2 else None
assert 'Success' in adb('install',previous or apk)
identity=uid()
if previous: assert 'versionName=0.8' in shell('dumpsys','package',pkg)
start()
d=wait('Choose game file','Export logs')
for attempt in range(4):
    if '한국어' in d:break
    touch(d.get('Launcher language, English',d['English']))
    d=view()
touch(d['한국어'])
d=wait('게임 파일 선택','로그 내보내기')
print('PASS: launcher goes from English to Korean on an empty device')
shell('am','force-stop',pkg)
shell('wm','user-rotation','lock','1')
assert 'Success' in adb('install','-r',apk)
assert uid()==identity
start()
shell('wm','user-rotation','lock','1')
time.sleep(1.7)
d=wait('게임 파일 선택','로그 내보내기','업데이트 확인','v0.9','Ocarina Android')
assert 'versionName=0.9' in shell('dumpsys','package',pkg)
screen('home')
print('PASS: Android install -r retains language and UID and shows the update button')
touch(d['업데이트 확인'])
d=wait('앱 업데이트')
for i in range(12):
    if '확인' in d: break
    time.sleep(1)
    d=view()
assert '확인' in d and '앱 업데이트' in d, list(d)[:20]
print('Update result:', [s for s in d if '버전' in s])
screen('update')
touch(d['확인'])
wait('게임 파일 선택','로그 내보내기')
print('PASS: update dialog opens, responds and returns to launcher')
touch(wait('로그 내보내기')['로그 내보내기'])
time.sleep(2)
assert 'documentsui' in shell('dumpsys','activity','activities').lower()
shell('input','keyevent','BACK')
time.sleep(1)
print('PASS: the upgraded launcher opens the Android document picker')

# One empty marker shows settings without preparing or starting a title.
base='/sdcard/Android/data/'+pkg+'/files/games/0400486024DEC000'
shell('mkdir','-p',base+'/code')
with open('/tmp/limits.tsv','w') as marker:
    marker.write('# FPS_UNLOCK\t1\n# RENDER_SCALE\t2\n')
adb('push','/tmp/limits.tsv',base+'/code/main.fixups.tsv')
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
d=wait('바로 실행','게임 시작','로그 내보내기')
screen('settings')
print('PASS: explicit return opens the game settings page')
if '30 FPS' in d:
    touch(d['30 FPS'])
    limits=wait('60 FPS','40 FPS','30 FPS','24 FPS','20 FPS','제한 해제')
    touch(limits['24 FPS'])
    touch(wait('24 FPS')['24 FPS'])
    touch(wait('30 FPS')['30 FPS'])
    d=wait('30 FPS','바로 실행')
    print('PASS: Korean FPS picker switches both ways between 30 and 24')
assert d['바로 실행'].get('checked')=='false'
touch(d['바로 실행'])
d=wait('바로 실행')
assert d['바로 실행'].get('checked')=='true'
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
d=wait('바로 실행','게임 시작')
assert d['바로 실행'].get('checked')=='true'
touch(d['바로 실행'])
print('PASS: explicit return bypasses enabled Quick play and keeps the switch state')
seen=set()
for _ in range(10):
    d=view()
    seen.update(d)
    if '프레임 생성 2배 (실험)' in d:
        fg=d['프레임 생성 2배 (실험)']
        assert fg.get('checked')=='false'
        touch(fg)
        assert wait('프레임 생성 2배 (실험)')['프레임 생성 2배 (실험)'].get('checked')=='true'
        break
    x,y,u,v=map(int,re.findall(r'\d+',d['게임 시작'].get('bounds')))
    width,height=map(int,re.findall(r'\d+',shell('wm','size').splitlines()[-1]))
    width,height=max(width,height),min(width,height)
    shell('input','swipe',str(width*3//4),str(height*83//100),str(width*3//4),str(height*42//100),'360')
    time.sleep(0.6)
else:raise AssertionError(list(seen)[:55])
print('PASS: opt-in 2x switch appears, defaults off and toggles on')
def locate(label):
    w,h=map(int,re.findall(r'\d+',shell('wm','size').splitlines()[-1]))
    w,h=max(w,h),min(w,h)
    for _ in range(14):
        d=view()
        if label in d:
            bounds=list(map(int,re.findall(r'\d+',d[label].get('bounds'))))
            if bounds[3]-bounds[1]>=17:return d
        shell('input','swipe',str(w*3//4),str(h*82//100),str(w*3//4),str(h*56//100),'410')
        time.sleep(.7)
    raise AssertionError((label,list(d)[:42]))
guard='원본 30 FPS 우선'
weak='약한 FXAA'
guard_node=locate(guard)[guard]
assert guard_node.get('checked')=='false'
touch(guard_node)
assert wait(guard)[guard].get('checked')=='true'
d=locate('안티앨리어싱')
if weak not in d:
    # On wide tablets the three choices share a single row.
    d=locate(weak)
touch(d[weak])
assert wait(weak)[weak].get('selected')=='true'
time.sleep(.6)
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
wait('바로 실행','게임 시작')
assert locate(guard)[guard].get('checked')=='true'
assert locate(weak)[weak].get('selected')=='true'
print('PASS: adaptive 30 fps toggle and Korean light FXAA persist across restart')
shell('am','force-stop',pkg)
folder='/sdcard/Android/data/'+pkg+'/files/prepare/0400486024DEC000'
shell('mkdir','-p',folder)
with open('/tmp/status.json','w') as state:
    state.write('{"state":"paused","index":4,"unit":"shaders","steps":7,"total":1000,"done":630}')
adb('push','/tmp/status.json',folder+'/status.json')
start('org.nxnative.android.RETURN_TO_LAUNCHER')
wait('일시 정지됨','재개','63%','셰이더 변환')
screen('setup')
print('PASS: paused setup shows actual progress of step 4 and allows resume')
assert 'FATAL EXCEPTION' not in adb('logcat','-b','crash','-d')

shell('am','start','-W','-a','android.settings.APPLICATION_DETAILS_SETTINGS','-d','package:'+pkg)
time.sleep(2.5)
screen('appinfo')
