# EPUB host tests

From the repository root, run `python3 components/epub_module/tests/run.py`.
The runner needs a C compiler and zlib development headers. It creates the
fixtures and executable in a temporary directory. To enable sanitizers, set
`CFLAGS="-g -fsanitize=address,undefined"` when running the script.

The tests cover stored and deflated EPUBs, nested and escaped paths, spine
ordering, UTF-8 normalization, multi-chunk inflate, output bounds, CRC errors,
traversal, and malformed XHTML. The host adapters provide the ESP-IDF error and
heap interfaces and use zlib for raw DEFLATE. Device verification covers the
ESP32-S3 ROM miniz implementation and microSD I/O.
