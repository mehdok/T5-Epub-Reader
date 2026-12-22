"""Build the C tests and generate small EPUB fixtures in a temporary directory."""

import os
from pathlib import Path
import random
import shlex
import string
import struct
import subprocess
import tempfile
import zipfile


TESTS = Path(__file__).resolve().parent
COMPONENT = TESTS.parent

CONTAINER = """<?xml version="1.0"?>
<c:container xmlns:c="urn:epub"><c:rootfiles>
<c:rootfile full-path="EPUB/ops/pkg.opf" media-type="application/oebps-package+xml"/>
</c:rootfiles></c:container>"""

PACKAGE = """<opf:package xmlns:opf="urn:opf" version="{version}">
<opf:spine><opf:itemref idref="id&quot;a"/><opf:itemref idref="skip" linear="no"/>
<opf:itemref idref="b"/></opf:spine>
<opf:manifest>
<opf:item media-type="application/xhtml+xml" href="../Text/chapter%20one.xhtml#c1" id="id&#34;a"/>
<opf:item media-type="application/xhtml+xml" href="../Text/second.xhtml" id="b"/>
</opf:manifest></opf:package>"""

CHAPTER = """<?xml version="1.0"?>
<!DOCTYPE html SYSTEM "unused.dtd">
<html xmlns="http://www.w3.org/1999/xhtml"><head><title>hidden</title></head><body>
<h1>Chapter 1</h1><p>Hello <em>beautiful</em> world &amp; friends!<br/>Yes &#x2014; café.</p>
<!-- ignore --><script><![CDATA[1 < 2]]></script><style>x</style><p><![CDATA[A < B]]></p>
</body></html>"""

SECOND_CHAPTER = "<html><body><p>Second <img alt='A&amp;B' src='dummy.png'/> chapter.</p></body></html>"


def write_fixture(path, method, version, chapter=CHAPTER, package=PACKAGE):
    with zipfile.ZipFile(path, "w", method) as archive:
        archive.comment = b"abc" * (10000 if method == zipfile.ZIP_STORED else 1)
        archive.writestr("META-INF/container.xml", CONTAINER)
        archive.writestr("EPUB/ops/pkg.opf", package.format(version=version))
        member = "EPUB/Text/chapter one.xhtml"
        archive.writestr(member, chapter)
        archive.writestr("EPUB/Text/second.xhtml", SECOND_CHAPTER)
        return archive.getinfo(member).header_offset


