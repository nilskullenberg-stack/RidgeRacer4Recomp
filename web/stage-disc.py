"""Stage a clean, noncommercial static browser player from a disc-only build."""
import argparse
import re
import shutil
from pathlib import Path

root = Path(__file__).resolve().parents[1]
framework = root / 'psxrecomp'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('build', type=Path)
parser.add_argument('output', type=Path)
parser.add_argument('ports', type=Path, help='Emscripten ports directory')
args = parser.parse_args()
build, out = args.build, args.output

# Reject personal player builds even if they use the same output filenames.
cache = (build / 'CMakeCache.txt').read_text().splitlines()
sources = (build / 'psx-runtime_generated_sources.txt').read_text().splitlines()
if ('R4_DISC_ONLY:BOOL=ON' not in cache or len(sources) != 1 or
        Path(sources[0]).resolve() != root / 'web/disc-dispatch.c'):
    raise SystemExit('Expected a clean R4_DISC_ONLY build without generated game code.')
registry = (build / 'psx_bios_registry.c').read_text()
if re.findall(r'&(\w+)_psx_bios_backend', registry) != ['OpenBIOS']:
    raise SystemExit('Expected only the OpenBIOS backend.')
bios = (framework / 'bios/openbios.bin').read_bytes()
config = (root / 'game.toml').read_bytes()
if (build / 'index.data').read_bytes() not in (bios + config, config + bios):
    raise SystemExit('Unexpected preload contents.')
for ext in ('js', 'wasm', 'data', 'html'):
    if (build / ('index.' + ext)).stat().st_mtime < (build / 'psx-runtime_generated_sources.txt').stat().st_mtime:
        raise SystemExit('Finish linking the player before staging it.')

notices = [
    framework / 'LICENSE', framework / 'bios/OpenBIOS.LICENSE',
    framework / 'runtime/licenses/libchdr-NOTICES.txt',
    framework / 'lib/retcomm-rbengine/LICENSE',
    framework / 'recompiler/lib/fmt/LICENSE.rst',
    framework / 'recompiler/lib/toml11/LICENSE',
    next(args.ports.glob('sdl2/*/LICENSE.txt')),
    next(args.ports.glob('zlib/*/LICENSE')),
]
text = 'PSXRecomp · PolyForm Noncommercial 1.0.0\nhttps://github.com/omegakatana92/psxrecomp\n'
for path in notices:
    text += '\n\n' + path.parent.name + '\n\n' + path.read_text()

# Only these public assets belong on the host. Keep the former local loader
# available separately for people who prefer their ahead-of-time builds.
out.mkdir(exist_ok=True, parents=True)
if any(out.iterdir()):
    raise SystemExit('Use an empty staging directory.')
for name in ('index.js', 'index.wasm', 'index.data', 'apex.webp', 'paddock.webp'):
    shutil.copyfile(build / name, out / name)
(out / 'licenses.txt').write_text(text)
shell = (root / 'web/shell.html').read_text()


def add_links(page, href, label):
    marker = '<!-- player-links -->'
    if page.count(marker) != 1:
        raise SystemExit('Unexpected shell markup.')
    return page.replace(marker, f'''<div class="discLinks">
        <a href="{href}">{label}</a>
        <a href="licenses.txt" target="_blank" rel="noopener">Licenses</a>
      </div>''')


personal = add_links(shell.replace('{{{ SCRIPT }}}', ''), 'index.html', 'Use the disc player')
(out / 'personal.html').write_text(personal)
html = (build / 'index.html').read_text()
if 'src="index.js"' not in html:
    raise SystemExit('Missing Emscripten script.')
html = html.replace('src="index.js"', 'src="index.js" onerror="Module.onAbort()"')
(out / 'index.html').write_text(add_links(html, 'personal.html', 'Use a personal build'))
