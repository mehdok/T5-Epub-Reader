[stb_image.h v2.34](https://github.com/nothings/stb/blob/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h) is vendored for offline C builds. Its license is at the end of the header. Only JPEG and PNG memory decoding is enabled. The reader limits input bytes, dimensions and pixel count, allocates decoder buffers in PSRAM and falls back to the book icon on failure.

Trailing whitespace was removed from the upstream header.
