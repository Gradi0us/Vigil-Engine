"""Compile and run the isolated Android resolver control without changing system DNS."""
import json
import os
from pathlib import Path
import subprocess as sp
import re
import tempfile
import uuid

def run():
    sdk = Path(os.environ.get("ANDROID_HOME") or Path(os.environ["LOCALAPPDATA"])/"Android/Sdk")
    android = sdk/"platforms/android-35/android.jar"
    d8 = sdk/"build-tools/35.0.0/d8.bat"
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        jar = out/"probe.jar"
        sp.run(["javac","--release","8","-cp",android,"-d",out,Path(__file__).with_name("Resolver21.java")],check=True)
        sp.run([d8,"--lib",android,"--min-api","29","--output",jar,out/"Resolver21.class"],check=True,stdout=sp.DEVNULL)
        dest = "/data/local/tmp/resolver-"+uuid.uuid4().hex+".jar"
        sp.run(["adb","push",jar,dest],check=True,stdout=sp.DEVNULL)
        try:
            data=sp.check_output(["adb","shell","-T",f"chmod 444 {dest} && CLASSPATH={dest} app_process /system/bin Resolver21"],timeout=180,text=True)
        finally:
            sp.run(["adb","shell","rm",dest],check=True)
    return [re.sub(r" ip=\S+", "", line) for line in data.splitlines() if re.match(r"^[123] ",line)]

if __name__ == "__main__":
    rows=run()
    print(json.dumps(rows,indent=2))
    raise SystemExit(int(len(rows)!=9 or any("status=200" not in row for row in rows)))
