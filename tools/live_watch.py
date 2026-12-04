"""Watch RoadCraft TrackIR live: prints one line per notable event, and a short summary
every 15 s while driving. Reads roadcraft_trackir.log (events) and
roadcraft_trackir_live.log (10 samples a second; needs LiveLog=1 in RoadCraft_TrackIR.ini).

    python -u tools/live_watch.py <game folder>

Follows the files across game restarts (they are emptied at each start)."""
import os
import re
import sys
import time

if len(sys.argv) < 2:
    sys.exit("usage: python -u tools/live_watch.py <RoadCraft's root/bin/pc folder>")
GAME = sys.argv[1]
MAIN = os.path.join(GAME, "roadcraft_trackir.log")
LIVE = os.path.join(GAME, "roadcraft_trackir_live.log")

EVENT_RE = re.compile(r"recent|screen:|no new frames|connected|dropped|display:|level loaded|game scene|"
                      r"tracking (ON|OFF)|NOT FOUND|ERROR|FAILED|faulted|loaded \(pid|ready:|stays OFF|giving up|mouse emulation")
SCR = {"C": "cockpit", "T": "third person", "M": "menu/map/loading"}


def say(msg):
    print(time.strftime("%H:%M:%S ") + msg, flush=True)


class Follow:
    def __init__(self, path):
        self.path, self.pos, self.buf = path, None, ""

    def lines(self):
        try:
            size = os.path.getsize(self.path)
        except OSError:
            return []
        if self.pos is None:
            self.pos = size  # start at the end: only what happens from now
        if size < self.pos:
            self.pos = 0  # emptied: the game started again
        if size == self.pos:
            return []
        with open(self.path, "r", encoding="utf-8", errors="replace") as f:
            f.seek(self.pos)
            data = f.read()
            self.pos = f.tell()
        self.buf += data
        *done, self.buf = self.buf.split("\n")
        return [l.rstrip("\r") for l in done if l.strip()]


def parse(line):
    d = {}
    for part in line.split():
        if "=" in part:
            k, v = part.split("=", 1)
            d[k] = v
    try:
        return {
            "t": int(d["t"]), "scr": d["scr"], "v": int(d["v"]), "ml": d["ml"] == "1", "esc": d.get("esc") == "1", "blk": int(d["blk"]), "w": float(d["w"]),
            "tir": [int(x) for x in d["tir"].split(",")], "raw": [float(x) for x in d["raw"].split(",")],
            "used": [float(x) for x in d["used"].split(",")], "app": d["app"] == "1",
            "cam": [float(x) for x in d["cam"].split(",")], "fps": float(d["fps"]),
        }
    except (KeyError, ValueError):
        return None


def main():
    main_log, live_log = Follow(MAIN), Follow(LIVE)
    say(f"watching {GAME}")
    prev = None
    stale = False
    win = []  # samples since the last summary
    next_summary = time.time() + 15
    last_live = time.time()
    quiet_warned = False
    while True:
        for l in main_log.lines():
            m = re.match(r"\[[\d:.]+\] \[\s*\d+\] (.*)", l)
            text = m.group(1) if m else l
            if EVENT_RE.search(text) and "TrackIR raw" not in text:
                say("log: " + text[:220])
        for l in live_log.lines():
            s = parse(l)
            if not s:
                continue
            last_live = time.time()
            quiet_warned = False
            if prev is None or s["t"] < prev["t"]:
                say(f"live: {SCR[s['scr']]}, {s['v']} views, TrackIR {'connected' if s['tir'][0] else 'NOT connected'}, "
                    f"cockpit mouse look {'on' if s['ml'] else 'off'}, {s['fps']:.0f} fps")
                prev = s
                continue
            if s["scr"] != prev["scr"]:
                say(f"live: now {SCR[s['scr']]} ({s['v']} views)")
            if s.get("esc") != prev.get("esc"):
                say("live: Escape menu " + ("OPEN - mouse passes" if s.get("esc") else "closed (game camera moving)"))
            if s["ml"] != prev["ml"]:
                say(f"live: cockpit mouse look {'ON' if s['ml'] else 'OFF'} (End)")
            if s["blk"] > prev["blk"] and (prev["blk"] == 0 or (s["blk"] // 5000) != (prev["blk"] // 5000)):
                say(f"live: {s['blk']} mouse moves blocked so far ({SCR[s['scr']]})")
            if s["tir"][0] != prev["tir"][0]:
                say("live: TrackIR " + ("connected" if s["tir"][0] else "DISCONNECTED"))
            age = s["tir"][1]
            if s["tir"][0] and age > 500 and not stale:
                stale = True
                say(f"live: TrackIR sends no frames ({age} ms) - paused, or the clip is out of view")
            elif stale and age <= 500:
                stale = False
                say("live: TrackIR frames are back")
            if s["tir"][3] > prev["tir"][3]:
                u = s["used"]
                say(f"live: RECENTER - raw now yaw {s['raw'][0]:+.1f} pitch {s['raw'][1]:+.1f} roll {s['raw'][2]:+.1f}, "
                    f"x {s['raw'][3]:+.1f} y {s['raw'][4]:+.1f} z {s['raw'][5]:+.1f} cm; camera gets yaw {u[0]:+.1f} pitch {u[1]:+.1f}")
            dropped = s["tir"][2] - prev["tir"][2]
            if dropped >= 5:
                say(f"live: {dropped} TrackIR glitch frames in 0.1 s (axes pinned at the limit) - raw yaw "
                    f"{s['raw'][0]:+.0f} x {s['raw'][3]:+.0f} cm")
            jump = max(abs(s["used"][i] - prev["used"][i]) for i in range(3))
            if s["app"] and prev["app"] and jump > 60:
                say(f"live: view JUMP {jump:.0f} deg in 0.1 s (used yaw {prev['used'][0]:+.0f}->{s['used'][0]:+.0f}, "
                    f"pitch {prev['used'][1]:+.0f}->{s['used'][1]:+.0f}, roll {prev['used'][2]:+.0f}->{s['used'][2]:+.0f})")
            cam_jump = sum((s["cam"][i] - prev["cam"][i]) ** 2 for i in range(3)) ** 0.5
            if cam_jump > 5 and s["scr"] != "M":
                say(f"live: game camera moved {cam_jump:.1f} m in 0.1 s (teleport, truck change or view switch)")
            win.append(s)
            prev = s
        now = time.time()
        if now >= next_summary:
            next_summary = now + 15
            drive = [s for s in win if s["scr"] != "M"]
            if drive:
                def rng(idx, key):
                    vals = [s[key][idx] for s in drive]
                    return f"{min(vals):+.0f}..{max(vals):+.0f}"
                applied = sum(1 for s in drive if s["app"]) * 100 // len(drive)
                fps = sum(s["fps"] for s in drive) / len(drive)
                scr = max(set(s["scr"] for s in drive), key=lambda c: sum(1 for s in drive if s["scr"] == c))
                say(f"15 s: {SCR[scr]}, {fps:.0f} fps, head look on {applied}% | used yaw {rng(0, 'used')} pitch "
                    f"{rng(1, 'used')} roll {rng(2, 'used')} deg, lean x {rng(3, 'used')} y {rng(4, 'used')} z "
                    f"{rng(5, 'used')} cm | raw z {rng(5, 'raw')} cm, glitches +{drive[-1]['tir'][2] - drive[0]['tir'][2]}")
            win = []
        if not quiet_warned and now - last_live > 20 and prev is not None:
            quiet_warned = True
            say("live: no samples for 20 s (game closed, loading, or LiveLog=0)")
        time.sleep(0.25)


if __name__ == "__main__":
    main()
