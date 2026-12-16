#!/usr/bin/env bash
# Local build and loopback-only server for the Web 2.0 release.
set -euo pipefail
cd "$(dirname "$0")/.."
fail() { printf '%s\n' "$*" >&2; exit 1; }
serve() {
    for ext in html js wasm data; do
        [[ -s "build/web/index.$ext" ]] || fail "Missing index.$ext. Run bash web/play.sh first."
    done
    echo "Open http://127.0.0.1:8080/ in Chrome. Press Ctrl+C to stop."
    exec python3 -m http.server 8080 --bind 127.0.0.1 --directory build/web
}
jobs=${JOBS:-4}
build_web() {
    local out=$1
    emcmake cmake -S . -B "$out" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$out" --target psx-runtime --parallel "$jobs"
}
case "${1:-}" in
    --serve) serve ;;
    --rebuild)
        # Reuse the user's generated sources. This task needs no new upload.
        [[ -s bios-generated/OpenBIOS_full.c && -s bios-generated/OpenBIOS_dispatch.c ]] &&
            compgen -G 'generated/*_dispatch.c' >/dev/null ||
            fail 'No prepared game and OpenBIOS sources. Open the original Codespace or see web/README.md.'
        if ! command -v emcmake >/dev/null; then
            for sdk in "$HOME/emsdk" ../emsdk; do
                if [[ -f "$sdk/emsdk_env.sh" ]]; then
                    set +u  # SDK scripts may check unset shell variables.
                    source "$sdk/emsdk_env.sh"
                    set -u
                    break
                fi
            done
        fi
        command -v emcmake >/dev/null || fail 'Activate the Emscripten SDK. See web/README.md.'
        out=build/web
        if [[ -f build-web-optimized/CMakeCache.txt ]]; then out=build-web-optimized; fi
        build_web "$out"
        echo "Ready. Download index.js, index.wasm and index.data together from $out/."
        exit ;;
    --help) echo 'bash web/play.sh [--serve|--rebuild]   First build reads one CUE and its BIN from input/.'; exit ;;
    '') ;;
    *) fail "Unknown option. Try --help." ;;
esac
for cmd in python3 git cmake patch emcmake emcc; do
    command -v "$cmd" >/dev/null || fail "Missing $cmd. See web/README.md for prerequisites."
done
shopt -s nullglob nocaseglob
cues=(input/*.cue)
bins=(input/*.bin)
(( ${#cues[@]} == 1 && ${#bins[@]} == 1 )) || fail 'Put the US single-track BIN and CUE together in input/.'
python3 - "${bins[0]}" <<'PY'
import hashlib, pathlib, sys, tomllib
track = pathlib.Path(sys.argv[1])
expected = tomllib.loads(pathlib.Path("game.toml").read_text())["prepare_disc"]
if track.stat().st_size != expected["track_01_size"]:
    sys.exit(f'Expected {expected["track_01_size"]:,} bytes for the US BIN. Check the copy.')
with track.open("rb") as stream:
    if hashlib.file_digest(stream, "sha1").hexdigest() != expected["track_01_sha1"]:
        sys.exit("BIN checksum mismatch. Check your US disc image.")
PY
[[ ! -e generated && ! -e bios-generated && ! -e input/SLUS_007.97 ]] ||
    fail 'Existing generated files detected. Use a fresh clone or rebuild as described in web/README.md.'
if [[ -e .git ]]; then
    git submodule update --init --recursive
else
    # GitHub source archives omit the submodule. Fetch the release's exact pin.
    pin=001ea94717874704a925b85be9739265e0d60477
    if [[ ! -e psxrecomp/.git ]]; then
        git clone --no-checkout https://github.com/omegakatana92/psxrecomp.git psxrecomp
        git -C psxrecomp checkout --detach "$pin"
    fi
    [[ $(git -C psxrecomp rev-parse HEAD) == "$pin" ]] || fail 'Unexpected PSXRecomp version.'
    git -C psxrecomp submodule update --init --recursive
fi
tools="$PWD/build/release-tools"
cmake -S psxrecomp/recompiler -B "$tools" -DCMAKE_BUILD_TYPE=Release -DPSXRECOMP_ENABLE_CHD=OFF
cmake --build "$tools" --target psxrecomp-game psxrecomp-bios --parallel "$jobs"
PSXRECOMP_BIOS_BUILD="$tools" bash psxrecomp/tools/regen_bios.sh --config bios/OpenBIOS.toml
python3 psxrecomp/tools/prepare_disc.py --config game.toml --out-dir build/prepared \
    --bin-name track.bin --cue-name track.cue --boot-exe SLUS_007.97 "${cues[0]}"
cp build/prepared/SLUS_007.97 input/
"$tools/psxrecomp-game" --config game.toml
mkdir bios-generated
ln -s ../psxrecomp/generated/OpenBIOS_{full,dispatch}.c bios-generated/
build_web build/web
serve
