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
  -Icomponents/storage_module/include -I"$lib/include" -I"$lib/private_include" -I"$lib/third_party" \
  -I"$epub/include" -I"$epub/private_include" "$lib"/*.c "$epub"/*.c tests/host/library_test.c -lz -o "$tmp/library"
fixtures=$PWD/tests/host/library_fixtures.py
(cd "$tmp" && python3 "$fixtures" && ./library "${1:-100}")
