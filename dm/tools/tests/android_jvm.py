"""Build host-side Android test probes with the same Java 8 support as build_apk.py."""
import os
from pathlib import Path
import shutil
import subprocess


def jdk() -> 'tuple[str, str] | None':   # (javac, java) of JAVA_HOME, else of PATH, when javac runs (a Mac's /usr/bin/javac is there with no JDK behind it); else None
    home = os.environ.get('JAVA_HOME')
    javac, java = (str(Path(home, 'bin', 'javac')), str(Path(home, 'bin', 'java'))) if home else (shutil.which('javac'), shutil.which('java'))
    if not javac or not java: return None
    try: return (javac, java) if subprocess.run([javac, '-version'], capture_output=True, timeout=60).returncode == 0 else None
    except (OSError, subprocess.SubprocessError): return None


JDK = jdk()
SDK = Path(os.environ.get('ANDROID_HOME') or Path.home() / 'Library/Android/sdk')
ANDROID_JAR = SDK / 'platforms/android-36/android.jar'
if not ANDROID_JAR.is_file():
    ANDROID_JAR = next(iter(sorted(SDK.glob('platforms/android-*/android.jar'), reverse=True)), None)


def compile_probe(out, sources):
    assert JDK and ANDROID_JAR
    # javac needs LambdaMetafactory when compiling the launcher's Java 8 callbacks.
    stubs = SDK / 'build-tools/36.0.0/core-lambda-stubs.jar'
    if not stubs.is_file():
        stubs = next(iter(sorted(SDK.glob('build-tools/*/core-lambda-stubs.jar'), reverse=True)), None)
    if not stubs:
        raise FileNotFoundError(f'Android build-tools with core-lambda-stubs.jar required under {SDK}')
    boot = os.pathsep.join((str(ANDROID_JAR), str(stubs)))
    subprocess.run([JDK[0], '-source', '8', '-target', '8', '-Xlint:none', '-nowarn', '-encoding', 'UTF-8',
                    '-bootclasspath', boot, '-cp', str(ANDROID_JAR), '-d', str(out), *sources], check=True)
