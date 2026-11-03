// Copyright 2026 Google LLC.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

/**
 * Minimal offline-capable Service Worker for the Tenji WebAssembly demo shell.
 *
 * Uses network-first with CacheStorage fallback for same-origin app-shell
 * assets (`index.html`, `index.css`, `index_js.js`, `tenji_wasm_wrapper.js`,
 * `tenji_wasm_wrapper.wasm`, `manifest.webmanifest`, and app icons), leaving
 * `./models/*` requests to be streamed and cached directly by `index.ts` with
 * live download progress.
 */

declare interface SwClients {
  claim(): Promise<void>;
}

declare interface SwExtendableEvent extends Event {
  waitUntil(promise: Promise<unknown>): void;
}

declare interface SwFetchEvent extends SwExtendableEvent {
  readonly request: Request;
  respondWith(response: Response | Promise<Response>): void;
}

declare interface SwGlobalScope {
  readonly location: Location;
  readonly caches: CacheStorage;
  readonly clients: SwClients;
  skipWaiting(): Promise<void>;
  addEventListener(
    type: 'install' | 'activate',
    listener: (event: SwExtendableEvent) => void,
  ): void;
  addEventListener(
    type: 'fetch',
    listener: (event: SwFetchEvent) => void,
  ): void;
}

const SHELL_CACHE_NAME = 'tenji-shell-v1';
const SHELL_FILE_NAMES: readonly string[] = [
  'index.html',
  'index.css',
  'index_js.js',
  'tenji_wasm_wrapper.js',
  'tenji_wasm_wrapper.wasm',
  'manifest.webmanifest',
  'icon.svg',
  'icon-192.png',
  'icon-512.png',
  'icon-maskable-512.png',
  'apple-touch-icon.png',
];
const SHELL_REL_PATHS = new Set<string>(['', ...SHELL_FILE_NAMES]);

const sw = self as unknown as SwGlobalScope;

function getScopeBaseUrl(): string {
  return new URL('./', sw.location.href).href;
}

function canonicalizeShellCacheKey(rawUrl: string): string | null {
  let parsed: URL;
  try {
    parsed = new URL(rawUrl);
  } catch {
    return null;
  }
  if (parsed.origin !== sw.location.origin) {
    return null;
  }
  const scopeBase = getScopeBaseUrl();
  const cleanHref = `${parsed.origin}${parsed.pathname}`;
  if (!cleanHref.startsWith(scopeBase)) {
    return null;
  }
  const relPath = cleanHref.slice(scopeBase.length);
  if (!SHELL_REL_PATHS.has(relPath)) {
    return null;
  }
  const canonicalName = relPath === '' ? 'index.html' : relPath;
  return new URL(canonicalName, scopeBase).href;
}

sw.addEventListener('install', (event: SwExtendableEvent) => {
  event.waitUntil(
    (async () => {
      const cache = await sw.caches.open(SHELL_CACHE_NAME);
      const scopeBase = getScopeBaseUrl();
      await Promise.all(
        SHELL_FILE_NAMES.map(async (name) => {
          const assetUrl = new URL(name, scopeBase).href;
          try {
            const resp = await fetch(assetUrl, {cache: 'no-cache'});
            if (resp.ok) {
              await cache.put(assetUrl, resp);
            }
          } catch {
            // Best-effort install precaching; runtime fetch updates the cache.
          }
        }),
      );
      await sw.skipWaiting();
    })(),
  );
});

sw.addEventListener('activate', (event: SwExtendableEvent) => {
  event.waitUntil(
    (async () => {
      const keys = await sw.caches.keys();
      await Promise.all(
        keys
          .filter(
            (key) => key.startsWith('tenji-shell-') && key !== SHELL_CACHE_NAME,
          )
          .map((key) => sw.caches.delete(key)),
      );
      await sw.clients.claim();
    })(),
  );
});

sw.addEventListener('fetch', (event: SwFetchEvent) => {
  const req = event.request;
  if (req.method !== 'GET') {
    return;
  }
  const cacheKey = canonicalizeShellCacheKey(req.url);
  if (cacheKey === null) {
    return;
  }
  event.respondWith(
    (async () => {
      const cache = await sw.caches.open(SHELL_CACHE_NAME);
      try {
        const networkResp = await fetch(req);
        if (networkResp.ok) {
          await cache.put(cacheKey, networkResp.clone()).catch(() => {});
        }
        return networkResp;
      } catch (err: unknown) {
        const cachedResp = await cache.match(cacheKey);
        if (cachedResp) {
          return cachedResp;
        }
        throw err;
      }
    })(),
  );
});

export {};
