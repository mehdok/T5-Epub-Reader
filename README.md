# LilyGO T5 4.7-inch S3 EPUB reader

First hardware-test build for the non-touch 960 × 540 panel. The reader draws English prose directly into packed 4-bit grayscale surfaces. It uses ESP-IDF 5.5.1, the [local clock driver port](components/epd_driver/README.md) and [27 px Libre Baskerville glyphs](components/layout_module/FONT_LICENSE.txt).

All project firmware sources are C. The web page uses HTML, CSS and JavaScript running in the browser. ESP-IDF links its C++ startup and guard objects and the Wi-Fi adapter links SDK NVS internals even with Wi-Fi NVS storage disabled. The reader uses RAM for network configuration and microSD for progress. There is no Arduino or LVGL dependency.

## Battery indicator

By default, the library and reading headers show a four-bar estimate for a single 3.7 V LiPo. The reader samples GPIO14 for visible battery indicators and logs the voltage in millivolts. It leaves the icon unchanged when reusing the screen after sleep. No extra wiring or periodic wakeup is needed on the [T5 S3 V2.3](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/schematic/T5-ePaper-S3-V2.3.pdf).

Bars appear at 3.55, 3.70, 3.82 and 4.15 V. Four bars indicate near-full voltage. Charging may still be in progress. An empty outline means low voltage. The icon is hidden if the reading fails or is outside 2.00–4.35 V. USB power can inflate the estimate or give a reading with no battery attached. Use the board LEDs for charging status.

## Build and run

Activate the ESP-IDF 5.5.1 environment. Defaults select ESP32-S3, 16 MB flash, octal PSRAM and USB Serial/JTAG. Verify the board revision and USB port before flashing.

```sh
idf.py build
idf.py -p PORT flash monitor
```

Replace PORT with the connected serial device. If the component manager cannot query processes in a restricted environment, use `IDF_COMPONENT_MANAGER=0 idf.py build`. All sources are available locally.

1. Use a FAT32 microSD card with a Master Boot Record (MBR) partition map. Put DRM-free English EPUBs directly in the `books` directory at the root. The firmware never formats the card.
2. Insert the card and boot. The reader restores the last open book or the selected entry in the library. Each book has its own saved position.
3. Use the controls below. Return to the library before removing the card. Select **Rescan** after swapping cards.

### Library

The library grows in PSRAM and sorts books by filename by default. **Partial list** means the device could only load part of the directory. The web manager can still list files directly from the card. See [microSD storage](docs/storage.md) for capacity, backups and cache recovery.

To enable Grid, open **Settings → Library → View**, press once to switch from List to Grid, then select **Done** twice. [Library settings](docs/library-settings.png) save automatically on microSD.

| Library setting | Default | Choices |
|---|---|---|
| View | List | [List](docs/library-screen.png) shows five rows. Grid shows four 180 × 270 covers in two rows, with longer captions when only one row is needed. |
| Cover quality | Grayscale | Keep 16 gray levels or select Dithered for black and white dots. This works independently of Menu refresh. |
| Sort by | Filename | Cycle through Filename, Title and Author. The first metadata sort can take longer because it checks the entire catalog. |
| Show progress | On | Show or hide New and saved chapter labels. Reading positions are saved either way. |

Grid uses a black selection border. The wheel moves across each row from left to right, then through the available page controls and tools. Missing titles fall back to cleaned filenames. A missing cover gets a generated title card in Grid and a book icon in List. Older thumbnails rebuild from the EPUB when first displayed. The [offline preview](docs/grid/README.md) uses the firmware renderer.

Move the wheel up or down and tap the centre to select a book, **Previous**, **Next**, **Wi-Fi**, **Settings** or **Rescan**. Moving up from the first row jumps to Rescan. The last selected book stays selected when you return from reading. On an empty card the initial action is Wi-Fi. On a missing card it is Rescan.

### Mount error 13 on macOS

The ESP-IDF 5.5.1 FatFs configuration has GPT partition discovery disabled (`FF_LBA64=0`). A FAT32 volume on a GUID partition map can mount on macOS and still return error 13 on the reader. In Disk Utility, choose **View → Show All Devices** and inspect the physical card's partition map. If it is GUID, back up the card before changing it. Erasing the entire card with **Master Boot Record** and **MS-DOS (FAT)** removes all existing data. Erasing only the volume leaves the partition map in place.

