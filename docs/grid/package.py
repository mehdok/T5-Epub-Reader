"""Package the host renderer's portrait frames into an offline preview."""
import base64
import json
from pathlib import Path
import struct
import sys
import zlib


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag+data))


def png(frame):
    assert len(frame) == 540*960
    rows = b"".join(b"\0"+frame[i:i+540] for i in range(0, len(frame), 540))
    header = struct.pack(">IIBBBBB", 540, 960, 8, 0, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


folder = Path(sys.argv[1])
frames = []
with (folder/"frames.raw").open("rb") as source:
    for count in (2, 4):
        for mode in ("gray", "dither"):
            for focus in range(count+3):
                image = png(source.read(540*960))
                if not focus:
                    (folder/f"{mode}-{count}.png").write_bytes(image)
                frames.append(base64.b64encode(image).decode("ascii"))
    assert not source.read(1)
template = Path(__file__).with_name("preview.html").read_text()
result = folder/"library-grid.html"
result.write_text(template.replace("/*FRAMES*/", json.dumps(frames)))
print(result)
