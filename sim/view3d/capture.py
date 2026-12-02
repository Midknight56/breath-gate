"""Record a patient clip on a private Windows desktop."""

import argparse
from contextlib import contextmanager
import csv
import ctypes
from ctypes import wintypes
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import time
from uuid import uuid4

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
GODOT = (
    Path.home() / "AppData/Local/Microsoft/WinGet/Packages"
    / "GodotEngine.GodotEngine_Microsoft.Winget.Source_8wekyb3d8bbwe"
    / "Godot_v4.7.2-stable_win64.exe"
)
WIDTH, HEIGHT = 960, 540
SAMPLE_INTERVAL = 0.2


class StartupInfo(ctypes.Structure):
    _fields_ = [
        ("cb", wintypes.DWORD),
        ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR),
        ("lpTitle", wintypes.LPWSTR), ("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD),
        ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD),
        ("dwXCountChars", wintypes.DWORD), ("dwYCountChars", wintypes.DWORD),
        ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
        ("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD),
        ("lpReserved2", ctypes.c_void_p), ("hStdInput", wintypes.HANDLE),
        ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE),
    ]


class ProcessInfo(ctypes.Structure):
    _fields_ = [
        ("process", wintypes.HANDLE), ("thread", wintypes.HANDLE),
        ("pid", wintypes.DWORD), ("tid", wintypes.DWORD),
    ]


def make_steps(run_dir):
    binary = (run_dir / "film_steps").relative_to(ROOT).as_posix()
    command = (
        "gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude -Isim/headless "
        "sim/view3d/film_steps.c sim/headless/patient.c -lm -o "
        f"{shlex.quote(binary)} && ./{shlex.quote(binary)}"
    )
    with (run_dir / "steps.csv").open("wb") as output:
        subprocess.run([
            "wsl.exe", "-d", "Ubuntu-24.04", "--", "bash", "-lc", command,
        ], cwd=ROOT, stdout=output, check=True)


class DesktopSurvey:
    def __init__(self):
        self.user = ctypes.WinDLL("user32", use_last_error=True)
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        # Compare window and monitor coordinates in physical pixels.
        self.user.SetProcessDpiAwarenessContext.argtypes = [ctypes.c_void_p]
        if not self.user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4)):
            raise ctypes.WinError(ctypes.get_last_error())
        self.user.CreateDesktopW.argtypes = [
            wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD,
            wintypes.DWORD, ctypes.c_void_p,
        ]
        self.user.CreateDesktopW.restype = wintypes.HANDLE
        self.user.CloseDesktop.argtypes = [wintypes.HANDLE]
        self.user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
        self.user.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
        self.user.IsWindowVisible.argtypes = [wintypes.HWND]
        self.enum_window = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        self.user.EnumDesktopWindows.argtypes = [wintypes.HANDLE, self.enum_window, wintypes.LPARAM]
        self.user.EnumWindows.argtypes = [self.enum_window, wintypes.LPARAM]
        enum_monitor = ctypes.WINFUNCTYPE(
            wintypes.BOOL, wintypes.HANDLE, wintypes.HDC,
            ctypes.POINTER(wintypes.RECT), wintypes.LPARAM,
        )
        self.user.EnumDisplayMonitors.argtypes = [
            wintypes.HDC, ctypes.POINTER(wintypes.RECT), enum_monitor, wintypes.LPARAM,
        ]
        self.kernel.CreateProcessW.argtypes = [
            wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p,
            wintypes.BOOL, wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR,
            ctypes.POINTER(StartupInfo), ctypes.POINTER(ProcessInfo),
        ]
        self.kernel.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
        self.kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
        self.kernel.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
        self.kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        self.monitors = []

        @enum_monitor
        def read_monitor(handle, dc, rect, parameter):
            box = rect.contents
            self.monitors.append((box.left, box.top, box.right, box.bottom))
            return True

        if not self.user.EnumDisplayMonitors(None, None, read_monitor, 0) or not self.monitors:
            raise OSError("could not read monitor bounds")

    @contextmanager
    def private_process(self, args, cwd):
        name = f"BreathGate_{uuid4().hex}"
        # The new desktop has no user input. The launcher never switches to it.
        access = 0x0001 | 0x0002 | 0x0040 | 0x0080  # Read, create, enumerate, write.
        desktop = self.user.CreateDesktopW(name, None, None, 0, access, None)
        if not desktop:
            raise ctypes.WinError(ctypes.get_last_error())
        info = ProcessInfo()
        try:
            startup = StartupInfo(cb=ctypes.sizeof(StartupInfo), lpDesktop=name)
            command = ctypes.create_unicode_buffer(subprocess.list2cmdline(args))
            if not self.kernel.CreateProcessW(
                args[0], command, None, None, False, subprocess.CREATE_NO_WINDOW,
                None, str(cwd), ctypes.byref(startup), ctypes.byref(info),
            ):
                raise ctypes.WinError(ctypes.get_last_error())
            self.kernel.CloseHandle(info.thread)
            try:
                yield desktop, info
            finally:
                if self.kernel.WaitForSingleObject(info.process, 0) != 0:
                    self.kernel.TerminateProcess(info.process, 1)
                    self.kernel.WaitForSingleObject(info.process, 5000)
                self.kernel.CloseHandle(info.process)
        finally:
            self.user.CloseDesktop(desktop)

    def windows(self, pid, desktop=None):
        found = []

        @self.enum_window
        def read_window(handle, parameter):
            owner = wintypes.DWORD()
            self.user.GetWindowThreadProcessId(handle, ctypes.byref(owner))
            if owner.value == pid and self.user.IsWindowVisible(handle):
                rect = wintypes.RECT()
                if self.user.GetWindowRect(handle, ctypes.byref(rect)):
                    found.append((handle, rect.left, rect.top, rect.right, rect.bottom))
            return True

        # An empty private desktop can return false without setting an error.
        ctypes.set_last_error(0)
        success = (
            self.user.EnumWindows(read_window, 0) if desktop is None
            else self.user.EnumDesktopWindows(desktop, read_window, 0)
        )
        if not success and ctypes.get_last_error():
            raise ctypes.WinError(ctypes.get_last_error())
        return found

    def sample(self, writer, seconds, pid, desktop):
        interactive = self.windows(pid)
        if interactive:
            raise RuntimeError(f"capture appeared on the user's desktop: {interactive}")
        startup_windows = 0
        found = []
        for handle, left, top, right, bottom in self.windows(pid, desktop):
            # On the private desktop the one pixel startup window can never be seen.
            if right - left <= 1 and bottom - top <= 1:
                startup_windows += 1
                continue
            intersects = any(
                left < mx2 and right > mx1 and top < my2 and bottom > my1
                for mx1, my1, mx2, my2 in self.monitors
            )
            found.append([f"{seconds:.3f}", hex(handle), left, top, right, bottom, int(intersects)])
            if intersects or (right >= -2048 and left <= 2048):
                writer.writerow(found[-1] + [0, startup_windows])
                raise RuntimeError("full size capture window intersected the monitor bounds")
        for row in found or [[f"{seconds:.3f}", "", "", "", "", "", ""]]:
            writer.writerow(row + [0, startup_windows])
        return bool(found)


