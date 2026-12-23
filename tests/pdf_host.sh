#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined -O1 \
    -Icomponents/epub_module/tests/host_include -Icomponents/app_types/include \
    -Icomponents/pdf_module/include -Icomponents/pdf_module/private_include \
    -Icomponents/image_codec/third_party components/image_codec/image_codec.c \
    components/pdf_module/*.c tests/host/pdf_test.c -o "$tmp/pdf"
(cd "$tmp" && ./pdf)
if [ "$#" -gt 0 ]; then
    PDF_TEST="$tmp/pdf" node tests/pdf_browser.cjs "$@"
fi
