# microSD storage and library capacity

The firmware mounts a FAT32 card at `/sdcard`. On a computer, open the card itself to find `books` and `reader`. **Back up both directories** if you want to keep your books, positions and preferences. The generated `reader/cache/` directory is disposable.

## Files the current firmware writes

```text
/                              Card root
├── books/
│   ├── Dune.epub              Original EPUB
│   ├── Foundation.epub
│   ├── Manual.epb             Prepared PDF
│   └── .upload-12345.part     Temporary web upload
└── reader/
    ├── session.rd0            Alternating session records
    ├── session.rd1
    ├── a3f82b10.rd0           Alternating positions for one book
    ├── a3f82b10.rd1
    ├── cache/
    │   ├── library.idx
    │   ├── covers/a3f82b10.bin
    │   ├── toc/a3f82b10.bin
    │   ├── chapters/af3b182d/00000000.bin
    │   ├── figures/3bf0129c.bin
    │   └── write.tmp          Only during writes or after interruption
    └── b472ce91.rd1           First saved position for another book
```

Names and keys above are examples. The firmware creates records as needed. A single slot is normal after the first save.

| Data | Current behavior |
| --- | --- |
| Books | Put EPUBs and prepared PDFs directly under `books/`. The device ignores subdirectories, dot files and extensions other than `.epub` and `.epb` (case insensitive). |
| Uploads | The web server writes a hidden part file, flushes it, checks the first chapter or PDF index and first page and renames it to the final name. An interrupted transfer may leave a part file. Remove abandoned part files only with the device off. |
| Session | The current v10 record holds the selected path, reading or library state, resume preference, idle timeout, menu and book refresh settings, global typography, library preferences, reading orientation and header choices. Version 10 adds the default PDF orientation (0 use import, 1 portrait, 2 left, 3 right). Older sessions use the import orientation. Version 9 appends a 32-bit flag before the CRC (0 Auto, 1 Off) for the busy indicator. Older records default to Auto. Version 8 adds three 32-bit values for progress, battery and chapter title before the CRC. The reader maps progress ID 3 to Off and all other valid IDs to On. It saves (3, 3, 0) for Off and (0, 0, 0) for On. Older versions default to On. Version 7 appends a 32-bit orientation field before the CRC (0 portrait, 1 landscape left, 2 landscape right). Versions 1–6 open in portrait. Sessions from versions 1–5 default to List, grayscale covers, filename order and visible progress. |
| Per-book progress | Each EPUB v1 record stores a zero-based linear spine index and a 32-bit byte offset. Bit 31 identifies nonzero offsets in the rich chapter stream. The lower bits locate the passage. Repagination uses that offset to find the passage. |
| Temporary data | Rendered pages live in RAM. The card caches parsed chapters with section offsets, metadata, thumbnails, contents and grayscale figures. |

[Settings storage](../components/settings/settings.c) alternates slots by sequence number, flushes writes and checks the CRC on load. The highest valid sequence wins. Keep both slots so the older one can recover a torn write. These are binary firmware records. Editing them as text can invalidate them.

The eight hexadecimal digits in a progress filename come from a CRC32 over the full device path and, when available, the file size and modification time. A rename, a changed timestamp or a replacement may make the book appear new. Web edits invalidate the old cache entry and leave the old progress records in place. Restoring a backup with the same path, size and timestamp helps preserve the association. CRC32 collisions are possible.

On first opening a nonzero legacy position, the reader counts non-whitespace bytes before the old offset and finds the corresponding position in the formatted stream. Extra indentation and structural markers do not contribute to this count. This preserves a passage approximately when page boundaries change. The next successful display saves the translated checkpoint. Back up the `reader` records before downgrading firmware because older versions cannot interpret tagged positions.

## How the library loads

The [library manager](../components/library_manager/include/library_manager.h) uses the directory as the source of truth. When resuming a book it checks the saved path and opens that file directly. Returning to the library triggers the deferred scan. If the file is missing or fails to open, the reader scans the directory and shows the library.

