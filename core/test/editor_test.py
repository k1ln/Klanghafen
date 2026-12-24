"""The server behind "hafen dev" (tools/preview.py): what it lets a page do, and what it reads out
of a build log. No build and no browser.      python3 core/test/editor_test.py
"""
import json
import sys
import tempfile
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import preview  # noqa: E402

failed = []


def check(what, ok):
    print(("ok    " if ok else "FAIL  ") + what)
    if not ok:
        failed.append(what)


with tempfile.TemporaryDirectory() as temporary:
    top = Path(temporary).resolve()
    folder = top / "plugin"
    (folder / "src").mkdir(parents=True)
    (folder / "src" / "lib.rs").write_text("one\n")
    (folder / ".hidden.c").write_text("x")
    (top / "secret.c").write_text("not the plugin's")
    build = preview.Build(folder)
    address = preview.serve(folder, top / "none.wasm", 0, build)

    def ask(path, body=None, **headers):
        """(status, text) of a GET, or of a POST if there is a body."""
        request = urllib.request.Request(address + path, data=body, headers=headers)
        try:
            with urllib.request.urlopen(request, timeout=10) as response:
                return response.status, response.read().decode()
        except urllib.error.HTTPError as error:
            return error.code, ""

    own = {"X-Hafen": "1"}
    listed = json.loads(ask("/files")[1])["files"]
    check("lists the plugin's files, not hidden ones", list(listed) == ["src/lib.rs"])
    check("reads a file", json.loads(ask("/file?path=src/lib.rs")[1])["text"] == "one\n")
    for path in ("../secret.c", "%2e%2e/secret.c", str(top / "secret.c"), ".hidden.c"):
        check(f"does not read {path[-20:]}", ask(f"/file?path={path}")[0] == 404)
        check(f"does not write {path[-20:]}", ask(f"/file?path={path}", b"changed", **own)[0] == 404)
    check("the file outside is as it was", (top / "secret.c").read_text() == "not the plugin's")

    save = "/file?path=src/lib.rs"
    check("refuses a change without its header", ask(save, b"two\n")[0] == 403)
    check("refuses another host name", ask("/files", Host="evil.example")[0] == 403)
    check("refuses a change for another host name", ask(save, b"two\n", Host="evil.example", **own)[0] == 403)
    check("refuses a change made from an old text", ask(f"{save}&stamp=1", b"two\n", **own)[0] == 409)
    check("none of those wrote", (folder / "src" / "lib.rs").read_text() == "one\n")
    check("saves", ask(f"{save}&stamp={listed['src/lib.rs']}", b"two\n", **own)[0] == 200
          and (folder / "src" / "lib.rs").read_text() == "two\n")
    check("serves no file next to the page", ask("/../../hafen")[0] == 404)

    (folder / "a.c").write_text("")
    for what, line, file in (
            ("C", f"{folder}/a.c:3:7: error: bad", "a.c"),
            ("D", "a.c(3): Error: bad", "a.c"),
            ("Nim", f"{folder}/a.c(3, 7) Error: bad", "a.c"),
            ("Go", "./a.c:3:7: bad", "a.c"),
            ("Faust", "a.c:3 : ERROR : bad", "a.c"),
            ("Rust", "error[E1]: bad\n  --> src/lib.rs:3:7", "src/lib.rs"),
            ("AssemblyScript", "ERROR TS1: bad\n └─ in a.c(3,7)", "a.c"),
            # AssemblyScript names a folder elsewhere relative to where it ran (no drive letters there).
            *([("AssemblyScript outside", f"ERROR TS1: bad\n └─ in ../..{folder}/a.c(3,7)", "a.c")]
              if folder.as_posix().startswith("/") else [])):
        found = preview.problems(folder, line)
        check(f"{what}: file, line and message", len(found) == 1 and found[0]["file"] == file
              and found[0]["line"] == 3 and "bad" in found[0]["message"])
    check("nothing from files outside the plugin", not preview.problems(folder, f"{top}/secret.c:1:1: error: x"))

sys.exit(bool(failed))