def record(run_dir, godot, frame_count):
    for name in ("project.godot", "patient.tscn", "patient.gd"):
        shutil.copyfile(HERE / name, run_dir / name)
    (run_dir / "override.cfg").write_text(
        "[display]\nwindow/size/no_focus=true\n", encoding="utf-8",
    )
    survey = DesktopSurvey()
    left = min(-2048, *(box[0] for box in survey.monitors))
    top = min(box[1] for box in survey.monitors)
    x = min(-4400, left - WIDTH - 400)
    log = run_dir / "render.log"
    args = [
        str(godot), "--path", str(run_dir), "--audio-driver", "Dummy",
        "--accessibility", "disabled", "--log-file", str(log),
        "--resolution", "1x1", "--position", f"{x},{top}",
        "--write-movie", str(run_dir / "patient.avi"), "--fixed-fps", "24",
        "--quit-after", str(frame_count), "--", str(x), str(top),
    ]
    with (run_dir / "windows.csv").open("w", encoding="utf-8", newline="") as samples:
        writer = csv.writer(samples)
        writer.writerow([
            "seconds", "handle", "left", "top", "right", "bottom", "intersects_monitor",
            "user_desktop_windows", "private_startup_windows",
        ])
        started = time.monotonic()
        writer.writerow(["0.000", "", "", "", "", "", "", 0, 0])
        with survey.private_process(args, run_dir) as (desktop, info):
            deadline = started + SAMPLE_INTERVAL
            saw_window = False
            while True:
                now = time.monotonic()
                saw_window |= survey.sample(writer, now - started, info.pid, desktop)
                samples.flush()
                if survey.kernel.WaitForSingleObject(info.process, 0) == 0:
                    break
                if now - started > 180:
                    raise RuntimeError("capture exceeded 180 seconds")
                time.sleep(max(0, deadline - time.monotonic()))
                deadline += SAMPLE_INTERVAL
            code = wintypes.DWORD()
            if not survey.kernel.GetExitCodeProcess(info.process, ctypes.byref(code)):
                raise ctypes.WinError(ctypes.get_last_error())
            if code.value:
                raise RuntimeError(f"capture exited with code {code.value}. See {log.name}.")
            if not saw_window:
                raise RuntimeError("capture ended before its window could be observed")
    if not (run_dir / "patient.avi").is_file():
        raise RuntimeError(f"capture did not write a movie. See {log}.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("--steps", type=Path, help="replay an existing 24 Hz model export")
    parser.add_argument("--godot", type=Path, default=GODOT)
    args = parser.parse_args()
    run_dir = args.run_dir.resolve()
    try:
        if not run_dir.is_relative_to(HERE / "build") or run_dir == HERE / "build":
            raise ValueError("choose a new run folder inside sim/view3d/build")
        godot = args.godot
        if godot.name.endswith("_console.exe"):
            godot = godot.with_name(godot.name.removesuffix("_console.exe") + ".exe")
        if not godot.is_file():
            raise ValueError(f"capture executable is missing: {godot}")
        run_dir.mkdir(parents=True)
        if args.steps is None:
            make_steps(run_dir)
        else:
            shutil.copyfile(args.steps, run_dir / "steps.csv")
        with (run_dir / "steps.csv").open(encoding="utf-8", newline="") as stream:
            frame_count = sum(1 for _ in csv.DictReader(stream))
        if not frame_count:
            raise ValueError("step file has no frames")
        record(run_dir, godot.resolve(), frame_count)
    except (OSError, RuntimeError, ValueError, subprocess.CalledProcessError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