A scan enumerates eligible files, sorts paths case-insensitively and reads the binary index sequentially. Only records matching a current path are used. The coordinator asks for five list entries or four grid tiles at a time. For each new row the manager checks file size and modification time before trusting metadata, loads progress separately and reads or generates a thumbnail. It reserves five thumbnails in PSRAM (121,500 bytes) so wheel movement within the page avoids repeat decoding. The navigation index loads only when you select Table of contents. Filename, title and author sorting and substring search are available through the C API. Settings → Library exposes all three sort orders. Search is available through the C API. Searching or sorting by metadata can cause additional EPUB reads.

The catalog grows with available PSRAM. Each entry needs roughly 560 bytes plus allocator and pointer overhead. The manager stops adding entries when free PSRAM falls below 3 MiB or allocation fails. Full paths must fit 280 bytes including the terminator. An incomplete scan displays **Partial list** and preserves the existing index. The web manager enumerates files independently during exclusive access to the card. Leaving Wi-Fi triggers a rescan.

## Binary cache formats

See [cache.c](../components/library_manager/cache.c) for the serializer. Integers are unsigned little-endian. Each block ends with a four-byte CRC32 of that block's payload. String widths include a terminating zero. The identity occupies 288 bytes with the full device path in 280 bytes, file size in four bytes and modification time in four bytes. Asset filenames use the eight-digit hexadecimal CRC32 of the path without its terminator followed by size and modification time. The header verifies the full identity on read.

| File under `reader/cache/` | Layout including checksums |
| --- | --- |
| `library.idx` | 12-byte header with ASCII `LIB`, version byte 1 and record count. Each 549-byte record holds identity, title (160), first creator (96), cover flag (1) and CRC (4). Only indexed books have records. |
| `covers/<key>.bin` | 296-byte header with `IMG`, version 2, identity and CRC. A 24,300-byte bitmap plus CRC follows. Each of 270 rows has 180 grayscale pixels packed two per byte, left pixel in the high nibble. |
| `toc/<key>.bin` | 296-byte header with `TOC`, version 1, identity and CRC. A 170-byte block holds title, count, numbered and truncated flags and CRC. Each 265-byte entry holds label (160), fragment (96), spine index (4), nesting flag (1) and CRC (4). The reader matches fragments against the active chapter’s anchor list. |

### Parsed chapters

The reader caches each nonempty, fully parsed chapter on first use in `reader/cache/chapters/<book-key>/<chapter>.bin`. The directory key is CRC32 of the entire 288-byte encoded book identity. The filename is the zero-based spine index as eight hexadecimal digits. A new path, file size or modification time changes the identity. If you manually replace a file while preserving all three, clear the disposable cache. Web edits invalidate the old chapter files.

The `CHP` v1 format uses four CRC-protected blocks.

1. The four-byte signature and version followed by the book identity.
2. Six little-endian 32-bit values giving the chapter index, UTF-8 byte length, run count, anchor count, resource count and metadata byte length.
3. Normalized text without a trailing NUL.
4. Style runs (12 bytes each), anchors (32-bit text offset and 96-byte name), then resources. Each resource has 32-bit start and end offsets, a one-byte image flag and two 16-bit string lengths followed by the archive path and optional fragment. Nonempty string lengths include the NUL terminator. An unresolved anchor uses `UINT32_MAX`.

Offsets refer to the normalized text. Changing fonts or orientation only changes pagination. The reader can match an EPUB navigation fragment to a saved offset without rereading XHTML. Up to 2,048 anchors per chapter are collected independently of the table of contents. If anchor collection runs out of space, the reader skips caching that chapter and can still resolve the requested headings from the EPUB.

Missing, outdated or damaged records fall back to EPUB extraction. Cache write failure leaves the active chapter usable. Cache files contain book text and grow as you read. To reclaim space, power off and remove the `chapters` directory. Keep the session and reading position records outside `cache`. Increment the chapter format version when changing extraction semantics or record layout.

## Chapter figures

Older firmware stored optional page counts in `reader/cache/pages/` and `reader/cache/wide/`. The reader no longer uses these files. They are separate from reading positions.

`reader/cache/figures/<key>.bin` uses a CRC32 over the 288-byte book identity followed by the zero-padded 512-byte archive member path. The file starts with a 296-byte `FIG` version 1 identity block. The next 524 bytes store the member path, width and height as two little-endian 32-bit integers, and CRC. A final block contains width × height one-byte grayscale samples in row order followed by CRC. Maximum raster size is 1080 × 1600. Measurement reads just the header on a cache hit. Drawing checks the pixel block and reloads a damaged figure from the EPUB.

