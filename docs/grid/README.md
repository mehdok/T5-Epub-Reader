# Library grid design study

Run from the repository root with a host C17 compiler, sanitizers, zlib and Python 3.

```sh
sh docs/grid/render.sh "/path/to/first.epub" "/path/to/second.epub"
open build/grid/library-grid.html
```

Omit either or both trailing paths to preview generated cover designs. The self-contained HTML and the four PNG previews stay under the ignored `build/grid/` directory. They include book artwork and metadata. Regenerate them after a clean build.

The renderer uses the project's EPUB reader, cover decoder, fonts and packed 540 × 960 portrait framebuffer. A host-only header changes the thumbnail dimensions to 180 × 270. No microSD files are written. Chapter numbers, battery level and the last two books are examples.

Use the arrow keys or click a tile. The preview moves focus only. A single row leaves room for longer titles and authors. Two rows use shorter captions. For larger libraries the firmware design still needs page navigation, a saved list/grid preference and a cache migration.

The grayscale option keeps 16 levels in the artwork. Dithered converts only the artwork to black and white. Both use a pure black selection frame separated from the cover by white space. The host test checks the actual driver packing function in both directions for every adjacent selection, including wraparound, and compares all cover bytes. This tests transition eligibility. Actual panel quality, cleanup intervals and latency still require a device test.

Four packed covers need 97,200 bytes. Before firmware integration, move the enlarged bitmap and dithering scratch space off small task stacks, distinguish old cache dimensions and keep the Fast menu threshold from converting the whole grid to monochrome. Use a grayscale redraw when artwork changes and the existing periodic cleanup policy when moving focus.
