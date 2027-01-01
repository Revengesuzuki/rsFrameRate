#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Does a recording hold any key that went to another program?

other_keys.py TOOL GODOT [OPTION OF GODOT]...

Needs a screen. On Linux also xdotool and a window manager. It opens a small game with `rsframerate record` and a window of
its own, and types into both. Everything that the tool writes while it runs is searched for the keys of the other window.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import tkinter

WINDOWS = os.name == "nt"
tool, godot = (os.path.abspath(p) for p in sys.argv[1:3])
root = os.path.realpath(tempfile.mkdtemp(prefix="other keys "))
project, temp = os.path.join(root, "project"), os.path.join(root, "temp")
os.mkdir(project)
os.mkdir(temp)
TITLE = "rsframerate keys"
failures = 0


def check(what, right):
    global failures
    failures += not right
    print(("ok      " if right else "FAILED  ") + what, flush=True)


def write(name, text, mode=0o644):
    path = os.path.join(project, name)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    os.chmod(path, mode)
    return path


write("project.godot", 'config_version=5\n[application]\nconfig/name="' + TITLE + '"\nrun/main_scene="res://main.tscn"\n'
      '[display]\nwindow/size/viewport_width=400\nwindow/size/viewport_height=300\n[rendering]\nrenderer/rendering_method="gl_compatibility"\n')
write("main.tscn", '[gd_scene load_steps=2 format=3]\n[ext_resource type="Script" path="res://main.gd" id="1"]\n[node name="Main" type="Node2D"]\nscript = ExtResource("1")\n')
write("main.gd", "extends Node2D\nvar walked := 0.0\n\nfunc _physics_process(delta):\n\tif Input.is_key_pressed(KEY_D):\n\t\twalked += delta\n")

if WINDOWS:
    import ctypes
    user = ctypes.windll.user32

    def find():
        return user.FindWindowW(None, TITLE) or user.FindWindowW(None, TITLE + " (DEBUG)")

    def focus(window):
        user.keybd_event(0x12, 0, 0, 0)  # Windows only lets a program change the focus after a key
        user.keybd_event(0x12, 0, 2, 0)
        user.SetForegroundWindow(window)
        time.sleep(0.5)
        return user.GetForegroundWindow() == window

    def key(letter, down):
        code = ord(letter.upper())
        user.keybd_event(code, user.MapVirtualKeyW(code, 0), 0 if down else 2, 0)

    def close(window):
        user.PostMessageW(window, 0x10, 0, 0)
else:
    def xdotool(*arguments):
        return subprocess.run(["xdotool", *map(str, arguments)], stdout=subprocess.PIPE).stdout.decode().strip()

    def find():
        return (xdotool("search", "--name", "^" + TITLE).split() or [None])[-1]

    def focus(window):
        xdotool("windowactivate", "--sync", window)
        time.sleep(0.5)
        return xdotool("getactivewindow") == str(window)

    def key(letter, down):
        xdotool("keydown" if down else "keyup", letter)

    def close(window):
        xdotool("key", "--window", window, "alt+F4") if focus(window) else None


def tap(letter):
    key(letter, True)
    time.sleep(0.15)
    key(letter, False)
    time.sleep(0.1)


files = {}  # the largest content of every file that was in the temporary folder while it ran
watching = True


def watch():
    # Until the recording is complete. On Windows an open file can't be deleted, and the tool has to do that at the end.
    while watching and not any(b"input " in c and b"\ndone" in c for c in files.values()):
        for base, folders, names in os.walk(temp):
            if "p" in folders:
                folders.remove("p")  # the copy of the project
            for name in names:
                try:
                    with open(os.path.join(base, name), "rb") as f:
                        content = f.read(1 << 24)
                    if len(content) >= len(files.get(name, b"")):
                        files[name] = content
                except OSError:
                    pass
        time.sleep(0.05)


class Other:
    """The other program. It counts what it gets, so that the test is not empty."""

    def __init__(self):
        self.got = []
        self.window = tkinter.Tk()
        self.window.title("other program")
        self.window.geometry("200x100+700+500")
        self.window.bind("<KeyPress>", lambda e: self.got.append(e.keysym))
        self.update()

    def update(self, seconds=0.3):
        end = time.time() + seconds
        while time.time() < end:
            self.window.update()
            time.sleep(0.01)

    def focus(self):
        if WINDOWS:
            handle = user.GetParent(self.window.winfo_id()) or self.window.winfo_id()
            done = focus(handle)
        else:
            done = focus(self.window.winfo_toplevel().winfo_id()) or True  # the window manager has put a frame around it
        self.window.focus_force()
        self.update()
        return done


env = dict(os.environ)
for name in ("TMPDIR", "TEMP", "TMP"):
    env[name] = temp
started = godot
if len(sys.argv) > 3:
    started = os.path.join(root, "godot")
    with open(started, "w") as f:
        f.write('#!/bin/sh\ncase " $* " in *" --headless "*) exec "%s" "$@";; esac\nexec "%s" %s "$@"\n' % (godot, godot, " ".join(sys.argv[3:])))
    os.chmod(started, 0o755)
other = Other()
threading.Thread(target=watch, daemon=True).start()
p = subprocess.Popen([tool, "record", "--godot", started, "--seconds", "60", project], env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
window = None
for _ in range(900):
    other.update(0.1)
    window = find()
    if window or p.poll() is not None:
        break
if not window:
    p.kill()
    print(p.communicate()[0].decode("utf-8", "replace"))
    print("the game has no window here, so nothing was tested")
    sys.exit(3)
time.sleep(2)
check("the game has the focus", focus(window))
tap("d")
key("s", True)  # held while the other window comes
time.sleep(0.3)
check("the other program has the focus", other.focus())
other.update(0.5)
key("s", False)
for letter in "zxqjzx":
    tap(letter)
    other.update(0.1)
check("the other program got its keys", "".join(other.got).lower().count("zx") == 2)
check("the game has the focus again", focus(window))
tap("d")
tap("g")
close(window)
out = p.communicate(timeout=300)[0].decode("utf-8", "replace")
watching = False
print(out)
pressed = re.findall(r"^\S+ = press key (\S+)", out, re.M)
check("the keys of the game are there", pressed.count("D") == 2 and "G" in pressed and "S" in pressed)
check("no key of the other program is there", not set(pressed) & set("ZXQJ"))
live = [name for name, content in files.items() if b"input " in content]
check("the file of the recording was seen", len(live) > 0)
names = re.compile(rb"key (?:as )?[ZXQJ]\b")
check("and is nowhere in the files of the tool", not [n for n, content in files.items() if names.search(content) and not n.endswith(".gd")])
left = [os.path.join(base, n) for base, folders, names in os.walk(temp) for n in folders + names if "rsframerate-" in base + n]
check("nothing is left in the temporary folder", not left)
for path in left[:20]:
    print("       ", os.path.relpath(path, temp))
    try:
        if os.path.isfile(path):
            os.remove(path)
    except OSError as e:
        print("           ", e)
shutil.rmtree(root, ignore_errors=True)
print("ok" if failures == 0 else str(failures) + " failed")
sys.exit(1 if failures else 0)
