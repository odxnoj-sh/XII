#!/usr/bin/env python3
"""Play a film from an HTTP server with catnip: picture, sound, pause, jumps, a server that hangs up, redirects, a YouTube address, the buttons on the screen and errors."""
import array
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import itertools
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import threading
import time

from guest import Guest, Keys

ROOT = Path(__file__).resolve().parent.parent
COLOURS = {"red": (255, 0, 0), "lime": (0, 255, 0), "blue": (0, 0, 255), "yellow": (255, 255, 0), "white": (255, 255, 255), "black": (0, 0, 0)}
SECTION = 5
FILM = "abc-DEF_123"
FORMATS = (("dubbed.mp4", "140&xtags=acont%3Ddubbed-auto%3Alang%3Dde"), ("sound.mp4", "140&xtags=acont%3Doriginal"), ("none", "133"), ("picture.mp4", "135"), ("none", "134"), ("none", "137"))
CUT = 1500000


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def do_GET(self):
        start = int(re.search(r"\d+", self.headers.get("Range", "0"))[0])
        self.server.seen.append((self.path, start))
        jumps = sum(path == self.path and at > 0 for path, at in self.server.seen) if start and "itag=" in self.path else 0
        body = self.server.files.get(re.sub("cut-|late-", "", self.path.partition("?")[0]))
        if jumps == 1:
            time.sleep(1)
        if self.path.startswith("/api/") and len(self.server.seen) == 1:
            self.send_response(502)
            body = b"busy"
        elif self.path == f"/api/v1/videos/{FILM}?local=true":
            self.send_response(200)
            urls = [{"itag": tag.partition("&")[0], "url": f"http://{self.headers['Host']}/{name}?itag={tag}"} for name, tag in FORMATS]
            body = json.dumps({"title": "x", "adaptiveFormats": urls}, separators=(",", ":")).encode()
        elif self.path == "/go":
            self.send_response(302)
            self.send_header("Location", "/film.mov")
            body = b"moved"
        elif body is None:
            self.send_response(404)
            body = b"none"
        elif jumps == 2:
            self.send_response(502)
            body = b"busy"
        else:
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{len(body) - 1}/{len(body)}")
            body = body[start:]
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        slow = "itag=135" in self.path and not start
        try:
            if "late-" in self.path:
                self.wfile.write(body[:len(body) // 2])
                time.sleep(1.5)
                body = body[len(body) // 2:]
            self.wfile.write(body[:CUT] if "cut-" in self.path else body[:len(body) // 2] if slow else body)
        except OSError:
            pass
        if slow:
            time.sleep(15)
        self.close_connection |= "cut-" in self.path or slow


def note(name):
    return 400 + 200 * list(COLOURS).index(name)


def make(folder):
    parts = "".join(f"color={name}:s=320x240:r=25:d={SECTION},format=yuv420p[v{n}];" for n, name in enumerate(COLOURS))
    parts += "".join(f"[v{n}]" for n in range(len(COLOURS))) + f"concat=n={len(COLOURS)}[v];sine=1000:r=48000:d={SECTION * len(COLOURS)},pan=stereo|c0=c0|c1=c0[a]"
    run = lambda *args: subprocess.run(["ffmpeg", "-v", "error", *args], check=True)
    run("-filter_complex", parts, "-map", "[v]", "-map", "[a]", "-c:v", "libx264", "-c:a", "pcm_s16le", folder / "film.mov")
    pieces = "-movflags", "frag_keyframe+empty_moov+default_base_moof+global_sidx+skip_trailer"
    notes = "".join(f"sine={note(name)}:r=44100:d={SECTION}[a{n}];" for n, name in enumerate(COLOURS)) + "".join(f"[a{n}]" for n in range(len(COLOURS)))
    run("-i", folder / "film.mov", "-an", "-vf", "noise=alls=20:allf=t", "-c:v", "libx264", "-preset", "veryfast", *pieces, folder / "picture.mp4")
    run("-filter_complex", f"{notes}concat=n={len(COLOURS)}:v=0:a=1", "-c:a", "aac", "-frag_duration", "5000000", *pieces, folder / "sound.mp4")
    run("-i", folder / "film.mov", "-vn", "-c:a", "aac", "-frag_duration", "5000000", *pieces, folder / "dubbed.mp4")
    run("-i", folder / "picture.mp4", "-i", folder / "sound.mp4", "-c", "copy", *pieces, folder / "both.mp4")
    run("-i", folder / "film.mov", "-t", "3", "-c:v", "libvpx-vp9", "-deadline", "realtime", "-c:a", "libopus", folder / "short.webm")
    run("-i", folder / "film.mov", "-t", "2", "-vn", "-c:a", "libmp3lame", folder / "tone.mp3")
    (folder / "text").write_text("<p>words\n" * 1000)
    (folder / "catnip").write_bytes((ROOT / "build/packages/bin/catnip").read_bytes())
    return {f"/{path.name}": path.read_bytes() for path in folder.iterdir()}


def shade(keys, path):
    (w, h), data = keys.screen(path)
    spots = [((h // 2 + y) * w + w // 2 + x) * 3 for y in range(8) for x in range(8)]
    return tuple(sum(data[spot + c] for spot in spots) // 64 for c in range(3))


def near(got, name):
    return max(abs(a - b) for a, b in zip(got, COLOURS[name])) < 40


def shows(keys, path, name, limit=10.0):
    stop = time.monotonic() + limit
    while not near(got := shade(keys, path), name):
        assert time.monotonic() < stop, (name, got)
        time.sleep(0.05)
    return time.monotonic()


def share(keys, path, name):
    _, data = keys.screen(path)
    spots = range(0, len(data), 3 * 61)
    return sum(near(data[spot:spot + 3], name) for spot in spots) / len(spots)


def heard(path, start):
    data = array.array("h", path.read_bytes()[44:][start // 4 * 4:][:-4])[::2]
    parts = (data[i:i + 9600] for i in range(0, len(data) - 9600, 9600))
    notes = [round(sum(a < 0 <= b for a, b in zip(part, part[1:])) / 40) * 200 for part in parts]
    return [key for key, group in itertools.groupby(notes) if len(list(group)) > 2 and key]


def loud(path, start):
    data = array.array("h", path.read_bytes()[44:][start // 4 * 4:][:-4])[::2]
    return (sum(a * a for a in data) / len(data)) ** 0.5


def point(keys, x, y):
    while keys.at != (x, y):
        step = [max(-20, min(20, b - a)) for a, b in zip(keys.at, (x, y))]
        keys.move(*step)
        keys.at = tuple(a + b for a, b in zip(keys.at, step))
        time.sleep(0.01)


def button(keys, name, down):
    keys.call("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": name}}])
    time.sleep(0.05)


def click(keys, x, y):
    point(keys, x, y)
    button(keys, "left", True)
    button(keys, "left", False)


def tone(path):
    data = array.array("h", path.read_bytes()[44:-4])[::2]
    ups = [i for i in range(1, len(data)) if data[i - 1] < 0 <= data[i]]
    gaps = [b - a for a, b in zip(ups, ups[1:])]
    return 48000 * len(gaps) / sum(gaps), sum(gap > 200 for gap in gaps)


def main():
    if not shutil.which("ffmpeg"):
        return print("ffmpeg not found: catnip not tested")
    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    server.seen, server.handle_error = [], lambda *_: None
    seen = server.seen
    threading.Thread(target=server.serve_forever, daemon=True).start()
    site = f"http://10.0.2.2:{server.server_port}"
    with tempfile.TemporaryDirectory() as folder:
        server.files = make(Path(folder))
        with tempfile.TemporaryDirectory() as tmp, Guest(
                "-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-nic", "user", "-vga", "std", "-monitor", "none", "-audiodev",
                f"wav,id=a,path={tmp}/out.wav,out.frequency=48000", "-device", "intel-hda", "-device", "hda-output,audiodev=a",
                "-qmp", f"unix:{tmp}/qmp,server=on,wait=off") as g:
            keys, shot = Keys(f"{tmp}/qmp"), f"{tmp}/s.ppm"
            g.wait("cat /net/ip", "10.0.2.15")
            g.cmd(f"httpget -o /usr/local/bin/catnip {site}/catnip; chmod 755 /usr/local/bin/catnip")

            def run(command):
                g.proc.stdin.write(f"{command}; echo rc $?\n".encode())
                g.proc.stdin.flush()

            def play(name):
                run(f"catnip {name if '//' in name else site + '/' + name}")

            play("go")
            began = shows(keys, shot, "red")
            took = shows(keys, shot, "lime") - began
            assert SECTION - 1 < took < SECTION + 0.5, took
            keys.tap("right")
            shows(keys, shot, "blue", 1)
            keys.tap("spc")
            time.sleep(0.5)
            keys.tap("left")
            shows(keys, shot, "lime", 2)
            time.sleep(SECTION)
            shows(keys, shot, "lime", 0)
            keys.tap("spc")
            shows(keys, shot, "blue", SECTION + 1)
            keys.tap("up")
            assert "rc 0" in g.until(b"# ", 5)
            assert seen.count(("/go", 0)) == 1 and max(at for path, at in seen if path == "/film.mov") > CUT, seen
            pitch, holes = tone(Path(tmp) / "out.wav")
            assert 950 < pitch < 1010 and holes < 8, (pitch, holes)
            print("picture, sound, pause, jumps and a redirect: PASS")

            seen.clear()
            play("cut-film.mov")
            shows(keys, shot, "red")
            for colour in "lime", "blue", "yellow", "white":
                keys.tap("right")
                shows(keys, shot, colour, 5)
            shows(keys, shot, "black", SECTION + 2)
            keys.tap("q")
            assert "rc 0" in g.until(b"# ", 5) and len(seen) > 4, seen
            play("cut-film.mov")
            shows(keys, shot, "red")
            keys.tap("esc")
            assert "rc 0" in g.until(b"# ", 5)
            print("a server that hangs up every time: PASS")

            seen.clear()
            g.cmd(f"(echo server = http://10.0.2.2:1; echo server = {site}) > ~/.catniprc")
            before = (Path(tmp) / "out.wav").stat().st_size
            play(f"https://www.youtube.com/watch?v={FILM}")
            shows(keys, shot, "red")
            time.sleep(1)
            keys.tap("right")
            shows(keys, shot, "lime", 1)
            time.sleep(1)
            for _ in range(3):
                keys.tap("right")
            time.sleep(0.7)
            keys.tap("left")
            began = shows(keys, shot, "yellow", 8)
            assert shows(keys, shot, "white", SECTION) - began > 1
            time.sleep(1)
            assert near(shade(keys, shot), "white")
            for _ in range(2):
                keys.tap("left")
            shows(keys, shot, "blue", 8)
            time.sleep(1)
            keys.tap("q")
            assert "rc 0" in g.until(b"# ", 5)
            assert {path for path, _ in seen[2:]} == {"/picture.mp4?itag=135", "/sound.mp4?itag=140&xtags=acont%3Doriginal"}, seen
            notes = heard(Path(tmp) / "out.wav", before)
            assert notes == [note(name) for name in ("red", "lime", "yellow", "white", "blue")], notes
            assert sum(at > 0 for _, at in seen) < 10, seen
            print("a YouTube address, picture and sound from two files: PASS")

            for command, want in ((f"catnip {site}/none", "the server answers 404\nrc 1"), (f"catnip {site}/text", "not a video I can read\nrc 1"),
                                  ("catnip /none", "No such file or directory\nrc 1"), ("catnip", "q leaves\nrc 2"),
                                  (f"catnip {site}/short.webm", "rc 0"), (f"httpget {site}/short.webm | catnip -", "rc 0"),
                                  (f"catnip {site}/tone.mp3", "rc 0")):
                out = g.cmd(command + "; echo rc $?")
                assert want in out, (command, out)
            seen.clear()
            play("both.mp4")
            shows(keys, shot, "red")
            time.sleep(1)
            keys.tap("q")
            assert "rc 0" in g.until(b"# ", 5) and len(seen) < 4, seen
            run(f"httpget {site}/late-both.mp4 | catnip -")
            shows(keys, shot, "red")
            keys.tap("up")
            time.sleep(2)
            for _ in range(4):
                keys.tap("right")
            shows(keys, shot, "white", 3)
            keys.tap("q")
            assert "rc 0" in g.until(b"# ", 5)
            print("errors, WebM, a pipe, one file in pieces and sound alone: PASS")

            g.proc.stdin.write(b"wm\n")
            g.proc.stdin.flush()
            time.sleep(3)
            keys.type(f"catnip {site}/film.mov\n")
            time.sleep(3)
            assert 0.1 < share(keys, shot, "red") < 0.5
            keys.key("meta_l", True)
            keys.tap("f")
            keys.key("meta_l", False)
            time.sleep(1)
            assert share(keys, shot, "red") > 0.7
            print("a window and the whole screen: PASS")

            left, line = 107, 786
            keys.at = 640, 400
            click(keys, 640, 300)
            time.sleep(0.5)
            assert 0.01 < share(keys, shot, "white") < 0.04
            now = next(name for name in COLOURS if near(shade(keys, shot), name))
            time.sleep(SECTION)
            shows(keys, shot, now, 0)
            click(keys, left + 170, line)
            shows(keys, shot, list(COLOURS)[list(COLOURS).index(now) + 1], 1)
            click(keys, left + 30, line)
            shows(keys, shot, now, 1)
            click(keys, left + 276 + 610 * 3 // 4, line)
            shows(keys, shot, "white", 3)
            button(keys, "left", True)
            point(keys, left + 276 + 610 // 12, line)
            button(keys, "left", False)
            shows(keys, shot, "red", 3)
            click(keys, left + 100, line)
            shows(keys, shot, "lime", SECTION)
            volumes = []
            for turns in 0, 5:
                for _ in range(turns):
                    button(keys, "wheel-down", True)
                    button(keys, "wheel-down", False)
                time.sleep(0.5)
                before = (Path(tmp) / "out.wav").stat().st_size
                time.sleep(1)
                volumes.append(loud(Path(tmp) / "out.wav", before))
            assert 0.4 < volumes[1] / volumes[0] < 0.6, volumes
            shows(keys, shot, "blue", SECTION)
            time.sleep(3.2)
            assert share(keys, shot, "white") == 0
            point(keys, 640, 100)
            time.sleep(0.5)
            assert share(keys, shot, "white") > 0.01
            keys.type("q")
            time.sleep(1)
            assert share(keys, shot, "blue") == 0
            print("buttons, the bar and the wheel: PASS")
    server.shutdown()


if __name__ == "__main__":
    main()
