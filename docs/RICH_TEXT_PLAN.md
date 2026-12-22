# Rich EPUB reading on the LilyGO T5 S3

## Goal and acceptance criteria

A technical EPUB should preserve headings, emphasis, list structure, code indentation and diagrams at 540 × 960. The test book is the user's second edition of *Developing IoT Projects with ESP32*. Keep personal EPUBs, artwork and rendered test pages outside Git. Use deterministic synthetic books for regression tests.

Keep ESP-IDF, C, the existing panel driver, typography controls and three page slots. Use the same layout decisions for measuring and drawing. Reopening, changing fonts and jumping through Contents must retain the passage. Missing media or a failed cache write must leave a readable book.

## Delivery sequence

1. **Chapter model and parser.** Keep the plain extraction API for upload checks and recovery. Produce bounded style runs and resource references alongside UTF-8 chapter text. Track nested XHTML elements, whitespace, lists and anchors. Swap the document alongside the existing staged text buffer. Distinguish new offsets from old checkpoints and map legacy passages through normalization changes.
2. **Book typography.** Use the chosen reading face, size, margins and spacing as the base. Give headings larger or heavier type and breathing room. Render bold and slanted emphasis, list markers and hanging indents, quotes, rules and captions. Keep markers with the first line and preserve styles across page breaks.
3. **Technical text.** Use fixed-width cells for inline code and blocks. Preserve indentation and blank lines in preformatted text, expand tabs and wrap long lines without dropping characters. Avoid horizontal overflow at large font sizes.
4. **Figures.** Resolve image paths relative to their XHTML file, within the archive. Bound compressed resource size, dimensions and decoded memory. Fit PNG and JPEG artwork to the page while preserving aspect ratio. Reserve the same space during measurement and painting. Keep alt text available on failure. Cache reusable grayscale data under `reader/cache/` keyed by book identity and resource. Use grayscale on normal pages and dithering for Fast page turns. Keep rendering in the existing page preparation flow.
5. **CSS subset.** Support common typographic declarations in inline styles and simple selectors in book stylesheets. Keep user preferences in control of page geometry. Ignore unsupported selectors, scripts, remote assets, fixed positioning and embedded fonts.
6. **Technical navigation.** Keep table rows and cells distinguishable, make local book links accessible through wheel controls and provide an enlarged image view with navigation. Returning from a viewer must not change reading progress. Do not fetch external links.

## Resource and recovery rules

- Use the existing two 512 KiB text buffers and 8,192-page limit per spine item. Allocate variable chapter data and large pixel buffers in PSRAM, never on the coordinator stack. Release obsolete resources on chapter changes and rollback.
- Prefer lazy resource reads. A page cache hit must not require decoding the source image again. Check cached lengths and identity, reject bad data and regenerate from the EPUB. Deleting generated caches must preserve settings and per-book records.
- Stay within the existing 2 MiB XHTML limit. Bound style nesting, rules, resource counts and raster sizes. Use a readable fallback for unsupported content. No full browser layout, JavaScript, remote loading, SVG rasterization or exact publisher pagination.

## Verification

Run the sanitizer-backed host suite, web tests and ESP32-S3 build. Add fixtures for nested emphasis, numbered and nested lists, preformatted whitespace, malformed resources, captions, styles, anchors, tables and local links. Compare measured and drawn offsets, check forward progress, reflow, staging rollback, legacy resume, grayscale and binary output. Inspect representative rendered pages from the ESP32 book. Check image cache reuse and recovery. On the board, verify page-turn latency, ghosting, sleep/wake, memory headroom and image navigation with real microSD storage.
