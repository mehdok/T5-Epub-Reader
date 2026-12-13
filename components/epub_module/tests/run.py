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

    executable = directory / "test_epub"
    compiler = shlex.split(os.environ.get("CC", "cc"))
    flags = shlex.split(os.environ.get("CFLAGS", ""))
    subprocess.run([
        *compiler, "-std=c17", "-Wall", "-Wextra", "-Werror", *flags,
        "-I", str(TESTS / "host_include"), "-I", str(COMPONENT / "include"),
        "-I", str(COMPONENT / "private_include"),
        *(COMPONENT / name for name in ("epub_module.c", "epub_zip.c", "epub_xml.c")),
        TESTS / "test_epub.c", "-lz", "-o", executable,
    ], check=True)
    subprocess.run([executable, stored, deflated, large, bad_crc, traversal, bad_xml], check=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="epub-test-") as directory:
        run_tests(Path(directory))
