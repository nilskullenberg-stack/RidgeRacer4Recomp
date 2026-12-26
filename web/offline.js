// Only the disc-only staging script installs this worker. Never cache local
// tracks, snapshots, personal builds or requests outside this exact player.
const scope = self.registration.scope;
const prefix = 'r4-player-' + scope + '@';
const version = prefix + '__VERSION__';
const files = ['index.html','index.js','index.wasm','index.data','apex.webp','paddock.webp','licenses.txt'];
const urls = files.map(file => new URL(file, scope).href);
self.oninstall = event => event.waitUntil((async () => {
  const cache = await caches.open(version);
  await cache.addAll(urls.map(url => new Request(url, {cache:'reload'})));
})());
// Let existing tabs finish using one consistent build before switching.
self.onactivate = event => event.waitUntil((async () => {
  for (const name of await caches.keys())
    if (name.startsWith(prefix) && name !== version) await caches.delete(name);
  await clients.claim();
})());
self.onfetch = event => {
  if (event.request.method !== 'GET') return;
  const url = new URL(event.request.url);
  url.search = url.hash = '';
  const key = url.href === scope ? urls[0] : url.href;
  if (urls.includes(key))
    event.respondWith(caches.match(key, {cacheName:version}).then(hit => hit || fetch(event.request)));
};
