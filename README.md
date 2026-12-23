# T5 EPUB and PDF Reader

Read DRM-free EPUBs and PDFs on the **LilyGO T5 4.7-inch ESP32-S3** with the non-touch 960 × 540 e-paper display. Books, reading positions and settings live on microSD. You can use the onboard **IO21** button for everything or add a [thumbwheel](docs/THUMBWHEEL.md).

<p align="center">
  <img src="docs/library-screen.png" width="30%" alt="Library list with five books, reading progress and Wi-Fi, Settings and Rescan actions">
  <img src="docs/reading-menu.png" width="30%" alt="Reading menu with contents, typography, images and orientation options">
  <img src="docs/settings-screen.png" width="30%" alt="Settings with separate refresh modes for reading and menus">
</p>

[Get started](#get-started) · [Reader guide](docs/user-guide.md) · [Architecture](docs/architecture.md) · [Development](docs/development.md) · [Enclosure prototype](enclosure/README.md) · [Roadmap](TODO.md)

## Reading features

- Browse a list or cover grid, sort by title, author or filename, and resume each book where you left off.
- [Import PDFs](docs/user-guide.md#reading-pdfs) in your browser. Scroll in either landscape direction or see a full page in portrait. Change orientation in the PDF menu without reimporting.
- Read EPUBs in portrait or landscape. Adjust font and spacing, and toggle the chapter, page and battery [header](docs/user-guide.md#reading-header).
- Jump through the table of contents, follow internal links and zoom in on JPEG and PNG diagrams.
- Choose fast monochrome page turns or grayscale text. Set separate refresh intervals for pages and menus to control ghosting.
- Transfer books through a browser over the reader’s own Wi-Fi network. No router or internet connection is needed.

The EPUB engine targets **English, reflowable EPUB 2 and 3**. It supports headings, emphasis, lists, code and basic tables. Complex CSS, SVG and scripts requiring additional text shaping are outside the current [format support](docs/user-guide.md#current-limits).

## Get started

Use a **T5 4.7-inch S3** (V2.3, 16 MB flash, 8 MB octal PSRAM), a USB-C data cable and a microSD card. The bundled panel driver and pin assignments are specific to this board.

### 1. Prepare the card

Use a FAT32 card with an MBR partition map. Create a folder named `books` at the root and put EPUBs or prepared PDF books directly inside it, for example `/books/Emma.epub` or `/books/Map.epb`. To add an original `.pdf`, use the Wi-Fi page below. You can also start with an empty card and [upload over Wi-Fi](#transfer-books). Insert the card before powering up.

### 2. Build and flash

Activate an **ESP-IDF 5.5.1** environment. The firmware is written in C and uses the bundled EPDiy-derived panel driver. [Project defaults](sdkconfig.defaults) select ESP32-S3 and USB Serial/JTAG.

```sh
git clone https://github.com/mehdok/T5-Epub-Reader.git
cd T5-Epub-Reader
idf.py build
idf.py -p PORT flash monitor
```

Replace `PORT` with your serial device, such as `/dev/ttyACM0` on Linux or `/dev/cu.usbmodem14101` on macOS. Press **Ctrl+]** to exit the monitor.

### 3. Open a book

On first boot, tap **IO21** to move the highlight. Hold it for **1.5 seconds** and release to open the highlighted book. The reader acts on release.

| IO21 gesture | In the library | In a book |
| --- | --- | --- |
| Tap | Next item | Next page |
| Hold about 0.8 s | Previous item | Previous page |
| Hold about 1.5 s | Select | Reading menu |
| Hold about 2.5 s | Rescan | Back to library |

**IO00** and **RST** are reserved for boot, panel control and reset. See [all button timings](docs/user-guide.md#buttons) for shortcuts.

For faster page turns, choose **Settings → Reading → Page refresh → Fast**. The first page still gets a full refresh. [Refresh settings](docs/user-guide.md#regional-refresh) explain how to reduce residual text.

## Transfer books

1. Select **Wi-Fi** in the library. Join the **Reader-XXXX** network using the password shown on the display.
2. Open the displayed address, usually [http://192.168.4.1](http://192.168.4.1). Stay connected if your device reports no internet.
3. Upload, download, rename or delete books. Wait for transfers to finish, then tap **IO21** to stop Wi-Fi and reload the library.

For a PDF, keep **Landscape · fit width** selected under **PDF import options**. Leave the tab open during conversion and upload. The browser runs PDF.js locally and sends a prepared `.epb` book. Downloads return that copy, so keep the original PDF. No internet or desktop converter is required.

Uploads accept **32 MiB per EPUB** and **128 MiB per PDF** before and after preparation. Anyone with the session password can manage the books. See [transfer details](docs/user-guide.md#transfer-books-over-wi-fi).

## Troubleshooting

- **The screen looks frozen or the USB port disappeared.** On battery the reader sleeps after 10 seconds by default. The page stays visible. Tap IO21 or move the wheel up to wake, then press again to navigate. See [sleep and wake](docs/user-guide.md#sleep-and-wake).
- **The monitor says `waiting for download` after flashing.** Release IO00 and tap RST to boot the reader.
- **The card is FAT32 but mounting fails with error 13.** Check the partition map before reformatting. See [card troubleshooting](docs/user-guide.md#mount-error-13-on-macos).

## Development

[Development and testing](docs/development.md) covers the host tests, browser tests, display timings and hardware checks. See the [storage format](docs/storage.md) for checkpoints and caches, and the [rich text notes](docs/RICH_TEXT_PLAN.md) for parsing and layout.

When [reporting an issue](https://github.com/mehdok/T5-Epub-Reader/issues), include the board revision, ESP-IDF version, firmware commit, steps to reproduce and relevant serial output. Remove Wi-Fi passwords and personal book details. A small synthetic EPUB helps reproduce layout problems.

## Licensing

This repository has no project-wide license file. See the [panel driver provenance](components/epd_driver/README.md) and [license](components/epd_driver/LICENSE), [font notices](components/layout_module/fonts/), [font license](components/layout_module/FONT_LICENSE.txt) and [image decoder notices](components/image_codec/third_party/README.md). The [PDF.js distribution](components/web_ui/www/pdfjs/README.md) includes its Apache 2.0 license.
