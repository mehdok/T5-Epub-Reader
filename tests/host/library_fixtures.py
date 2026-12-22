"""Generate two small EPUBs with different identities in the host test directory."""
import struct
import zipfile
import zlib


def chunk(kind, payload):
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload))


png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 3, 8, 0, 0, 0, 0))
       + chunk(b"IDAT", zlib.compress(b"\0\0\0\0\x80\x80\0\xff\xff")) + chunk(b"IEND", b""))
for filename, title in [("one.epub", "Wind &amp; Sea"), ("two.epub", "Apple")]:
    with zipfile.ZipFile(filename, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="package.opf"/></rootfiles></container>')
        art = ""
        if filename == "one.epub":
            z.writestr("cover.png", png)
            art = '<item properties="cover-image" href="cover.png" id="art" media-type="image/png"/>'
        z.writestr("package.opf", f"""<package><metadata><dc:title>{title}</dc:title>
            <dc:creator>Ann Walker</dc:creator></metadata><manifest>{art}
            <item href="chapter.xhtml" id="text" media-type="application/xhtml+xml"/>
            <item properties="nav" href="nav.xhtml" id="nav" media-type="application/xhtml+xml"/>
            </manifest><spine><itemref idref="text"/></spine></package>""")
        z.writestr("chapter.xhtml", '<html><body><p id="start">A passage</p></body></html>')
        z.writestr("nav.xhtml", '<html><nav epub:type="toc"><ol><li><a href="chapter.xhtml#start">Beginning</a></li></ol></nav></html>')


# RGB exceeds the full-bitmap limit. RGBA exercises transparency. Each
# constant-color row uses a different PNG predictor and crosses IDAT chunks.
for name, width, height, color, pixel in [
    ("large.png", 1600, 2400, 2, bytes([51]*3)),
    ("alpha.png", 256, 384, 6, bytes([0, 0, 0, 102])),
]:
    lines = []
    for y in range(height):
        mode = y % 5
        zero = bytes(len(pixel))
        first = [pixel, pixel, zero, bytes(v-v//2 for v in pixel), zero][mode]
        lines.append(bytes([mode]) + first + (pixel if not mode else zero)*(width-1))
    data = zlib.compress(b"".join(lines))
    header = struct.pack(">IIBBBBB", width, height, 8, color, 0, 0, 0)
    with open(name, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                   + chunk(b"IDAT", data[:17]) + chunk(b"IDAT", data[17:]) + chunk(b"IEND", b""))

with zipfile.ZipFile("technical.epub", "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="package.opf"/></rootfiles></container>')
    z.writestr("package.opf", """<package><manifest>
        <item properties="nav" href="toc.xhtml" id="toc" media-type="application/xhtml+xml"/>
        <item href="a.xhtml" id="a" media-type="application/xhtml+xml"/>
        <item href="b.xhtml" id="b" media-type="application/xhtml+xml"/>
        </manifest><spine><itemref idref="a"/><itemref idref="b"/></spine></package>""")
    z.writestr("toc.xhtml", '<html><nav epub:type="toc"><ol><li><a href="a.xhtml#heading">Heading</a></li><li><a href="b.xhtml#go">Destination</a></li></ol></nav></html>')
    z.write("alpha.png", "art.png")
    z.writestr("a.xhtml", """<html><body><img src="art.png" alt="Board"/>
        <a href="b.xhtml#go">Jump</a><figcaption>Figure one</figcaption>
        <h1 id="heading">Test heading</h1><ol><li>One</li><li>Two</li></ol><hr/>
        <pre>  a\n\n    b\n\tc</pre><p>legacy passage</p>"""
        + "<p>Example with <strong>bold</strong> and <em>italic</em> words.</p>" * 32
        + '<table><tr><th>Pin</th><th>Signal</th></tr><tr><td>12</td><td>Clock</td></tr></table>'
        + '<img src="missing.png" alt="Image description"/></body></html>')
    z.writestr("b.xhtml", '<html><body><p>Before</p><p id="go">Destination</p></body></html>')
