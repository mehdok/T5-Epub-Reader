# Reader guide

[Build and flash](../README.md#get-started) · [Buttons](#buttons) · [Library](#library) · [Wi-Fi](#transfer-books-over-wi-fi) · [PDF](#reading-pdfs) · [EPUB](#reading-menu-and-contents) · [Settings](#settings) · [Sleep](#sleep-and-wake) · [EPUB limits](#current-limits)

## Buttons

The onboard GPIO 21 button works independently of the wheel. GPIO 0 drives the panel configuration latch. Leave BOOT and reset alone. The following hold times apply to GPIO 21. Release to act.

| Duration | Library | Reading |
|---|---|---|
| Under 0.5 s | Next item | Next page |
| 0.5 to under 1.2 s | Previous item | Previous page |
| 1.2 to under 2 s | Select | Reading menu |
| 2 to under 3 s | Rescan | Library |
| 3 to under 5 s | Wi-Fi transfer | Redraw current page |
| 5 s or more | Settings | Settings |

### Optional thumbwheel

The [thumbwheel wiring guide](THUMBWHEEL.md) shows the four connections. Use IO10 for Up, IO39 for Down, IO48 for Press and GND for C. Up and Down move through books, pages or settings. Tap the centre to open a book, open its reading menu or select a setting. Hold the centre for 1 second for Back, 4 seconds for Wi-Fi in the library or a full redraw while reading or 6 seconds for Settings. Disable **External thumbwheel** under **Reader buttons** in menuconfig if those pins are used for something else.

Optional separate buttons in **Reader buttons** must use different pins from the wheel. Next and Previous then trigger on press. Tap Menu to open a book or its reading menu. Hold Menu for 0.7 to under 3 seconds for Back or 3 to under 5 seconds for Wi-Fi in the library or a full redraw while reading. Hold Menu for at least 5 seconds for Settings. The input driver rejects duplicate and reserved pins.

## Library

The library grows in PSRAM and sorts books by filename by default. **Partial list** means the device could only load part of the directory. The web manager can still list files directly from the card. See [microSD storage](storage.md) for capacity, backups and cache recovery.

To enable Grid, open **Settings → Library → View**, press once to switch from List to Grid, then select **Done** twice. [Library settings](library-settings.png) save automatically on microSD.

| Library setting | Default | Choices |
|---|---|---|
| View | List | [List](library-screen.png) shows five rows. Grid shows four 180 × 270 covers in two rows, with longer captions when only one row is needed. |
| Cover quality | Grayscale | Keep 16 gray levels or select Dithered for black and white dots. This works independently of Menu refresh. |
| Sort by | Filename | Cycle through Filename, Title and Author. The first metadata sort can take longer because it checks the entire catalog. |
| Show progress | On | Show or hide New, EPUB chapter and PDF page labels. Reading positions are saved either way. |

Grid uses a black selection border. The wheel moves across each row from left to right, then through the available page controls and tools. Missing titles fall back to cleaned filenames. A missing cover gets a generated title card in Grid and a book icon in List. Older thumbnails rebuild from the EPUB when first displayed. The [offline preview](grid/README.md) uses the firmware renderer.

Move the wheel up or down and tap the centre to select a book, **Previous**, **Next**, **Wi-Fi**, **Settings** or **Rescan**. Moving up from the first row jumps to Rescan. The last selected book stays selected when you return from reading. On an empty card the initial action is Wi-Fi. On a missing card it is Rescan.

### Mount error 13 on macOS

The ESP-IDF 5.5.1 FatFs configuration has GPT partition discovery disabled (`FF_LBA64=0`). A FAT32 volume on a GUID partition map can mount on macOS and still return error 13 on the reader. In Disk Utility, choose **View → Show All Devices** and inspect the physical card's partition map. If it is GUID, back up the card before changing it. Erasing the entire card with **Master Boot Record** and **MS-DOS (FAT)** removes all existing data. Erasing only the volume leaves the partition map in place.

## Transfer books over Wi-Fi

1. Open the library. The web page can start without a mounted card and will show a storage warning. File operations require a writable FAT microSD card. A blank formatted card works. Transfer mode creates the books folder if needed.
2. Select **Wi-Fi** in the library. You can also hold GPIO21 or the wheel centre for 4 seconds and release.
3. Join the **Reader-XXXX** Wi-Fi network using the fresh password on the e-paper display. Stay connected if the phone reports no internet. Only one device can join at a time.
4. Type the displayed HTTP address into a browser, normally **http://192.168.4.1**. The reader serves the entire page locally. No router, app or cloud service is needed.
5. Drop files or choose EPUBs, PDFs or prepared .epb files. The page shows progress, filenames and sizes. Search, download, rename or delete books. Renaming changes the progress key. A confirmed deletion permanently removes the book from the card.
6. Wait for the upload summary or download to finish. Press any reader button to stop the server, turn off Wi-Fi and rescan the card.

The password grants full access to the book manager for this session. Keep it private. The network uses WPA2 and the local page uses HTTP. Transfer mode remains on until you exit or reset the reader. A phone may remember the old password on the next visit. Forget the network and rejoin with the new password if needed.

Uploads run sequentially, with a 32 MiB limit per EPUB and 128 MiB per prepared PDF. Card filenames must be valid FAT names ending in .epub or .epb and at most 255 UTF-8 bytes. The server stages each upload in a hidden .part file and checks the first EPUB chapter or the PDF index and first page before renaming it. It rejects duplicate destinations. A power loss may leave a .part file. Remove leftover files manually with a card reader while the device is off. Do not remove the card during transfers.

## Reading PDFs

Choose a trusted, unencrypted PDF in the Wi-Fi library. Your browser renders it offline using the PDF.js worker served by the reader. Both the source and converted book must fit within 128 MiB. The limit is 8,192 pages. A large book can require considerable browser memory. Keep the tab open and connected until the upload summary appears.

- **Landscape · fit width** produces 960-pixel-wide pages. White margins are trimmed during conversion by default. Disable trimming to preserve faint borders or consistent page scale. Very tall pages shrink to fit 2,160 rows.
- **Portrait · JPEG** fits each page to 540 × 960 pixels for smaller transfers. **Portrait · 4-bit** stores exact grayscale frames at 259,200 bytes per page.
- Keep the original file. The reader stores and downloads a prepared `.epb` file with the same base name. A raw PDF copied to the card will be ignored. To reuse PDF lab books, copy `/pdf_lab/book-XXXXXXXX.epb` to `/books/` with the board powered off. Rename the copy before reading. Lab positions stay separate.

Open the book in the library. Wheel Down advances by one screen. At the bottom it goes to the top of the next page. Wheel Up retraces those steps. The header shows the page, the view within that page and the battery. Turn off Header in Settings to use the whole screen. IO21 uses the same timings as EPUB reading.

Press the wheel to open the portrait PDF menu. **Go to page** lets you roll to a page number and press to open it. **Orientation** cycles through Portrait, Landscape left and Landscape right. Turn the device in the named direction from portrait. Switching sides preserves your scroll position on the same page. This works with existing imports. Your last explicit choice becomes the default for PDFs without a checkpoint. Previously opened PDFs keep their own orientation. **Min. overlap** cycles through 0%, 10% and 20%. The final view ends at the page bottom. **PDF ink** switches between grayscale and fast black and white. For fast text scrolling, enable partial page turns in Settings and select Fast B/W in the PDF menu. Full page refresh in Settings always forces a clean redraw of changed pages. Hold the wheel for one second to go back.

The reader saves each PDF's page, view, orientation, overlap and ink alongside EPUB progress. PDF pages are fixed images. Typography, links and chapter navigation apply to EPUBs. PDF outlines, search and free zoom are outside this version.

## Reading menu and contents

Tap the wheel centre on a book page to open the [reading menu](reading-menu.png). Tap again to resume. Move down once and press to open [Contents](reading-toc.png). Move up once from Continue reading to reach Back to library. Holding the wheel centre for one second on the reading page still goes straight to the library.

- In either menu, turn to move, press to select and hold for one second to go back. On IO21, tap for Next, hold about 0.8 seconds for Previous, 1.5 seconds for Select or 2 seconds for Back. Longer holds in these two menus also go back.
- The dot marks your place. The highlight follows the wheel. Browse seven entries at a time with **Next sections** and **Previous sections**. Select the marked entry to resume the same page or another entry to jump. A failed jump leaves the earlier place available. Back returns to the menu with Table of contents selected.
- **Orientation** cycles through Portrait, Landscape left and Landscape right. Turn the device in the named direction from portrait. Choose **Continue reading** or press Back to see the result. The page number may change as the text reflows around your saved passage.
- **Typography** and **Settings** return to the reading menu. **Refresh page** redraws the open page once. Sleeping in a menu restores the last reading page before power down.
- The reading menu uses information already in memory, falling back to the filename and a numbered section. Selecting **Table of contents** loads the index from microSD or builds it from the EPUB. The active chapter normally already has the heading positions. Building a missing contents index can still take time. EPUB 3 contents take priority over EPUB 2 NCX. Without usable navigation links, numbered XHTML sections follow the linear reading order. Chapter headings can share a file. Page numbers remain local to the spine document.
- The index covers the first 512 linear documents and up to 512 entries. A plus after the count indicates a limit was reached. Navigation documents are limited to 512 KiB. Unsupported targets outside the linear XHTML spine are skipped. A missing heading in a known document reports an error on selection. Ordinary page turns remain available without an index.

### Formatted chapters, diagrams and links

Headings, emphasis, nested bullet and numbered lists, quotations, horizontal rules, captions and code render automatically. Code uses 20 px IBM Plex Mono. The reader keeps the original whitespace in memory and compresses deep leading indentation on screen. Long lines wrap. Short table rows can show up to four cells side by side. Wider or taller rows use stacked cells.

JPEG and PNG figures appear between lines of text. Grayscale ink preserves shading and monochrome ink uses dithering. The first visit can take longer while the reader decodes and caches artwork. No re-upload or cache reset is needed. The default top bar shows the chapter and the page within it. Chapters count linear EPUB documents including front matter, so they can differ from printed chapter numbers.

1. Tap the wheel centre on a page, move down three times and select **Images and links**.
2. Select an image for a full-page grayscale view. Press to toggle between fit and 2× zoom. Move the wheel to cycle through top left, top right, bottom left and bottom right. Hold for one second to go back. Viewing a diagram leaves the reading position unchanged.
3. Select a local link to go to its target. Open **Images and links → Return from link** to return to the last origin. This one-step history lasts while the book remains open. External URLs are never fetched.

See the [rich text plan and implementation notes](RICH_TEXT_PLAN.md) for the supported style subset, test procedure and known limits.

## Settings

Select **Settings** in the library or hold IO21 or the wheel centre for 6 seconds and release. In Settings, use the wheel to move and press to select. With IO21, tap to move down, hold about 0.8 seconds to move up, hold about 1.5 seconds to change the selected option, or hold 2 seconds to return. Saved preferences update immediately on the inserted card. Typography changes save when you select Apply to all books. If saving fails, choose Done to retry or use Back to leave with changes still pending. [Settings preview](settings-screen.png) · [Cleanup confirmation](deep-clean-screen.png)

| Setting | Default | Behaviour |
|---|---|---|
| Resume on boot | On | Restore the last reading page after a restart. Off opens the library with the last book selected. Opening a book still restores its own page. |
| Page refresh | Full | Choose Full for grayscale with a full clear, Reduced flash for grayscale with one local cleaning cycle, or Fast for experimental black-and-white turns. |
| Full refresh after (Reading) | 10 pages | Choose 1, 3, 5, 10 or 20 partial turns. The following changed page gets a full refresh. Full mode shows Always and skips this row. |
| [Header](#reading-header) | On | Show or hide chapter, page and battery bars. |
| Orientation | Portrait | Sets the reading direction for EPUBs and the image viewer. PDFs have their own Orientation control in the PDF menu. The library, menus, contents and typography preview stay in portrait. |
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

## Sleep and wake

With a USB data connection to an awake computer, the reader stays available for flashing even when the serial monitor is closed. Disconnecting starts a fresh idle interval within half a second. A power-only charger or a suspended USB host can allow sleep. **Sleep now** still works while connected. If the reader is already asleep, wake it with Up or IO21 to restore USB.

The screen stays visible in deep sleep. **Move the wheel up or tap IO21 to wake**. The first action wakes the reader without turning a page. Allow time to reopen the book before the next press. The reader resumes the previous page after a button wake even if Resume on boot is off. A checksum retained in RTC memory lets the firmware skip the first physical refresh when the restored pixels match. A full power cycle redraws the saved view. Settings, error messages and Wi-Fi credentials are temporary screens.

The reader finishes pending saves and unmounts the card before sleeping. If a save fails, it skips sleep to keep the unsaved position in memory. GPIO 21 and the Up contact on GPIO 10 are active-low EXT1 wake sources. When changing the input configuration, keep at least one wake-capable button. Down (GPIO 39) and Press (GPIO 48) cannot wake the ESP32-S3 through EXT1.

## Battery indicator

By default, the library and reading headers show a four-bar estimate for a single 3.7 V LiPo. The reader samples GPIO14 for visible battery indicators and logs the voltage in millivolts. It leaves the icon unchanged when reusing the screen after sleep. No extra wiring or periodic wakeup is needed on the [T5 S3 V2.3](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/schematic/T5-ePaper-S3-V2.3.pdf).

Bars appear at 3.55, 3.70, 3.82 and 4.15 V. Four bars indicate near-full voltage. Charging may still be in progress. An empty outline means low voltage. The icon is hidden if the reading fails or is outside 2.00–4.35 V. USB power can inflate the estimate or give a reading with no battery attached. Use the board LEDs for charging status.

## Reading header

Select **Settings → Reading → Header** to switch between **On** and **Off**. On shows the chapter number, page within that chapter and battery bars. Off hides the entire line. The top margin stays the same so text stays on the same pages. The busy indicator has its own setting.

After upgrading, hidden progress becomes Off. All other progress modes become On. Reading positions are preserved.

## Reading typography

Open **Settings → Reading → Typography** while reading to start at the first word on your current page. Enter from the library for a fixed passage. Turn the wheel to adjust the highlighted value and tap to advance. Tap **Apply to all books** to save to microSD, then leave Settings to read. Hold the centre for one second before applying to cancel. With IO21 use Next and Previous to adjust, Select to change controls and Back to leave. Normal idle sleep still applies.

[See the on-device layout with Literata](typography-screen.png). Compare Libre Baskerville, Literata, Bitter, Charis SIL, Source Serif 4 and Atkinson Hyperlegible at 23, 27 or 31 px. Heavier adds one pixel to the right of each stroke. Line spacing adjusts the distance between baselines. Margins apply equally to both sides.

**Auto** uses Mono 8 for Fast page turns and grayscale for Full and Reduced flash. Choose Mono 6, 8 or 10 to keep monochrome text in any refresh mode. Mono 6 makes strokes lighter and Mono 10 makes them darker. The default style is Libre Baskerville Regular at 27 px with 36 px line spacing, 34 px margins and Auto ink.

The reader saves one style for all EPUBs. Each book keeps its own chapter and text offset. When a change moves the page boundaries, the reader displays the page containing the saved passage. The page number and first line may change. Turning a page sets the next reading position. Unapplied changes are discarded on cancel or sleep.

The [font converter and licenses](../components/layout_module/fonts/) accompany the generated bitmap tables. Normal builds require no font tooling. To regenerate from the [Google Fonts repository](https://github.com/google/fonts), run `sh components/layout_module/fonts/generate.sh` with FreeType, pkg-config, curl and shasum installed. The script verifies the downloaded files against the recorded hashes. The added tables cover printable ASCII and selected punctuation and symbols. Missing glyphs appear as question marks.

## Slow actions and the busy indicator

**Settings → Display → Busy indicator** defaults to Auto. On a slow operation, the display task can replace the title with an [hourglass and activity label](busy-header.png). A button action that reaches the display queue within 300 ms normally needs no feedback. A more specific label can replace the original after a second. If a measurable stage lasts past three seconds, the reader can show a [progress bar](busy-progress.png). It measures work completed within that stage, such as bytes laid out to reach a saved passage, metadata entries checked or library rows prepared. File opening and image decoding have no reliable percentage.

The display task updates the indicator at most once per second during progress, at coarse milestones. It uses Fast for binary transitions and one local cleaning cycle for grayscale. A temporary update leaves the normal page and menu cleanup counters unchanged. The final frame replaces the indicator directly. Cancellation restores the previous screen. A refresh already driving the panel must finish before another update can start. The indicator can therefore help with loading and queue delays but cannot interrupt a slow physical refresh.

**Off** leaves the timing logs enabled. A build with `CONFIG_READER_PARTIAL_LIMIT=0` disables the indicator. Feedback is skipped if panel history or temporary PSRAM is unavailable. The first update borrows 259,200 bytes of PSRAM and a subsequent milestone can temporarily require a second buffer of that size, in addition to the Fast driver buffer.

## Regional refresh

Turning to or from a page with an inline image uses a full refresh to reduce ghosting. The next text-to-text turn follows the selected mode.

To try fast page turns, choose **Settings → Reading → Page refresh → Fast**. The first page gets a full redraw. Turn through eleven different pages with the default interval and look for ten fast turns followed by a full refresh. Check for shadows between lines. Hold the wheel centre or IO21 for about four seconds and release to redraw the current page and restart the count. Try a shorter interval if shadows accumulate. For smoother grayscale text, try Reduced flash.

## Storage and page turns

The first visit to a chapter parses the EPUB and saves a [chapter cache](storage.md#parsed-chapters) on microSD. Returning to the chapter can reuse the text, formatting and section positions. Figures have a separate cache. No re-upload or card preparation is needed.

Before removing the card, select **Sleep now** to finish pending saves and unmount the card. Power off the reader before swapping cards.

SDSPI uses MISO 16, MOSI 15, SCLK 11 and CS 42. The firmware creates a `reader` directory on the card. The firmware saves the chapter and page-start text offset after each successful page presentation. It skips unchanged positions. Two checksummed records alternate per book. A separate pair of session records stores the selected path, reading or library view and settings. Recovery uses the newest valid record. Losing power during a write may restore the previous checkpoint. A missing or unreadable book falls back to the library. The key uses file path, size and modification time. Replacing or renaming a file may reset progress. Save failures are logged over serial.

## Current limits

This reader supports a reflowable subset of EPUB 2 and 3. It reads stored or deflated entries, resolves the package and linear spine and extracts UTF-8 XHTML text. Unsupported images use alt text where available. Maximum XHTML size is 2 MiB per chapter, normalized text must fit 512 KiB including the terminator, and navigation supports 8,192 pages per chapter. The parser skips up to 64 consecutive empty entries per load. Complex CSS, SVG and additional language shaping remain outside the current feature set.