def run_tests(directory):
    stored = directory / "stored.epub"
    deflated = directory / "deflated.epub"
    large = directory / "large.epub"
    bad_crc = directory / "badcrc.epub"
    traversal = directory / "traversal.epub"
    bad_xml = directory / "badxml.epub"

    write_fixture(stored, zipfile.ZIP_STORED, "2.0")
    write_fixture(deflated, zipfile.ZIP_DEFLATED, "3.0")
    rng = random.Random(47)
    prose = "M" + "".join(rng.choice(string.ascii_letters) for _ in range(65535))
    write_fixture(large, zipfile.ZIP_DEFLATED, "3.0", f"<html><body><p>{prose}</p></body></html>")

    offset = write_fixture(bad_crc, zipfile.ZIP_STORED, "3.0")
    with bad_crc.open("r+b") as archive:
        archive.seek(offset + 26)
        name_size, extra_size = struct.unpack("<HH", archive.read(4))
        archive.seek(name_size + extra_size, os.SEEK_CUR)
        archive.write(b"x")

    write_fixture(traversal, zipfile.ZIP_DEFLATED, "3.0",
                  package=PACKAGE.replace("../Text", "../../../../Text"))
    write_fixture(bad_xml, zipfile.ZIP_DEFLATED, "3.0",
                  "<html><body><p>Unclosed paragraph</body></html>")

    links = """<item properties="cover nav" media-type="application/xhtml+xml" href="nav.xhtml" id="nav"/>
    <item media-type="application/x-dtbncx+xml" href="index.ncx" id="ncx"/>"""
    package = PACKAGE.replace("<opf:spine>", '<metadata><dc:title>Wind &amp; Sea</dc:title></metadata><opf:spine toc="ncx">').replace("<opf:manifest>", "<opf:manifest>" + links)
    chapter = """<html><body><p>Le café &amp; ice</p><h2 id="sét"> Heading</h2>
    <p>One <a name="mark"/>word</p><span id="empty"/></body></html>"""
    nav = """<html><body><nav epub:type="landmarks"><a href="../Text/second.xhtml">Skip</a></nav>
    <nav epub:type="toc"><ol><li><a href="../Text/chapter%20one.xhtml">First &amp; <em>last</em></a>
    <ol><li><a href="../Text/chapter%20one.xhtml#s%C3%A9t">Sub</a></li></ol></li>
    <li><a href="../Text/chapter%20one.xhtml#mark">Named</a></li>
    <li><a href="../Text/chapter%20one.xhtml#missing">Broken</a></li>
    <li><a href="../Text/chapter%20one.xhtml#empty">Empty</a></li>
    <li><a href="https://invalid.example/">External</a></li>
    <li><a href="../Text/second.xhtml">Second</a></li></ol></nav></body></html>"""
    ncx = """<ncx><navMap><navPoint><navLabel><text>One</text></navLabel>
    <content src="../Text/chapter%20one.xhtml"/><navPoint><navLabel><text>Two</text></navLabel>
    <content src="../Text/second.xhtml"/></navPoint></navPoint></navMap></ncx>"""
    for version in (2, 3):
        path = directory / f"nav{version}.epub"
        write_fixture(path, zipfile.ZIP_DEFLATED, str(version), chapter, package)
        with zipfile.ZipFile(path, "a") as archive:
            archive.writestr("EPUB/ops/nav.xhtml", nav if version == 3 else "<bad")
            archive.writestr("EPUB/ops/index.ncx", ncx)

    for version in (2, 3):
        props = 'properties="cover-image"' if version == 3 else ''
        tag = '<meta name="cover" content="art"/>' if version == 2 else ''
        cover = f'<item id="art" {props} href="../art%20work.jpg" media-type="image/jpeg"/>'
        opf = package.replace('</metadata>', '<dc:creator>  Ann &amp; Ben </dc:creator>' + tag + '</metadata>')
        opf = opf.replace('<opf:manifest>', '<opf:manifest>' + cover)
        path = directory / f"cover{version}.epub"
        write_fixture(path, zipfile.ZIP_DEFLATED, str(version), chapter, opf)
        with zipfile.ZipFile(path, "a") as archive:
            archive.writestr("EPUB/art work.jpg", b"sample")

    rich = directory / "rich.epub"
    write_fixture(rich, zipfile.ZIP_DEFLATED, "3.0", """<html><head>
        <link rel="stylesheet" href="style.css"/><style>.slant {font-style: italic}</style></head>
        <body><h2>Title</h2><p><strong>A<em>B</em></strong> C</p>
        <ol start="4"><li><p>Item</p><ul><li>Bullet</li></ul></li><li>Next</li></ol>
        <pre><code>  first\n\n\tsecond</code></pre><blockquote>Note</blockquote>
        <p class="slant test" style="text-decoration: underline">Styled</p>
        <img src="../art.png" alt="Diagram"/><figcaption>Caption</figcaption><hr/>
        <table><tr><th>Pin</th><td>12</td></tr></table>
        <a href="second.xhtml#target">Go</a><a href="https://example.org">External</a>
        </body></html>""")
    with zipfile.ZipFile(rich, "a") as archive:
        archive.writestr("EPUB/Text/style.css", "/* test */ p.test {font-weight:700}")
    executable = directory / "test_epub"
    compiler = shlex.split(os.environ.get("CC", "cc"))
    flags = shlex.split(os.environ.get("CFLAGS", ""))
    subprocess.run([
        *compiler, "-std=c17", "-Wall", "-Wextra", "-Werror", *flags,
        "-I", str(COMPONENT.parent / "app_types/include"), "-I", str(TESTS / "host_include"), "-I", str(COMPONENT / "include"),
        "-I", str(COMPONENT / "private_include"),
        *(COMPONENT / name for name in ("epub_module.c", "epub_rich.c", "epub_contents.c", "epub_zip.c", "epub_xml.c")),
        TESTS / "test_epub.c", "-lz", "-o", executable,
    ], check=True)
    subprocess.run([executable, stored, deflated, large, bad_crc, traversal, bad_xml, directory / "nav2.epub", directory / "nav3.epub",
                    directory / "cover2.epub", directory / "cover3.epub", rich], check=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="epub-test-") as directory:
        run_tests(Path(directory))
