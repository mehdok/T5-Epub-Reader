# Reader architecture

One ESP-IDF application handles EPUBs and prepared PDFs on the LILYGO T5 4.7-inch S3. The firmware runs in C. The browser handles PDF conversion, so the device can display fixed pages without embedding a PDF interpreter.

```mermaid
flowchart TD
    Browser["Browser · local PDF.js worker"] -->|EPUB or prepared EPB| Web["Wi-Fi library"]
    Web --> Card["microSD · /books"]
    Card --> Library["Library manager"]
    Library --> Coordinator
    Input["IO21 or wheel"] -->|Key events| Coordinator
    Coordinator -->|.epub| EPUB["EPUB parser and text layout"]
    Coordinator -->|.epb| PDF["Indexed PDF page decoder"]
    EPUB -->|Packed frame| Display["Display manager"]
    PDF -->|Packed frame| Display
    Coordinator -->|Menus| Display
    Display --> Panel["UI module and panel driver"]
    Display -->|Completion| Coordinator
    Coordinator <-->|Session and positions| Settings["microSD · /reader"]
```

## From boot to an open book

[app_main](../main/main.c) initializes the panel, display manager and coordinator. The [coordinator](../components/coordinator/coordinator.c) mounts microSD and loads the session. On a button wake or a startup with resume enabled, it can open the saved path before scanning the whole directory. Returning to the library completes the deferred scan.

The [library manager](../components/library_manager/library_manager.c) indexes both file types, caches thumbnails and obtains progress from the same checkpoint store. EPUB metadata comes from the book. A PDF uses its filename and a thumbnail of page one. The coordinator dispatches by [extension](../components/app_types/include/document_format.h) and handles controls for the active format.

## How a page turn works

1. The [input task](../components/input/input.c) debounces the controls. The coordinator queues each key with its acceptance time.
2. The active engine prepares a frame in PSRAM. Both engines use the panel's native 960 × 540 order with two four-bit pixels per byte, or 259,200 bytes per frame.
3. The [display task](../components/display_manager/display_manager.c) owns panel updates. It adds the battery overlay when enabled. The [refresh logic](../components/display_manager/refresh.c) compares against the last displayed frame, checks the refresh limit and chooses a skip, regional update or full redraw. Fast updates require compatible black-and-white transitions.
4. The coordinator waits for display completion before recording the new reading position. A failed transfer leaves the prior checkpoint intact.

### EPUB

The [EPUB engine](../components/app/app_reader.c) loads a chapter through the [parser](../components/epub_module/) or chapter cache. The [layout module](../components/layout_module/layout_module.c) paginates it for the current typography and orientation. While the panel owns the current frame, the coordinator can render adjacent pages into the other two slots. A chapter and text offset identify the passage across layout changes.

### PDF

The [web manager](../components/web_ui/www/index.html) serves [PDF.js](../components/web_ui/www/pdfjs/README.md) from the board. The [browser converter](../components/web_ui/www/prepare.js) sends a complete indexed `.epb` book. The original PDF stays on the importing device. The upload handler validates the index and decodes the first page before publishing the file in `/books`.

The [PDF engine](../components/pdf_module/pdf_module.c) holds the current page and a spare page. An unpinned worker can decode a neighboring page into the spare buffer. The coordinator waits for the worker before reusing its file cursor or closing the book. The [viewport](../components/pdf_module/viewport.c) reads the current page from RAM and distributes overlapping views evenly from top to bottom. Landscape left reverses the visible rows and pixel order during the copy. Both directions use the same decoded page. A checkpoint stores the page, view, orientation, overlap and ink choice. The session supplies the preferred orientation for new PDFs.

## Storage, Wi-Fi and sleep

The [settings component](../components/settings/settings.c) alternates two records for each book and two for the session. The [storage reference](storage.md) describes the keys, checksums, disposable caches and prepared PDF format.

Wi-Fi transfer pauses automatic sleep. The coordinator stops the HTTP server before rescanning the card. A USB host also pauses automatic sleep. Before deep sleep the coordinator checkpoints progress, restores the reading page if a temporary menu is open, drains display feedback, closes the PDF if active and unmounts the card. The e-paper retains the image. On wake, a matching frame and retained display history can avoid a redraw.

See the [reader guide](user-guide.md) for controls and [development guide](development.md) for host tests and hardware checks.
