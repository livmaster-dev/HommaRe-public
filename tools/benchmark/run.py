#!/usr/bin/env python3
"""run.py NAME --game DIR [options] [RECOMP_X=Y ...] - the benchmark on an Android phone.

The same two minutes every time: views of the adventure map near and far, a
town, and a battle of large armies with three area spells. The installed app
is started in a profile of its own (bench/ in the app's folder) on the map
make_map.py builds from the player's game files; the player's profiles, saves
and settings stay as they are, and the developer switches (switches.txt) are
put back at the end. Per section: frames shown and their times, stutter, and
with simpleperf the instructions and cycles a frame costs the game's thread.
Those hold when the phone is hot and its cores slow down; frame rates do not.

The build must be a developer's (it reads switches.txt) and the phone
unlocked, on USB. RECOMP_X=Y are switches for this run, for A/B.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
PKG = "io.github.hommare"
APP = f"/storage/emulated/0/Android/data/{PKG}/files"
SECTIONS = ["map-near", "map-far", "map-pan", "map-pan2", "town", "battle", "spell-meteor", "spell-fireball",
            "spell-armageddon"]
START = "advmap /Maps/SingleMissions/SS2/SS2.xdb#xpointer(/AdvMapDesc)"
SWITCHES = [f"RECOMP_FRAME_TIMINGS={APP}/Logs/frames-bench.csv", f"RECOMP_PROFILE_DIR={APP}/bench",
            "RECOMP_ADAPTIVE_FPS=0", "RECOMP_ENERGY=off", "RECOMP_FPS_LOG=5", "RECOMP_GPU_TIMES=1", "RECOMP_LAUNCHER_AUTOPLAY=1",
            "RECOMP_LAUNCHER_PICK=homm5"]


def settings(args):
    return {"host.display/energy_saver": 2, "host.display/frame_limit": {0: 3, 40: 1, 60: 2, 120: 3}[args.limit], "host.display/idle_frames": 2,
            "host.display/render_quality": args.quality, "host.display/shadows": args.shadows,
            "host.touch/battle_cells": 1, "host.touch/camera_buttons": 0, "host.touch/hotkeys": 1,
            "host.touch/native": 1, "host.ui/native_menus": 2, "host.ui/phone_interface": 0}


def rate(section, args):
    """The scripts' sleep() a second: the map counts fifths, the battle its frames."""
    return (args.limit or 45) if section == "battle" else 5


class Phone:
    def __init__(self):
        sdk = os.environ.get("ANDROID_HOME") or os.path.expanduser("~/Library/Android/sdk")
        self.adb = str(Path(sdk) / "platform-tools/adb")
        if not Path(self.adb).exists():
            self.adb = "adb"
        listed = subprocess.run([self.adb, "devices", "-l"], capture_output=True, text=True).stdout
        usb = [line.split()[0] for line in listed.splitlines() if " usb:" in line]  # never an emulator
        if len(usb) != 1:
            sys.exit(f"one phone on USB is needed, {len(usb)} found")
        self.env = dict(os.environ, ANDROID_SERIAL=usb[0])

    def run(self, *args):
        return subprocess.run([self.adb, *args], capture_output=True, text=True, errors="replace", env=self.env)

    def sh(self, command):
        return self.run("shell", command).stdout

    def push(self, text_or_path, name):
        if isinstance(text_or_path, Path):
            r = self.run("push", str(text_or_path), f"{APP}/{name}")
        else:
            with tempfile.NamedTemporaryFile("w", encoding="latin1") as f:
                f.write(text_or_path)
                f.flush()
                r = self.run("push", f.name, f"{APP}/{name}")
        if r.returncode:
            sys.exit(f"could not write {name}: {r.stderr.strip()}")

    def window(self):
        """The app's window on the screen: (left, top, right, bottom)."""
        text = self.sh(f"dumpsys window windows | grep -A40 'Window{{.*{PKG}/'")
        m = re.search(r"\bframe=\[(\d+),(\d+)\]\[(\d+),(\d+)\]", text)
        if not m:
            sys.exit("the app has no window")
        return tuple(int(v) for v in m.groups())

    def heat(self):
        """The prime core's clock limit now (MHz) and the skin's temperature."""
        text = self.sh("cat /sys/devices/system/cpu/cpu6/cpufreq/scaling_max_freq; "
                       "dumpsys thermalservice | sed -n '/^Current temperatures/,$p' | grep -E 'mName=VIRTUAL-SKIN,' "
                       "| head -1")  # the cached ones above them move only with the throttling status
        cap = re.match(r"(\d+)", text)
        skin = re.search(r"mValue=([\d.]+)", text)
        return int(cap[1]) // 1000 if cap else 0, float(skin[1]) if skin else 0.0


