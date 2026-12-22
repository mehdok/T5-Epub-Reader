# microSD storage and library capacity

The firmware mounts a FAT32 card at `/sdcard`. On a computer, open the card itself to find `books` and `reader`. **Back up both directories** if you want to keep your books, positions and preferences. Only the proposed cache is disposable.

## Files the current firmware writes

```text
/                              Card root
├── books/
│   ├── Dune.epub              Original EPUB
│   ├── Foundation.epub
│   └── .upload-12345.part     Temporary web upload
└── reader/
    ├── session.rd0            Alternating session records
    ├── session.rd1
    ├── a3f82b10.rd0           Alternating positions for one book
    ├── a3f82b10.rd1
    └── b472ce91.rd1           First saved position for another book
```

Names and keys above are examples. The firmware creates records as needed. A single slot is normal after the first save.

| Data | Current behavior |
| --- | --- |
| Books | Put EPUBs directly under `books/`. The device ignores subdirectories, dot files and extensions other than `.epub` (case insensitive). |
| Uploads | The web server writes a hidden part file, flushes it, checks the first chapter and renames it to the final name. An interrupted transfer may leave a part file. Remove abandoned part files only with the device off. |
| Session | The current v5 record holds the selected path, reading or library state, resume preference, idle timeout, menu and book refresh settings and global typography. The loader also accepts versions 1–4. |
| Per-book progress | Each v1 record stores a zero-based linear spine index and a byte offset in normalized UTF-8 chapter text. Repagination uses that offset to find the passage. |
| Temporary data | The library path table, chapter text, page images and navigation index live in memory. The reading menu loads the open book's metadata and contents on demand. No persistent metadata, cover or contents cache exists yet. |

[Settings storage](../components/settings/settings.c) alternates slots by sequence number, flushes writes and checks the CRC on load. The highest valid sequence wins. Keep both slots so the older one can recover a torn write. These are binary firmware records. Editing them as text can invalidate them.

The eight hexadecimal digits in a progress filename come from a CRC32 over the full device path and, when available, the file size and modification time. A rename, a changed timestamp or a replacement may make the book appear new. The web manager currently renames or deletes the EPUB alone. It leaves the old progress records in place. Restoring a backup with the same path, size and timestamp helps preserve the association. CRC32 collisions are possible.

## Why the library currently stops at 64 books

The first firmware uses a fixed-size in-memory list. The value 64 is a software choice. The card can hold more files.

| Component | Effect |
| --- | --- |
| [Storage header](../components/storage_module/include/storage_module.h) | `BOOK_LIMIT` is 64 and `BOOK_PATH_SIZE` is 280 bytes. The path array alone reserves 17,920 bytes (17.5 KiB) in PSRAM. |
| [Directory scan](../components/storage_module/storage_module.c) | Takes the first 64 eligible paths in directory enumeration order, then sorts those paths case-insensitively. Additional files remain on the card. They can be absent from the device library and unavailable to auto-resume. |
| [Coordinator](../components/coordinator/coordinator.c) | Allocates the library in PSRAM and keeps matching fixed arrays for saved chapter numbers and whether each lookup has run. The five visible rows are a separate layout choice. |
| [Web server](../components/web_ui/web_ui.c) | Lists eligible files across the directory. Rejects uploads at the limit with HTTP 409. A card populated elsewhere can therefore list more books on the web than on the display. |
| [Browser UI](../components/web_ui/www/index.html) | Uses a literal 64 in both the count label and the upload check. Changing the C constant alone leaves the browser limit in place. |

The separate [navigation limit](../components/epub_module/include/epub_module.h) of 512 entries applies within one EPUB. The web upload size limit of 32 MiB applies to one upload.

## Proposed persistent cache

**Design only.** Keep derived data under a single removable directory. Never place reading positions, preferences, future bookmarks or original EPUBs inside it.

```text
reader/cache/
├── a3f82b10/
│   ├── metadata.bin
│   ├── cover.bin
│   └── toc.bin
└── b472ce91/
    └── metadata.bin
```

Each file can be produced independently. A missing thumbnail should never prevent opening a book.

| File | Proposed contents | Rebuild when |
| --- | --- | --- |
| `metadata.bin` | Title, author, optional publisher and language, and cover availability. Fall back to the cleaned filename. | Source identity or metadata format changes |
| `cover.bin` | Thumbnail dimensions, pixel order and packed four-bit grayscale pixels. A 160 × 240 image takes 19,200 bytes before the header and FAT allocation overhead. | Source, dimensions, packing or conversion changes |
| `toc.bin` | Navigation labels, hierarchy, spine indices, fragments and any resolved normalized byte offsets. Store only populated entries. Page numbers depend on typography and should be recomputed. | Source, navigation format or text normalization changes |

### Lookup, writes and recovery

1. Reuse the progress key as a directory lookup hint. Verify the full path, size and timestamp against the cache before use. If identity is unavailable or conflicts, bypass the entry. A same-size replacement with the same timestamp can evade this check. Provide a forced rebuild and invalidate known web replacements.
2. Use a versioned header for each file with a type identifier, identity, payload length and checksum. Encode explicit field widths and byte order. Validate lengths and counts before allocating or decoding. Reject stale, truncated, corrupt or incompatible entries.
3. On a hit, read just the required data. On a miss, parse the EPUB for that item. Generate visible library entries first, defer contents until requested and reuse the result on later visits. Queue work after successful uploads or a rescan without racing the web server or unmount.
4. Write to a temporary file in the same directory, flush, sync, close and rename. Ignore incomplete writes after power loss. If storage is full or read-only, continue with in-memory data or a placeholder.
5. On a future **Clear library cache** action, remove only generated files under `reader/cache/`. Leave `books/` and all `.rd0` and `.rd1` files alone. Prune orphaned cache entries only after a complete, successful inventory. The current capped scan cannot establish that a book was deleted.

### Scaling beyond 64

Cache files speed up extraction. Increasing capacity is a separate change. Start with a growable PSRAM path index and matching progress lookup state, or page a compact on-card index if measured memory or scan time warrants it. Load thumbnails only for visible rows. Let the server report capacity to the browser. Surface partial scans and allocation failures on the device. A database is optional.

Before lifting the cap, test 0, 64, 65 and several hundred books, including a card populated on a computer. Compare the web and device inventories, open the last book, sleep and resume, rename and rescan, and measure peak memory and scan time. Separately test a corrupt cache, a missing cover, interrupted generation and clearing the cache while retaining saved positions.
