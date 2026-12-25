#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -R "${KENNEL:?}/synth_sdk" "$tmp/sdk"
cp -R ../src/. "$tmp/sdk/"
clang -O1 -g -DOP1_HOST -I "$tmp/sdk" -I . -fsanitize=address,undefined -Wno-macro-redefined loops.c "$tmp/sdk/kennel/kn_link.c" "$tmp/sdk/kennel/kn_fat.c" -o "$tmp/test"
"$tmp/test"
