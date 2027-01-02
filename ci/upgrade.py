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
def check_update_height(nodes, available=False):
    # TextView.setSingleLine() can replace a pixel minimum with one text line.
    # Compare actual bounds at the current display density and font scale.
    def height(node):
        _,top,_,bottom = map(int,re.findall(r'-?\d+',node.get('bounds')))
        assert bottom > top
        return bottom-top
    label = '업데이트 있음' if available else '업데이트 확인'
    action = next((v for k,v in nodes.items() if k.startswith(label)),None)
    assert action is not None, label
    update_h = height(action)
    logs_h = height(nodes['로그 내보내기'])
    assert update_h >= logs_h - 1, (label,update_h,logs_h)
    print('PASS: toolbar height',label,update_h,logs_h)

def uid():return shell('pm','list','packages','-U',pkg)

def assert_installed(version,code):
    data=shell('dumpsys','package',pkg).split()
    assert 'versionName='+version in data, version
    assert 'versionCode='+str(code) in data, code
    assert shell('getprop','ro.build.version.sdk')=='34'

previous=sys.argv[2] if len(sys.argv)>2 else None
assert 'Success' in adb('install',previous or apk)
identity=uid()
if previous: assert_installed('1.90.12',74)
start()
d=wait('Choose game file','Export logs')
# A freshly booted emulator can redraw the activity or lose a tap while
# the language picker is onscreen. Only tap the verified foreground UI.
for attempt in range(10):
    if '게임 파일 선택' in d and '로그 내보내기' in d:
        break
    if '한국어' in d and ('Launcher language' in d or 'System default' in d):
        print('Selecting Korean', d['한국어'].get('bounds'))
        touch(d['한국어'])
    elif 'Launcher language, English' in d and 'Choose game file' in d:
        print('Opening launcher language', d['Launcher language, English'].get('bounds'))
        touch(d['Launcher language, English'])
    else:
        print('Waiting for stable launcher',list(d)[:7])
        time.sleep(1)
    d=view()
assert '게임 파일 선택' in d and '로그 내보내기' in d, list(d)[:20]
print('PASS: launcher goes from English to Korean on an empty device')
shell('am','force-stop',pkg)
# The pending 1.90.12 side-menu setting must survive installation over the old app.
base='/sdcard/Android/data/'+pkg+'/files/games/0400486024DEC000'
def panel(rows):
    shell('mkdir','-p',base)
    with open('/tmp/panel.txt','w') as f:f.write('DM_RENDER_ROWS='+str(rows)+'\n')
    adb('push','/tmp/panel.txt',base+'/panel.txt')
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

if previous:
    assert os.getenv('GITHUB_ACTIONS')=='true' and adb('get-serialno').startswith('emulator-')
    shell('wm','user-rotation','lock','1')
    # One empty marker shows settings without preparing or starting a title.
    shell('mkdir','-p',base+'/code')
    with open('/tmp/limits.tsv','w') as marker:
        marker.write('# FPS_UNLOCK\t1\n# RENDER_SCALE\t2\n')
    adb('push','/tmp/limits.tsv',base+'/code/main.fixups.tsv')
    start('org.nxnative.android.RETURN_TO_LAUNCHER')
    wait('바로 실행','게임 시작')
    d=locate('4 GB')
    assert d['4 GB'].get('selected')=='true' and d['8 GB'].get('selected')=='false'
    print('PASS: previous 1.90.12 defaults to 4 GB')
    touch(d['8 GB'])
    assert wait('8 GB')['8 GB'].get('selected')=='true'
    time.sleep(1)
    shell('am','force-stop',pkg)
    shell('rm',base+'/code/main.fixups.tsv')
    print('PASS: set an 8 GB cache limit in the old signed launcher on the test AVD')
