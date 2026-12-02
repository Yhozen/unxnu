#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Scripted input for the desktop (kwfb events, times in ms after the first frame): scene.py NAME [--open]
import json, math, sys
W, H = 1024, 640
DOCKX = (W - (10 + 8 * 58)) // 2   # Finder, Terminal, Activity, Calculator, Life, Doom, Sketch, About
def dock(i): return DOCKX + 10 + i * 58 + 24, H - 76 + 8 + 24
ev, t = [], 800
def mv(x, y, b=0, dt=40):
    global t; t += dt; ev.append({"at": t, "type": 1, "x": int(x), "y": int(y), "buttons": b})
def click(x, y): mv(x, y, 0, 60); mv(x, y, 1, 60); mv(x, y, 0, 80)
def glide(x0, y0, x1, y1, n=12, b=0):
    for i in range(1, n + 1): mv(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, b, 25)
def key(c):
    global t; t += 60; ev.append({"at": t, "type": 2, "code": c})
def kd(c, dt=60):
    global t; t += dt; ev.append({"at": t, "type": 2, "code": c})
def ku(c, dt=60):
    global t; t += dt; ev.append({"at": t, "type": 3, "code": c})
def hold(c, ms): kd(c); ku(c, ms)
def typ(s):
    for c in s: key(13 if c == '\n' else ord(c))
def wait(ms):
    global t; t += ms
def shot(dt=300):
    global t; t += dt; ev.append({"at": t, "shot": True})
name = sys.argv[1]
opens = {"tour": "about,activity", "quick": "finder,activity,about", "apps": "activity,calculator,life", "calc": "calculator", "life": "life", "doom": "doom", "anim": "about"}
if "--open" in sys.argv: print(opens.get(name, "about")); sys.exit()
if name == "tour":
    shot(600)
    glide(600, 300, *dock(3)); click(*dock(3)); wait(500); typ("12*3.5="); shot(700)
    glide(*dock(3), *dock(1)); click(*dock(1)); wait(1800)
    typ("uname -sr; sysctl -n hw.memsize kern.ostype\n"); wait(1200); typ("ls /usr/bin | head -5\n"); shot(1800)
    x, y = 230 + 200, 160 + 15
    glide(*dock(1), x, y); mv(x, y, 1); glide(x, y, x + 150, y + 40, 20, 1); mv(x + 150, y + 40, 0); shot(500)
    glide(x + 150, y + 40, *dock(0)); click(*dock(0)); wait(800); click(120 + 60, 110 + 30 + 32 + 2 * 26 + 12); shot(900)
    glide(200, 300, *dock(4)); click(*dock(4)); wait(700)
    mv(480, 230); mv(480, 230, 1)
    for i in range(70): mv(530 + 110 * math.cos(i / 11), 250 + 70 * math.sin(i / 11), 1, 18)
    mv(530, 250, 0); shot(700)
    glide(530, 250, *dock(2)); click(*dock(2)); shot(1500)
if name == "apps":
    wait(2500); shot(0)
    typ("6*7="); shot(900)
    click(*dock(2)); wait(2500); shot(0)
if name == "doom":
    wait(3000); shot(0)
    for _ in range(4): hold(13, 120); wait(700)
    wait(1500); shot(0)
    hold(0xE003, 1500); shot(0); hold(0xE010, 200); wait(400); hold(0xE002, 500); hold(0xE003, 1200); shot(0)
if name == "anim":
    wait(400); click(*dock(6)); shot(60); shot(60); shot(400)
    # minimize Sketch (yellow light), then the About window's close (red light)
    click(330 + 32, 60 + 15); shot(90); shot(90); shot(400)
    click(30 + 12, 292 + 15); shot(60); shot(400)
if name == "calc":
    wait(1500); typ("6*7="); shot(1500)
    click(90 + 1 + 12 + 24, 60 + 31 + 82 + 2 * 56 + 24); click(90 + 1 + 12 + 3 * 56 + 24, 60 + 31 + 82 + 3 * 56 + 24); shot(1500)
if name == "life":
    wait(16000); shot(0)
print(json.dumps(ev))
