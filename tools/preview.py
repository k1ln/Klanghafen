"""The web server of "hafen dev": the editor and preview page (web/preview), the current wasm, and
the plugin's source files. It listens on this computer only.

It writes files, and a build runs what was written, so other web pages must not reach it:
a request has to name this computer as its host (no DNS rebinding), and a change also needs the
X-Hafen header, which a page of another origin cannot send without permission we never give.
"""
import json
import os
import re
import shutil
import threading
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

import manifest  # tools/manifest.py: reads plugin.json

ROOT = Path(__file__).resolve().parent.parent

# What the editor lists and may change.
TEXT = {".c", ".h", ".cpp", ".hpp", ".cc", ".d", ".nim", ".zig", ".go", ".rs", ".ts", ".dsp",
        ".html", ".css", ".js", ".json", ".toml", ".mod", ".md", ".txt", ".svg", ".lib"}
LIMIT = 1 << 20  # bytes of one file


class Build:
    """What the page shows about the last build."""

    def __init__(self, folder):
        self.folder = folder
        self.state = {"n": 0, "ok": True, "log": "", "problems": []}

    def done(self, ok, log):
        self.state = {"n": self.state["n"] + 1, "ok": ok, "log": "" if ok else log[-20000:],
                      "problems": [] if ok else problems(self.folder, log)}


# Where compilers name the place of an error, in the order they are tried.
DRIVE = r"(?:[A-Za-z]:(?=[\\/]))?"  # Windows: the colon of C:\ is part of the file
PLACES = [
    r"^(?P<file>" + DRIVE + r"[^\s:()][^:()]*)\((?P<line>\d+)(?:,\s*(?P<column>\d+))?\):?\s*(?P<message>.*)",  # D, Nim
    r"^\s*-->\s*(?P<file>" + DRIVE + r"[^:]+):(?P<line>\d+):(?P<column>\d+)",  # Rust: the message is above
    r"\bin (?P<file>[^\s()]+)\((?P<line>\d+),(?P<column>\d+)\)",  # AssemblyScript: the same
    r"^(?P<file>" + DRIVE + r"[^\s:][^:]*?):(?P<line>\d+):(?P<column>\d+):\s*(?P<message>.*)",  # C, C++, Zig, Go
    r"^(?P<file>" + DRIVE + r"[^\s:][^:]*?):(?P<line>\d+)\s*:\s*(?P<message>ERROR.*)",  # Faust
    r"^plugin\.json: (?P<message>.*)",
]


def problems(folder, log):
    """The errors in a build log that point into the plugin's folder, for the editor and VS Code."""
    found, headline = [], ""
    for line in log.splitlines():
        line = re.sub(r"\x1b\[[0-9;]*m", "", line)
        if re.match(r"\s*(error|ERROR|warning|Error)\b", line):
            headline = line.strip()
        for pattern in PLACES:
            match = re.search(pattern, line)
            if not match:
                continue
            at = match.groupdict()
            message = (at.get("message") or "").strip() or headline or "error"
            if message.lower().startswith(("note:", "hint:")):
                break
            name = at.get("file") or "plugin.json"
            file = locate(folder, name)
            if file:
                warning = message.lower().startswith("warning")
                problem = {"file": file, "line": int(at.get("line") or 1),
                           "column": int(at.get("column") or 1), "warning": warning,
                           "message": re.sub(r"^(error|warning)\s*:\s*", "", message, flags=re.I)}
                if problem not in found:
                    found.append(problem)
            break
    return found[:50]


def locate(folder, name):
    """The file a compiler means, relative to the plugin's folder, or None if it is elsewhere."""
    path = Path(name)
    # AssemblyScript names an outside folder relative to where it ran: ../../../home/...
    rooted = Path(re.sub(r"^(\.\./)+", "/", name))
    for base in ([path] if path.is_absolute() else [folder / path, folder / "src" / path, rooted]):
        try:
            resolved = base.resolve()
        except OSError:
            continue
        if resolved.is_relative_to(folder) and resolved.is_file():
            return resolved.relative_to(folder).as_posix()
    return None


def files(folder):
    """The plugin's text files: relative path -> time of the last change."""
    found = {}
    for at, folders, names in os.walk(folder):
        folders[:] = sorted(f for f in folders
                            if f not in ("target", "node_modules") and not f.startswith("."))
        for name in sorted(names):
            path = Path(at) / name
            if name.startswith(".") or name == "Cargo.lock" or path.suffix not in TEXT:
                continue
            try:
                if path.stat().st_size <= LIMIT and path.resolve().is_relative_to(folder):
                    found[path.relative_to(folder).as_posix()] = str(path.stat().st_mtime_ns)
            except OSError:  # an editor is replacing it
                pass
    return found