panel(648)
shell('wm','user-rotation','lock','1')
assert 'Success' in adb('install','-r',apk)
assert_installed('1.90.13',75)
assert 'DM_RENDER_ROWS=648' in shell('cat',base+'/panel.txt')
assert uid()==identity
start()
shell('wm','user-rotation','lock','1')
time.sleep(1.8)
d=wait('게임 파일 선택','로그 내보내기','업데이트 확인','v1.9.13','Ocarina Android')
check_update_height(d)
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
def cached_update_badge():
    # Only seed the test app on the newly created, disposable Android CI image.
    if shell('getprop','ro.kernel.qemu')!='1' and shell('getprop','ro.boot.qemu')!='1':
        raise AssertionError('Cached preference probe is for an emulator only')
    run_as=['adb','shell','-T','run-as',pkg]
    probe=sh.run([*run_as,'id'],capture_output=True,timeout=15)
    path='shared_prefs/app.xml'
    if probe.returncode:
        assert os.getenv('GITHUB_ACTIONS')=='true' and adb('get-serialno').startswith('emulator-')
        assert shell('getprop','ro.debuggable')=='1'
        adb('root')
        time.sleep(2)
        adb('wait-for-device')
        assert shell('id','-u')=='0'
        run_as=['adb','shell','-T']
        path='/data/user/0/'+pkg+'/shared_prefs/app.xml'
    shell('am','force-stop',pkg)
    exist=sh.run([*run_as,'test','-f',path],timeout=15).returncode==0
    original=sh.check_output([*run_as,'cat',path],timeout=15) if exist else None
    prefs=ET.fromstring(original) if exist else ET.Element('map')
    if not exist:
        print('PASS: no cached update result on first offline launch')
        sh.run([*run_as,'touch',path],check=True,timeout=15)
        if path.startswith('/data/'):
            owner=shell('stat','-c','%u',path.rsplit('/',1)[0])
            assert owner.isdecimal() and int(owner)>=10000,owner
            shell('chown',owner+':'+owner,path)
            shell('chmod','600',path)
            shell('restorecon',path)
    assert prefs.tag=='map'
    for node in list(prefs):
        if node.get('name') in ('update_version','update_checked','update_installed'):
            prefs.remove(node)
    ET.SubElement(prefs,'string',name='update_version').text='1.90.14'
    ET.SubElement(prefs,'string',name='update_installed').text='1.90.13'
    checked=int(shell('date','+%s'))*1000
    ET.SubElement(prefs,'long',name='update_checked',value=str(checked))
    def write(data):
        # Feed XML through stdin, preserving app ownership and permissions.
        sh.run([*run_as,'sh','-c',f"'cat > {path}'"],input=data,check=True,timeout=15)
        assert sh.check_output([*run_as,'cat',path],timeout=15)==data
    def shown(d):
        return any(key.startswith(('업데이트 있음','Update available')) for key in d)
    try:
        write(ET.tostring(prefs,encoding='utf-8',xml_declaration=True))
        start()
        d=wait('게임 파일 선택','로그 내보내기')
        assert shown(d),list(d)[:24]
        check_update_height(d,True)
        screen('badge')
        assert any('v1.9.13' in key for key in d)
        assert '앱 업데이트' not in d and '다운로드' not in d
        print('PASS: cached 1.90.14 tag with 1.9.13 display label appears without tapping download')
        shell('wm','user-rotation','lock','0')
        time.sleep(2.2)
        compact=wait('게임 파일 선택','로그 내보내기')
        assert shown(compact)
        check_update_height(compact,True)
        shell('wm','user-rotation','lock','1')
        time.sleep(2.0)
    finally:
        shell('am','force-stop',pkg)
        if exist:
            write(original)
        else:
            sh.run([*run_as,'rm','-f',path],check=True,timeout=15)
        if path.startswith('/data/'):
            adb('unroot')
            time.sleep(2)
            adb('wait-for-device')
        start()
    d=wait('게임 파일 선택','로그 내보내기','업데이트 확인')
    assert not shown(d)
    check_update_height(d)
    print('PASS: original preference state restored and simulated badge cleared')
cached_update_badge()

def log_menu():
    touch(wait('로그 내보내기')['로그 내보내기'])
    return wait('Google Drive로 공유','텍스트 파일로 저장…')
d=log_menu()
assert '갱신할 로그 파일 연결…' in d
touch(d['텍스트 파일로 저장…'])
time.sleep(2)
assert 'documentsui' in shell('dumpsys','activity','activities').lower()
shell('input','keyevent','BACK')
time.sleep(1)
print('PASS: the upgraded launcher opens the Android document picker')
# Use synthetic records and the Android DocumentsUI local Downloads provider.
# No Google account, Play services identity or user data are used by this test.
logdir='/sdcard/Android/data/'+pkg+'/files'
shell('mkdir','-p',logdir)
def putlog(data):
    with open('/tmp/diag.txt','w') as f:f.write(data)
    adb('push','/tmp/diag.txt',logdir+'/log.txt')
timing='[perf] game_window ms=5000.000 frames=150 intervals=150 over37=2 over50=1 peak_ms=54.000\n'
with open('/tmp/previous.txt','w') as f:
    f.write('[perf] compare mode=base rows=630 cap=30\n')
adb('push','/tmp/previous.txt',logdir+'/log.prev.txt')
timing136=('[perf] tex_scene windows=2 frames=12 active=1 transitions=4 boosted=3 boost_hits=2 guarded=8 burst_queued=11 trimmed=2 touch_blocks=2 touch_pages=8192 touch_ms=1.5\n'
           '[perf] tex_feedback unused=10 throttled=9 rewarded=7 reserved=1 weak_order=3\n'
           '[perf] tex_gates image=12 virtual=0 linear=0 file_only=10 file_queued=3 file_hits=2\n'
           '[perf] tex_large init=8 reg=3 flags=1 layout=1 shape=0 span=2 fb_busy=2 fb_missing=1 fb_short=1 partial=4 snapshot=2 retried=1 accepted=3 demand=7 eligible=6\n'
           '[perf] ram_saver level=1 total_mib=11630 available_mib=2350 rss_mib=7345 pressure=0 geometry_mib=256 staging_mib=80 staging_idle_mib=16 spare_mib=35 heap_blocks=22 heap_free_mib=7\n'
           '[perf] tex_prefix large_queued=3 large_prepared=2 large_reused=1 prefix_kib=1592 cancelled=5 promoted=4 duplicates=18 stale_hits=2 budget_skip=23 slots_busy=12 allocated_kib=8070 limit_kib=16384\n'
           '[perf] stage_retire enabled=1 buffers_total=16 deferred_kib_total=3508 free_ms_total=0.93\n'
           '[perf] pool_merge kib=90112 prep=1 copy_helper_kib=41802 copy_join_ms=0.08 copy_backoff=0\n'
           '[perf] tex_async queued=9 cold=6 predicted=3 registered=2 prepared=6 reused=4 reused_kib=1584 late=1 changed=1 failed=0 replaced=1 refused=2 learned=3 loaded=2 saved=1 store_errors=0\n'
           '[perf] tex_retain frame=300 available_mib=4500 pressure=0 cap_mib=32 deferred_now=2 deferred_kib=2048\n'
           '[perf] cmd_cache plan_hits=6 plan_steps=11 feed_ms=1.41 latch_ms=3.22\n'
           '[perf] stage_pairs matched=292 missing=4 slow=31 game_only=15 gpu_only=5 both=4 neither=7\n'
           '[perf] tex_stream parked=1 surface_attempts=3 surface_sent=2 surface_busy=1\n')
