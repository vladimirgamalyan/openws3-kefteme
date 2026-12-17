// Service worker of the WhoopStor V3 rescue flasher (site/sw.js is made from rescue/tools/sw.template.js by tools/build.js).
// Every asset is cached at install, so the page opens and flashes without a network; the cache name changes with the assets.
'use strict';
const VERSION = "f272649e2e38675d";
const ASSETS = ["./","LICENSE-WhoopstorMac.txt","app.js","firmware.js","icon-192.png","icon-512.png","icon.svg","index.html","manifest.webmanifest","stc-core.js","style.css"];
const CACHE = 'ws3-rescue-' + VERSION;

self.addEventListener('install', (e) => {
  e.waitUntil(caches.open(CACHE).then((c) => c.addAll(ASSETS.map((a) => new Request(a, { cache: 'reload' })))).then(() => self.skipWaiting()));
});

self.addEventListener('activate', (e) => {
  e.waitUntil(caches.keys()
    .then((keys) => Promise.all(keys.filter((k) => k.startsWith('ws3-rescue-') && k !== CACHE).map((k) => caches.delete(k))))
    .then(() => self.clients.claim()));
});

self.addEventListener('fetch', (e) => {
  const req = e.request;
  if (req.method !== 'GET' || new URL(req.url).origin !== self.location.origin) return;
  e.respondWith((async () => {
    const cache = await caches.open(CACHE);
    const hit = req.mode === 'navigate' ? await cache.match('./') : await cache.match(req, { ignoreSearch: true });
    if (hit) return hit;
    return fetch(req);
  })());
});

self.addEventListener('message', (e) => {
  if (e.data === 'version' && e.source) e.source.postMessage({ version: VERSION, cache: CACHE });
});
