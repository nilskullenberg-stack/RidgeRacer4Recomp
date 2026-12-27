#!/usr/bin/env bash
# Compare the pinned and web renderers without linking any generated game code.
set -euo pipefail
cd "$(dirname "$0")/.."
patched=${1:-build/web}/web-runtime/src
if [[ ! -f "$patched/hires.h" || ! -f "$patched/gpu_sw_renderer.c" ]]; then
    echo 'Configure the web build first, then pass its build directory.' >&2
    exit 1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for name in pinned web; do
    src=psxrecomp/runtime/src
    flags=()
    if [[ $name == web ]]; then src=$patched; flags+=(-DTEST_WEB_DETAIL); fi
    emcc "${flags[@]}" -O3 -msimd128 -mbulk-memory -sASYNCIFY -sALLOW_MEMORY_GROWTH=1 \
        -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
        -Ipsxrecomp/runtime/include -I"$src" -Ipsxrecomp/runtime/src \
        web/test-hires.c -o "$tmp/$name.js"
    echo "$name renderer"
    node "$tmp/$name.js" > "$tmp/$name.txt"
done
diff -u "$tmp/pinned.txt" "$tmp/web.txt"
echo 'Matched 1x, 2x, 3x and 4x render output, native VRAM, mirror and dirty rows.'
# Run the Web-only cache tests with the same SIMD paths as the comparison.
emcc -O3 -msimd128 -mbulk-memory -sALLOW_MEMORY_GROWTH=1 \
    -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
    -Ipsxrecomp/runtime/include -I"$patched" -Ipsxrecomp/runtime/src \
    web/test-scale.c -o "$tmp/scale.js"
node "$tmp/scale.js"
