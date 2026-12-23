# A fast EPUB reader for the LilyGO T5 4.7-inch S3

> This document records the original design and alternatives. For the combined EPUB and PDF implementation, see the [reader architecture](architecture.md). For current hardware and controls, see the [reader guide](user-guide.md#buttons). The [roadmap](../TODO.md) tracks remaining work.

The first demonstration should turn between two pre-rendered pages on the actual device. That gives us the best achievable baseline with the existing driver before we spend time on book parsing.

### Confirmed requirements

- Native ESP-IDF on ESP32-S3. Pure C for application code, drivers, selected libraries and tests. No Arduino, C++ or C wrappers around C++ libraries.
- Use IO21 for navigation. Reserve IO00 for the panel latch and boot mode, and RST for reset. The external wheel is optional.
- Read English EPUBs from microSD in v1. Keep text and font interfaces extensible for additional languages.

## 1. Display decision

Keep the LilyGO-specific, EPDiy-derived C driver in [components/epd_driver](../components/epd_driver/). Build a small `ui_module` that draws text, selection markers, rules and simple icons directly into packed 4-bit grayscale pages. Use it for the library and settings too. Leave LVGL out of the initial build.

| Option | Value | Cost or risk | Decision |
|---|---|---|---|
| Local driver and direct drawing | Ready pages go straight to the panel path. One owner controls every refresh. | We implement focus, clipping and layout. | Start here |
| Same driver with the clock's LVGL 9.4 port | Reusable widgets and input groups | The current port converts L8 to packed gray on each flush. EPUB pagination still needs a layout engine. | Reconsider for complex menus |
| Port a different EPDiy release | Potential new refresh capabilities | Board integration and waveform validation would precede the reader | Separate experiment only if measurements justify it |

The clock's `components/lv_port/lv_port_epd.c` allocates a packed buffer during flush, clears the area, draws and powers off. Both visible success-path calls to `lv_display_flush_ready` are commented out. If we revisit LVGL, verify repeated updates, signal completion exactly once per flush, reuse buffers and batch invalidations into one physical update. Test the same pages and refresh policy on both paths. No speedup is assumed from dropping LVGL.

The local `epd_driver.c` also creates two tasks per waveform frame, waits for them and delays in ticks. Measure task setup, waits and actual tick rate before changing them. Its grayscale path uses black-on-white and invokes a completion callback unconditionally. Supply a valid callback, verify transfer completion and retain the clear step until a tested alternative can erase old text. A cropped draw alone does not establish differential refresh support.

## 2. First hardware experiment

1. Start with ESP-IDF 5.5.1 from the clock lockfile and target esp32s3. Record the source revision or checksums, license, local modifications, board markings and working build configuration. Keep a reproducible driver baseline. Exclude touch and wireless initialization.
2. Check detected flash, octal PSRAM, GPIO assignments and panel orientation against the unit. The [LilyGO reference](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47) lists 16 MB flash, 8 MB PSRAM and 960 × 540 for the S3. Treat these as expected values until boot logs confirm them.
3. Display corner labels, alternating pixels, a grayscale ramp and a paragraph. Verify nibble order, clipping, rotation and power sequencing. Default to portrait 540 × 960 logical pixels and map to native coordinates during drawing. Avoid a full rotation pass on every turn.
4. Alternate dense and sparse prebuilt pages 100 times. Include blank pages to reveal residual text. Record debounce, event dispatch, buffer availability, power-on, clear, draw, transfer completion and power-off separately using microsecond timestamps. Use video for button-to-visible timing since a software callback cannot measure optical settling.
5. Report median and p95 for warm forward, backward, uncached chapter crossing and cold open separately. Track cache hits, minimum free internal/DMA heap, largest block, PSRAM peak and task stack margins. Save the build ID, settings, test book and raw results under docs.
6. Initial engineering target for warm turns is p95 under 30 ms from accepted input to starting panel work when idle, with zero filesystem reads or page allocations on a hit. Compare total latency with the prebuilt baseline. Set the physical target after measuring the panel. Require no missing glyph strokes, stale lines or stuck transfers.

If panel time dominates, profile the driver first. Trial persistent workers in isolation only if scheduling overhead is material. Keep the known waveform and timing as a fallback. Compare a supported monochrome path with grayscale for text quality and speed. Check small-area clearing for menu focus changes separately. Do not refresh on a periodic timer.

## 3. Project conventions

Use a minimal ESP-IDF root CMake project, sdkconfig.defaults, dependency lock, partition table sized after the flash check, main/CMakeLists.txt, main/idf_component.yml and a short main/main.c. Initialize the UI and display manager before the coordinator mounts storage and reads settings. Start event producers only after the queue is ready.

Each component has explicit source lists in CMakeLists.txt, public C headers in include/, internal headers in private_include/ when needed and Kconfig for build choices. Prefer PRIV_REQUIRES for implementation dependencies. Keep third-party sources isolated with licenses and pinned versions. List only C implementation files for reader components. Exclude touch.cpp from the clock driver import and audit selected dependencies for C-only implementations. Avoid circular includes and a second message bus.

| Component under components/ | Responsibility |
|---|---|
| coordinator | Own boot, navigation, active book, pending requests, settings writes and error recovery. Put event definitions in private_include/coordinator_events.h and callback adapters in coordinator_*_callbacks.c. |
| display_manager | Own screen selection, focus and cached view data. Only the coordinator calls its public API. |
| app | app_library.c schedules indexing and app_reader.c schedules opening, page preparation and prefetch. |
| app_types | Leaf value types for book IDs, locations, layout settings, page handles and result codes. |
| input | Debounced hardware actions and long-press detection. No screen logic. |
| storage_module, settings | Card mounting, book files, index and checkpoint storage. Settings owns validated preferences and defaults. |
| epub_module | Bounded archive reads, package metadata, spine, navigation and normalized text runs. |
| layout_module, font_module | Deterministic page breaks, glyph metrics, font coverage and rasterization. Keep portable code host-testable. |
| ui_module | Packed surface API, page pool, menu drawing and sole panel update task. |
| epd_driver | Board-specific panel bus, timing, power and waveform operations. No book or GUI knowledge. |

Dependencies point down. The coordinator wires callbacks. Lower components never include coordinator headers. The app worker combines layout and drawing on an exclusively leased surface. The display manager submits a finished handle through ui_module. Keep the panel bus private to the UI task.

## 4. Page turns and task ownership

- The input callback posts a small value event without blocking. The coordinator serializes actions and tracks desired, in-flight and last successfully displayed locations separately. Never advance the saved location just because a button was pressed.
- A single book worker owns archive state and serializes card access. Foreground requests outrank prefetch and indexing. Check cancellation between bounded chunks. Tag every request with a book and layout generation. Discard outdated results and release their buffers on close, reflow or card removal.
- On a hit, submit the prepared page immediately and prefetch the next neighbor after the turn. On a miss, keep the old page visible while preparing the requested one. Do not insert a loading refresh between pages. Stop at book boundaries.
- The UI task waits for a notification, holds the submitted buffer immutable until completion and reports success or failure. While busy, accumulate a bounded signed navigation delta and render the final requested destination. Index intermediate breaks as needed. Keep completion results in a dedicated mailbox with notification so an input queue overflow cannot strand a buffer. Log dropped input and test queue saturation.
- Start with previous, current and next slots in PSRAM. Each native row occupies 480 bytes. A page is 259,200 bytes, three pages are 777,600 bytes. The clock's full L8 surface alone is 518,400 bytes before packing. These figures exclude driver queues, fonts, stacks, decompression and images. Reserve internal DMA memory first. Measure concurrent high-water marks and reduce prefetch depth before sacrificing the active page.
- Explicit slot lifecycle is free → rendering → ready → in flight → cached → free. Evict only unpinned pages. If all slots are held, defer speculative work. Menus may evict a neighbor. Keep the last reading location when leaving the book.

## 5. Book engine

Target DRM-free, reflowable EPUB 2 and 3 prose. No desktop conversion required. Use [atomic14's reader](https://github.com/atomic14/diy-esp32-epub-reader) as a reference for ZIP access, spine order and a deliberately small markup subset. Implement our own interfaces and tests. Consult the [EPUB specification](https://www.w3.org/TR/epub-33/) for package and navigation semantics.

1. Compare a file-backed miniz build and a streaming XML parser such as Expat on host and target. Verify incremental inflate, cancellation, peak heap, license and IDF compatibility before pinning. Avoid whole-book extraction and unbounded chapter DOMs.
2. Read the central directory, locate META-INF/container.xml, resolve the package rootfile, then metadata, manifest and spine. Resolve relative resource paths against each referring file, including escaped filenames and fragments. Read EPUB 3 nav or EPUB 2 NCX with spine-title fallback. Skip non-linear items in sequential reading while allowing direct navigation.
3. Enforce limits for directory size, inflated bytes per resource, nesting, text run length and decoded image pixels. Check CRCs and arithmetic bounds. Reject traversal and external resource fetches. Disable external entities and DTD loading. Report corrupt, encrypted or unsupported books without damaging the library.
4. Stream XHTML into paragraphs, headings, lists, emphasis, links as text, forced breaks and image placeholders with alt text. Collapse ordinary whitespace across inline boundaries. Skip scripts and styles. Preserve anchors for TOC jumps. Defer complex CSS, fixed layouts, tables requiring horizontal navigation, scripts and DRM. Flag image-only content explicitly.
5. Produce pages using identical metrics for measuring and drawing. Handle long words, combining marks, paragraph spacing, empty chapters and a final partial line. Guarantee progress for oversized runs. Use licensed, pre-generated glyphs at a few sizes with ascent, descent, advance and fallback glyphs. Test font coverage before committing the partition layout.
6. Identify a location by book fingerprint, spine index, normalized block index and UTF-8 byte offset at a valid cluster boundary. Version normalization. Record the first visible location and exclusive next location. Keep a sparse chapter index and page starts keyed by content identity, engine version, font, size, spacing, margins and orientation. Reflow around the saved text anchor on setting changes.
7. Render the first page without paginating the entire book. Stream ahead and retain recent normalized blocks. For distant jumps, replay a compressed entry from its start or use a bounded, disposable normalized chapter cache with seekable offsets. Previous across chapters uses the prior break table or paginates that chapter on demand. Warm the previous chapter tail when practical. Show chapter progress until exact totals exist.
8. Add downscaled grayscale JPEG/PNG illustrations after text turns meet budget. Decode incrementally where available, constrain scratch space, preserve aspect ratio and use alt text on failure. Include image sizing policy in cache keys.

## 6. User experience and persistence

### Controls

See the [thumbwheel guide](THUMBWHEEL.md) for the three independent active-low contacts on IO48, IO39 and IO10. GPIO 21 retains the [single-button controls](user-guide.md#buttons). The local driver drives GPIO 0 as CFG_STR. Leave BOOT and reset dedicated.

Trigger page turns on a debounced direction change. Resolve centre actions on release so a long press cannot also select. Keep logical key events independent of the physical input. Verify wheel Up (GPIO 10) and GPIO 21 both wake the reader without emitting the wake press.

### Books and settings

- Mount the FAT microSD card at /sdcard using ESP-IDF SDSPI and FatFs. Scan /sdcard/books for EPUB files. The clock's utilities.h lists MISO 16, MOSI 15, SCLK 11 and CS 42. Verify against the board revision and test simultaneous display activity and card reads. Keep file access behind storage_module so a flash fixture can exercise the reader without a card.
- Boot into the last readable book or a paged title and author list. Show cached entries immediately and scan changes in the background. Provide Open, Resume, Chapters, Font size, Margins, Refresh, Library and Sleep. Give missing media, empty library and failed opens actionable recovery screens with Retry and Back. No animations or ticking status bar.
- Ship English first. Test UTF-8 prose with curly quotes, em dashes, ellipses and accented names. Keep UI strings in a separate catalog. Preserve language tags and logical UTF-8 offsets. Separate text decoding, line breaking, shaping and font lookup from page drawing. Start with left-to-right runs and allow future language-specific breaks, fallback fonts, bidirectional ordering and shaping without changing saved locations. Include language and shaping configuration in the layout cache key.
- Use the microSD reader directory for progress, the active view and preferences. Store per-book progress separately from disposable indexes. Save each changed position after successful presentation, retry pending writes before sleep and use versioned records with checksums and two recoverable slots. A sudden reset may lose the latest unsaved turns. Test interrupted writes, removed cards and replaced books.
- Power the panel down after a completed update. Block tasks while idle. Use the configurable idle timeout and IO21 EXT1 wake described in the [README](user-guide.md#sleep-and-wake). Verify the wake source and board power rails on the device. Finish pending writes, quiesce storage and suppress the wake press as a navigation event. Measure idle current, turn energy and wake-to-readable latency on hardware.

## 7. Milestones and acceptance

| Order | Output | Exit test |
|---|---|---|
| 0 | Reproducible minimal build and board probe | Clean idf.py build, serial memory report, verified roles for all three switches, C-only reader dependency audit and microSD fixture read |
| 1 | Driver baseline and two-page demo | Section 2 timings, photographs and repeated turns without hangs |
| 2 | Font, packed surfaces, coordinator and synthetic chapter | Golden host renders match target, fast next/back and no tearing during bursts |
| 3 | Book storage and streaming EPUB parser | Host fixtures cover both EPUB versions, nested package paths, broken archives, large chapters and TOC jumps |
| 4 | End-to-end reading with prefetch | Open a real novel, turn across chapters in both directions, resize and resume without losing the text anchor |
| 5 | Library, settings and recovery | Complete every flow with physical controls, recover from missing media, reset and damaged cache |
| 6 | Performance and power | Compare warm p95 with baseline, run 1,000 mixed turns without declining free heap or lost buffers, verify sleep and wake |
| 7 | Optional images and refinements | Illustrated fixtures respect limits and text-only benchmarks remain within target |

Maintain small self-authored fixtures plus legally redistributable novels. Host tests should concatenate page ranges back to the normalized text without omissions or duplication, compare forward and reverse boundaries, and verify cache invalidation. Run host sanitizers, ESP-IDF component tests and a clean firmware build before on-device checks. Record regressions against the same font, book, orientation and refresh mode.

## 8. Later implementation with Sol agents

Start after plan review. One integrator owns root build files, app_types, coordinator contracts and merge order. Freeze the surface, location and event interfaces with a synthetic page before splitting work. Then assign disjoint component sets to display and input, archive and storage, and typography and layout. Each workstream supplies its own fixtures and tests. Integrate one vertical slice at a time. Serialize device flashing and benchmark runs on the single board. Keep driver optimization separate from reader feature changes so regressions are attributable.

