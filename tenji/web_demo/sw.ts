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
const NETWORK_TIMEOUT_MS = 3000;
const NETWORK_BACKOFF_MS = 10_000;
let networkFallbackUntilMs = 0;
const REQUIRED_SHELL_FILE_NAMES: readonly string[] = [
  'index.html',
  'index.css',
  'index_js.js',
  'tenji_wasm_wrapper.js',
  'tenji_wasm_wrapper.wasm',
  'manifest.webmanifest',
];
const OPTIONAL_SHELL_FILE_NAMES: readonly string[] = [
  'icon.svg',
  'icon-192.png',
  'icon-512.png',
  'icon-maskable-512.png',
  'apple-touch-icon.png',
];
const SHELL_FILE_NAMES: readonly string[] = [
  ...REQUIRED_SHELL_FILE_NAMES,
  ...OPTIONAL_SHELL_FILE_NAMES,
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

interface PrecachedEntry {
  readonly url: string;
  readonly response: Response;
}

function isCacheableShellResponse(resp: Response): boolean {
  return resp.status === 200 && !resp.redirected;
}

async function fetchPrecacheEntry(
  assetUrl: string,
  required: boolean,
): Promise<PrecachedEntry | null> {
  try {
    const resp = await fetch(assetUrl, {cache: 'no-cache'});
    if (resp.status !== 200) {
      await resp.body?.cancel().catch(() => {});
      throw new Error(`HTTP ${resp.status} precaching ${assetUrl}`);
    }
    if (resp.redirected && canonicalizeShellCacheKey(resp.url) !== assetUrl) {
      await resp.body?.cancel().catch(() => {});
      throw new Error(
        `Unexpected redirect precaching ${assetUrl} -> ${resp.url}`,
      );
    }
    const body = await resp.blob();
    // `resp.blob()` yields the decompressed payload, so strip transfer
    // encoding/length headers before storing the synthetic Response.
    const headers = new Headers(resp.headers);
    headers.delete('content-encoding');
    headers.delete('content-length');
    return {
      url: assetUrl,
      response: new Response(body, {
        status: resp.status,
        statusText: resp.statusText,
        headers,
      }),
    };
  } catch (err: unknown) {
    if (required) {
      throw err;
    }
    return null;
  }
}

sw.addEventListener('install', (event: SwExtendableEvent) => {
  event.waitUntil(
    (async () => {
      const scopeBase = getScopeBaseUrl();
      // Buffer all required shell assets before updating CacheStorage so failed
      // fetches do not overwrite active shell files with mixed versions.
      const [requiredEntries, optionalEntries] = await Promise.all([
        Promise.all(
          REQUIRED_SHELL_FILE_NAMES.map((name) =>
            fetchPrecacheEntry(new URL(name, scopeBase).href, true),
          ),
        ),
        Promise.all(
          OPTIONAL_SHELL_FILE_NAMES.map((name) =>
            fetchPrecacheEntry(new URL(name, scopeBase).href, false),
          ),
        ),
      ]);
      const cache = await sw.caches.open(SHELL_CACHE_NAME);
      const entries = [...requiredEntries, ...optionalEntries].filter(
        (entry): entry is PrecachedEntry => entry !== null,
      );
      await Promise.all(
        entries.map((entry) => cache.put(entry.url, entry.response)),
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
  const bgTasks: Array<Promise<unknown>> = [];
  const responsePromise = (async (): Promise<Response> => {
    let cache: Cache | null = null;
    let cachedResp: Response | undefined;
    try {
      cache = await sw.caches.open(SHELL_CACHE_NAME);
      cachedResp = await cache.match(cacheKey);
    } catch {
      cache = null;
      cachedResp = undefined;
    }
    if (cachedResp && Date.now() < networkFallbackUntilMs) {
      return cachedResp;
    }

    if (!cachedResp) {
      const networkResp = await fetch(req);
      if (networkResp.status === 200) {
        networkFallbackUntilMs = 0;
        if (cache !== null && isCacheableShellResponse(networkResp)) {
          bgTasks.push(
            cache.put(cacheKey, networkResp.clone()).catch(() => {}),
          );
        }
      }
      return networkResp;
    }

    // Fetch by URL string with an AbortController so timed-out requests release
    // HTTP/1.1 sockets immediately (`fetch(navigateReq, {signal})` throws in
    // Chrome).
    const controller =
      typeof AbortController !== 'undefined' ? new AbortController() : null;
    const networkPromise =
      controller !== null
        ? fetch(req.url, {
            cache: req.cache === 'reload' ? 'reload' : 'default',
            credentials: 'same-origin',
            redirect: 'manual',
            signal: controller.signal,
          })
        : fetch(req);

    let timedOut = false;
    let timer: ReturnType<typeof setTimeout> | null = null;
    const timeoutPromise = new Promise<null>((resolve) => {
      timer = setTimeout(() => {
        timedOut = true;
        controller?.abort();
        resolve(null);
      }, NETWORK_TIMEOUT_MS);
    });

    const networkResp = await Promise.race([
      networkPromise.catch(() => null),
      timeoutPromise,
    ]);
    if (timer !== null) {
      clearTimeout(timer);
    }

    const isAcceptableNetworkResp =
      networkResp !== null &&
      networkResp.status === 200 &&
      (!networkResp.redirected ||
        canonicalizeShellCacheKey(networkResp.url) === cacheKey);
    if (isAcceptableNetworkResp) {
      networkFallbackUntilMs = 0;
      if (cache !== null && isCacheableShellResponse(networkResp)) {
        bgTasks.push(cache.put(cacheKey, networkResp.clone()).catch(() => {}));
      }
      return networkResp;
    }

    if (
      timedOut ||
      networkResp === null ||
      networkResp.status >= 500 ||
      networkResp.status === 429
    ) {
      networkFallbackUntilMs = Date.now() + NETWORK_BACKOFF_MS;
    }
    // Fall back to the cached shell on timeout, network failure, non-200 status,
    // or redirects/opaqueredirect (such as captive portals on public Pages).
    if (timedOut) {
      bgTasks.push(
        networkPromise
          .then((lateResp) => lateResp.body?.cancel().catch(() => {}))
          .catch(() => {}),
      );
    } else if (networkResp !== null) {
      await networkResp.body?.cancel().catch(() => {});
    }
    return cachedResp;
  })();

  event.respondWith(responsePromise);
  event.waitUntil(
    responsePromise.then(() => Promise.all(bgTasks)).catch(() => {}),
  );
});

export {};
