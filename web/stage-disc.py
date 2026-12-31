"""Stage a clean, noncommercial static browser player from a disc-only build."""
import argparse
import hashlib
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


personal = add_links(shell.replace('{{{ SCRIPT }}}', '').replace('id="memoryMode"', 'id="memoryMode" hidden'), 'index.html', 'Use the disc player')
(out / 'personal.html').write_text(personal)
html = (build / 'index.html').read_text()
if 'src="index.js"' not in html:
    raise SystemExit('Missing Emscripten script.')
html = html.replace('src="index.js"', 'src="index.js" onerror="Module.onAbort()"')
(out / 'index.html').write_text(add_links(html, 'personal.html', 'Use a personal build'))

# Cache only the validated player, with an opt-in control on the public page.
button = """<button id="offline" hidden>Save player offline</button>
<script>
(() => {
  if (!('serviceWorker' in navigator)) return;
  const button = document.getElementById('offline');
  button.hidden = false;
  const status = document.getElementById('offlineStatus');
  const scope = new URL('./', location.href).href;
  const observed = new WeakSet();
  function showUpdate(registration) {
    if (!registration.waiting || !registration.active) return false;
    button.disabled = true;
    button.textContent = 'Update saved · close all player tabs';
    return true;
  }
  function showState(registration) {
    // The previous version lives below the main player's scope. Ignore
    // the parent registration there until this path has its own worker.
    if (!registration || registration.scope !== scope || observed.has(registration)) return;
    observed.add(registration);
    const update = () => {
      // An automatic update can finish long after the user clicked Save,
      // or in a different tab. Keep the launcher and guide in sync.
      const ready = showUpdate(registration);
      if (status) status.textContent = ready
        ? 'Update ready. Close all player tabs to activate it.'
        : registration.installing ? 'Preparing offline files…'
        : registration.active ? 'Offline player installed on this browser.' : '';
    };
    const watch = () => {
      registration.installing?.addEventListener('statechange',update);
      update();
    };
    registration.addEventListener('updatefound',watch);
    watch();
  }
  navigator.serviceWorker.getRegistration().then(showState).catch(()=>{});

  button.onclick = async () => {
    button.disabled = true;
    button.textContent = 'Saving player…';
    try {
      let registration = await navigator.serviceWorker.getRegistration();
      if (registration?.scope !== scope) {
        registration = await navigator.serviceWorker.register('./offline.js', {updateViaCache:'none'});
      } else if (!registration.installing && !registration.waiting) {
        await registration.update();
      }
      showState(registration);
      const worker = registration.installing;
      if (worker) await new Promise((resolve, reject) => {
        function check() {
          if (worker.state === 'redundant') reject();
          if (['installed','activating','activated'].includes(worker.state)) resolve();
        }
        worker.addEventListener('statechange', check);
        check();
      });
      if (!showUpdate(registration)) button.textContent = 'Player saved · keep your disc files';
    } catch {
      button.textContent = 'Offline unavailable · retry';
      button.disabled = false;
    }
  };
})();
</script>"""
page = out / 'index.html'
page.write_text(page.read_text().replace('<div class="discLinks">', '<div class="discLinks">' + button)
                .replace('</head>', '<link rel="preload" href="index.wasm" as="fetch" crossorigin></head>'))
digest = hashlib.sha256()
for file in sorted(out.iterdir()):
    digest.update(file.read_bytes())
worker = (root / 'web/offline.js').read_text()
digest.update(worker.encode())
(out / 'offline.js').write_text(worker.replace('__VERSION__', digest.hexdigest()[:20]))