class Heat(threading.Thread):
    """The skin's temperature and the prime core's limit every ten seconds: [(uptime, MHz, degrees)]."""
    def __init__(self, phone):
        super().__init__(daemon=True)
        self.phone, self.rows, self.over = phone, [], threading.Event()
        self.start()

    def run(self):
        while not self.over.wait(10):
            up = self.phone.sh("cat /proc/uptime").split()
            if up:
                self.rows.append((float(up[0]), *self.phone.heat()))


class Run:
    def __init__(self, phone):
        self.phone, self.log, self.uptime_ahead = phone, None, 0.0
        self.before = self.newest_log()

    def newest_log(self):
        return self.phone.sh(f"ls -t {APP}/Logs/host* 2>/dev/null | head -1").strip()

    def marks(self):
        """[(seconds, section)] so far, from the host's log (native/bench.c)."""
        if not self.log:
            name = self.newest_log()
            if not name or name == self.before:
                return []
            self.log = name
        text = self.phone.sh(f"grep -aF '[bench]' {self.log}")
        found = re.findall(r"\[bench\] ([\d.]+) (\S+) up ([\d.]+)", text)
        if found:
            self.uptime_ahead = float(found[0][2]) - float(found[0][0])
        return [(float(t), name) for t, name, _ in found]

    def shot(self, folder, name):
        folder.mkdir(parents=True, exist_ok=True)
        remote = "/data/local/tmp/benchmark.png"  # a foldable's warning about its two screens would be in the pipe
        self.phone.sh(f"screencap -p {remote} 2>/dev/null")
        self.phone.run("pull", remote, str(folder / f"{name}.png"))
        self.phone.sh(f"rm -f {remote}")

    def wait(self, mark, tap=None, limit=60, every=1.5):
        end = time.time() + limit
        while time.time() < end:
            if any(name == mark for _, name in self.marks()):
                return
            if tap:
                self.phone.sh(f"input tap {tap[0]} {tap[1]}")
            time.sleep(every)
        raise TimeoutError(f"the benchmark did not reach {mark}: {self.marks()}")


def counters(text, uptime_ahead):
    """[(end, {thread: {event: count}})] of simpleperf stat's half seconds."""
    out, at = [], float(text.split()[0]) - uptime_ahead
    for block in text.split("Performance counter statistics")[1:]:
        length = re.search(r"Total test time: ([\d.]+)", block)
        threads = {}
        for line in block.splitlines():
            m = re.match(r"\s*(.+?)\s+(\d+)\s+(\d+)\s+([\d,.]+)(?:\(ms\))?\s+(instructions|cpu-cycles|task-clock)", line)
            if m:
                threads.setdefault((m[1], m[3]), {})[m[5]] = float(m[4].replace(",", ""))
        if length:
            at += float(length[1])
            if threads:
                out.append((at, threads))
    return out


