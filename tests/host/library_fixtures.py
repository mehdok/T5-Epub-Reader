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
