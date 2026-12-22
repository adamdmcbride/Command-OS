#!/usr/bin/env python3
"""Offline tests for desk.py on a fixture /proc and /sys tree: python3 -I test_desk.py"""
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import desk  # noqa: E402


def stat(pid, comm, ppid, utime, stime):
    # fields after the comm: state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime
    return f"{pid} ({comm}) S {ppid} {pid} {pid} 0 -1 0 0 0 0 0 {utime} {stime} 0 0 20 0 1 0 100\n"


class Fixture:
    def __init__(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = self.dir.name
        self.put("/proc/meminfo", "MemTotal: 16264088 kB\nMemFree: 9000000 kB\nMemAvailable: 14000000 kB\nCmaTotal: 65536 kB\nCmaFree: 30000 kB\n")
        self.put("/proc/stat", "cpu  100 0 50 800 10 5 5 0 0 0\ncpu0 1 1 1 1\n")
        self.put("/sys/class/thermal/thermal_zone0/temp", "55000\n")
        self.gpu(1000, 500)
        os.makedirs(self.root + "/proc/self", exist_ok=True)

    def put(self, path, text):
        os.makedirs(os.path.dirname(self.root + path), exist_ok=True)
        with open(self.root + path, "w") as f:
            f.write(text)

    def gpu(self, timestamp, runtime):
        self.put("/sys/class/drm/card1/device/gpu_stats",
                 f"queue\ttimestamp\tjobs\truntime\nbin\t{timestamp}\t1\t7\nrender\t{timestamp}\t2\t{runtime}\n")

    def proc(self, pid, comm, ppid, utime=0, stime=0):
        self.put(f"/proc/{pid}/stat", stat(pid, comm, ppid, utime, stime))


class Desk(unittest.TestCase):
    def setUp(self):
        self.fx = Fixture()
        os.environ["DESK_ROOT"] = self.fx.root
        desk.ROOT = self.fx.root
        fx = self.fx
        fx.proc(1, "systemd", 0)
        fx.proc(100, "dbus-run-session", 1, 1, 1)       # KDE console main process
        fx.proc(101, "kwin_wayland", 100, 300, 200)
        fx.proc(102, "Xwayland", 101, 40, 10)
        fx.proc(103, "plasmashell", 101, 20, 5)
        fx.proc(200, "timeout", 1, 0, 0)                # launch, session leader
        fx.proc(201, "bwrap", 200, 0, 0)
        fx.proc(202, "gamescope", 201, 70, 30)
        fx.proc(203, "Xwayland", 202, 5, 5)
        fx.proc(204, "godot-clock3", 202, 900, 100)
        fx.proc(205, "godot-clock3", 204, 10, 0)        # a helper of the game
        fx.proc(300, "kwin_wayland", 1, 999, 999)       # someone else's compositor (not counted)
        fx.proc(301, "weird) (name", 1, 1, 1)

    def tearDown(self):
        self.fx.dir.cleanup()

    def test_process_table_reads_odd_names(self):
        table = desk.processes()
        self.assertEqual(table[301][1], "weird) (name")
        self.assertEqual(table[101], (100, "kwin_wayland", 500))

    def test_desktop_and_game_split(self):
        table = desk.processes()
        self.assertEqual(desk.game_pid(table, 200), 204)
        game = desk.descendants(table, [204])
        self.assertEqual(game, {204, 205})
        desktop = (desk.descendants(table, [100]) | desk.descendants(table, [200])) - game
        self.assertEqual(desktop, {100, 101, 102, 103, 200, 201, 202, 203})
        self.assertNotIn(300, desktop)

    def test_gaming_mode_game_found_under_its_unit(self):
        # command-play (400) asks systemd for the Gaming Mode unit (500); the game runs there
        fx = self.fx
        fx.proc(400, "command-play", 1, 1, 0)
        fx.proc(500, "command-gaming-", 1, 1, 0)
        fx.proc(501, "gamescope", 500, 60, 20)
        fx.proc(502, "godot-clock3", 501, 800, 50)
        table = desk.processes()
        self.assertEqual(desk.game_pid(table, 400), 0)
        self.assertEqual(desk.game_pid(table, 400, [100, 500]), 502)
        self.assertEqual(desk.game_pid(table, 200, [100, 500]), 204)   # the launch's own game wins

    def test_sample_row(self):
        roots = self.fx.root + "/roots"
        with open(roots, "w") as f:
            f.write("100\n")
        out = self.fx.root + "/s.tsv"
        desk.sample(out, roots, 0, "", 0, 80, 0.01)
        row = desk.rows(out)[0]
        self.assertEqual(row["cmafree_kB"], "30000")
        self.assertEqual(row["gpu_runtime_ns"], "500")
        self.assertEqual(row["desk_ticks"], str(2 + 500 + 50 + 25))
        self.assertEqual(row["game_ticks"], "0")
        self.assertEqual((row["sys_busy"], row["sys_total"]), ("160", "970"))

    def test_hot_stops_only_its_own_group(self):
        child = subprocess.Popen(["sleep", "30"], start_new_session=True)
        try:
            self.fx.proc(child.pid, "timeout", 1)
            self.fx.put("/sys/class/thermal/thermal_zone0/temp", "81000\n")
            out = self.fx.root + "/hot.tsv"
            desk.sample(out, self.fx.root + "/none", 0.3, "", child.pid, 80, 0.05)
            self.assertEqual(child.wait(timeout=5), -15)
            self.assertTrue(all(r["hot"] == "1" for r in desk.rows(out)))
        finally:
            if child.poll() is None:
                child.kill()

    def test_hot_ignores_a_process_outside_its_group(self):
        child = subprocess.Popen(["sleep", "30"])          # same group as the test: never signalled
        try:
            self.fx.proc(child.pid, "timeout", 1)
            self.fx.put("/sys/class/thermal/thermal_zone0/temp", "81000\n")
            desk.sample(self.fx.root + "/x.tsv", self.fx.root + "/none", 0.1, "", child.pid, 80, 0.05)
            self.assertIsNone(child.poll())
        finally:
            child.kill()
            child.wait()

    def test_zombie_counts_as_gone(self):
        self.fx.proc(400, "timeout", 1)
        self.assertTrue(desk.alive(400))
        self.fx.put("/proc/400/stat", "400 (timeout) Z 1 400 400 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 100\n")
        self.assertFalse(desk.alive(400))
        self.assertFalse(desk.alive(401))

    def test_gpu_absent_or_ambiguous(self):
        os.remove(self.fx.root + "/sys/class/drm/card1/device/gpu_stats")
        self.assertIsNone(desk.gpu_render())
        self.fx.gpu(1, 1)
        self.fx.put("/sys/class/drm/card2/device/gpu_stats", "render\t1\t1\t1\n")
        self.assertIsNone(desk.gpu_render())

    def test_summary(self):
        head = "\t".join(desk.COLUMNS) + "\n"

        def tsv(name, samples):
            path = self.fx.root + "/" + name
            with open(path, "w") as f:
                f.write(head + "".join("\t".join(str(x) for x in s) + "\n" for s in samples))
            return path
        # t_ms temp memavail memfree cma gpu_rt gpu_ts busy total desk game done hot
        idle = tsv("idle.tsv", [(0, 50000, 14000 * 1024, 0, 30000, 0, 0, 0, 0, 0, 0, 0, 0),
                                (10000, 51000, 14000 * 1024, 0, 31000, 1 * 10**9, 1 * 10**10, 40, 400, 100, 0, 0, 0)])
        run = tsv("run.tsv", [
            (0, 52000, 13000 * 1024, 0, 20000, 0, 0, 0, 0, 0, 0, 0, 0),             # loading, outside the window
            (20000, 60000, 12000 * 1024, 0, 9000, 0, 0, 1000, 4000, 500, 1000, 0, 0),
            (25000, 66000, 12500 * 1024, 0, 1800, 4 * 10**9, 5 * 10**9, 3000, 6000, 800, 1400, 0, 0),
            (30000, 71500, 12600 * 1024, 0, 2000, 8 * 10**9, 10 * 10**9, 5000, 8000, 1100, 1800, 1, 0),
            (31000, 64000, 13000 * 1024, 0, 25000, 8 * 10**9, 11 * 10**9, 5000, 8100, 1110, 1800, 1, 0)])
        log = self.fx.root + "/game.log"
        with open(log, "w") as f:
            f.write("NATIVE_BENCH_LOADED client=deck\nNATIVE_BATTLE_BENCH window=(1920, 1080) units=120 replaced=0 frames=1..2 "
                    "mean_ms=35.00 median_ms=33.10 p95_ms=48.20 p99_ms=60.00 max_ms=70.0 draw_calls=900 hash=abc123 listener_ms=1\n")
        os.environ["DESK_SHOT_MS"] = "5000"
        line = desk.summarise("kde", idle, run, log, 300, clk=100)
        os.environ["DESK_SHOT_MS"] = "21000"
        self.assertIn("shot_in_window=yes", desk.summarise("kde", idle, run, log, 300, clk=100))
        del os.environ["DESK_SHOT_MS"]
        got = dict(part.split("=", 1) for part in line.split())
        self.assertEqual((got["median_ms"], got["p95_ms"], got["hash"]), ("33.10", "48.20", "abc123"))
        # window: 300 * 35 ms + 1 s = 11.5 s ending at t=30 s -> samples at 20, 25 and 30 s
        self.assertEqual((got["window_samples"], got["shot_in_window"]), ("3", "no"))
        self.assertEqual(got["gpu_busy_pct"], "80")
        self.assertEqual(got["desk_cpu_pct"], "60")      # 600 ticks / 100 Hz / 10 s
        self.assertEqual(got["game_cpu_pct"], "80")
        self.assertEqual(got["sys_cpu_pct"], "100")
        self.assertEqual((got["max_C"], got["cmafree_min_kB"], got["memavail_min_MB"]), ("71.5", "1800", "12000"))
        self.assertEqual((got["idle_gpu_busy_pct"], got["idle_desk_cpu_pct"], got["idle_sys_cpu_pct"]), ("10", "10", "10"))
        self.assertEqual((got["idle_memavail_MB"], got["idle_cmafree_kB"], got["hot"]), ("14000", "30500", "0"))

    def test_summary_without_result(self):
        line = desk.summarise("omarchy", "/nonexistent", "/nonexistent", "/nonexistent", 300, clk=100)
        self.assertIn("median_ms=NA", line)
        self.assertIn("window_samples=0", line)


class MacTemperature(unittest.TestCase):
    """TEMP_SOURCE as the MacBookPro11,1 settings give it: coretemp's package sensor, no V3D, no CMA."""
    def setUp(self):
        self.fx = Fixture()
        desk.ROOT = self.fx.root
        self.saved = os.environ.get("TEMP_SOURCE")
        fx = self.fx
        fx.put("/sys/class/thermal/thermal_zone0/temp", "99000\n")      # acpitz: must not be read
        fx.put("/sys/class/hwmon/hwmon0/name", "acpitz\n")
        fx.put("/sys/class/hwmon/hwmon0/temp1_input", "99000\n")
        fx.put("/sys/class/hwmon/hwmon2/name", "applesmc\n")
        fx.put("/sys/class/hwmon/hwmon2/temp1_input", "98000\n")
        fx.put("/sys/class/hwmon/hwmon3/name", "coretemp\n")
        fx.put("/sys/class/hwmon/hwmon3/temp1_input", "47000\n")
        fx.put("/sys/class/hwmon/hwmon3/temp2_input", "45000\n")
        os.remove(fx.root + "/sys/class/drm/card1/device/gpu_stats")    # i915 has no gpu_stats
        fx.put("/proc/meminfo", "MemTotal: 16264088 kB\nMemFree: 9000000 kB\nMemAvailable: 14000000 kB\n")
        fx.proc(1, "systemd", 0)

    def tearDown(self):
        if self.saved is None:
            os.environ.pop("TEMP_SOURCE", None)
        else:
            os.environ["TEMP_SOURCE"] = self.saved
        self.fx.dir.cleanup()

    def test_sources(self):
        os.environ.pop("TEMP_SOURCE", None)
        self.assertEqual(desk.temp_path(), "/sys/class/thermal/thermal_zone0/temp")      # the Pi's default
        os.environ["TEMP_SOURCE"] = "hwmon:coretemp:temp1_input"
        self.assertEqual(desk.temp_path(), "/sys/class/hwmon/hwmon3/temp1_input")
        os.environ["TEMP_SOURCE"] = "hwmon:coretemp"
        self.assertEqual(desk.temp_path(), "/sys/class/hwmon/hwmon3/temp1_input")
        os.environ["TEMP_SOURCE"] = "/sys/class/hwmon/hwmon3/temp2_input"
        self.assertEqual(desk.temp_path(), "/sys/class/hwmon/hwmon3/temp2_input")
        os.environ["TEMP_SOURCE"] = "hwmon:k10temp"
        self.assertRaises(FileNotFoundError, desk.temp_path)

    def test_sample_row(self):
        os.environ["TEMP_SOURCE"] = "hwmon:coretemp:temp1_input"
        out = self.fx.root + "/s.tsv"
        desk.sample(out, self.fx.root + "/none", 0, "", 0, 95, 0.01)
        row = desk.rows(out)[0]
        self.assertEqual((row["temp_mC"], row["cmafree_kB"], row["gpu_runtime_ns"]), ("47000", "NA", "NA"))

    def test_hot_uses_the_source(self):
        os.environ["TEMP_SOURCE"] = "hwmon:coretemp:temp1_input"
        child = subprocess.Popen(["sleep", "30"], start_new_session=True)
        try:
            self.fx.proc(child.pid, "timeout", 1)
            desk.sample(self.fx.root + "/a.tsv", self.fx.root + "/none", 0.2, "", child.pid, 95, 0.05)
            self.assertIsNone(child.poll())                                   # 47 C: the game keeps running
            self.fx.put("/sys/class/hwmon/hwmon3/temp1_input", "96000\n")
            desk.sample(self.fx.root + "/b.tsv", self.fx.root + "/none", 0.3, "", child.pid, 95, 0.05)
            self.assertEqual(child.wait(timeout=5), -15)
        finally:
            if child.poll() is None:
                child.kill()


if __name__ == "__main__":
    unittest.main()
