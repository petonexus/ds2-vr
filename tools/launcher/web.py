"""The page and its JSON endpoints, served on this PC alone.

A request is answered only when its Host header is this address (what a page from another site, brought here by DNS
rebinding, cannot fake), and a POST only with the token of this launch, which the page carries in itself. A click can
only ask for what the launcher does: a scene is one of the lab's, and no word of a request becomes part of a command.
"""
import hmac
import json
import re
import secrets
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import machine
import run_files
from launcher import app, calls, obs

PAGE = Path(__file__).with_name("page.html")
LOOK = Path(__file__).with_name("page.css")
PORTUGUESE = Path(__file__).with_name("ui_pt_br.json")
BODY = 4096  # the largest body a click has
DRAIN = 65536  # read this much of any request before answering it, or a refusal can be lost to a reset connection
POLICY = ("default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; font-src 'self'; connect-src 'self'; "
          "frame-ancestors 'none'")
WEIGHTS = {"Thin": 100, "ExtraLight": 200, "Light": 300, "Regular": 400, "Medium": 500, "SemiBold": 600, "Bold": 700,
           "ExtraBold": 800, "Black": 900}
METHOD = {"/": "GET", "/api/state": "GET", "/api/open": "POST", "/api/close": "POST", "/api/rehearsal": "POST",
          "/api/review": "POST",
          "/api/fit": "POST", "/api/development": "POST", "/api/choice": "POST", "/api/shaders": "POST"}
FONT = re.compile(r"/font/(\d{3})\.ttf")


def find_fonts(settings):
    """{weight: file} of Barlow Condensed, the type of the panel in the headset, from where the build keeps what it downloads:
    the lab's own folder, and the build folder of this checkout."""
    found = {}
    for folder in (machine.lab_dir(machine.ROOT, settings) / "deps", machine.build_dir(machine.ROOT, settings) / "dev" / "deps"):
        for path in sorted(folder.glob("barlow-condensed-*/BarlowCondensed-*.ttf")):
            if weight := WEIGHTS.get(path.stem.partition("-")[2]):
                found.setdefault(weight, path)
    return found


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        self.serve("GET")

    def do_POST(self):
        self.serve("POST")

    def reply(self, status, body, kind="application/json"):
        body = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        for name, value in (("Content-Type", kind), ("Content-Length", len(body)), ("Cache-Control", "no-store"),
                            ("X-Content-Type-Options", "nosniff"), ("Content-Security-Policy", POLICY)):
            self.send_header(name, str(value))
        try:
            self.end_headers()
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionAbortedError, ConnectionResetError):
            # Closing or reloading the page can cancel a status poll while the reply is on its way.
            self.close_connection = True

    def refuse(self, status, why):
        self.reply(status, {"ok": False, "why": why})

    def serve(self, method):
        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            length = -1
        body = self.rfile.read(min(max(length, 0), DRAIN))
        server, path = self.server, self.path
        if self.headers.get("Host") != server.host:
            return self.refuse(403, "this launcher answers on its own address only")
        if path in METHOD and METHOD[path] != method:
            return self.refuse(405, "not that way")
        if path == "/":
            return self.reply(200, self.page(), "text/html; charset=utf-8")
        if path == "/api/state":
            return self.reply(200, server.launcher.state())
        if method == "GET" and (found := FONT.fullmatch(path)) and int(found[1]) in server.fonts:
            return self.reply(200, server.fonts[int(found[1])].read_bytes(), "font/ttf")
        if path not in METHOD:
            return self.refuse(404, "there is nothing here")
        if not hmac.compare_digest((self.headers.get("X-Launcher-Token") or "").encode(), server.token.encode()):
            return self.refuse(403, "this page is not the one of this launch: reload it")
        if path == "/api/close":
            return self.reply(200, server.launcher.close())
        if length > BODY:
            return self.refuse(413, "too much")
        try:
            data = json.loads(body)
        except ValueError:
            data = None
        if not isinstance(data, dict):
            return self.refuse(400, "a click is a JSON object")
        if path == "/api/review":
            return self.reply(200, server.launcher.mark_review(data))
        if path == "/api/rehearsal":
            return self.reply(200, server.launcher.load_rehearsal(data.get("id"), data.get("language"), data.get("run")))
        if path == "/api/fit":
            return self.reply(200, server.launcher.set_fit(data.get("key"), data.get("value")))
        if path == "/api/development":
            return self.reply(200, server.launcher.set_development(data.get("on")))
        if path == "/api/shaders":
            return self.reply(200, server.launcher.prepare_shaders())
        if path == "/api/choice":
            return self.reply(200, server.launcher.set_choice(data.get("mode"), data.get("quality"), data.get("picture"),
                                                               data.get("preferred_hz"), data.get("triple_72")))
        if data.get("confirm") is not True:
            return self.reply(200, {"ok": False, "why": "opening the game needs the click that confirms it"})
        if not isinstance(data.get("record"), bool):
            return self.reply(200, {"ok": False, "why": "recording is yes or no"})
        if any(name in data for name in ("ofxr", "flow", "tracking")):
            return self.reply(200, {"ok": False, "why": "Refresh the launcher. OFXR is managed externally."})
        quality = data.get("quality", "standard")
        if not isinstance(quality, str) or quality not in calls.HEIGHTS:
            return self.reply(200, {"ok": False, "why": "choose a listed eye resolution"})
        self.reply(200, server.launcher.open(data.get("scene"), data["record"], quality=quality,
                                             picture=data.get("picture", 0), half_rate=data.get("half_rate", False),
                                             advanced_graphics=data.get("advanced_graphics", False),
                                             rehearsal=data.get("rehearsal"),
                                             own_frames=data.get("own_frames", False),
                                             triple_72=data.get("triple_72", False),
                                             measure=data.get("measure", False)))

    def page(self):
        fonts = "".join(f"@font-face{{font-family:'Barlow Condensed';font-weight:{weight};src:url(/font/{weight}.ttf)}}"
                        for weight in sorted(self.server.fonts))
        copy = json.loads(PORTUGUESE.read_text(encoding="utf-8"))
        return (PAGE.read_text(encoding="utf-8").replace("{{TOKEN}}", self.server.token)
                .replace("{{LANGUAGE}}", self.server.launcher.language())
                .replace("/*PORTUGUESE*/", json.dumps(copy)[1:-1].replace("<", "\\u003c"))
                .replace("/*FONTS*/", fonts).replace("/*LOOK*/", LOOK.read_text(encoding="utf-8")).encode())


class Server(ThreadingHTTPServer):
    def __init__(self, launcher, token, fonts):
        super().__init__(("127.0.0.1", 0), Handler)  # a free port, on this PC alone
        self.launcher, self.token, self.fonts = launcher, token, fonts

    @property
    def host(self):
        return f"127.0.0.1:{self.server_port}"


def make(settings):
    """Bind only to this PC, with a token for this launch and access to this lab's OBS recorder."""
    password = settings.get("obs_password")
    lab, exe = machine.lab_dir(machine.ROOT, settings), machine.game_record()["game"]["exe"]
    launcher = app.Launcher(lab, calls.Calls(), obs.Recorder(password if isinstance(password, str) else None),
                            screen_lock=settings.get("screen_lock"), default_scene=settings.get("launcher_scene"),
                            default_half_rate=settings.get("launcher_half_rate"),
                            exe=Path(settings["game_dir"]) / exe if settings.get("game_dir") else None,
                            build=lambda: run_files.sign(machine.ROOT))
    launcher.recover()
    return Server(launcher, secrets.token_urlsafe(24), find_fonts(settings))