## Transfer books over Wi-Fi

1. Open the library. The web page can start without a mounted card and will show a storage warning. File operations require a writable FAT microSD card. A blank formatted card works. Transfer mode creates the books folder if needed.
2. Select **Wi-Fi** in the library. You can also hold GPIO21 or the wheel centre for 4 seconds and release.
3. Join the **Reader-XXXX** Wi-Fi network using the fresh password on the e-paper display. Stay connected if the phone reports no internet. Only one device can join at a time.
4. Type the displayed HTTP address into a browser, normally **http://192.168.4.1**. The reader serves the entire page locally. No router, app or cloud service is needed.
5. Drop files or choose multiple EPUBs. The page shows progress, filenames and sizes. Search, download, rename or delete books. Renaming changes the progress key. A confirmed deletion permanently removes the EPUB.
6. Wait for the upload summary or download to finish. Press any reader button to stop the server, turn off Wi-Fi and rescan the card.

The password grants full access to the book manager for this session. Keep it private. The network uses WPA2 and the local page uses HTTP. Transfer mode remains on until you exit or reset the reader. A phone may remember the old password on the next visit. Forget the network and rejoin with the new password if needed.

Uploads run sequentially, with a 32 MiB limit per EPUB. Names must be valid FAT filenames ending in .epub, at most 255 UTF-8 bytes. The server stages each upload in a hidden .part file and checks the first spine chapter with the reader parser before renaming it. It rejects duplicate destinations. A power loss may leave a .part file. Remove leftover files manually with a card reader while the device is off. Do not remove the card during transfers.

## Buttons

The [thumbwheel wiring guide](docs/THUMBWHEEL.md) shows the four connections. Use IO10 for Up, IO39 for Down, IO48 for Press and GND for C. Up and Down move through books, pages or settings. Tap the centre to open a book, open its reading menu or select a setting. Hold the centre for 1 second for Back, 4 seconds for Wi-Fi in the library or a full redraw while reading or 6 seconds for Settings. Disable **External thumbwheel** under **Reader buttons** in menuconfig if those pins are used for something else.

The onboard GPIO 21 button works independently of the wheel. GPIO 0 drives the panel configuration latch. Leave BOOT and reset alone. The following hold times apply to GPIO 21. Release to act.

| Duration | Library | Reading |
|---|---|---|
| Under 0.5 s | Next item | Next page |
| 0.5 to under 1.2 s | Previous item | Previous page |
| 1.2 to under 2 s | Select | Reading menu |
| 2 to under 3 s | Rescan | Library |
| 3 to under 5 s | Wi-Fi transfer | Redraw current page |
| 5 s or more | Settings | Settings |

Optional separate buttons in **Reader buttons** must use different pins from the wheel. Next and Previous then trigger on press. Tap Menu to open a book or its reading menu. Hold Menu for 0.7 to under 3 seconds for Back or 3 to under 5 seconds for Wi-Fi in the library or a full redraw while reading. Hold Menu for at least 5 seconds for Settings. The input driver rejects duplicate and reserved pins.

## Reading menu and contents

Tap the wheel centre on a book page to open the [reading menu](docs/reading-menu.png). Tap again to resume. Move down once and press to open [Contents](docs/reading-toc.png). Move up once from Continue reading to reach Back to library. Holding the wheel centre for one second on the reading page still goes straight to the library.

- In either menu, turn to move, press to select and hold for one second to go back. On IO21, tap for Next, hold about 0.8 seconds for Previous, 1.5 seconds for Select or 2 seconds for Back. Longer holds in these two menus also go back.
- The dot marks your place. The highlight follows the wheel. Browse seven entries at a time with **Next sections** and **Previous sections**. Select the marked entry to resume the same page or another entry to jump. A failed jump leaves the earlier place available. Back returns to the menu with Table of contents selected.
- **Orientation** cycles through Portrait, Landscape left and Landscape right. Turn the device in the named direction from portrait. Choose **Continue reading** or press Back to see the result. The page number may change as the text reflows around your saved passage.
- **Typography** and **Settings** return to the reading menu. **Refresh page** redraws the open page once. Sleeping in a menu restores the last reading page before power down.
- The first menu opening loads the contents from the microSD cache or builds and saves them from the EPUB. EPUB 3 contents take priority over EPUB 2 NCX. Without usable navigation links, numbered XHTML sections follow the linear reading order. Chapter headings can share a file. Page numbers remain local to the spine document.
- The index covers the first 512 linear documents and up to 512 entries. A plus after the count indicates a limit was reached. Navigation documents are limited to 512 KiB. Unsupported targets outside the linear XHTML spine are skipped. A missing heading in a known document reports an error on selection. Ordinary page turns remain available without an index.