streaming186="[perf] tex_pair_offer tex_ref=19 frame=537 size=1775x1175 reg=1 file_only=1 mapped=8 score=5 balance=0 reason=compare_only selected=2 retry=0\n[perf] tex_pair reserved=3 promoted=1 deferred=2 full=2 partial=1 failed=0 ready4=3 ready8=1 used4=1 used8=2 repeat=1 displaced=0 trimmed=0 ahead_kib=8123 advice_error=0 warm_starts=1 warm_done=1 warm_kib=65544 probes=1 cold_skip=0 cold_prefix=1 probe_errors=0 probe_us=135 compare_us=1234 copy_us=2011\n[perf] caller_producer frame=538 secondary_tail_ms=124.000 secondary_tail_cpu_ms=1.000 secondary_trial_tid=23 secondary_trial_ms=65.100\n"
streaming185="[perf] tex_history loaded=77 imported=1 upgraded=1 shapes=82 saves=14 errors=0\n[perf] tex_priority_array queued=24 hits=12 kib=94208 short_map=2\n[perf] tex_demand preview_queued=43 preview_blocked=5 retry_wait=2 reclaimed=6\n[perf] tex_hot_pages queued=16 matched=6 late=1 before_kib=384\n"
streaming184="[perf] tex_mip_cache tail_hits=31 top_hits=41 kib=7128 disk_kib=384 changed=2 late=7\n[perf] tex_burst saved=64 queued=10 hits=8 expired=26 demand_first=18 cooldown=3 duplicate=0 late=1 released=8\n[perf] tex_single offers=44 queued=12 taken=10 kib=2560\n[perf] tex_mip_pages probes=52 matched=36 late=6 trimmed=212\n[perf] mip_level_gate raw_zero=0 raw_one=311 view_one=17 implicit=100 explicit_one=200 all=28\n"
putlog(timing*6+timing136+streaming184+streaming185+streaming186+'[perf] present_cost frame=120 tag=119 rec_drain_ms=13.412 eviction_ms=0.103\n[perf] render_budget frames=150 pass_extensions=4 open_cuts=20 clear_loads=17\n[perf] fg_gpu samples=9 flow_ms=1.232 warp_ms=1.878\n[perf] game_workers frame=150 decision_span=30 probe_active=3\n[perf] tex_disk enabled=1 requests=40 hits=31 hit_pct=77.50 delivered=19 delivered_kib=10240\n[perf] tex_disk_store limit_mib=8192 used_bytes=163840 writes=3 packed=1\n[perf] tex_order loaded=6 saved=1 promoted=7 errors=0 limited=1 slices=6 slice_hits=2\n[perf] sgsr_route frame=150 reason=direct direct_total=143 other_total=0 extended=0 src=1280x720 dst=1920x1080\n[perf] caller_producer frame=137 secondary_excess_ms=43.4\n[perf] pool_work frame=160 place_ms=8.0\n[perf] pool_budget ticks=75 offered=4\n[perf] tex_page_read mid_queued=12 retry_ready=4\n'+'[perf] upscale_activity frame=150 requested_id=0 npu_requested=1 sgsr_dispatches=68 compact_dispatches=68 npu_success=0 npu_failure=0 npu_no_slot=0 npu_skipped=0 npu_runtime=ready game_dispatches=71 npu_submitted=63 npu_graph_ok=0 npu_graph_fail=1 npu_watchdog=0\n[npu] reason /private/path\n'+'[perf] game_workers frame=300 cap=30 measured=11 span=150 busy_tid=9 busy_cpu_ms=8.10 wake_tid=9 wake_cpu_ms=7.01 wake_slow_frames=5 active_tid=9 cooldown=0 stalled_senders=1 trial_pairs=2 reference_slow=25\n[perf] draw_window present=300 source_wait=1 source_disjoint=17 source_prefix=6 submit_quiet=38\n[perf] game_thread frame=300 samples=150 missed=0 wall_ms=33.31 main_cpu_ms=19.23 main_offcpu_ms=14.08 lock_wait_ms=0.11 cond_wait_ms=4.45 address_wait_ms=0.19 event_wait_ms=2.11 cpu_over30=3 slow_n=7 slow_cpu_ms=24.80 slow_offcpu_ms=16.33 address_signals=4 address_timeouts=2 address_resume_ms=0.03 slow_address_ms=1.08 address_before_ms=0.16 address_long_ms=0.02 address_long_n=1 slow_before_ms=1.02 wake_tid=9 wake_n=1 wake_ms=0.02 wake_total_ms=0.02 wake_lost=0\n[perf] capture_fast frame=900 pages=1 page_objs=3245 page_blocks=712 page_reused=701 page_fallback=0 sync_visits=31\n[perf] tex_chain wide_jobs=0 single_jobs=894 burst_plans=687 tail_first=292 burst_join_ms=0.99\n[perf] fg_phase enabled=1 trial=1 ctrl_n=12 ctrl_even=7 trial_n=12 trial_even=4 rollbacks=1 held=18 matched=1 ready_short=2 ready_skip=3 credit=1 clock_credit=5 headroom=1 lead_hint=5 lead_seen=4 lead_even=2 credit_pair=3 sparse_try=5 sparse_stale=1 sparse_tight=1 sparse_hint=2 sparse_seen=2 sparse_even=1\n[perf] set_repeat_frames=300 reused=1342 misses=372 history_hits=442\n[perf] vertex_plan frame=600 enabled=1 hits=4000 builds=278 tex_lookup=1 tex_hits=141 tex_misses=53 img_sync=12 img_sync_ms=1.92 img_ahead=4 img_pending=3\n[perf] draw_phases frame=4100 draws=2078 samples=491 dense=1 prog_ms=1.20 view_ms=3.20 texture_ms=20.37 pipeline_ms=1.05 sets_ms=4.30 emit_ms=2.13 tail_ms=0.50 state_ms=0.12 index_ms=0.21 vertex_ms=1.60 cmd_ms=0.20\n[perf] stage_warm enabled=1 made=3 used=2 held=1 failed=0 canceled=0 keep=3 alloc_ms=6.00 burst=1 burst_made=2 burst_used=1 array_borrow=4\n[perf] capture_fast frame=600 enabled=1 local_hits=3601 local_new=312 overflow=941 map_hits=38 recycled=225 recycled_kib=3200\n[perf] fg_phase enabled=1 gap_13=13 gap_22=20 gap_31=10 other=2 mid_earlier=1 real_earlier=3 bias=0 subslot=1 low_lead=2 blocked=2 adjusted_seen=1 adjusted_even=1\n[perf] fg_timing samples=129 original_late=23 final_late=20 moved=3 lock_ms=0.04 submit_ms=0.15 present_ms=0.23 original_slack_ms=-0.02 final_slack_ms=0.15 to_display_ms=12.2\n[perf] fg_cadence gap_1=10 gap_2=240 gap_3=12 gap_4plus=2 adaptive=1 tight_late=6 trimmed=3 reserve_ms=0.25 alternating_trials=2 alternating_seen=23 alternating_even=18\n[perf] tex_small faults=3 arms=1 init_sent=12 replay_sent=4 matched=2 busy=1 span_skip=1 kib=1600 prime_attempts=3 prime_sent=2 medium_attempts=3 medium_sent=2 medium_arrays=1 medium_kib=720 medium_used=14 medium_expired=5 medium_skip=4 page_tail=3 page_single=2\n[perf] sync_hitch frame=389 calls=4 receipt_ms=210.01 physical_ms=15.23 direct_ms=0.00 acquire_ms=0.00 peak_ms=175.22\n[perf] fence_notify frame=600 idle=220 early=18 broadcasts=171 sleeping=1\n[perf] present_ids mid_sent=123 real_sent=123 mid_seen=120 real_seen=121\n[perf] replay_window frame=300 samples=299 queue_peak_ms=21.4 mapped_ms=1.2.1\n[perf] draw_window draws_peak=111 dynamic_reused=812\n[perf] tex_slow=256x256 small_chain=1 replay_offcpu_ms=7.22\n[perf] fg_fence instant=5 completed=50 worker_timeout=0\n[perf] mapped_events frame=300 mapped_fast=7\n[perf] tex_prefetch slow_faults=3 queued=4\n[perf] rec_feed_frames=120 feed_wakes=24\n[perf] fg_load reason=repeat_load\n[perf] event_handoff frame=300 signal_turns_saved=1800 api_park_ms=2.010 gpu_park_ms=0.020 ordered_park_ms=3.310 scan_park_ms=0.001 wake_count=175 wake_us=37.4\n[perf] tex_array jobs=2 mib=8.34 second_mib=2.72 bulk_arrays=2 bulk_tickets=900 bulk_join_ms=0.95\n[perf] rec_pack_frames=300 enabled=1 packed_calls=432007 packed_writes=642043 pack_other=62\n[perf] tex_chain wide_jobs=2 single_jobs=19 single_mib=4.25 single_helper_mib=1.21\n[perf] tex_ahead init_attempts=8 init_queued=6 init_kib=768 init_duplicates=1 replay_matches=5\n[perf] mapped_multi frame=300 multi_ms=2.333 multi_parks=47 multi_heads=96 multi_timeouts=4 multi_relaxed=33 multi_wakes=28 multi_submits=2 multi_wake_us=47.1 multi_direct=24\n[perf] nvn_hitch frame=3516 upload_count=5 reuploads=0 hitch_slot=2 hitch_source=frame suppressed=1 suppressed_frame=3515 suppressed_peak_ms=180.00\n[perf] replay_phases frame=300 packets=1821 inline_packets=437 enter_ms=0.04 begin_ms=0.08 poll_ms=0.14 exec_ms=22.34 commit_ms=1.02 oldest_frame=270 oldest_ms=151.2\n[perf] replay_peak queued_frame=270 kind=stall interval_ms=176.980 age_ms=151.1910 packets=18 cmd_cpu_ms=35.221 enter_ms=1.001 begin_ms=1.024 poll_ms=8.881 exec_ms=126.025 commit_ms=5.124 present_ms=1.52 pace_ms=0.01 empty_ms=0.1 blocked_ms=2.1\n[perf] rt_gap frame=300 gap_idle_cuts=14 gap_ahead_cuts=105 gap_capped=6\n[perf] mapped_wake frame=300 progress_wakes=253 extra_wakes=36 filtered_signals=713 merged_signals=55 lookup_skips=587\n[perf] tex_fault_watch late_probes=72 late_slow=5 late_faults=3 late_rearms=2\n[perf] exec_ops frame=300 lists=1673 ms=2147.003 gfx_ms=1826.124 transfer_ms=157.721 compute_ms=111.612 setup_ms=51.546 gfx_ops=532797 transfer_ops=3412 dispatches=601 runs=2218 reuse=1 checked=346728 reused=155754\n[perf] exec_slow frame=213 ms=163.022 gfx_ms=127.145 transfer_ms=30.221 compute_ms=2.001 setup_ms=3.655\n[perf] image_reuse fast=1 combined=316 existing_block=206 exact=179 blocks_skipped=1435 spare_hits=99 cumulative=1\n[perf] tex_stage reuse=1 current=287 tail=75 free=21 new=3 private=0 chunk_ms=0.12 pool_ms=0.24 alloc_ms=32.51\n[perf] tex_slow staging_ms=12.45 stage_path=new stage_chunk_ms=0.00 stage_pool_ms=0.22 stage_alloc_ms=12.23\n[fg] adaptive_hold=0 source_ms=37.05 gpu_ms=29.81 reason=gpu_room baseline_ms=36.76 bypass=0\n[fg] adaptive_hold=0 source_ms=33.50 gpu_ms=29.40 reason=gpu_recovered baseline_ms=37.00 bypass=1\n[perf] fg_delivery guarded=1 deferred=9 mid_pending=3 mid_expired=2 real_expired=0 solo_expired=0 relocks=1 stale_reports=1 mid_returned=1\n[perf] exec_ops frame=600 ms=6942.4 gfx_ms=6516.22 draw_run_ms=6428.10 target_run_ms=88.12 image_ms=44.51 upload_in_ms=213.45 wait_in_ms=11.05 fast_binds=312822 vertex_updates=41300\n[perf] tex_lead early_faults=7 bursts=3 wide_init=154 wide_replay=98\n[perf] fg_spacing samples=144 late_ready=56 tight_pairs=31 spaced=76 capped=12 delay_ms=2.350\n[perf] tex_cold init_sent=6 replay_sent=2 matched=3 busy=1 kib=2048\n[perf] cmd_cache frame=300 enabled=1 hits=172 fresh=84 reallocs=24 cmd_kib_per_frame=627.15 reserve_ms_per_frame=0.1721 publish_wait_ms_per_frame=0.0084\n[perf] stage_reserve enabled=1 blocks=6 unused=3 kept_total=27 hits_total=11 pressure=0\n[perf] fg_margin samples=128 shaved=37 shifted=2 wake_ms=0.534 prep_ms=0.283 budget_ms=1.427\n[perf] tex_reload eligible=12 budget_skip=3 span_skip=1 widened=4 kib=3072 pressure=0\n[perf] upload_groups arrays=1 parts=4 reused_kib=49104 total_kib=55040 regions=44 saved=946\n[perf] cmd_producer frame=600 enabled=1 pooled=2881 jumps=1028 quiet=7924 receipt_ms=15.410 fence_ms=11.326 event_order=1 event_fresh=1 event_reused=14 event_retired=13 event_stops=2\n[perf] /private/path\n[perf] token=do-not-copy\n')
d=log_menu()
touch(d['갱신할 로그 파일 연결…'])
touch(wait('위치 선택')['위치 선택'])
time.sleep(2)
for _ in range(5):
    d=view()
    btn=next((n for label,n in d.items() if label.casefold()=='save' or n.get('resource-id')=='android:id/button1'),None)
    if btn is not None and btn.get('enabled')=='true':break
    time.sleep(1)
