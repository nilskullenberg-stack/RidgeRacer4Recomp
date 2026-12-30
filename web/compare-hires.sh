#!/usr/bin/env bash
# Compare changes to hires.h. Pass --renderer as the third argument to
# include changes in the gpu_sw_renderer.c patch against the same submodule.
set -euo pipefail
cd "$(dirname "$0")/.."
src=${1:?Pass a configured web build directory and a baseline revision}/web-runtime/src
base=${2:?Pass a baseline revision}
test -f "$src/gpu_sw_renderer.c" || { echo 'Configure the web build first.' >&2; exit 1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/old" "$tmp/new"
git show "$base:web/hires.h" > "$tmp/old/hires.h"
cp web/hires.h "$tmp/new/"
for name in old new; do
    if [[ ${3:-} == --renderer ]]; then
        patchfile=web/runtime.patch
        if [[ $name == old ]]; then
            git show "$base:web/runtime.patch" > "$tmp/base.patch"
            patchfile=$tmp/base.patch
        fi
        cp psxrecomp/runtime/src/gpu_sw_renderer.c "$tmp/$name/"
        awk '/^--- a\// {copy = ($2 == "a/src/gpu_sw_renderer.c")} copy' "$patchfile" |
            patch --quiet --directory="$tmp/$name" --fuzz=0 --batch -p2
        cmp -s "$tmp/$name/gpu_sw_renderer.c" psxrecomp/runtime/src/gpu_sw_renderer.c &&
            { echo "No renderer changes found in $patchfile" >&2; exit 1; }
    else
        cp "$src/gpu_sw_renderer.c" "$tmp/$name/"
    fi
    emcc -DTEST_WEB_DETAIL -O3 -msimd128 -mbulk-memory -sASYNCIFY -sALLOW_MEMORY_GROWTH=1 \
        -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
        -Ipsxrecomp/runtime/include -I"$tmp/$name" -I"$src" -Ipsxrecomp/runtime/src \
        web/test-hires.c -o "$tmp/$name.js"
done
cd "$tmp"
for name in old new new old old new new old; do
    node "$name.js" > output.txt 2>> "$name.log" || { tail "$name.log" >&2; exit 1; }
    if [[ -e reference.txt ]]; then
        diff -u reference.txt output.txt
    else
        mv output.txt reference.txt
    fi
done
python3 - <<'PY'
from collections import defaultdict
from statistics import median

def timings(path):
    data = defaultdict(list)
    with open(path) as log:
        for line in log:
            if line.endswith(' ms/frame\n'):
                scene, value, _ = line.rsplit(' ', 2)
                data[scene].append(float(value))
    if not data or any(len(values) != 4 for values in data.values()):
        raise SystemExit(f'Incomplete timings in {path}')
    return {key: median(values) for key, values in data.items()}

old, new = timings('old.log'), timings('new.log')
if old.keys() != new.keys():
    raise SystemExit('Scene lists differ')
print('Median ms/frame           baseline   candidate    change')
for scene, before in old.items():
    after = new[scene]
    print(f'{scene:24} {before:9.2f} {after:11.2f} {after-before:+9.2f}')
PY
