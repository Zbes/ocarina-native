# Replace the two network reads only in the temporary copy used on the isolated test device.
from pathlib import Path
import hashlib,json
root=Path('/tmp/v2')
apk=(root/'assets/future.apk').read_bytes()
name='ocarina-native-z-0.3.apk'
release=dict(tag_name='0.3',draft=False,prerelease=False,assets=[dict(name=name,state='uploaded',
    browser_download_url='https://github.com/Zbes/ocarina-native/releases/download/0.3/'+name,
    digest='sha256:'+hashlib.sha256(apk).hexdigest(),size=len(apk))])
src=root/'java/org/nxnative/android/AppUpdate.java'
code=src.read_text().replace('UpdateRelease.parse(metadata(),','UpdateRelease.parse('+json.dumps(json.dumps(release))+',')
code=code.replace('HttpsURLConnection c = open(release.url);','').replace('try (InputStream in = c.getInputStream(); FileOutputStream','try (InputStream in = a.getAssets().open("future.apk"); FileOutputStream')
code=code.replace('} finally { c.disconnect(); }\n            StringBuilder hex','}\n            StringBuilder hex')
assert ' = open(release.url)' not in code and 'parse(metadata(),' not in code
src.write_text(code)
