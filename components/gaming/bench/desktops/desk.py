#!/usr/bin/env python3
"""Counters for run-desktops.sh: one sampler and one summary. Standard library only.

desk.py sample OUT ROOTS_FILE SECONDS [LOG LAUNCH_PID HOT_C]
    One TSV row per second. With LAUNCH_PID it runs until that process is gone
    (SECONDS is then a safety limit) and, at HOT_C, sends SIGTERM to that
    process group only, which run-desktops.sh started itself with setsid.
desk.py summarise SETUP IDLE_TSV RUN_TSV GAME_LOG FRAMES
    One line of key=value fields for that setup.

DESK_ROOT prefixes every /proc and /sys path (offline tests use a fixture tree).
TEMP_SOURCE picks the temperature, as run-desktops.sh reads it: thermal:ZONE (the default,
thermal:thermal_zone0), hwmon:NAME[:INPUT] (INPUT defaults to temp1_input) or a file path.
"""
import glob
import os
import signal
import sys
import time

ROOT = os.environ.get("DESK_ROOT", "")
COLUMNS = ("t_ms", "temp_mC", "memavail_kB", "memfree_kB", "cmafree_kB", "gpu_runtime_ns",
           "gpu_timestamp_ns", "sys_busy", "sys_total", "desk_ticks", "game_ticks", "done", "hot")
BENCH = "NATIVE_BATTLE_BENCH window"
LOADED = "NATIVE_BENCH_LOADED"


def slurp(path):
    with open(path, errors="replace") as f:
        return f.read()


def read(path):
    return slurp(ROOT + path)


def temp_path():
    """The millidegree file TEMP_SOURCE names, without DESK_ROOT."""
    src = os.environ.get("TEMP_SOURCE") or "thermal:thermal_zone0"
    kind, _, rest = src.partition(":")
    if kind == "thermal":
        return f"/sys/class/thermal/{rest}/temp"
    if kind == "hwmon":
        name, _, inp = rest.partition(":")
        for d in sorted(glob.glob(ROOT + "/sys/class/hwmon/hwmon*")):
            try:
                if slurp(d + "/name").strip() == name:
                    return d[len(ROOT):] + "/" + (inp or "temp1_input")
            except OSError:
                pass
        raise FileNotFoundError(f"TEMP_SOURCE={src}: no hwmon named {name}")
    return src


def meminfo():
    out = {}
    for line in read("/proc/meminfo").splitlines():
        key, _, rest = line.partition(":")
        out[key] = int(rest.split()[0])
    return out


def gpu_render():
    """(runtime, timestamp) of the V3D render queue; None when absent or ambiguous."""
    rows = []
    for path in sorted(glob.glob(ROOT + "/sys/class/drm/card*/device/gpu_stats")):
        with open(path) as f:
            for line in f:
                part = line.split()
                if part and part[0] == "render":
                    rows.append((int(part[3]), int(part[1])))
    return rows[0] if len(rows) == 1 else None


def cpu_total():
    """Whole-system busy and total ticks: first eight /proc/stat columns, less idle and iowait."""
    part = [int(x) for x in read("/proc/stat").splitlines()[0].split()[1:9]]
    return sum(part) - part[3] - part[4], sum(part)


def processes():
    """pid -> (ppid, comm, utime+stime) for every visible process."""
    table = {}
    for name in os.listdir(ROOT + "/proc"):
        if not name.isdigit():
            continue
        try:
            stat = read(f"/proc/{name}/stat")
        except OSError:
            continue
        comm = stat[stat.index("(") + 1:stat.rindex(")")]
        rest = stat[stat.rindex(")") + 2:].split()
        table[int(name)] = (int(rest[1]), comm, int(rest[11]) + int(rest[12]))
    return table


def descendants(table, roots):
    children = {}
    for pid, (ppid, _, _) in table.items():
        children.setdefault(ppid, []).append(pid)
    seen, todo = set(), [r for r in roots if r in table]
    while todo:
        pid = todo.pop()
        if pid not in seen:
            seen.add(pid)
            todo.extend(children.get(pid, ()))
    return seen


def game_pid(table, launch, roots=()):
    """The outermost godot process the launch started. Gaming Mode starts the game in its own
    unit, not below the launcher, so the setup's roots are searched when the launch has none."""
    return outer_godot(table, [launch]) or outer_godot(table, roots)


def outer_godot(table, roots):
    for pid in sorted(descendants(table, roots)):
        ppid, comm, _ = table[pid]
        if comm.startswith("godot") and not (ppid in table and table[ppid][1].startswith("godot")):
            return pid
    return 0


def roots_from(path):
    try:
        return [int(x) for x in slurp(path).split() if x.isdigit() and int(x) > 1]
    except OSError:
        return []


def sample_once(roots, launch, log):
    table = processes()
    mem = meminfo()
    gpu = gpu_render() or ("NA", "NA")
    busy, total = cpu_total()
    gp = game_pid(table, launch, roots) if launch else 0
    game = descendants(table, [gp]) if gp else set()
    desk = (descendants(table, roots) | (descendants(table, [launch]) if launch else set())) - game
    done = 0
    if log:
        try:
            done = int(BENCH in slurp(log))
        except OSError:
            pass
    return [time.monotonic_ns() // 1000000, int(read(temp_path()).strip()),
            mem.get("MemAvailable", 0), mem.get("MemFree", 0), mem.get("CmaFree", "NA"), gpu[0], gpu[1],
            busy, total, sum(table[p][2] for p in desk), sum(table[p][2] for p in game), done]


def alive(pid):
    """Running, not merely a zombie waiting for its parent."""
    try:
        stat = read(f"/proc/{pid}/stat")
    except OSError:
        return False
    return stat[stat.rindex(")") + 2:].split()[0] != "Z"


