# Library grid preview

Run from the repository root with a host C17 compiler, sanitizers, zlib and Python 3.

```sh
sh docs/grid/render.sh "/path/to/first.epub" "/path/to/second.epub"
open build/grid/library-grid.html
```

Omit either or both trailing paths to preview generated cover designs. The self-contained HTML and the four PNG previews stay under the ignored `build/grid/` directory. They include book artwork and metadata. Regenerate them after a clean build.

The renderer uses the project's EPUB reader, cover decoder, fonts and packed 540 × 960 portrait framebuffer. It calls the firmware grid layout with 180 × 270 thumbnails. No microSD files are written. Chapter numbers, battery level and the last two books are examples.

Use the arrow keys or click a tile. The preview moves focus only. A single row leaves room for longer titles and authors. Two rows use shorter captions. On the device, choose **Settings → Library → View → Grid**. Libraries with more than four books show page controls above the toolbar.

The grayscale option keeps 16 levels in the artwork. Dithered converts only the artwork to black and white. Both use a pure black selection frame separated from the cover by white space. The host test checks the actual driver packing function in both directions for every adjacent selection, including wraparound, and compares all cover bytes. This tests transition eligibility. Actual panel quality, cleanup intervals and latency still require a device test.

The firmware reserves five bitmap slots shared by both views. [Storage details](../storage.md) describe thumbnail regeneration and session migration.