else: raise AssertionError(list(d)[:32])
touch(btn)
time.sleep(2)
path='/sdcard/Download/Ocarina-Android-latest.txt'
def checklog(value,absent):
    for i in range(15):
        try:
            body=shell('cat',path)
            if value in body:break
        except sh.CalledProcessError:pass
        time.sleep(1)
    else:raise AssertionError('Missing test diagnostic')
    assert 'Ocarina Android 1.9.13' in body.splitlines() and 'do-not-copy' not in body and '/private' not in body and absent not in body
checklog('game_window ms=5000.000','compare mode=')
assert '[compare]' not in shell('cat',path)
print('PASS: game frame diagnostics without baseline comparison')
with open('/tmp/previous.txt','w') as f:f.write('')
adb('push','/tmp/previous.txt',logdir+'/log.prev.txt')
checklog('draws_peak=111','draws_peak=222')
checklog('mid_seen=120','draws_peak=222')
checklog('queue_peak_ms=21.4','draws_peak=222')
for marker in ("tex_pair_offer tex_ref=19 frame=537 size=1775x1175 reg=1 file_only=1 mapped=8 score=5 balance=0 reason=compare_only selected=2 retry=0","tex_pair reserved=3 promoted=1 deferred=2 full=2 partial=1 failed=0 ready4=3 ready8=1 used4=1 used8=2 repeat=1 displaced=0 trimmed=0 ahead_kib=8123 advice_error=0 warm_starts=1 warm_done=1 warm_kib=65544 probes=1 cold_skip=0 cold_prefix=1 probe_errors=0 probe_us=135 compare_us=1234 copy_us=2011","caller_producer frame=538 secondary_tail_ms=124.000 secondary_tail_cpu_ms=1.000 secondary_trial_tid=23 secondary_trial_ms=65.100","tex_history loaded=77 imported=1 upgraded=1 shapes=82 saves=14 errors=0","tex_priority_array queued=24 hits=12 kib=94208 short_map=2","tex_demand preview_queued=43 preview_blocked=5 retry_wait=2 reclaimed=6","tex_hot_pages queued=16 matched=6 late=1 before_kib=384",'rec_drain_ms=13.412','clear_loads=17','flow_ms=1.232','decision_span=30','hit_pct=77.50 delivered=19','used_bytes=163840','slices=6 slice_hits=2','direct_total=143','secondary_excess_ms=43.4','pool_work frame=160','pool_budget ticks=75','retry_ready=4','npu_runtime=ready','game_dispatches=71','npu_submitted=63','compact_dispatches=68','npu_graph_fail=1','tex_gates image=12','file_hits=2','tex_feedback unused=10','tex_scene windows=2','boost_hits=2','tex_large init=8','snapshot=2','ram_saver level=1','rss_mib=7345','large_reused=1','prefix_kib=1592','buffers_total=16','copy_helper_kib=41802','tex_async queued=9','reused_kib=1584','deferred_now=2','plan_hits=6','latch_ms=3.22','stage_pairs matched=292','gpu_only=5','surface_sent=2','multi_direct=24','alternating_even=18','stalled_senders=1','game_workers frame=300','wake_cpu_ms=7.01','wake_slow_frames=5','source_disjoint=17','source_prefix=6','submit_quiet=38','wake_tid=9','wake_total_ms=0.02','sparse_even=1','array_borrow=4','page_single=2','page_tail=3','credit_pair=3','medium_used=14','address_long_n=1','burst_made=2','clock_credit=5','vertex_ms=1.60','medium_arrays=1','bulk_tickets=900','address_resume_ms=0.03','prime_sent=2','event_retired=13','ready_skip=3','main_offcpu_ms=14.08','page_objs=3245','burst_plans=687','rollbacks=1','history_hits=442','map_hits=38','adjusted_even=1','tex_hits=141','vertex_plan frame=600','draw_phases frame=4100','stage_warm enabled=1','capture_fast frame=600','fg_phase enabled=1','fg_timing samples=129','fg_cadence gap_1=10','tex_small faults=3','sync_hitch frame=389','fence_notify frame=600','mapped_ms=1.2.1','dynamic_reused=812','replay_offcpu_ms=7.22','worker_timeout=0','mapped_fast=7','slow_faults=3','feed_wakes=24','reason=repeat_load','signal_turns_saved=1800','second_mib=2.72','packed_writes=642043','single_helper_mib=1.21','replay_matches=5','multi_parks=47','hitch_slot=2','inline_packets=437','queued_frame=270','gap_ahead_cuts=105','filtered_signals=713','late_rearms=2','reused=155754','exec_slow frame=213','blocks_skipped=1435','tail=75','stage_alloc_ms=12.23','reason=gpu_room','reason=gpu_recovered','deferred=9','stale_reports=1','draw_run_ms=6428.10','fast_binds=312822','early_faults=7','wide_init=154','tight_pairs=31','tex_cold init_sent=6','reserve_ms_per_frame=0.1721','kept_total=27','budget_ms=1.427','tex_reload eligible=12','regions=44 saved=946','quiet=7924',"tex_mip_cache tail_hits=31 top_hits=41 kib=7128 disk_kib=384 changed=2 late=7","tex_burst saved=64 queued=10 hits=8 expired=26 demand_first=18 cooldown=3 duplicate=0 late=1 released=8","tex_single offers=44 queued=12 taken=10 kib=2560","tex_mip_pages probes=52 matched=36 late=6 trimmed=212","mip_level_gate raw_zero=0 raw_one=311 view_one=17 implicit=100 explicit_one=200 all=28"):
    checklog(marker,'draws_peak=222')
