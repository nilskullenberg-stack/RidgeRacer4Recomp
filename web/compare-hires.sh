#!/usr/bin/env bash
# Compare changes to hires.h. Pass --renderer as the third argument to
# include changes in the gpu_sw_renderer.c patch against the same submodule.
# Use --paired instead to isolate the header and interleave old and new
# mixed-scene batches within one Node process.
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
flags=()
if [[ ${3:-} == --paired ]]; then
    flags=(-DTEST_PAIRED_SPANS -sMODULARIZE=1 -sENVIRONMENT=node --no-entry)
fi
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
    emcc "${flags[@]}" -DTEST_WEB_DETAIL -O3 -msimd128 -mbulk-memory -sASYNCIFY -sALLOW_MEMORY_GROWTH=1 \
        -DPSX_ENABLE_BLOCK_CYCLES=1 -DPSX_NO_DEBUG_TOOLS=1 \
        -Ipsxrecomp/runtime/include -I"$tmp/$name" -I"$src" -Ipsxrecomp/runtime/src \
        web/test-hires.c -o "$tmp/$name.js"
done
cd "$tmp"
if [[ ${3:-} == --paired ]]; then
    node - <<'JS'
const median = xs => xs.sort((a, b) => a - b)[Math.floor(xs.length / 2)];
(async () => {
    const builds = await Promise.all([require('./old.js')(), require('./new.js')()]);
    console.log("Scale Filter Old_ms New_ms Change_% Paired_% New_faster");
    for (const filter of [0, 1]) for (const scale of [2, 3, 4]) {
        const samples = [[], []], ratios = [], frames = filter ? 6 : 12;
        for (const build of builds) build._prep(scale, filter);
        let wins = 0;
        for (let pair = -4; pair < 15; ++pair) {
            const hash = [], cost = [];
            for (const k of pair & 1 ? [1, 0] : [0, 1]) {
                const start = process.cpuUsage();
                hash[k] = builds[k]._scene(scale, frames);
                const elapsed = process.cpuUsage(start);
                cost[k] = (elapsed.user + elapsed.system) / (1000 * frames);
                if (pair >= 0) samples[k].push(cost[k]);
            }
            if (hash[0] !== hash[1]) throw new Error("Mixed scene output changed");
            if (pair >= 0) {
                ratios.push(cost[1] / cost[0]);
                if (cost[1] < cost[0]) ++wins;
            }
        }
        const [old, current] = samples.map(median);
        console.log(scale, filter ? 'bilinear' : 'nearest', old.toFixed(2), current.toFixed(2),
                    (100 * (current / old - 1)).toFixed(1),
                    (100 * (median(ratios) - 1)).toFixed(1), wins + '/15');
    }
})().catch(error => { console.error(error); process.exitCode = 1; });
JS
    exit
fi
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
