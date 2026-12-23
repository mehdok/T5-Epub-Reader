#!/bin/sh
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
out="$root/build/grid"
mkdir -p "$out"
(
    cd "$root"
    lib=components/library_manager
    epub=components/epub_module
    cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE \
        -I"$epub/tests/host_include" -Itests/host -Icomponents/app_types/include \
        -Icomponents/storage_module/include -I"$lib/include" -I"$lib/private_include" -Icomponents/image_codec/third_party \
        -Icomponents/layout_module -Icomponents/layout_module/include -Icomponents/layout_module/private_include \
        -Icomponents/epd_driver/include -Icomponents/epd_driver/private_include \
        -I"$epub/include" -I"$epub/private_include" "$lib"/cover*.c components/image_codec/image_codec.c "$epub"/*.c components/layout_module/layout_module.c docs/grid/preview.c -lz -o "$out/preview"
)
"$out/preview" "$@" >"$out/frames.raw"
python3 "$root/docs/grid/package.py" "$out"
