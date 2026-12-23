# PDF.js browser assets

The two gzip files contain the minified legacy ES modules from [pdfjs-dist 4.10.38](https://www.npmjs.com/package/pdfjs-dist/v/4.10.38), distributed under the included [Apache 2.0 license](LICENSE). The browser loads the worker from the same access point as the library manager. No network download occurs at runtime. Optional CMap and standard font packs are omitted.

The npm tarball's SHA-512 digest in base64 is `/Y3fcFrXEAsMjJXeL9J8+ZG9U01LbuWaYypvDW2ycW1jL269L3js3DVBjDJ0Up9Np1uqDXsDrRihHANhZOlwdQ==`. To reproduce the assets, extract `package/legacy/build/pdf.min.mjs`, `package/legacy/build/pdf.worker.min.mjs` and `package/LICENSE` from that verified release. Compress each module separately with gzip and a zero timestamp. Keep the license uncompressed.