def gpu_time(log, clocks, uptime_ahead, low, high):
    """(ms the GPU spent on the game's frames, its clock's middle value in MHz) between two times.
    From the frames' own time stamps: `dumpsys gpu --gpuwork` counts the waiting too."""
    told = [(float(a), float(b)) for a, b in re.findall(r"\[gpu\] ([\d.]+) ([\d.]+)", log)]
    told = [t for t in told if low <= t[0] <= high]
    if len(told) < 2:
        return None
    rows = [(float(t) - uptime_ahead, float(c)) for t, c in re.findall(r"(?m)^([\d.]+) (\d+)$", clocks)]
    rate = (told[-1][1] - told[0][1]) / (told[-1][0] - told[0][0])
    return rate * (high - low), share([c for t, c in rows if low <= t <= high], .5) / 1e6


def share(values, p):
    values = sorted(values)
    return values[min(len(values) - 1, int(p * len(values)))] if values else 0.0


def summary(times, cpu):
    n, total = max(1, len(times)), sum(times) / 1000
    return {"fps": len(times) / total if total else 0.0, "med": share(times, .5), "p95": share(times, .95),
            "p99": share(times, .99), "max": max(times, default=0.0), "over20": 100 * sum(t > 20 for t in times) / n,
            "over33": 100 * sum(t > 33.4 for t in times) / n, "cpu": share(cpu, .5), "frames": len(times)}


def show(name, r):
    line = (f"{name:17s}{r['fps']:6.1f} fps  med {r['med']:5.1f}  p95 {r['p95']:5.1f}  p99 {r['p99']:5.1f}  "
            f"max {r['max']:5.0f}  >20 ms {r['over20']:4.1f}%  >33 ms {r['over33']:4.1f}%  cpu {r['cpu']:5.1f} ms")
    if "Mi" in r:
        line += f"  {r['Mi']:6.1f} Mi {r['Mc']:5.1f} Mc @{r['GHz']:.2f} GHz"
    if "gpu" in r:
        line += f"  gpu {r['gpu']:5.2f} ms, {r['gpu'] * r['gpuMHz'] / 1000:4.1f} Mc @{r['gpuMHz']:.0f} MHz"
    print(line, flush=True)


