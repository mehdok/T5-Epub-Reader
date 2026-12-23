#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=components/library_manager
epub=components/epub_module
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE \
  '-DBOOK_DIR="books/"' '-DREADER_CACHE_ROOT="reader"' \
  -I"$epub/tests/host_include" -Itests/host -Icomponents/settings/include -Icomponents/app_types/include \
  -Icomponents/storage_module/include -I"$lib/include" -I"$lib/private_include" -Icomponents/image_codec/third_party -Icomponents/pdf_module/include -Icomponents/pdf_module/private_include \
  -I"$epub/include" -I"$epub/private_include" "$lib"/*.c components/image_codec/image_codec.c components/pdf_module/book_file.c "$epub"/*.c tests/host/library_test.c -lz -o "$tmp/library"
fixtures=$PWD/tests/host/library_fixtures.py
(cd "$tmp" && python3 "$fixtures" && ./library "${1:-100}")
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE \
  '-DBOOK_DIR="books/"' '-DREADER_CACHE_ROOT="reader"' \
  -I"$epub/tests/host_include" -Itests/host -Icomponents/settings/include -Icomponents/app_types/include \
  -Icomponents/storage_module/include -I"$lib/include" -I"$lib/private_include" -Icomponents/image_codec/third_party -Icomponents/pdf_module/include -Icomponents/pdf_module/private_include \
  -Icomponents/layout_module/include -Icomponents/layout_module/private_include -Icomponents/app/include \
  -I"$epub/include" -I"$epub/private_include" "$lib"/*.c components/image_codec/image_codec.c components/pdf_module/book_file.c "$epub"/*.c components/layout_module/layout_module.c \
  components/app/app_reader.c tests/host/rich_reader_test.c -lz -o "$tmp/rich"
(cd "$tmp" && ./rich)
if [ -n "${2:-}" ]; then
  (cd "$tmp" && ./rich "$2" "${3:-.}" "${4:-0}")
fi