print('PASS: new presentation IDs, worker, upload, draw and FG stats reached the exported file')
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
putlog('[perf] draws_peak=222\n')
d=log_menu()
touch(d['연결한 로그 파일 갱신'])
checklog('draws_peak=222','draws_peak=111')
putlog('[perf] /private/path\n')
touch(log_menu()['연결한 로그 파일 갱신'])
time.sleep(2)
checklog('draws_peak=222','draws_peak=111')
touch(log_menu()['파일 연결 해제'])
assert '갱신할 로그 파일 연결…' in log_menu()
shell('input','keyevent','BACK')
time.sleep(1)
print('PASS: filtered diagnostics, persistent single-document writes, no overwrite on empty input, unlink')
putlog('[perf] draws_peak=333\n')
if 'package:com.google.android.apps.docs' not in shell('pm','list','packages','com.google.android.apps.docs').splitlines():
    touch(log_menu()['Google Drive로 공유'])
    time.sleep(3)
    assert 'documentsui' in shell('dumpsys','window').lower(),list(view())[:16]
    shell('input','keyevent','BACK')
    time.sleep(1)
    print('PASS: Drive missing on clean emulator, fallback to DocumentsUI succeeded')
# One empty marker shows settings without preparing or starting a title.
shell('mkdir','-p',base+'/code')
with open('/tmp/limits.tsv','w') as marker:
    marker.write('# FPS_UNLOCK\t1\n# RENDER_SCALE\t2\n')