Figure files can take considerably more space than covers. Delete just `reader/cache/figures/` with the device off to reclaim space. Renames and removals can leave old figure files behind. Existing reading positions, navigation and thumbnails are independent of this folder.

### Library covers

Cover resources are limited to 2 MiB encoded and 4,096 pixels on either side. The [streaming PNG decoder](../components/library_manager/cover_png.c) handles non-interlaced 8-bit RGB and RGBA covers at least 180 × 270 pixels, up to 5 million pixels. It keeps two scanlines and a 32 KiB decompression window, accumulating grayscale values into one output row at a time. JPEG and other PNG formats use the [vendored C decoder](../components/image_codec/third_party/README.md) with a 2.2 million pixel limit. Unsupported artwork or insufficient memory results in a book icon or a generated cover in Grid.

Version 1 cover files are replaced on demand. The index, contents and progress files remain compatible. The cache stores 16 shades of gray. List downsamples the grid artwork to 56 × 84. Dithered applies Floyd–Steinberg dithering at the selected display size. Switching modes reuses the same cache. A failed decode leaves no thumbnail file, so the reader retries when the library reloads.

### Recovery and maintenance

The coordinator batches index changes after 500 ms without input and flushes before sleep or Wi-Fi. Each write uses `write.tmp`, flushes and closes it, then renames it. FAT may require removing the old destination first. Interrupted writes can lose cached data. A failed checksum, invalid version or missing record causes the reader to regenerate the affected data on demand. A full or read-only card can prevent both caching and progress saves.

To rebuild, power off the reader and delete **only `reader/cache/`** on a computer. Keep `books/` and all `.rd0` and `.rd1` files. This also removes orphaned thumbnails and contents left by offline edits. Replacing an EPUB offline while preserving its path, byte size and timestamp can leave stale cache entries. Clear the cache in that case. Existing position records may still match the replacement.

## Reproducing the scale test

Run `sh tests/library_host.sh 5000` with a C17 compiler, sanitizers, Python 3 and zlib. The test creates hard links to a tiny fixture in a temporary directory. It exercises empty, 64, 65, 100, 500, 1,000 and 5,000-book catalogs. On the development Mac, one 5,000-entry run took 740 ms to scan, sort by title and save the cold index, 24 ms to rescan with the index, 39 ms to validate and sort by author and 4 ms to search for a missing term. These host timings exclude physical microSD access, the ESP32 memory guard and panel refresh.

For hardware measurements, record the serial scan time, time until the first five rows appear, free PSRAM and wake-to-page time. Compare an empty cache with a repeat visit to the same rows. Confirm the selected book and chapter survive reboot, a web upload beyond 64 books, a rescan and a cache rebuild.

## Prepared PDFs

The [PDF module](../components/pdf_module/) consumes the PDF lab whole-book format. The common header contains four ASCII bytes, a little-endian uint32 page count and one little-endian uint32 length per page. Page data follows in order. The reader bounds the count, accumulates offsets and checks the final offset against file size before seeking. One JPEG may occupy at most 1 MiB.

| Magic | Page payload |
| --- | --- |
| JPG3 | Little-endian uint32 height from 540 to 2,160, then one to four strips. Each strip has a little-endian uint32 JPEG length followed by JPEG bytes. Only the declared rows are visible. |
| JPG2 | One 540 × 960 JPEG. |
| EPD2 | One 259,200-byte frame in native panel order. |

Each JPEG decodes to 960 × 540 native pixels after rotation. The browser pre-rotates landscape strips to compensate. A single cover thumbnail is derived from page one. Original PDF bytes and embedded fonts stay on the importing device.

The existing alternating v1 records store the zero-based PDF page in `chapter`. In `offset`, the high 16 bits are 0x5044, bits 0–3 store the zero-based stop, bit 4 selects landscape, bit 5 selects binary ink, bits 6–7 store overlap in tens of percent and bit 8 selects left in landscape. Older landscape checkpoints reopen facing right. Portrait retains the last landscape stop on the same page. These fields are interpreted only for .epb paths.
