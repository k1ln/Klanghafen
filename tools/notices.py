#!/usr/bin/env python3
"""notices.py OUT NAME=FILE ...

Writes the one license file that goes into every built plugin: the texts of everything that is
compiled into it. NAME=FILE adds FILE under that name; FILE may be a header that holds the text,
given as FILE:FIRST LINE OF THE TEXT:LINE AFTER IT."""
import re
import sys
from pathlib import Path

HEAD = """Licenses of the software in this plugin.

Wasmtime is built from many Rust libraries, under the MIT or Apache-2.0 licenses; they are listed
in its sources at https://github.com/bytecodealliance/wasmtime.

VST is a registered trademark of Steinberg Media Technologies GmbH. Audio Units is a trademark of
Apple Inc. AAX and Pro Tools are trademarks of Avid Technology, Inc.
"""


def microsoft(text):
    """The WebView2 loader's license, out of the header that carries the loader."""
    found = re.search(r"Copyright \(C\) Microsoft Corporation.*?POSSIBILITY OF SUCH DAMAGE\.", text, re.S)
    if not found:
        sys.exit("notices.py: the WebView2 license is not where it was")
    return "\n".join(line.strip(" |") for line in found.group(0).splitlines())


def main():
    out, parts = Path(sys.argv[1]), [HEAD]
    for argument in sys.argv[2:]:
        name, _, file = argument.partition("=")
        text = Path(file).read_text(encoding="utf-8-sig", errors="replace")
        if name.startswith("Microsoft"):
            text = microsoft(text)
        parts.append(f"{'=' * 78}\n{name}\n{'=' * 78}\n\n{text.strip()}\n")
    text = "\n".join(parts)
    out.parent.mkdir(parents=True, exist_ok=True)
    if not out.exists() or out.read_text(encoding="utf-8") != text:  # nothing rebuilt for no reason
        out.write_text(text, encoding="utf-8")


if __name__ == "__main__":
    main()
