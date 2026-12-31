"""Run from x64 Native Tools Command Prompt with the Android SDK configured."""
from pathlib import Path
import subprocess, zipfile
root=Path(__file__).resolve().parents[1]
android=root/'android'
assets=android/'app/build/qa186'
assets.mkdir(parents=True,exist_ok=True)
exe=assets/'ref185fs.exe'
subprocess.run(['cl','/nologo','/MT','/O2',str(root/'engine/guest/ref185fs.c'),'/Fe'+str(exe)],cwd=assets.parent,check=True)
subprocess.run(['cmd','/c',str(android/'gradlew.bat'),':app:testEngineDebugUnitTest',':app:assembleEngineDebug','--max-workers=4'],cwd=android,check=True)
apk=android/'app/build/outputs/apk/engine/debug/app-engine-debug.apk'
with zipfile.ZipFile(apk) as z:
    if z.read('assets/ref185fs.exe')!=exe.read_bytes():
        raise RuntimeError('Unexpected test asset')
print(apk)
