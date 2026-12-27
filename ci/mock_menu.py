"""Patch JNI declarations only in the throwaway copy. Keep production navigation and widgets."""
from pathlib import Path
import re, sys

tmp = Path(sys.argv[1])
java = tmp / 'java/org/nxnative/android'
manifest = Path('dm/android/apk/AndroidManifest.xml').read_text()
pkg = 'dev.ocarinanative.zbes'
manifest = manifest.replace('package="org.nxnative.android"', 'package="'+pkg+'"')
for attr, suffix in [('taskAffinity','game'), ('authorities','update')]:
    manifest = manifest.replace(f'android:{attr}="org.nxnative.android.{suffix}"',
                                f'android:{attr}="{pkg}.{suffix}"')
assert 'android:process=":game"' in manifest and 'android:versionCode="6"' in manifest
assert 'android:name="org.nxnative.android.GameActivity"' in manifest
(tmp / 'AndroidManifest.xml').write_text(manifest)

# The actual native activity calls Gamepad.start and sends MK_SIDE. Simulate the
# calls, never directly invoke the launcher, return, quit or confirmation handlers.
activity = java / 'GameActivity.java'
s = activity.read_text()
assert s.count('super.onCreate(b);') == 1
s = s.replace('super.onCreate(b);', '''super.onCreate(b);
        if (!"0400486024DEC000".equals(getIntent().getStringExtra("game")))
            throw new AssertionError("Wrong game or stale launch intent");
        Gamepad.start(this);
        getWindow().getDecorView().postDelayed(new Runnable() {
            @Override public void run() {
                if (isDestroyed() || isFinishing()) return;
                if (hasWindowFocus() && Gamepad.view != null && !Gamepad.view.menu().isOpen())
                    Gamepad.menuKey(Gamepad.MK_SIDE);
                getWindow().getDecorView().postDelayed(this, 1000);
            }
        }, 1200);''')
activity.write_text(s)

pad = java / 'Gamepad.java'
s = pad.read_text()
s = s.replace('static native void nativeTouchPad', '''static final int[] mockValues = new int[64];
    static int mockFg, mockRate = 30, mockUpscale = 2, mockAa;
    static native void nativeTouchPad''', 1)
assert 'mockValues' in s
special = {
    'nativeLog': 'android.util.Log.i("OcarinaTest", s);',
    'nativeEnv': '''if ("DM_OUTPUT_HEIGHT".equals(name)) return "1080";
        if ("DM_RENDER_SIZES".equals(name)) return "1440x810:1,1280x720:0.88889,960x540:0.66667";
        if ("DM_RENDER_LEVELS".equals(name)) return "810,720,540,480";
        return null;''',
    'nativeFrames': 'return android.os.SystemClock.elapsedRealtime()*30/1000;',
    'nativeSubmissions': 'return nativeFrames()*(1+mockFg);',
    'nativePresented': 'return mockFg != 0 ? nativeSubmissions() : -1L;',
    'nativePrewarm': 'return -1L;',
    'nativeGpuMs': 'return 22.4f;',
    'nativeRefreshHz': 'return 120f;',
    'nativeHudSet': 'return true;',
    'nativeUpscalerInfo': 'out[0]=1280; out[1]=720; out[2]=1920; out[3]=1080;',
    'nativeLive': '''if (v>=0) { mockValues[what]=v; android.util.Log.i("OcarinaTest", "mock-live " + what + "=" + v); }
        if (what==9 && mockValues[what]==0) return 20;
        if (what==GameMenu.LV_ROWS_HI) return 810;
        if (what==GameMenu.LV_ROWS && mockValues[what]==0) return 720;
        return mockValues[what];''',
    'nativeFrameGeneration': '''if (set>=0) { mockFg=set; android.util.Log.i("OcarinaTest","mock-fg="+set); }
        return mockFg;''',
}
for key, var in [('nativeFrameRate', 'mockRate'), ('nativeUpscaler', 'mockUpscale'), ('nativeAntialias','mockAa')]:
    special[key] = f'if (set>=0) {var}=set; return {var};'
def stub(m):
    kind, method, args = m.groups()
    body = special.get(method)
    if body is None:
        body = {'void':'', 'boolean':'return false;', 'int':'return 0;'}[kind]
    return f'static {kind} {method}({args}) {{ {body} }}'
s, count = re.subn(r'static native (\w+) (\w+)\(([^)]*)\);', stub, s)
assert count >= 24 and 'mock-fg=' in s
pad.write_text(s)
print(f'{count} mock Java implementations for native game methods')