### Formatted chapters, diagrams and links

Headings, emphasis, nested bullet and numbered lists, quotations, horizontal rules, captions and code render automatically. Code uses 20 px IBM Plex Mono. The reader keeps the original whitespace in memory and compresses deep leading indentation on screen. Long lines wrap. Short table rows can show up to four cells side by side. Wider or taller rows use stacked cells.

JPEG and PNG figures appear between lines of text. Grayscale ink preserves shading and monochrome ink uses dithering. The first visit can take longer while the reader decodes and caches artwork. No re-upload or cache reset is needed. The default top bar shows the chapter and the page within it. Chapters count linear EPUB documents including front matter, so they can differ from printed chapter numbers.

1. Tap the wheel centre on a page, move down three times and select **Images and links**.
2. Select an image for a full-page grayscale view. Press to toggle between fit and 2× zoom. Move the wheel to cycle through top left, top right, bottom left and bottom right. Hold for one second to go back. Viewing a diagram leaves the reading position unchanged.
3. Select a local link to go to its target. Open **Images and links → Return from link** to return to the last origin. This one-step history lasts while the book remains open. External URLs are never fetched.

See the [rich text plan and implementation notes](docs/RICH_TEXT_PLAN.md) for the supported style subset, test procedure and known limits.

## Settings

Select **Settings** in the library or hold IO21 or the wheel centre for 6 seconds and release. In Settings, use the wheel to move and press to select. With IO21, tap to move down, hold about 0.8 seconds to move up, hold about 1.5 seconds to change the selected option, or hold 2 seconds to return. Saved preferences update immediately on the inserted card. Typography changes save when you select Apply to all books. If saving fails, choose Done to retry or use Back to leave with changes still pending. [Settings preview](docs/settings-screen.png) · [Cleanup confirmation](docs/deep-clean-screen.png)

| Setting | Default | Behaviour |
|---|---|---|
| Resume on boot | On | Restore the last reading page after a restart. Off opens the library with the last book selected. Opening a book still restores its own page. |
| Page refresh | Full | Choose Full for grayscale with a full clear, Reduced flash for grayscale with one local cleaning cycle, or Fast for experimental black-and-white turns. |
| Full refresh after (Reading) | 10 pages | Choose 1, 3, 5, 10 or 20 partial turns. The following changed page gets a full refresh. Full mode shows Always and skips this row. |
| [Header](docs/header.png) | Chapter & page, bars, title off | Choose how to display progress, the battery and the chapter title across all books. |
| Orientation | Portrait | Sets the reading direction for every book and the image viewer. The reading menu changes this same setting. The library, menus, contents and typography preview stay in portrait. |
| Typography | Libre Baskerville, 27 px | Preview the current page or a built-in English sample. Choose Apply to all books to save. |
| Library | List | Choose the view, cover quality, sort order and progress labels. |
| Menu refresh | Standard | Press to cycle through Standard (four local cleaning cycles), Reduced flash (one local cycle), Fast (experimental monochrome) and Full (full redraw for every change). |
| Full refresh after (Display) | 10 updates | Choose 10, 5, 3 or 1 partial updates. The next changed image gets a full refresh. Full mode skips this row and shows Always. |
| Refresh now | | Force a full clear and redraw of Settings, even when nothing changed. Try this first for shadows. |
| Busy indicator | Auto | Show delayed feedback during slow button actions. Off disables these extra panel updates. |
| Deep clean | | Open a confirmation screen with Cancel selected. Move to Start deep clean and press again to run it. |
| Idle sleep | 10 seconds | Cycle through 10, 30, 60, 120, 300, 600 seconds and Off. The timer starts after the last action finishes. Wi-Fi mode and an active USB host pause automatic sleep. |
| Sleep now | | Return to the underlying reading page or library and enter deep sleep immediately. |
| Done | | Return without sleeping. |

