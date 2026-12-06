"""Real-process check of the game's replay exit codes (and ufc-watch --wait) on this OS.

    python tools/replay_exit_check.py --game PATH/TO/UFC_Championship --trace GOOD.ufctrace --work DIR

Contract: 0 verified, 2 trace load failure, 3 state-hash mismatch, 4 closed before the replay finished,
and 0 for an ordinary game session closed normally. Interruptions use a normal window close request
(tools/window_close.py), never a kill. Every process has a timeout; a process that has to be killed
is reported as a failure, not as an interruption. Prints a JSON report; exit code 0 if all checks pass.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from window_close import request_close  # noqa: E402


def run(cmd, *, timeout, close_after=None, cwd=None):
    """Start ``cmd``; optionally send a window close request after ``close_after`` seconds."""
    start = time.monotonic()
    proc = subprocess.Popen(cmd, cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    windows = None
    try:
        if close_after is not None:
            deadline = start + close_after
            while time.monotonic() < deadline and proc.poll() is None:
                time.sleep(0.1)
            if proc.poll() is None:
                pid = proc.pid
                # ufc-watch starts the game as a child; close the game's window, not the launcher
                for _ in range(50):
                    windows = request_close(pid) or _close_child(pid)
                    if windows: break
                    time.sleep(0.2)
        code = proc.wait(timeout=max(1.0, timeout - (time.monotonic() - start)))
        return {"code": code, "killed": False, "windows_closed": windows, "seconds": round(time.monotonic() - start, 2)}
    except subprocess.TimeoutExpired:
        proc.kill(); proc.wait(timeout=10)
        return {"code": None, "killed": True, "windows_closed": windows, "seconds": round(time.monotonic() - start, 2)}


def _windows_children(parent_pid: int) -> list[int]:
    import ctypes
    from ctypes import wintypes

    class PROCESSENTRY32W(ctypes.Structure):
        _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD), ("th32ProcessID", wintypes.DWORD),
                    ("th32DefaultHeapID", ctypes.c_size_t), ("th32ModuleID", wintypes.DWORD), ("cntThreads", wintypes.DWORD),
                    ("th32ParentProcessID", wintypes.DWORD), ("pcPriClassBase", ctypes.c_long), ("dwFlags", wintypes.DWORD),
                    ("szExeFile", ctypes.c_wchar * 260)]
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    snap = k32.CreateToolhelp32Snapshot(0x00000002, 0)          # TH32CS_SNAPPROCESS
    entry = PROCESSENTRY32W(); entry.dwSize = ctypes.sizeof(PROCESSENTRY32W)
    pids = []
    ok = k32.Process32FirstW(snap, ctypes.byref(entry))
    while ok:
        if entry.th32ParentProcessID == parent_pid: pids.append(entry.th32ProcessID)
        ok = k32.Process32NextW(snap, ctypes.byref(entry))
    k32.CloseHandle(snap)
    return pids


def _children(pid: int) -> list[int]:
    if sys.platform == "win32":
        return _windows_children(pid)
    try:
        return [int(p) for p in Path(f"/proc/{pid}/task/{pid}/children").read_text().split()]
    except OSError:
        return []


def _close_child(parent_pid: int) -> int:
    """Close windows of descendants (ufc-watch -> game; on Windows a venv python.exe is itself a
    launcher, so the game can be a grandchild)."""
    total, queue, seen = 0, [parent_pid], set()
    while queue:
        pid = queue.pop()
        if pid in seen: continue
        seen.add(pid)
        for child in _children(pid):
            total += request_close(child)
            queue.append(child)
    return total


def main(argv=None) -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--game", required=True); p.add_argument("--trace", required=True); p.add_argument("--work", required=True)
    p.add_argument("--timeout", type=float, default=240.0)
    a = p.parse_args(argv)
    game = str(Path(a.game).resolve()); good = Path(a.trace).resolve(); work = Path(a.work).resolve()
    work.mkdir(parents=True, exist_ok=True)
    data = good.read_bytes().replace(b"\r\n", b"\n")
    lines = data.split(b"\n")
    sep = lines.index(b"---")
    row = lines[sep + 20].split(b" ")
    row[-1] = b"%x" % (int(row[-1], 16) ^ 1)                     # one wrong state hash at step 19
    mismatch = work / "mismatch.ufctrace"
    mismatch.write_bytes(b"\n".join(lines[:sep + 20] + [b" ".join(row)] + lines[sep + 21:]))
    garbled = work / "garbled.ufctrace"; garbled.write_bytes(b"UFCTRACE 1\nnot a trace\n")
    cwd = str(Path(game).parent)
    watch = [sys.executable, "-m", "ufc_env.watch"]
    checks = {
        "verified": (run([game, "--replay", str(good), "--replay-exit", "--replay-speed", "8"], timeout=a.timeout, cwd=cwd), 0),
        "load_failure": (run([game, "--replay", str(garbled), "--replay-exit"], timeout=a.timeout, cwd=cwd), 2),
        "mismatch": (run([game, "--replay", str(mismatch), "--replay-exit"], timeout=a.timeout, cwd=cwd), 3),
        "window_closed_mid_replay": (run([game, "--replay", str(good), "--replay-exit", "--replay-speed", "0.25"],
                                         timeout=a.timeout, close_after=8.0, cwd=cwd), 4),
        "ordinary_session_closed": (run([game], timeout=a.timeout, close_after=8.0, cwd=cwd), 0),
        "ufc_watch_wait_verified": (run(watch + [str(good), "--game", game, "--wait", "--speed", "8"], timeout=a.timeout), 0),
        "ufc_watch_wait_load_failure": (run(watch + [str(garbled), "--game", game, "--wait"], timeout=a.timeout), 2),
        "ufc_watch_wait_mismatch": (run(watch + [str(mismatch), "--game", game, "--wait"], timeout=a.timeout), 3),
        "ufc_watch_wait_window_closed": (run(watch + [str(good), "--game", game, "--wait", "--speed", "0.25"],
                                             timeout=a.timeout, close_after=8.0), 4),
    }
    report = {"platform": platform.platform(), "python": platform.python_version(), "display": os.environ.get("DISPLAY"),
              "checks": {}}
    ok = True
    for name, (result, expected) in checks.items():
        passed = result["code"] == expected and not result["killed"]
        if expected == 4 or name == "ordinary_session_closed":
            passed = passed and bool(result["windows_closed"])     # the close request reached a real window
        report["checks"][name] = {**result, "expected": expected, "passed": passed}
        ok &= passed
    report["all_passed"] = ok
    print(json.dumps(report, indent=1))
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
