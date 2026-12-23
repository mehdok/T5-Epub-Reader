# Development and testing

See the [reader architecture](architecture.md) for component responsibilities and data flow. Start with the [board and build instructions](../README.md#get-started). The application and panel driver use C. The [web manager](user-guide.md#transfer-books-over-wi-fi) runs HTML, CSS and JavaScript in the browser.

## Host tests

From the repository root, with a C17 compiler, AddressSanitizer, UndefinedBehaviorSanitizer, zlib, Python 3 and Node.js installed, run both suites.

```sh
sh tests/run_host.sh
node tests/web_ui_test.js
```

Tests cover packed rendering, pagination, navigation, checkpoint recovery and [EPUB fixtures](../components/epub_module/tests/README.md). Host zlib stands in for the ESP32-S3 ROM inflater. The Node.js suite exercises the web manager with simulated requests. Use synthetic EPUBs for regression tests. Keep personal books, covers and generated pages out of Git.

To try the [library grid](grid/README.md) with generated covers, run `sh docs/grid/render.sh` and open `build/grid/library-grid.html` in a browser. The [library](library-preview.html), [settings](settings-preview.html) and [reading](reading-preview.html) HTML files are earlier design studies. Open them locally to explore the interactions.

## Page rendering

The coordinator stages chapter changes in a second buffer and keeps previous, current and next bitmaps in PSRAM. While the UI task drives the panel, the coordinator renders neighboring pages into the other slots. A chapter crossing still requires synchronous archive access. In Fast page mode, the reader converts each cached page to monochrome during rendering.

The coordinator checks for queued input before preparing each adjacent page. The reader paginates the current chapter without scanning the rest of the book. An image decode already in progress can delay the next input. The display task alone drives panel updates. The low-level driver retains its separate producer and consumer on the two cores.

### Reading the timing log

- `perf` reports `queue_ms` from input acceptance to handler start, `handler_ms` through handler return and `total_ms` for both. The handler may still be preparing adjacent pages or saving progress after the screen changes.
- Stages taking at least 30 ms log separately. Look for `chapter_ms`, `image_ms`, `render_ms`, `paginate_ms`, `prefetch_ms` and storage timings. Some stages overlap or include others.
- `display` reports `dispatch_us` from input acceptance to the start of final presentation and `panel_us` for presentation. `activity` reports when feedback started. Compare the same action with the indicator set to Auto and Off.

## Reading menu latency

Open a book with several headings in one chapter. Press the wheel before visiting Contents. Check that `Opening menu...` has no `chapter_ms` stage. Compare `dispatch_us` and `panel_us` separately. The transition still uses a full screen refresh. Select Table of contents and verify the current section marker, then go back and reopen Contents. The second visit in the same chapter should reuse the resolved headings.

## Chapter cache and illustrated turns

On first opening a chapter, look for `chapter_cache=stored`. Close and reopen the same book to check for `chapter_cache=hit`. Compare `chapter_ms` separately from image timing and panel refresh. Stages below 30 ms omit the duration. A failed write logs `chapter_cache=uncached` and reading continues.

In Fast mode, turn from text to an illustration and back, then continue between two text pages. Check both wheel directions. The illustrated page should log `image=1` and `mode=full`. Leaving it should also give a full refresh. Text-to-text turns should resume Fast mode. Look for residual marks and compare the illustration against a manual refresh of the same page.

## Checking partial refresh

Start with the [page refresh controls](user-guide.md#regional-refresh). Menu highlights and book pages have separate settings.

Page and menu modes are independent. Both partial page modes allow dense changes because ordinary text can affect most scan lines.

In Standard and Reduced flash modes the library and settings use partial updates within the same view. The display task compares the next image with a 259,200-byte copy of the last successful image in PSRAM, including the battery icon. It skips identical images and groups changes into 16-pixel segments along native scan lines. The panel clears and redraws only those segments. Local flashing is expected. Screen changes, missing history and changes affecting more than half the segments use a full refresh. A failed partial transfer triggers one full retry.

**Fast** uses black and white for moving highlights. The library preserves grayscale covers. Grid moves a border around the artwork and changing library pages triggers a full redraw. Each changed pixel gets a dark or light drive command in four scans without an intervening clear. Unchanged pixels receive no drive. A transition from a grayscale menu or a failed allocation of the 129,600-byte temporary PSRAM buffer can trigger a Reduced flash update. Screen changes, periodic cleanup and recovery still use full refreshes.

To compare modes, set **Settings → Menu refresh** to Fast, return to the library and alternate between two books. Look for `mode=fast` and compare `panel_us` with `mode=reduced` for the same moves. Check white text on the black highlight and the unselected row for shadows. If needed, use **Refresh now**, lower the cleanup interval or return to Reduced flash.

In `idf.py menuconfig`, open **Reader display** and set `CONFIG_READER_PARTIAL_LIMIT`. The default is 10. The saved interval overrides a nonzero build default. Set it to 0 to enforce full refreshes and skip the mode and interval controls for both menus and pages. The build default applies to menus. Pages start at 10 partial turns when enabled. Separate counters survive deep sleep when the retained screen matches. A full refresh resets the active counter.

To check the panel in Standard mode with two books, alternate between their titles eleven times. Watch the two highlighted rows for remnants and the unchanged header and toolbar for flicker. The serial log should report `mode=partial` with `partial_count=1` through `10`, then `mode=full partial_count=0`. Compare `panel_us` and check for visible artifacts. If the reader sleeps, wake it with Up or IO21. An unchanged restored view should log `mode=skip`. Try the same test by moving between settings. Lower the limit if text leaves shadows.

## Hardware checks

Host tests cannot measure ghosting, battery drain or panel latency. On the board, check one upload and download byte-for-byte, try a duplicate and an interrupted upload, confirm rename and deletion on a test copy, then exit and reopen transfer mode.

For a hardware baseline, enable **Reader display benchmark** in menuconfig and set the turn count to 2 for a smoke test or 100 for timing. Rebuild and flash. The boot test alternates two pre-rendered pages, then starts the library. Set the count back to zero for normal use.

Check orientation and residual text. Inspect serial logs for PSRAM size, input pins, dispatch, clear, draw, transfer and power timing in microseconds. Check next/back across chapter boundaries, fast taps, missing media, rescan, and resume after reboot. Software completion cannot establish optical settling time.

### On-device resume checks

1. Read several pages in book A, switch to B, then reopen A. Check both page headers.
2. Restart from a reading page. Verify the library does not flash first. Restart from the library and check the highlighted book.
3. Set Idle sleep to 10 seconds. Check that the port stays visible for 20 seconds on USB. Unplug USB with a battery attached and wait 12 seconds. Tap IO21 once and check that the location stays unchanged. After startup, tap again to advance.
4. Turn Resume on boot off. Check that Sleep now still returns to the book after wake, while a cold boot opens the library. Confirm the settings survive both.
5. Keep Wi-Fi mode open beyond the timeout and verify the upload page still works. Measure battery current in sleep on the physical board.

## PDF integration

The [web manager](../components/web_ui/www/index.html) sends EPUBs and prepared books through the same file API. [prepare.js](../components/web_ui/www/prepare.js) renders PDFs in the browser. The ESP32 firmware uses the existing JPEG decoder shared through [image_codec](../components/image_codec/). It has no MuPDF dependency.

The [library manager](../components/library_manager/library_manager.c) indexes both formats and caches PDF page-one thumbnails. The [coordinator](../components/coordinator/coordinator.c) chooses the EPUB or PDF engine when opening a path. Each engine supplies a packed frame and a location. Both use the same event queue, display manager, session, SD checkpoints and sleep path. The coordinator records progress only after a successful display.

The [PDF engine](../components/pdf_module/pdf_module.c) uses two page buffers. Each is 259,200 bytes for portrait or 1,036,800 bytes for landscape. One unpinned task can decode the adjacent page into the spare buffer. The coordinator joins the worker before reusing the file cursor or closing the book. Scrolls within the active page need no file access for rendering. The shared display pipeline adds the battery and handles refresh intervals. See [prepared PDF storage](storage.md#prepared-pdfs).

The host suite covers mixed library scanning, the packed format, invalid records, bounds, navigation and resume. To exercise the embedded web page in Chrome with a local PDF, run the optional loopback test from the project root.

```sh
npm install --prefix build/browser --no-save --ignore-scripts playwright-core@1.51.1
NODE_PATH="$PWD/build/browser/node_modules" CHROME="/path/to/chrome" sh tests/pdf_host.sh "/path/to/book.pdf"
```

The test converts every supplied document in all three modes and passes each upload to the host build of the C decoder. Use files small enough to fit the packed format. It does not test the physical Wi-Fi link or e-paper panel.