def play(phone, args):
    """Runs the script; (marks, end of the town, simpleperf's text, the GPU's, the frame file, heat at three times)."""
    run, heat = Run(phone), [phone.heat()]
    phone.sh(f"monkey -p {PKG} -c android.intent.category.LAUNCHER 1")
    time.sleep(10)
    left, top, right, bottom = phone.window()
    run.wait("map-near", tap=((left + right) // 2, (top + bottom) // 2))
    # The interface keeps its size and hangs on the picture's corners; places measured on 2076 pixels.
    unit = (right - left) / 2076
    corner = lambda x, y: (round(right - x * unit), round(bottom - y * unit))
    heat.append(phone.heat())
    held = sum(args.hold.values())
    warm = Heat(phone) if held else None
    perf, text = None, tempfile.TemporaryFile("w+")
    work = tempfile.TemporaryFile("w+")
    gpu = subprocess.Popen(
        [phone.adb, "shell", f"end=$(($(date +%s)+{170 + held})); while [ $(date +%s) -lt $end ]; do read up x </proc/uptime; "
         "echo $up $(cat /sys/class/devfreq/*gpu0/cur_freq 2>/dev/null || echo 0); sleep 0.5; done"],
        stdout=work, env=phone.env)
    if not args.no_perf:
        perf = subprocess.Popen(
            [phone.adb, "shell", f"cat /proc/uptime; simpleperf stat --app {PKG} --per-thread -e instructions,"
             f"cpu-cycles,task-clock --interval 500 --interval-only-values --duration {150 + held} 2>/dev/null"],
            stdout=text, env=phone.env)
    if args.shots:
        run.shot(args.shots, "map-near")
    try:
        if args.shots:
            run.wait("map-far")
            time.sleep(1.5)
            run.shot(args.shots, "map-far")
        run.wait("town", limit=60 + held)
        time.sleep(14)
        if args.shots:
            run.shot(args.shots, "town")
        town_end = float(phone.sh("cat /proc/uptime").split()[0]) - run.uptime_ahead
        phone.sh("input tap %d %d" % corner(252, 308))  # the town's way out
        run.wait("battle-load", limit=20, every=.7)
        run.wait("battle-prepare", limit=30)
        time.sleep(3)
        run.wait("battle", tap=corner(253, 257), every=2)  # the armies stand as they are
        if args.profile:
            section, seconds = args.profile.split(":")
            run.wait(section, every=.3)
            phone.sh(f"simpleperf record --app {PKG} -e cpu-cycles -f 2000 --call-graph fp --duration {seconds} "
                     "-o /data/local/tmp/benchmark.data >/dev/null 2>&1")
            phone.run("pull", "/data/local/tmp/benchmark.data", f"{args.name}.data")
        if args.shots:
            run.shot(args.shots, "battle")
            for name in ("spell-meteor", "spell-fireball", "spell-armageddon"):
                run.wait(name, every=.3)
                time.sleep(1.5)
                run.shot(args.shots, name)
        run.wait("end", limit=120 + held)
    finally:
        if warm:
            warm.over.set()
            run.warm = warm.rows
        gpu.terminate()
        gpu.wait()
        if perf:
            phone.sh("pkill -INT simpleperf")
            perf.wait()
    heat.append(phone.heat())
    time.sleep(1.2)
    text.seek(0)
    work.seek(0)
    return run, town_end, text.read(), work.read(), phone.sh(f"cat {APP}/Logs/frames-bench.csv"), heat


def report(args, run, town_end, perf, gpu, csv, heat):
    marks = run.marks()
    rows = [f for f in (line.split(",") for line in csv.splitlines()[1:]) if len(f) >= 26]
    frames = sorted((float(f[3]), float(f[21])) for f in rows if f[2] == "0")  # new pictures, not repeats
    busy = counters(perf, run.uptime_ahead) if perf.strip() else []
    print(f"## {args.name}: 3D quality {args.quality}, shadows {args.shadows} {' '.join(args.switch)} | skin "
          + " -> ".join(f"{t:.1f}" for _, t in heat) + ", cpu6 limit " + " -> ".join(str(c) for c, _ in heat))
    out, all_times, all_cpu = {}, [], []
    stamps = run.phone.sh(f"grep -aF '[gpu] ' {run.log}")
    for i, (start, name) in enumerate(marks):
        if name not in SECTIONS:
            continue
        low = start + (4 if name == "town" else 0.15)  # the picture changes first; the town loads
        high = town_end if name == "town" else marks[i + 1][0] if i + 1 < len(marks) else marks[-1][0]
        shown = [f for f in frames if low <= f[0] < high]
        times = [(b[0] - a[0]) * 1000 for a, b in zip(shown, shown[1:])]
        r = summary(times, [c for _, c in shown])
        # The game's thread is the busiest one of each half second.
        game = [max(threads.values(), key=lambda v: v.get("task-clock", 0)) for end, threads in busy
                if low + 0.4 <= end <= high + 0.1]
        if game and r["fps"]:
            n = r["fps"] * 0.5 * len(game)
            cycles = sum(g.get("cpu-cycles", 0) for g in game)
            r.update(Mi=sum(g.get("instructions", 0) for g in game) / n / 1e6, Mc=cycles / n / 1e6,
                     GHz=cycles / max(1, sum(g.get("task-clock", 0) for g in game)) / 1e6)
        worked = gpu_time(stamps, gpu, run.uptime_ahead, low, high)
        if worked and shown:
            r.update(gpu=worked[0] / len(shown), gpuMHz=worked[1])
        out[name] = r
        show(name, r)
        for from_ in range(0, args.hold.get(name, 0), 60) if name in args.hold else ():  # minute by minute
            a, b = low + from_, min(high, low + from_ + 60)
            minute = [f for f in shown if a <= f[0] < b]
            if len(minute) < 2:
                continue
            m = summary([(q[0] - p[0]) * 1000 for p, q in zip(minute, minute[1:])], [c for _, c in minute])
            worked = gpu_time(stamps, gpu, run.uptime_ahead, a, b)
            if worked:
                m.update(gpu=worked[0] / len(minute), gpuMHz=worked[1])
            hot = [h for h in run.warm if a <= h[0] - run.uptime_ahead < b]
            if hot:
                m.update(skin=hot[-1][2], cap=min(h[1] for h in hot))
            r.setdefault("minutes", []).append(m)
            show(f"  minute {from_ // 60 + 1}" + (f" {m['skin']:.1f}\N{DEGREE SIGN}" if hot else ""), m)
        all_times += times
        all_cpu += [c for _, c in shown]
    out["all"] = summary(all_times, all_cpu)
    show("all", out["all"])
    if args.out:
        with open(args.out, "a") as f:
            f.write(json.dumps({"name": args.name, "q": args.quality, "shadows": args.shadows, "sw": args.switch,
                                "t": time.strftime("%F %T"), "cap": [c for c, _ in heat],
                                "skin": [t for _, t in heat], "marks": marks, "sec": out}) + "\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("name", help="what is measured, for the report")
    ap.add_argument("--game", type=Path, required=True, help="the game's folder, with data/data.pak and profiles/")
    ap.add_argument("--quality", type=int, default=1, help="host.display/render_quality: 1 full resolution, 4 half")
    ap.add_argument("--limit", type=int, default=0, choices=(0, 40, 60, 120), help="frames a second at most; 0: none")
    ap.add_argument("--hold", action="append", default=[], metavar="SECTION:SECONDS",
                    help="stay in a map view or in the battle this much longer, and report it minute by minute")
    ap.add_argument("--shadows", type=int, default=0, help="host.display/shadows")
    ap.add_argument("--no-perf", action="store_true", help="without simpleperf (it costs a little itself)")
    ap.add_argument("--profile", metavar="SECTION:SECONDS", help="record a profile there, to NAME.data")
    ap.add_argument("--shots", type=Path, help="folder for screenshots of the map, town, battle and spells")
    ap.add_argument("--stay", action="store_true", help="leave the game running at the end")
    ap.add_argument("--out", type=Path, help="append the numbers to this .jsonl")
    ap.add_argument("switch", nargs="*", help="RECOMP_X=Y")
    args = ap.parse_args()
    args.hold = {name: int(seconds) for name, seconds in (h.split(":") for h in args.hold)}
    if set(args.hold) - {"map-near", "map-far", "map-pan", "map-pan2", "battle"}:
        sys.exit("--hold: a map view or battle")
    phone = Phone()
    if "deviceLocked=1" in phone.sh("dumpsys trust | grep current"):
        sys.exit("the phone is locked")
    config = (args.game / "profiles/autoexec.cfg").read_text(encoding="latin1")
    config = re.sub(r"(?m)^mainmenu.*$", "", config).rstrip() + "\n" + START + "\n"
    phone.sh(f"am force-stop {PKG}; mkdir -p {APP}/bench/profiles {APP}/bench/UserMODs {APP}/Logs")
    with tempfile.TemporaryDirectory() as tmp:
        pack = Path(tmp) / "Bench.h5u"
        subprocess.run([sys.executable, HERE / "make_map.py", args.game / "data/data.pak", pack,
                        *(f"{name}:{seconds * rate(name, args)}" for name, seconds in args.hold.items())], check=True)
        phone.push(pack, "bench/UserMODs/Bench.h5u")
    phone.push(config, "bench/profiles/autoexec.cfg")
    phone.push(json.dumps(settings(args), indent=1), "bench/mod-settings.json")
    had = phone.sh(f"ls {APP}/switches.txt 2>/dev/null").strip()
    old = phone.sh(f"cat {APP}/switches.txt") if had else ""
    phone.push("\n".join(SWITCHES + args.switch) + "\n", "switches.txt")
    try:
        report(args, *play(phone, args))
    finally:
        if had:
            phone.push(old, "switches.txt")
        else:
            phone.sh(f"rm {APP}/switches.txt")
        if not args.stay:
            phone.sh(f"am force-stop {PKG}")


main()