Deep clean follows [LilyGO’s screen repair example](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/examples/screen_repair/screen_repair.ino). The screen flashes, goes dark, then turns white. Keep the reader powered for at least 30 seconds and wait for Settings to return. Automatic sleep pauses during cleaning. The reader discards queued button presses and resets the partial update count after a successful full redraw. Cleaning may reduce persistent shadows.

With a USB data connection to an awake computer, the reader stays available for flashing even when the serial monitor is closed. Disconnecting starts a fresh idle interval within half a second. A power-only charger or a suspended USB host can allow sleep. **Sleep now** still works while connected. If the reader is already asleep, wake it with Up or IO21 to restore USB.

The screen stays visible in deep sleep. **Move the wheel up or tap IO21 to wake**. The first action wakes the reader without turning a page. Allow time to reopen the book before the next press. The reader resumes the previous page after a button wake even if Resume on boot is off. A checksum retained in RTC memory lets the firmware skip the first physical refresh when the restored pixels match. A full power cycle redraws the saved view. Settings, error messages and Wi-Fi credentials are temporary screens.

The reader finishes pending saves and unmounts the card before sleeping. If a save fails, it skips sleep to keep the unsaved position in memory. GPIO 21 and the Up contact on GPIO 10 are active-low EXT1 wake sources. When changing the input configuration, keep at least one wake-capable button. Down (GPIO 39) and Press (GPIO 48) cannot wake the ESP32-S3 through EXT1.

## Storage and page turns

SDSPI uses MISO 16, MOSI 15, SCLK 11 and CS 42. The firmware creates a `reader` directory on the card. The firmware saves the chapter and page-start text offset after each successful page presentation. It skips unchanged positions. Two checksummed records alternate per book. A separate pair of session records stores the selected path, reading or library view and settings. Recovery uses the newest valid record. Losing power during a write may restore the previous checkpoint. A missing or unreadable book falls back to the library. The key uses file path, size and modification time. Replacing or renaming a file may reset progress. Save failures are logged over serial.

The coordinator stages chapter changes in a second buffer and keeps previous, current and next bitmaps in PSRAM. While the UI task drives the panel, the coordinator renders neighboring pages into the other slots. A chapter crossing still requires synchronous archive access. In Fast page mode, the reader converts each cached page to monochrome during rendering.

### Reading header

Open **Settings → Reading → Header**, turn the wheel to select a row and press to cycle its value. **Done** returns to Settings. Changes save automatically.

- **Progress** offers Chapter & page, Percentage, Page / total and Hidden. Percentage uses the current page divided by the book total, rounded down.
- **Battery** offers Bars, Percentage, Voltage and Hidden on pages and in the image viewer. Percentage is a rough voltage estimate. USB can raise the reading even with the battery disconnected. Menus retain bars.
- **Chapter title** shows the first marked heading in the current EPUB document, then falls back to its first contents label or chapter number. Long titles end with an ellipsis. To see the title alone, set Progress to Hidden and Chapter title to On.

Page / total and Percentage count pages between input events while a book page is open. While counting, the header shows **Counting pages** or **Calculating %**. The reader redraws the current page once when counting finishes, following the selected refresh mode. Sleep and closing the book save partial counts for later. If counting fails or exceeds 2,048 spine documents, the header reports that the total or percentage is unavailable. Reopen the book to retry. Check the serial log for `pagination` warnings.

Portrait and landscape have separate counts. Switching between landscape directions reuses the same count. Changing font, size, margins or spacing can require a new count. Your saved passage stays independent of those numbers. See [microSD storage](docs/storage.md) for the cache format.

### Reading typography

Open **Settings → Reading → Typography** while reading to start at the first word on your current page. Enter from the library for a fixed passage. Turn the wheel to adjust the highlighted value and tap to advance. Tap **Apply to all books** to save to microSD, then leave Settings to read. Hold the centre for one second before applying to cancel. With IO21 use Next and Previous to adjust, Select to change controls and Back to leave. Normal idle sleep still applies.

