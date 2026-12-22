#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
dir=components/layout_module
mkdir -p build/typefaces
cc -std=c17 -Wall -Wextra -Werror "$dir/fonts/generate.c" $(pkg-config --cflags --libs freetype2) -o build/typefaces/generate
while read -r family file; do
    path="build/typefaces/$family.ttf"
    test -f "$path" || curl -fsSL "https://raw.githubusercontent.com/google/fonts/main/ofl/$family/$file" -o "$path"
    set -- "$@" "$path"
done < "$dir/fonts/sources.txt"
shasum -a 256 -c "$dir/fonts/checksums"
build/typefaces/generate "$@" > build/typefaces/type_data.h
cp build/typefaces/type_data.h "$dir/private_include/type_data.h"
