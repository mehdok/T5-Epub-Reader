# EPUB reader roadmap

## 1. Build the Settings screen

- [x] Design the [interactive Settings preview](docs/settings-preview.html).
- [x] Implement the preview in ESP-IDF and C. Match the library's portrait layout, battery header and inverted selection. Keep Reading, Display, Power and Done on one screen. Show help for the selected row.
- [x] Move with wheel Up/Down and press to change a value or run an action. Wrap Up from the first row to Done. Keep IO21 navigation working. Done returns to the previous book or library.
- [x] Carry over Resume on boot (default On), Idle sleep (10 seconds by default, also 30 seconds, 1, 2, 5 or 10 minutes, and Off) and Sleep now. Preserve the USB host and Wi-Fi exceptions for automatic sleep.
- [x] Save preferences immediately using the existing microSD session records. Migrate older records without losing the last book, per-book positions or sleep preferences. Show save failures and allow a retry. Never persist one-time actions.

## 2. Add runtime display controls

- [x] Add Menu refresh with Standard (default, four local cleaning cycles), Reduced flash (experimental, one local cycle) and Full (whole screen on each change). Keep book page turns on full refresh initially.
- [x] Offer Full refresh after 1, 3, 5 or 10 successful partial updates (default 10). In Full mode show Always and skip this row. Define how the saved setting interacts with `CONFIG_READER_PARTIAL_LIMIT`, including builds with partial refresh disabled.
- [x] Keep the counter across deep sleep. Skip identical frames without incrementing it. After the limit, fully refresh the next changed frame. Reset the counter only after a successful full refresh.
- [x] Add Refresh now. Force a full clear and redraw of Settings even when the framebuffer is unchanged. Use this first for ordinary ghosting.

## 3. Add manual Deep clean for persistent shadows

- [x] Show a confirmation screen with Cancel selected by default. Explain the flashing, dark and white phases, and the need to keep power connected for at least 30 seconds. Require a separate press to start.
- [x] Port [LilyGO's screen_repair example](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/examples/screen_repair/screen_repair.ino) through the display task. Clear the full panel, send 20 dark pulses, clear, send 40 white pulses, then clear and power down the panel. Use the example's pulse argument of 50 and 500 ms pause after each pulse.
- [x] Suspend automatic sleep and prevent queued presses from restarting cleaning. On success redraw Settings and reset the refresh counter. On failure power down the panel, invalidate display history and allow a full redraw. Preserve reading progress throughout.

## 4. Verify on the LilyGO T5 S3

- [x] Test settings migration, save failures, wheel navigation, cleanup cancellation, forced refresh of identical pixels and counter boundaries in host tests.
- [ ] Compare Standard, Reduced flash, Fast and Full on the same two books. Log `panel_us`, count flashes and check both highlighted rows and unchanged areas for shadows. Verify ten partial updates followed by a full refresh on change eleven.
- [ ] Check the original deep-sleep and flashing issue. With an awake Mac connected, wait past the timeout and flash again. Unplug USB on battery, verify a fresh idle countdown, then wake with Up or IO21. Verify Sleep now still works on USB.
- [ ] Test both cleaning actions on the panel. Check recovery after sleep and confirm that the selected book and saved reading position survive.

## 5. Library, reading and future experiments

- [x] Document the [microSD layout, library capacity and cache](docs/storage.md).
- [x] Replace the fixed library and progress arrays with a growable PSRAM catalog. Remove the matching upload limit.
- [x] Cache EPUB titles, authors, thumbnails and contents on microSD. Keep cleaned filenames and the book icon as fallbacks.
- [ ] Measure cold and warm library loads, wake, free PSRAM and selection latency on hardware at 100, 500, 1,000 and 5,000 books. Verify direct copies, web edits and resume beyond book 64.
- [x] Add Settings → Library with List and Grid, grayscale or dithered covers, sort order and progress labels.
- [ ] Design wheel controls for library search. Review the need for SQLite after hardware measurements.
- [ ] Design a cache cleanup action that preserves all reading positions and settings.
- [x] Draft the [reading menu and contents design](docs/reading-ux.md) and [interactive preview](docs/reading-preview.html).
- [x] Review the centre tap, current-section behaviour and list navigation before firmware work.
- [x] Add the reading menu and return paths after design approval. Keep the reading position intact on cancel, failure and idle sleep.
- [x] Add a selectable table of contents using EPUB 3 navigation and EPUB 2 NCX. Support wheel selection, jumps to chapter anchors and a return to the book.
- [ ] Verify the reading menu on hardware with wheel and IO21. Try nested EPUB 3 headings, EPUB 2 chapters, numbered fallback, a broken link, sleep while browsing and a power cycle after a jump.
- [x] Prototype Fast differential refresh for black-and-white library and settings changes.
- [x] Add independent Full, Reduced flash and Fast page turns, a saved cleanup interval and a four-second manual redraw while reading.
- [ ] Compare page contrast, text edges, latency and ghosting across all three modes on the panel. Check the eleventh turn, wake mid-count and manual redraw.
- [x] Add a Typography preview with six fonts, three sizes, weight, line spacing, margins and ink thresholds.
- [ ] Compare the same paragraph on the panel in Mono 8 and grayscale. Choose reading defaults after checking thin strokes, punctuation and long lines.
- [x] Apply and save typography across books. Keep each book’s text offset through repagination and rebuild nearby cached pages.
- [ ] Verify on the panel that changing size mid-chapter, sleeping and switching books preserve the current passage.
- [x] Add one global orientation for book pages and the image viewer while preserving reading location. Keep menus in portrait.
- [x] Simplify the [reading header](docs/user-guide.md#reading-header) to On or Off and remove background page counting.
- [x] Add delayed busy feedback, stage progress and timing logs.
- [ ] Compare Auto and Off on the board when opening books, crossing an image-heavy chapter and changing settings. Check the header clears on cancel, input bursts and sleep. Record queue, panel and worker timing.
- [x] Defer chapter fragment resolution until the reader selects Table of contents.
- [x] Cache [parsed chapters and section offsets](docs/storage.md#parsed-chapters) on demand.
- [x] Fully refresh transitions onto and off illustrated pages.
- [ ] Compare cold and warm chapter timings and [check illustrated turns](docs/development.md#chapter-cache-and-illustrated-turns) on the panel.
- [ ] Reduce input delays during image prefetch.

## 6. Rich EPUB reading

- [x] Implement the [rich text plan](docs/RICH_TEXT_PLAN.md) with styled pagination, IBM Plex Mono, basic CSS, table rows, inline diagrams, local links and image zoom.
- [ ] Verify first and repeat image loads, wheel zoom, page-turn latency, stack and PSRAM headroom on LilyGO hardware. Compare Fast dithering with grayscale and test wake on a diagram.
- [ ] Evaluate SVG wrappers, complex tables, richer CSS and multiple link history if needed.

## 7. Low-priority investigations

- [ ] Investigate uploading custom fonts through the web interface and storing them on microSD. Compare browser-generated glyphs with on-device font loading. Check format support, memory use, validation and fallback when a font is unavailable.
- [ ] Review how the book cover and title appear when opening a book.

## PDF reading

- [x] Import PDFs offline through the existing Wi-Fi library, cache first-page thumbnails, and restore each PDF's page and view.
- [x] Support portrait, scrolling landscape, white-margin trimming at import, grayscale and fast black-and-white display.
- [ ] Explore zoom and horizontal navigation with the three-way wheel, including multi-column pages.
- [ ] Extract PDF outlines during import and add shared bookmarks for both formats.