def sample(out, roots_file, seconds, log="", launch=0, hot_c=80, interval=1.0):
    launch, hot_c = int(launch), int(hot_c)
    end = time.monotonic() + float(seconds)
    hot = 0
    with open(out, "w") as f:
        f.write("\t".join(COLUMNS) + "\n")
        while True:
            row = sample_once(roots_from(roots_file), launch, log)
            if launch and row[1] >= hot_c * 1000 and not hot:
                hot = 1
                try:
                    if os.getpgid(launch) == launch:   # only the group run-desktops.sh made
                        os.killpg(launch, signal.SIGTERM)
                except OSError:
                    pass
            f.write("\t".join(str(x) for x in row + [hot]) + "\n")
            f.flush()
            if launch and not alive(launch):
                break
            if time.monotonic() >= end:
                break
            time.sleep(interval)


def rows(path):
    try:
        lines = slurp(path).splitlines()
    except OSError:
        return []
    head = lines[0].split("\t") if lines else []
    return [dict(zip(head, line.split("\t"))) for line in lines[1:] if line]


def num(row, key):
    v = row.get(key, "NA")
    return None if v in ("NA", "") else int(v)


def rates(a, b, clk):
    """Deltas between two samples: GPU render busy %, desktop CPU % of one core, game CPU %, system CPU % of all cores."""
    sec = (int(b["t_ms"]) - int(a["t_ms"])) / 1000.0
    out = {}
    g0, g1, s0, s1 = num(a, "gpu_runtime_ns"), num(b, "gpu_runtime_ns"), num(a, "gpu_timestamp_ns"), num(b, "gpu_timestamp_ns")
    out["gpu_busy_pct"] = f"{100.0 * (g1 - g0) / (s1 - s0):.0f}" if None not in (g0, g1, s0, s1) and s1 > s0 else "NA"
    if sec > 0:
        out["desk_cpu_pct"] = f"{100.0 * (int(b['desk_ticks']) - int(a['desk_ticks'])) / clk / sec:.0f}"
        out["game_cpu_pct"] = f"{100.0 * (int(b['game_ticks']) - int(a['game_ticks'])) / clk / sec:.0f}"
    else:
        out["desk_cpu_pct"] = out["game_cpu_pct"] = "NA"
    dt = int(b["sys_total"]) - int(a["sys_total"])
    out["sys_cpu_pct"] = f"{100.0 * (int(b['sys_busy']) - int(a['sys_busy'])) / dt:.0f}" if dt > 0 else "NA"
    return out


def bench_fields(log):
    try:
        text = slurp(log)
    except OSError:
        return {}
    for line in text.splitlines():
        if line.startswith(BENCH):
            return dict(part.split("=", 1) for part in line[len("NATIVE_BATTLE_BENCH "):].split() if "=" in part)
    return {}


def summarise(setup, idle_tsv, run_tsv, log, frames, clk=None):
    clk = clk or os.sysconf("SC_CLK_TCK")
    out = {"setup": setup}
    bench = bench_fields(log)
    for key in ("median_ms", "p95_ms", "p99_ms", "mean_ms", "units", "draw_calls", "hash"):
        out[key] = bench.get(key, "NA")
    run = rows(run_tsv)
    out["hot"] = "1" if any(r.get("hot") == "1" for r in run) else "0"
    if run:
        out["max_C"] = f"{max(int(r['temp_mC']) for r in run) / 1000:.1f}"
        out["memavail_min_MB"] = str(min(int(r["memavail_kB"]) for r in run) // 1024)
        cma = [int(r["cmafree_kB"]) for r in run if r["cmafree_kB"] != "NA"]
        out["cmafree_min_kB"] = str(min(cma)) if cma else "NA"
    # measured window: the frames' own time, ending at the first sample that sees the result line
    window = []
    if bench and run:
        done_at = next((i for i, r in enumerate(run) if r["done"] == "1"), None)
        if done_at is not None:
            end = int(run[done_at]["t_ms"])
            span = int(frames) * float(bench.get("mean_ms", "0")) + 1000
            window = [r for r in run[:done_at + 1] if int(r["t_ms"]) >= end - span]
    out["window_samples"] = str(len(window))
    shot = os.environ.get("DESK_SHOT_MS", "")
    out["shot_in_window"] = ("yes" if window and int(window[0]["t_ms"]) - 1000 <= int(shot) <= int(window[-1]["t_ms"])
                             else "no") if shot.isdigit() and window else "NA"
    measured = rates(window[0], window[-1], clk) if len(window) >= 2 else {}
    for key in ("gpu_busy_pct", "desk_cpu_pct", "game_cpu_pct", "sys_cpu_pct"):
        out[key] = measured.get(key, "NA")
    idle = rows(idle_tsv)
    quiet = rates(idle[0], idle[-1], clk) if len(idle) >= 2 else {}
    for key in ("gpu_busy_pct", "desk_cpu_pct", "sys_cpu_pct"):
        out["idle_" + key] = quiet.get(key, "NA")
    if idle:
        out["idle_memavail_MB"] = str(sum(int(r["memavail_kB"]) for r in idle) // len(idle) // 1024)
        cma = [int(r["cmafree_kB"]) for r in idle if r["cmafree_kB"] != "NA"]
        out["idle_cmafree_kB"] = str(sum(cma) // len(cma)) if cma else "NA"
    return " ".join(f"{k}={v}" for k, v in out.items())


def main(argv):
    if len(argv) >= 4 and argv[1] == "sample":
        sample(*argv[2:8])
    elif len(argv) == 7 and argv[1] == "summarise":
        print(summarise(*argv[2:7]))
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
