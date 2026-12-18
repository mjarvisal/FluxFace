"""Generate flash-resident HTTP responses and an uncompressed first-boot seed."""
import gzip
import json
import mimetypes
import sys
from pathlib import Path
from urllib.parse import quote

mime = {".html": "text/html; charset=utf-8", ".css": "text/css",
        ".js": "application/javascript", ".json": "application/json",
        ".woff": "font/woff", ".woff2": "font/woff2", ".ico": "image/x-icon"}
output, root, *sources = map(Path, sys.argv[1:])
root = root.resolve()
if root / "config.json" not in [source.resolve() for source in sources]:
    raise ValueError("Missing factory config.json")
lines = ['#include "web_assets.h"']
entries = []
total = 0
for index, source in enumerate(sources):
    relative = source.resolve().relative_to(root)
    if any(part.startswith(".") for part in relative.parts) or relative.as_posix() in ("prices.json", "debug.log"):
        continue
    data = source.read_bytes()
    if source.suffix == ".json":
        json.loads(data)
    if relative.as_posix() == "config.json":
        name = "default_config"
        if len(data) >= 2048:
            raise ValueError("Default configuration exceeds firmware buffer")
    else:
        name = f"asset_{index}"
        data = gzip.compress(data, compresslevel=9, mtime=0)
        path = quote(relative.as_posix())
        content_type = mime.get(source.suffix.lower()) or mimetypes.guess_type(path)[0] or "application/octet-stream"
        entries.append(f'    {{"/{path}", "{content_type}", {name}, sizeof({name})}},')
    total += len(data)
    lines.append(f"const unsigned char {name}[] = {{")
    for pos in range(0, len(data), 24):
        lines.append("    " + ", ".join(map(str, data[pos:pos + 24])) + ",")
    lines.append("};")
lines.extend(["const size_t default_config_size = sizeof(default_config);",
              "const web_asset_t web_assets[] = {", *entries, "    {0}", "};"])
output.write_text("\n".join(lines) + "\n", encoding="ascii")
print(f"Embedded UI and factory configuration: {total} bytes")