[See the on-device layout with Literata](docs/typography-screen.png). Compare Libre Baskerville, Literata, Bitter, Charis SIL, Source Serif 4 and Atkinson Hyperlegible at 23, 27 or 31 px. Heavier adds one pixel to the right of each stroke. Line spacing adjusts the distance between baselines. Margins apply equally to both sides.

**Auto** uses Mono 8 for Fast page turns and grayscale for Full and Reduced flash. Choose Mono 6, 8 or 10 to keep monochrome text in any refresh mode. Mono 6 makes strokes lighter and Mono 10 makes them darker. The default style is Libre Baskerville Regular at 27 px with 36 px line spacing, 34 px margins and Auto ink.

The reader saves one style for all books. Each book keeps its own chapter and text offset. When a change moves the page boundaries, the reader displays the page containing the saved passage. The page number and first line may change. Turning a page sets the next reading position. Unapplied changes are discarded on cancel or sleep.

The [font converter and licenses](components/layout_module/fonts/) accompany the generated bitmap tables. Normal builds require no font tooling. To regenerate from the [Google Fonts repository](https://github.com/google/fonts), run `sh components/layout_module/fonts/generate.sh` with FreeType, pkg-config, curl and shasum installed. The script verifies the downloaded files against the recorded hashes. The added tables cover printable ASCII and selected punctuation and symbols. Missing glyphs appear as question marks.

### Slow actions and the busy indicator

**Settings → Display → Busy indicator** defaults to Auto. On a slow operation, the display task can replace the title with an [hourglass and activity label](docs/busy-header.png). A button action that reaches the display queue within 300 ms normally needs no feedback. A more specific label can replace the original after a second. If a measurable stage lasts past three seconds, the reader can show a [progress bar](docs/busy-progress.png). It measures work completed within that stage, such as bytes laid out to reach a saved passage, metadata entries checked or library rows prepared. File opening and image decoding have no reliable percentage.

The display task updates the indicator at most once per second during progress, at coarse milestones. It uses Fast for binary transitions and one local cleaning cycle for grayscale. A temporary update leaves the normal page and menu cleanup counters unchanged. The final frame replaces the indicator directly. Cancellation restores the previous screen. A refresh already driving the panel must finish before another update can start. The indicator can therefore help with loading and queue delays but cannot interrupt a slow physical refresh.

**Off** leaves the timing logs enabled. A build with `CONFIG_READER_PARTIAL_LIMIT=0` disables the indicator. Feedback is skipped if panel history or temporary PSRAM is unavailable. The first update borrows 259,200 bytes of PSRAM and a subsequent milestone can temporarily require a second buffer of that size, in addition to the Fast driver buffer.

The coordinator checks for queued input before preparing each adjacent page. Background page counting uses a lower-priority, unpinned task to read and parse a chapter. FreeRTOS can schedule it on either core while the coordinator handles input. The reader shares the staging buffer, so a foreground chapter change may need to wait for an in-flight read. The display task alone drives panel updates. The low-level driver retains its separate producer and consumer on the two cores.

#### Reading the timing log

- `perf` reports `queue_ms` from input acceptance to handler start, `handler_ms` through handler return and `total_ms` for both. The handler may still be preparing adjacent pages or saving progress after the screen changes.
- Stages taking at least 30 ms log separately. Look for `chapter_ms`, `image_ms`, `render_ms`, `paginate_ms`, `prefetch_ms`, `idle_chapter_ms` and storage timings. Some stages overlap or include others.
- `display` reports `dispatch_us` from input acceptance to the start of final presentation and `panel_us` for presentation. `activity` reports when feedback started. Compare the same action with the indicator set to Auto and Off.

### Regional refresh

To try fast page turns, choose **Settings → Reading → Page refresh → Fast**. The first page gets a full redraw. Turn through eleven different pages with the default interval and look for ten fast turns followed by a full refresh. Check for shadows between lines. Hold the wheel centre or IO21 for about four seconds and release to redraw the current page and restart the count. Try a shorter interval if shadows accumulate. For smoother grayscale text, try Reduced flash.

Page and menu modes are independent. Both partial page modes allow dense changes because ordinary text can affect most scan lines.

In Standard and Reduced flash modes the library and settings use partial updates within the same view. The display task compares the next image with a 259,200-byte copy of the last successful image in PSRAM, including the battery icon. It skips identical images and groups changes into 16-pixel segments along native scan lines. The panel clears and redraws only those segments. Local flashing is expected. Screen changes, missing history and changes affecting more than half the segments use a full refresh. A failed partial transfer triggers one full retry.

**Fast** uses black and white for moving highlights. The library preserves grayscale covers. Grid moves a border around the artwork and changing library pages triggers a full redraw. Each changed pixel gets a dark or light drive command in four scans without an intervening clear. Unchanged pixels receive no drive. A transition from a grayscale menu or a failed allocation of the 129,600-byte temporary PSRAM buffer can trigger a Reduced flash update. Screen changes, periodic cleanup and recovery still use full refreshes.

To compare modes, set **Settings → Menu refresh** to Fast, return to the library and alternate between two books. Look for `mode=fast` and compare `panel_us` with `mode=reduced` for the same moves. Check white text on the black highlight and the unselected row for shadows. If needed, use **Refresh now**, lower the cleanup interval or return to Reduced flash.

In `idf.py menuconfig`, open **Reader display** and set `CONFIG_READER_PARTIAL_LIMIT`. The default is 10. The saved interval overrides a nonzero build default. Set it to 0 to enforce full refreshes and skip the mode and interval controls for both menus and pages. The build default applies to menus. Pages start at 10 partial turns when enabled. Separate counters survive deep sleep when the retained screen matches. A full refresh resets the active counter.

To check the panel in Standard mode with two books, alternate between their titles eleven times. Watch the two highlighted rows for remnants and the unchanged header and toolbar for flicker. The serial log should report `mode=partial` with `partial_count=1` through `10`, then `mode=full partial_count=0`. Compare `panel_us` and check for visible artifacts. If the reader sleeps, wake it with Up or IO21. An unchanged restored view should log `mode=skip`. Try the same test by moving between settings. Lower the limit if text leaves shadows.

## Verification

Run `tests/run_host.sh` with a C17 compiler, sanitizer support, zlib and Python 3 for fixture generation. Tests cover packed rendering, pagination, navigation, checkpoint recovery and [EPUB fixtures](components/epub_module/tests/README.md). Host zlib stands in for the ESP32-S3 ROM inflater. Run `node tests/web_ui_test.js` to exercise the page logic with simulated requests. On hardware, check one upload and download byte-for-byte, try a duplicate and an interrupted upload, confirm rename and deletion on a test copy, then exit and reopen transfer mode.

For a hardware baseline, enable **Reader display benchmark** in menuconfig and set the turn count to 2 for a smoke test or 100 for timing. Rebuild and flash. The boot test alternates two pre-rendered pages, then starts the library. Set the count back to zero for normal use.

Check orientation and residual text. Inspect serial logs for PSRAM size, input pins, dispatch, clear, draw, transfer and power timing in microseconds. Check next/back across chapter boundaries, fast taps, missing media, rescan, and resume after reboot. Software completion cannot establish optical settling time.

### On-device resume checks

1. Read several pages in book A, switch to B, then reopen A. Check both page headers.
2. Restart from a reading page. Verify the library does not flash first. Restart from the library and check the highlighted book.
3. Set Idle sleep to 10 seconds. Check that the port stays visible for 20 seconds on USB. Unplug USB with a battery attached and wait 12 seconds. Tap IO21 once and check that the location stays unchanged. After startup, tap again to advance.
4. Turn Resume on boot off. Check that Sleep now still returns to the book after wake, while a cold boot opens the library. Confirm the settings survive both.
5. Keep Wi-Fi mode open beyond the timeout and verify the upload page still works. Measure battery current in sleep on the physical board.

## Current limits

This reader supports a reflowable subset of EPUB 2 and 3. It reads stored or deflated entries, resolves the package and linear spine and extracts UTF-8 XHTML text. Unsupported images use alt text where available. Maximum XHTML size is 2 MiB per chapter, normalized text must fit 512 KiB including the terminator, and navigation supports 8,192 pages per chapter. The parser skips up to 64 consecutive empty entries per load. Complex CSS, SVG and additional language shaping remain in the [development plan](docs/EPUB_READER_PLAN.md).

Physical controls, panel timing, Wi-Fi transfers, SD communication, ROM decompression and power behavior still need on-device verification.
