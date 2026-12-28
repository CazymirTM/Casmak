#!/usr/bin/env python3
"""Build CasmakControl.apk, the Android app, with only the tools of the Android SDK and a JDK (17 or newer).

    python app/build.py --sdk <Android SDK> --jdk <JDK> --key <keystore> --out build/release/CasmakControl.apk

The SDK needs platforms/android-36 and one of the build-tools. The password of the keystore is read from the file next to
it with .pass at the end. Android only updates an app that has the same key, so keep that file and never publish it.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
MIN_SDK = 26  # the first with shortcuts that an app can put on the home screen
TARGET_SDK = 36


def run(*command: object) -> None:
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit(f"error: {Path(str(command[0])).name} failed\n{result.stdout}{result.stderr}")


def number_of(path: Path) -> list[int]:
    return [int(part) for part in re.findall(r"\d+", path.name)]


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sdk", type=Path, default=os.environ.get("ANDROID_HOME"))
    ap.add_argument("--jdk", type=Path, default=os.environ.get("JAVA_HOME"))
    ap.add_argument("--key", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args()
    if not a.sdk or not a.jdk:
        ap.error("--sdk and --jdk are needed, or ANDROID_HOME and JAVA_HOME")

    exe = ".exe" if sys.platform == "win32" else ""
    tools = max((Path(a.sdk) / "build-tools").iterdir(), key=number_of)
    android = Path(a.sdk) / "platforms" / f"android-{TARGET_SDK}" / "android.jar"
    java = Path(a.jdk) / "bin" / f"java{exe}"

    version = (HERE.parent / "menu" / "VERSION").read_text().strip()
    major, minor, patch = (int(part) for part in version.split("."))

    work = HERE.parent / "build" / "app"
    shutil.rmtree(work, ignore_errors=True)
    (work / "classes").mkdir(parents=True)

    run(tools / f"aapt2{exe}", "compile", "--dir", HERE / "res", "-o", work / "res.zip")
    run(tools / f"aapt2{exe}", "link", "-I", android, "--manifest", HERE / "AndroidManifest.xml",
        "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK,
        "--version-code", major * 10000 + minor * 100 + patch, "--version-name", version,
        "--java", work / "gen", "-o", work / "base.apk", work / "res.zip")  # fmt: skip

    sources = [*(HERE / "src").rglob("*.java"), *(work / "gen").rglob("*.java")]
    run(Path(a.jdk) / "bin" / f"javac{exe}", "-encoding", "UTF-8", "-source", "17", "-target", "17", "-Xlint:all,-options",
        "-Werror", "-classpath", android, "-d", work / "classes", *sources)  # fmt: skip
    run(java, "-cp", tools / "lib" / "d8.jar", "com.android.tools.r8.D8", "--release", "--min-api", MIN_SDK,
        "--lib", android, "--output", work, *(work / "classes").rglob("*.class"))  # fmt: skip
    with zipfile.ZipFile(work / "base.apk", "a", zipfile.ZIP_DEFLATED) as apk:
        apk.write(work / "classes.dex", "classes.dex")

    run(tools / f"zipalign{exe}", "-f", "4", work / "base.apk", work / "aligned.apk")
    a.out.parent.mkdir(parents=True, exist_ok=True)
    signer = [java, "-jar", tools / "lib" / "apksigner.jar"]
    run(*signer, "sign", "--ks", a.key, "--ks-pass", f"file:{a.key}.pass", "--v4-signing-enabled", "false",
        "--out", a.out, work / "aligned.apk")  # fmt: skip
    run(*signer, "verify", "--min-sdk-version", MIN_SDK, a.out)
    print(f"{a.out}: version {version}, {a.out.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
