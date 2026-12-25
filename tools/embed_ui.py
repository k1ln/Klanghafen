#!/usr/bin/env python3
"""The files of the UI folders as byte arrays in a C++ header. Run by CMake.

    embed_ui.py <header to write> <folder>...

A file in an earlier folder replaces one of the same name in a later one.
"""
import sys
from pathlib import Path


def main(out, folders):
    files = {}
    for folder in map(Path, folders):
        for path in sorted(folder.rglob("*")):
            name = path.relative_to(folder).as_posix()
            if path.is_file() and not any(part.startswith(".") for part in name.split("/")):
                files.setdefault(name, path)
    arrays, table = [], []
    for n, (name, path) in enumerate(files.items()):
        data = path.read_bytes()
        rows = ",\n".join(",".join(map(str, data[at:at + 32])) for at in range(0, len(data), 32))
        arrays.append(f"static const unsigned char ui_{n}[] = {{{rows}{',' if data else ''}0}};")
        table.append(f'    {{ "{name}", ui_{n}, sizeof ui_{n} - 1 }},')
    Path(out).parent.mkdir(parents=True, exist_ok=True)
    Path(out).write_text("\n".join([
        "// Generated from the UI folders.", "#include <cstddef>", *arrays,
        "struct UiFile { const char* path; const unsigned char* data; std::size_t size; };",
        "static const UiFile uiFiles[] = {", *table, "};", ""]), encoding="utf-8")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