adb('push','/tmp/limits.tsv',base+'/code/main.fixups.tsv')
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
d=wait('바로 실행','게임 시작','로그 내보내기')
res='1120 × 630 (58 %)'
hd='1280 × 720 (67 %)'
d=wait(res,'바로 실행')
touch(d[res])
choices=wait(res,hd)
assert not any('960 × 540' in key or '1152 × 648' in key for key in choices)
touch(choices[hd])
touch(wait(hd)[hd])
touch(wait(res)[res])
d=wait(res,'바로 실행')
print('PASS: retained 648p panel migrated to 630p and both 630p and 720p selectable')
# Change to 720p first so a failed legacy migration cannot pass by retaining 630p.
touch(d[res])
touch(wait(hd)[hd])
wait(hd,'바로 실행')
time.sleep(.6)
shell('am','force-stop',pkg)
panel(540)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
d=wait(res,'바로 실행','게임 시작')
print('PASS: older 540p panel migrates to 630p as well')
# 1.9.7: a saved Dynamic (an old panel) migrates to the 810p ceiling
# with the variable-resolution toggle on, and Dynamic is no longer a
# resolution choice.
shell('am','force-stop',pkg)
panel('dynamic')
start('org.nxnative.android.RETURN_TO_LAUNCHER')
own='1440 \u00d7 810 (75 %, \uae30\ubcf8)'
d=wait(own,'바로 실행','게임 시작')
var=locate('가변 해상도')['가변 해상도']
assert var.get('checked')=='true', var.get('checked')
touch(var)
assert wait('가변 해상도')['가변 해상도'].get('checked')=='false'
touch(wait('가변 해상도')['가변 해상도'])
assert wait('가변 해상도')['가변 해상도'].get('checked')=='true'
for _ in range(4):
    if own in view(): break
    w,h=map(int,re.findall(r'\d+',shell('wm','size').splitlines()[-1]))
    w,h=max(w,h),min(w,h)
    shell('input','swipe',str(w*3//4),str(h*56//100),str(w*3//4),str(h*82//100),'410')
    time.sleep(.7)
d=locate(own)
touch(d[own])
choices=wait(res,hd,own)
assert not any(key.startswith('가변 (') for key in choices), list(choices)[:25]
touch(choices[res])
wait(res,'바로 실행')
print('PASS: saved Dynamic migrates to the 810p ceiling, variable-resolution toggle on and flips both ways')
# 1.9.13: the performance presets confirm, apply and restore. Smooth over the
# migrated 810p ceiling changes the rows to 720p; Restore puts the saved
# choices (and absences, so the defaults decide again) back.
touch(locate('부드러움')['부드러움'])
d=wait('적용','취소')
assert any('720p' in key for key in d), list(d)[:25]
touch(d['적용'])
touch(locate('이전 설정으로 복원')['이전 설정으로 복원'])
d=wait('복원','취소')
touch(d['복원'])
wait(res,'바로 실행')
print('PASS: Smooth preset confirms, applies and restores the previous settings')
# Refresh after changing profiles. The 3D target must survive
# independent Android presentation and profile changes.
mode='독 (실험)'
hand='휴대'
opt='점진적 텍스처 로딩 (실험)'
touch(locate(mode)[mode])
# 1.9.6: the handheld preset no longer seeds the dock profile;
# the dock resolution starts at its own 864p default.
d=wait('864p (기본)',hand)
assert '가변 해상도' not in d, list(d)[:25]
assert d.get('부드러움',{}).get('enabled') in (None,'false'), d.get('부드러움')
print('PASS: docked mode hides the variable-resolution toggle')
touch(d['864p (기본)'])
touch(wait('720p 목표')['720p 목표'])
touch(locate(hand)[hand])
wait(res,mode)
touch(locate(mode)[mode])
d=wait('720p 목표',hand)
touch(d[hand])
wait(res,mode)
touch(locate('기기 기본')['기기 기본'])
touch(wait('900p','1080p','1440p')['900p'])
scene='장면 전환 최적화'
s=locate(scene)[scene]
assert s.get('checked')=='true'
touch(s)
assert wait(scene)[scene].get('checked')=='false'
d=locate(opt)
assert d[opt].get('checked')=='false'
touch(d[opt])
assert wait(opt)[opt].get('checked')=='true'
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
wait(res,mode)
touch(locate('900p')['900p'])
touch(wait('기기 기본','1080p')['기기 기본'])
s=locate(scene)[scene]
assert s.get('checked')=='false'
touch(s)
assert wait(scene)[scene].get('checked')=='true'
print('PASS: scene optimization defaults on and its disabled state survives a restart')
d=locate(opt)
assert d[opt].get('checked')=='true'
touch(d[opt])
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
d=wait('바로 실행','게임 시작',res)
print('PASS: separate profile 3D sizes, Android window cap and opt-in mip streaming persist')
screen('settings')
print('PASS: explicit return opens the game settings page')
if '30 FPS' in d:
    touch(d['30 FPS'])
    limits=wait('60 FPS','30 FPS','20 FPS','제한 해제')
    assert '40 FPS' not in limits and '24 FPS' not in limits, list(limits)[:25]
    touch(limits['20 FPS'])
    touch(wait('20 FPS')['20 FPS'])
    touch(wait('30 FPS')['30 FPS'])
    d=wait('30 FPS','바로 실행')
    print('PASS: Korean FPS picker switches both ways between 30 and 20 on 60 Hz')
assert d['바로 실행'].get('checked')=='false'
touch(d['바로 실행'])
d=wait('바로 실행')
assert d['바로 실행'].get('checked')=='true'
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
d=wait('바로 실행','게임 시작',res)
assert d['바로 실행'].get('checked')=='true'
touch(d['바로 실행'])
print('PASS: explicit return bypasses enabled Quick play and keeps the switch state')
seen=set()
for _ in range(10):
    d=view()
    seen.update(d)
    if '프레임 생성 2배 (실험)' in d:
        fg=d['프레임 생성 2배 (실험)']
        # The smoothness preset defaults frame generation on.
        assert fg.get('checked')=='true'
        touch(fg)
        assert wait('프레임 생성 2배 (실험)')['프레임 생성 2배 (실험)'].get('checked')=='false'
        touch(wait('프레임 생성 2배 (실험)')['프레임 생성 2배 (실험)'])
        assert wait('프레임 생성 2배 (실험)')['프레임 생성 2배 (실험)'].get('checked')=='true'
        break
    x,y,u,v=map(int,re.findall(r'\d+',d['게임 시작'].get('bounds')))
    width,height=map(int,re.findall(r'\d+',shell('wm','size').splitlines()[-1]))
    width,height=max(width,height),min(width,height)
    shell('input','swipe',str(width*3//4),str(height*83//100),str(width*3//4),str(height*42//100),'360')
    time.sleep(0.6)
else:raise AssertionError(list(seen)[:55])
print('PASS: 2x switch appears, preset defaults on and toggles both ways')
guard='원본 30 FPS 우선'
weak='약한 FXAA'
guard_node=locate(guard)[guard]
# The preset also defaults Prioritize 30 game FPS on.
assert guard_node.get('checked')=='true'
touch(guard_node)
assert wait(guard)[guard].get('checked')=='false'
touch(wait(guard)[guard])
assert wait(guard)[guard].get('checked')=='true'
assert '성능 비교 · 1.2.1 기준' not in view()
own='게임 기본'
gsr='Snapdragon GSR · 성능 권장'
base_game='게임 기본 · 내장 신경망'
# The preset defaults the upscaler to Snapdragon GSR, not the game's own.
d=locate('Snapdragon GSR')
touch(d['Snapdragon GSR'])
options=wait(gsr,base_game,'바이큐빅 · 부드럽게','AMD FSR 1 · 선명하게')
touch(options[base_game])
touch(wait(own)[own])
options=wait(gsr,base_game,'바이큐빅 · 부드럽게','AMD FSR 1 · 선명하게')
touch(options[gsr])
wait('Snapdragon GSR')
print('PASS: labeled upscalers, GPU-only device and compact selected values')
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
assert '성능 비교 · 1.2.1 기준' not in view()
assert locate(weak)[weak].get('selected')=='true'
print('PASS: adaptive 30 fps toggle and Korean light FXAA persist across restart')
# On the wide AVD, three short choices render as inline segments.
# Read the selected state before the first tap, including after restart.
def cache_segments(selected):
    d=locate('4 GB')
    assert all(k in d for k in ('끄기','4 GB','8 GB')),list(d)[-18:]
    assert not any(k in d for k in ('2 GB','16 GB','32 GB')),list(d)[-18:]
    for k in ('4 GB','8 GB'):
        assert d[k].get('selected')==('true' if k==selected else 'false'),(k,selected,d[k].attrib)
    return d
d=cache_segments('8 GB' if previous else '4 GB')
print('PASS: 1.90.12 8 GB limit retained after upgrade' if previous else 'PASS: default 4 GB')
if not previous:
    touch(d['8 GB'])
    d=cache_segments('8 GB')
touch(d['4 GB'])
cache_segments('4 GB')
time.sleep(.6)
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
wait('바로 실행','게임 시작')
d=cache_segments('4 GB')
touch(d['8 GB'])
cache_segments('8 GB')
cache_controls=locate('캐시 삭제…')
assert cache_controls['캐시 삭제…'].get('enabled')=='false'
assert any('압축 후 사용량' in text and '0 B' in text for text in cache_controls),list(cache_controls)[:32]
print('PASS: cache telemetry export and empty cache display with disabled clear action')
print('PASS: Off/4/8 GB cache segments, persisted 4 GB and restored 8 GB')
shell('am','force-stop',pkg)
start('org.nxnative.android.RETURN_TO_LAUNCHER')
wait('바로 실행','게임 시작')
usb='USB Xbox 진동 (실험)'
control=locate(usb)[usb]
assert control.get('checked')=='false',control.attrib
touch(control)
assert wait(usb)[usb].get('checked')=='true'
test='진동 테스트'
touch(locate(test)[test])
wait('유선 Xbox 모드 패드 한 대를 연결하세요.')
print('PASS: USB rumble off on upgrade, explicit test reports no USB controller on AVD')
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
