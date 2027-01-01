#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Looks whether the tool changes or leaves anything behind.

harmless.py TOOL GODOT PROJECT

PROJECT is a folder from `godot_test --project`, already imported. Everything happens in copies in a new folder.
"""
import hashlib
import os
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time

WINDOWS = os.name == "nt"
tool, godot, source = (os.path.abspath(p) for p in sys.argv[1:4])
root = os.path.realpath(tempfile.mkdtemp(prefix="harmless "))
project, outside, home, temp = (os.path.join(root, n) for n in ("project", "outside", "home", "temp"))
env = dict(os.environ)
for name in ("HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"):
    env[name] = home
for name in ("TMPDIR", "TEMP", "TMP"):
    env[name] = temp
failures = 0


def check(what, right):
    global failures
    failures += not right
    print(("ok      " if right else "FAILED  ") + what, flush=True)


def listed(folder):
    """Every file with its kind, permissions, time of change and content. Links are not followed."""
    out = {}
    for base, folders, files in os.walk(folder):
        for name in folders + files:
            path = os.path.join(base, name)
            info = os.lstat(path)
            entry = [stat.S_IFMT(info.st_mode), stat.S_IMODE(info.st_mode)]
            if stat.S_ISREG(info.st_mode):
                with open(path, "rb") as f:
                    entry += [info.st_mtime_ns, hashlib.sha256(f.read()).hexdigest()]
            elif os.path.islink(path):
                entry.append(os.readlink(path))
            out[os.path.relpath(path, folder)] = entry
    return out


def everything():
    return {folder: listed(folder) for folder in (project, outside, home, temp)}


def compare(what, before):
    after = everything()
    for folder in before:
        for name in sorted(set(before[folder]) | set(after[folder])):
            if before[folder].get(name) != after[folder].get(name):
                print("        changed:", os.path.join(os.path.basename(folder), name), before[folder].get(name), after[folder].get(name))
    check(what, after == before)


def play(*arguments):
    r = subprocess.run([tool, *arguments], cwd=project, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=300)
    return r.returncode, r.stdout.decode("utf-8", "replace")


def scenario(name, text):
    with open(os.path.join(project, name), "w", encoding="utf-8", newline="\n") as f:
        f.write("[run]\nengine = godot\ngodot = " + godot.replace("\\", "/") + "\nrates = 60 240\n" + text)


def everything_works(kind):
    before = everything()
    code, out = play("right.rsfr")
    check(kind + ": a scenario without a mistake", code == 0 and "SAME" in out)
    code, out = play("wrong.rsfr")
    check(kind + ": one with a mistake, and its script", code == 1 and "player.gd, line" in out)
    code, out = play("scan", "wrong.rsfr")
    check(kind + ": scan", code == 0 and "Player:turned" in out)
    code, out = play("project", "--godot", godot, "--seconds", "1", "--scenes", "res://main.tscn", ".")
    check(kind + ": the whole project", code == 1 and "res://player.gd, line" in out)
    code, out = play("record", "--no-window", "--godot", godot, "--seconds", "1", ".")
    check(kind + ": a recording", code in (0, 1) and "Recorded 1 s" in out and "scene = res://main.tscn" in out)
    if failures:
        print(out)
    compare(kind + ": nothing changed", before)


def lock(closed):
    """Takes the right to write from everything in the project, or gives it back."""
    if WINDOWS:
        # For everyone: no new files and folders, no other content, permissions of files or names, and nothing deleted.
        args = ["/deny", "*S-1-1-0:(OI)(CI)(WD,AD,WEA,WA,DC,DE)"] if closed else ["/remove:d", "*S-1-1-0"]
        subprocess.run(["icacls", project, *args], check=True, stdout=subprocess.DEVNULL)
        return
    for base, folders, files in os.walk(project):
        for path in [base] + [os.path.join(base, f) for f in files]:
            if not os.path.islink(path):
                os.chmod(path, (0o500 if path == base else 0o400) if closed else 0o700)


def games():
    """The ids of all running programs that were started with a file of this test."""
    if WINDOWS:
        script = "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.Name) $($_.CommandLine)\" }"
        out = subprocess.run(["powershell", "-NoProfile", "-Command", script], stdout=subprocess.PIPE, check=True).stdout.decode("utf-8", "replace")
    else:
        out = subprocess.run(["ps", "-axww", "-o", "pid=,stat=,args="], stdout=subprocess.PIPE, check=True).stdout.decode("utf-8", "replace")
    return [line for line in out.splitlines() if "--fixed-fps" in line and "rsframerate-" in line and " Z" not in line[:20]]


def close_console(p):
    """What a click on the X of the console window does."""
    import ctypes
    kernel, user = ctypes.windll.kernel32, ctypes.windll.user32
    kernel.GetConsoleWindow.restype = ctypes.c_void_p
    kernel.FreeConsole()
    attached = kernel.AttachConsole(p.pid)
    window = kernel.GetConsoleWindow()
    kernel.FreeConsole()
    kernel.AttachConsole(-1)
    check("the console has a window", bool(attached and window))
    user.PostMessageW(ctypes.c_void_p(window), 0x10, 0, 0)


def interrupted(kind, stop, folder_stays, command=("long.rsfr",), console=False):
    before = everything()
    group = {"creationflags": subprocess.CREATE_NEW_CONSOLE if console else subprocess.CREATE_NEW_PROCESS_GROUP} if WINDOWS else {}
    p = subprocess.Popen([tool, *command], cwd=project, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, **group)
    for _ in range(100):
        if games():
            break
        time.sleep(0.2)
    check(kind + ": the game runs", bool(games()))
    stop(p)
    try:
        p.wait(20)
        check(kind + ": the tool ends", True)
    except subprocess.TimeoutExpired:
        check(kind + ": the tool ends", False)
        p.kill()
    time.sleep(1)
    left = games()
    check(kind + ": the game ends too", not left)
    for line in left:
        print("       ", line[:200])
    stays = [n for n in os.listdir(temp) if n.startswith("rsframerate-")]
    check(kind + (": only our folders stay in the temporary one" if folder_stays else ": no folder stays"), len(stays) == folder_stays)
    for name in stays:
        shutil.rmtree(os.path.join(temp, name))
    compare(kind + ": nothing changed", before)


for folder in (outside, home, temp):
    os.mkdir(folder)
shutil.copytree(source, project)
scenario("right.rsfr", "seconds = 1\nscene = res://main.tscn\n[watch]\nplayer = Player:position\n[input]\n1/2 = press walk\n")
scenario("wrong.rsfr", "seconds = 1\nscene = res://main.tscn\n[watch]\nturned = Player:turned\n[input]\n1/2 = press turn\n")
scenario("long.rsfr", "seconds = 1000\nscene = res://main.tscn\n[watch]\nplayer = Player:position\n")
# Windows takes 260 characters for a path. This one fits, but the one in the copy of the project is longer.
deep = project
while len(deep) < 240:
    deep = os.path.join(deep, "d" * min(60, max(1, 240 - len(deep) - 1)))
os.makedirs(deep)
with open(os.path.join(deep, "d.gd"), "w") as f:
    f.write("extends Node\n")
everything_works("a copy")

# Links out of the project, to a file, to a folder with scripts, to nothing, and one in a circle.
with open(os.path.join(outside, "private.txt"), "w") as f:
    f.write("nobody may change this\n")
os.mkdir(os.path.join(outside, "scripts"))
with open(os.path.join(outside, "scripts", "shared.gd"), "w") as f:
    f.write("extends Node\nfunc _process(_delta):\n\tpass\n")
os.rename(os.path.join(project, "player.gd"), os.path.join(outside, "player.gd"))
os.symlink(os.path.join(outside, "player.gd"), os.path.join(project, "player.gd"))
os.symlink(os.path.join(outside, "private.txt"), os.path.join(project, "private.txt"))
os.symlink(os.path.join(outside, "scripts"), os.path.join(project, "scripts"), target_is_directory=True)
os.symlink(os.path.join(outside, "nothing"), os.path.join(project, "nothing.gd"))
everything_works("links out of the project")
for name in ("circle", "circle2"):
    os.symlink(project, os.path.join(project, name), target_is_directory=True)
everything_works("links in a circle")
for name in ("circle", "circle2"):
    os.unlink(os.path.join(project, name))

# A report must not replace what a link points to.
before = everything()
code, out = play("--json", "private.txt", "right.rsfr")
check("--json with a link to another file is refused", code == 2 and "not a report" in out)
compare("--json with a link: nothing changed", before)

lock(True)
try:
    try:
        open(os.path.join(project, "new.txt"), "w").close()
        check("the project can't be written", False)
    except OSError:
        check("the project can't be written", True)
    everything_works("a project without the right to write")
finally:
    lock(False)

interrupted("ended from outside", lambda p: p.kill(), 1)
if WINDOWS:
    interrupted("Ctrl+Break", lambda p: p.send_signal(signal.CTRL_BREAK_EVENT), 0)
    interrupted("the console is closed", close_console, 0, console=True)
else:
    interrupted("Ctrl+C", lambda p: p.send_signal(signal.SIGINT), 0)
    interrupted("kill", lambda p: p.terminate(), 0)

# The same while a copy of the whole project lies in the temporary folder.
whole = ("project", "--godot", godot, "--seconds", "1000", "--scenes", "res://main.tscn", ".")
if WINDOWS:
    interrupted("project, Ctrl+Break", lambda p: p.send_signal(signal.CTRL_BREAK_EVENT), 0, whole)
    interrupted("project, the console is closed", close_console, 0, whole, console=True)
else:
    interrupted("project, Ctrl+C", lambda p: p.send_signal(signal.SIGINT), 0, whole)
interrupted("project, ended from outside", lambda p: p.kill(), 2, whole)

recording = ("record", "--no-window", "--godot", godot, "--seconds", "600", ".")
if WINDOWS:
    interrupted("record, Ctrl+Break", lambda p: p.send_signal(signal.CTRL_BREAK_EVENT), 0, recording)
else:
    interrupted("record, Ctrl+C", lambda p: p.send_signal(signal.SIGINT), 0, recording)
interrupted("record, ended from outside", lambda p: p.kill(), 2, recording)

shutil.rmtree(root, ignore_errors=True)
print("ok" if failures == 0 else str(failures) + " failed")
sys.exit(1 if failures else 0)