def inside(folder, path):
    """folder/path, or None if that is not a file in the folder."""
    wanted = (folder / path).resolve()
    return wanted if wanted.is_relative_to(folder) and wanted.is_file() else None


def serve(folder, live, port, build):
    """Starts the server in the background. Returns its address, or raises OSError."""
    ui_folders = [folder / "ui", ROOT / "ui"]  # the plugin's own page first, as in the plugin
    ace = ROOT / "build" / "tools" / "ace" / "src-min-noconflict"
    writing = threading.Lock()

    class Handler(SimpleHTTPRequestHandler):
        extensions_map = {**SimpleHTTPRequestHandler.extensions_map, ".js": "text/javascript"}

        def __init__(self, *args, **kwargs):
            super().__init__(*args, directory=str(ROOT / "web" / "preview"), **kwargs)

        def translate_path(self, path):
            path = path.split("?")[0]
            for prefix, folders in (("/ui/", ui_folders), ("/ace/", [ace])):
                if path.startswith(prefix):
                    wanted = unquote(path[len(prefix):]) or "index.html"
                    for place in folders:
                        if found := inside(place.resolve(), wanted):
                            return str(found)
                    return str(ROOT / "ui" / "not-found")
            return super().translate_path(path)

        def local(self):
            host = urlsplit("//" + self.headers.get("Host", "")).hostname
            if host in ("127.0.0.1", "localhost"):
                return True
            self.send_error(403, "only for this computer")
            return False

        def do_GET(self):
            if not self.local():
                return
            url = urlsplit(self.path)
            path = url.path
            if path == "/ui/stamp":
                stamp = max((f.stat().st_mtime_ns for ui in ui_folders for f in ui.rglob("*")), default=0)
                self.reply(str(stamp).encode(), "text/plain")
            elif path == "/version":
                self.reply(str(live.stat().st_mtime_ns).encode(), "text/plain")
            elif path == "/dsp.wasm":
                self.reply(live.read_bytes(), "application/wasm")
            elif path == "/plugin.json":
                try:
                    self.json(manifest.load(folder))
                except SystemExit as error:  # what is wrong with it
                    self.send_error(500, "plugin.json", str(error))
            elif path == "/files":
                self.json({"folder": str(folder), "files": files(folder),
                           "ownWindow": (folder / "ui" / "index.html").is_file()})
            elif path == "/file":
                name = parse_qs(url.query).get("path", [""])[0]
                if name not in files(folder):
                    self.send_error(404)
                    return
                file = folder / name
                stamp = str(file.stat().st_mtime_ns)
                self.json({"text": file.read_text(encoding="utf-8", errors="replace"), "stamp": stamp})
            elif path == "/build":
                self.json(build.state)
            else:
                super().do_GET()

        def do_POST(self):
            if not self.local():
                return
            if self.headers.get("X-Hafen") != "1":
                self.send_error(403, "not from the editor")
                return
            url = urlsplit(self.path)
            if url.path == "/own-window":  # a copy of the default page, to change
                target = folder / "ui" / "index.html"
                with writing:
                    if not target.exists():
                        target.parent.mkdir(exist_ok=True)
                        shutil.copyfile(ROOT / "ui" / "index.html", target)
                self.json({"ok": True})
            elif url.path == "/file":
                self.save(parse_qs(url.query))
            else:
                self.send_error(404)

        def save(self, query):
            """Writes an existing file. "stamp" is the time of the text the editor started from:
            if the file has changed since (another editor, an AI), nothing is written."""
            name, stamp = query.get("path", [""])[0], query.get("stamp", [""])[0]
            length = int(self.headers.get("Content-Length") or 0)
            if not 0 <= length <= LIMIT:
                self.send_error(413)
                return
            text = self.rfile.read(length)
            with writing:
                known = files(folder)
                if name not in known:
                    self.send_error(404)
                elif stamp and stamp != known[name]:
                    self.send_error(409, "changed on disk")
                else:
                    file = (folder / name).resolve()
                    part = file.with_name(f".{file.name}.part")  # builds ignore dot files
                    part.write_bytes(text)
                    shutil.copymode(file, part)
                    os.replace(part, file)
                    self.json({"stamp": str(file.stat().st_mtime_ns)})

        def json(self, value):
            self.reply(json.dumps(value).encode(), "application/json")

        def reply(self, body, kind):
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def end_headers(self):
            self.send_header("Cache-Control", "no-store")
            super().end_headers()

        def log_message(self, *args):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return f"http://127.0.0.1:{server.server_address[1]}"
