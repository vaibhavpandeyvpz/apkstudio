"""Build the test APK and Android App Bundle using the Android SDK and a JDK."""
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

root = Path(__file__).resolve().parent
sdk = Path(os.environ["ANDROID_HOME"])
tools = sdk / "build-tools/36.0.0"
android = sdk / "platforms/android-36/android.jar"
bundletool = Path(sys.argv[1]).resolve()
aapt = tools / "aapt2"
signer = tools / "lib/apksigner.jar"


def run(*args):
    subprocess.run(args, cwd=root, check=True)


with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    resources = work / "resources.zip"
    raw = work / "raw.apk"
    classes = work / "classes"
    classes.mkdir()
    run(aapt, "compile", "--dir", "res", "-o", resources)
    link = [aapt, "link", "-I", android, "--manifest", "AndroidManifest.xml", resources]
    run(*link, "--java", work / "generated", "-o", raw)
    run("javac", "--release", "8", "-classpath", android, "-d", classes,
        *sorted((root / "src").rglob("*.java")), *sorted((work / "generated").rglob("*.java")))
    run("java", "-cp", tools / "lib/d8.jar", "com.android.tools.r8.D8", "--min-api", "23",
        "--lib", android, "--output", work, *sorted(classes.rglob("*.class")))
    with ZipFile(raw, "a", ZIP_DEFLATED) as package:
        package.write(work / "classes.dex", "classes.dex")
    aligned = work / "aligned.apk"
    run(tools / "zipalign", "4", raw, aligned)
    key = work / "temporary.p12"
    password = secrets.token_hex(16)
    run("keytool", "-genkeypair", "-keystore", key, "-storepass", password, "-keypass", password,
        "-alias", "fixture", "-keyalg", "RSA", "-keysize", "2048", "-validity", "3650",
        "-dname", "CN=APK Studio Test Fixture")
    apk = work / "hello.apk"
    run("java", "-jar", signer, "sign", "--ks", key, "--ks-pass", "pass:" + password, "--out", apk, aligned)
    run("java", "-jar", signer, "verify", apk)

    proto = work / "proto.zip"
    module = work / "base.zip"
    bundle = work / "hello.aab"
    run(*link, "--proto-format", "-o", proto)
    with ZipFile(proto) as source, ZipFile(module, "w", ZIP_DEFLATED) as base:
        for name in source.namelist():
            dest = "manifest/" + name if name == "AndroidManifest.xml" else name
            base.writestr(dest, source.read(name))
        base.write(work / "classes.dex", "dex/classes.dex")
    run("java", "-jar", bundletool, "build-bundle", "--modules=" + str(module), "--output=" + str(bundle))
    run("java", "-jar", bundletool, "validate", "--bundle=" + str(bundle))
    for artifact in (apk, bundle):
        shutil.copyfile(artifact, root / artifact.name)
