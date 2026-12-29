#!/usr/bin/env python3
"""Install the APK on a running emulator, start it, play the maximum-load project, record the result.
The first start must also open the bundled demo song (debug builds).

  android_emulator.py <app.apk> <pt-maxload (host build)> <out-checks dir> <artifact dir>

The app's own status line (logcat) gives the frame counter, the load of the last second and the count
of late blocks. The project goes in as the crash autosave, which the app offers at start (A accepts).
"""
import pathlib
import re
import subprocess
import sys
import time

from check import record

PKG = "com.conanizer.pockettracker.debug"
ACTIVITY = f"{PKG}/com.conanizer.pockettracker.MainActivity"
STATUS = re.compile(r"(play|stop)  frame (\d+).*?voices +(\d+).*?cpu ([\d.]+)% max ([\d.]+)% late (\d+)")
# The app's A and START on the touch skin of the pixel_5 AVD (1080x2340). Injected key events do not reach it.
BUTTON_A, BUTTON_START = (920, 1600), (670, 2125)


def adb(*args, check=True, data=None):
    done = subprocess.run(["adb", *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, input=data,
                          timeout=300, check=False)
    if check and done.returncode != 0:
        raise RuntimeError(f"adb {' '.join(args)}: {done.stdout.decode(errors='replace')[-500:]}")
    return done.stdout


def text(*args):
    return adb(*args, check=False).decode(errors="replace")


def press(button):
    x, y = (str(v) for v in button)
    adb("shell", "input", "swipe", x, y, x, y, "150")   # held long enough for the app to poll it


def pid():
    return text("shell", "pidof", PKG).strip()


def screenshot(path):
    path.write_bytes(adb("exec-out", "screencap", "-p"))


def put(local, remote):
    """Into the app's private files directory (a debug build allows run-as)."""
    adb("shell", f"run-as {PKG} sh -c 'mkdir -p files && cat > files/{remote}'", data=local.read_bytes())


def crashed(log):
    return "FATAL EXCEPTION" in log or re.search(r"Fatal signal .*(ettracker|SDLThread)", log) is not None


def main():
    apk, maxload, checks, out = sys.argv[1], sys.argv[2], sys.argv[3], pathlib.Path(sys.argv[4])
    out.mkdir(parents=True, exist_ok=True)
    details, stage = [], "install"
    try:
        adb("logcat", "-G", "16M")
        # Android's "Viewing full screen" notice covers the app and takes the taps.
        adb("shell", "settings", "put", "secure", "immersive_mode_confirmations", "confirmed")
        adb("install", "-t", "-g", apk)   # -t: a debug build is test-only

        stage = "first start"
        adb("logcat", "-c")
        adb("shell", "am", "start", "-W", "-n", ACTIVITY)
        time.sleep(20)
        first = pid()
        time.sleep(20)
        screenshot(out / "start.png")
        log = text("logcat", "-d")
        (out / "logcat-start.txt").write_text(log)
        if not first or pid() != first or crashed(log):
            record(checks, "android-emulator-start", "fail", f"the app did not stay up for 40 s (pid {first!r})")
            record(checks, "android-emulator-audio", "not run", "the app did not stay up")
            return
        record(checks, "android-emulator-start", "pass", "installed, started, same process after 40 s")
        opened = "demo:    opened from the APK" in log and "project: demo.ptp (in the APK)" in log
        record(checks, "android-emulator-demo", "pass" if opened else "fail",
               ("first start opened the bundled demo" if opened else "first start did not open the bundled demo")
               + "; no folder is granted here, so the install as Projects/DEMO.ptp is not tested")

        stage = "load the project"
        adb("shell", "am", "force-stop", PKG)
        sample = out / "max.wav"
        ptp = out / "max.ptp"
        subprocess.run([maxload, "gen", "mixed", str(ptp), str(sample),
                        f"/data/user/0/{PKG}/files/max.wav"], check=True)
        put(sample, "max.wav")
        put(ptp, "autosave.ptp")
        adb("logcat", "-c")
        adb("shell", "am", "start", "-W", "-n", ACTIVITY)
        time.sleep(20)
        press(BUTTON_A)   # "RECOVER WORK?"
        time.sleep(5)
        press(BUTTON_A)   # "SHOW HINTS AT THE TOP?"
        time.sleep(5)

        stage = "play"
        press(BUTTON_START)
        time.sleep(30)
        screenshot(out / "playing.png")
        for service in ("media.audio_flinger", "media.aaudio"):
            (out / f"{service}.txt").write_text(text("shell", "dumpsys", service))
        time.sleep(30)
        press(BUTTON_START)
        time.sleep(5)
        log = text("logcat", "-d")
        (out / "logcat-play.txt").write_text(log)

        lines = STATUS.findall(log)
        playing = [s for s in lines if s[0] == "play"]
        stream = re.search(r"Stream opened: [^\n]*", log)
        details.append(stream.group(0) if stream else "no 'Stream opened' line in logcat")
        if "autosave: FOUND" not in log:
            details.append("the app did not report the project (autosave)")
        if crashed(log) or not pid():
            record(checks, "android-emulator-audio", "fail", "; ".join(["the app crashed"] + details))
            return
        if not playing or not lines or lines[-1][0] != "stop":
            record(checks, "android-emulator-audio", "fail",
                   "; ".join(["no play and stop status lines: the song did not start or stop"] + details))
            return
        frames = int(lines[-1][1]) - int(playing[0][1])
        last = lines[-1]
        details.append(f"{frames} frames from the first 'play' line to 'stop' in about 60 s of wall time, "
                       f"late blocks {last[5]} since start, last second mean load {last[3]}% worst {last[4]}%, "
                       f"n={len(playing)} play lines, max voices {max(int(s[2]) for s in playing)}")
        ok = "autosave: FOUND" in log and frames > 0 and max(int(s[2]) for s in playing) > 0
        record(checks, "android-emulator-audio", "pass" if ok else "fail",
               "; ".join(details + ["pass = callbacks ran and voices sounded; emulator timing is not phone timing"]))
    except (RuntimeError, OSError, subprocess.SubprocessError) as error:
        record(checks, "android-emulator-start" if stage in ("install", "first start")
               else "android-emulator-audio", "fail", f"{stage}: {error}")


if __name__ == "__main__":
    main()
