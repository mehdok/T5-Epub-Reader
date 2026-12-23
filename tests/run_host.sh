#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
layout=components/layout_module
compile() {
    cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined \
       -Icomponents/app_types/include -I"$layout/include" -I"$layout/private_include" "$layout/layout_module.c" "$@"
}
compile "$layout/tests/test_layout.c" -o "$tmp/layout"
"$tmp/layout"
compile -Icomponents/coordinator/private_include tests/host/reading_nav_test.c -o "$tmp/reading_nav"
"$tmp/reading_nav"
compile -Itests/host -Icomponents/app/include -Icomponents/app_types/include \
    -Icomponents/library_manager/include -Icomponents/storage_module/include -Icomponents/epub_module/include tests/host/reader_test.c components/app/app_reader.c -o "$tmp/navigation"
"$tmp/navigation"
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined -D_POSIX_C_SOURCE=200809L \
    '-DREADER_PROGRESS_DIR="reader"' -Itests/host -Icomponents/app_types/include \
    -Icomponents/settings/include tests/host/progress_test.c components/settings/settings.c \
    -lz -o "$tmp/progress"
(cd "$tmp" && ./progress)
CFLAGS="-g -fsanitize=address,undefined" python3 components/epub_module/tests/run.py
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Icomponents/app_types/include -Icomponents/web_ui/private_include components/web_ui/book_files.c tests/host/book_files_test.c \
    -o "$tmp/book_files"
"$tmp/book_files"
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Icomponents/input/private_include -Icomponents/app_types/include \
    components/input/wheel.c tests/host/wheel_test.c -o "$tmp/wheel"
"$tmp/wheel"
compile -Itests/host -Icomponents/coordinator/private_include -Icomponents/display_manager -Icomponents/display_manager/include \
    -Icomponents/ui_module/include -Icomponents/battery_module/include \
    -Icomponents/epd_driver/include -Icomponents/epd_driver/private_include \
    tests/host/refresh_test.c components/display_manager/refresh.c -lz -o "$tmp/refresh"
"$tmp/refresh"
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Icomponents/coordinator/private_include tests/host/idle_sleep_test.c -o "$tmp/idle_sleep"
"$tmp/idle_sleep"
compile -Itests/host -Icomponents/coordinator/private_include -Icomponents/app_types/include \
    -Icomponents/settings/include tests/host/settings_menu_test.c -o "$tmp/menu"
"$tmp/menu"
cc -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Itests/host -Icomponents/ui_module -Icomponents/epd_driver/include \
    tests/host/screen_clean_test.c -o "$tmp/clean"
"$tmp/clean"
sh tests/library_host.sh
sh tests/pdf_host.sh
